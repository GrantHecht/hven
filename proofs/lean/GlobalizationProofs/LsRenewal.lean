import GlobalizationProofs.LsBudget

/-!
# A budget of slack accepts that is renewed

This file studies a rule in the abstract; it does not say that a solver uses it. In `LsBudget` at
most `B` accepted steps may use the round-off slack. Here the count is set back to zero when an
error measure has fallen far enough: a **renewal** with the value `v` is allowed only if
`tol ≤ v`, and `v ≤ q r` for the value `r` of the last renewal (the reference). Then `v` is the
new reference. When a rule renews, and how it finds `v`, is left open.

1. `renewals_le`, `units_le`: if `R` bounds the first reference and `q ^ N * R < tol`, there are at
   most `N` renewals and at most `B (N + 1)` slack accepts. `renewals_le_log`: at most
   `1 + log (R / tol) / log (1 / q)` renewals. `units_between`: at most `B` slack accepts between
   two renewals.
2. `window_units_le`: the rule that renews on the largest of the last `w + 1` errors. `w = 0` is
   the rule on the current error alone (`plain_units_le`). `candidate_bound`: the numbers for
   `w = 4`, `B = 50`, `q = 9/10`. `le_windowMax`: at most `w` low errors in a row do not lower the
   reference below the level of the others.
3. `renewal_theta_tendsto`, `renewal_no_cycle`, `renewal_slack_count`: a run of the filter line
   search of `LsBudget` with a renewed budget is a run with one budget `B (N + 1)`. So `θ → 0`, and
   the measures do not become periodic.
4. `window_bound_attained`, `renewal_run_exists`: the hypotheses can be met.

**Scope.** 1 and 2 count and nothing else: they do not ask which test the slack relaxes, and the
errors may be any real numbers. 3 is for exact reals, one barrier problem, no filter clear, and a
slack in the test (20) only. Nothing is said about trials that are refused, about optimality, or
about the number of steps without the slack.
-/

namespace GlobalizationProofs

namespace LsRenewal

open Filter Topology Relation LsBudget

/-! ## The account -/

/-- The account of the budget: the reference (`none` before the first renewal) and the number of
units used since the last renewal. `ren` and `tot` count all renewals and all units; a program does
not need them. A unit is one accepted step that uses the slack. -/
structure Acct where
  ref : Option ℝ
  used : ℕ
  ren : ℕ
  tot : ℕ

/-- The account at the start of a phase. -/
def Acct.start : Acct := ⟨none, 0, 0, 0⟩

/-- **A renewal with the value `v`.** It is at least the floor `tol`, at most `R`, and at most `q`
times the reference if there is one. For `0 ≤ q ≤ 1` the bound `R ≥ 0` matters at the first renewal
only: every later value is at most the reference. -/
inductive Renew (q tol R : ℝ) : Acct → Acct → Prop
  | mk {a : Acct} (v : ℝ) (hv : tol ≤ v) (hR : v ≤ R) (hq : ∀ r ∈ a.ref, v ≤ q * r) :
      Renew q tol R a ⟨some v, 0, a.ren + 1, a.tot⟩

/-- One event: a renewal, or a unit, which needs `used < B`. -/
inductive Event (q tol R : ℝ) (B : ℕ) : Acct → Acct → Prop
  | renew {a b : Acct} (h : Renew q tol R a b) : Event q tol R B a b
  | unit {a : Acct} (h : a.used < B) : Event q tol R B a ⟨a.ref, a.used + 1, a.ren, a.tot + 1⟩

variable {q tol R : ℝ} {B : ℕ} {a b : Acct}

private theorem events_basic (hq0 : 0 ≤ q) (h : ReflTransGen (Event q tol R B) a b) :
    (b.ren = a.ren ∧ a.used ≤ b.used ∧ b.tot + a.used = a.tot + b.used ∧
      (b.used ≤ B ∨ b.used = a.used)) ∨
    ∃ j, b.ren = a.ren + j + 1 ∧ (∃ r, b.ref = some r ∧ tol ≤ r ∧ r ≤ q ^ j * R) ∧
      b.used ≤ B ∧ b.tot ≤ a.tot + (B - a.used) + B * j + b.used := by
  induction h with
  | refl => exact Or.inl ⟨rfl, le_rfl, rfl, Or.inr rfl⟩
  | tail _ h ih =>
    cases h with
    | renew h =>
      obtain ⟨v, hv, hR, hq⟩ := h
      right
      rcases ih with ⟨h1, h2, h3, h4⟩ | ⟨j, h1, ⟨r, hr, _, hr2⟩, h3, h4⟩
      · refine ⟨0, by simp [h1], ⟨v, rfl, hv, by simpa using hR⟩, Nat.zero_le _, ?_⟩
        dsimp only
        rw [Nat.mul_zero]; omega
      · refine ⟨j + 1, by simp [h1, add_assoc], ⟨v, rfl, hv, ?_⟩, Nat.zero_le _, ?_⟩
        · refine (hq r hr).trans ((mul_le_mul_of_nonneg_left hr2 hq0).trans_eq ?_)
          rw [pow_succ]; ring
        · dsimp only
          rw [Nat.mul_succ]; omega
    | unit h =>
      rcases ih with ⟨h1, h2, h3, h4⟩ | ⟨j, h1, h2, h3, h4⟩
      · refine Or.inl ⟨h1, Nat.le_succ_of_le h2, ?_, Or.inl h⟩
        show _ + 1 + _ = _ + (_ + 1)
        omega
      · exact Or.inr ⟨j, h1, h2, h, Nat.succ_le_succ h4⟩

