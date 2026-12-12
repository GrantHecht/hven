# env_r3.sh -- shared paths of the QPC-S r3 runners (DECLARATION-QPCS-legs-r3 r3-2, r4).  Sourced, not run.
HVEN=${HVEN:-/home/ghecht/Projects/hven}
W=${W:-/home/ghecht/Projects/hven/.claude/worktrees/qpcs-m8}
R3=$W/docs/notes/data/2026-11-m8-qpcs
SCR=${SCR:-$W/.scratch/legs-r3}
ARMS=$SCR/arms
BENCH=${BENCH:-/home/ghecht/Projects/hven-bench-qpcs}
PY=${PY:-/home/ghecht/Projects/hven-bench-qpc/.scratch/venv/bin/python}
BINARIES=${BINARIES:-$R3/runner-r3/BINARIES.txt}
export MKL_NUM_THREADS=1 OMP_NUM_THREADS=1
# arm -> source SHA (r4-1: B' = f02e11035; X' = commit 1'; RDA' = the head after 4' + the R1 fixup, whose src/include equal HEAD's)
arm_sha() {
  case "$1" in
    B8)  git -C "$HVEN" rev-parse f02e11035^{commit} ;;
    X8)  git -C "$HVEN" rev-parse 3929c36f6^{commit} ;;
    RD8) git -C "$HVEN" rev-parse 5466e5367^{commit} ;;
    *) echo "env_r3: no build for arm $1" >&2; return 2 ;;
  esac
}
