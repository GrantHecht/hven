# Design principles

These are the standing principles hven is designed and judged by. They bind
every change to the solvers, their options and their documentation. The binding
short form is section 9 of `CLAUDE.md`; this page is the full text and the
reasoning behind it. Where this page and `CLAUDE.md` touch the same subject
(licences in §6, measurement in §7), `CLAUDE.md` is the rule and this page
does not restate it.

## 1. The goal

hven aims to be the best available NLP solver: an open-source solver that
outperforms IPOPT and can replace SNOPT. "Best" is measured on robustness and
cost over a broad corpus, and it is only meaningful if every answer the solver
gives can be trusted.

So every algorithmic component carries the guarantee that the theory of its
method provides: convergence where the method converges, finiteness and freedom
from cycling where the method terminates, and no false "optimal" or false
"infeasible" verdict ever. The guarantee is the goal. Conformity to a paper is
not a goal in itself; a published method is the usual way to obtain a
guarantee, not the only way, and hven departs from one when it can show that the
departure keeps the guarantee or buys something measurably better (sections 2
and 3).

## 2. Departures from what comparable solvers do

A state-of-the-art solver sometimes has to do things differently from the
standard of its class, and that is acceptable. What is not acceptable is a
departure nobody can defend. Every departure from what comparable solvers do is
backed by evidence that it is the best available choice.

- **Ask first whether to keep the choice.** When a defect traces to a design
  choice that differs from the class norm, the first question is whether to keep
  that choice, not how to compensate for it. Compensations stacked on an
  unexamined departure are how a component drifts away from both the standard
  and its own theory.
- **Unevidenced departures are debts.** A departure without evidence is
  recorded as a debt together with the experiment that would settle it, and is
  settled by running that experiment.
- **Know the class norm before designing.** Before designing a component or a
  fix, establish what comparable solvers do: from their source where it is open,
  and from papers and manuals where it is not. The licence rules of `CLAUDE.md`
  §6 apply: any open solver's source may be read as a reference, and is never
  copied, translated line by line or vendored; closed-source solvers are known
  only from their published documents. Cite what was consulted. Where hven can
  do better than the standard, it should, and the evidence says so.

## 3. Deviations from a method's theory

Every deviation from the theory of the method a component implements is sorted
into exactly one of three classes, and handled accordingly:

1. **It breaks a guarantee and has no measured benefit.** Conform to the
   published method.
2. **It may keep the guarantee.** Prove that it does. Keep it only if the proof
   holds and the deviation also measures no worse than the published method.
3. **It trades a guarantee for a measured practical gain.** Keep it, label it
   truthfully as such in the code and the documentation, and pair it with a
   safeguard that restores the guarantee in the limit (for example, a fallback
   to the faithful rule after a bounded number of uses).

An example of the first class: in 0.2.1 the interior-point default search became Waechter and
Biegler 2006's (Ipopt's): a line search that never commits an untested step, nested l1
restoration, the monotone barrier schedule, Algorithm IC's inertia correction and the constant
multiplier start of Sec. 3.6. Measured against
the v0.2.0 search on the CHANGELOG's set (142 problems, cold starts) it solves 131 against 130
and gives 0 wrong answers against 1.
The v0.2.0 search stays selectable through the experimental keys, as a measured alternative, not
as the default.

Where no theory exists for something hven does, develop it. A component with no
theory behind it is not exempt from these rules; it is the most urgent case of
them.

## 4. Formalization

Every in-house design decision — one that is not a published method — whose
correctness claim can be formalized is formalized in Lean, under
`proofs/lean/`. That covers invariants, termination and finiteness,
no-false-verdict guarantees, and the exact-arithmetic specification of an
acceptance, exchange or resume rule.

- A published method implemented faithfully is not re-proved. What it needs is
  the link between the model and the code, backed by tests and asserts. A
  deviation from a published method is an in-house decision and falls under the
  rule above.
- Claims that cannot be formalized — floating-point behaviour beyond the
  standard-model lemmas, empirical tuning — are justified by measurement, and
  say that they are.
- An in-house formalizable decision is not called stable or optimal until its
  statement is proved.
- Proofs carry no `sorry` and introduce no new axioms. A statement must be
  faithful to the source it cites (the code, the paper, the note), and statement
  faithfulness is reviewed independently of whoever wrote the proof: a proof of
  the wrong statement is worth nothing.

## 5. Selectable alternatives

Every strategy a user can select — acceptance mechanisms such as the filter and
the funnel, restoration modes, subproblem engines, and the like — is a
first-class implementation, judged against its own theory and not against
whichever alternative happens to be the default. Code elsewhere in the solver
may, and should, behave differently depending on which strategy is active when
that is what makes each one correct.

An alternative that is not yet an optimal implementation ships only if it is
labeled truthfully as experimental or work in progress. "Experimental" is a
transit state, not a resting place:

- Each experimental option carries a promotion criterion, the experiment that
  tests it, and removal as the outcome if it fails.
- The register of experimental options is reviewed at every milestone close.
- Eventually every implementation is optimal. Options that do not get there are
  removed, leaving a tombstone so that an old configuration naming them is
  refused with a clear message rather than silently reinterpreted.

## 6. How a change is judged

The measurement rules themselves — what is asserted, the serial and co-run
protocols, provenance — are `CLAUDE.md` §7. This section says what a change
must show.

- **Hard gates.** Zero wrong answers: no false optimal, no false infeasible, no
  oracle violation. For a change behind an experimental option, the option-off
  path is unchanged. A change that fails a hard gate does not land.
- **Everything else is a net judgement over the corpus**, preferably over a
  perturbed ensemble rather than a single run of each problem. A single cell
  that moves from a correct answer to an honest failure is investigated and
  reported; it is not a veto.
- **Evidence is taken under the configuration that ships.** A result measured
  under settings users will not run says nothing about the release.
- **An implementer does not edit its own judge.** The oracle and the gate
  expectations that judge a change are not edited by whoever made the change;
  a needed change to them is made and reviewed separately.

## 7. The working sequence

A component is brought in line with these principles in a fixed order:

1. **Audit** — inventory its design choices against comparable solvers and
   against the theory of its method.
2. **Proof or counterexample** — for each in-house or deviating choice.
3. **Experiment** — on the full corpus, under the rules of section 6.
4. **Change** — only then.

Each milestone opens with a design audit and closes with a review of the
experimental register and of the list of open guarantee and formalization
debts. When an audit shows that a component's design is wrong, the component is
rebuilt rather than repaired piece by piece; stacked repairs on a wrong design
cost more and guarantee less.

## 8. Honesty of the public surface

The documentation is the user contract. A user who reads it must be able to
trust it, so each of these is a defect, fixed like any other bug:

- an option that does nothing;
- a documented preset or configuration that does not exist;
- a non-optimal option presented as stable.

Results obtained by running closed-source or licensed solvers on project
machines are never published in this repository. Comparisons against
open-source solvers, and against results that third parties have published,
are fine.

## 9. Open debts

This page states principles; it does not track their status. The
design-departure audits, the register of experimental options and the
formalization queue are kept under `docs/notes/` (the 2026-12 design-departure
and selectable-strategies notes and their successors), and are updated at each
milestone close.