/-- **The number of renewals is bounded**, whatever decides about them, and wherever the count
begins. For a phase, `R` is the first reference. For a loop in which the renewal values stay in
`[tol, R]` this bounds the renewals inside the loop, however long it runs. With a window, the first
values in a loop can still come from errors before it. -/
theorem renewals_le (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) {N : ℕ} (hN : q ^ N * R < tol)
    (h : ReflTransGen (Event q tol R B) a b) : b.ren ≤ a.ren + N := by
  rcases events_basic hq0 h with ⟨h1, _⟩ | ⟨j, h1, ⟨r, _, h2, h3⟩, _⟩
  · omega
  · by_contra hc
    have h4 : 0 < q ^ j * R := htol.trans_le (h2.trans h3)
    have h5 : 0 ≤ R := (pos_of_mul_pos_right h4 (pow_nonneg hq0 j)).le
    have h6 := mul_le_mul_of_nonneg_right (pow_le_pow_of_le_one hq0 hq1 (by omega : N ≤ j)) h5
    linarith

/-- The same bound with logarithms. -/
theorem renewals_le_log (hq0 : 0 < q) (hq1 : q < 1) (htol : 0 < tol) (hR : tol ≤ R)
    (h : ReflTransGen (Event q tol R B) a b) :
    (b.ren : ℝ) ≤ a.ren + 1 + Real.log (R / tol) / Real.log (1 / q) := by
  have hl : 0 < Real.log (1 / q) := Real.log_pos ((one_lt_div hq0).mpr hq1)
  have hl2 : 0 ≤ Real.log (R / tol) := Real.log_nonneg ((one_le_div htol).mpr hR)
  rcases events_basic hq0.le h with ⟨h1, _⟩ | ⟨j, h1, ⟨r, _, h2, h3⟩, _⟩
  · rw [h1]; linarith [div_nonneg hl2 hl.le]
  · have h4 : (1 / q) ^ j ≤ R / tol := by
      rw [one_div, inv_pow, inv_le_iff_one_le_mul₀ (pow_pos hq0 j), div_mul_eq_mul_div,
        one_le_div htol, mul_comm]
      exact h2.trans h3
    have h5 := Real.log_le_log (pow_pos (one_div_pos.mpr hq0) j) h4
    rw [Real.log_pow] at h5
    rw [h1]
    push_cast
    linarith [(le_div_iff₀ hl).mpr h5]

/-- **The number of slack accepts is bounded.** With `R / tol` large this number is large. What
ends a loop that does not lower the error is `units_between`. -/
theorem units_le (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) {N : ℕ} (hN : q ^ N * R < tol)
    (h : ReflTransGen (Event q tol R B) a b) : b.tot ≤ a.tot + B * (N + 1) := by
  have h0 := renewals_le hq0 hq1 htol hN h
  rcases events_basic hq0 h with ⟨_, h2, h3, h4⟩ | ⟨j, h1, _, h3, h4⟩
  · have : B ≤ B * (N + 1) := Nat.le_mul_of_pos_right B N.succ_pos
    omega
  · have h5 : B * (j + 1) ≤ B * N := Nat.mul_le_mul_left B (by omega)
    rw [Nat.mul_succ] at h5 ⊢
    omega

/-- **Without a renewal in between, at most `B` slack accepts.** -/
theorem units_between (hq0 : 0 ≤ q) (h : ReflTransGen (Event q tol R B) a b)
    (hren : b.ren = a.ren) : b.tot ≤ a.tot + B := by
  rcases events_basic hq0 h with ⟨_, h2, h3, h4⟩ | ⟨j, h1, _⟩ <;> omega

/-! ## Renewal on the largest of the last errors -/

/-- The largest of the errors `E k, E (k - 1), …, E (k - w)`. Read only for `w ≤ k`. -/
noncomputable def windowMax (w : ℕ) (E : ℕ → ℝ) (k : ℕ) : ℝ :=
  (Finset.range (w + 1)).sup' Finset.nonempty_range_add_one fun i => E (k - i)

open Classical in
/-- The account after the test at the top of iteration `k`: a renewal with `windowMax` if the window
is full and the renewal is allowed, else no change. -/
noncomputable def top (q tol : ℝ) (w : ℕ) (E : ℕ → ℝ) (k : ℕ) (a : Acct) : Acct :=
  if w ≤ k ∧ tol ≤ windowMax w E k ∧ ∀ r ∈ a.ref, windowMax w E k ≤ q * r then
    ⟨some (windowMax w E k), 0, a.ren + 1, a.tot⟩ else a

