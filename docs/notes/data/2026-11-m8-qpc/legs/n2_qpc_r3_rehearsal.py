#!/usr/bin/env python3
"""Rehearsal of legs/n2_qpc_r3.py on synthetic bad/edge rows (DECLARATION-QPC-r3 (d)).  Read-only on the DEV store: every case is a
COPY of its NLP-46 directories under <scratch>; the comparer is run on NLP-46 only.
  python3 n2_qpc_r3_rehearsal.py <hven-bench> <dev store> <BINARIES.txt> <scratch dir>
Each case: expected rc and a substring that must (or must not) appear.  Prints PASS/FAIL per case; rc 0 iff all PASS."""
import csv
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.join(HERE, "n2_qpc_r3.py")
Y = "cutest/YORKNET/hven-sqp/sqp-qn"
BB = "cutest/BIGBANK/hven-sqp/sqp-qn"
QPC1 = "converged_refinement_arms"


def fresh(dev, scratch, name, h0, arm_src):
    """store with H0 := dev/NLP-46/<h0>, <arm_src> kept under its own name; returns store path."""
    st = os.path.join(scratch, name)
    shutil.rmtree(st, ignore_errors=True)
    os.makedirs(os.path.join(st, "NLP-46"))
    shutil.copytree(os.path.join(dev, "NLP-46", h0), os.path.join(st, "NLP-46", "H0"))
    shutil.copytree(os.path.join(dev, "NLP-46", arm_src), os.path.join(st, "NLP-46", arm_src))
    return st


def leg(st, arm, tier):
    base = os.path.join(st, "NLP-46", arm, "sqp-qn", "nlp")
    return os.path.join(base, [d for d in sorted(os.listdir(base)) if d.startswith(tier + "-") and not d.endswith(".json")][0])


def edit_rows(path, fn):
    """rewrite a results.csv: fn(row) -> row on the data rows, comment lines kept."""
    lines = open(path).read().splitlines(True)
    com = [l for l in lines if l.startswith("#")]
    rows = list(csv.DictReader([l for l in lines if not l.startswith("#")]))
    cols = list(rows[0].keys())
    out = [fn(r) for r in rows]
    with open(path, "w", newline="") as h:
        h.writelines(com)
        w = csv.DictWriter(h, cols, lineterminator="\n")
        w.writeheader()
        w.writerows(out)


def edit_side(path, fn_rows, drop=()):
    lines = open(path).read().splitlines(True)
    com = [l for l in lines if l.startswith("#")]
    rows = list(csv.DictReader([l for l in lines if not l.startswith("#")]))
    cols = [c for c in rows[0].keys() if c not in drop]
    rows = fn_rows(rows)
    with open(path, "w", newline="") as h:
        h.writelines(com)
        w = csv.DictWriter(h, cols, lineterminator="\n", extrasaction="ignore")
        w.writeheader()
        w.writerows(rows)


