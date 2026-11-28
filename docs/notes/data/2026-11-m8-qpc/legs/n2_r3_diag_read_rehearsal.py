#!/usr/bin/env python3
"""Rehearsal of legs/n2_r3_diag_read.py on one-row diagnostic dirs cut from the DEV store (read-only; copies under <scratch>).
  python3 n2_r3_diag_read_rehearsal.py <hven-bench> <dev store> <BINARIES.txt> <scratch>"""
import csv, os, shutil, subprocess, sys

Y = "cutest/YORKNET/hven-sqp/sqp-qn"
HERE = os.path.dirname(os.path.abspath(__file__))


def leg(dev, arm, tier):
    b = os.path.join(dev, "NLP-46", arm, "sqp-qn", "nlp")
    return os.path.join(b, [d for d in sorted(os.listdir(b)) if d.startswith(tier + "-") and not d.endswith(".json")][0])


def cut(src, dst, row_fn=None, side_fn=None):
    shutil.rmtree(dst, ignore_errors=True)
    os.makedirs(dst)
    for f, fn in (("results.csv", row_fn), ("counters-hven-sqp.csv", side_fn)):
        p = os.path.join(src, f)
        if not os.path.exists(p):
            continue
        lines = open(p).read().splitlines(True)
        com = [l for l in lines if l.startswith("#")]
        rows = [r for r in csv.DictReader([l for l in lines if not l.startswith("#")]) if r["cell_id"] == Y]
        if f == "counters-hven-sqp.csv" and not rows:
            continue
        cols = list(csv.DictReader([l for l in lines if not l.startswith("#")]).fieldnames)
        rows = [fn(r) if fn else r for r in rows]
        with open(os.path.join(dst, f), "w", newline="") as h:
            h.writelines(com)
            w = csv.DictWriter(h, cols, lineterminator="\n")
            w.writeheader()
            w.writerows(rows)


def main():
    bench, dev, bins, scratch = sys.argv[1:5]
    ok = []

    def case(name, d, arm, want_rc, want):
        p = subprocess.run([sys.executable, os.path.join(HERE, "n2_r3_diag_read.py"), bench, dev, bins, d, arm], capture_output=True, text=True)
        out = p.stdout + p.stderr
        good = p.returncode == want_rc and want in out
        ok.append(good)
        print("%s  %-58s rc=%d want %d  [%s]" % ("PASS" if good else "FAIL", name, p.returncode, want_rc, want))
        if not good:
            print(out)

    cut(leg(dev, "QPC", "exclusive"), scratch + "/walled")
    case("still dnf_wall at 1200 s", scratch + "/walled", "QPC", 0, "MOVER-COUNTERS-UNOBSERVABLE")
    src = leg(dev, "QPC-C1", "corun")  # C1 reached YORKNET in the co-run tier
    cut(src, scratch + "/ident", row_fn=lambda r: dict(r, budget_wall_s="1200"))
    case("reached, counters 0 0, agrees with H0 (cap 1200)", scratch + "/ident", "QPC-C1", 0, "IDENTICAL")
    cut(src, scratch + "/mover", row_fn=lambda r: dict(r, budget_wall_s="1200"), side_fn=lambda r: dict(r, certificate_gate_refusals="2"))
    case("reached, a counter > 0", scratch + "/mover", "QPC-C1", 0, "MOVER {")
    cut(src, scratch + "/stop", row_fn=lambda r: dict(r, budget_wall_s="1200", iterations="2"))
    case("reached, counters 0 0, differs from H0", scratch + "/stop", "QPC-C1", 1, "VERDICT QPC-C1 %s STOP" % Y)
    cut(src, scratch + "/nocnt", row_fn=lambda r: dict(r, budget_wall_s="1200"), side_fn=lambda r: {k: v for k, v in r.items() if k != "certificate_gate_refusals"})
    case("reached row lacking a QPC counter", scratch + "/nocnt", "QPC-C1", 2, "FAIL-CLOSED")
    shutil.rmtree(scratch + "/empty", ignore_errors=True); os.makedirs(scratch + "/empty")
    case("empty diagnostic dir", scratch + "/empty", "QPC", 2, "FAIL-CLOSED")
    print("DIAG-READER REHEARSAL: %d/%d PASS" % (sum(ok), len(ok)))
    return 0 if all(ok) else 1


if __name__ == "__main__":
    sys.exit(main())
