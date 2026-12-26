# CONTRACT SHEET — RANK CERTIFICATE MODULE (`rank_certificate.cpp` @ `61aad73a5`)

STATUS: `certify_rank_sound`, `grow_sigma_sound`, `certify_sigma_min_sound` — proved; the summary
wording is REVIEWED (the groups 9–10 PERMITTED WORDING paragraphs, with the 2026-12-13 note
re-pinning `c_hi` to `61aad73a5`); the per-theorem groups 9–10 faithfulness review is on record
(independent review at `f67159034`, a 19-row per-theorem classification) and was re-scoped on
2026-12-18 (independent review at `ff233ad5b`, which read this sheet: SIGNOFF no, all blockers
wording, applied 2026-12-18; a scoped check of the fixes pending) — both listed under the QP-kernel
README's Independent review records, which with the README's group tables are the only place review
state is recorded (the Lean docstrings carry none). The five η-mutant results (group 13a) — proved (statement
reviewed). `dLoB_sound` (group 14i) — proved (statement reviewed; the groups 14–15 review at
`79475b9bb`). Two `certify_sigma_min` overflow paths and the module's sparse/driver plumbing —
argued, NOT formalized. Term labels follow the `79475b9bb` relabel: NECESSARY only with a named
formalized witness; a term the proof merely consumes is "used by the proof (necessity not shown)".

## WHAT IS PROVED

- The outward-rounded primitives, `Γ(k)`, and the BK-DOT / BK-NRM / BK-ABS kernels return true
  bounds, and `column_norms` returns `ν_k ≥ ‖a_k‖`, `α_F ≥ ‖A‖_F` (`addUp_ge`…`sqrtDn_le`,
  `gammaUp_bounds`, `eDot_ge`, `nrm2_sound`, `sumAbsHi_ge`, `columnNorms_sound`).
- `certify_sigma_min` (S-FP): a DEFINED returned certificate satisfies `σ_lo‖w‖ ≤ ‖Aw‖` for every
  `w` — a true lower bound on `σ_min` (`certify_sigma_min_sound`). Formalized at `a4a67e874`
  (`sigma_body`, `rank_certificate.cpp:181-253` there); it transfers to `61aad73a5` (`:191-269`):
  `git diff a4a67e874 61aad73a5` changes `sigma_body` only in comments and in its refusal (`:245` →
  `:258`, now `!positive_finite_all({e_b, e_g, beta_f, g_f, eta_hi, xi_hi}) || !(eta_hi < 1)`). The
  new acceptance condition implies the old one and every computed value (the `sigma_lo` formula and
  its final `isfinite && > 0` guard included) is unchanged, so every certificate defined at
  `61aad73a5` is defined at `a4a67e874` with the same value. `column_norms` is unchanged.
- `certify_rank` (`rank_body` at `61aad73a5`): `d_lo ≤ ‖a − Ac‖` for EVERY `c`; `d* ≤ d_hi`; and
  `‖c*‖ ≤ c_hi` for the `61aad73a5` formula `c₂ +up ((G_hi /up σ) /up σ) +up (e_r /up σ)`
  (`certify_rank_sound`). For the predecessor `a4a67e874` formula (divisor `σ ×dn σ`),
  `chi_term_wrong_sign` proves the term negative; a valid reading with `c_hi < 0` was exhibited
  numerically and reproduced on the C++.
- `grow_sigma` (finite-σ branch): the σ update returns a true lower bound given true inputs
  (`grow_sigma_sound`, `certify_rank_grow_sound`); with the corrected `c_hi`, the checks
  `d_lo > 0`, `c_hi ≥ 0`, `σ_new > 0` are liveness filters only (not load-bearing for soundness).
