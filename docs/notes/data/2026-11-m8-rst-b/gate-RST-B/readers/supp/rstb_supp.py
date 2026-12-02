#!/usr/bin/env python3
"""RST-B supplementary readers (gate-RST-B/DEVIATIONS.md item 12).  They wrap the PINNED readers of hven-bench rstb-harness
(tu/rstb_read.py, tu/rstb_nleg.py, tu/ens.py) and change ONE thing each; every change is switchable, and with the switch OFF
the output is byte-identical to the pinned reader (the A/A check, run and stored beside the outputs).

  pcell   --nr off|exclude   p_cell over pilot-format rows.  The pinned reader STOPS on a KILL row (wall-killed, not reached).
                             `exclude`: a cell whose row is KILL in ANY member of the base or the arm is NOT-REACHED for that
                             pair: it is listed, and left out of robust losses/gains and of sum p (never counted as solved or
                             unsolved, never zero-filled); the pinned pcell_compare runs on the remaining cells.
  robust  --nr off|exclude   the pinned robust_compare on two ensembles.  The pinned reader counts a not-reached member row as
                             "not strict-optimal" in p (a non-solve).  `exclude`: a cell with a not-reached member row in the
                             base or the arm is listed and left out of robust losses/gains and sum p.
  nleg    --supp off|on      the pinned N0..N5 comparator.  `on` makes the changes S1-S6 listed in DEVIATIONS item 12.
  n0r                        N0r (the pre-rider binary) vs F+B1+B2 member 0, every column, no selection, on every corpus.
"""
import argparse
import collections
import io
import os
import sys

HB = os.environ.get("HB", "/home/ghecht/Projects/hven-bench-rstb")
sys.path[:0] = [os.path.join(HB, "tu"), os.path.join(HB, "schema"), os.path.join(HB, "runners")]
import ens  # noqa: E402
import ens_members  # noqa: E402
import i19_cells  # noqa: E402
import i19_rule  # noqa: E402
import rstb_nleg as nl  # noqa: E402
import rstb_read as rr  # noqa: E402


# ----------------------------------------------------------------------------------------------- pcell
def kill_keys(spec, store, corpus, member, cells):
    """Cells of one member whose (merged-label) row is a KILL row, or which have no row (a STOP, as pinned)."""
    path = os.path.join(store, corpus, member, "pilot_rows.csv" if corpus == "PILOT-62" else "rows.csv")
    rows = rr.read_pilot_rows(path)
    cfg = i19_cells.arm_config(spec, member)
    killed, ok = set(), {}
    for problem, lab in cells:
        merged, _ = i19_cells.merge_pilot_label(spec, lab, cfg)
        r = rows.get((problem, merged))
        if r is None:
            raise SystemExit("STOP: %s: no row for %s / %s (label %s)" % (member, problem, lab, merged))
        if r.get("rc") == "KILL":
            killed.add((problem, lab))
        else:
            ok[(problem, lab)] = r
    return killed, ok


def cmd_pcell(a):
    if a.nr == "off":
        return rr.main(["rstb_read.py", "pcell", "--store", a.store, "--arm", a.arm, "--base", a.base, "--corpus", a.corpus]
                       + (["--cells", a.cells] if a.cells else []) + (["--binaries", a.binaries] if a.binaries else []))
    rr._register(a.binaries)
    spec = i19_cells.load_spec()
    cells = rr.read_cells(a.cells) if a.cells else list(i19_cells.pilot62())
    members = ens_members.members(5, "x0")
    per = {}
    for who, arm in (("base", a.base), ("arm", a.arm)):
        per[who] = [kill_keys(spec, a.store, a.corpus, ens_members.arm_name(arm, k, s), cells) for s, k in members]
    nr = {c: [] for c in cells}
    for who in ("base", "arm"):
        for j, (killed, _ok) in enumerate(per[who]):
            for c in killed:
                nr[c].append("%s m%d" % (who, j))
    kept = [c for c in cells if not nr[c]]
    base = [{c: ok[c] for c in kept} for _k, ok in per["base"]]
    arm = [{c: ok[c] for c in kept} for _k, ok in per["arm"]]
    r = rr.pcell_compare(base, arm, kept)
    for tag in ("strict", "optacc"):
        v = r[tag]
        print("PCELL %s %s vs %s %s: robust_losses=%d robust_gains=%d sum_p %.3f -> %.3f sigma_p_ok=%s" % (
            a.corpus, a.arm, a.base, tag, len(v["robust_losses"]), len(v["robust_gains"]), v["sum_p_base"],
            v["sum_p_arm"], v["sigma_p_ok"]))
        for k in v["robust_losses"]:
            print("  LOST %s %s" % k)
        for k in v["robust_gains"]:
            print("  GAINED %s %s" % k)
    excl = [c for c in cells if nr[c]]
    if excl:
        print("PCELL-NR %s %s vs %s: %d of %d cells have a wall-killed (not reached) row in a member of the base or the arm and "
              "are EXCLUDED from both readings above (never counted, never zero-filled); read over the other %d cells" % (
                  a.corpus, a.arm, a.base, len(excl), len(cells), len(kept)))
        for c in excl:
            print("  NR %s %s: %s" % (c[0], c[1], ", ".join(nr[c])))
    return 0


