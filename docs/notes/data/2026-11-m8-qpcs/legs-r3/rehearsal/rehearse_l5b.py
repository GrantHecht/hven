#!/usr/bin/env python3
"""rehearse_l5b.py <work dir> -- rehearsal of legs-r3/qpcs_l5b_report.py (INTERPRETATIONS-r4 reading 21), written to stdout.

Fixture: the committed L5 RD8 store (gate-r3/L5/store-l5/NLP-46/RD8, real serial rows, 28 cells) is copied as arm RD8, and a B8 arm is
DERIVED from it (headers re-pinned to the BINARIES B8 line, witness.* columns dropped from counters, the qp.stationarity_witness_reading
line dropped from the options dumps, options_digest set to the OPTIONS-DIGESTS B8 entry).  generated.utc is set to the rehearsal time, so
R-PROV is satisfied against a rehearsal-only INSTRUMENTS file whose L5b lines carry the working-tree blobs and an existing commit.  These
are rehearsal rows, never leg rows.  Each case copies the pristine fixture, plants one change, runs the reader, and checks rc / token /
flag expectations."""
import csv
import datetime
import io
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LEGS = os.path.dirname(HERE)
DATA = os.path.dirname(LEGS)
ROOT = subprocess.check_output(["git", "-C", HERE, "rev-parse", "--show-toplevel"], text=True).strip()
READER = os.path.join(LEGS, "qpcs_l5b_report.py")
CORE = os.path.join(LEGS, "r3core.py")
SRC = os.path.join(DATA, "gate-r3", "L5", "store-l5", "NLP-46", "RD8")
CELLS = os.path.join(DATA, "gate-r3", "L5", "L5-cells.txt")
BENCH = os.environ.get("BENCH", "/home/ghecht/Projects/hven-bench-qpcs")
STAGE_COMMIT = sys.argv[2] if len(sys.argv) > 2 else "bd5e63645"
work = os.path.abspath(sys.argv[1])
rel = lambda p: os.path.relpath(p, ROOT)
blob = lambda p: subprocess.check_output(["git", "-C", ROOT, "hash-object", p], text=True).strip()


def binaries():
    out = {}
    for ln in open(os.path.join(DATA, "runner-r3", "BINARIES.txt")):
        t = ln.split()
        if t and t[0] == "declare":
            out[t[1]] = dict(x.split("=", 1) for x in t[2:] if "=" in x and not x.startswith("'"))
    return out


def digests():
    d = {}
    for ln in open(os.path.join(DATA, "runner-r3", "OPTIONS-DIGESTS.txt")):
        t = ln.split()
        if len(t) >= 4:
            d[(t[0], t[1], " ".join(t[2:-1]))] = t[-1]
    return d


def split_csv(path):
    lines = open(path, newline="").read().splitlines()
    hdr = [l for l in lines if l.startswith("#")]
    body = [l for l in lines if not l.startswith("#")]
    rows = list(csv.reader(body))
    return hdr, rows[0], rows[1:]


def write_csv(path, hdr, cols, rows):
    s = io.StringIO()
    w = csv.writer(s, lineterminator="\n")
    w.writerow(cols)
    w.writerows(rows)
    open(path, "w", newline="").write("\n".join(hdr) + "\n" + s.getvalue())


def set_hdr(hdr, key, val):
    return [("# %s: %s" % (key, val)) if re.match(r"#\s*%s:" % re.escape(key), h) else h for h in hdr]


def build_pristine(dst):
    B, DG = binaries(), digests()
    now = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    os.makedirs(os.path.join(dst, "NLP-46"))
    shutil.copy(os.path.join(os.path.dirname(SRC), "tier-assignment.csv"), os.path.join(dst, "NLP-46"))
    shutil.copytree(SRC, os.path.join(dst, "NLP-46", "RD8"))
    shutil.copytree(SRC, os.path.join(dst, "NLP-46", "B8"))
    for arm in ("RD8", "B8"):
        for dp, _, fn in os.walk(os.path.join(dst, "NLP-46", arm)):
            for f in fn:
                p = os.path.join(dp, f)
                if f.endswith(".csv"):
                    hdr, cols, rows = split_csv(p)
                    hdr = set_hdr(hdr, "generated.utc", now)
                    if arm == "B8":
                        hdr = set_hdr(hdr, "hven.pin.sha", B["B8"]["hven_sha"])
                        hdr = set_hdr(hdr, "lane.binary.sha256", "hven-sqp=" + B["B8"]["lane_sha256"])
                        if f.startswith("counters"):
                            keep = [i for i, c in enumerate(cols) if not c.startswith("witness.")]
                            cols = [cols[i] for i in keep]
                            rows = [[r[i] for i in keep] for r in rows]
                        else:
                            ci = {c: i for i, c in enumerate(cols)}
                            for r in rows:
                                r[ci["options_digest"]] = DG[("B8", r[ci["options_label"]], r[ci["set_version"]])]
                    write_csv(p, hdr, cols, rows)
                elif arm == "B8" and dp.endswith("options"):
                    txt = [l for l in open(p).read().splitlines() if not l.startswith("qp.stationarity_witness_reading")]
                    open(p, "w").write("\n".join(txt) + "\n")


