import QpKernelProofs.Phase1Labels

/-!
# One pricing pass with refactorizations

UNREVIEWED. A pricing pass solves once for the multipliers and then tries candidates one by one,
each with one direction solve. A candidate that cannot move joins the ineligible set `I`. The pass
ends when a candidate is accepted or none is left. Every solve is tested. If the test of a solve
fails, the current basis may be factorized again; when the new factors are accepted, the pass starts
again from the multiplier solve and `I` is emptied.

The ladder is a fixed sequence of 21 increasingly careful ways to factorize; the *entry* of a
factorization is its position. Factors that carry updates are replaced by a fresh factorization at
ANY entry, possibly a smaller one than before. Fresh factors are replaced only by a later entry. No
basis exchange happens inside a pass, so fresh factors stay fresh.

* `restarts_le`: at most 21 restarts from updated factors, at most `21 - e` from fresh factors at
  entry `e`; `restarts_attained`: the model allows 21.
* `solves_le`: with at most `n` possible candidates, at most `n` direction solves per restart and
  `n` more. So a pass can make more than `n` solves and try a candidate twice (`restarted_run`).
* `result_from_standing`: when the pass ends, the multipliers and the directions of the accepted
  candidate and of all candidates that were passed over come from the standing factors.
* `kept_result`, `kept_solves_le`, `kept_set_mixes`: if a restart keeps `I`, the bounds and the
  statement for the accepted candidate survive, but "none is left" can rest on directions from
  replaced factors.
* `segment_solves_le`: at most `n` direction solves between two restarts, the failed one included.
* `run_is_path`: a run of this model is a path of the label model (`Phase1Labels`) with the same
  restarts and the same tries. `pass_solves_le`: a whole pass makes at most `22 * nx` direction
  solves, `nx` the number of labels that are not basic.

Not modelled: numerical values, refinement, and solves repeated inside one reaction to test the new
factors (they are not counted); what makes a solve fail; the order of the candidates; the exit when
only candidates remain that may not enter the basis. A reaction that ends in a repair of the basis or
in an error ends the pass without a result (`cut`).
-/

namespace QpKernelProofs

namespace PricingRestart

/-- Where the pass is: the multiplier solve is due; candidates are tried; a candidate was accepted;
no candidate is left; the pass was cut short by a repair or an error. -/
inductive Mode (L : Type*)
  | needPi | trying | accepted (q : L) | noneLeft | cut

/-- The state of a pass. `restarts` also names the standing factorization: number `k` is the one
accepted at restart `k`, number `0` the one the pass began with. `piAt` and `dirAt q` record the
factorization with which the last multipliers and the last direction of `q` were computed. -/
structure PassState (L : Type*) where
  mode : Mode L
  I : Finset L
  solves : ℕ
  updated : Bool
  entry : ℕ
  restarts : ℕ
  piAt : Option ℕ
  dirAt : L → Option ℕ

/-- The start of a pass on factors that are updated or not and were made at entry `e`. -/
def start {L : Type*} (updated : Bool) (e : ℕ) : PassState L :=
  ⟨.needPi, ∅, 0, updated, e, 0, none, fun _ => none⟩

