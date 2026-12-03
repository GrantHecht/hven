#!/usr/bin/env bash
export HVB_DATA=/home/ghecht/hvb-data TMPDIR=/home/ghecht/hvb-data/tmp/G1-B
R=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd
Q=/home/ghecht/Projects/hven-bench-qpdr-i19/.scratch/qpd-runs
cd "$R" && box-lane -- setsid -w "$HVB_DATA/venvs/kit-p5/bin/python" legs/g1b_read.py --root "$Q/G1-B" --stage2 ba62a0e01 --out legs/g1b/read/I-19-G1-B.json --work "$Q/G1-B-read" --leg G1-B > legs/g1b/read/I-19-G1-B.log 2>&1
echo "EXIT $?" > "$TMPDIR/g1b-read.exit"
