# QpKernelProofs: exact-arithmetic cores of the QP-kernel design

Lean 4 (mathlib) formalization of the exact statements of the QP-kernel design "rev8" (a classical
two-phase active-set QP kernel with certified working-set decisions), §11 items T1–T6 and T8. Every
quantity is an exact real and every comparison exact; no floating-point layer is modelled. Each
modelling statement cites the design section it models (the kernel code does not exist yet, so there
are no file:line citations).

## Permitted summary

This is the only sanctioned wording for citing these results:

> Lean proves the abstract exact-real cores of Theorems S, R, G, Lemma B, F(i), corrected F(ii), Lemma D, the ideal step-rule safety properties, and the second-order REP/INV-H invariant. It also formally refutes rev8 F(ii) without ordered sides and rev8's stated Lemma B consequence. Executable floating-point, decoding/accumulator, stored-step, and concrete-factorization correctness are not yet formalized.

## Files

| File | Design | Content |
|---|---|---|
| `Farkas.lean` | §5.4.3, §11 T6 | Form A verifier (exact), Theorem F(i), T6(a), corrected F(ii), F(ii) counterexamples |
| `Descent.lean` | §5.5, §11 T2 (exact part) | Lemma D, the four-branch step rule and its properties |
| `RankCert.lean` | §5.2, §11 T1, T3, T4, T5 | Theorems S, R, G, Lemma B, Lemma B consequence counterexample |
| `Inertia.lean` | §5.5 (REP, INV-H), §11 T8 | Inertia invariant in subspace and eigenvalue form, REP transitions |

## Per-theorem classification

Classifications are those of the independent faithfulness review (CONDITIONAL PASS for the abstract
exact-real cores). FAITHFUL = the Lean statement is the design's exact statement. FAITHFUL WITH STATED
CAVEAT = faithful under the caveat listed. REFUTED = a design statement shown false by a proved
counterexample.

