#!/usr/bin/env python3
"""RST-B section 3e reports (gate-RST-B/DEVIATIONS.md item 13): the 33 confounded cells per member for R and every arm, the
predictions scored hit/miss under the declaration's own scoring text, and the h at every B1 refusal.  Reads rows only.
A row that was not reached (dnf_wall / KILL) is printed as NR and is never a number; a prediction that needs such a row is
NOT-SCOREABLE for that member (never a hit, never a miss)."""
import csv
import os
import sys

HB = os.environ.get("HB", "/home/ghecht/Projects/hven-bench-rstb")
sys.path[:0] = [os.path.join(HB, "tu"), os.path.join(HB, "schema"), os.path.join(HB, "runners")]
import ens  # noqa: E402
import ens_members  # noqa: E402
import i19_cells  # noqa: E402
import i19_rule  # noqa: E402
import rstb_read as rr  # noqa: E402

STORE = os.path.join(HB, ".scratch/store-rstb")
G = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TU2_CELLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "tu2_cells.tsv")
ARMS = ["H0", "C'", "F", "F+B1", "F+B1+B2", "F2", "F2'", "F2+B1+B2", "F2'+B1+B2"]
B1_ARMS = ["F+B1", "F+B1+B2", "F2+B1+B2", "F2'+B1+B2"]
NLP_CELLS = [("BRITGAS", "default"), ("BRITGAS", "sqp-qn"), ("DALLASM", "default"), ("DALLASM", "sqp-qn"), ("YORKNET", "default"),
             ("YORKNET", "sqp-qn")]
PILOT_IDX = list(range(19, 28)) + list(range(28, 33)) + list(range(50, 63))     # 1-based, pilot_cells.tsv order
FEAS_TOL = 1e-6
rr._register(os.path.join(G, "BINARIES.txt"))
SPEC = i19_cells.load_spec()
PILOT = list(i19_cells.pilot62())
TU2 = rr.read_cells(TU2_CELLS)
_cache = {}


def ens_rows(arm, corpora):
    key = (arm, tuple(corpora))
    if key not in _cache:
        m = 2 if corpora == ["NLP-46"] else 5
        _cache[key] = ens.load_ensemble(STORE, arm, corpora, m, "x0")
    return _cache[key]


def flat_rows(arm, corpus, cells):
    out = []
    for s, k in ens_members.members(5, "x0"):
        out.append(rr.pilot_member_rows_nr(SPEC, STORE, corpus, ens_members.arm_name(arm, k, s), cells))
    return out


def _pm_nr(spec, store, corpus, member, cells):
    """Like the pinned `pilot_member_rows`, but a KILL row is returned as None (not reached) instead of a STOP."""
    path = os.path.join(store, corpus, member, "pilot_rows.csv" if corpus == "PILOT-62" else "rows.csv")
    rows = rr.read_pilot_rows(path)
    cfg = i19_cells.arm_config(spec, member)
    out = {}
    for problem, lab in cells:
        merged, _ = i19_cells.merge_pilot_label(spec, lab, cfg)
        r = rows.get((problem, merged))
        if r is None:
            raise SystemExit("STOP: %s: no row for %s / %s" % (member, problem, lab))
        out[(problem, lab)] = None if r.get("rc") == "KILL" else r
    return out


rr.pilot_member_rows_nr = _pm_nr


def num(v):
    try:
        return int(float(v))
    except (TypeError, ValueError):
        return None


def view_flat(r):
    if r is None:
        return None
    return {"status": r["status"], "la": num(r["factorizations"]), "majors": num(r.get("major_iters")), "entries": num(r.get("restoration_entries")),
            "cuts": num(r.get("restoration_budget_cuts")), "refus": num(r.get("restoration_no_accept_refusals")),
            "feas": r.get("restoration_refusal_feasibility"), "raw": r}


def view_ens(r):
    if not r["ended"]:
        return None
    c = lambda k: i19_rule.col(r, k)
    return {"status": r["status"], "la": r["la"], "majors": r["majors"], "entries": num(c("restoration_entries")),
            "cuts": num(c("restoration_budget_cuts")), "refus": num(c("restoration_no_accept_refusals")),
            "feas": c("restoration_refusal_feasibility"), "raw": r}


def nlp(arm, prob, base):
    e = ens_rows(arm, ["NLP-46"])
    cid = [c for c in e.ids if c[2] == prob and c[3] == base][0]
    return [view_ens(r) for r in e.recs(cid)]


def train(arm, corpus, prob, base):
    e = ens_rows(arm, ["TRAIN-238", "CAP-238-1", "CAP-238-01"])
    cid = [c for c in e.ids if c[0] == corpus and c[2] == prob and c[3] == base][0]
    return [view_ens(r) for r in e.recs(cid)]


