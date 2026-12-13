import QpKernelProofs.Farkas
import QpKernelProofs.Descent
import QpKernelProofs.RankCert
import QpKernelProofs.Inertia

/-!
# QpKernelProofs: Lean formalization of the QP-kernel design (exact statements)

Formal statements of design rev8 §11 (the classical two-phase active-set QP kernel), in exact real
arithmetic. No floating-point layer. Every "models the design" statement cites the design section;
code file:line citations come when the kernel code exists. The per-theorem faithfulness
classification, what is not modelled, and the only sanctioned summary wording are in
`QpKernelProofs/README.md`.

* `QpKernelProofs.Farkas` — T6 (Theorem F, rev8 §5.4.3): box-Farkas soundness, the corrected
  equivalence F(ii), and the counterexample to F(ii) as written.
* `QpKernelProofs.Descent` — T2, exact part (rev8 §5.5): Lemma D and the step rule.
* `QpKernelProofs.RankCert` — T1, T3, T4, T5 exact parts (rev8 §5.2): Theorems S, R, G and Lemma B,
  and the counterexample to Lemma B's stated consequence for stored rows with `‖a‖ > 1`.
* `QpKernelProofs.Inertia` — T8 (rev8 §5.5, REP and INV-H; GMSW 1991 §2.4, Lemma 3.2): the
  subspace form of INV-H, its preservation by delete/add/re-impose/append, its equivalence with
  "the reduced Hessian has at most one non-positive eigenvalue", and the necessity of the guard.

Build: `lake build QpKernelProofs`. Axiom audit: `lake env lean QpKernelAxioms.lean`, recorded in
`qp-kernel-axioms.txt`; every audited theorem depends only on `propext`, `Classical.choice`, `Quot.sound`.
-/
