# The v0.2.0 docs index: inventory, classification, and a link-check proposal

**Status: DRAFT** on `mac/docs-index`, cut from the truth-pass head `5305608b0`, for the release
lead to review and re-sequence after the API-round rebase. The owner's constraint (Grant): user
documentation stays Markdown; `README.md` links to the docs index `docs/README.md`, which links to
every user-facing page.

This branch rewrites `README.md` and `docs/README.md` and adds this note. It does not edit the six
pages the API round is still changing (`trace-schema-v1.md`, `migration-0.2.md`,
`getting-started.md`, `qp-subproblems.md`, `counters-reference.md`, `options-reference.md`); the
index only links them, with one-liners written against their text at `5305608b0`.

## 1. Inventory

At `5305608b0`, `docs/` holds 127 tracked files: 33 outside `docs/notes/`, and 94 Markdown notes
in `docs/notes/` (one of them a template). Classes:

- **user**: part of the user contract (guides, references, format specs). Linked from the index.
- **contributor**: how the project is designed, tested, measured and built. Linked from the index
  in its own, last section, marked as not needed to use the library.
- **internal**: dated engineering records, plans and audits. Not linked from the index.

| File | Class | Note |
| --- | --- | --- |
| `docs/README.md` | index | the index itself |
| `docs/getting-started.md` | user | in flight (API round) |
| `docs/guides/choosing-a-solver.md` | user | |
| `docs/guides/snopt-like-configuration.md` | user | carries a stale "API not locked until the M8 close" warning; revisit after the round |
| `docs/options-reference.md` | user | generated; in flight |
| `docs/counters-reference.md` | user | generated; in flight; **was missing from the previous index** |
| `docs/counters.md` | user | |
| `docs/trace-schema-v1.md` | user | in flight |
| `docs/qp-subproblems.md` | user | in flight |
| `docs/concurrency.md` | user | cites `docs/notes/` ledger lines as provenance (as code-spans, not links) |
| `docs/assembly-protocol.md` | user | |
| `docs/migration-0.2.md` | user | in flight |
| `docs/migration/2026-09-m6-api-break.md` | user | the previous break's guide |
| `docs/trace-schema-v0.md` | user (legacy) | ambiguous, see section 2 |
| `docs/qp-dump-format.md` | user (format) | ambiguous, see section 2 |
| `docs/pattern-hash.md` | user (format/key) | ambiguous, see section 2 |
| `docs/design-principles.md` | contributor | |
| `docs/testing.md` | contributor | |
| `docs/measurement.md` | contributor | |
| `docs/ci.md` | contributor | |
| `docs/build.md` | contributor | |
| `docs/evidence/README.md` | contributor | ambiguous, see section 2 |
| `docs/evidence/MANIFEST.tsv` | contributor (data) | linked from `evidence/README.md`, not from the index |
| `docs/consumed-surface-audit.md` | internal | a dated audit run (2026-08-09) |
| `docs/audit/static-scan-2026-08-09.csv` | internal | that audit's data |
| `docs/retarget-design.md` | internal | historical design record; says so in its banner |
| `docs/retarget-design-sqp.md` | internal | the same |
| `docs/dockets/README.md` | internal | the migration docket's index; ambiguous, see section 2 |
| `docs/dockets/2026-08-09-*.md` (4) | internal | docket records |
| `docs/superpowers/plans/2026-08-21-m4-task5-sqp-level2-consumption.md` | internal | an agent implementation plan |
| `docs/notes/**` (94) | internal | dated notes, plans, ledgers, briefs, designs |

Outside `docs/`, the index also links `examples/README.md` (user: the ten example programs) and
`CHANGELOG.md` (user). Counts outside `docs/notes/`: the index itself, 15 user pages (12 plus the three ambiguous
format/legacy pages), 6 contributor pages plus the manifest data file, and 10 internal files.

**`README.md` before this branch** (22 lines): a two-sentence description (two engines, shared
"sparse linear algebra, KKT assembly, warm-start currency and globalization primitives", MKL or
Accelerate, Apache-2.0); a status paragraph ("the API names are frozen for the 0.2 line"; CMake
consumption by `add_subdirectory` or `find_package`; `<hven/hven.h>`); three links (getting
started, the docs index, the examples); the name's origin. Two of its claims were not true at
`5305608b0`: globalization is engine-private (CLAUDE.md section 1), and the API round was still
renaming names (CHANGELOG "Unreleased"). The draft drops both. It had no requirements, build or
install section of its own.

