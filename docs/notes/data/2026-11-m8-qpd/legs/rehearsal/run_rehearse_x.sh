#!/usr/bin/env bash
# QPD exec M-17 step 4 / M-8: hvb rehearse of round 2026-12-qpd-x (reduced, --problems-per-set 1, as hvb-rehearse-p5)
cd /home/ghecht/Projects/hven/.claude/worktrees/qpd-decl
~/.local/bin/box-lane -- setsid -w /home/ghecht/hvb-data/tmp/qpd-x-rehearse/hvbx.sh rehearse rehearse docs/notes/data/2026-11-m8-qpd/round.toml --problems-per-set 1 --out /home/ghecht/hvb-data/tmp/qpd-x-rehearse/out/hvb-rehearse.json > /home/ghecht/hvb-data/tmp/qpd-x-rehearse/rehearse.log 2>&1
echo $? > /home/ghecht/hvb-data/tmp/qpd-x-rehearse/rehearse.rc
