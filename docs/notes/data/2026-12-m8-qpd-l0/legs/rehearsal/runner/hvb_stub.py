#!/usr/bin/env python3
"""Synthetic stand-in for `box-lane [--exclusive] -- setsid -w env ... python -m hvb run RT --leg L --tier T ...` in the runner
rehearsal (rehearse_runner.sh; C807 L0-11..L0-13).  Synthetic, never evidence: it writes a toy plan.jsonl / cells.jsonl /
MANIFEST.json under the rehearsal's scratch store and prints kit-shaped `SLICE ...` / `LEG ... COMPLETE` lines.

The action of the n-th call is line n of $STUBD/script (`<tier> <action> [arg]`); a tier other than the one the runner asked
for is printed as STUB-TIER-MISMATCH and exits rc 9 (the runner then STOPs, which the case detects).  Actions:
  discover-excl N    write a plan of N exclusive uids (empty journal), 0 attempts, rc 5   (a certificate leg's first slice)
  discover-corun N   write a plan of N co-run uids, 0 attempts, rc 5
  discover-noplan    write nothing, 0 attempts, rc 5
  zero               0 attempts, rc 5
  excl-torn          one exclusive attempt (final) and a torn trailing journal line, rc 5
  complete           every non-final uid gets a final attempt in this tier, MANIFEST.json, `LEG <leg> COMPLETE`, rc 0
"""
import json
import os
import sys
from pathlib import Path

argv = sys.argv[1:]
leg = argv[argv.index("--leg") + 1]
tier = argv[argv.index("--tier") + 1]
stubd = Path(os.environ["STUBD"])
store = Path(os.environ["STUB_STORE"])
n = int((stubd / "n").read_text()) + 1 if (stubd / "n").exists() else 1
(stubd / "n").write_text(str(n))
lines = (stubd / "script").read_text().splitlines()
want, action, *arg = lines[n - 1].split()
with open(stubd / "calls.log", "a") as f:
    f.write(f"call {n} leg={leg} tier={tier} action={action} {' '.join(argv)}\n")
if want != tier:
    print(f"STUB-TIER-MISMATCH call {n}: runner asked tier={tier}, script expects {want}")
    sys.exit(9)
d = store / "legs" / leg
d.mkdir(parents=True, exist_ok=True)
plan_p, cells_p = d / "plan.jsonl", d / "cells.jsonl"


def journal():
    out = []
    for ln in (cells_p.read_text().splitlines() if cells_p.exists() else []):
        try:
            out.append(json.loads(ln))
        except ValueError:
            pass
    return out


sid = f"s{sum(1 for r in journal() if r.get('type') == 'slice-begin') + 1:04d}"
mode = "corun" if tier == "corun" else "exclusive"
phase = "pool" if tier == "corun" else "exclusive"


def write_plan(k, t):
    plan_p.write_text("".join(json.dumps({"uid": f"{leg}-u{i}", "tier": t, "problem": f"P{i}", "budget_wall_s": 300}) + "\n"
                              for i in range(k)))
    cells_p.touch()


def run(uids, torn=False):
    recs = [{"type": "slice-begin", "record": {"slice": sid, "start_utc": "2026-12-04T00:00:00Z"}}]
    recs += [{"type": "attempt", "uid": u, "slice": sid, "phase": phase, "verdict": "ok", "final": True, "wall_s": 1.0} for u in uids]
    recs += [{"type": "slice-end", "slice": sid, "end_utc": "2026-12-04T00:00:01Z", "end_reason": "drained" if not torn else "budget"}]
    with open(cells_p, "a") as f:
        f.write("".join(json.dumps(r) + "\n" for r in recs))
        if torn:
            f.write("{torn")
    return len(uids)


rc, att = 5, 0
if action == "discover-excl":
    write_plan(int(arg[0]), "exclusive")
elif action == "discover-corun":
    write_plan(int(arg[0]), "corun")
elif action in ("discover-noplan", "zero"):
    pass
elif action == "excl-torn":
    plan = [json.loads(l)["uid"] for l in plan_p.read_text().splitlines()]
    att = run(plan[:1], torn=True)
elif action == "complete":
    plan = [json.loads(l)["uid"] for l in plan_p.read_text().splitlines()]
    done = {r["uid"] for r in journal() if r.get("type") == "attempt" and r.get("final")}
    att = run([u for u in plan if u not in done])
    (d / "MANIFEST.json").write_text("{}\n")
    rc = 0
else:
    print(f"STUB-UNKNOWN-ACTION {action}")
    sys.exit(9)
print(f"SLICE {sid} mode={mode} width=4 end=drained attempts={att}")
if rc == 0:
    print(f"LEG {leg} COMPLETE")
print(f"RESULT run rc={rc} (synthetic stub, never evidence)")
sys.exit(rc)
