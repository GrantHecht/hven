#!/usr/bin/env python3
"""A/A control: the --no-exclude sigma-r4 strict values against the pinned reader's committed read-*.json sigma_p (exact)."""
import json, os, sys
R = sys.argv[1]
bad = n = 0
for arm in ("QPC", "QPC-C1", "QPC-C2"):
    for f in ("TRAIN", "NLP46"):
        pin = json.load(open(os.path.join(R, "read-%s-%s.json" % (arm, f))))["sigma_p"]
        new = json.load(open(os.path.join(R, "sigma-r4-AA-%s-%s.json" % (arm, f))))["families"]
        if set(pin) != set(new):
            print("MISMATCH %s %s family sets %s vs %s" % (arm, f, sorted(pin), sorted(new))); bad += 1; continue
        for fam in sorted(pin):
            p, q = pin[fam], new[fam]
            same = (p["cells"] == q["cells"] and p["sum_p_base"] == q["strict"]["sum_p_R"]
                    and p["sum_p_arm"] == q["strict"]["sum_p_H"] and p["ok"] == q["strict"]["pass"])
            n += 1
            print("%s %-6s %-4s %-9s cells=%d pinned(base=%.6f arm=%.6f ok=%s) mine(R=%.6f H=%.6f pass=%s)" % (
                "OK      " if same else "MISMATCH", f, arm, fam, p["cells"], p["sum_p_base"], p["sum_p_arm"], p["ok"],
                q["strict"]["sum_p_R"], q["strict"]["sum_p_H"], q["strict"]["pass"]))
            bad += not same
print("A/A: %d family rows compared, %d mismatches -> %s" % (n, bad, "REPRODUCED EXACTLY" if not bad else "NOT REPRODUCED"))
sys.exit(1 if bad else 0)