- `pivot_body`: `d_lo_B ≤ ‖a − Ac‖` for EVERY `c` — Lemma B's executable form (`dLoB_sound`).
- The five dropped-η mutants (group 13a): R-er-eta REMOVABLE on every input
  (`rhat_err_le_eRNoEta`, `certify_rank_sound_eRNoEta`); R-G-eta REMOVABLE (`gHi_noEta_sound`,
  `certify_rank_sound_gHiNoEta`); B-H-eta REMOVABLE for the `‖Aᵀp‖ ≤ H_hi` bound only
  (`hHi_noEta_sound`); S-eG-eta REMOVABLE unconditionally (`frob_D_le_eGNoEta`,
  `certify_sigma_min_sound_eGNoEta`); S-eB-eta REMOVABLE for DEFINED certificates
  (`frob_E_le_eBNoEta_or`, `certify_sigma_min_sound_eBNoEta`). These classify the terms; the
  SHIPPED formulas keep all five terms and are the ones proved sound. By contrast the `N·η` terms
  in `e_dot` and `nrm2_hi` are NECESSARY (`eDot_needs_eta`, `nrm2Hi_needs_eta`): dropping them
  breaks soundness.

## UNDER WHICH HYPOTHESES

- MODEL SCOPE: binary64 round-to-nearest-even with gradual underflow and an UNBOUNDED exponent
  (no overflow). Every theorem applies to a real execution ONLY when no floating-point operation
  overflows. FPModel.fl64 reads an overflow-aware result off the model's own fl, and
  fl64_eq_of_finite holds by unfolding it. Neither connects FPModel to IEEE binary64: that a finite
  binary64 result equals the unbounded-exponent one is a modelling premise (IEEE 754's definition of
  overflow), not a Lean theorem. The theorems take no no-overflow argument; the FpModel, FpSigma and
  FpRank docstrings state the scope. The laws assume the `FpEnvGuard` preconditions —
  round-to-nearest, FTZ/DAZ CLEARED, no traps — and are false under flush-to-zero /
  denormals-are-zero.
- Dimension caps: `certify_rank_sound` needs `n ≤ 2²⁶`, `m + 1 ≤ 2²⁶`; `certify_sigma_min_sound`
  needs `m·m, n·m, n + 1 ≤ 2²⁶`; `dLoB_sound` needs `n, m ≤ 2²⁶`. Beyond the caps `Γ` is NaN and
  the code's behaviour is UNDEFINED — not covered by any theorem.
- Finiteness: `a`, `ĉ` finite doubles (`certify_rank_sound`); entries of `X̂` finite doubles
  (`certify_sigma_min_sound`; neither theorem has a hypothesis on `A`'s entries — they hold for any
  real `A`, and the code refuses non-finite entries anyway, `finite_view`); `a`, `p` finite doubles
  (`dLoB_sound`).
- σ input: finite `0 < σ ≤ σ_min(A)` (the `m = 0`, `σ = +∞` branch is NOT modelled); `dLoB_sound`
  takes `σ ≤ σ_min(A)` in the form `∀ v, σ‖v‖ ≤ ‖Av‖`.
- Norm inputs: `κ ≥ 0` bounding the column norms and `α_F ≥ ‖A‖_F` (`certify_rank_sound`);
  `α_F ≥ ‖A‖_F` (`certify_sigma_min_sound`, `dLoB_sound`).
- A least-squares solution `c*` with `Aᵀ(a − Ac*) = 0` exists (supplied normal-equations
  hypothesis; `certify_rank_sound` and `dLoB_sound`).
- `ν_p > 0` (`dLoB_sound`; the adopted hypothesis — true by construction since
  `ν_p = nrm2_hi(p) > 0`, `fp_outward.cpp:140`; `p = 0` reaches the division but then the
  numerator is nonpositive and `d_lo_B` is trivially valid).
- `grow_sigma_sound` needs only: `d_lo ≤ d*`, `‖c*‖ ≤ c_hi`, `0 < σ ≤ σ_min(A)`.
- Accumulation loops are the SERIAL `s += q` loops as written (first addition into `0.0` exact);
  reassociated or vectorized accumulation is outside every proof.
- CAVEAT (argued, not proved): two `certify_sigma_min` overflow paths still return a defined
  certificate — a `+∞` second arm of `xi_hi`'s `min`, and the final `div_dn` returning
  `pred(+∞) = DBL_MAX`. Both are argued sound by monotonicity only; the code at `61aad73a5` also
  argues the second cannot arise (`xi_hi ≥ sqrt_up(η)`, `rank_certificate.cpp:261-263`).