# ----------------------------------------------------------------------------------------------- robust
def nr_cells(e):
    return {c for c in e.ids for r in e.recs(c) if not r["ended"]}


def cmd_robust(a):
    if a.nr == "off":
        return rr.main(["rstb_read.py", "robust", "--store", a.store, "--base", a.base, "--arm", a.arm, "--corpora", a.corpora]
                       + (["--binaries", a.binaries] if a.binaries else []))
    rr._register(a.binaries)
    corpora = ens._corpora(a.corpora)
    m = ens.members_for(corpora, None)
    base, arm = rr._load(a.store, a.base, corpora, m, "x0"), rr._load(a.store, a.arm, corpora, m, "x0")
    drop = nr_cells(base) | nr_cells(arm)
    keep = [c for c in base.ids if c not in drop]
    fb = ens.Ensemble([{c: d[c] for c in keep} for d in base.data], base.kind)
    fa = ens.Ensemble([{c: d[c] for c in keep} for d in arm.data], arm.kind)
    r = rr.robust_compare(fb, fa)
    prm = ens.DEFAULT_PARAMS
    print("ROBUST-NR-EXCLUDED %s vs base %s %s members=%d cells=%d of %d (cells with a not-reached member row in the base or the "
          "arm are left out, never counted): robust_losses=%d cells / %d names robust_gains=%d cells / %d names sigma_p_ok=%s "
          "(loss: base p>=%s and arm p<=%s; gain mirrored; sum p(arm) >= sum p(base) - %s)" % (
              a.arm, a.base, ",".join(corpora), r["n"], r["cells"], len(base.ids), len(r["robust_losses"]), len(r["loss_names"]),
              len(r["robust_gains"]), len(r["gain_names"]), r["sigma_p_ok"], prm["robust_base_min"], prm["robust_arm_max"],
              prm["sigma_p_slack"]))
    for c, pb, pa in r["robust_losses"]:
        print("  LOST %s p %s -> %s" % ("/".join(c), pb, pa))
    for c, pb, pa in r["robust_gains"]:
        print("  GAINED %s p %s -> %s" % ("/".join(c), pb, pa))
    for fam, v in list(r["families"].items()) + [("POOLED", r["pooled"])]:
        print("  SUMP %-14s cells=%d sum_p %.3f -> %.3f ok=%s" % (fam, v["cells"], v["sum_p_base"], v["sum_p_arm"], v["ok"]))
    print("  NR-EXCLUDED cells: %d" % len(drop))
    return 0


# ----------------------------------------------------------------------------------------------- nleg
F3_COUNTERS = ("side.trust_region_floor_exits",)
COUNTER_COLS = ("restoration_factorizations", "restoration_unproductive_entries", "restoration_no_progress_requests",
                "restoration_budget_cuts", "restoration_no_accept_refusals", "restoration_refusal_feasibility")
C_PRIME_REFUSAL_COLS = ("restoration_no_progress_refusals", "restoration_no_progress_requests")


TU2_CELLS = os.environ.get("RSTB_TU2_CELLS", os.path.join(HB, ".scratch/rstb-run/tu2_cells.tsv"))


def load_flat_cells(store, corpus, member):
    """S6: {(problem, cell label): (row, None)} of one member's pilot-format rows, paired by the DECLARED CELL LIST (as the pinned
    `rstb_read.pilot_member_rows` does: each cell's row label is `i19_cells.merge_pilot_label(cell label, member config)`).  The
    pinned `rstb_nleg.load_flat` keys by (problem, base_label(label)), which collapses PILOT-62's 62 cells to 10 keys and TU2-48's 48
    cells to 8 (the last row of a key wins): it compares 10 and 8 cells.  An absent file -> {}; a cell with no row is simply absent
    (reported as MISSING by the comparison)."""
    path = os.path.join(store, corpus, member, "pilot_rows.csv" if corpus == "PILOT-62" else "rows.csv")
    if not os.path.exists(path):
        return {}
    spec = i19_cells.load_spec()
    cells = list(i19_cells.pilot62()) if corpus == "PILOT-62" else rr.read_cells(TU2_CELLS)
    rows = rr.read_pilot_rows(path)
    cfg = i19_cells.arm_config(spec, member)
    out = {}
    for problem, lab in cells:
        merged, _ = i19_cells.merge_pilot_label(spec, lab, cfg)
        r = rows.get((problem, merged))
        if r is not None:
            out[(problem, lab)] = (r, None)
    return out


