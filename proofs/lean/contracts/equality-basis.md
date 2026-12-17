# Contract sheet: `EqbSt`, the equality basis (opaque, nondeterministic refresh)

Code pin `ef0cc6796`. P0 APPROVED (2026-12-14); P1 revisions UNREVIEWED; EQ-9 added in the P2 review fix
round (2026-12-16, `README.md` correction 27), UNREVIEWED. Abbreviations are in `README.md`; EB =
`include/hven/detail/sqp/equality_basis.h`.

## Scope

Design §7 row 2: the equality basis (refresh, refuse, hand-off, lift refusals) is **opaque**,
and its refresh is nondeterministic. It touches the QP's rows, the seed, the SOC branch choice,
the restoration rows and one routing leaf (Z0). This sheet bounds what an opaque step may do, so
that the opacity cannot hide a trajectory effect.

## Lean signature (text, not compiled)

```lean
opaque EqbSt : Type
structure EqbView where on suspect reduces refusePending : Bool       -- the bits routing reads

inductive EqbSite | rebuild | buildReduce | takeRung | zeroHandOff | commitLift | socBuild
structure EqbEffect where
  dropCarries : Bool       -- drop_row_coordinate_carries: have_seed := false (+ engine-internal resets)
  stale       : Bool       -- subproblem_is_stale := true
  lamE        : Option (Vec me)   -- only at commitLift: the (possibly zero-scatter) lift

def eqbStep : EqbSite → EqbSt → (EqbSt × EqbEffect) → Prop       -- nondeterministic
```

## C++ anchors (verified at `ef0cc6796`)