## WHAT THE CODE MUST GUARANTEE

- Every entry point runs under `FpEnvGuard` (`fp_outward.cpp:58-71`): round-to-nearest-even,
  FTZ/DAZ cleared, no traps. Without it the model's error laws do not hold.
- VALIDATION rejects what the theorems exclude: dimensions beyond the `2²⁶` caps above (NaN `Γ`),
  non-finite `a`/`ĉ`/`X̂`/`p` where finiteness is hypothesized, and a non-positive or non-finite
  `σ` input.
- The `isfinite` refusals on reported quantities stay: they are what confines the unproved
  overflow behaviour to the two argued paths; the fix's `positive_finite_all` refusals at
  `61aad73a5` only narrow valid outputs and must be kept.
- The `c_hi` formula stays the `61aad73a5` one — `(G_hi /up σ) /up σ` sequential divisions; the
  `σ ×dn σ` divisor is a proved (and reachable) defect. `d_lo` must use `ρ_lo` (not `ρ_hi`) — the
  lower direction is what the proof consumes (necessity not shown by a formalized witness, and no
  theorem covers a `ρ_hi` variant: keep `ρ_lo`).
- Serial accumulation order, exactly the transcribed operation sequence (each primitive is pinned
  to its `FO.cpp`/`RC.cpp` line); no fma substitution, no reordering.
- The `N·η` terms in `e_dot` and `nrm2_hi` are NECESSARY (formalized witnesses `eDot_needs_eta`,
  `nrm2Hi_needs_eta`) — never dropped. The five η terms proved
  removable stay in the shipped formulas; removal would be sound only under each mutant theorem's
  own conditions (B-H-eta: the `H_hi` bound only; S-eB-eta: defined certificates only) and is not
  licensed by this sheet.
- `nrm2_lo`'s two clamps: removable for soundness — argued (the `nrm2Lo_le` docstring,
  `FpKernels.lean`); `nrm2Lo_le` covers the clamped form only — and they prevent NaN: keep them.
- σ certification chain: callers must supply `σ` only from a certified source
  (`0 < σ ≤ σ_min(A)`); `grow_sigma`'s own checks are liveness, not a safety net.

## PO-L2a — rF's streamed `σ_lo` (group 16; NO C++ rF AT THE PIN)

