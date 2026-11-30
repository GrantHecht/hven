#!/usr/bin/env python3
"""l2w_cells_r3.py -- the L2W cell list (DECLARATION-QPCS-legs-r3 r3-4.5 and r3-6; r4).

  l2w_cells_r3.py --leg L2W --store <L1/L2 store root> --corpora NAME:COUNT[,...] [--l2w-store <store-l2w root>]
                  [--instruments F] [--runner-dir D] [--out-dir D]

Reads the r3 L1/L2 store (arms B8 X8 RD8, through r3-4.1 and the A10 rule of r3-9): a cell that is dnf_wall on EVERY arm with no counters
row on ANY arm is NOT-REACHED and enters the L2W list; a dnf_wall on some arms only (or a counters row on some arms only) is a DIFF
(rc 1, token DIFF) and is never an L2W cell.  Writes <out-dir>/L2W-cells.txt (one `<corpus> <cell_id>` per line, then `n=<n>`).
n = 0 is allowed and recorded as "no NOT-REACHED cells" (L2W vacuous by rule, not by failure).
With --l2w-store: also reads that store (corpus L2W, arms B8 X8 RD8), where every results row must carry budget_iters = 2 and
budget_wall_s = 1200.0 (token BUDGET, rc 2), and whose cell set must equal the derived list (R-COUNT, rc 2).
rc 0 PASS; 1 one-arm wall; 2 input refused (missing arm, short count, budget terms, ...)."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402

ARMS = ["B8", "X8", "RD8"]


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--corpora", required=True)
    ap.add_argument("--l2w-store", default=None)
    a = ap.parse_args()
    rep = R.Report()
    try:
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, ARMS)
        corpora = R.parse_corpora(rep, a.corpora)
        listed = []
        for corpus, want in corpora:
            tabs = R.load_corpus(ctx, rep, corpus, want, ARMS)
            if tabs is None or rep.refusals:
                continue
            nr = 0
            for cid in sorted(tabs["B8"]):
                recs = {x: tabs[x][cid] for x in ARMS}
                wall = {x: recs[x]["row"].get("outcome") == "dnf_wall" for x in ARMS}
                side = {x: recs[x]["side"] is not None for x in ARMS}
                if all(wall.values()) and not any(side.values()):
                    sts = {x: (recs[x]["row"].get("status"), recs[x]["row"].get("outcome")) for x in ARMS}
                    if len(set(sts.values())) != 1:
                        rep.diff("%s %s NOT-REACHED rows disagree on status/outcome %s" % (corpus, cid, sts))
                    else:
                        listed.append((corpus, cid)); nr += 1
                elif any(wall.values()):
                    rep.diff("%s %s dnf_wall on %s only / counters on %s (a DIFF, never an L2W cell; re-run ALONE before calling it a deviation)" % (
                        corpus, cid, [x for x in ARMS if wall[x]], side))
            print("CORPUS %s: cells=%d NOT-REACHED=%d" % (corpus, len(tabs["B8"]), nr))
        if not rep.refusals:
            os.makedirs(ctx.out_dir, exist_ok=True)
            with open(os.path.join(ctx.out_dir, "L2W-cells.txt"), "w") as h:
                h.write("# L2W cells by rule (r3-6), derived by l2w_cells_r3.py leg %s from %s\n" % (a.leg, a.store))
                for c, cid in listed:
                    h.write("%s %s\n" % (c, cid))
                h.write("n=%d\n" % len(listed))
                if not listed:
                    h.write("# no NOT-REACHED cells: L2W vacuous by rule, not by failure\n")
            print("L2W n=%d%s" % (len(listed), "" if listed else " (no NOT-REACHED cells; L2W vacuous by rule)"))
            if a.l2w_store:
                ctx.root = os.path.realpath(a.l2w_store)
                tabs = R.load_corpus(ctx, rep, "L2W", len(listed), ARMS)
                if tabs is not None:
                    got, want_ids = set(tabs["B8"]), {cid for _, cid in listed}
                    if got != want_ids:
                        rep.refuse("R-COUNT", "L2W store cell set differs from the derived list (extra %s missing %s)" % (
                            sorted(got - want_ids)[:3], sorted(want_ids - got)[:3]))
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("l2w_cells_r3")


if __name__ == "__main__":
    sys.exit(main())
