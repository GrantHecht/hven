#!/usr/bin/env bash
# QPD-x kit re-pin step 6 (DECLARATION-QPD-EXEC-KITPIN.md; M-8/M-9): hvb rehearse of round 2026-12-qpd-x under the new kit
# kit-p6b-qpd-1a1a0c1, the same reduced form as legs/rehearsal/hvb-rehearse-x (--problems-per-set 1), through the unchanged
# wrapper legs/rehearsal/hvbx-rehearse-x.sh with HVB_ROOT = the new export.  Launched detached (setsid -f); writes
# $T/rehearse.log and $T/rehearse.rc.
T=/home/ghecht/hvb-data/tmp/qpd-x-rehearse-p6b
mkdir -p "$T/out"
cd /home/ghecht/Projects/hven/.claude/worktrees/qpd-decl
HVB_ROOT=/home/ghecht/hvb-data/kits/kit-p6b-qpd-1a1a0c1 ~/.local/bin/box-lane -- setsid -w \
  bash docs/notes/data/2026-11-m8-qpd/legs/rehearsal/hvbx-rehearse-x.sh rehearse-p6b rehearse docs/notes/data/2026-11-m8-qpd/round.toml \
  --problems-per-set 1 --out "$T/out/hvb-rehearse.json" > "$T/rehearse.log" 2>&1
echo $? > "$T/rehearse.rc"