**Missing page.** `docs/stability.md` is cited ten times in nine files (the experimental option and
counter headers under `include/hven/experimental/`, `core/experimental_counters.h`,
`solver/experimental_options.h`, `solver/options_reference.h`, `tests/compat/abi_layout.cpp`,
`tests/compat/consumer.cpp`) and does not exist at `5305608b0`. If the API round adds it, it is a
user page and belongs in the index's "Versions and migration" section (stability tiers and the
patch-release rule); if not, those comments are a dangling reference the truth pass should fix.
The link check proposed below would not catch it: it is a path in a C++ comment, not a Markdown
link.

## 2. Ambiguous cases

- **`trace-schema-v0.md`.** A format spec, but only of frozen artifacts that are no longer in the
  tree (they are manifest rows, `evidence/README.md`). Recommendation: keep it linked, under
  "Versions and migration", described as superseded; a user reading an old v0 stream needs it.
- **`qp-dump-format.md`.** The library writes these dumps on a user option (the SQP's QP dump
  directory), so the format is user-visible, but its readers are test-side (`tests/qp/support/`,
  the oracle harness). Recommendation: user, under "Formats and keys".
- **`pattern-hash.md`.** `hven::pattern_hash` is in a public header (`core/pattern_hash.h`), so its
  contract is user-facing; the page is mostly the key's engineering argument. Its sentence that
  the warm-start consumer "is not wired up yet" should be checked in the truth pass.
  Recommendation: user, under "Formats and keys".
- **`evidence/README.md`.** Explains where the out-of-tree evidence lives; useful to anyone
  following a `docs/notes/data/...` citation, which only contributor pages and notes make.
  Recommendation: contributor.
- **`dockets/README.md`, `retarget-design*.md`, `consumed-surface-audit.md`.** The previous index
  linked these under "Engineering records". They are dated records whose names are those of their
  time. With them unlinked from the index, `dockets/README.md` has no inbound Markdown link at
  all (the retarget pages and the audit link each other). Recommendation: after the rebase, move
  them (and `docs/audit/`, `docs/superpowers/`) under `docs/notes/`, which is where the repository
  keeps dated records, so `docs/` top level is only index-linked pages; until then, the index names
  them in prose without links.
- **`concurrency.md`.** User contract, but written with ledger provenance inline. Keep it as user;
  a later edit could move the provenance to a footnote section.
- **Contributor pages in the user index at all.** The owner constraint requires every user page to
  be linked; it does not forbid linking more. The draft keeps the six contributor pages in a last,
  labeled section so they stay discoverable from `README.md`. If the release lead wants the index
  user-only, they move to a `CONTRIBUTING.md` (not drafted here).

## 3. The index structure (as drafted)

1. **Start here** (in order): getting-started, guides/choosing-a-solver, examples/README.
2. **Reference**: options-reference, counters-reference, counters, trace-schema-v1, qp-subproblems,
   concurrency, assembly-protocol.
3. **Guides for a specific use**: guides/snopt-like-configuration.
4. **Formats and keys**: qp-dump-format, pattern-hash.
5. **Versions and migration**: CHANGELOG, migration-0.2, migration/2026-09-m6-api-break,
   trace-schema-v0. (`stability.md` goes here if it lands.)
6. **The project, for contributors**: design-principles, testing, measurement, ci, build,
   evidence/README.
7. A closing paragraph naming the internal records without linking them.

One-liners to revisit after the API round lands: getting-started (its section list), options-
reference (the tier names), counters-reference (the tier names), trace-schema-v1 (the section
numbering, "section 8 is the human trace"), qp-subproblems (the `kInexact` reasons wording), and
migration-0.2 (the list of groups).

## 4. Link-check test proposal (not implemented)

**The rule.** Every relative Markdown link in the checked pages resolves to an existing file or
directory in the tree, and every fragment on a link to a Markdown file resolves to an anchor in
that file.

**Shape: a Python script wired as a CTest test, the `HeaderDocs.InSync` pattern.** Add
`scripts/check_doc_links.py`, and register it in the top-level `tests/CMakeLists.txt` (it checks
the repository, not a component, so it sits with `HeaderSelfContained` rather than in a component
directory):

```cmake
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME DocLinks.Resolve
        COMMAND Python3::Interpreter -I "${HVEN_REPO_ROOT}/scripts/check_doc_links.py"
                --repo "${HVEN_REPO_ROOT}")
    add_test(NAME DocLinks.SelfTest
        COMMAND Python3::Interpreter -I "${HVEN_REPO_ROOT}/scripts/check_doc_links.py"
                --selftest)
else()
    message(STATUS "hven tests: DocLinks.* need python3; not registered")
endif()
```

