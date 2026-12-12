#!/usr/bin/env python3
"""qpcs_compare_r3.py -- corpus comparer of DECLARATION-QPCS-legs-r3 r3-4.2 (as amended by r4).  Legs L1, L2, L2W.

  qpcs_compare_r3.py --leg <L1|L2|L2W> --store <root> --bench <hven-bench checkout> --xhash-dir <dir> --baseline <arm>
                     --corpora NAME:COUNT[,NAME:COUNT...] ARM [ARM ...]
                     [--instruments F] [--runner-dir D] [--out-dir D]

Every r2 rule is kept (A10 NOT-REACHED, the one-arm-wall DIFF, counters on one side only, a missing x hash, rc 2 on a missing or empty
arm store or a short count) plus the r3-4.1 rules (R-SELF R-NAMES R-ROOT R-PIN R-PROV R-PROTO R-SCHEMA R-EXCLUDE R-MODE R-COUNT R-ERR).
No column intersection is used anywhere: the column set of every file is checked for exact equality with COLUMNS-<kind>.txt first.
Option-off arms (B8, X8, RD8): any non-zero witness.* value is rc 1 (WITNESS-OFF).  RD8ON witness columns go to qpcs_l3_reader.py.
rc 0 PASS; 1 DIFF / one-arm wall / WITNESS-OFF / void row / exception cell; 2 input refused; 3 non-vacuity (not used here)."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import r3core as R  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    R.add_common_args(ap)
    ap.add_argument("--bench", required=True)
    ap.add_argument("--xhash-dir", required=True)
    ap.add_argument("--baseline", required=True)
    ap.add_argument("--corpora", required=True)
    ap.add_argument("arms", nargs="+")
    a = ap.parse_args()
    rep = R.Report()
    try:
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, [a.baseline] + a.arms)
        if not os.path.isdir(a.bench):
            raise R.Stop("R-ROOT", "hven-bench checkout %s is not a directory" % a.bench)
        corpora = R.parse_corpora(rep, a.corpora)
        arms = [a.baseline] + a.arms
        bench_info = R.try_bench(a.bench)
        stats = dict(cells=0, compared=0, not_reached=0)
        xh = {x: R.load_xhash(a.xhash_dir, x) for x in arms}
        for corpus, want in corpora:
            tabs = R.load_corpus(ctx, rep, corpus, want, arms)
            if tabs is None or rep.refusals:
                continue
            R.compare_corpus(ctx, rep, corpus, tabs, a.baseline, a.arms, xh, bench_info, stats)
        print("TOTAL %s vs %s: %s" % (a.baseline, ",".join(a.arms), stats))
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("qpcs_compare_r3")


if __name__ == "__main__":
    sys.exit(main())
