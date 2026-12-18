# Proof process

## Purpose

The proofs in this directory do three things:

1. They settle design questions with evidence.
2. They fix exactly what the code must assert or test.
3. They keep the documentation honest.

They are theorems about models and rules. They are not claims that a solver run converges.

## Rules

1. **Statements first.** Before any long proof, submit the signatures, the hypothesis
   list, the code anchors and the shape of each assert, for review.
2. **Review before trust.** Every batch is UNREVIEWED until an independent faithfulness review
   signs it off. That review checks each statement against its paper and each model against the
   code at its anchors. A batch gets one fix round and then one scoped re-review. README wording
   changes only after sign-off.
3. **Conditional schemas.** If a theorem's hypothesis is the hard part, the theorem is a
   "conditional schema". Never call it "closed" or "proved for the solver", and never say it
   "licenses <a specific patch>". A theorem licenses the mathematical direction of a change. The
   code change needs its own contract sheet and its own tests.
4. **Classify every refutation.** Each counterexample or refutation states its class in its
   docstring:
   - **SHIPPED-BEHAVIOUR:** concrete inputs plus a code path, at shipped constants and validated
     options.
   - **RULE-LEVEL:** about the acceptance relation or the rule only.
   - **LOGICAL COUNTERMODEL:** cannot happen in shipped code.
5. **Consistency models.** Every large hypothesis set comes with an explicit consistency model,
   plus a list of the regimes that model does NOT exercise. A degenerate witness is labelled as
   degenerate.
6. **Satisfiable hypotheses.** A real solver must be able to satisfy the hypotheses. Gate them
   the way the paper does: per tolerance level, on the tail, near non-critical points. Name every
   constant. Say where constraint qualification and compactness enter.
7. **Disclose tolerance gaps everywhere.** Gaps between the exact Lean model and the toleranced
   code (classification tolerances, approximate stationarity, norms) are disclosed in EVERY
   docstring that makes a claim about the code, not just once.
8. **Same norm, same measure, same point.** A model quantity must be the quantity the code reads
   at the anchor.
9. **Contract sheets.** Each code-facing module has a contract sheet in `proofs/lean/contracts/`.
   The sheet maps each hypothesis to the shape of an assert or test, or marks it as not
   code-assertable.
10. **Hygiene.**
    - No `sorry`, no added axioms, no `native_decide`.
    - Regenerate the audit file in every commit.
    - The audit files (`axioms.txt`, `qp-kernel-axioms.txt`, `globalization-axioms.txt`) are
      generated from their `*Axioms.lean` lists. New entries are appended at the end; every
      earlier entry stays byte-identical and in its place. Amended 2026-12-18: a commit that
      retires a theorem, and declares the retirement in its statement sheet, removes that
      theorem's entry from the list. The diff of the audit file is then exactly the declared
      retired entries removed and the new entries appended; every other line is unchanged and in
      order. A retired theorem's statement lives in the history. A retired declaration no longer
      exists in the tree (a grep of the `.lean` files finds no declaration of the name), so a
      surviving theorem cannot silently drop out of the audit; a rename retires the old name and
      appends the new one.
    - The only axioms allowed are `propext`, `Classical.choice` and `Quot.sound`.
    - Pin every code anchor to a commit.
    - Cite a paper by page or equation from the copy held. Otherwise mark the citation
      UNVERIFIED-AGAINST-SOURCE.
11. **Sources.**
    - Papers live outside the repository and never go in git.
    - GPL/LGPL solver source may be read but never copied.
    - SNOPT and LUSOL source is never read.
