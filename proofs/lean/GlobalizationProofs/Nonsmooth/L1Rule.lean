import GlobalizationProofs.Nonsmooth.MaxRule

/-!
# Nonsmooth composites, file 3: the ℓ1 (absolute value) and plus-part kink rules

One-sided second-order expansions of `t ↦ |u(t)|` and `t ↦ max(u(t), 0)` from an expansion
of `u` — the scalar kink calculus the composite
`h = ‖cE‖₁ + Σⱼ max(0, cIⱼ)` (`second_order_certificate.h:11-13` @ f651ed1f8) is assembled
from, row by row, along one arc. Everything is derived from file 2's max lemmas through
`|x| = max x (−x)` and `max(x, 0)`.

All three ℓ1 cases are theorems (condition 3 of the module's approval):
* `abs_of_pos` / `abs_of_neg` — no kink (`u 0 ≠ 0`): the sign carries through
  (`(p, q)` resp. `(−p, −q)`; combined: `abs_of_ne_zero`);
* `abs_of_root_slope_pos` / `abs_of_root_slope_neg` — simple kink (`u 0 = 0`, `p ≠ 0`):
  `(|p|, sign(p)·q)` (combined: `abs_of_root`);
* `abs_of_root_degenerate` — DEGENERATE kink (`u 0 = 0`, `p = 0`): `(0, |q|)`, the correct
  one-sided second coefficient, valid INCLUDING the `u″(0) = 0` subcase
  (`abs_of_root_degenerate_flat`: `q = 0` gives the zero expansion).

The plus-part (`max(0, ·)`) cases mirror the certificate's inequality-row classification
(`second_order_certificate.h:21-23`): violated (`u 0 > 0`), strictly satisfied (`u 0 < 0`),
and kink rows split by the slope sign, with the degenerate kink giving `max(q, 0)`.

Per-arc discipline: one fixed one-variable family throughout; no uniformity claimed.
-/

namespace GlobalizationProofs

namespace Nonsmooth

open Filter Topology

/-! ## The ℓ1 rule: `|u|` -/

/-- **No kink, positive side** (`0 < u 0`): `|u|` expands as `u`. -/
theorem HasRightExpansionAt.abs_of_pos {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : 0 < u 0) :
    HasRightExpansionAt (fun t => |u t|) p q := by
  have hmax := h.max_of_value_lt h.neg (by show -u 0 < u 0; linarith)
  exact hmax.congr_fun fun t => abs_eq_max_neg

/-- **No kink, negative side** (`u 0 < 0`): `|u|` expands as `−u`. -/
theorem HasRightExpansionAt.abs_of_neg {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 < 0) :
    HasRightExpansionAt (fun t => |u t|) (-p) (-q) := by
  have hmax := h.neg.max_of_value_lt h (by show u 0 < -u 0; linarith)
  refine hmax.congr_fun fun t => ?_
  rw [abs_eq_max_neg]
  exact max_comm _ _

/-- **No kink, combined** (`u 0 ≠ 0`): `|u|` expands with the sign carried through. -/
theorem HasRightExpansionAt.abs_of_ne_zero {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 ≠ 0) :
    HasRightExpansionAt (fun t => |u t|) (Real.sign (u 0) * p) (Real.sign (u 0) * q) := by
  rcases lt_or_gt_of_ne h0 with hneg | hpos
  · exact (h.abs_of_neg hneg).imp_coeff
      (by rw [Real.sign_of_neg hneg]; ring) (by rw [Real.sign_of_neg hneg]; ring)
  · exact (h.abs_of_pos hpos).imp_coeff
      (by rw [Real.sign_of_pos hpos]; ring) (by rw [Real.sign_of_pos hpos]; ring)

/-- **Simple kink, positive slope** (`u 0 = 0`, `0 < p`): `|u|` expands as `u` — the kink is
crossed with positive speed, so to the right of `0` the function is `u` itself. -/
theorem HasRightExpansionAt.abs_of_root_slope_pos {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : 0 < p) :
    HasRightExpansionAt (fun t => |u t|) p q := by
  have hmax := h.max_of_slope_lt h.neg (by show u 0 = -u 0; rw [h0]; ring)
    (by linarith : -p < p)
  exact hmax.congr_fun fun t => abs_eq_max_neg

/-- **Simple kink, negative slope** (`u 0 = 0`, `p < 0`): `|u|` expands as `−u`. -/
theorem HasRightExpansionAt.abs_of_root_slope_neg {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p < 0) :
    HasRightExpansionAt (fun t => |u t|) (-p) (-q) := by
  have hmax := h.neg.max_of_slope_lt h (by show -u 0 = u 0; rw [h0]; ring)
    (by linarith : p < -p)
  refine hmax.congr_fun fun t => ?_
  rw [abs_eq_max_neg]
  exact max_comm _ _

/-- **Simple kink, combined** (`u 0 = 0`, `p ≠ 0`): `|u|` expands with `(|p|, sign(p)·q)` —
the one-sided slope rectifies, and the one-sided curvature carries the crossing's sign. -/
theorem HasRightExpansionAt.abs_of_root {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p ≠ 0) :
    HasRightExpansionAt (fun t => |u t|) |p| (Real.sign p * q) := by
  rcases lt_or_gt_of_ne hp with hneg | hpos
  · exact (h.abs_of_root_slope_neg h0 hneg).imp_coeff
      (_root_.abs_of_neg hneg).symm (by rw [Real.sign_of_neg hneg]; ring)
  · exact (h.abs_of_root_slope_pos h0 hpos).imp_coeff
      (_root_.abs_of_pos hpos).symm (by rw [Real.sign_of_pos hpos]; ring)

/-- **The degenerate kink** (`u 0 = 0`, `u′(0⁺) = p = 0`): `|u|` expands with `p = 0` and the
one-sided second coefficient `|q|`. The statement includes the `u″(0) = 0` subcase — `q = 0`
gives `|q| = 0`, the zero expansion (`abs_of_root_degenerate_flat` states it explicitly).
(The underlying proof is file 2's `abs_of_degenerate`, which the full-tie max case consumes;
this is the ℓ1-rule statement of it, with the slope hypothesis explicit.) -/
theorem HasRightExpansionAt.abs_of_root_degenerate {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p = 0) :
    HasRightExpansionAt (fun t => |u t|) 0 |q| :=
  HasRightExpansionAt.abs_of_degenerate (hp ▸ h) h0

/-- The degenerate kink's `u″(0) = 0` subcase, explicitly: a second-order flat root expands
to the zero expansion. -/
theorem HasRightExpansionAt.abs_of_root_degenerate_flat {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p = 0) (hq : q = 0) :
    HasRightExpansionAt (fun t => |u t|) 0 0 :=
  (h.abs_of_root_degenerate h0 hp).imp_coeff rfl (by rw [hq, abs_zero])

/-! ## The plus-part rule: `max(u, 0)`

The inequality-row cases of the composite (`second_order_certificate.h:21-23`): a violated
row (`u 0 > 0`) contributes its full expansion, a strictly satisfied row contributes nothing,
and a kink row (`u 0 = 0`) contributes by the sign of its one-sided slope, with
`max(q, 0)` at a degenerate kink. -/

/-- Violated row (`0 < u 0`): `max(u, 0)` expands as `u`. -/
theorem HasRightExpansionAt.posPart_of_pos {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : 0 < u 0) :
    HasRightExpansionAt (fun t => max (u t) 0) p q := by
  have hmax := h.max_of_value_lt (hasRightExpansionAt_const 0) h0
  exact hmax.congr_fun fun t => rfl

/-- Strictly satisfied row (`u 0 < 0`): `max(u, 0)` expands as the zero constant. -/
theorem HasRightExpansionAt.posPart_of_neg {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 < 0) :
    HasRightExpansionAt (fun t => max (u t) 0) 0 0 := by
  have hmax := (hasRightExpansionAt_const 0).max_of_value_lt h h0
  exact hmax.congr_fun fun t => max_comm _ _

/-- Kink row leaving the feasible side (`u 0 = 0`, `0 < p`): `max(u, 0)` expands as `u`. -/
theorem HasRightExpansionAt.posPart_of_root_slope_pos {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : 0 < p) :
    HasRightExpansionAt (fun t => max (u t) 0) p q := by
  have hmax := h.max_of_slope_lt (hasRightExpansionAt_const 0) h0 hp
  exact hmax.congr_fun fun t => rfl

/-- Kink row entering the feasible side (`u 0 = 0`, `p < 0`): `max(u, 0)` expands as zero. -/
theorem HasRightExpansionAt.posPart_of_root_slope_neg {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p < 0) :
    HasRightExpansionAt (fun t => max (u t) 0) 0 0 := by
  have hmax := (hasRightExpansionAt_const 0).max_of_slope_lt h h0.symm hp
  exact hmax.congr_fun fun t => max_comm _ _

/-- Degenerate kink row (`u 0 = 0`, `p = 0`): `max(u, 0)` expands with `(0, max(q, 0))` —
the certificate's `max(0, q_k)` contribution for a kink-I row with `b·d = 0`
(`second_order_certificate.h:23`). -/
theorem HasRightExpansionAt.posPart_of_root_degenerate {u : ℝ → ℝ} {p q : ℝ}
    (h : HasRightExpansionAt u p q) (h0 : u 0 = 0) (hp : p = 0) :
    HasRightExpansionAt (fun t => max (u t) 0) 0 (max q 0) := by
  have hmax := h.max_of_tie (hasRightExpansionAt_const 0) h0 hp
  exact hmax.imp_coeff hp rfl

end Nonsmooth

end GlobalizationProofs
