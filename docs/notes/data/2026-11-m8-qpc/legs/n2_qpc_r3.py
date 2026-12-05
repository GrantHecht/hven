#!/usr/bin/env python3
"""QPC leg N2 under DECLARATION-QPC-r3 (legs/n2_qpc.py stays frozen as the r2 comparer).

  python3 n2_qpc_r3.py <hven-bench checkout> <qpc store> <BINARIES.txt> <arm> [corpora, default TRAIN-238,CAP-238-1,CAP-238-01,NLP-46]

Per cell, H0 (census rows copied into the store) against the arm's member-0 rows, in this order:
  1. a cell on one side only, or an incomplete corpus, or an empty/missing arm table  -> DIFF (empty arm table: rc 2, fail closed)
  2. BOTH sides dnf_wall:
       no counters row on either side -> NOT-REACHED (harness A10: tu/i19_run.py load_arm_data): outcome and status are compared,
         listed on a NOT-REACHED line, never a DIFF, never zero-filled;
       a counters row on one side only -> DIFF.
  3. ONE side dnf_wall, the other reached (either direction) -> WALL CANDIDATE, but only with the corroboration of
       DECLARATION-QPC-r3 (b): on the walled side the harness's co-run row for the cell is superseded, flagged_for_solo in its
       header, outcome dnf_wall, AND a non-superseded exclusive-tier row with outcome dnf_wall.  Without it: DIFF.
  4. otherwise the r2 rule: arm side row lacking the QPC counters -> DIFF; either QPC counter > 0 -> DECLARED MOVER (listed with
       counters); else the harness's compare_arm_rows (counters and statuses exact, measure columns near-ulp, wall_s and
       options_digest excepted, arm-only side columns must be the two QPC counters).
rc 0 iff no DIFF; 1 otherwise; 2 on usage or an empty/missing arm store.  Summary line:
  N2r3 <arm>: <n> cells compared, <m> declared movers, <w> wall candidates, <k> not-reached, <d> differences
"""
import os
import sys

NEW = ("converged_refinement_arms", "certificate_gate_refusals")
WALL = "dnf_wall"


def _read_results(tu2rule, path):
    return tu2rule.read_results(path) if os.path.exists(path) else []


def wall_evidence(tu2rule, store, corpus, arm, cid):
    """(ok, text): the r3 (b) corroboration for a dnf_wall cell of `arm` in `store`, read raw from the leg directories
    (superseded rows included -- they are exactly what is looked for)."""
    base = os.path.join(store, corpus, arm)
    corun_ok = excl_ok = False
    for dirpath, _, files in sorted(os.walk(base)):
        if "results.csv" not in files:
            continue
        rows = {r["cell_id"]: r for r in _read_results(tu2rule, os.path.join(dirpath, "results.csv"))}
        if cid not in rows or rows[cid].get("outcome") != WALL:
            continue
        sup = set()
        if "superseded.txt" in files:
            sup = {ln.strip() for ln in open(os.path.join(dirpath, "superseded.txt")) if ln.strip()}
        tier = os.path.basename(dirpath).split("-")[0]
        with open(os.path.join(dirpath, "results.csv")) as handle:
            flagged = set()
            for ln in handle:
                if ln.startswith("# run.corun.flagged_for_solo:"):
                    flagged = {x.strip() for x in ln.split(":", 1)[1].split(",")}
        if tier == "corun" and cid in sup and cid in flagged:
            corun_ok = True
        if tier == "exclusive" and cid not in sup:
            excl_ok = True
    return corun_ok and excl_ok, "corun superseded+flagged=%s exclusive dnf_wall=%s" % (corun_ok, excl_ok)