def pilot(arm, i):
    cell = PILOT[i - 1]
    return [view_flat(d[cell]) for d in flat_rows(arm, "PILOT-62", [cell])]


def tu2(arm, problem, label):
    cell = (problem, label)
    return [view_flat(d[cell]) for d in flat_rows(arm, "TU2-48", [cell])]


def fmt(v):
    return "NR" if v is None else "%s/%s" % (v["status"], v["la"])


def solved(v):
    return v is not None and v["status"] in ("optimal", "acceptable")


def out(s=""):
    print(s)


def section_cells():
    out("## 3e-1 the 33 confounded cells: status/factorizations per member (NR = not reached, never a number)")
    for arm in ARMS:
        out("ARM %s" % arm)
        for prob, base in NLP_CELLS:
            out("  NLP-46 %-8s %-7s %s" % (prob, base, "  ".join("m%d %s" % (j, fmt(v)) for j, v in enumerate(nlp(arm, prob, base)))))
        for i in PILOT_IDX:
            out("  PILOT-%03d %-8s %s" % (i, PILOT[i - 1][0], "  ".join("m%d %s" % (j, fmt(v)) for j, v in enumerate(pilot(arm, i)))))
    out("## restoration counters of the P arms on the NLP-46 cells (entries/cuts/no_accept_refusals), per member")
    for arm in ARMS[2:]:
        for prob, base in NLP_CELLS:
            out("  %-10s %-8s %-7s %s" % (arm, prob, base, "  ".join(
                "m%d %s" % (j, "NR" if v is None else "%s/%s/%s" % (v["entries"], v["cuts"], v["refus"])) for j, v in enumerate(nlp(arm, prob, base)))))


def hit(b):
    return "HIT" if b else "MISS"


