# Contract sheet: `EqbSt`, the equality basis (opaque, nondeterministic refresh)

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). P0 APPROVED (2026-12-14); P1 revisions REVIEWED 2026-12-18 (second independent review); EQ-9 added in the P2 review fix
round (2026-12-16, `README.md` correction 27), REVIEWED 2026-12-16 (with corrections 24-34). Abbreviations are in `README.md`; EB =
`include/hven/detail/sqp/equality_basis.h`.

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`.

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

## C++ anchors (verified at `907091f84`)

`drop_row_coordinate_carries`: S:9104-9110. Rebuild-time refuse/refresh/hand-off: S:10263-10284.
Build-time reduce: S:10296-10301 (B1) and S:10334-10339 (B2). `take_rung` recompute:
S:11002-11006. Z0: S:11598-11608. SOC branch: S:11692-11700. Commit lifts: S:12340-12343,
12372-12376. Prox-lift fold: S:12189-12196. Restoration rows: S:7564-7571. Numerical-rank
contract: EB:21-47.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| EQ-1 | **Carry drop is the only seed effect.** Every eqb event that changes the split calls `drop_row_coordinate_carries`. That sets `have_seed := false`, resets the IPQP warm carry and staged seed (engine-internal, inside `QpCtx`), and counts a split change. It does not touch `seed` contents, `x`, `λ` or `Δ`. [R] | S:9104-9110 | yes: **ASSERT** inside the lambda (S:9110): a snapshot of `x`, `λ` and `delta` is unchanged | B1, E1/F2 (`take_rung`), Z0 |
| EQ-2 | **Refresh happens only on a stale rebuild.** The refuse, refresh and hand-off steps at S:10263-10284 run only under `subproblem_is_stale`. A `reduce` failure at the build refuses the basis and drops the carries (S:10296-10301, and the same at B2 S:10334-10339). B2 fires only on a stale major, so both reduce refusals are stale-only, and the model's `a.eqbB` / `a.dropB` (applied in `buildState`'s stale branch) are the build's net effect, B2 included (correction 34). [R] | S:10263-10304, 10334-10339 | yes: **TRACE @ S:10304**: `equality_basis.split_changes` delta and `stale`, per major | B1 (rebuild micro-step), B2 |
| EQ-3 | **Z0 is the one routing effect, and it does not move.** `Z0 := zero_step ∧ eqb.on ∧ eqb.suspect ∧ hand_off_enabled`. Z0 hands off, drops carries, sets `stale := true` and pushes, **with no change to `x`, `λ`, `Δ`, the funnel, `rej` or `counted`**. In production `hand_off_enabled = true`. Only the `HVEN_TESTING` seam `disable_hand_off` changes it (S:11598-11601). [R] | S:11598-11608 | yes: **TRACE**: label `EQB_HANDOFF_ZERO`; **ASSERT @ S:11606**: the frame of the listed fields | Z0; SR-2 class list (P4, `SqpDriverSr2`, proved and REVIEWED 2026-12-17: Z0 is a stay) |
| EQ-4 | **Recompute after a QP failure may only mark the subproblem stale.** At `take_rung`, `recompute_after_qp_failure` returning true sets `stale := true` and drops carries (S:11002-11006). [R] | S:11002-11006 | yes: **TRACE @ S:11006** | E1, F2 |
| EQ-5 | **Commit lift may zero-scatter `λe`.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), UNREVIEWED (bounds re-pin statements, 2026-12-18): sharpened to `EQ_5L`: the committed `λe` is `σ.lift` of the routed answer's `λe` on the dispatch basis, the same deterministic function the probe applies (S:13810); a refused lift is the zero-scatter lift; on a reduced basis the lift runs a `K` solve (`src/sqp/equality_basis.cpp`:1236-1272, `solve_k` :651-684), which moves the backend solve tally. Commit S:12703-12709 (SOC branch S:12672). Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* On commit, `λe := lift(qs.λe)`. A lift refusal leaves the zero-scatter lift and sets `refuse_pending` (S:12340-12343, 12372-12376). Prox-lift failures in the QP are folded into `refuse_pending` after the major (S:12189-12196). [R] | S:12189-12196, 12340-12343, 12372-12376 | yes: **TRACE @ S:12380**: `lift_refusal_sites.commit_lift` delta | C1 (`λ := qs.λ` is "lifted λ", not raw) |
| EQ-6 | **Readers of `reduces`.** `eqb.basis.reduces()` chooses the SOC build branch (S:11692; the reduced branch is out of the SOC sheet). It also chooses the restoration rows restriction `resto_rows` (S:7565), which enables R3 and restricts the probe's `h` (S:8316-8319). [R] | S:7564-7571, 8316-8319, 11692-11700 | yes: **TRACE @ S:11692** and **@ S:7565**: the `reduces()` bit | SOC scope hypothesis; RS-13; SO-2 |
| EQ-7 | **Frame.** No eqb step writes `x`, `λi`, `Δ`, the funnel state, `rej`, `counted`, `qp_failures_in_a_row`, `retry_rungs_used`, `rollback` or `fs`. `λe` is written only through EQ-5. **[R] by the per-field write census of QP-9** (P1, C1): the eqb entry points `refresh_equality_basis`, `hand_off_equality_basis`, `refuse_equality_basis` and `recompute_after_qp_failure` take `st.eqb` and the report, never `st` (S:4790, 4801, 4823, 4888; calls S:10264, 10269, 10281, 10299, 10337, 11002, 11603; `refuse_equality_basis` and the S:11603 hand-off added 2026-12-18 at the second review), so they cannot reach the listed fields; `drop_row_coordinate_carries` (S:9104-9110) writes only `have_seed`, the IPQP carry and a counter | the anchors above | yes: **static check**: the QP-9 census; plus **ASSERT**: snapshot compare around each eqb call site listed in the anchors | P1 (opaque `EqbSt` is sound only with this frame) |
| EQ-9 | **`on` never turns back on inside the loop; Z0 turns it off.** Read through the projection `on` (the code's `eqb.on`), as the conformance `EqbConform` of one major's answers (`SqpDriverStay`): **(rebuild)** the stale rebuild's basis `a.eqbB` is `on` only if the major-start basis was: the refuse (S:10263-10265 → S:4801-4808), the refresh (S:10267-10278 → S:4823-4887, which writes `suspect`, never `on`), the hand-off (S:10279-10283 → S:4790-4797) and the build-time reduce refusal (S:10296-10301) write `on := false` or nothing; **(rung)** `take_rung`'s recompute `a.eqbRung` (S:11002-11006) is `on` only if the post-build basis was: `recompute_after_qp_failure` returns at once unless `eb.on` (S:4891) and `maybe_switch_off_equality_basis` only clears it (S:4776-4785); **(view)** the Z0 reading `a.eqbOn` (`st.eqb.on` at S:11602, read only on a zero step: `&&` short-circuits) is `true` only if the post-build basis is `on`; **(handOff)** Z0's basis `a.eqbZ` is off (`hand_off_equality_basis`, `eb.on = false`, S:4791). The one write of `on := true` is the solve start S:6302, before the loop; no `st.eqb` assignment, rollback or restoration path writes the basis (the restoration shell only reads it, S:7565, 8193, 8228). The B2 reduce refusal (S:10334-10339) fires only on a stale major (B2 needs a non-finite subproblem, and a non-stale major's subproblem already passed the S:10352 guard; `buildState` docstring), so it is part of the stale rebuild's net basis `a.eqbB` and carry drop `a.dropB` (P1 model correction, correction 34, reviewed 2026-12-16; this replaces the P2 reading "not transcribed, an upper bound"). It only clears `on`, so the (rebuild) clause covers it. Consequence: at most one Z0 per solve (`z0_at_most_once`). [R] by this write census | S:4776-4808, 4823-4899, 6302, 10263-10301, 10334-10339, 11002-11006, 11602-11603 | yes: **TRACE** `eqb.on` at major start, after the build (S:10304), after `take_rung` (S:11006) and at S:11602; **ASSERT** on the trace that `on` never rises after S:6302 and is `false` after S:11606; **static check**: the census of `eb.on =` / `eqb.on =` writes (S:4781, 4791, 4802 write `false`; S:6302 the only other). | `z0_at_most_once`, `stay_run_bounded_sharp`, `stay_run_bounded` (via `MajorEqb`) |
| EQ-8 | **Permission.** Which split, which refusals and when `suspect` holds are unconstrained (nondeterministic). Rank is numerical, decided at declared thresholds (EB:21-47). [R for the rank contract] | EB:21-47 | **NOT ASSERTABLE**: it is a permission. | P1 signature choice |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **The split stabilizes**, or the number of hand-offs or refusals is finite.
- ~~**Z0 fires boundedly often.**~~ Promised since the P2 review fix round by EQ-9 (correction
  27): the hand-off turns `on` off (S:4791) and nothing in the loop turns it back on, so Z0 fires
  at most once per solve (`z0_at_most_once`). A liveness theorem that crosses Z0 carries EQ-9 as
  its conformance hypothesis (`MajorEqb`); the bit `suspect` is still unconstrained (EQ-8).
- **The retained rows are exactly independent** (numerical rank, EB:21-47).
- **A lift refusal is rare.**