open Classical in
/-- **The account of the window rule** before iteration `k`. `E k` is the error at the `k`-th
counted point, and `u k` says that the step from it uses the slack. -/
noncomputable def account (q tol : ℝ) (w : ℕ) (E : ℕ → ℝ) (u : ℕ → Prop) : ℕ → Acct
  | 0 => Acct.start
  | k + 1 => let b := top q tol w E k (account q tol w E u k)
    if u k then ⟨b.ref, b.used + 1, b.ren, b.tot + 1⟩ else b

/-- The slack is used only while fewer than `B` units are used. -/
def Legal (q tol : ℝ) (B w : ℕ) (E : ℕ → ℝ) (u : ℕ → Prop) : Prop :=
  ∀ k, u k → (top q tol w E k (account q tol w E u k)).used < B

variable {w : ℕ} {E : ℕ → ℝ} {u : ℕ → Prop}

/-- **A short dip does not lower the reference below the level `c`**: one error of at least `c` in
the window is enough. So this holds for at most `w` errors below `c` in a row. -/
theorem le_windowMax {c : ℝ} {k i : ℕ} (hi : i ≤ w) (h : c ≤ E (k - i)) : c ≤ windowMax w E k :=
  h.trans (Finset.le_sup' (fun i => E (k - i)) (Finset.mem_range.mpr (Nat.lt_succ_of_le hi)))

/-- With `w = 0` the renewal value is the current error. -/
theorem windowMax_zero (E : ℕ → ℝ) (k : ℕ) : windowMax 0 E k = E k := by
  simp [windowMax]

private theorem account_before (n : ℕ) (hn : n ≤ w) :
    (account q tol w E u n).ref = none ∧ (account q tol w E u n).ren = 0 ∧
      (account q tol w E u n).tot ≤ n := by
  induction n with
  | zero => exact ⟨rfl, rfl, le_rfl⟩
  | succ n ih =>
    obtain ⟨h1, h2, h3⟩ := ih (by omega)
    have ht : top q tol w E n (account q tol w E u n) = account q tol w E u n :=
      ite_eq_right fun h => absurd h.1 (by omega)
    simp only [account, ht]
    split_ifs
    · exact ⟨h1, h2, Nat.succ_le_succ h3⟩
    · exact ⟨h1, h2, h3.trans (Nat.le_succ n)⟩

private theorem top_events {S : ℝ} (a : Acct) (k : ℕ)
    (hS : ∀ r, a.ref = some r → q * r ≤ S) (hne : a.ref ≠ none) :
    ReflTransGen (Event q tol S B) a (top q tol w E k a) := by
  unfold top
  split_ifs with h
  · obtain ⟨r, hr⟩ := Option.ne_none_iff_exists'.mp hne
    exact .single (.renew (.mk _ h.2.1 ((h.2.2 r hr).trans (hS r hr)) h.2.2))
  · exact .refl

/-- After the first renewal the account of the rule is a list of events, whose values are at most
`q` times the first reference `M`. -/
private theorem account_after (hq0 : 0 ≤ q) (hq1 : q ≤ 1) {M : ℝ} (hM : M = windowMax w E w)
    (hM0 : 0 ≤ M) (htolM : tol ≤ M) (hleg : Legal q tol B w E u) (n : ℕ) :
    ReflTransGen (Event q tol (q * M) B) ⟨some M, 0, 1, (account q tol w E u w).tot⟩
        (top q tol w E (w + n) (account q tol w E u (w + n))) ∧
      ∃ r ≤ M, (top q tol w E (w + n) (account q tol w E u (w + n))).ref = some r := by
  induction n with
  | zero =>
    obtain ⟨h1, h2, _⟩ := account_before (q := q) (tol := tol) (E := E) (u := u) w le_rfl
    have h3 : top q tol w E (w + 0) (account q tol w E u (w + 0)) =
        ⟨some M, 0, 1, (account q tol w E u w).tot⟩ := by
      rw [add_zero, top, ite_eq_left ⟨le_rfl, hM ▸ htolM, by simp [h1]⟩, h2, hM]
    rw [h3]
    exact ⟨.refl, M, le_rfl, rfl⟩
  | succ n ih =>
    obtain ⟨h1, r, hr, h2⟩ := ih
    have hl := hleg (w + n)
    set b := top q tol w E (w + n) (account q tol w E u (w + n)) with hb
    obtain ⟨h3, h4⟩ : ReflTransGen (Event q tol (q * M) B) b (account q tol w E u (w + n + 1)) ∧
        (account q tol w E u (w + n + 1)).ref = some r := by
      simp only [account, ← hb]
      split_ifs with hu
      · exact ⟨.single (.unit (hl hu)), h2⟩
      · exact ⟨.refl, h2⟩
    rw [← add_assoc]
    refine ⟨(h1.trans h3).trans (top_events _ _ (fun s hs => ?_) (by simp [h4])), ?_⟩
    · rw [h4] at hs
      obtain rfl := Option.some.inj hs
      exact mul_le_mul_of_nonneg_left hr hq0
    · unfold top
      split_ifs with h
      · have h5 := h.2.2 r h4
        exact ⟨_, h5.trans ((mul_le_mul_of_nonneg_left hr hq0).trans
          (mul_le_of_le_one_left hM0 hq1)), rfl⟩
      · exact ⟨r, hr, h4⟩

/-- **The window rule: at most `N` renewals and at most `w + B N` slack accepts**, if
`q ^ N * M < tol` for the largest `M` of the first `w + 1` errors. The errors may be any numbers;
only `M` has to be at least `tol`. Every iteration counts here, and uses at most one unit. If units
are used elsewhere (at steps of a watchdog, or by a step that is taken back while its unit stays
used), `units_le` still holds, with `B (N + 1)`. -/
theorem window_units_le (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hleg : Legal q tol B w E u)
    (hM : tol ≤ windowMax w E w) {N : ℕ} (hN : q ^ N * windowMax w E w < tol) (n : ℕ) :
    (account q tol w E u n).ren ≤ N ∧ (account q tol w E u n).tot ≤ w + B * N := by
  rcases le_or_gt n w with hn | hn
  · obtain ⟨_, h1, h2⟩ := account_before (q := q) (tol := tol) (E := E) (u := u) n hn
    exact ⟨by omega, by omega⟩
  obtain ⟨m, rfl⟩ : ∃ m, n = w + m + 1 := ⟨n - w - 1, by omega⟩
  obtain _ | N := N
  · rw [pow_zero, one_mul] at hN; exact absurd hM (not_le.mpr hN)
  have h1 := (account_after hq0 hq1 rfl (htol.le.trans hM) hM hleg m).1
  have h2 : ReflTransGen (Event q tol (q * windowMax w E w) B)
      ⟨some (windowMax w E w), 0, 1, (account q tol w E u w).tot⟩
      (account q tol w E u (w + m + 1)) := by
    refine h1.trans ?_
    have hl := hleg (w + m)
    simp only [account]
    split_ifs with hu
    · exact .single (.unit (hl hu))
    · exact .refl
  have h3 : q ^ N * (q * windowMax w E w) < tol := by rwa [← mul_assoc, ← pow_succ]
  have h4 := renewals_le hq0 hq1 htol h3 h2
  have h5 := units_le hq0 hq1 htol h3 h2
  have h6 := (account_before (q := q) (tol := tol) (E := E) (u := u) w le_rfl).2.2
  exact ⟨by simpa [add_comm] using h4, h5.trans (Nat.add_le_add_right h6 _)⟩

/-- **The rule without a window**: a renewal when the current error is at most `q` times the
reference. At most `B N` slack accepts, if `q ^ N * E 0 < tol`. -/
theorem plain_units_le (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hleg : Legal q tol B 0 E u)
    (h0 : tol ≤ E 0) {N : ℕ} (hN : q ^ N * E 0 < tol) (n : ℕ) :
    (account q tol 0 E u n).ren ≤ N ∧ (account q tol 0 E u n).tot ≤ B * N := by
  have h := window_units_le hq0 hq1 htol hleg (by rwa [windowMax_zero])
    (N := N) (by rwa [windowMax_zero]) n
  rwa [Nat.zero_add] at h

/-- **The numbers of one candidate**: the largest of the last 5 errors, `B = 50`, `q = 9/10`, the
floor 1. If the first 5 errors are at most `10 ^ 10` and one of them is at least 1, there are at
most 219 renewals and at most 10954 slack accepts. As in `window_units_le`, every iteration counts
and uses at most one unit; without this, `renewals_le` and `units_le` give 219 renewals and
`50 * 220 = 11000` slack accepts. -/
theorem candidate_bound (hleg : Legal (9 / 10) 1 50 4 E u) (h1 : ∃ i ≤ 4, 1 ≤ E i)
    (hE : ∀ i ≤ 4, E i ≤ 10 ^ 10) (n : ℕ) :
    (account (9 / 10) 1 4 E u n).ren ≤ 219 ∧ (account (9 / 10) 1 4 E u n).tot ≤ 10954 := by
  obtain ⟨i, hi, h1⟩ := h1
  have h2 : windowMax 4 E 4 ≤ 10 ^ 10 :=
    Finset.sup'_le _ _ fun i _ => hE (4 - i) (Nat.sub_le 4 i)
  obtain ⟨N, hN, h3⟩ : ∃ N : ℕ, N = 219 ∧ (9 / 10 : ℝ) ^ N * 10 ^ 10 < 1 :=
    ⟨219, rfl, by norm_num⟩
  have h4 := window_units_le (N := N) (by norm_num) (by norm_num) one_pos hleg
    (le_windowMax (i := 4 - i) (Nat.sub_le 4 i) (by rwa [Nat.sub_sub_self hi]))
    ((mul_le_mul_of_nonneg_left h2 (pow_nonneg (by norm_num) N)).trans_lt h3) n
  exact ⟨by omega, by omega⟩

/-- **The bound is attained**, with `N = 1`: the constant error `tol`, and the slack at each of the
first `w + B` steps. Degenerate: the error never falls. So the hypotheses of `window_units_le` can
be met, also with the numbers of `candidate_bound`. -/
theorem window_bound_attained (hq1 : q < 1) (htol : 0 < tol) (hw : w ≤ B) (hB : 0 < B) :
    let E : ℕ → ℝ := fun _ => tol
    let u : ℕ → Prop := fun k => k < w + B
    Legal q tol B w E u ∧ tol ≤ windowMax w E w ∧ q ^ 1 * windowMax w E w < tol ∧
      (account q tol w E u (w + B)).tot = w + B * 1 := by
  intro E u
  have hm : ∀ k, windowMax w E k = tol := fun k => Finset.sup'_const _ _
  have hlt : q * tol < tol := mul_lt_of_lt_one_left htol hq1
  have h1 : ∀ k ≤ w, account q tol w E u k = ⟨none, k, 0, k⟩ := by
    intro k
    induction k with
    | zero => exact fun _ => rfl
    | succ k ih =>
      intro hk
      have ht : top q tol w E k ⟨none, k, 0, k⟩ = ⟨none, k, 0, k⟩ :=
        ite_eq_right fun h => absurd h.1 (by omega)
      simp only [account, ih (by omega), ht]
      exact ite_eq_left (show k < w + B by omega)
  have h2 : ∀ k, k ≤ B → top q tol w E (w + k) (account q tol w E u (w + k)) =
      ⟨some tol, k, 1, w + k⟩ := by
    intro k
    induction k with
    | zero =>
      intro _
      rw [add_zero, h1 w le_rfl, top, hm]
      exact ite_eq_left ⟨le_rfl, le_rfl, by simp⟩
    | succ k ih =>
      intro hk
      have h3 : account q tol w E u (w + (k + 1)) = ⟨some tol, k + 1, 1, w + (k + 1)⟩ := by
        rw [← add_assoc]
        simp only [account, ih (by omega)]
        exact ite_eq_left (show w + k < w + B by omega)
      rw [h3, top, hm]
      exact ite_eq_right fun h => absurd (h.2.2 tol rfl) (not_le.mpr hlt)
  refine ⟨fun k (hk : k < w + B) => ?_, (hm w).ge, by rwa [hm, pow_one], ?_⟩
  · rcases lt_or_ge k w with h | h
    · rw [h1 k h.le, top, ite_eq_right fun h' => absurd h'.1 (by omega)]
      exact h.trans_le hw
    · obtain ⟨j, rfl⟩ := Nat.exists_eq_add_of_le h
      rw [h2 j (by omega)]
      show j < B
      omega
  · obtain ⟨j, rfl⟩ : ∃ j, B = j + 1 := ⟨B - 1, by omega⟩
    rw [← add_assoc]
    simp only [account, h2 j (by omega)]
    rw [ite_eq_left (show w + j < w + (j + 1) by omega), mul_one]
    show w + j + 1 = _
    omega

/-! ## The filter line search with a renewed budget -/

/-- The measures of the current point, the filter, and the account. -/
structure RSt where
  p : Meas
  F : Set (ℝ × ℝ)
  acct : Acct

/-- The account after a tested step that leaves the count at `n`. -/
def Acct.after (b : Acct) (n : ℕ) : Acct := ⟨b.ref, n, b.ren, b.tot + (n - b.used)⟩

/-- **From one tested point to the next**, as in `LsBudget.RunStep`, with renewals before the tested
step. The step is one of `LsBudget.BudgetStep`, so (18) has no slack. In a detour, renewals may
happen at any of its points; the filter at its end must contain the old filter and the entry of the
point `x` where it began. -/
inductive RenewalStep (P : FilterParams) (θmin η κ : ℝ) (δ : Meas → ℝ) (B : ℕ) (q tol R α s : ℝ) :
    RSt → RSt → Prop
  | direct {x : RSt} {b : Acct} {y : BSt} (hb : ReflTransGen (Renew q tol R) x.acct b)
      (h : BudgetStep P θmin η κ δ B α s ⟨x.p, x.F, b.used⟩ y) :
      RenewalStep P θmin η κ δ B q tol R α s x ⟨y.p, y.F, b.after y.used⟩
  | detour {x : RSt} {b : Acct} {v : Meas} {G : Set (ℝ × ℝ)} {y : BSt}
      (hF : x.F ∪ P.openRegion x.p ⊆ G) (hb : ReflTransGen (Renew q tol R) x.acct b)
      (h : BudgetStep P θmin η κ δ B α s ⟨v, G, b.used⟩ y) :
      RenewalStep P θmin η κ δ B q tol R α s x ⟨y.p, y.F, b.after y.used⟩

/-- The same point and filter, with the number of ALL units as the count. -/
def RSt.total (x : RSt) : BSt := ⟨x.p, x.F, x.acct.tot⟩

variable {P : FilterParams} {θmin η κ : ℝ} {δ : Meas → ℝ}

private theorem renews_events {a b : Acct} (h : ReflTransGen (Renew q tol R) a b) :
    ReflTransGen (Event q tol R B) a b ∧ b.tot = a.tot := by
  induction h with
  | refl => exact ⟨.refl, rfl⟩
  | tail _ h ih => exact ⟨ih.1.tail (.renew h), by cases h; exact ih.2⟩

private theorem after_events {α s : ℝ} {p : Meas} {F : Set (ℝ × ℝ)} {b : Acct} {y : BSt}
    (h : BudgetStep P θmin η κ δ B α s ⟨p, F, b.used⟩ y) :
    ReflTransGen (Event q tol R B) b (b.after y.used) := by
  have hz : b.after b.used = b := by simp [Acct.after]
  cases h with
  | f_exact => rw [hz]
  | h_keep => rw [hz]
  | h_augment => rw [hz]
  | f_slack _ _ _ _ hB =>
    have h1 : b.after (b.used + 1) = ⟨b.ref, b.used + 1, b.ren, b.tot + 1⟩ := by
      simp [Acct.after]
    exact h1 ▸ .single (.unit hB)

private theorem step_events {α s : ℝ} {x y : RSt}
    (h : RenewalStep P θmin η κ δ B q tol R α s x y) :
    ReflTransGen (Event q tol R B) x.acct y.acct := by
  cases h with
  | direct hb h => exact (renews_events hb).1.trans (after_events h)
  | detour _ hb h => exact (renews_events hb).1.trans (after_events h)

/-- A tested step stays one if the count is replaced by the total. -/
private theorem budget_total {α s : ℝ} {p : Meas} {F : Set (ℝ × ℝ)} {b : Acct} {y : BSt} {T : ℕ}
    (h : BudgetStep P θmin η κ δ B α s ⟨p, F, b.used⟩ y) (hT : (b.after y.used).tot ≤ T) :
    BudgetStep P θmin η κ δ T α s ⟨p, F, b.tot⟩ ⟨y.p, y.F, (b.after y.used).tot⟩ := by
  have hz : (b.after b.used).tot = b.tot := by simp [Acct.after]
  have hs : (b.after (b.used + 1)).tot = b.tot + 1 := by simp [Acct.after]
  cases h with
  | f_exact hq hθ h => rw [hz]; exact .f_exact (st := ⟨p, F, b.tot⟩) hq hθ h
  | f_slack hq hθ hsw hno _ hgate h =>
    rw [hs] at hT ⊢
    exact .f_slack (st := ⟨p, F, b.tot⟩) hq hθ hsw hno hT hgate h
  | h_keep hq hθ h18 h => rw [hz]; exact .h_keep (st := ⟨p, F, b.tot⟩) hq hθ h18 h
  | h_augment hq hh h18 hno => rw [hz]; exact .h_augment (st := ⟨p, F, b.tot⟩) hq hh h18 hno

private theorem step_total {α s : ℝ} {x y : RSt} {T : ℕ}
    (h : RenewalStep P θmin η κ δ B q tol R α s x y) (hT : y.acct.tot ≤ T) :
    RunStep P θmin η κ δ T α s x.total y.total := by
  cases h with
  | direct hb h =>
    have h1 := budget_total h hT
    rw [(renews_events (B := B) hb).2] at h1
    exact .direct h1
  | detour hF hb h =>
    exact .detour (u := ⟨_, _, _⟩) hF (renews_events (B := B) hb).2 (budget_total h hT)

section Run

variable {N : ℕ} {seq : ℕ → RSt} {α s : ℕ → ℝ}

private theorem run_tot (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hN : q ^ N * R < tol)
    (hrun : ∀ k, RenewalStep P θmin η κ δ B q tol R (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).acct.tot = 0) (k : ℕ) : (seq k).acct.tot ≤ B * (N + 1) := by
  have h : ReflTransGen (Event q tol R B) (seq 0).acct (seq k).acct := by
    induction k with
    | zero => exact .refl
    | succ k ih => exact ih.trans (step_events (hrun k))
  simpa [h0] using units_le hq0 hq1 htol hN h

/-- **A run with a renewed budget is a run with one budget `B (N + 1)`**, if the count is that of
all units. The three theorems below are those of `LsBudget` for this run. -/
theorem renewal_run_budget (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hN : q ^ N * R < tol)
    (hrun : ∀ k, RenewalStep P θmin η κ δ B q tol R (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).acct.tot = 0) (k : ℕ) :
    RunStep P θmin η κ δ (B * (N + 1)) (α k) (s k) (seq k).total (seq (k + 1)).total :=
  step_total (hrun k) (run_tot hq0 hq1 htol hN hrun h0 (k + 1))

/-- **`θ → 0` along the tested points**, with the hypotheses of `budget_theta_tendsto`. -/
theorem renewal_theta_tendsto (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hN : q ^ N * R < tol)
    {M L : ℝ} (hη : 0 < η) (hM : 0 < M)
    (hrun : ∀ k, RenewalStep P θmin η κ δ B q tol R (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).acct.tot = 0) (hF0 : P.F0 ⊆ (seq 0).F) (hp0 : (seq 0).p.pair ∉ (seq 0).F)
    (hα : ∀ k, 0 < α k) (hslope : ∀ k, |s k| ≤ M) (hL : ∀ k, L ≤ (seq k).p.φ) :
    Tendsto (fun k => (seq k).p.θ) atTop (𝓝 0) :=
  budget_theta_tendsto (seq := fun k => (seq k).total) hη hM
    (renewal_run_budget hq0 hq1 htol hN hrun h0) hF0 hp0 hα hslope hL

/-- **The measures `(θ, φ)` do not become periodic.** `hzero`: at a tested point with `θ = 0` the
direction is a descent direction, and the step is a tested one, possibly after renewals. -/
theorem renewal_no_cycle (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hN : q ^ N * R < tol)
    (hη : 0 < η) (hθmin : 0 ≤ θmin)
    (hrun : ∀ k, RenewalStep P θmin η κ δ B q tol R (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).acct.tot = 0) (hα : ∀ k, 0 < α k)
    (hzero : ∀ k, (seq k).p.θ = 0 → s k < 0 ∧ ∃ (b : Acct) (y : BSt),
      ReflTransGen (Renew q tol R) (seq k).acct b ∧
      BudgetStep P θmin η κ δ B (α k) (s k) ⟨(seq k).p, (seq k).F, b.used⟩ y ∧
      seq (k + 1) = ⟨y.p, y.F, b.after y.used⟩) :
    ¬ ∃ K n, 0 < n ∧ ∀ k ≥ K, (seq (k + n)).p.pair = (seq k).p.pair := by
  refine budget_no_cycle (seq := fun k => (seq k).total) hη hθmin
    (renewal_run_budget hq0 hq1 htol hN hrun h0) hα fun k hk => ?_
  obtain ⟨hs, b, y, hb, h, he⟩ := hzero k hk
  have hT := run_tot hq0 hq1 htol hN hrun h0 (k + 1)
  refine ⟨hs, ?_⟩
  show BudgetStep P θmin η κ δ _ _ _ (seq k).total (seq (k + 1)).total
  rw [he] at hT ⊢
  have h1 := budget_total h hT
  rw [(renews_events (B := B) hb).2] at h1
  exact h1

/-- **At most `B (N + 1)` steps of the run use the slack.** -/
theorem renewal_slack_count (hq0 : 0 ≤ q) (hq1 : q ≤ 1) (htol : 0 < tol) (hN : q ^ N * R < tol)
    (hrun : ∀ k, RenewalStep P θmin η κ δ B q tol R (α k) (s k) (seq k) (seq (k + 1)))
    (h0 : (seq 0).acct.tot = 0) (n : ℕ) :
    ((Finset.range n).filter fun k => (seq (k + 1)).acct.tot ≠ (seq k).acct.tot).card
      ≤ B * (N + 1) :=
  slack_count (seq := fun k => (seq k).total) (renewal_run_budget hq0 hq1 htol hN hrun h0) h0 n

end Run

/-! ## The hypotheses can be met -/

private theorem budget_shift {α s : ℝ} {p : Meas} {F : Set (ℝ × ℝ)} {n m : ℕ} {y : BSt}
    (h : BudgetStep P θmin η κ δ 1 α s ⟨p, F, n⟩ y) (hm : n < 1 → m < B) :
    BudgetStep P θmin η κ δ B α s ⟨p, F, m⟩ ⟨y.p, y.F, m + (y.used - n)⟩ := by
  cases h with
  | f_exact hq hθ h => simpa using .f_exact (st := ⟨p, F, m⟩) hq hθ h
  | f_slack hq hθ hsw hno hB hgate h =>
    simpa using .f_slack (st := ⟨p, F, m⟩) hq hθ hsw hno (hm hB) hgate h
  | h_keep hq hθ h18 h => simpa using .h_keep (st := ⟨p, F, m⟩) hq hθ h18 h
  | h_augment hq hh h18 hno => simpa using .h_augment (st := ⟨p, F, m⟩) hq hh h18 hno

private theorem run_shift {α s : ℝ} {x y : BSt} {a b : Acct}
    (h : RunStep P θmin η κ δ 1 α s x y) (hb : ReflTransGen (Renew q tol R) a b)
    (hm : x.used < 1 → b.used < B) :
    RenewalStep P θmin η κ δ B q tol R α s ⟨x.p, x.F, a⟩
      ⟨y.p, y.F, b.after (b.used + (y.used - x.used))⟩ := by
  cases h with
  | direct h => exact .direct (x := ⟨x.p, x.F, a⟩) hb (budget_shift h hm)
  | detour hF hu h =>
    rw [← hu] at hm ⊢
    exact .detour (x := ⟨x.p, x.F, a⟩) hF hb (budget_shift h hm)

private theorem used_one {α s : ℝ} {x y : BSt} (h : RunStep P θmin η κ δ 1 α s x y)
    (hx : x.used = 1) : y.used = 1 := by
  cases h with
  | direct h =>
    cases h with
    | f_slack _ _ _ _ hB => omega
    | _ => exact hx
  | detour _ hu h =>
    cases h with
    | f_slack _ _ _ _ hB => omega
    | _ => exact hu.trans hx

/-- **A run that meets all hypotheses** of `renewal_theta_tendsto` and `renewal_no_cycle`: the run
of `budget_run_exists` with a renewal at `tol / q` before the first step, which uses the slack, and
a renewal at `tol` in the detour. The number `N` of these theorems is not part of the statement; it
exists for `q < 1`. The measures are abstract: no smooth problem is given, and the renewal values
are not computed from the points. -/
theorem renewal_run_exists (P : FilterParams) (hP : 0 < P.θmax) {θmin η κ : ℝ} (hθmin : 0 ≤ θmin)
    (hη : 0 < η) (hη1 : η ≤ 1) (hκ : 1 ≤ κ) {B : ℕ} (hB : 1 ≤ B) {q tol R : ℝ} (hq0 : 0 < q)
    (hq1 : q ≤ 1) (htol : 0 < tol) (hR : tol / q ≤ R) :
    ∃ (seq : ℕ → RSt) (s : ℕ → ℝ),
      (∀ k, RenewalStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B q tol R 1 (s k)
        (seq k) (seq (k + 1))) ∧
      (seq 0).acct = Acct.start ∧ (seq 0).F = P.F0 ∧ (seq 0).p.pair ∉ (seq 0).F ∧
      (∀ k, |s k| ≤ 1) ∧ (∀ k, 1 ≤ (seq k).p.φ) ∧
      (∀ k, (seq k).p.θ = 0 → s k < 0 ∧ ∃ (b : Acct) (y : BSt),
        ReflTransGen (Renew q tol R) (seq k).acct b ∧
        BudgetStep P θmin η κ (fun c => 10 / 2 ^ 52 * |c.φ|) B 1 (s k)
          ⟨(seq k).p, (seq k).F, b.used⟩ y ∧
        seq (k + 1) = ⟨y.p, y.F, b.after y.used⟩) ∧
      (seq 1).acct.tot = 1 ∧ (seq 3).acct.ren = 2 ∧ ∀ k ≥ 2, 0 < (seq k).p.θ := by
  obtain ⟨sq, s, hrun, hF, hp, hu0, hs, hφ, hz, hu1, hθ⟩ :=
    budget_run_exists P hP hθmin hη hη1 hκ (B := 1) le_rfl
  have hu : ∀ k, (sq (k + 1)).used = 1 := fun k => by
    induction k with
    | zero => exact hu1
    | succ k ih => exact used_one (hrun (k + 1)) ih
  let c : ℕ → Acct := fun k => match k with
    | 0 => Acct.start
    | 1 => ⟨some (tol / q), 1, 1, 1⟩
    | 2 => ⟨some (tol / q), 1, 1, 1⟩
    | _ + 3 => ⟨some tol, 0, 2, 1⟩
  have hle : tol ≤ tol / q := (le_div_iff₀ hq0).mpr (mul_le_of_le_one_right htol.le hq1)
  have hc : ∀ k, ∃ b, ReflTransGen (Renew q tol R) (c k) b ∧ ((sq k).used < 1 → b.used < B) ∧
      c (k + 1) = b.after (b.used + ((sq (k + 1)).used - (sq k).used)) := by
    intro k
    obtain _ | _ | _ | n := k
    · refine ⟨⟨some (tol / q), 0, 1, 0⟩, .single (.mk _ hle hR (by simp [c, Acct.start])),
        fun _ => hB, ?_⟩
      rw [hu0, hu1]; rfl
    · refine ⟨c 1, .refl, fun h => absurd h (by rw [hu]; omega), ?_⟩
      rw [hu, hu]; rfl
    · refine ⟨⟨some tol, 0, 2, 1⟩, .single (.mk _ le_rfl (hle.trans hR) fun r hr => ?_),
        fun _ => hB, ?_⟩
      · obtain rfl : tol / q = r := Option.some.inj hr
        rw [mul_div_cancel₀ _ hq0.ne']
      · rw [hu, hu]; rfl
    · refine ⟨c 3, .refl, fun _ => hB, ?_⟩
      rw [hu, hu]; rfl
  refine ⟨fun k => ⟨(sq k).p, (sq k).F, c k⟩, s, fun k => ?_, rfl, hF, hp, hs, hφ, fun k hk => ?_,
    rfl, rfl, hθ⟩
  · obtain ⟨b, h1, h2, h3⟩ := hc k
    show RenewalStep P θmin η κ _ B q tol R 1 (s k) _ ⟨_, _, c (k + 1)⟩
    rw [h3]
    exact run_shift (hrun k) h1 h2
  · obtain ⟨b, h1, h2, h3⟩ := hc k
    obtain ⟨h4, h5⟩ := hz k hk
    exact ⟨h4, b, _, h1, budget_shift h5 h2, congrArg (RSt.mk _ _) h3⟩

end LsRenewal

end GlobalizationProofs
