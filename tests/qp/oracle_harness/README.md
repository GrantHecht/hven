# QP oracle harness

Judges hven's QP solvers QP by QP against independent oracles, instead of through NLP outcomes.
A TEST-ONLY instrument: nothing here is linked into `hven::hven` or registered with ctest. Design,
tolerances and the first base rates: `docs/notes/2026-12-qp-oracle-harness.md`.

## Pieces

| file | what |
|---|---|
| `qp_oracle_replay.cpp` | `hven_qp_oracle_replay DUMP OUTDIR ARM[,ARM...] [DUMPDIR]`: solves one D4QP dump (`docs/qp-dump-format.md`) under each arm on a fresh engine and writes `OUTDIR/<arm>.res`; with `DUMPDIR`, the library's writer also records each walk arm's solve as a version-2 dump in `DUMPDIR/<arm>/` (status, counters, the terminal certificate gate's reading of the exported point, x / lambda_e / lambda_i / z / tr_active). Built by `tests/qp/CMakeLists.txt` with the tests (`--target hven_qp_oracle_replay`). |
| `corpus_a.py` | Corpus A: runs TRAIN cells with the library's QP dump on (`kAll`), samples each cell's dumps into the corpus, deletes the rest. |
| `lane-dump.patch` | the 7-line patch to the benchmark cell driver (`lanes/hven/hven_bench_cell.cpp`) that turns the dump on from `HVEN_QPH_DUMP_DIR`. Applied to a copy of the driver source, never committed there. |
| `mm_convert.py` | Corpus B: Maros-Meszaros `.mat` (qpbenchmark) to cold-start D4QP dumps. |
| `qpio.py` | D4QP reader/writer, result reader, the effective box. |
| `kkt.py` | the independent KKT reading (primal, dual by bounded least squares, second order). |
| `oracle.py` | per-QP truth from IPOPT (cyipopt), Clarabel, HiGHS; convexity; LP feasibility. |
| `judge.py` | classifies every (QP, arm). |
| `kernel_judge.py` | replays QPs under the arms of the active-set kernel, one process at a time, and checks its answers in rational arithmetic; needs no oracle and no package ("The kernel arms"). `kernel_judge_selftest.py` is its test. |
| `better_point.py` | searches in rational arithmetic for a better point beside each answer of the active-set kernel, one row per QP; its head says what is tried and what "none" does not say. |
| `tables.py` | base-rate tables, false-optimum lists, signatures, arm transitions, oracle agreement. |
| `cert_eval.py`, `cert_curves.py` | offline terminal-certificate readings of every optimal claim in judged passes, and the candidate tests' trade-off curves (`docs/notes/2026-12-qp-terminal-certificate.md`). |
| `run_pool.py` | the co-run pool (one process per physical core of the machine, `MKL_NUM_THREADS=1`, per-QP `timeout`). |
| `run_corpus.sh` | one pass: replay, oracle, judge, tables. |
| `oracle_agreement.py` | oracle agreement over lists of QPs (LPs, statuses, pairwise objectives). |
| `cmp_rows.py` | compares two sweeps' cell rows (the check that the dump does not change the solve). |
| `reserved_names.py` | the problems reserved for final evaluation; every script reads its lists through it ("Reserved problems"). `reserved_names_selftest.py` is its test. |

Data lives outside the repository: `$HVB_DATA/qp-corpus/` (`A/` subproblem dumps + `manifest-<label>.tsv`,
`B/raw` the downloaded `.mat` files + `SHA256SUMS`, `B/mm` the converted dumps + manifest,
`oracle/<id>.json|.npz` the truth per QP, `runs/<name>/` each pass). Nothing is vendored into hven.

## Reserved problems

HS1, HS24, HS38 and HS76 are reserved for final evaluation; not to be used in development runs. Every script here ends with
exit code 3 and a message at a list, a table, a folder or a dump that names one of them, in any spelling and in any form,
before it reads a problem and before it runs or writes anything. It does not skip them: take them out of the list or the
folder. Manifests and the skip file are only looked up by name and are not checked. The replay programs take one dump each
and do not check its name.

## Python

numpy, scipy, cyipopt, highspy, clarabel. The box's env: a clone of the `ipopt-ref` conda env with
`pip install scipy highspy clarabel` (`$HVB_DATA/tmp/qp-harness/env`, set `QPH_PYTHON`). The comparators
are external tools, called through their packages; none is linked or vendored.

## Build

```
cmake -S <hven> -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DHVEN_BUILD_TESTS=ON -DHVEN_MKL_THREADING=sequential ...
setsid -w cmake --build <build> --target hven_qp_oracle_replay
```
For corpus A also: install that build, apply `lane-dump.patch` to a copy of the cell driver source, and build
`hven_bench_cell` against the install (as the TRAIN sweeps do).

## Run

```
# corpus B (once): fetch the qpbenchmark .mat files into $HVB_DATA/qp-corpus/B/raw, then
python mm_convert.py $HVB_DATA/qp-corpus/B/raw $HVB_DATA/qp-corpus/B/mm 20000
# corpus A (once per solver version you want subproblems from):
setsid -w python3 corpus_a.py <hven_bench_cell> <stage> $HVB_DATA/qp-corpus/A default,sqp-qn <train.txt> [skip.txt]
# a pass (any list of ids, any arms):
cut -f1 $HVB_DATA/qp-corpus/A/manifest-default.tsv > list.txt
setsid -w run_corpus.sh m8-A-default list.txt base,wit,ipqp,ssn $HVB_DATA/qp-corpus/A/manifest-default.tsv
```
`QPH_PER_ARM=1 run_pool.py replay ...` runs one process and one cap per arm (for QPs where a slow arm would starve the others). `QPH_REPLAY` names the replay binary; `QPH_REPLAY_CAP` / `QPH_ORACLE_CAP` the per-QP caps (s). A pass is
re-runnable: a QP whose outputs exist is skipped. The oracle is computed once per QP and shared by every pass.

## Add a QP

Any D4QP file works (`docs/qp-dump-format.md`; the library writes them with
`SqpAdvancedOptions::qp_dump_directory`). Put it under `$HVB_DATA/qp-corpus/<somewhere>/`, add its id (path relative
to `qp-corpus/`) to a list, and optionally a manifest row (`id label problem depth major site kind seq status n me mi bytes sha256`)
so the tables can group it. An external QP (no SQP options) carries `src=external` on its `result` line
(`qpio.write_dump`) and is solved on default-constructed `QpOptions`.

## The kernel arms

`kernel`, `kernel_plain` and `kernel_judged` solve a dump with the active-set kernel through `detail::KernelQpAdapter`,
with the dump's options, radius and seed. `kernel` compares
the answer with x = 0, as is meant for a main subproblem, and `kernel_plain` does not. `kernel_judged` is `kernel`
with the default bounds of the SQP driver for an inexact answer: one that misses them is refused, and `k signs_freed`
is 1 for an answer that meets them after sides were let go; such an answer is `inexact`, never `optimal`.
For an elastic rung (`_rung<number>` in the dump's name) `kernel_judged` does not compare with x = 0, as the driver
would not. `k signs_too_dear` is 1 where the sides stayed because they could still gain more than a tenth of the model's
decrease; `k let_go_multiplier`, `let_go_relative`, `let_go_gain` and `let_go_decrease` (`detail::LetGoMeasure`) are
there where sides came into question.
`signs_freed_at K` after `tr_active` names those variables, one index (from 0) a line, and is there only
then. Of the `k` lines of the other arms the result file has only `minors` and `facts`; `run_kernel` in `qp_oracle_replay.cpp`
lists its own. What is new in it:

- `status refused`, with the adapter's reason: there is no answer. `judge.py` counts it with
  `honest_failure`.
- `s <name> <word>`: how the kernel ended.
- `k driver_verdict` with an inexact answer: what the SQP driver would do with it at its default tolerances
  (`detail::QpInexactVerdict`).
- `proof_e` and `proof_i` after the vectors: the proof of an "infeasible", for the box with the trust
  radius: `(Ae'proof_e + Ai'proof_i)'x > be'proof_e + bi'proof_i` for every x in it, `proof_i >= 0`.
  Not there if the variable bounds cross.
- `k report` with every "optimal", the ground on which H is taken to curve upwards: 0, its entries show it;
  1, the caller declared it (`hkc=1` in the dump) and nobody checked it; 2, the kernel certified a strict
  minimizer (only with the experimental key `sqp.certify_second_order`); 3, a factorization in double
  precision gave every pivot. `kernel_judge.py` checks each (`curvature.py`); against 3 it counts misses, which are
  errors only where rounding does not explain them. A declared H that is indefinite by no more
  than the rounding of its entries is counted on its own and listed, with a bound of its cost in value.
- `k proof_without_radius` with every "infeasible": 1 if the same proof holds for the variable bounds
  alone, or if they cross. 0 says only that this proof needs the radius.

```
cut -f1 $HVB_DATA/qp-corpus/A/manifest-default.tsv > list.txt
python3 kernel_judge.py run <hven_qp_oracle_replay> list.txt $HVB_DATA/qp-corpus runs/kernel \
    --arms base,kernel,kernel_plain,kernel_judged --cap 600
python3 kernel_judge.py judge list.txt $HVB_DATA/qp-corpus runs/kernel --rows kernel.tsv > kernel.md
python3 better_point.py list.txt $HVB_DATA/qp-corpus runs/kernel better.tsv
```

or `QPH_PER_ARM=1 run_pool.py replay ...` with the same arms, and then `judge.py` against the oracles
and `kernel_judge.py judge` for the shares. The script's head says which classes must be empty. Its table
"read against its own terms" counts the `optimal` of the walk and the kernel whose errors are hidden by a
large entry elsewhere; it decides nothing. `judge --lifted IDS` gives the main subproblems with the extra variables of a quasi-Newton Hessian a column of their own; the
manifests show them by a larger `n` than the same problem has in a run with exact Hessians.

## Reading the table

`tables.md` per pass: (1) counts per class for each (corpus label, arm), with the FALSE_OPTIMAL count also at
1e-8 and 1e-4; (2) every FALSE_OPTIMAL / FALSE_INFEASIBLE / tolerance_band row with its magnitudes; (3) the base arm's false
optima by signature, with the witness arm's verdict; (4) class transitions arm vs base; (5) the truth's
source per QP. Classes:

- `correct_optimal`: status optimal; primal <= 1e-6, a sign-respecting multiplier meets stationarity <= 1e-6,
  and (convex, established optimum) objective gap <= 1e-6 relative.
- `FALSE_OPTIMAL` (reason letters): `P` primal, `D` no stationary sign-respecting multiplier exists at x, `F`
  objective worse than an established convex optimum -- `F` only together with `P` or `D`.
- `tolerance_band` (reason `F`): primal, stationarity, multiplier signs and complementarity all pass at 1e-6 on
  the recomputation, but the objective gap to an established convex optimum exceeds 1e-6 relative (the
  stationarity residual times the distance to the optimum on flat, large-gradient QPs). Reported separately;
  not a false optimum (see `docs/notes/2026-12-walk-degenerate-faces.md`).
- `optimal_saddle`: nonconvex, first-order point, negative curvature on the active face's null space.
- `correct_infeasible` / `FALSE_INFEASIBLE` / `infeasible_unverified`: status infeasible against the two LPs.
- `honest_failure`: any other status (iteration limit, numerical error, threw, the per-QP cap).

Columns of `judged.tsv` worth knowing: `stat_given` (the exported row multipliers, signs projected, bound
multipliers optimal), `stat_best` (best multipliers by bounded least squares), `given_stat_raw` / `given_sign` /
`given_compl` (the export as is), `gate_*` (the walk's own terminal certificate gate on the export),
`witness_*` (the stationarity-witness reading, `wit` arm only), `incell` (the in-cell status the dump records).
