#!/usr/bin/env python3
"""sensq_compare_r3.py -- SENS-Q comparer of DECLARATION-QPCS-legs-r3 r3-4.3 (as amended by r4).  Legs L1, L2, L3.

  sensq_compare_r3.py --leg <L1|L2|L3> --store <root> --baseline <arm> [--witness] ARM [ARM ...]
                      [--instruments F] [--runner-dir D] [--out-dir D]

Reads <root>/sensq/<arm>.csv, .prov, .log.  Replaces qpcs-c3 legs/sensq_compare.py (whose column list was the intersection
`[c for c in B[k] if c in A[k]]`): no intersection is used.  Applies R-SELF, R-NAMES, R-ROOT, R-SCHEMA (exact, against
COLUMNS-sensq.txt), R-EXCLUDE (grid_hven_pin_sha, grid_witness_mode, witness.*), R-MODE (grid_witness_mode absent/absent/0/1 per arm,
grid_hven_pin_sha == arm SHA), R-COUNT (134 rows, unique (file, algebra), equal key sets, malformed rows, non-integer counters), R-PIN /
R-PROV / R-PROTO from <arm>.prov against BINARIES.txt, a CELL_FAIL line in the run log (rc 1), and WITNESS-OFF on RD8.
--witness (required for RD8ON, refused for any other arm set): the L3 rules on every RD8ON row, (b) partition identity,
(c) contract_errors == 0, (d) exit_data_half_refusals <= reads - contract_errors (token L3-ID, rc 1), and (e) non-vacuity: every one of
the six frozen control rows must be present (else R-COUNT, rc 2) and read >= 1 (else NONVAC, rc 3), and the sum of witness_reads over
SENS-Q must be > 0 (NONVAC, rc 3).
rc 0 PASS; 1 difference / identity failure / CELL_FAIL / WITNESS-OFF; 2 input refused; 3 non-vacuity failure."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--baseline", required=True)
    ap.add_argument("--witness", action="store_true")
    ap.add_argument("arms", nargs="+")
    a = ap.parse_args()
    rep = R.Report()
    try:
        arms = [a.baseline] + a.arms
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, arms)
        if ("RD8ON" in arms) != a.witness:
            raise R.Stop("R-MODE", "--witness is required exactly when RD8ON is read (arms %s, --witness=%s)" % (arms, a.witness))
        R.check_sensq_names(ctx, rep)
        tabs = {}
        for arm in arms:
            t = R.load_sensq(ctx, rep, arm)
            if t is not None:
                tabs[arm] = t
        if len(tabs) != len(arms):
            return rep.finish("sensq_compare_r3")
        allk = set().union(*[set(t) for t in tabs.values()])
        for arm in arms:
            if set(tabs[arm]) != allk:
                rep.refuse("R-COUNT", "sensq %s: key set differs from the union (%d missing)" % (arm, len(allk - set(tabs[arm]))))
        if not rep.refusals:
            base = tabs[a.baseline]
            for arm in a.arms:
                nd = 0
                for k in sorted(base):
                    for c in sorted(set(base[k]) | set(tabs[arm][k])):
                        if c in R.SENSQ_EXCLUDE:
                            continue
                        if base[k].get(c) != tabs[arm][k].get(c):
                            rep.diff("sensq %s %s %s %s: %s != %s" % (arm, k[0], k[1], c, base[k].get(c), tabs[arm][k].get(c)))
                            nd += 1
                print("SENSQ %s vs %s: rows=%d differences=%d" % (arm, a.baseline, len(base), nd))
            if a.witness:
                on = tabs["RD8ON"]
                total = 0
                for k, r in sorted(on.items()):
                    v = R.witness_ints(rep, "sensq RD8ON %s" % (k,), r)
                    if v is None:
                        continue
                    total += v["witness_reads"]
                    R.l3_checks(rep, "sensq", "%s/%s" % k, v)
                if not rep.refusals:
                    for k in R.CONTROL_KEYS:
                        if k not in on:
                            rep.refuse("R-COUNT", "sensq RD8ON: positive-control row %s is missing" % (k,))
                        elif int(on[k]["witness.witness_reads"]) < 1:
                            rep.fail_nonvac("positive control %s/%s has witness_reads 0" % k)
                    if total <= 0:
                        rep.fail_nonvac("sum of witness_reads over SENS-Q RD8ON is 0")
                    print("NONVAC-VALUES controls=%s sum_reads=%d" % (
                        {"%s/%s" % k: int(on[k]["witness.witness_reads"]) for k in R.CONTROL_KEYS if k in on}, total))
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("sensq_compare_r3")


if __name__ == "__main__":
    sys.exit(main())
