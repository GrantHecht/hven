# QP recorder

Solves a fixed list of nonlinear problems and writes the QP subproblems met on the way, one `D4QP`
file each (`docs/qp-dump-format.md`), written by the library's own QP dump. The files are the
standing comparison set of the QP solvers. They are not committed: they are recorded again from
this tool.

```
cmake --build <build> --target hven_qp_record
<build>/tests/qp/hven_qp_record FOLDER [--problem NAME]...
<build>/tests/qp/hven_qp_record --check FOLDER
```

FOLDER is new or empty. It gets the QP files, `manifest.tsv` (one line per QP: file, engine,
problem, start, Hessian, index in the solve, depth, major, kind, `n`, `me`, `mi`, bytes, 64-bit
FNV-1a of the file) and, last, `header.txt` (commit, date, compiler, platform, processor, linear
algebra library, floating-point mode, asserts, command line, number of QPs and the manifest's
FNV-1a). A solve that throws, a QP file that cannot be written included, ends the program with the
exception's message and a non-zero exit code, and no `header.txt`.

`--check` prints the number of QPs and reports a missing `header.txt`, a manifest that is empty,
lists a file twice or is not the one `header.txt` names, and files that are missing, changed, not
listed or of other sizes than the manifest says.

Two runs of one build give the same QP files and the same manifest. On macOS the tool sets
`VECLIB_MAXIMUM_THREADS=1` for this, as `ctest` does for the tests (`docs/known-limitations.md`:
with more threads Accelerate does not repeat the last digits, and `common.threads` does not change
that). A program started by hand, this tool's test included, needs the variable set by the caller.
Another build or platform may give other QPs: the trajectories and some model values are
floating-point results.

The set is solved by `oracle_harness/`, for example

```
mkdir runs &&
grep -v '^#' FOLDER/manifest.tsv | cut -f1 > list.txt &&
python3 ../oracle_harness/kernel_judge.py run <hven_qp_oracle_replay> list.txt FOLDER runs --arms base,kernel &&
python3 ../oracle_harness/kernel_judge.py judge list.txt FOLDER runs
```

`runs` is new, so that no earlier result is read, and the number `asked` that `judge` prints must
equal the number of lines of `list.txt`. The `run` step can be split into parts that run side by
side, since each QP writes into its own folder under `runs`; `judge` then reads them all:

```
awk '{ print > ("part" NR % 4 ".txt") }' list.txt
for i in 0 1 2 3; do
  python3 ../oracle_harness/kernel_judge.py run <hven_qp_oracle_replay> part$i.txt FOLDER runs \
      --arms base,kernel &
done; wait
```

A replay does not repeat the recorded solve exactly: the factorization carried over from the QP
before and the solver's choice of the dense or sparse path are not recorded, and the replay always
takes the sparse one, so work counts can differ while the answers agree.

## What the set holds, and what it does not

The QPs come from the walk's path, so their sizes and working sets are those the walk meets. The
kernel's own path is not in the set: the library's dump is written by walk solves only. The
kernel's own QPs can be added once it has its dump. Today the kernel is not given the main QPs of a
quasi-Newton solve at all.

**Speed on long runs of exchanges is not judged by this set.** A solve of the collocation chain has
few of them and few QPs: 3 to 8 a solve.

The chain at 320 nodes is not in the standing set. `--problem chain-320` records it on request: 44
QPs, all of which the walk and the kernel call optimal, at many times the cost of the whole set. The
chain at 640 nodes is left out: single QPs of it cost more still.

Also not in the set: large unbounded or strongly nonconvex problems, badly scaled or large
degenerate families, and problems from a real trajectory optimizer.

## The rule (`record.h`)

Nothing is chosen by outcome.

- **Problems.** HS 3, 5, 6, 7, 10, 11, 12, 14, 15, 22, 25, 26, 27, 28, 30, 33, 35, 39, 40, 43, 45,
  77, 79 (`model/support/hs_problems.h`); the collocation chain `F7CollocationChain` at 10, 40 and
  160 nodes (trajectory-like); its infeasible variant at 10 and 40 nodes; the spring
  chain `F3SpringChain` and the path-bound quadrature `F6PathBoundQuadrature` at 50 and 200.
  HS1, HS24, HS38 and HS76 are reserved for final evaluation and are refused by name.
- **Starts.** The model's own, and further ones that move each `x_j` by
  `0.1 max(1, |x_j|) u_j`, `u_j` in `[-1, 1)` from splitmix64 seeded with `1000 * place + start`
  (`place`: the problem's place in the list). Four starts in all.
- **Options.** At most 200 major iterations, one thread, the walk, no row scaling, column scaling
  `kAuto`, QP dump `kAll`; exact and damped L-BFGS Hessians.
- **Kept.** The QPs of one solve are numbered in the order of the QP solves, from 0: main
  subproblems, corrections, retries, elastic rungs and those of the restoration phase (depth 1)
  alike; the kind is in the file name and the manifest. Kept are the first 30, then every 10th,
  and the last. The last is known only at the end, so while a solve runs the tool removes, after
  each iteration, every file that the rule does not keep except the newest. Not every solve has
  QPs: `hs25` ends before any QP at three of its starts.