The files to mirror: `tests/solver/CMakeLists.txt` (`HeaderDocs.InSync`, which runs
`scripts/sync_header_docs.py --check --repo ${HVEN_REPO_ROOT}` under `Python3::Interpreter -I` and
is registered only when Python 3 is found) and `tests/qp/CMakeLists.txt` (`QpDump.PythonReader`,
the same guard around a self-test script). Like them it is a text check that needs no compiled
code, so it costs the build nothing and runs in every CI lane's existing `ctest` step.

Why not the alternatives:

- **A gtest** (the `QpSubproblemsDoc.ConstantsMatch` shape, `tests/solver/test_qp_subproblems_doc.cpp`
  reading the page through `HVEN_SOURCE_DIR`). That shape is right when the doc must agree with a
  constant in the code, because the test then links the code. A link check reads no code: a C++
  Markdown walker would be a compile and a link of a test executable for a job the existing
  Python checks already do, and could not be run without a build tree.
- **A CMake `-P` script.** No Python dependency, but slug computation and link parsing in CMake
  regex are fragile and hard to self-test.
- **A `scripts/` check run only by hand or by CI.** It would not run in a developer's `ctest`,
  which is where the `HeaderDocs` drift is caught today.

The script also runs standalone, without a build tree: `python3 scripts/check_doc_links.py`
from anywhere in the checkout.

**Repository root.** Under CTest it is `--repo ${HVEN_REPO_ROOT}`, the absolute path
`tests/CMakeLists.txt` already computes (`get_filename_component(HVEN_REPO_ROOT
"${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)`), so the answer is the same in every build directory
and on every platform. Standalone, the default is `Path(__file__).resolve().parent.parent`. All
path work is `pathlib`; link targets are percent-decoded and joined to the linking file's
directory, never to the current directory.

**What it checks.**

- Sources: `README.md`, `CHANGELOG.md`, `examples/README.md` and `docs/**/*.md` except
  `docs/notes/**`.
- Inline links and images `[text](target)` / `![alt](target)`, angle-bracket targets, and
  reference-style definitions `[label]: target`.
- A plain target must exist as a file or a directory (GitHub renders a directory link as a tree
  view; `notices/` is linked that way). The match is **case-exact** (compared against the
  directory listing), because macOS and Windows file systems are case-insensitive and GitHub is
  not; a link that only resolves case-insensitively would pass locally and break on GitHub.
- A fragment on a `.md` target (or a bare `#fragment`, meaning the same file) must name an
  anchor of the target: a GitHub heading slug (lowercase; drop every character that is not a
  word character, `-` or space; spaces become `-`; the n-th repeat of a slug gets `-n`), or an
  explicit `<a id="...">` / `<a name="...">` (`counters-reference.md` uses these). Headings inside
  fenced code blocks are not anchors.
- A fragment on a non-Markdown target (`file.cpp#L10`) is not checked; the file must exist.
- A target with a trailing `:line` (`src/x.cpp:120`) is a missing file, as on GitHub.

**What it ignores.**

- External links: any target with a URI scheme (`https:`, `http:`, `mailto:`). Checking them
  needs the network, which a unit test must not; a separate, manual or scheduled CI job could.
- Text inside fenced code blocks and inline code spans (paths in backticks are citations, not
  links).
- `docs/notes/**` as a source. Notes are dated records that keep the paths of their day; at
  `5305608b0` a dry run of this rule finds 26 broken links in them (all in
  `2026-09-m6-w5-t6-ownership.md`: line-numbered links into the since-moved
  `src/drivers/sqp_driver.cpp`), and §7's no-silent-rewrite discipline argues against fixing a
  record for a checker. A link from a checked page **into** `docs/notes/` is still checked as a
  target. An `--include-notes` flag reports the notes' links without failing.

**Self-test.** `--selftest` builds a small fixture tree in a temporary directory (a good link, a
missing file, a missing anchor, a duplicate-heading anchor, a case-mismatched link, a link inside
a code fence, an external URL) and asserts the checker flags exactly the expected ones, the way
`scripts/check_bench_stamp_selftest.sh` proves `check_bench_stamp.sh` can fail.

**Failure output.** One line per broken link, `path:line: <kind> <target>`, then a count; exit 1
on any. The message says how to run the check standalone.

**Dry run at `5305608b0`, with this branch's two rewrites** (a throwaway prototype of the rules
above, not committed): 0 broken links in the 32 Markdown files it read (`README.md` plus
`docs/**` outside `docs/notes/`; the prototype did not read `CHANGELOG.md` or
`examples/README.md`); 26 inside `docs/notes/`, as above.

