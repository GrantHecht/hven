#!/usr/bin/env python3
"""qpcs_l5_report.py -- L5 informational wall-clock report (DECLARATION-QPCS-legs-r3 r3-4.9; r4).

  qpcs_l5_report.py --leg L5 --store <store-l5 root> --cells <L5-cells.txt from l5_cells_r3.py> [--instruments F] [--runner-dir D]
                    [--out-dir D] RD8 RD8ON

Per-cell wall ratio RD8ON/RD8 (results.csv wall_s) with the provenance stamp as first lines.  Applies r3-4.1 (R-NAMES R-ROOT R-PIN R-PROV
R-SCHEMA on results.csv R-MODE R-COUNT R-ERR); R-PROTO does not apply (L5 is serial).  Refuses (rc 2, token RUNMODE) any store file whose
`# run.mode:` header is not the serial value recorded at stage 2 in runner-r3/L5-RUNMODE.txt.  The cell set of each arm must equal the
--cells list.  Informational only: no bar, never compared with a co-run timing.  SENS-Q wall time: r3-4.9 names no SENS-Q wall
source (the SENS-Q CSV has no wall column), so none is read; this is printed.
rc 0 report written; 2 input refused; 1 only for R-ERR void/exception rows."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--cells", required=True)
    ap.add_argument("arms", nargs=2)
    a = ap.parse_args()
    rep = R.Report()
    try:
        if a.arms != ["RD8", "RD8ON"]:
            raise R.Stop("R-NAMES", "this reader takes exactly the arms RD8 RD8ON, got %s" % a.arms)
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, a.arms)
        rm = os.path.join(ctx.rdir, "L5-RUNMODE.txt")
        if not os.path.exists(rm):
            raise R.Stop("RUNMODE", "%s is missing" % rm)
        ctx.runmode = open(rm).read().strip()
        if not ctx.runmode:
            raise R.Stop("RUNMODE", "%s is empty" % rm)
        if not os.path.exists(a.cells):
            raise R.Stop("R-COUNT", "cell list %s is missing" % a.cells)
        want = [ln.split(None, 1)[1].strip() for ln in open(a.cells) if ln.startswith("NLP-46 ")]
        if not want:
            raise R.Stop("R-COUNT", "cell list %s names no NLP-46 cell" % a.cells)
        tabs = R.load_corpus(ctx, rep, "NLP-46", len(want), a.arms, counters=False, proto=False)
        if tabs is not None and not rep.refusals:
            for arm in a.arms:
                if set(tabs[arm]) != set(want):
                    rep.refuse("R-COUNT", "NLP-46/%s: cell set differs from %s" % (arm, a.cells))
        if tabs is not None and not rep.refusals:
            print("L5 informational wall ratio RD8ON/RD8 (serial, run.mode=%s); no bar" % ctx.runmode)
            for cid in sorted(want):
                try:
                    w0, w1 = (float(tabs[x][cid]["row"]["wall_s"]) for x in a.arms)
                except (ValueError, KeyError):
                    rep.refuse("R-COUNT", "NLP-46 %s: wall_s is not a number" % cid)
                    continue
                print("L5CELL %s RD8=%.6g RD8ON=%.6g ratio=%s" % (cid, w0, w1, "%.4f" % (w1 / w0) if w0 > 0 else "n/a"))
            print("L5 SENS-Q wall: not read (r3-4.9 names no SENS-Q wall source)")
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("qpcs_l5_report")


if __name__ == "__main__":
    sys.exit(main())
