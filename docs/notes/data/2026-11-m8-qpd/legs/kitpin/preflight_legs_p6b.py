"""Per-leg record of the row-free `hvb run` preflight that `hvb check` (kit-p6b) drives on every leg (it prints nothing on
success).  Same plans as hvb/config/check.py (costing bindings, SHAPE_ONLY walls; certificate legs row-free from their source
plans), same call (`hvb.run.leg.preflight_row_free`).  Plans only: no store, binary, lane or row is touched.
    PYTHONPATH=<kit export> python preflight_legs_p6b.py <round.toml>"""
import sys
from collections import Counter
from pathlib import Path

from hvb.config.load import load_round
from hvb.config.members import costing_bindings
from hvb.guard.mode import ordered_mode_keys
from hvb.run import leg as run_leg
from hvb.run import wallrule
from hvb.run.plan import plan_cert_leg_row_free, plan_leg

lr = load_round(Path(sys.argv[1]))
print(f"ROUND {lr.round.round.id} config_sha256={lr.config_sha256} raw_sha256={lr.raw_sha256}")
costing = costing_bindings(lr)
plans, bad = {}, 0
for leg in lr.round.leg:
    if leg.kind in ("certificates", "artifact"):
        continue
    plans[leg.id] = plan_leg(lr, leg.id, bindings=costing, wall_source=wallrule.SHAPE_ONLY)
todo = [(lid, p, False) for lid, p in plans.items()]
for leg in lr.round.leg:
    if leg.kind == "certificates" and all(s in plans for s in leg.of_legs):
        todo.append((leg.id, plan_cert_leg_row_free(lr, leg.id, plans), True))
for lid, plan, cert in todo:
    facts = Counter("none" if c.budget_facts is None else "int" for c in plan.cells)
    try:
        run_leg.preflight_row_free(plan, cert=cert)
        verdict = "ok"
    except Exception as exc:                       # noqa: BLE001
        verdict, bad = f"RAISED {type(exc).__name__}({exc})", bad + 1
    print(f"PREFLIGHT leg={lid} cert={int(cert)} cells={len(plan.cells)} mode_keys={len(ordered_mode_keys(plan.cells))} "
          f"budget_facts_none={facts['none']} budget_facts_int={facts['int']} mixed={int(len(facts) == 2)} {verdict}")
skipped = [l.id for l in lr.round.leg if l.id not in {t[0] for t in todo}]
print(f"SKIPPED (artifact legs, no plan; as hvb check) {','.join(skipped) or '-'}")
print(f"RESULT preflight_legs legs={len(todo)} raised={bad} rc={1 if bad else 0}")
sys.exit(1 if bad else 0)