/-- The entry `e'` of an accepted refactorization: any entry if the old factors carry updates, a
later one if they are fresh. -/
def Refac (updated : Bool) (e e' : ℕ) : Prop :=
  1 ≤ e' ∧ e' ≤ 21 ∧ (updated = false → e < e')

variable {L : Type*} [DecidableEq L]

/-- The pass starts again on new factors made at entry `e`, after `k` more direction solves. `clr`
says that `I` is emptied. -/
def restart (clr : Bool) (s : PassState L) (e k : ℕ) : PassState L :=
  { s with
    mode := .needPi
    I := if clr then ∅ else s.I
    solves := s.solves + k
    updated := false
    entry := e
    restarts := s.restarts + 1 }

/-- The events of a pass. `C k` is the set of candidates under the multipliers of factorization `k`:
other factors give other multipliers, so it may change at a restart. The rule is `clr = true`; the
value `false` serves the comparison only. -/
inductive Step (clr : Bool) (C : ℕ → Finset L) : PassState L → PassState L → Prop
  /-- The multiplier solve passes its test. -/
  | mult {s : PassState L} : s.mode = .needPi →
      Step clr C s { s with mode := .trying, piAt := some s.restarts }
  /-- A candidate is tried and cannot move. -/
  | skip {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      Step clr C s { s with
        I := insert q s.I
        solves := s.solves + 1
        dirAt := Function.update s.dirAt q (some s.restarts) }
  /-- A candidate is tried and accepted. -/
  | accept {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      Step clr C s { s with
        mode := .accepted q
        solves := s.solves + 1
        dirAt := Function.update s.dirAt q (some s.restarts) }
  /-- Every candidate is in `I`. -/
  | none {s : PassState L} : s.mode = .trying → C s.restarts ⊆ s.I →
      Step clr C s { s with mode := .noneLeft }
  /-- The multiplier solve fails its test, and new factors are accepted. -/
  | refacPi {s : PassState L} {e : ℕ} : s.mode = .needPi → Refac s.updated s.entry e →
      Step clr C s (restart clr s e 0)
  /-- A direction solve fails its test, and new factors are accepted. -/
  | refacDir {s : PassState L} {q : L} {e : ℕ} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      Refac s.updated s.entry e → Step clr C s (restart clr s e 1)
  /-- The multiplier solve fails, and the reaction ends in a repair or an error. -/
  | cutPi {s : PassState L} : s.mode = .needPi → Step clr C s { s with mode := .cut }
  /-- A direction solve fails, and the reaction ends in a repair or an error. -/
  | cutDir {s : PassState L} {q : L} : s.mode = .trying → q ∈ C s.restarts → q ∉ s.I →
      Step clr C s { s with mode := .cut, solves := s.solves + 1 }

/-- A run of a pass. -/
abbrev Run (clr : Bool) (C : ℕ → Finset L) : PassState L → PassState L → Prop :=
  Relation.ReflTransGen (Step clr C)

variable {clr : Bool} {C : ℕ → Finset L} {s t : PassState L}

/-! ### Restarts -/

/-- How many restarts the ladder still allows. -/
def left (s : PassState L) : ℕ := if s.updated then 21 else 21 - s.entry

omit [DecidableEq L] in
theorem left_restart {s : PassState L} {e : ℕ} (h : Refac s.updated s.entry e) :
    21 - e + 1 ≤ left s := by
  obtain ⟨h1, h2, h3⟩ := h
  unfold left
  cases hu : s.updated
  · have := h3 hu; simp; omega
  · simp; omega

/-- **Restarts.** Their number is at most what the ladder allows at the start, whether or not a
restart empties `I`. -/
theorem restarts_run (h : Run clr C s t) : t.restarts + left t ≤ s.restarts + left s := by
  induction h with
  | refl => exact le_rfl
  | tail _ h ih =>
    refine le_trans ?_ ih
    cases h with
    | refacPi _ hr => have := left_restart hr; simp [restart, left] at this ⊢; omega
    | refacDir _ _ _ hr => have := left_restart hr; simp [restart, left] at this ⊢; omega
    | _ => exact le_rfl

/-- At most 21 restarts from updated factors, and at most `21 - e` from fresh ones at entry `e`. -/
theorem restarts_le {u : Bool} {e : ℕ} (h : Run clr C (start u e) t) :
    t.restarts ≤ if u then 21 else 21 - e := by
  have := restarts_run h
  simp only [start, left, Nat.zero_add] at this
  exact (Nat.le_add_right _ _).trans this

/-- **This model allows 21 restarts**: from updated factors, the new factors are made at entry `1`,
and each later reaction accepts the next entry. In the run built here every restart comes from a
direction solve of the one candidate `q`. New factors that are accepted only when the failed solve
passes with them would not fail for `q` again at once; the model does not contain that test. -/
theorem restarts_attained {q : L} (hq : ∀ k, q ∈ C k) (e : ℕ) :
    ∃ t, Run true C (start true e) t ∧ t.restarts = 21 ∧ t.solves = 21 := by
  have key : ∀ k, k + 1 ≤ 21 → ∃ t, Run true C (start true e) t ∧ t.mode = .needPi ∧
      t.updated = false ∧ t.entry = k + 1 ∧ t.restarts = k + 1 ∧ t.solves = k + 1 ∧ t.I = ∅ := by
    intro k
    induction k with
    | zero =>
      intro _
      have h := Relation.ReflTransGen.single (Step.mult (clr := true) (C := C)
        (s := start true e) rfl)
      exact ⟨_, h.tail (.refacDir (q := q) (e := 1) rfl (hq _) (by simp [start])
        ⟨le_rfl, by omega, by simp [start]⟩), rfl, rfl, rfl, rfl, rfl, rfl⟩
    | succ k ih =>
      intro hk
      obtain ⟨t, h, hm, hu, he, hr, hs, hI⟩ := ih (by omega)
      exact ⟨_, (h.tail (.mult hm)).tail (.refacDir (q := q) (e := k + 2) rfl (hq _) (by simp [hI])
        ⟨by omega, by omega, fun _ => by simp [he]⟩),
        rfl, rfl, rfl, by simp [restart, hr], by simp [restart, hs], rfl⟩
  obtain ⟨t, h, -, -, -, hr, hs, -⟩ := key 20 (by omega)
  exact ⟨t, h, hr, hs⟩

/-! ### Direction solves -/

variable {N : Finset L}

/-- What a pass has solved for, in terms of a bound `b` on the solves before the last restart. -/
def Solved (N : Finset L) (b : ℕ) (s : PassState L) : Prop :=
  s.I ⊆ N ∧ match s.mode with
    | .needPi | .trying | .noneLeft => s.solves ≤ b + s.I.card
    | .accepted _ | .cut => s.solves ≤ b + N.card

theorem card_lt {I : Finset L} {q : L} (hI : I ⊆ N) (hq : q ∈ N) (hn : q ∉ I) :
    I.card + 1 ≤ N.card := by
  rw [← Finset.card_insert_of_notMem hn]
  exact Finset.card_le_card (Finset.insert_subset hq hI)

/-- **Direction solves of a pass.** Let every candidate that any multipliers can give be in `N`.
After `r` restarts at most `(r + 1) * |N|` direction solves were made, those that failed included.
-/
theorem solves_run (hN : ∀ k, C k ⊆ N) {u : Bool} {e : ℕ} (h : Run true C (start u e) t) :
    t.solves ≤ (t.restarts + 1) * N.card := by
  have key : Solved N (t.restarts * N.card) t := by
    induction h with
    | refl => exact ⟨by simp [start], by simp [start]⟩
    | tail _ h ih =>
      obtain ⟨h1, h2⟩ := ih
      have hle := Finset.card_le_card h1
      cases h with
      | mult hm => simp only [hm] at h2; exact ⟨h1, h2⟩
      | none hm _ => simp only [hm] at h2; exact ⟨h1, h2⟩
      | cutPi hm => simp only [hm] at h2; exact ⟨h1, by simp only; omega⟩
      | skip hm hq hn =>
        simp only [hm] at h2
        refine ⟨Finset.insert_subset (hN _ hq) h1, ?_⟩
        simp only [hm, Finset.card_insert_of_notMem hn]; omega
      | accept hm hq hn =>
        simp only [hm] at h2
        have := card_lt h1 (hN _ hq) hn
        exact ⟨h1, by simp only; omega⟩
      | cutDir hm hq hn =>
        simp only [hm] at h2
        have := card_lt h1 (hN _ hq) hn
        exact ⟨h1, by simp only; omega⟩
      | refacPi hm _ =>
        simp only [hm] at h2
        refine ⟨by simp [restart], ?_⟩
        simp only [restart, ite_true, Finset.card_empty, Nat.succ_mul]; omega
      | refacDir hm hq hn _ =>
        simp only [hm] at h2
        have := card_lt h1 (hN _ hq) hn
        refine ⟨by simp [restart], ?_⟩
        simp only [restart, ite_true, Finset.card_empty, Nat.succ_mul]; omega
  obtain ⟨h1, h2⟩ := key
  have hle := Finset.card_le_card h1
  rw [Nat.succ_mul]
  cases hm : t.mode <;> simp only [hm] at h2 <;> omega

/-- With the bound on the restarts: at most `22 * n` direction solves in a pass, and at most
`(22 - e) * n` if it starts on fresh factors at entry `e`. -/
theorem solves_le (hN : ∀ k, C k ⊆ N) {u : Bool} {e : ℕ} (h : Run true C (start u e) t) :
    t.solves ≤ ((if u then 21 else 21 - e) + 1) * N.card :=
  (solves_run hN h).trans (Nat.mul_le_mul_right _ (Nat.succ_le_succ (restarts_le h)))

/-- **Work between two restarts**: in a state with an empty ineligible set and the multiplier solve
due, as at the start of the pass and after every restart, at most `|N|` direction solves follow until
the next restart, the failed solve that causes that restart included. -/
theorem segment_solves_le (hN : ∀ k, C k ⊆ N) (hm0 : s.mode = .needPi) (hI0 : s.I = ∅)
    (h : Run true C s t) :
    (t.restarts = s.restarts → t.solves ≤ s.solves + N.card) ∧
    ∀ t', Step true C t t' → t.restarts = s.restarts → t'.restarts = s.restarts + 1 →
      t'.solves ≤ s.solves + N.card := by
  have key : s.restarts ≤ t.restarts ∧ (t.restarts = s.restarts → Solved N s.solves t) := by
    induction h with
    | refl => exact ⟨le_rfl, fun _ => ⟨by simp [hI0], by simp [hm0]⟩⟩
    | tail _ h ih =>
      obtain ⟨h0, ih⟩ := ih
      cases h with
      | refacPi => exact ⟨by simp [restart]; omega, by simp [restart]; omega⟩
      | refacDir => exact ⟨by simp [restart]; omega, by simp [restart]; omega⟩
      | mult hm => exact ⟨h0, fun hr => by have := ih hr; simp_all [Solved]⟩
      | none hm => exact ⟨h0, fun hr => by have := ih hr; simp_all [Solved]⟩
      | cutPi hm =>
        refine ⟨h0, fun hr => ?_⟩
        obtain ⟨h1, h2⟩ := ih hr
        have := Finset.card_le_card h1
        simp only [hm] at h2; exact ⟨h1, by simp only; omega⟩
      | skip hm hq hn =>
        refine ⟨h0, fun hr => ?_⟩
        obtain ⟨h1, h2⟩ := ih hr
        simp only [hm] at h2
        refine ⟨Finset.insert_subset (hN _ hq) h1, ?_⟩
        simp only [hm, Finset.card_insert_of_notMem hn]; omega
      | accept hm hq hn =>
        refine ⟨h0, fun hr => ?_⟩
        obtain ⟨h1, h2⟩ := ih hr
        have := card_lt h1 (hN _ hq) hn
        simp only [hm] at h2; exact ⟨h1, by simp only; omega⟩
      | cutDir hm hq hn =>
        refine ⟨h0, fun hr => ?_⟩
        obtain ⟨h1, h2⟩ := ih hr
        have := card_lt h1 (hN _ hq) hn
        simp only [hm] at h2; exact ⟨h1, by simp only; omega⟩
  refine ⟨fun hr => ?_, fun t' h' hr hr' => ?_⟩
  · obtain ⟨h1, h2⟩ := key.2 hr
    have := Finset.card_le_card h1
    cases hm : t.mode <;> simp only [hm] at h2 <;> omega
  · obtain ⟨h1, h2⟩ := key.2 hr
    have hle := Finset.card_le_card h1
    cases h' with
    | refacPi hm _ => simp only [hm] at h2; simp [restart]; omega
    | refacDir hm hq hn _ =>
      have := card_lt h1 (hN _ hq) hn
      simp only [hm] at h2; simp [restart]; omega
    | _ => simp at hr'; omega

/-! ### Where the result comes from -/

/-- The invariant behind `result_from_standing`. -/
def Fresh (s : PassState L) : Prop :=
  (∀ q ∈ s.I, s.dirAt q = some s.restarts) ∧
    match s.mode with
    | .needPi | .cut => True
    | .trying | .noneLeft => s.piAt = some s.restarts
    | .accepted q => s.piAt = some s.restarts ∧ s.dirAt q = some s.restarts

/-- **The result rests on one factorization.** When the pass ends with an accepted candidate `q`,
the multipliers, the direction of `q` and the directions of all candidates passed over come from the
standing factors. When it ends with none left, the multipliers and the directions of ALL candidates
under these multipliers do. -/
theorem result_from_standing {u : Bool} {e : ℕ} (h : Run true C (start u e) t) :
    (∀ q, t.mode = .accepted q → t.piAt = some t.restarts ∧ t.dirAt q = some t.restarts ∧
        ∀ p ∈ t.I, t.dirAt p = some t.restarts) ∧
      (t.mode = .noneLeft → t.piAt = some t.restarts ∧
        ∀ p ∈ C t.restarts, t.dirAt p = some t.restarts) := by
  have key : Fresh t ∧ (t.mode = .noneLeft → C t.restarts ⊆ t.I) := by
    induction h with
    | refl => exact ⟨⟨by simp [start], trivial⟩, by simp [start]⟩
    | tail _ h ih =>
      obtain ⟨⟨h1, h2⟩, -⟩ := ih
      have hup : ∀ (d : L → Option ℕ) (I : Finset L) (q : L) (r : ℕ), (∀ p ∈ I, d p = some r) →
          ∀ p ∈ insert q I, Function.update d q (some r) p = some r := by
        intro d I q r hd p hp
        by_cases hpq : p = q
        · subst hpq; simp
        · rw [Function.update_of_ne hpq]
          exact hd p ((Finset.mem_insert.mp hp).resolve_left hpq)
      cases h with
      | mult hm => exact ⟨⟨h1, rfl⟩, by simp⟩
      | none hm hC => simp only [hm] at h2; exact ⟨⟨h1, h2⟩, fun _ => hC⟩
      | skip hm hq hn =>
        simp only [hm] at h2
        exact ⟨⟨hup _ _ _ _ h1, by simpa only [hm] using h2⟩, by simp [hm]⟩
      | accept hm hq hn =>
        simp only [hm] at h2
        exact ⟨⟨fun p hp => hup _ _ _ _ h1 p (Finset.mem_insert_of_mem hp), h2, by simp⟩, by simp⟩
      | refacPi => exact ⟨⟨by simp [restart], trivial⟩, by simp [restart]⟩
      | refacDir => exact ⟨⟨by simp [restart], trivial⟩, by simp [restart]⟩
      | cutPi => exact ⟨⟨h1, trivial⟩, by simp⟩
      | cutDir => exact ⟨⟨h1, trivial⟩, by simp⟩
  obtain ⟨⟨h1, h2⟩, h3⟩ := key
  refine ⟨fun q hm => ?_, fun hm => ?_⟩
  · simp only [hm] at h2; exact ⟨h2.1, h2.2, h1⟩
  · simp only [hm] at h2; exact ⟨h2, fun p hp => h1 p (h3 hm hp)⟩

/-! ### Runs -/

/-- **A pass with a restart.** Two candidates, updated factors. Candidate `0` is tried and cannot
move; the solve for `1` fails its test and new factors are accepted; the multipliers are computed
again, both candidates are tried and none is left. Four direction solves for two candidates: the
bound `(1 + 1) * 2` is attained, and `0` was tried twice. -/
theorem restarted_run :
    ∃ t, Run true (fun _ => ({0, 1} : Finset (Fin 2))) (start true 1) t ∧ t.mode = .noneLeft ∧
      t.restarts = 1 ∧ t.solves = 4 ∧ t.piAt = some 1 ∧ t.dirAt 0 = some 1 ∧
      t.dirAt 1 = some 1 := by
  have p1 := Relation.ReflTransGen.single (Step.mult (clr := true)
    (C := fun _ => ({0, 1} : Finset (Fin 2))) (s := start true 1) rfl)
  have p2 := p1.tail (.skip (q := 0) rfl (by decide) (by decide))
  have p3 := p2.tail (.refacDir (q := 1) (e := 1) rfl (by decide) (by decide)
    ⟨by decide, by decide, by decide⟩)
  have p4 := p3.tail (.mult rfl)
  have p5 := p4.tail (.skip (q := 0) rfl (by decide) (by decide))
  have p6 := p5.tail (.skip (q := 1) rfl (by decide) (by decide))
  exact ⟨_, p6.tail (.none rfl (by decide)), rfl, rfl, rfl, rfl, rfl, rfl⟩

/-! ### If a restart kept the ineligible set -/

/-- With `I` kept, an accepted candidate still has multipliers and a direction from the standing
factors, and the multipliers behind "none is left" are current. -/
theorem kept_result {u : Bool} {e : ℕ} (h : Run false C (start u e) t) :
    (∀ q, t.mode = .accepted q → t.piAt = some t.restarts ∧ t.dirAt q = some t.restarts) ∧
      (t.mode = .noneLeft → t.piAt = some t.restarts) := by
  have key : match t.mode with
      | .needPi | .cut => True
      | .trying | .noneLeft => t.piAt = some t.restarts
      | .accepted q => t.piAt = some t.restarts ∧ t.dirAt q = some t.restarts := by
    induction h with
    | refl => trivial
    | tail _ h ih =>
      cases h with
      | mult => rfl
      | none hm _ => simpa only [hm] using ih
      | skip hm _ _ => simpa only [hm] using ih
      | accept hm _ _ => simp only [hm] at ih; exact ⟨ih, by simp⟩
      | _ => trivial
  exact ⟨fun q hm => by simpa only [hm] using key, fun hm => by simpa only [hm] using key⟩

/-- With `I` kept, no candidate is tried twice after it was found ineligible, so there are at most
`|N|` direction solves and one more for each restart. -/
theorem kept_solves_le (hN : ∀ k, C k ⊆ N) {u : Bool} {e : ℕ} (h : Run false C (start u e) t) :
    t.solves ≤ t.restarts + N.card := by
  have key : Solved N t.restarts t := by
    induction h with
    | refl => exact ⟨by simp [start], by simp [start]⟩
    | tail _ h ih =>
      obtain ⟨h1, h2⟩ := ih
      have hle := Finset.card_le_card h1
      cases h with
      | mult hm => simp only [hm] at h2; exact ⟨h1, h2⟩
      | none hm _ => simp only [hm] at h2; exact ⟨h1, h2⟩
      | cutPi hm => simp only [hm] at h2; exact ⟨h1, by simp only; omega⟩
      | skip hm hq hn =>
        simp only [hm] at h2
        refine ⟨Finset.insert_subset (hN _ hq) h1, ?_⟩
        simp only [hm, Finset.card_insert_of_notMem hn]; omega
      | accept hm hq hn =>
        simp only [hm] at h2
        have := card_lt h1 (hN _ hq) hn
        exact ⟨h1, by simp only; omega⟩
      | cutDir hm hq hn =>
        simp only [hm] at h2
        have := card_lt h1 (hN _ hq) hn
        exact ⟨h1, by simp only; omega⟩
      | refacPi hm _ =>
        simp only [hm] at h2
        exact ⟨by simpa [restart] using h1, by simp [restart]; omega⟩
      | refacDir hm _ _ _ =>
        simp only [hm] at h2
        exact ⟨by simpa [restart] using h1, by simp [restart]; omega⟩
  obtain ⟨h1, h2⟩ := key
  have hle := Finset.card_le_card h1
  cases hm : t.mode <;> simp only [hm] at h2 <;> omega

/-- **Keeping the ineligible set mixes factorizations.** The run of `restarted_run` with `I` kept:
candidate `0` is not tried again, and the pass ends with none left although the direction of `0`
came from the replaced factors. -/
theorem kept_set_mixes :
    ∃ t, Run false (fun _ => ({0, 1} : Finset (Fin 2))) (start true 1) t ∧ t.mode = .noneLeft ∧
      t.restarts = 1 ∧ t.piAt = some 1 ∧ t.dirAt 1 = some 1 ∧ t.dirAt 0 = some 0 := by
  have p1 := Relation.ReflTransGen.single (Step.mult (clr := false)
    (C := fun _ => ({0, 1} : Finset (Fin 2))) (s := start true 1) rfl)
  have p2 := p1.tail (.skip (q := 0) rfl (by decide) (by decide))
  have p3 := p2.tail (.refacDir (q := 1) (e := 1) rfl (by decide) (by decide)
    ⟨by decide, by decide, by decide⟩)
  have p4 := p3.tail (.mult rfl)
  have p5 := p4.tail (.skip (q := 1) rfl (by decide) (by decide))
  exact ⟨_, p5.tail (.none rfl (by decide)), rfl, rfl, rfl, rfl, rfl⟩

/-! ### Agreement with the label model -/

section Agreement

open Phase1RT (Path PState PStep Ev Lab num)

variable {X V : Type*} {pin struct : L → Prop}

/-- The label model has no separate state for the multiplier solve. -/
def toLabelMode : Mode L → Phase1RT.Mode L
  | .needPi | .trying | .cut => .pricing
  | .accepted q => .picked q
  | .noneLeft => .noneLeft

/-- The number of tries in a path: candidates skipped or picked. -/
def tries : List (Ev L) → ℕ
  | [] => 0
  | .skip _ :: es | .pick _ :: es => tries es + 1
  | _ :: es => tries es

/-- The number of restarts on new factors in a path. -/
def refacs : List (Ev L) → ℕ
  | [] => 0
  | .refactor :: es => refacs es + 1
  | _ :: es => refacs es

omit [DecidableEq L] in
theorem tries_app (a b : List (Ev L)) : tries (a ++ b) = tries a + tries b := by
  induction a with
  | nil => simp [tries]
  | cons e a ih => cases e <;> simp [tries, ih] <;> omega

omit [DecidableEq L] in
theorem refacs_app (a b : List (Ev L)) : refacs (a ++ b) = refacs a + refacs b := by
  induction a with
  | nil => simp [refacs]
  | cons e a ih => cases e <;> simp [refacs, ih] <;> omega

/-- **The two pricing models agree.** If every candidate is an unpinned nonbasic or superbasic
label, a run that was not cut short is a path of the label model with the same ineligible set, the
same result and the same number of restarts. The path's tries are the run's direction solves without
those that failed their test, of which there is at most one per restart. -/
theorem run_is_path (st : L → Lab) (x : X) (v : V) (r : ℕ)
    (hC : ∀ k, ∀ q ∈ C k, ¬ pin q ∧ ((∃ b, st q = .nonb b) ∨ st q = .super))
    {u : Bool} {e : ℕ} (h : Run true C (start u e) t) (hc : t.mode ≠ .cut) :
    ∃ es n, Path true pin struct (⟨st, x, v, ∅, .pricing, 0, r⟩ : PState L X V) es
      ⟨st, x, v, t.I, toLabelMode t.mode, n, r⟩ ∧ refacs es = t.restarts ∧
      tries es ≤ t.solves ∧ t.solves ≤ tries es + refacs es := by
  have app : ∀ {a b c : PState L X V} {es : List (Ev L)} {e : Ev L}, Path true pin struct a es b →
      PStep true pin struct b e c → Path true pin struct a (es ++ [e]) c := by
    intro a b c es e h h'
    induction h with
    | nil => exact .cons h' .nil
    | cons h1 _ ih => exact .cons h1 (ih h')
  induction h with
  | refl => exact ⟨[], 0, .nil, rfl, le_rfl, le_rfl⟩
  | tail _ hs ih =>
    cases hs with
    | mult hm =>
      obtain ⟨es, n, hp, hn⟩ := ih (by simp [hm])
      exact ⟨es, n, by simpa [hm, toLabelMode] using hp, hn⟩
    | skip hm hq hn =>
      obtain ⟨es, n, hp, h1, h2, h3⟩ := ih (by simp [hm])
      exact ⟨_, n + 1, by
        simpa [hm, toLabelMode] using
          app hp (.skip (by simp [hm, toLabelMode]) hn (hC _ _ hq).1 (hC _ _ hq).2),
        by simp [refacs_app, refacs, h1], by simp [tries_app, tries]; omega,
        by simp [tries_app, refacs_app, tries, refacs]; omega⟩
    | accept hm hq hn =>
      obtain ⟨es, n, hp, h1, h2, h3⟩ := ih (by simp [hm])
      exact ⟨_, n + 1, by
        simpa [hm, toLabelMode] using
          app hp (.pick (by simp [hm, toLabelMode]) hn (hC _ _ hq).1 (hC _ _ hq).2),
        by simp [refacs_app, refacs, h1], by simp [tries_app, tries]; omega,
        by simp [tries_app, refacs_app, tries, refacs]; omega⟩
    | none hm _ =>
      obtain ⟨es, n, hp, h1, h2, h3⟩ := ih (by simp [hm])
      exact ⟨_, n, by
        simpa [hm, toLabelMode] using app hp (.endNone (by simp [hm, toLabelMode])),
        by simp [refacs_app, refacs, h1], by simp [tries_app, tries]; omega,
        by simp [tries_app, refacs_app, tries, refacs]; omega⟩
    | refacPi hm _ =>
      obtain ⟨es, n, hp, h1, h2, h3⟩ := ih (by simp [hm])
      exact ⟨_, 0, by
        simpa [hm, toLabelMode, restart] using app hp (.refactor (by simp [hm, toLabelMode])),
        by simp [refacs_app, refacs, h1, restart], by simp [tries_app, tries, restart]; omega,
        by simp [tries_app, refacs_app, tries, refacs, restart]; omega⟩
    | refacDir hm _ _ _ =>
      obtain ⟨es, n, hp, h1, h2, h3⟩ := ih (by simp [hm])
      exact ⟨_, 0, by
        simpa [hm, toLabelMode, restart] using app hp (.refactor (by simp [hm, toLabelMode])),
        by simp [refacs_app, refacs, h1, restart], by simp [tries_app, tries, restart]; omega,
        by simp [tries_app, refacs_app, tries, refacs, restart]; omega⟩
    | cutPi => exact absurd rfl hc
    | cutDir => exact absurd rfl hc

/-- **Work of a whole pass** in terms of the labels: with `nx + m` labels and `m` basic ones, and
candidates that are not basic, at most `22 * nx` direction solves. -/
theorem pass_solves_le [Fintype L] {st : L → Lab} {nx m : ℕ} (hC : ∀ k, ∀ q ∈ C k, st q ≠ .basic)
    (hL : Fintype.card L = nx + m) (hB : num .basic st = m) {u : Bool} {e : ℕ}
    (h : Run true C (start u e) t) : t.solves ≤ 22 * nx := by
  have h1 := solves_le (N := Finset.univ.filter fun l => st l ≠ .basic)
    (fun k q hq => by simp [hC k q hq]) h
  have h2 : (Finset.univ.filter fun l => st l = .basic).card
      + (Finset.univ.filter fun l => ¬ st l = .basic).card = Fintype.card L := by
    rw [Finset.card_filter_add_card_filter_not]; rfl
  unfold num at hB
  have h3 : (Finset.univ.filter fun l => st l ≠ .basic).card = nx := by
    show (Finset.univ.filter fun l => ¬ st l = .basic).card = nx
    omega
  rw [h3] at h1
  exact h1.trans (Nat.mul_le_mul_right _ (by split_ifs <;> omega))

end Agreement

end PricingRestart

end QpKernelProofs