def is_nr(row):
    return row.get("outcome") == "dnf_wall" or row.get("rc") == "KILL"


def supp_diff_cell(leg, name, flat, ra, sa, rb, sb, measures):
    d = nl.diff_cell(ra, sa, rb, sb, measures)
    out = []
    for col, va, vb in d:
        if flat and col == "label":                                  # S1
            continue
        if flat and name in ("N0", "N0r") and col in COUNTER_COLS and (va in (None, "")) != (vb in (None, "")):   # S2: a counter column only one binary emits
            continue
        out.append((col, va, vb))
    return out


def supp_classify(leg, name, diffs, rb, sb):
    kind = leg["relabel"]
    if not kind or not diffs:
        return ""
    if name == "N1":                                                  # S4: the F3 relabel moves the floor-exit counter, 1 -> 0
        if all(c in RELABEL_OK_N1 or (c in F3_COUNTERS and (va, vb) == ("1", "0")) for c, va, vb in diffs):
            return "f3"
        return ""
    if any(c not in nl.RELABEL_COLS and c.replace("side.", "") not in nl.RELABEL_SIDE for c, _, _ in diffs):
        return ""
    if kind == "noprog":                                              # S3: the C' side's counter carries its own name
        for col in C_PRIME_REFUSAL_COLS:
            try:
                if nl.val(rb, sb, col) >= 1:
                    return "noprog"
            except nl.NotEvaluable:
                continue
        # S7: the C' relabel fires at "below the cap and no step accepted since the resume", a test the ledger counter
        # (read at tolerance 1 over SOLVED accepts only) does not mirror, so the counter can read 0 on a relabelled row.  The
        # exact form numerical_error -> stalled in the status column, every other column equal, can only be that relabel
        # (the C' commit changes no other status); it is listed as its own kind, not as counter-evidenced.
        if [(c, va, vb) for c, va, vb in diffs] == [("status", "numerical_error", "stalled")]:
            return "status-only"
        return ""
    return "f3"


RELABEL_OK_N1 = tuple(nl.RELABEL_COLS | {"side." + c for c in nl.RELABEL_SIDE})


def supp_compare_sets(leg, name, flat, a, b, measures):
    src = b if leg["src"] == "arm" else a
    sel_fn = leg["sel"]
    res = dict(selected=0, complement=0, diffs=[], relabels=[], movers=[], missing=[], nr=[], not_evaluable=[])
    for k in sorted(set(a) | set(b)):
        if k not in a or k not in b:
            res["missing"].append((k, "base only" if k in a else "arm only"))
            continue
        (ra, sa), (rb, sb) = a[k], b[k]
        if is_nr(ra) or is_nr(rb):                                    # S5
            res["nr"].append((k, "base" if is_nr(ra) else "", "arm" if is_nr(rb) else ""))
            continue
        rs, ss = src[k]
        try:
            inside = True if sel_fn is None else bool(sel_fn(rs, ss))
        except nl.NotEvaluable as e:
            res["not_evaluable"].append((k, str(e)))
            continue
        d = supp_diff_cell(leg, name, flat, ra, sa, rb, sb, measures)
        if inside:
            res["selected"] += 1
            if d:
                kind = supp_classify(leg, name, d, rb, sb)
                (res["relabels"] if kind else res["diffs"]).append((k, kind, d))
        else:
            res["complement"] += 1
            if d:
                res["movers"].append((k, d))
    return res


