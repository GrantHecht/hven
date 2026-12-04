#!/usr/bin/env bash
# KIT RE-PIN step 5, detached chain: rehearse_g6 run 2, rehearse_nlp5_lane run 5 (each a box-lane lane hold), then corun_nr
# case c5 against the new kit (lane holds + two --exclusive holds; the exclusive steps wait for the hvb rehearse's lane).
# rc files: $C/<job>.rc ; chain log $C/chain.log
C=/home/ghecht/hvb-data/tmp/qpd-x-p6b-chain; mkdir -p "$C"
R=/home/ghecht/Projects/hven/.claude/worktrees/qpd-decl/docs/notes/data/2026-11-m8-qpd
echo "CHAIN start $(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$C/chain.log"
bash "$R/legs/kitpin/rehearse_p6b.sh" g6 >> "$C/chain.log" 2>&1; echo $? > "$C/g6.rc"
bash "$R/legs/kitpin/rehearse_p6b.sh" nlp5 >> "$C/chain.log" 2>&1; echo $? > "$C/nlp5.rc"
bash "$R/legs/kitpin/c5/run_c5_p6b.sh" "$R/legs/kitpin/c5/res" > "$R/legs/kitpin/c5/run_c5_p6b.log" 2>&1; echo $? > "$C/c5.rc"
echo "CHAIN end $(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$C/chain.log"; echo 0 > "$C/chain.rc"