| Lean name | Design | Classification | Caveat |
|---|---|---|---|
| `theoremS` | §5.2 Theorem S | FAITHFUL | — |
| `theoremR1`, `theoremR2`, `theoremR3` | §5.2 Theorem R | FAITHFUL | `c` arbitrary; R3 for any `c*` with `A c* = P a` |
| `theoremG_sq`, `theoremG` | §5.2 Theorem G | FAITHFUL WITH STATED CAVEAT | explicit `σ ≥ 0`; hypot form `σs/√(σ²+s²)` |
| `sigmaLB_of_grown`, `sigmaLB_mono` | §5.2 (after G-FP) | FAITHFUL WITH STATED CAVEAT | abstract monotonicity; actual pin matrices not instantiated |
| `lemmaB` | §5.2 Lemma B | FAITHFUL | `σ > 0` |
| `lemmaB_consequence` | §5.2 (after B-FP) | FAITHFUL | cite only the corrected bound `d* ≥ τ(1 − ‖a‖/2)` |
| `lemmaB_consequence_counterexample` | §5.2 (after B-FP) | FAITHFUL; REFUTES rev8's consequence | rev8's `d* ≥ τ/2` is false for `1 < ‖a‖ ≤ 1.01` (liveness loss: BAND, not a false INDEPENDENT) |
| `theoremF_i` | §5.4.3 Theorem F(i) | FAITHFUL WITH STATED CAVEAT | exact-real Form A only, not the decoder/accumulator routine |
| `T6a` | §11 T6(a) | FAITHFUL | over `ℝ` rather than an arbitrary ordered field; `ρ ≥ 0` not needed |
| `theoremF_i_posed` | §5.4.3 F(i), "the QP as posed" | FAITHFUL WITH STATED CAVEAT | V0 validity and the finite-width evaluation not modelled |
| `theoremF_ii_corrected` | §5.4.3 F(ii), corrected | FAITHFUL WITH STATED CAVEAT | requires ordered PROCESSED sides `l'_j ≤ u'_j` |
| `theoremF_ii_counterexample_certified`, `theoremF_ii_counterexample_not_certified` | §5.4.3 F(ii) | FAITHFUL; REFUTE rev8 F(ii) as written | V0 does not reject `l > u` |
| `farkas_completeness_needs_nonempty_box` | (not claimed by rev8) | — | Farkas completeness would also need `l ≤ u` |
| `lemmaD_identity`, `lemmaD_bound` | §5.5 Lemma D | FAITHFUL | `H` symmetric |
| `lemmaD_a_*`, `lemmaD_b_*`, `lemmaD_c_*`, `lemmaD_d*` | §5.5 Lemma D (a)–(d) | FAITHFUL WITH STATED CAVEAT | D(b) tail and D(c) on `α ≥ 0` (the `_needs_nonneg` lemmas show why) |
| `stepRule`, `stepRule_nonneg`, `stepRule_zero_toBlocker`, `stepRule_certified`, `stepRule_branch_d`, `stepRule_unbounded` | §5.5 step rule | FAITHFUL WITH STATED CAVEAT | under `StepInputs.Admissible`, including `κ_lo > 0 ⇒ α_c ≥ 0` |
| `stepRule_descent` | §5.5 + Lemma D | FAITHFUL WITH STATED CAVEAT | ideal real step `x + αd`, true slope/curvature bounds assumed |
| `atMostOneNonpos_of_posDef_hyperplane`, `AtMostOneNonpos.mono`, `Rep.invH` | §5.5 INV-H proof (a), (b); §11 T8(a), (b) | FAITHFUL | — |
| `Rep.delete`, `Rep.add`, `Rep.reimpose`, `Rep.append`, `invH_after_delete_then_add` | §5.5 IC2–IC4; §11 T8(c) | FAITHFUL WITH STATED CAVEAT | abstract subspace transitions only; no reachability theorem |
| `card_nonpos_eigenvalues_le_one_iff`, `reducedHessian_isSymmetric`, `atMostOneNonpos_reduced_iff`, `invH_iff_reducedHessian`, `Rep.reducedHessian_nonpos_le_one` | §5.5 INV-H (eigenvalue wording) | FAITHFUL | reduced Hessian = compression `P_N H|_N` (`ZᵀHZ` for orthonormal `Z`) |
| `delete_while_carried_breaks_invH` | §5.5 deletion guard | FAITHFUL | shows the guard is necessary |

## Not modelled

- All floating-point layers: S-FP, R-FP, G-FP, B-FP, SCALE (T16), outward rounding, the absolute
  underflow terms, Claim OUT and the T15 axioms.
- §11 T6(b): binary64 decoding, V0 validation (`kInvalidInput`), the `< 2³¹` dimension limits and the
  68/104-limb accumulators' non-overflow — the theorems concern the exact-real specification `formA`.
- The stored step: AXPY, clamping and snaps, Claim AX, `CERT`, Theorem D-FP. Step-rule results concern
  the ideal point `x + αd`, and the bounds `γ_hi`, `κ_hi` are hypotheses.
- A lower curvature bound `κ_lo ≤ κ`, so the `LineMinimizer` label is not justified here.
- The concrete TQ/Cholesky representation and its updates; REP is abstract (`R ≤ N`, positive definite
  on `R`, `dim N ≤ dim R + 1`).
- The stationarity/multiplier half of GMSW's "delete only at a minimizer" (Gill, Murray, Saunders &
  Wright, SIAM Review 33, 1991, §2.4, Lemma 3.2). Only the second-order half — nothing carried,
  `N = R` — is the deletion guard.
- §11 T7 and T9–T16 (apart from incidental exact lemmas).

## Build and axiom audit

From `proofs/lean`:

```
lake build QpKernelProofs
lake env lean QpKernelAxioms.lean
```

The audit output is recorded in `qp-kernel-axioms.txt`. Every audited theorem depends only on
`propext`, `Classical.choice` and `Quot.sound`, the same three axioms the other Lean libraries here
admit. The tree has no `sorry`, no `admit` and no new axioms. When a theorem is added or renamed,
extend `QpKernelAxioms.lean` and regenerate the recorded output.