def sub_files(paths, pat, rep):
    for p in list(paths):
        txt = open(p).read()
        new = re.sub(pat, rep, txt)
        if new == txt:
            raise SystemExit("rehearsal: pattern %r not found in %s" % (pat, p))
        open(p, "w").write(new)


def rows_of(root, arm, kind):
    for dp, _, fn in sorted(os.walk(os.path.join(root, "NLP-46", arm))):
        f = "results.csv" if kind == "results" else "counters-hven-sqp.csv"
        if f in fn:
            yield os.path.join(dp, f)


def mutate(root, arm, kind, cell, col, fn):
    for p in rows_of(root, arm, kind):
        hdr, cols, rows = split_csv(p)
        ci = {c: i for i, c in enumerate(cols)}
        hit = False
        for r in rows:
            if r[ci["cell_id"]] == cell:
                r[ci[col]] = fn(r[ci[col]])
                hit = True
        if hit:
            write_csv(p, hdr, cols, rows)
            return
    raise SystemExit("rehearsal: cell %s not found in %s %s" % (cell, arm, kind))


def drop_row(root, arm, cell):
    for kind in ("results", "counters"):
        for p in rows_of(root, arm, kind):
            hdr, cols, rows = split_csv(p)
            write_csv(p, hdr, cols, [r for r in rows if r[0] != cell])


C1 = "cutest/ACOPP118/hven-sqp/default"
C2 = "cutest/STEENBRB/hven-sqp/sqp-qn"


def nudge_last_digit(v):
    m = re.match(r"^(.*?)(\d)(e[-+]?\d+)?$", v)
    d = (int(m.group(2)) + 1) % 10
    return m.group(1) + str(d) + (m.group(3) or "")


CASES = [
    # name, arms, mutation, expected rc, expected token or None, expect flags (set of cells) or None
    ("pristine-control", ["B8", "RD8"], None, 0, None, set()),
    ("planted-side-counter-diff", ["B8", "RD8"], lambda r: mutate(r, "RD8", "counters", C1, "qp_minor_iters", lambda v: str(int(v) + 1)), 1, "DIFF", None),
    ("planted-results-counter-diff", ["B8", "RD8"], lambda r: mutate(r, "B8", "results", C2, "iterations", lambda v: str(int(v) + 1)), 1, "DIFF", None),
    ("planted-status-diff", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C1, "status", lambda v: "max_iter"), 1, "DIFF", None),
    ("planted-measure-beyond-gate", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C1, "objective", lambda v: repr(float(v) * (1 + 1e-4))), 1, "DIFF", None),
    ("planted-measure-within-gate", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C1, "objective", nudge_last_digit), 0, "GATE", set()),
    ("planted-witness-nonzero-RD8", ["B8", "RD8"], lambda r: mutate(r, "RD8", "counters", C1, "witness.witness_factorizations", lambda v: "1"), 1, "WITNESS-OFF", None),
    ("planted-dnf-wall-one-arm", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C2, "outcome", lambda v: "dnf_wall"), 1, "DIFF", None),
    ("planted-ratio-1.06-flagged", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C1, "wall_s", lambda v: repr(float(v) * 1.06)), 0, "FLAG", {C1}),
    ("planted-ratio-0.94-flagged", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C2, "wall_s", lambda v: repr(float(v) * 0.94)), 0, "FLAG", {C2}),
    ("planted-ratio-1.049-not-flagged", ["B8", "RD8"], lambda r: mutate(r, "RD8", "results", C1, "wall_s", lambda v: repr(float(v) * 1.049)), 0, None, set()),
    ("planted-missing-cell-RD8", ["B8", "RD8"], lambda r: drop_row(r, "RD8", C1), 2, "R-COUNT", None),
    ("arm-pair-RD8-RD8ON-refused", ["RD8", "RD8ON"], None, 2, "R-NAMES", None),
    ("arm-pair-reversed-refused", ["RD8", "B8"], None, 2, "R-NAMES", None),
    ("planted-B8-pin-sha", ["B8", "RD8"], lambda r: sub_files(rows_of(r, "B8", "results"), binaries()["B8"]["hven_sha"], "0" * 40), 2, "R-PIN", None),
    ("planted-runmode-corun", ["B8", "RD8"], lambda r: sub_files(rows_of(r, "B8", "results"), "# run.mode: serial", "# run.mode: co-run"), 2, "RUNMODE", None),
    ("planted-utc-before-stage2", ["B8", "RD8"], lambda r: sub_files(rows_of(r, "RD8", "results"), r"# generated.utc: .*", "# generated.utc: 2020-01-01T00:00:00Z"), 2, "R-PROV", None),
    ("planted-B8-digest", ["B8", "RD8"], lambda r: mutate(r, "B8", "results", C1, "options_digest", lambda v: "f" * 64), 2, "R-MODE", None),
]