def section_predictions():
    out("## 3e-2 predictions scored (declaration 3e scoring text; member 0 unless stated)")
    r0 = lambda lst: lst[0]
    # 1, 2
    for idx, tag in ((30, "PILOT 030 (DALLASM sqp-qn+kTier)"), (22, "PILOT 022 (BRITGAS kTier+kAnyAccepted)")):
        a, b = r0(pilot("F+B1", idx)), r0(pilot("H0", idx))
        ok = a is not None and b is not None and a["status"] == "stalled" and a["la"] < b["la"]
        out("P%s F+B1: %s  (F+B1 m0 %s; R m0 %s)  [scored: status stalled AND factorizations below R's m0]" % (idx, hit(ok) if a and b else "NOT-SCOREABLE", fmt(a), fmt(b)))
    # 3
    a, b = r0(pilot("F+B1", 25)), r0(pilot("F", 25))
    ok = a is not None and b is not None and a["status"] == b["status"] and a["la"] == b["la"]
    out("PILOT 025 F+B1 inert: %s  (F+B1 m0 %s; F m0 %s)  [scored: status and factorizations equal to F's]" % (hit(ok) if a and b else "NOT-SCOREABLE", fmt(a), fmt(b)))
    a, b = r0(tu2("F+B1", "BRITGAS", "default")), r0(tu2("F", "BRITGAS", "default"))
    ok = a is not None and b is not None and all(a["raw"][k] == b["raw"][k] for k in a["raw"] if k not in ("label",))
    out("TU-2 A0 BRITGAS default F+B1 inert: %s  (F+B1 m0 %s; F m0 %s)  [scored: every row column but the label equal to F's m0]" % (hit(ok) if a and b else "NOT-SCOREABLE", fmt(a), fmt(b)))
    # 4
    for arm in ("F+B1+B2", "F2+B1+B2", "F2'+B1+B2"):
        for where, rows in (("TU-2 A0 BRITGAS default", tu2(arm, "BRITGAS", "default")), ("NLP-46 BRITGAS default", nlp(arm, "BRITGAS", "default"))):
            per = []
            for j, v in enumerate(rows):
                if v is None:
                    per.append("m%d NR" % j)
                    continue
                ok = v["cuts"] == 1 and v["status"] == "stalled" and v["majors"] is not None and v["majors"] <= 2 and 25000 <= v["la"] <= 30000
                per.append("m%d %s (%s cuts=%s majors=%s)" % (j, hit(ok), fmt(v), v["cuts"], v["majors"]))
            reached = [v for v in rows if v is not None]
            allhit = reached and all(v["cuts"] == 1 and v["status"] == "stalled" and v["majors"] is not None and v["majors"] <= 2 and 25000 <= v["la"] <= 30000 for v in reached)
            out("B2-first-entry %s %s: %s  | %s  [scored literally: cuts=1, stalled, majors<=2, 25000<=factorizations<=30000, in EVERY reached member; the stop reason restoration_work_limit is not a row column]" % (
                arm, where, hit(allhit) if reached else "NOT-SCOREABLE", "; ".join(per)))
    # 5
    a, b = r0(pilot("F2", 25)), r0(pilot("H0", 25))
    ok = a is not None and b is not None and not solved(a) and a["la"] > b["la"]
    out("PILOT 025 F2 long unsolved run: %s  (F2 m0 %s; R m0 %s)  [scored: not optimal/acceptable AND factorizations above R's m0]" % (hit(ok) if a and b else "NOT-SCOREABLE", fmt(a), fmt(b)))
    # 6
    rrows = nlp("H0", "BRITGAS", "default")
    lost = [j for j, v in enumerate(rrows) if v is not None and not solved(v)]
    out("NLP-46 BRITGAS default F+B1+B2, 'the members R loses by a restoration crawl': R's members %s; members R LOST (reached and not solved): %s; NOT-REACHED members: %s -> %s" % (
        [fmt(v) for v in rrows], lost, [j for j, v in enumerate(rrows) if v is None], "NOT-SCOREABLE (R loses no reached member; the only failing member is not reached)" if not lost else "scored below"))
    # 7
    a, b = r0(train("F+B1", "TRAIN-238", "MSS1", "default")), r0(train("H0", "TRAIN-238", "MSS1", "default"))
    ent_r = [v["entries"] for v in train("H0", "TRAIN-238", "MSS1", "default") if v]
    ok = a is not None and b is not None and a["entries"] is not None and a["entries"] <= 2 and not solved(a) and a["la"] < b["la"]
    out("TRAIN MSS1 default F+B1: %s  (F+B1 m0 %s entries=%s; R m0 %s; R entries per member %s)  [scored: entries<=2, not solved, factorizations below R's m0]" % (hit(ok) if a and b else "NOT-SCOREABLE", fmt(a), a and a["entries"], fmt(b), ent_r))
    # 8
    for corpus, base, prob in (("TRAIN-238", "default", "DEMBO7"), ("TRAIN-238", "sqp-qn", "DEMBO7"), ("CAP-238-01", "default", "DEMBO7"),
                               ("CAP-238-01", "sqp-qn", "DEMBO7"), ("TRAIN-238", "sqp-qn", "CRESC50"), ("CAP-238-01", "sqp-qn", "CRESC50")):
        rb, ra = train("H0", corpus, prob, base), train("F+B1+B2", corpus, prob, base)
        rs = [j for j, v in enumerate(rb) if v is not None and v["status"] == "optimal"]
        ok = all(ra[j] is not None and ra[j]["status"] == "optimal" for j in rs)
        out("gains kept %s %s %s F+B1+B2: %s  (members R solves strictly: %s; arm status there: %s)  [scored: every member R solves strictly stays optimal]" % (
            corpus, base, prob, hit(ok) if rs else "NOT-SCOREABLE (R solves none)", rs, [fmt(ra[j]) for j in rs]))


def section_h():
    out("## 3e-3 h at every B1 refusal (restoration_no_accept_refusals >= 1): restoration_refusal_feasibility; * = above feasibility_tol %g" % FEAS_TOL)
    for arm in B1_ARMS:
        n = 0
        for label, corpora, kind in (("T+CAP", ["TRAIN-238", "CAP-238-1", "CAP-238-01"], "ens"), ("NLP-46", ["NLP-46"], "ens")):
            e = ens_rows(arm, corpora)
            for c in e.ids:
                for j, r in enumerate(e.recs(c)):
                    v = view_ens(r)
                    if v and v["refus"] and v["refus"] >= 1:
                        n += 1
                        f = num(None) if v["feas"] in (None, "", "null") else float(v["feas"])
                        out("  %-10s %-10s m%d %s/%s/%s status=%s refusals=%s h=%s%s" % (arm, label, j, c[0], c[2], c[3], v["status"], v["refus"], v["feas"], "  *" if f is not None and f > FEAS_TOL else ""))
        for j, d in enumerate(flat_rows(arm, "TU2-48", TU2)):
            for cell, r in d.items():
                v = view_flat(r)
                if v and v["refus"] and v["refus"] >= 1:
                    n += 1
                    f = float(v["feas"]) if v["feas"] not in (None, "", "null") else None
                    out("  %-10s TU2-48 m%d %s/%s status=%s refusals=%s h=%s%s" % (arm, j, cell[0], cell[1][:60], v["status"], v["refus"], v["feas"], "  *" if f is not None and f > FEAS_TOL else ""))
        out("  %s: %d refused rows listed (PILOT-62 rows carry no counters: not evaluable)" % (arm, n))


if __name__ == "__main__":
    section_cells()
    section_predictions()
    section_h()