def classify(corpus, cid, a, b, arm, allowed, compare, evidence):
    """-> (kind, payload): kind in NOT-REACHED / WALL / MOVER / DIFFS / OK.  a, b = (row, side) of H0 and the arm.
    compare(cid) is the harness comparison for one cell; evidence(side_name, cid) -> (ok, text)."""
    (ra, sa), (rb, sb) = a, b
    wa, wb = ra.get("outcome") == WALL, rb.get("outcome") == WALL
    if wa and wb:
        if sa is None and sb is None:
            bad = [c for c in ("outcome", "status") if ra.get(c) != rb.get(c)]
            if bad:
                return "DIFFS", [(corpus, cid, "NOT-REACHED pair disagrees on %s: H0=%s arm=%s" % (c, ra.get(c), rb.get(c))) for c in bad]
            return "NOT-REACHED", (corpus, cid)
        if (sa is None) != (sb is None):
            return "DIFFS", [(corpus, cid, "both dnf_wall but a counters row on one side only (H0 %s, %s %s)" % (
                "absent" if sa is None else "present", arm, "absent" if sb is None else "present"))]
    elif wa or wb:
        who, name = ("H0", "H0") if wa else ("arm", arm)
        ok, text = evidence(name, cid)
        other = rb if wa else ra
        if not ok:
            return "DIFFS", [(corpus, cid, "%s dnf_wall, other side reached (%s), r3 (b) corroboration absent: %s" % (who, other.get("outcome"), text))]
        return "WALL", (corpus, cid, "H0=%s %s=%s" % (ra.get("outcome"), arm, rb.get("outcome")), text,
                        {c: (sb or {}).get(c) for c in NEW} if not wb else None)
    sb = sb or {}
    got = {c: sb.get(c) for c in NEW}
    if any(v is None or str(v).strip() == "" for v in got.values()):  # a blank cell is a missing counter, never 0
        return "DIFFS", [(corpus, cid, "arm side row lacks the QPC counters %s" % got)]
    if any(int(float(v)) != 0 for v in got.values()):
        return "MOVER", (corpus, cid, ra.get("status"), rb.get("status"), got)
    return "COMPARE", None


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    bench, store, binaries, arm = os.path.realpath(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
    corpora = (sys.argv[5] if len(sys.argv) > 5 else "TRAIN-238,CAP-238-1,CAP-238-01,NLP-46").split(",")
    sys.path.insert(0, os.path.join(bench, "tu"))
    import i19_cells
    import i19_run
    import rule  # noqa: F401  (tu/rule.py is the module the harness imports as tu2rule)
    tu2rule = i19_run.tu2rule
    if not os.path.isdir(os.path.join(store, corpora[0], arm)) and not any(os.path.isdir(os.path.join(store, c, arm)) for c in corpora):
        print("N2r3 %s: FAIL CLOSED -- no arm directory under %s for any of %s" % (arm, store, corpora))
        return 2
    spec = i19_run.load_spec()
    i19_cells.register_binary_arms(spec, i19_cells.read_declared_binaries(binaries))
    allowed = set(spec["neutrality"]["N2"]["differ_columns_allowed"])
    diffs, movers, walls, notr, n = [], [], [], [], 0
    for corpus in corpora:
        a, b = i19_run.cell_table(store, corpus, "H0"), i19_run.cell_table(store, corpus, arm)
        if not b:
            print("N2r3 %s: FAIL CLOSED -- empty arm table on %s" % (arm, corpus))
            return 2
        want = len(i19_cells.cells_of(spec, corpus))
        for side, t in (("H0", a), (arm, b)):
            if len(t) != want:
                diffs.append((corpus, "-", "corpus incomplete on %s: %d of %d" % (side, len(t), want)))
        for cid in sorted(set(a) | set(b)):
            if cid not in a or cid not in b:
                diffs.append((corpus, cid, "present on one side only"))
                continue
            n += 1
            ev = lambda name, c, corpus=corpus: wall_evidence(tu2rule, store, corpus, name, c)
            kind, p = classify(corpus, cid, a[cid], b[cid], arm, allowed, None, ev)
            if kind == "NOT-REACHED":
                notr.append(p)
            elif kind == "WALL":
                walls.append(p)
            elif kind == "MOVER":
                movers.append(p)
            elif kind == "DIFFS":
                diffs += p
            else:
                d, _, _, und = i19_run.compare_arm_rows({cid: a[cid]}, {cid: b[cid]}, allowed, list(NEW), "H0", arm)
                diffs += [(corpus,) + t for t in d]
                diffs += [(corpus, cid, "undeclared arm-only column %s" % u) for u in und]
    for m in movers:
        print("MOVER %s %s status H0=%s %s=%s %s" % (m[0], m[1], m[2], arm, m[3], m[4]))
    for w in walls:
        print("WALL-CANDIDATE %s %s %s [%s] arm-reached-side counters=%s" % w)
    print("NOT-REACHED (both dnf_wall, no counters row either side): %d cells" % len(notr))
    for c in notr:
        print("NOT-REACHED %s %s" % c)
    for d in diffs:
        print("DIFF", d)
    print("N2r3 %s: %d cells compared, %d declared movers, %d wall candidates, %d not-reached, %d differences"
          % (arm, n, len(movers), len(walls), len(notr), len(diffs)))
    return 1 if diffs else 0


if __name__ == "__main__":
    sys.exit(main())