def main():
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)
    pristine = os.path.join(work, "pristine")
    build_pristine(pristine)
    instr = os.path.join(work, "INSTRUMENTS-rehearsal.txt")
    with open(instr, "w") as h:
        for p in (READER, CORE):
            h.write("L5b %s %s %s %s\n" % (rel(p), blob(p), "docs/notes/data/2026-11-m8-qpcs/legs-r3/rehearsal-L5b.txt", STAGE_COMMIT))
    head = subprocess.check_output(["git", "-C", ROOT, "rev-parse", "HEAD"], text=True).strip()
    print("# rehearsal evidence L5b -- INTERPRETATIONS-r4 reading 21 (settler ruling C755 item 2)")
    print("# provenance: python %s, host %s, utc %s, qpcs-m8 HEAD %s" % (sys.version.split()[0], os.uname().nodename,
          datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), head))
    print("# instrument: %s blob=%s" % (rel(READER), blob(READER)))
    print("# instrument: %s blob=%s" % (rel(CORE), blob(CORE)))
    print("# driver: %s blob=%s" % (rel(os.path.abspath(__file__)), blob(os.path.abspath(__file__))))
    print("# inputs: the committed L5 RD8 store (real serial rows) as RD8 and a B8 arm DERIVED from it (rehearsal rows, never leg rows);")
    print("#         cell list %s; rehearsal INSTRUMENTS stage-2 commit %s" % (rel(CELLS), STAGE_COMMIT))
    fails = 0
    for name, arms, mut, erc, etok, eflags in CASES:
        root = os.path.join(work, "case-" + name)
        shutil.copytree(pristine, root)
        if mut:
            mut(root)
        fo = os.path.join(work, name + ".flags")
        p = subprocess.run([sys.executable, READER, "--leg", "L5b", "--store", root, "--cells", CELLS, "--bench", BENCH,
                            "--instruments", instr, "--flags-out", fo] + arms, capture_output=True, text=True)
        out = p.stdout + p.stderr
        toks = sorted({ln.split()[0] for ln in out.splitlines() if ln.split() and ln.split()[0] in
                       ("DIFF", "GATE", "FLAG", "WITNESS-OFF", "R-COUNT", "R-NAMES", "R-PIN", "R-PROV", "R-MODE", "RUNMODE", "R-ERR", "R-SCHEMA", "R-SELF")})
        flags = {ln.split()[1] for ln in out.splitlines() if ln.startswith("FLAG ")}
        ok = p.returncode == erc and (etok is None or etok in toks) and (eflags is None or flags == eflags)
        if eflags is not None and erc == 0:
            filed = {l.split()[1] for l in open(fo) if l.startswith("NLP-46 ")} if os.path.exists(fo) else None
            ok = ok and filed == eflags
        if name == "pristine-control":
            ok = ok and "IDENTITY NLP-46 B8 vs RD8: cells=28 byte-identical=28 gate-only=0 differences=0" in out
        fails += not ok
        print("CASE %s expected=%d/%s/flags=%s observed=%d tokens=%s flags=%s verdict=%s" % (
            name, erc, etok or "-", sorted(eflags) if eflags is not None else "-", p.returncode, ",".join(toks) or "-", sorted(flags), "PASS" if ok else "FAIL"))
        if not ok:
            print("".join("  | " + l + "\n" for l in out.splitlines()[-25:]), end="")
    print("RESULT rehearse_l5b cases=%d fail=%d" % (len(CASES), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