def supp_report(name, corpus, j, r, out):
    out.write("NLEG %s %s m%d: selected=%d differences=%d relabels=%d missing=%d | complement=%d movers=%d | not_reached=%d "
              "cell_not_evaluable=%d\n" % (name, corpus, j, r["selected"], len(r["diffs"]), len(r["relabels"]), len(r["missing"]),
                                          r["complement"], len(r["movers"]), len(r["nr"]), len(r["not_evaluable"])))
    for k, kind, d in r["diffs"]:
        out.write("  DIFF %s: %s\n" % (k, "; ".join("%s %s != %s" % x for x in d[:6])))
    for k, kind, d in r["relabels"]:
        out.write("  RELABEL(%s) %s: %s\n" % (kind, k, "; ".join("%s %s -> %s" % x for x in d)))
    for k, why in r["missing"]:
        out.write("  MISSING %s: %s\n" % (k, why))
    for k, d in r["movers"]:
        out.write("  MOVER %s: %s\n" % (k, "; ".join("%s %s -> %s" % x for x in d[:4])))
    for k, x, y in r["nr"]:
        out.write("  NOT-REACHED %s: %s\n" % (k, " ".join(s for s in (x, y) if s)))
    for k, why in r["not_evaluable"]:
        out.write("  CELL-NOT-EVALUABLE %s: selection column %s absent from a row that ran\n" % (k, why))


def supp_run(store, name, kinds, out=sys.stdout):
    leg = nl.LEGS[name]
    meas = nl._measures()
    tot = collections.Counter()
    sets = []
    for corpus in nl.ENS_CORPORA if "ens" in kinds else ():
        for j in range(nl.n_members(corpus)):
            sets.append((corpus, j, False, nl.load_ens(store, corpus, nl.member_name(leg["base"], j)),
                         nl.load_ens(store, corpus, nl.member_name(leg["arm"], j)), meas))
    for kind, rel in (("tu2", "TU2-48/%s/rows.csv"), ("pilot", "PILOT-62/%s/pilot_rows.csv")):
        if kind not in kinds:
            continue
        for j in range(6):
            corpus = "TU2-48" if kind == "tu2" else "PILOT-62"
            sets.append((corpus, j, True, load_flat_cells(store, corpus, nl.member_name(leg["base"], j)),
                         load_flat_cells(store, corpus, nl.member_name(leg["arm"], j)), None))
    for corpus, j, flat, a, b, m in sets:
        if not a or not b:
            out.write("NLEG %s %s m%d: NO ROWS (base %d, arm %d)\n" % (name, corpus, j, len(a), len(b)))
            tot["no_rows"] += 1
            continue
        if flat and corpus == "PILOT-62" and leg["sel"] is not None:
            out.write("NLEG %s %s m%d: NOT-EVALUABLE (PILOT-62 rows carry no selection column; declared, section 3)\n" % (name, corpus, j))
            tot["not_evaluable_sets"] += 1
            continue
        r = supp_compare_sets(leg, name, flat, a, b, m)
        supp_report(name, corpus, j, r, out)
        tot["diffs"] += len(r["diffs"]) + len(r["missing"])
        tot["relabels"] += len(r["relabels"])
        tot["nr_cells"] += len(r["nr"])
        tot["cell_ne"] += len(r["not_evaluable"])
        tot["selected"] += r["selected"]
    verdict = "FAIL" if tot["diffs"] else ("INCOMPLETE" if tot["no_rows"] or tot["not_evaluable_sets"] or tot["cell_ne"] else "PASS")
    out.write("NLEG-SUPP %s VERDICT %s: %d unexplained differences; %d listed relabels; %d selected cells compared; %d not-reached "
              "cells set aside (never compared, never zero-filled); %d cells and %d member-sets not evaluable (selection column "
              "absent); %d member-sets without rows\n" % (name, verdict, tot["diffs"], tot["relabels"], tot["selected"],
                                                         tot["nr_cells"], tot["cell_ne"], tot["not_evaluable_sets"], tot["no_rows"]))
    return verdict


def cmd_nleg(a):
    if a.supp == "off":
        return nl.main(["rstb_nleg.py", "--store", a.store, "--leg", a.leg])
    v = supp_run(a.store, a.leg, {"ens", "tu2", "pilot"})
    return 0 if v == "PASS" else 1


