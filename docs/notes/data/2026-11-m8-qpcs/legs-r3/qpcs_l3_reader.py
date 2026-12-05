#!/usr/bin/env python3
"""qpcs_l3_reader.py -- L3 corpus reader of DECLARATION-QPCS-legs-r3 r3-4.4 (as amended by r4).

  qpcs_l3_reader.py --leg L3 --store <root> --bench <hven-bench checkout> --xhash-dir <dir> --corpora NAME:COUNT[,...]
                    [--instruments F] [--runner-dir D] [--out-dir D] B8 RD8ON

Arms are exactly B8 (baseline) and RD8ON; any other arm is refused (R-NAMES).  Applies r3-4.1.
(a) every non-witness column of RD8ON identical to B8, through the same comparison core as qpcs_compare_r3.py (token DIFF);
(b) partition identity per RD8ON counters row: the 11 tier counters + witness_contract_errors == witness_reads;
(c) witness_contract_errors == 0;  (d) witness_exit_data_half_refusals <= witness_reads - witness_contract_errors
    ((b)-(d) are rc 1, token L3-ID, naming corpus, cell and identity);
(e) NON-VACUITY per corpus: sum of witness_reads > 0 (else NONVAC, rc 3).  The six SENS-Q positive controls are read by
    sensq_compare_r3.py --witness (r3-4.3), which is where r3-4 places them.
Writes <out-dir>/L3-tiers-<corpus>.csv (the 26 fields summed per corpus).  An option-off witness row cannot reach this reader (it accepts
only B8, which may carry no witness.* column, and RD8ON): a B8 file with a witness column is rc 2 R-SCHEMA.
rc 0 PASS; 1 DIFF or identity failure; 2 input refused; 3 non-vacuity failure."""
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
    ap.add_argument("--corpora", required=True)
    ap.add_argument("arms", nargs=2)
    a = ap.parse_args()
    rep = R.Report()
    try:
        if a.arms != ["B8", "RD8ON"]:
            raise R.Stop("R-NAMES", "this reader takes exactly the arms B8 RD8ON, got %s" % a.arms)
        ctx = R.make_ctx(a, os.path.abspath(__file__), [R.__file__], rep, a.arms)
        if not os.path.isdir(a.bench):
            raise R.Stop("R-ROOT", "hven-bench checkout %s is not a directory" % a.bench)
        corpora = R.parse_corpora(rep, a.corpora)
        bench_info = R.try_bench(a.bench)
        xh = {x: R.load_xhash(a.xhash_dir, x) for x in a.arms}
        stats = dict(cells=0, compared=0, not_reached=0)
        os.makedirs(ctx.out_dir, exist_ok=True)
        for corpus, want in corpora:
            tabs = R.load_corpus(ctx, rep, corpus, want, a.arms)
            if tabs is None or rep.refusals:
                continue
            R.compare_corpus(ctx, rep, corpus, tabs, "B8", ["RD8ON"], xh, bench_info, stats)
            sums = {w: 0 for w in R.WITNESS}
            for cid, c in sorted(tabs["RD8ON"].items()):
                if c["side"] is None:
                    continue
                v = R.witness_ints(rep, "%s RD8ON %s" % (corpus, cid), c["side"])
                if v is None:
                    continue
                R.l3_checks(rep, corpus, cid, v)
                for w in R.WITNESS:
                    sums[w] += v[w]
            if rep.refusals:
                continue
            with open(os.path.join(ctx.out_dir, "L3-tiers-%s.csv" % corpus), "w") as h:
                h.write("field,sum\n")
                for w in R.WITNESS:
                    h.write("%s,%d\n" % (w, sums[w]))
            print("TIERS %s %s" % (corpus, " ".join("%s=%d" % (w.replace("witness_", ""), sums[w]) for w in R.WITNESS)))
            if sums["witness_reads"] <= 0:
                rep.fail_nonvac("%s: sum of witness_reads over RD8ON is 0" % corpus)
    except R.Stop as e:
        rep.refuse(e.token, e.msg)
    return rep.finish("qpcs_l3_reader")


if __name__ == "__main__":
    sys.exit(main())