*Added 2026-12-14, G16 review fix round.* STATUS: REVIEWED 2026-12-14 (group 16a–16c; independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`); the re-review's permitted wording is installed in the README's group-16 section.
`rank_certificate.cpp` @ `61aad73a5` contains S-FP, R-FP, G-FP and B-FP but NO rF stream: these
rows GATE the rF code to be written, like the descent sheet. The theorems are CONDITIONAL SCHEMAS
(PROCESS rule 3) — `po_l2a_guarded_sound` / `po_l2a_guarded_concrete` (`BandFp.lean`); the
UNGUARDED `po_l2a_sound` is not an executable contract (its `σ_lo` may be `≤ 0`, witness
`streamSigmaLo_unguarded_neg`, a LOGICAL COUNTERMODEL). Consistency models:
`po_l2a_guarded_consistent`, `po_l2a_guarded_concrete_consistent` (`G16Models.lean`).

"Assertable" = a runtime check or a validation the C++ can state; "not assertable" = an exact
(analytic) fact or an operation-shape requirement the code cannot check about itself, with the
test that stands in for it. Rows L1–L8 map the theorems' hypotheses; rows L9–L17 are the review's
implementation requirements (the C++ work order); rows L18–L21, added 2026-12-21, treat the bound of
`‖B⁻¹‖_F²` that is stored with `σ_lo`.

| # | Row | Lean source | Class | Assertable? | Assert / test shape |
|---|---|---|---|---|---|
| L1 | Run under `FpEnvGuard`: RNE, gradual underflow, FTZ/DAZ CLEARED, no traps; restore on exit | `M : FPModel` | model axiom | assertable | inside the guard: `fegetround() == FE_TONEAREST` and FTZ/DAZ bits clear (debug assert); test: enter with FTZ/DAZ set, the guard must clear them and the subnormal row (L15) must still pass |
| L2 | Serial operation order exactly as transcribed; no contraction, reassociation, vector reduction, reciprocal rewrite or FMA | `sqStreamFrom`, `dotFl`, `rowResidFl` | model axiom (transcription) | not assertable | build: the TU compiled without fast-math / contraction / FMA; test: bit-exact replay of the review's one-row check (L15) |
| L3 | Term cap `m + 1 ≤ 2²⁶` (the diagonal `fl(dot − 1)` has `m + 1` terms) | `hm` of `po_l2a_guarded_concrete`, `rowResidFl_err` | code-checkable guard | assertable | `if (m + 1 > (1u << 26)) return UNRESOLVED;` (Γ is NaN beyond it) |
| L4 | Componentwise residual error: off-diagonal `\|r̂_jk − (Bᵀẑ_j)_k\| ≤ E_dot(m, P_jk)`; DIAGONAL `r̂_jj = fl(dot − 1)` with `E_dot(m + 1, P_jj)` | `herr`; discharged by `rowResidFl_err` | analytic reading invariant (discharged for the design's residual) | not assertable | the diagonal reading MUST use `e_dot(m + 1, ·)` and `P_jj` with the `+1`; test: exact-rational oracle residual `≤ ê` per entry, including a diagonal-cancellation case (`dot ≈ 1`) |
| L5 | `P_jk ≥ Σ_l \|B_lk ẑ_jl\|`, `+ 1` on the diagonal | `hP` | analytic reading invariant | not assertable | compute as the outward `dot_hi(\|B_·k\|, \|ẑ_j\|)` (`+up 1` on the diagonal); test: oracle sum `≤ P_jk` |
| L6 | `a_j ≥ ‖r̂_j‖`, `b_j ≥ ‖ê_j‖`, `ξ_j ≥ ‖ẑ_j‖` from the proved upper norm kernel | `ha`, `hb`, `hξ`; `nrm2_sound` | analytic reading invariants | not assertable (exact norms); finiteness of the entries IS assertable | compute each with `nrm2_hi` (BK-NRM) over finite doubles; test: oracle norm `≤` reading |
| L7 | The guarded conversion's four tests (L12–L14 and the final L16) all pass | `hσ` | code-checkable guard | assertable | see L12–L16 |
| L8 | Empty nucleus `m = 0` | not a hypothesis (the theorem refuses: `ξ_acc = 0`) | code-checkable | assertable | explicit `if (m == 0)` branch; other rank paths use `σ = +∞`; choose and document the convention — the theorem covers only refusal |
| L9 | Row reading `r_j = add_up(a_j, b_j)` | `rowReading_ge` | operation shape | not assertable | test: L15's row reading `0x1.bb67ae8584cacp-536` |
| L10 | Accumulator updates `ρ_acc = add_up(ρ_acc, mul_up(r_j, r_j))`, `ξ_acc = add_up(ξ_acc, mul_up(ξ_j, ξ_j))`, from `0.0`, ONLY `mul_up` then `add_up` (never `mul_dn`) | `sqStreamFrom_ge`, `sqStream_ge_sum_sq` | operation shape | not assertable | test: reading `x = η`: `mul_up(η, η) = η`, accumulator `2η > 0` (a `mul_dn` would give `−η`) |
| L11 | Refuse non-finite inputs and intermediates (`a_j`, `b_j`, `ξ_j`, `r_j`, `ρ_acc`, `ξ_acc`) | outside the model (no-overflow scope) | code-checkable guard | assertable | `if (!std::isfinite(x)) return UNRESOLVED;` at each; test: an overflowing `ξ_acc` must end UNRESOLVED |
| L12 | `ξ_acc > 0` | `streamSigmaLoGuarded` test 1 | code-checkable guard | assertable | `if (!(xi_acc > 0.0)) return UNRESOLVED;` (NaN-refusing form) |
| L13 | numerator `1 −dn sqrt_up(ρ_acc) > 0` | test 2 | code-checkable guard | assertable | `if (!(num > 0.0)) return UNRESOLVED;` |
| L14 | `sqrt_up(ξ_acc)` finite and `> 0` | test 3 (never fires in the model; in binary64 it is the finiteness test) | code-checkable guard | assertable | `if (!(std::isfinite(d) && d > 0.0)) return UNRESOLVED;` |
| L15 | Edge test, binary64 one-row check (review; reproduced in a Python transcription) | documented in `BandFp.lean` group 16c — not a Lean theorem | test oracle | — | `B = X̂ = [1]`: `ρ_acc = 14η`, `ξ_acc = 0x1.0000000000006p+0`, `σ_lo = 0x1.ffffffffffff6p-1`, the final guard passes |
| L16 | **errata G16 (binding)**: final `σ_lo = div_dn(num, sqrt_up(ξ_acc))` finite and STRICTLY POSITIVE, else UNRESOLVED | `streamSigmaLoGuarded` test 4; `streamSigmaLoGuarded_refuses` | code-checkable guard | assertable | `if (!(std::isfinite(sigma_lo) && sigma_lo > 0.0)) return UNRESOLVED;` — the pattern of `rank_certificate.cpp:264-266` @ `61aad73a5`; test: `ξ_acc = +∞` gives `div_dn(num, +∞) = pred(0) = −η` unguarded and must end UNRESOLVED |
| L17 | Compute `K := σ_up /up σ_lo` and issue BAND only AFTER L16 | `band_window` needs `0 < σ_lo` (`band_untied_refuted`) | code-checkable (control flow) | assertable | `assert(sigma_lo > 0.0)` before forming `K`; test: no BAND verdict with `σ_lo ≤ 0` |
| L18 | Bound of the inverse: `Φ_hi = div_up(div_up(1.0, sigma_lo), sigma_lo)`, computed after L16; finite and `> 0`, else UNRESOLVED. No factor `m`: the reading proves `σ_lo·‖B⁻¹‖_F ≤ 1` | `po_l2a_phi`, `frobConvert_sound` (`PhiConvert.lean`) | operation shape + code-checkable guard | assertable (the guard) | `if (!(std::isfinite(phi_hi) && phi_hi > 0.0)) return UNRESOLVED;`; never divide by `sigma_lo * sigma_lo`, which can underflow; tests: `σ_lo = 1` gives `0x1.0000000000002p+0`, `σ_lo = 2⁻⁵¹²` must end UNRESOLVED |
| L19 | `Φ_hi` is stored as its own number and never formed again from a stored `σ_lo`. A lower bound that proves only `σ_lo ≤ σ_min(B)` (the dense reading, triangular factors) is converted with the factor: `(m /up σ_lo) /up σ_lo` | `frobConvert_needs_frob`, `r1Convert_sound`, `all_slack_certificate` | operation shape | not assertable | test: the all-slack basis of dimension `m` stores `σ_lo = 1` and `Φ_hi = m` |
| L20 | At most one stored entry for each row and column. The order of the entries in a column is free: the error bound of L4 does not depend on it | `rowResidOrd_err`, `po_l2a_phi_ordered` | code-checkable precondition | assertable | refuse a matrix with a repeated entry before the reading; test: a column stored in descending order of rows |
| L21 | Basis from its nucleus: `Φ = add_up(mul_up(add_up(1, mul_up(ν, ν)), Φ₁₁), s)`, then `σ_lo = div_dn(1.0, sqrt_up(Φ))`, both finite and `> 0` | `nucleusConv_sound` (`LuCert.lean`), `sigmaOfPhi_sound`, `Refresh.Step.nucleusRows` | operation shape + code-checkable guard | assertable (the guard) | as L18; test: exact oracle `‖B⁻¹‖_F² ≤ Φ` for a basis with slacks |

Counts: 21 rows — 13 assertable (L1, L3, L7, L8, L11–L14, L16–L18, L20, L21); 7 not assertable,
each with its stand-in test (L2, L4, L5, L6, L9, L10, L19); 1 test oracle (L15).
