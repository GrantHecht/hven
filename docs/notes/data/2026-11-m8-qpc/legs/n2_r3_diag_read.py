#!/usr/bin/env python3
"""Read one N2-r3 counter-reading diagnostic row (legs/n2_r3_diag.sh) -> verdict (DECLARATION-QPC-r3 (b)).
  python3 n2_r3_diag_read.py <hven-bench> <store (H0 rows)> <BINARIES.txt> <diag out dir of one arm> <arm> [corpus NLP-46] [cell id]
verdicts (stdout line `VERDICT <arm> <cell> <v>`; rc 0 for the first three, 1 STOP, 2 usage/fail-closed):
  MOVER                       either QPC counter > 0 (listed with both counters)
  MOVER-COUNTERS-UNOBSERVABLE the row is still dnf_wall at the diagnostic's wall: no counters row, never zero-filled
  IDENTICAL                   reached, both counters 0, and the row agrees with H0 under compare_arm_rows: the original wall was a wall artifact
  STOP                        reached, both counters 0, and differs from H0 (the differences are printed)"""
import os
import sys

NEW = ("converged_refinement_arms", "certificate_gate_refusals")


def main():
    if len(sys.argv) < 6:
        print(__doc__)
        return 2
    bench, store, binaries, out, arm = os.path.realpath(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]
    corpus = sys.argv[6] if len(sys.argv) > 6 else "NLP-46"
    cid = sys.argv[7] if len(sys.argv) > 7 else "cutest/YORKNET/hven-sqp/sqp-qn"
    sys.path.insert(0, os.path.join(bench, "tu"))
    import i19_cells
    import i19_run
    spec = i19_run.load_spec()
    i19_cells.register_binary_arms(spec, i19_cells.read_declared_binaries(binaries))
    allowed = set(spec["neutrality"]["N2"]["differ_columns_allowed"]) | {"budget_wall_s"}  # r3 (b): the diagnostic's own cap is 1200 by declaration
    rows, _ = i19_run.read_leg_rows(out)
    mine = [(r, s) for r, s in rows if r["cell_id"] == cid]
    if len(rows) != 1 or len(mine) != 1:
        print("VERDICT %s %s FAIL-CLOSED (%d rows in %s, %d for the cell)" % (arm, cid, len(rows), out, len(mine)))
        return 2
    (rb, sb) = mine[0]
    h0 = i19_run.cell_table(store, corpus, "H0")
    if cid not in h0:
        print("VERDICT %s %s FAIL-CLOSED (no H0 row)" % (arm, cid))
        return 2
    print("diag row: outcome=%s status=%s wall_s=%s ; H0 row: outcome=%s status=%s wall_s=%s" % (
        rb.get("outcome"), rb.get("status"), rb.get("wall_s"), h0[cid][0].get("outcome"), h0[cid][0].get("status"), h0[cid][0].get("wall_s")))
    if rb.get("outcome") == "dnf_wall" and sb is None:
        print("VERDICT %s %s MOVER-COUNTERS-UNOBSERVABLE" % (arm, cid))
        return 0
    got = {c: (sb or {}).get(c) for c in NEW}
    if any(v is None or str(v).strip() == "" for v in got.values()):  # a blank cell is a missing counter, never 0
        print("VERDICT %s %s FAIL-CLOSED (reached row without the QPC counters %s)" % (arm, cid, got))
        return 2
    print("counters", got)
    if any(int(float(v)) != 0 for v in got.values()):
        print("VERDICT %s %s MOVER %s" % (arm, cid, got))
        return 0
    d, _, _, und = i19_run.compare_arm_rows({cid: h0[cid]}, {cid: (rb, sb)}, allowed, list(NEW), "H0", arm)
    if d or und:
        for t in d:
            print("DIFF", t)
        for u in und:
            print("DIFF undeclared arm-only column", u)
        print("VERDICT %s %s STOP" % (arm, cid))
        return 1
    print("VERDICT %s %s IDENTICAL" % (arm, cid))
    return 0


if __name__ == "__main__":
    sys.exit(main())
