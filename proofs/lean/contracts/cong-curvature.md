# CONTRACT SHEET — CONG-FP, THE MODE-A SWAP CURVATURE BOUND (PO-1(a), groups 14k/16b/16c; C++ module not yet written)

*Added 2026-12-14, G16 review fix round.* STATUS: `cong_err`, `congLam_le`, `cong_fp_sound`
(group 14k) — proved (statement reviewed at `79475b9bb`, as a CONDITIONAL COMPONENT); group 16b
(`congEy_ge`, `cong_fp_constructed`) and group 16c (`cong_fp_constructed_stored`, `congZhi_ge`,
consistency models) — REVIEWED 2026-12-14 (independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`). The re-review's updated permitted
wording is installed in the README's group-16 section. There is no code pin: no C++ CONG
procedure exists at `61aad73a5`, and these rows GATE the module to be written. Every headline
theorem here is a CONDITIONAL SCHEMA (PROCESS rule 3): it covers no C++ procedure and proves no
implementation-to-exact-object mapping. Consistency models: `cong_fp_constructed_consistent`,
`cong_fp_constructed_stored_consistent` (`G16Models.lean`; their unexercised regimes are listed
there).

## WHAT IS PROVED

- With `ŷ_i := fl((Sᵀπ̂_p)_i)` (plain serial dots), `ê_i := E_dot(m, P_i)`,
  `e_y := ((ν_S ×up β) ×up ρ_π) +up Σup_i ê_i`, `D := 1 +up (z_hi +up e_y)` and
  `λ′_lo := (λ_lo /dn D) /dn D`: `λ′_lo·‖x‖² ≤ xᵀ(GᵀM_sG)x` for every `x`, `G = msG y q`,
  `y = Sᵀ(B⁻ᵀe_p)` (`cong_fp_constructed`). No residual `e_y` hypothesis remains (`congEy_ge`).
- With the STORED vector `w` (`ŷ` with entry `q` = `fl(ŷ_q + 1)`) and a reading `z_w ≥ ‖w‖`, the
  errata-G20 `z_hi := z_w +up ((2u ×up |w_q|) +up η)` encloses the exact `‖ŷ + e_q‖`
  (`congZhi_ge`), and the bound above holds with it (`cong_fp_constructed_stored`). The formula
  is adopted as design erratum G20 (2026-12-14): `z_hi := z_w +up ((2u ×up |w_q|) +up η)` on the STORED vector, `w_q = fl(ŷ_q + 1)`; a tighter addition-specific enclosure via `fl_add_err` exists and is a possible later tightening, not implemented.

## THE ROWS

"Assertable" = a runtime check or validation the C++ can state; "not assertable" = an exact
(analytic) fact or an operation-shape requirement, with the test that stands in for it. Rows
C1–C13 map `cong_fp_constructed`'s hypotheses (the review's table); rows C14–C23 are the review's
implementation requirements (the C++ work order).

| # | Row | Lean source | Class | Assertable? | Assert / test shape |
|---|---|---|---|---|---|
| C1 | RNE binary64, gradual underflow, no overflow; `FpEnvGuard` (FTZ/DAZ cleared, no traps) | `M : FPModel` | model axiom | assertable (environment) | inside the guard: rounding mode RNE and FTZ/DAZ clear (debug assert); test: entry with FTZ/DAZ set is cleared |
| C2 | `m ≤ 2²⁶` | `hm` | code-checkable guard | assertable | `if (m > (1u << 26)) return UNDEFINED;` |
| C3 | `B` nonsingular | `hB` | analytic assumption | not assertable | supply only from certified rank evidence (a defined S-FP / PO-L2a certificate); test: the caller path never reaches CONG without one |
| C4 | `P_i ≥ Σ_l \|S_li π̂_l\|` | `hP` | analytic reading invariant | not assertable | compute as the outward absolute-product sum `dot_hi(\|S_·i\|, \|π̂\|)`; test: exact-rational oracle `≤ P_i` |
| C5 | `0 ≤ λ_lo` | `hlam0` | code-checkable guard (G17; the CALLER's — `congLam` is total) | assertable | `if (!(lam_lo >= 0.0 && std::isfinite(lam_lo))) return UNDEFINED;` BEFORE either division |
| C6 | `λ_lo ≤ λ` | `hlamle` | analytic assumption | not assertable | `λ_lo` only from the tracked certified curvature reading; test: oracle eigenvalue `≥ λ_lo` |
| C7 | `λ` a true curvature bound for the exact `M_s` | `hM` | analytic assumption | not assertable | as C6 (it is what C6's reading certifies) |
| C8 | EXACT pivot `y_q ≠ 0` | `hq` | analytic assumption | not assertable (a rounded `ŷ_q ≠ 0` does not imply it) | needs certified basis/rank reasoning (e.g. `\|ŷ_q\| > e_y`, which with `congEy_ge` implies `y_q ≠ 0` — NOT formalized here); test: near-zero pivot cases |
| C9 | `0 ≤ ν_S`, `0 ≤ β` | `hνS0`, `hβ0` | code-checkable guards | assertable | `if (!(nu_s >= 0.0 && beta >= 0.0)) return UNDEFINED;` (with finiteness) |
| C10 | `ν_S ≥ ‖Sᵀ‖₂` | `hνS` | analytic assumption | not assertable | from a proved upper norm kernel (e.g. Frobenius via `nrm2_hi`); test: oracle operator norm `≤ ν_S` |
| C11 | `β ≥ ‖B⁻¹‖₂` | `hβ` | analytic assumption | not assertable | from a certified source (e.g. `1/σ_lo` rounded up from a DEFINED `σ_lo`); test: oracle |
| C12 | `ρ_π ≥ ‖Bᵀπ̂_p − e_p‖` | `hρ` | analytic reading invariant | not assertable | computed residual + BK-DOT error, as rows L4/L6 of `rank-certificate.md` (the diagonal `fl(dot − 1)` with the `m + 1` bound); test: oracle residual |
| C13 | `z_hi ≥ ‖ŷ + e_q‖` for the EXACT unrounded `ŷ + e_q` | `hz` (or `hzw` + `congZhi` in `cong_fp_constructed_stored`) | analytic reading invariant | not assertable | `nrm2_hi` of the STORED vector does NOT qualify alone (C19); test: a case where `fl(ŷ_q + 1)` rounds |
| C14 | `ŷ_i` by the specified plain serial dot `s = 0; s += S_li·π̂_l` | `dotFl` in `cong_fp_constructed` | operation shape | not assertable | build without contraction / FMA / reassociation; test: bit-exact replay |
| C15 | Valid outward `P_i` and `E_dot(m, P_i)` values | `hP`, `eDot` | operation shape | not assertable | `e_dot(m, P_i)` exactly as `FO.cpp:129-131`; test: oracle per-entry error `≤ ê_i` |
| C16 | Component errors aggregated by serial `add_up` ℓ1 summation `Σup_i ê_i` | `sumUpList`, `congEy_ge` | operation shape | not assertable | serial `s = add_up(s, ê_i)` from `0.0`; test: `k > 1` oracle (ℓ1 dominance) |
| C17 | `e_y := (ν_S ×up β) ×up ρ_π`, then `+up` the dot-error aggregate | `congEy` | operation shape | not assertable | exactly that association, all `mul_up`/`add_up`; test: oracle `‖y − ŷ‖ ≤ e_y` |
| C18 | Refuse non-finite inputs and intermediates (`ν_S`, `β`, `ρ_π`, `P_i`, `ê_i`, `e_y`, `z_hi`) | outside the model (no-overflow scope) | code-checkable guard | assertable | `if (!std::isfinite(x)) return UNDEFINED;` at each |
| C19 | `z_hi` encloses the exact `ŷ + e_q`, INCLUDING the rounding of `ŷ_q + 1` | `cong_fp_constructed_stored`, `congZhi_ge` (errata G20 formula) | operation shape (G20 adopted 2026-12-14) | not assertable | `z_hi = add_up(nrm2_hi(w), add_up(mul_up(2u, \|w_q\|), η))` with `2u = 2⁻⁵²`, `η = 2⁻¹⁰⁷⁴`; test: `ŷ_q` with `fl(ŷ_q + 1) ≠ ŷ_q + 1` |
| C20 | `D = 1 +up (z_hi +up e_y)` finite and `> 0` | `congLam` (positivity is derived in `congLam_le`) | code-checkable guard | assertable | `if (!(std::isfinite(D) && D > 0.0)) return UNDEFINED;` |
| C21 | Two SEQUENTIAL `div_dn`: `λ′_lo = div_dn(div_dn(λ_lo, D), D)` — never a division by a rounded square | `congLam` (general transcription rule (i)) | operation shape | not assertable | code review; test: a case where `D ×dn D` would underflow / mis-round |
| C22 | If `λ′_lo` is to remain a positive-definiteness certificate, refuse a non-positive or non-finite result | not in the theorems (they prove the lower bound for any sign) | code-checkable guard | assertable | `if (!(std::isfinite(lam_new) && lam_new > 0.0)) return UNDEFINED;` (a down-rounded underflowing quotient is `pred(0) = −η`) |
| C23 | Certified sources for `B` nonsingularity, `β`, `ν_S`, `ρ_π`, `λ_lo ≤ λ`, and the exact pivot fact | C3, C6–C8, C10–C12 | analytic assumptions | not assertable | the caller documents each source; integration test: CONG only after a defined rank certificate |

Counts: 23 rows — 7 assertable (C1 as an environment check; C2, C5, C9, C18, C20, C22), 16 not
assertable, each with its stand-in test or required source (C3, C4, C6–C8, C10–C17, C19, C21,
C23).
