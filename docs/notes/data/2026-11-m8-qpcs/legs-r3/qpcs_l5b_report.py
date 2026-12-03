#!/usr/bin/env python3
"""qpcs_l5b_report.py -- L5b informational wall report, B8 vs RD8, with the counter/status identity STOP (INTERPRETATIONS-r4 reading 21).

  qpcs_l5b_report.py --leg L5b --store <store-l5b | store-l5b-rerun root> --cells <cell list> --bench <hven-bench checkout>
                     [--flags-out F] [--instruments F] [--runner-dir D] [--out-dir D] B8 RD8

A NEW reader (qpcs_l5_report.py refuses this pair by design and is unchanged).  Applies the r3-4.1 store rules through r3core (R-SELF
R-NAMES R-ROOT R-PIN R-PROV R-SCHEMA R-MODE R-COUNT R-ERR, plus RUNMODE = runner-r3/L5-RUNMODE.txt on every file; R-PROTO does not apply,
the leg is serial).  The cell set of each arm must equal --cells.

Hard condition (reading 21; any failure is rc 1 = STOP): per cell, B8 and RD8 agree on every results.csv column except wall_s,
options_label, options_digest (R-MODE's), and on every non-witness counters-hven-sqp.csv column, byte for byte; columns of hven-bench
schema class `measure` (residual class) are compared by schema/compare.py measures_agree (the round's calibrated near-ulp gate), and each
gate-only agreement is printed (GATE line).  Both arms must have a counters row, and no cell may be dnf_wall on either arm.  Every
witness.* on RD8 is 0 (r3core WITNESS-OFF).

Flag rule: ratio = RD8 wall_s / B8 wall_s; outside [0.95, 1.05] prints FLAG and (with --flags-out) writes the cell to a re-run list in the
cell-list format.  Flags are informational and never change rc.
rc 0 report written, identity holds; 1 identity difference / void error row / solver exception; 2 input refused."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402

LO, HI = 0.95, 1.05


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--cells", required=True)
    ap.add_argument("--bench", required=True)
    ap.add_argument("--flags-out", default=None)
    ap.add_argument("arms", nargs=2)
    a = ap.parse_args()
    rep = R.Report()
    try:
        if a.arms != ["B8", "RD8"]:
            raise R.Stop("R-NAMES", "this reader takes exactly the arms B8 RD8, got %s" % a.arms)
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, a.arms)
        klass, sc = R.try_bench(a.bench)
        if sc is None or not klass:
            raise R.Stop("R-ROOT", "cannot load the near-ulp gate (schema/compare.py, schema/columns.py) from %s" % a.bench)
        measure = {c for c, k in klass.items() if k == "measure"}
        print("GATE-DEF measure columns %s; rel=%g abs_floor=%g" % (sorted(measure), sc.MEASURE_REL, getattr(sc, "MEASURE_ABS_FLOOR", float("nan"))))
        rm = os.path.join(ctx.rdir, "L5-RUNMODE.txt")
        if not os.path.exists(rm) or not open(rm).read().strip():
            raise R.Stop("RUNMODE", "%s is missing or empty" % rm)
        ctx.runmode = open(rm).read().strip()
        if not os.path.exists(a.cells):
            raise R.Stop("R-COUNT", "cell list %s is missing" % a.cells)
        want = [ln.split(None, 1)[1].strip() for ln in open(a.cells) if ln.startswith("NLP-46 ")]
        if not want or len(set(want)) != len(want):
            raise R.Stop("R-COUNT", "cell list %s names no NLP-46 cell or holds a duplicate" % a.cells)
        tabs = R.load_corpus(ctx, rep, "NLP-46", len(want), a.arms, counters=True, proto=False)
        if tabs is not None and not rep.refusals:
            for arm in a.arms:
                if set(tabs[arm]) != set(want):
                    rep.refuse("R-COUNT", "NLP-46/%s: cell set differs from %s" % (arm, a.cells))
        if tabs is None or rep.refusals:
            return rep.finish("qpcs_l5b_report")
        # ---- identity (the STOP condition)
        exact = gated = 0
        for cid in sorted(want):
            ra, rb = tabs["B8"][cid]["row"], tabs["RD8"][cid]["row"]
            sa, sb = tabs["B8"][cid]["side"], tabs["RD8"][cid]["side"]
            if "dnf_wall" in (ra.get("outcome"), rb.get("outcome")):
                rep.diff("NLP-46 %s dnf_wall on %s (wall-dependent; reading 21 STOP)" % (cid, [x for x, r in (("B8", ra), ("RD8", rb)) if r.get("outcome") == "dnf_wall"]))
                continue
            if sa is None or sb is None:
                rep.diff("NLP-46 %s counters row missing on %s" % (cid, [x for x, s in (("B8", sa), ("RD8", sb)) if s is None]))
                continue
            cell_gate = []
            for col in sorted(set(ra) | set(rb)):
                if col in R.RES_EXCLUDE:
                    continue
                va, vb = ra.get(col), rb.get(col)
                if col == "cell_id":
                    va, vb = R.norm(va), R.norm(vb)
                if va == vb:
                    continue
                if col in measure and sc.measures_agree(va, vb):
                    cell_gate.append("%s %s~%s" % (col, va, vb))
                    continue
                rep.diff("NLP-46 %s row.%s B8=%s RD8=%s" % (cid, col, va, vb))
            for col in sorted(set(sa) | set(sb)):
                if col.startswith("witness."):
                    continue
                va, vb = sa.get(col), sb.get(col)
                if col == "cell_id":
                    va, vb = R.norm(va), R.norm(vb)
                if va != vb:
                    rep.diff("NLP-46 %s side.%s B8=%s RD8=%s" % (cid, col, va, vb))
            if cell_gate:
                gated += 1
                print("GATE NLP-46 %s near-ulp agreement only: %s" % (cid, "; ".join(cell_gate)))
            else:
                exact += 1
        print("IDENTITY NLP-46 B8 vs RD8: cells=%d byte-identical=%d gate-only=%d differences=%d" % (len(want), exact, gated, rep.diffs))
        # ---- informational wall table
        print("L5b informational wall ratio RD8/B8 (serial, run.mode=%s); no bar; flag window [%.2f, %.2f]" % (ctx.runmode, LO, HI))
        flags = []
        for cid in sorted(want):
            try:
                w0, w1 = (float(tabs[x][cid]["row"]["wall_s"]) for x in a.arms)
            except (ValueError, KeyError):
                rep.refuse("R-COUNT", "NLP-46 %s: wall_s is not a number" % cid)
                continue
            if w0 <= 0:
                rep.refuse("R-COUNT", "NLP-46 %s: B8 wall_s %r is not positive" % (cid, w0))
                continue
            r = w1 / w0
            f = not (LO <= r <= HI)
            print("L5BCELL %s B8=%.6g RD8=%.6g ratio=%.4f%s" % (cid, w0, w1, r, " FLAG" if f else ""))
            if f:
                flags.append(cid)
        for cid in flags:
            print("FLAG %s" % cid)
        print("FLAGS n=%d" % len(flags))
        if a.flags_out:
            with open(a.flags_out, "w") as h:
                h.write("# L5b cells outside [%.2f, %.2f] (reading 21 flag rule), from %s\n" % (LO, HI, ctx.root))
                h.writelines("NLP-46 %s\n" % c for c in flags)
                h.write("n=%d\n" % len(flags))
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("qpcs_l5b_report")


if __name__ == "__main__":
    sys.exit(main())