def run(bench, st, bins, arm):
    p = subprocess.run([sys.executable, CMP, bench, st, bins, arm, "NLP-46"], capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def main():
    bench, dev, bins, scratch = sys.argv[1:5]
    os.makedirs(scratch, exist_ok=True)
    res = []

    def case(name, rc, out, want_rc, must=(), mustnot=()):
        ok = rc == want_rc and all(m in out for m in must) and not any(m in out for m in mustnot)
        res.append(ok)
        print("%s  %-58s rc=%d (want %d)" % ("PASS" if ok else "FAIL", name, rc, want_rc))
        if not ok:
            print("   output tail:", "\n   ".join(out.splitlines()[-6:]))

    # 1. both sides dnf_wall, no counters row either side (real rows: QPC-C1 vs H0 has 10 of them)
    st = fresh(dev, scratch, "c1", "H0", "QPC-C1")
    rc, out = run(bench, st, bins, "QPC-C1")
    case("both dnf_wall, no counters rows (real QPC-C1)", rc, out, 0, ["NOT-REACHED NLP-46 " + BB], ["DIFF"])
    # 1b. both dnf_wall, statuses/outcome disagree is covered by 3; here: a counters row appears on ONE side only
    ex = os.path.join(leg(st, "QPC-C1", "exclusive"), "counters-hven-sqp.csv")
    edit_side(ex, lambda rows: rows + [dict(rows[0], cell_id=BB)])
    rc, out = run(bench, st, bins, "QPC-C1")
    case("both dnf_wall, counters row on the arm side only", rc, out, 1, ["both dnf_wall but a counters row on one side only"])
    # 2. arm-only dnf_wall: corroborated (real QPC) and uncorroborated (superseded.txt removed / exclusive row removed)
    st = fresh(dev, scratch, "c2", "H0", "QPC")
    rc, out = run(bench, st, bins, "QPC")
    case("arm-only dnf_wall, corroborated (real QPC YORKNET)", rc, out, 0, ["WALL-CANDIDATE NLP-46 " + Y], ["DIFF"])
    os.remove(os.path.join(leg(st, "QPC", "corun"), "superseded.txt"))
    rc, out = run(bench, st, bins, "QPC")
    case("arm-only dnf_wall, co-run row not superseded", rc, out, 1, ["r3 (b) corroboration absent"], ["WALL-CANDIDATE"])
    # 3. H0-only dnf_wall: H0 := the real QPC rows (walled YORKNET with corroboration), arm := QPC-C1 (reached)
    st = fresh(dev, scratch, "c3", "QPC", "QPC-C1")
    rc, out = run(bench, st, bins, "QPC-C1")
    case("H0-only dnf_wall, corroborated", rc, out, 1, ["WALL-CANDIDATE NLP-46 " + Y, "H0=dnf_wall"])  # rc 1: H0:=QPC differs elsewhere by construction
    wc = [l for l in out.splitlines() if l.startswith("DIFF") and Y in l]
    res.append(not wc); print("%s  %-58s" % ("PASS" if not wc else "FAIL", "H0-only dnf_wall: YORKNET itself not a DIFF"))
    edit_rows(os.path.join(leg(st, "H0", "exclusive"), "results.csv"), lambda r: dict(r, outcome="dnf_wall") if r["cell_id"] == Y else r)
    os.remove(os.path.join(leg(st, "H0", "corun"), "superseded.txt"))
    rc, out = run(bench, st, bins, "QPC-C1")
    case("H0-only dnf_wall, co-run row not superseded", rc, out, 1, ["DIFF"] and ["H0 dnf_wall, other side reached", "r3 (b) corroboration absent"], ["WALL-CANDIDATE NLP-46 " + Y])
    # 4. counters row present but lacking the QPC columns (arm leg file written without the two columns)
    st = fresh(dev, scratch, "c4", "H0", "QPC")
    edit_side(os.path.join(leg(st, "QPC", "exclusive"), "counters-hven-sqp.csv"), lambda rows: rows, drop=("converged_refinement_arms", "certificate_gate_refusals"))
    rc, out = run(bench, st, bins, "QPC")
    case("counters rows lacking the QPC columns", rc, out, 1, ["arm side row lacks the QPC counters"])
    # 5. arm walled but the other side's row also has outcome differing (both dnf_wall, status disagrees)
    st = fresh(dev, scratch, "c5", "H0", "QPC-C1")
    edit_rows(os.path.join(leg(st, "QPC-C1", "exclusive"), "results.csv"), lambda r: dict(r, status="numerical_error") if r["cell_id"] == BB else r)
    rc, out = run(bench, st, bins, "QPC-C1")
    case("both dnf_wall, status disagrees", rc, out, 1, ["NOT-REACHED pair disagrees on status"])
    # 6. empty / missing arm store: fail closed, non-zero
    st = fresh(dev, scratch, "c6", "H0", "QPC-C1")
    shutil.rmtree(os.path.join(st, "NLP-46", "QPC-C1"))
    os.makedirs(os.path.join(st, "NLP-46", "QPC-C1"))
    rc, out = run(bench, st, bins, "QPC-C1")
    case("empty arm store", rc, out, 2, ["FAIL CLOSED"])
    rc, out = run(bench, st, bins, "QPC-NOSUCH")
    case("missing arm store", rc, out, 2, ["FAIL CLOSED"])
    # 7. a cell missing on the arm side
    st = fresh(dev, scratch, "c7", "H0", "QPC-C1")
    edit_rows(os.path.join(leg(st, "QPC-C1", "exclusive"), "results.csv"), lambda r: r)
    p = os.path.join(leg(st, "QPC-C1", "exclusive"), "results.csv")
    keep = [l for l in open(p) if not l.startswith("cutest/SAWPATH/")]
    open(p, "w").writelines(keep)
    rc, out = run(bench, st, bins, "QPC-C1")
    case("a cell missing on the arm side", rc, out, 1, ["present on one side only", "corpus incomplete"])
    print("REHEARSAL: %d/%d PASS" % (sum(res), len(res)))
    return 0 if all(res) else 1


if __name__ == "__main__":
    sys.exit(main())