`drop_row_coordinate_carries`: S:8972-8978. Rebuild-time refuse/refresh/hand-off: S:10131-10152.
Build-time reduce: S:10164-10169 (B1) and S:10202-10207 (B2). `take_rung` recompute:
S:10851-10855. Z0: S:11447-11457. SOC branch: S:11541-11549. Commit lifts: S:12165-12168,
12197-12201. Prox-lift fold: S:12018-12025. Restoration rows: S:7439-7446. Numerical-rank
contract: EB:21-47.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| EQ-1 | **Carry drop is the only seed effect.** Every eqb event that changes the split calls `drop_row_coordinate_carries`. That sets `have_seed := false`, resets the IPQP warm carry and staged seed (engine-internal, inside `QpCtx`), and counts a split change. It does not touch `seed` contents, `x`, `λ` or `Δ`. [R] | S:8972-8978 | yes: **ASSERT** inside the lambda (S:8978): a snapshot of `x`, `λ` and `delta` is unchanged | B1, E1/F2 (`take_rung`), Z0 |
| EQ-2 | **Refresh happens only on a stale rebuild.** The refuse, refresh and hand-off steps at S:10131-10152 run only under `subproblem_is_stale`. A `reduce` failure at the build refuses the basis and drops the carries (S:10164-10169, and the same at B2 S:10202-10207). B2 fires only on a stale major, so both reduce refusals are stale-only, and the model's `a.eqbB` / `a.dropB` (applied in `buildState`'s stale branch) are the build's net effect, B2 included (correction 34). [R] | S:10131-10172, 10202-10207 | yes: **TRACE @ S:10172**: `equality_basis.split_changes` delta and `stale`, per major | B1 (rebuild micro-step), B2 |
| EQ-3 | **Z0 is the one routing effect, and it does not move.** `Z0 := zero_step ∧ eqb.on ∧ eqb.suspect ∧ hand_off_enabled`. Z0 hands off, drops carries, sets `stale := true` and pushes, **with no change to `x`, `λ`, `Δ`, the funnel, `rej` or `counted`**. In production `hand_off_enabled = true`. Only the `HVEN_TESTING` seam `disable_hand_off` changes it (S:11447-11450). [R] | S:11447-11457 | yes: **TRACE**: label `EQB_HANDOFF_ZERO`; **ASSERT @ S:11455**: the frame of the listed fields | Z0; SR-2 class list (P4, HELD) |
| EQ-4 | **Recompute after a QP failure may only mark the subproblem stale.** At `take_rung`, `recompute_after_qp_failure` returning true sets `stale := true` and drops carries (S:10851-10855). [R] | S:10851-10855 | yes: **TRACE @ S:10855** | E1, F2 |
| EQ-5 | **Commit lift may zero-scatter `λe`.** On commit, `λe := lift(qs.λe)`. A lift refusal leaves the zero-scatter lift and sets `refuse_pending` (S:12165-12168, 12197-12201). Prox-lift failures in the QP are folded into `refuse_pending` after the major (S:12018-12025). [R] | S:12018-12025, 12165-12168, 12197-12201 | yes: **TRACE @ S:12205**: `lift_refusal_sites.commit_lift` delta | C1 (`λ := qs.λ` is "lifted λ", not raw) |
| EQ-6 | **Readers of `reduces`.** `eqb.basis.reduces()` chooses the SOC build branch (S:11541; the reduced branch is out of the SOC sheet). It also chooses the restoration rows restriction `resto_rows` (S:7440), which enables R3 and restricts the probe's `h` (S:8184-8187). [R] | S:7439-7446, 8184-8187, 11541-11549 | yes: **TRACE @ S:11541** and **@ S:7440**: the `reduces()` bit | SOC scope hypothesis; RS-13; SO-2 |
| EQ-7 | **Frame.** No eqb step writes `x`, `λi`, `Δ`, the funnel state, `rej`, `counted`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback` or `fs`. `λe` is written only through EQ-5. **[R] by the per-field write census of QP-9** (P1, C1): the eqb entry points `refresh_equality_basis`, `hand_off_equality_basis` and `recompute_after_qp_failure` take `st.eqb` and the report, never `st` (S:4697, 4730, 4795; calls S:10137, 10149, 10851), so they cannot reach the listed fields; `drop_row_coordinate_carries` (S:8972-8978) writes only `have_seed`, the IPQP carry and a counter | the anchors above | yes: **static check**: the QP-9 census; plus **ASSERT**: snapshot compare around each eqb call site listed in the anchors | P1 (opaque `EqbSt` is sound only with this frame) |
| EQ-9 | **`on` never turns back on inside the loop; Z0 turns it off.** Read through the projection `on` (the code's `eqb.on`), as the conformance `EqbConform` of one major's answers (`SqpDriverStay`): **(rebuild)** the stale rebuild's basis `a.eqbB` is `on` only if the major-start basis was: the refuse (S:10131-10133 → S:4708-4715), the refresh (S:10135-10146 → S:4730-4794, which writes `suspect`, never `on`), the hand-off (S:10147-10151 → S:4697-4704) and the build-time reduce refusal (S:10164-10169) write `on := false` or nothing; **(rung)** `take_rung`'s recompute `a.eqbRung` (S:10851-10855) is `on` only if the post-build basis was: `recompute_after_qp_failure` returns at once unless `eb.on` (S:4798) and `maybe_switch_off_equality_basis` only clears it (S:4683-4692); **(view)** the Z0 reading `a.eqbOn` (`st.eqb.on` at S:11451, read only on a zero step: `&&` short-circuits) is `true` only if the post-build basis is `on`; **(handOff)** Z0's basis `a.eqbZ` is off (`hand_off_equality_basis`, `eb.on = false`, S:4698). The one write of `on := true` is the solve start S:6200, before the loop; no `st.eqb` assignment, rollback or restoration path writes the basis (the restoration shell only reads it, S:7440, 8061, 8096). The B2 reduce refusal (S:10202-10207) fires only on a stale major (B2 needs a non-finite subproblem, and a non-stale major's subproblem already passed the S:10220 guard; `buildState` docstring), so it is part of the stale rebuild's net basis `a.eqbB` and carry drop `a.dropB` (P1 model correction, correction 34, UNREVIEWED; this replaces the P2 reading "not transcribed, an upper bound"). It only clears `on`, so the (rebuild) clause covers it. Consequence: at most one Z0 per solve (`z0_at_most_once`). [R] by this write census | S:4683-4715, 4730-4806, 6200, 10131-10169, 10202-10207, 10851-10855, 11451-11452 | yes: **TRACE** `eqb.on` at major start, after the build (S:10172), after `take_rung` (S:10855) and at S:11451; **ASSERT** on the trace that `on` never rises after S:6200 and is `false` after S:11455; **static check**: the census of `eb.on =` / `eqb.on =` writes (S:4688, 4698, 4709 write `false`; S:6200 the only other). | `z0_at_most_once`, `stay_run_bounded_sharp`, `stay_run_bounded` (via `MajorEqb`) |
| EQ-8 | **Permission.** Which split, which refusals and when `suspect` holds are unconstrained (nondeterministic). Rank is numerical, decided at declared thresholds (EB:21-47). [R for the rank contract] | EB:21-47 | **NOT ASSERTABLE**: it is a permission. | P1 signature choice |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **The split stabilizes**, or the number of hand-offs or refusals is finite.
- ~~**Z0 fires boundedly often.**~~ Promised since the P2 review fix round by EQ-9 (correction
  27): the hand-off turns `on` off (S:4698) and nothing in the loop turns it back on, so Z0 fires
  at most once per solve (`z0_at_most_once`). A liveness theorem that crosses Z0 carries EQ-9 as
  its conformance hypothesis (`MajorEqb`); the bit `suspect` is still unconstrained (EQ-8).
- **The retained rows are exactly independent** (numerical rank, EB:21-47).
- **A lift refusal is rare.**