# ----------------------------------------------------------------------------------------------- N0r
def cmd_n0r(a):
    leg = dict(arm="N0r", base="F+B1+B2", sel=None, src="arm", relabel=None)
    meas = nl._measures()
    tot = collections.Counter()
    for corpus, flat, loader in (("TRAIN-238", False, None), ("CAP-238-1", False, None), ("CAP-238-01", False, None),
                                 ("NLP-46", False, None), ("TU2-48", True, "TU2-48/%s/rows.csv"),
                                 ("PILOT-62", True, "PILOT-62/%s/pilot_rows.csv")):
        if flat:
            x, y = load_flat_cells(a.store, corpus, "F+B1+B2"), load_flat_cells(a.store, corpus, "N0r")
        else:
            x, y = nl.load_ens(a.store, corpus, "F+B1+B2"), nl.load_ens(a.store, corpus, "N0r")
        if not x or not y:
            print("N0R %s: NO ROWS (F+B1+B2 %d, N0r %d)" % (corpus, len(x), len(y)))
            tot["no_rows"] += 1
            continue
        r = supp_compare_sets(leg, "N0r", flat, x, y, None if flat else meas) if a.nr_aware else nl.compare_sets(leg, x, y, None if flat else meas)
        nr = r.get("nr", [])
        print("N0R %s member 0: compared=%d differences=%d missing=%d not_reached_set_aside=%d" % (
            corpus, r["selected"], len(r["diffs"]), len(r["missing"]), len(nr)))
        for k, kind, d in r["diffs"]:
            print("  DIFF %s: %s" % (k, "; ".join("%s %s != %s" % t for t in d[:6])))
        for k, why in r["missing"]:
            print("  MISSING %s: %s" % (k, why))
        for k, p, q in nr:
            print("  NOT-REACHED %s: %s" % (k, " ".join(s for s in (p, q) if s)))
        tot["diffs"] += len(r["diffs"]) + len(r["missing"])
        tot["compared"] += r["selected"]
        tot["nr"] += len(nr)
    print("N0R VERDICT %s: %d differences over %d compared cells; %d not-reached cells set aside; %d corpora without rows" % (
        "FAIL" if tot["diffs"] else ("INCOMPLETE" if tot["no_rows"] else "PASS"), tot["diffs"], tot["compared"], tot["nr"], tot["no_rows"]))
    return 0


def cmd_pdiv_nlp(a):
    """The 26-cell endpoint's NLP-46 cells (the pinned `rstb_read.py pdiv` cannot load NLP-46: its CLI refuses a pooled corpus list and
    its own NLP-only branch loads an empty one).  Same `pdiv_report`, same print format, NLP-46 ensemble (member 0 + x1, x2)."""
    rr._register(a.binaries)
    e = rr._load(a.store, a.arm, ["NLP-46"], 2, "x0")
    for row in rr.pdiv_report({"NLP-46": e}, [c for c in rr.PDIV_CELLS if c[0] == "NLP-46"]):
        print("PDIV %s %s/%s/%s classes=%s" % (a.arm, row["cell"][0], row["cell"][1], row["cell"][2], ",".join(row["classes"])))
        for j, mrow in enumerate(row["members"]):
            print("  m%d %s la=%s entries=%s iters=%s resto_facts=%s b1=%s b2=%s" % (
                j, mrow["status"] or "not-reached", mrow["la"], mrow["entries"], mrow["iters"], mrow["resto_facts"],
                int(mrow["b1_refusal"]), int(mrow["b2_cut"])))
    return 0


def main(argv):
    ap = argparse.ArgumentParser(prog="rstb_supp.py")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pcell")
    p.add_argument("--store", required=True)
    p.add_argument("--arm", required=True)
    p.add_argument("--base", default="H0")
    p.add_argument("--corpus", default="PILOT-62")
    p.add_argument("--cells")
    p.add_argument("--binaries")
    p.add_argument("--nr", choices=("off", "exclude"), default="exclude")
    r = sub.add_parser("robust")
    r.add_argument("--store", required=True)
    r.add_argument("--arm", required=True)
    r.add_argument("--base", default="H0")
    r.add_argument("--corpora", required=True)
    r.add_argument("--binaries")
    r.add_argument("--nr", choices=("off", "exclude"), default="exclude")
    n = sub.add_parser("nleg")
    n.add_argument("--store", required=True)
    n.add_argument("--leg", required=True, choices=sorted(nl.LEGS))
    n.add_argument("--supp", choices=("off", "on"), default="on")
    z = sub.add_parser("n0r")
    z.add_argument("--store", required=True)
    z.add_argument("--nr-aware", action="store_true", help="set aside rows that did not run (dnf_wall / KILL) instead of comparing them")
    for sp in (n, z):
        sp.add_argument("--binaries", help="the declared-binaries file (registers the declared arms, needed to pair pilot-format rows)")
    d = sub.add_parser("pdiv-nlp")
    d.add_argument("--store", required=True)
    d.add_argument("--arm", required=True)
    d.add_argument("--binaries")
    a = ap.parse_args(argv[1:])
    if a.cmd in ("nleg", "n0r"):
        rr._register(a.binaries)
    return {"pcell": cmd_pcell, "robust": cmd_robust, "nleg": cmd_nleg, "n0r": cmd_n0r, "pdiv-nlp": cmd_pdiv_nlp}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
