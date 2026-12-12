#!/usr/bin/env python3
"""l5_cells_r3.py -- the L5 NLP-46 cell list (DECLARATION-QPCS-legs-r3 r3-4.9; r4).

  l5_cells_r3.py --leg L5 --store <L3 store root> --corpora NLP-46:46 [--instruments F] [--runner-dir D] [--out-dir D] B8 RD8ON

Applies r3-4.1 to the L3 store (arms B8 and RD8ON; counter-leg protocol).  Derives the NLP-46 cells whose RD8ON counters row has
witness.witness_factorizations > 0 and writes them to <out-dir>/L5-cells.txt.  rc 2 if the L3 store is missing or short (R-COUNT, or any
r3-4.1 refusal); rc 3 (NONVAC) if the list is empty; rc 1 only for R-ERR void/exception rows.  rc 0 otherwise."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--corpora", required=True)
    ap.add_argument("arms", nargs=2)
    a = ap.parse_args()
    rep = R.Report()
    try:
        if a.arms != ["B8", "RD8ON"]:
            raise R.Stop("R-NAMES", "this reader takes exactly the arms B8 RD8ON, got %s" % a.arms)
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, a.arms)
        corpora = R.parse_corpora(rep, a.corpora)
        if [c for c, _ in corpora] != ["NLP-46"]:
            raise R.Stop("R-COUNT", "L5 cells are derived from NLP-46 only, got %s" % [c for c, _ in corpora])
        tabs = R.load_corpus(ctx, rep, "NLP-46", corpora[0][1], a.arms)
        if tabs is not None and not rep.refusals:
            cells = []
            for cid, c in sorted(tabs["RD8ON"].items()):
                if c["side"] is None:
                    continue
                v = R.witness_ints(rep, "NLP-46 RD8ON %s" % cid, c["side"])
                if v is not None and v["witness_factorizations"] > 0:
                    cells.append(cid)
            if not rep.refusals:
                os.makedirs(ctx.out_dir, exist_ok=True)
                with open(os.path.join(ctx.out_dir, "L5-cells.txt"), "w") as h:
                    h.write("# L5 NLP-46 cells with witness.witness_factorizations > 0 on RD8ON (r3-4.9), from %s\n" % a.store)
                    for cid in cells:
                        h.write("NLP-46 %s\n" % cid)
                    h.write("n=%d\n" % len(cells))
                print("L5 n=%d" % len(cells))
                if not cells:
                    rep.fail_nonvac("the derived NLP-46 L5 cell list is empty")
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("l5_cells_r3")


if __name__ == "__main__":
    sys.exit(main())
