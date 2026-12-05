# PREFREEZE-GATES r2: clarification of G3.5 before any G3/G4 reading

Follows `PREFREEZE-GATES.md` (c33617bd1), which stays in force except as stated here. **No G3 or G4 data had been read
when this was written.** One G3 row had been produced; its agreement data was never read. Trigger: the CANON simulator
found certified exits (BRITGAS, mi = 0) where design 2.6.2 step 5 cannot be carried out as written. The highest-key
dependent support column is an EQUALITY row, and ν then has no sign-constrained member, so no leaver exists.

## G3.5a Purification over sign-constrained dependences only (governing)
Step 5 runs over dependent support columns h that are sign-constrained: working inequality rows of A. In the reduced
form, pins carry no ν entry.
- When no such column remains, purification stops. This is not a failure.
- Remaining dependence confined to equality rows is left in place. Equalities are always exported (always in A), so
  the export SET is unaffected. Step 4's least-norm solution already makes their multipliers unique, which is the
  property G3.6 measures.
- The event is counted (`canon_eq_dependence_kept`).

## Reported alongside (not governing)
For every re-identified pair, the reading also records whether the literal r1 rule would have been a FALLBACK
(`fail_noleaver`) on either side. It reports the agreement counts under that rule. Readers get both numbers, and the
choice between them goes to the settler as a ruling item.

## Implementation choices confirmed for G3/G4
These are the CANON agent's interpretation items 1–9 of its 2026-11-26 hand-back, adopted as stated:
1. reduced-form rank-revealing QR by deflation;
2. QR work n_F·m_A·min(n_F, m_A);
3. W\* rows outside A dropped, re-gate judges;
4. the pin update through z = z_W + A_rowsᵀ|_P(λ − λ_W), with breaches counted and re-gated;
5. S_v pins = A-pins with z ≠ 0 plus kFixed, and S_c = all A-pins;
6. agreement over every equality multiplier, exported rows and pins;
7. the κ_A-valley binning, reported only;
8. G4 summary-only logs;
9. δ_m and η passed by env. G3 uses G1's resulting values, so G3 is read only after G1.
