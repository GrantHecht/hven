# RST-B certificate-leg glue env (NOT a declared leg script; recorded in gate-RST-B/DEVIATIONS.md item 10).
export W=/home/ghecht/Projects/hven/.claude/worktrees/rst-b
export G=$W/docs/notes/data/2026-11-m8-rst-b
export HB=/home/ghecht/Projects/hven-bench-rstb
export PY=$HB/.scratch/venv/bin/python
export STORE=$HB/.scratch/store-rstb
export RUN=$HB/.scratch/rstb-run
export BIN=$G/gate-RST-B/BINARIES.txt
export H0_LANE=$HB/../hven-bench-ens/build-ens-27c0268/lanes/hven/hven_bench_cell   # the driver's GROUPS["H0"]["bin"]
export MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
stop() { mkdir -p $RUN; echo "STOP $(date -Is) $*" | tee -a $RUN/STOP.txt; exit 3; }
