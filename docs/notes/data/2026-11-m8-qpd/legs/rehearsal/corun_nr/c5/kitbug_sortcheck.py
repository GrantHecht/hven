# Read-only: plan each kit leg of a round with the kit's planner and apply the exact key sort of hvb/run/leg.py:440.
import sys
from pathlib import Path
from hvb.config.load import load_round
from hvb.run.plan import plan_leg
for rt in sys.argv[1:]:
    lr = load_round(Path(rt))
    for leg in lr.round.leg:
        if leg.kind not in ("ensemble", "identity"):
            continue
        try:
            plan = plan_leg(lr, leg.id)
        except Exception as e:
            print(f"{lr.round.round.id} {leg.id} PLAN-REFUSED {type(e).__name__}: {str(e)[:120]}"); continue
        keys = {(c.arm, c.lane, c.label, c.budget_facts) for c in plan.cells}
        bf = sorted({repr(c.budget_facts) for c in plan.cells})
        try:
            sorted(keys); res = "sort ok"
        except TypeError as e:
            res = f"SORT-TypeError: {e}"
        print(f"{lr.round.round.id} {leg.id} cells={len(plan.cells)} budget_facts={bf} {res}")