## 5. Left for after the rebase

- Re-read the six in-flight pages and correct their one-liners (section 3's list).
- `docs/stability.md`: link it if the round adds it; otherwise raise the ten dangling citations.
- The `snopt-like-configuration.md` status warning and `pattern-hash.md`'s "not wired up yet"
  sentence: truth-pass items, not index items.
- The moves of section 2 (internal records under `docs/notes/`), if the release lead agrees;
  each move needs its inbound links (in notes and the retarget pages) updated in the same commit.
- `README.md`'s "Status" paragraph says the 0.2.0 interface is "in its final API round"; at the
  tag it becomes a statement of what 0.2.0 promises.
- Implementing the link check (section 4).

## 6. Addendum: three pages added on this branch

`docs/stability.md`, `docs/statuses.md` and `docs/known-limitations.md` were added on this branch
(new files only) and indexed: stability under "Versions and migration", the other two under
"Reference". `docs/stability.md` is the page the header and test citations of section 1 expected;
section 1's "missing page" paragraph is answered by it. Its trace-region paragraph restates
`docs/trace-schema-v1.md` section 6.1 as it reads on the API-round branch and is to be confirmed
after the rebase.

## 7. Vocabulary sites: "break window" / "milestone" where a release is meant (for the lead to confirm; not edited)

Public headers (doc comments):
- `include/hven/solver/options_reference.h:22` "Documented and stable between break windows."
- `include/hven/solver/options_reference.h:24-25` "may change in any milestone, without a break window."
- `include/hven/ipm/ipm_options.h:20` "documented and stable between break windows"
- `include/hven/ipm/ipm_options.h:22` "MAY CHANGE IN ANY MILESTONE, without a break window."
- `include/hven/ipm/ipm_options.h:162` "MAY CHANGE IN ANY MILESTONE, outside the break windows that"
- `include/hven/ipm/ipm_options.h:402` "The research tier. May change in any milestone."
- `include/hven/sqp/sqp_options.h:19` "documented and stable between break windows."
- `include/hven/sqp/sqp_options.h:20` "MAY CHANGE IN ANY MILESTONE, without a break window."
- `include/hven/sqp/sqp_options.h:111` "MAY CHANGE IN ANY MILESTONE, outside the break windows that"
- `include/hven/sqp/sqp_options.h:897` "The research tier. May change in any milestone."

Docs (generated from the header text above, so they follow the headers):
- `docs/options-reference.md:34`, `:103` "Documented and stable between break windows"
- `docs/options-reference.md:72`, `:140` "may change in any milestone, without a break window."

Docs (hand-written):
- `docs/guides/snopt-like-configuration.md:9` "`advanced` tier may change in any milestone"

Process usage, where a milestone is meant (listed for completeness, probably not to change):
`docs/design-principles.md:104`, `:138`, `:164`; `docs/testing.md:787`, `:2660`; `docs/ci.md:162`;
`docs/migration/2026-09-m6-api-break.md:7` (the M6 break window, historical).

## 8. Status at the integration (`origin/m8-integration` 8b9280332, branch `mac/docs-v020`)

The open markers of this note, as they stand after the merge:

- Section 1's **missing page** is settled: `docs/stability.md` exists and is indexed, and is the
  one definition of a breaking release (`docs/trace-schema-v1.md` section 6.1 cites it).
- Section 3's **one-liners to revisit** are revisited: the migration-0.2 one-liner names the record
  changes (12b, 12b-2, 12b-3) and the retired values; the qp-subproblems one-liner says "per QP
  engine"; the others still describe their pages.
- Section 4's **link check** is implemented: `scripts/check_doc_links.py`, registered as
  `DocLinks.Resolve` and `DocLinks.SelfTest` in `tests/CMakeLists.txt`.
- Section 5: the stability.md link is done; the snopt-like guide's tier sentence now says
  "breaking release" (its "API not locked until the M8 close" warning is still there, a truth-pass
  item); README's "Status" no longer says "final API round". The moves of the internal records
  (`docs/dockets/`, `retarget-design*.md`, `consumed-surface-audit.md`, `docs/audit/`,
  `docs/superpowers/`) under `docs/notes/` are NOT done: still the release lead's call.
- Section 6's trace-region paragraph is settled: `docs/stability.md` restates
  `docs/trace-schema-v1.md` section 6.1 as it is in the tree.
- Section 7's vocabulary sites were edited (the owner's breaking-release wording), except the
  process-sense uses listed there, kept by decision.
