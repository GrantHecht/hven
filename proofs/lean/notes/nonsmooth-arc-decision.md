# Nonsmooth-composite module: arc vs. ray — the decision (2026-12-14)

**Decision: the expansion predicate is defined along PARABOLIC ARCS
`t ↦ x + t·d + (t²/2)·w` from the start; a ray is the `w = 0` case.**
This is the lead's condition 1; the investigation below is the written
justification, from the SOC code as it actually ships at `f651ed1f8`
(the anchored files are byte-identical at this branch's HEAD; verified by
`git diff f651ed1f8 HEAD` on every file cited).

## What the SOC code actually constructs

**SQP engine.** The second-order correction re-solves the QP with only the
rhs shifted by the quadratic constraint residual
(`include/hven/detail/sqp/globalization/soc.h:41-48`):

    be_soc = -cE(x) - (cE(x+p) - cE(x) - Je p),

active inequality rows likewise. The committed SOC trial is

    mj.x_soc = st.x + mj.qs_soc.x;   // NOT x_trial + qs_soc.x
                                     (src/sqp/sqp_solver.cpp:11652)

i.e. `x_soc = x + d_soc` where `d_soc` solves the shifted QP. Writing
`d_soc = p + s`, the shift that produces `s` is exactly the second-order
residual `c(x+p) − c(x) − Jp = O(‖p‖²)`, so `s` is second order in the
rejected step `p`: the SOC trial is `x + p + s` with `‖s‖ = O(‖p‖²)`.
The acceptance (`soc_ctx` at `sqp_solver.cpp:11658-11676`) judges this
single point against the UNCHANGED model decrease `pred_df` of the
original step `p`. The asymptotic question this certificate family must
eventually answer — is the corrected trial accepted when the uncorrected
one Maratos-fails — therefore quantifies over the scaling family of such
trials, `t ↦ x + t·p + t²·(s/‖p‖²-scaled)`. **No single direction `d`
makes this family a ray through `x`:** for small `t` the family's points
leave every fixed ray at second order, and the second-order coefficient
of `φ` along the family picks up the first-derivative term `∇φ·w` that a
ray cannot represent. A ray-only predicate could state the SOC trial
only as an isolated point, with no expansion to govern it.

**IPM engine.** `include/hven/detail/ipm/globalization/soc.h:110-121`:
the corrected direction is fraction-to-boundary scaled and the FULL
backtrack re-runs on it. Each corrected trial family is a ray in the
*corrected* direction `d + Δ` — but `Δ` is the accumulated correction,
second order against the original `d`, so the statement that relates the
corrected ray's acceptance to the original step's model again needs the
perturbation term `w` in the expansion's second coefficient. The ray
case is recovered inside the arc predicate (`w = 0`), so nothing the IPM
side needs is lost.

## Where rays DO suffice — and stay available

The certificate itself (SR-5) is explicitly a straight-line object:
`include/hven/detail/sqp/globalization/second_order_certificate.h:19-24`
defines REFUTE's composite second directional derivative "along the
straight line", and the confirmation probes evaluate `h(x + t·d)` at
`t = 4t₁, 2t₁, t₁` (`src/sqp/globalization/second_order_certificate.cpp:682-720`)
— rays, as is the escape search (`x + t·d`, doubling `t`). File 4's
REFUTE/probe/escape statements are therefore stated at `w = 0`.

## Cost of the arc form in files 1–3: zero

The predicate is one-variable: `HasRightExpansionAt ψ p q` for
`ψ : ℝ → ℝ` at `0⁺`, with the arc layer a definitional wrapper
`HasArcExpansionAt φ x d w p q := HasRightExpansionAt (fun t => φ (x + t•d + (t²/2)•w)) p q`.
Every lemma of files 1–3 (uniqueness, sum/scalar algebra, C² agreement,
the max and ℓ1 kink rules) lives at the one-variable level and is
indifferent to which curve produced `ψ`; the arc only changes the
*interpretation* of the second coefficient (`q = dᵀ∇²f d + ∇f·w` instead
of `dᵀ∇²f d`), which files 2–3 never use. So defining the predicate
along arcs costs the module nothing and is what file 4's SOC statement
requires.

**Per-arc discipline (condition 4):** every expansion here is for ONE
fixed `(x, d, w)`; no uniformity in `d` or `w` is claimed anywhere, and
any file-4 statement that would need it introduces it as a named
hypothesis.
