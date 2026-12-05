#!/usr/bin/env python3
"""Rehearsal of the G6 instruments (DECLARATION-QPD-EXEC M-4; DECLARATION-QPD I-18, D-13 columns G and X; settler ruling C768
task 4): legs/g6_run.sh (view), legs/g6_input_check.py, legs/stabe_r4.py.

    rehearse_g6.py <scratch-dir>        (pinned interpreter; PYTHONPATH = the kit export; HVB_DATA set)

Fixtures are SYNTHETIC and generated here (never evidence): a kit-format store holding leg G6's final parts for the 714
TRAIN/CAP cells of readings/stabe-cells.txt x 41 members (x101..x141; column headers from template-columns.txt, every value
synthetic: status optimal, zero counters), an I-25 G6 nlp5 co-run sub-run of the 205 tasks of tools/tasks_nlp5_x.tsv (.row
files built from the committed G-13 spike row legs/spike-g13/i19-at-i19/ACOPP30__default__H0.row, echo lines set per task),
and an I-21 re-run root.  The view is built by `g6_run.sh view` as a process; g6_input_check runs in-process through
run(..., kit_verify=False) (check (i), `hvb verify --leg G6`, needs real G6 rows: deferred), and as a process for R-SELF.
Cases (expected rc per D-13 column G / X): pos (+ power.py's own load_rows reads the view: 714 cells x 41); 9, 23(a), 37(a),
46(a) WALL-NORERUN; 37(b), 46(b) replacing solo record (rc 0, SUMMARY equal to pos); 37(c), 46(c) reproduced wall (rc 0,
DEVIATION, class F); 46(e), 46(f) VOID rc 1; 23(b) an NLP5 .row missing; 23(c) and 21 for G and X; the three VIEW faults (a
dropped row, a counter changed, an extra row) plus a view file edited outside the rows; spike rows required; R-SELF 14(i)(ii)
for each instrument (mirror trees); and guard-removal mutations (each guard removed: a different, wrong outcome).
Run 3 (settler ruling C786, the R-ERR fix): reached fixture rows carry work (iterations 5, eval_f 6; was every value 0, which
the frozen void rule DECL:654 now refuses); added cases c786-*: solver failures (outcome error, statuses stalled / diverging /
numerical_error / interrupted, work done) accepted as class F on the kit side and the .row side; zero-work non-wall rows rc 1
VOID; harness failures (solver_exceptions.csv, status error, threw=1) rc 1 VOID; a null status rc 2 R-ERR (DECL:657); 100%
error rows per corpus rc 2 R-ERR (DECL:658, D-13 case 7 (a)(b)(c), column G = 2); and the guard-removal mutations of the void,
harness, null-status and 100% rules.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEGS = HERE.parent.parent
ROUND = LEGS.parent
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                    # noqa: E402
import g6_input_check as gi                             # noqa: E402
import stabe_r4 as sr                                   # noqa: E402

SCRATCH = Path(sys.argv[1]).resolve()
HVB = os.environ["HVB_DATA"]
PY = sys.executable
SPIKE_ROW = LEGS / "spike-g13" / "i19-at-i19" / "ACOPP30__default__H0.row"
TEMPLATE = [l for l in (HERE / "template-columns.txt").read_text().splitlines() if not l.startswith("#")]
RES_COLS, CNT_COLS = TEMPLATE[0].split(","), TEMPLATE[1].split(",")
HEAD = "".join(f"# {k}: {v}\n" for k, v in (("schema", "v1"), ("store.format", "hvb-store/1"), ("leg.id", "G6"),
                                              ("rehearsal", "synthetic fixture, never evidence")))
CELLS = [l.split() for l in gi.STABE.read_text().splitlines() if l.split() and l.split()[1] in gi.CORPORA]
TASKS = [l.split("\t") for l in gi.TASKS_NLP5.read_text().splitlines() if l.strip()]
R: list[bool] = []
PRE: list[bool] = []
POS_SUMMARY = None


def pre(pid, ok):
    PRE.append(bool(ok))
    print(f"PRECONDITION {'ok' if ok else 'FAIL'} {pid}", flush=True)


def label(base, s):
    return f"{base}+ens_member=x{s}+x0_perturb_seed={s}"


def res_row(cid, ps, prob, lab, setv, outcome="optimal", status="optimal", zero=False):
    v = {c: "0" for c in RES_COLS}
    v.update(cell_id=cid, problem_set=ps, problem=prob, set_version=setv, set_digest="0" * 64, split="TRAIN", lane="hven-sqp",
             options_label=lab, options_digest="0" * 64, hessian_provenance="exact", budget_iters="0", budget_facts="null",
             budget_wall_s="300", traced="0", status=status, outcome=outcome, objective="1.0", wall_s="0.5",
             iterations="0" if zero else "5", eval_f="0" if zero else "6")
    if outcome == "dnf_wall":
        for c in RES_COLS[RES_COLS.index("status"):]:
            v[c] = "null"
        v.update(outcome="dnf_wall", wall_s="300.1")
        if zero:
            v.update(iterations="0", eval_f="0")
    return ",".join(v[c] for c in RES_COLS)


def make_store(root: Path, edits=None, thrown=()):
    """edits: {(corpus, seed, problem, base): (outcome, status, tiers_final_phase, zero)}; thrown: keys listed in the part's
    solver_exceptions.csv."""
    edits = edits or {}
    parts = root / "store" / "legs" / "G6" / "parts"
    for s in range(101, 142):
        groups = {}
        for t in CELLS:
            groups.setdefault((t[1], t[4], t[2]), []).append(t[3])
        for (corpus, base, setid), probs in groups.items():
            d = parts / corpus / f"QB@x{s}" / base / setid
            d.mkdir(parents=True, exist_ok=True)
            ps = gi.SET_PS[setid]
            setv = "hs-27 v2" if setid == "hs" else "cutest-small-dense v1"
            rl, cl, tl, xl = [], [], [], []
            for p in probs:
                lab = label(base, s)
                cid = f"{ps}/{p}/hven-sqp/{lab}"
                e = edits.get((corpus, s, p, base))
                if e == "DROP":
                    continue
                outcome, status, phase, zero = e if e else ("optimal", "optimal", "pool", False)
                if (corpus, s, p, base) in thrown:
                    xl.append(f"{cid},synthetic exception")
                rl.append(res_row(cid, ps, p, lab, setv, outcome, status, zero))
                if outcome != "dnf_wall":
                    cl.append(",".join([cid] + ["0"] * (len(CNT_COLS) - 1)))
                flags = "corun-ended-on-wall" if phase == "exclusive" else "none"
                tl.append(f"{cid},corun,{phase},{flags},{2 if phase == 'exclusive' else 1},null")
            (d / "results.csv").write_text(HEAD + TEMPLATE[0] + "\n" + "".join(l + "\n" for l in rl))
            (d / "counters-hven-sqp.csv").write_text(HEAD + TEMPLATE[1] + "\n" + "".join(l + "\n" for l in cl))
            if xl:
                (d / "solver_exceptions.csv").write_text(HEAD + "cell_id,exception\n" + "".join(l + "\n" for l in xl))
            (d / "tiers.csv").write_text(HEAD + "cell_id,planned_tier,final_phase,flags,attempts,reference_ok\n"
                                         + "".join(l + "\n" for l in tl))
    return root / "store"


def row_text(task, kind="ok"):
    t = next(x for x in TASKS if x[0] == task)
    if kind == "wall":                         # I-25's echo-only row of a timed-out task (zero work, no CELL_END)
        return f"CELL_BEGIN\nproblem={t[1]}\nproblem_set=cutest\noptions_label={t[2]}\n"
    lines = SPIKE_ROW.read_text().splitlines()
    lines = [f"problem={t[1]}" if l.startswith("problem=") else f"options_label={t[2]}" if l.startswith("options_label=") else l
             for l in lines]
    if kind == "threw":
        lines = ["threw=1" if l.startswith("threw=") else l for l in lines]
    if kind == "error":
        lines = ["status=error" if l.startswith("status=") else l for l in lines]
    if kind.startswith(("se-", "void-")):         # a solver failure: outcome error, a solver status (void-: and zero work)
        st = kind.split("-", 1)[1]
        lines = [f"status={st}" if l.startswith("status=") else "outcome=error" if l.startswith("outcome=") else l for l in lines]
        if kind.startswith("void-"):
            lines = ["iterations=0" if l.startswith("iterations=") else "eval_f=0" if l.startswith("eval_f=") else l
                     for l in lines]
    return "\n".join(lines) + "\n"


def make_nlp5(root: Path, walls=(), rows=None):
    """walls: tasks that time out co-run; rows: {task: kind} overrides of the co-run row text."""
    d = root / "corun" / "PROD-R"
    d.mkdir(parents=True)
    (d / "RUN.prov").write_text("format=qpd-run-prov/1\nleg=G6\nrun=nlp5\nenv_profile=PROD-R\nbinary_id=QB\nrerun=0\nwidth=4\n")
    log = []
    for t in TASKS:
        kind = (rows or {}).get(t[0], "wall" if t[0] in walls else "ok")
        (d / f"{t[0]}.row").write_text(row_text(t[0], kind))
        log.append(f"   1.0s done {t[0]} rc={124 if t[0] in walls else 0}")
    (d / "runcells2.log").write_text("\n".join(log) + "\n")
    rr = root / "rr"
    rr.mkdir()
    return d, rr


def add_mapping(rr: Path, corun: Path, task, outcome, kind):
    sub = rr / f"001-{task}-w300" / "PROD-R"
    sub.mkdir(parents=True)
    (sub / f"{task}.row").write_text(row_text(task, kind))
    line = {"utc": "2026-12-04T00:00:00Z", "leg": "G6", "run": "nlp5", "profile": "PROD-R", "binary_id": "QB", "task": task,
            "member": task.split("__")[-1], "corun_row": str(corun / f"{task}.row"), "rerun_row": str(sub / f"{task}.row"),
            "rerun_subrun": str(sub), "wall_s": "300", "corun_wall_s": "300", "outcome": outcome,
            "instrument": "legs/wall_rerun.sh:907a8149aec1bc664956530f2e51f3ec5a05d3ee"}
    with open(rr / "MAPPING.txt", "a") as h:
        h.write("\t".join(f"{k}={v}" for k, v in line.items()) + "\n")


def build_view(root: Path, store, corun, rr, script=None):
    v = root / "view"
    r = subprocess.run(["bash", str(script or LEGS / "g6_run.sh"), "view", "--store", str(store), "--nlp5", str(corun),
                        "--rerun-root", str(rr), "--out", str(v)], capture_output=True, text=True)
    last = [l for l in r.stdout.splitlines() if l.startswith(("VIEW ", "RESULT "))]
    print(f"  g6_run.sh view rc={r.returncode}: {' | '.join(last)[:300]}", flush=True)
    if r.returncode != 0:
        print(r.stdout[-1500:])
    return v, r.returncode


def remanifest(view: Path, rel):
    mf = view / "VIEW-MANIFEST.tsv"
    out = []
    for l in mf.read_text().splitlines():
        f = l.split("\t")
        if f[0] == rel:
            if not (view / rel).exists():
                continue
            f[1] = hashlib.sha256((view / rel).read_bytes()).hexdigest()
        out.append("\t".join(f))
    mf.write_text("\n".join(out) + "\n")


def check(cid, desc, want_rc, want_tok, root, store, corun, rr, mod=None, extra=None, summary_eq=None, want_dev=None):
    view = root / "view"
    try:
        rc, lines, summ = (mod or gi).run(str(store), str(view), str(corun), str(rr), HVB, kit_verify=False)
        tok = ""
    except qc.Stop as s:
        rc, lines, summ, tok = s.rc, [f"{s.token} {s.msg}"], None, s.token
    except Exception as exc:                                    # a mutant may crash; recorded as such
        rc, lines, summ, tok = 99, [f"CRASH {type(exc).__name__}: {exc}"], None, "CRASH"
    ok = rc == want_rc and (want_tok is None or tok == want_tok)
    if ok and summary_eq is not None:
        ok = summ == summary_eq
    if ok and want_dev is not None:
        ok = sum(1 for l in lines if l.startswith("DEVIATION")) == want_dev
    if ok and extra is not None:
        ok = extra(lines)
    R.append(ok)
    show = [l for l in lines if l.startswith(("DEVIATION", "CLASS", "SUMMARY"))] or lines[-1:]
    print(f"CASE {cid} expect rc={want_rc}{' ' + want_tok if want_tok else ''} got rc={rc}{' ' + tok if tok else ''} "
          f"{'PASS' if ok else 'FAIL'} -- {desc}\n    " + "\n    ".join(x[:260] for x in show), flush=True)
    return summ


def fixture(cid, edits=None, walls=(), rows=None, maps=(), thrown=()):
    root = SCRATCH / cid
    if root.exists():
        shutil.rmtree(root)
    store = make_store(root, edits, thrown)
    corun, rr = make_nlp5(root, walls, rows)
    for task, outcome, kind in maps:
        add_mapping(rr, corun, task, outcome, kind)
    v, vrc = build_view(root, store, corun, rr)
    return root, store, corun, rr, vrc


def mutant(mod, name, reps, attrs=()):
    src = Path(mod.__file__).read_text()
    for a, b in reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    d = SCRATCH / "_mut"
    d.mkdir(parents=True, exist_ok=True)
    f = d / f"{Path(mod.__file__).stem}_{name}.py"
    f.write_text(src)
    spec = importlib.util.spec_from_file_location(f.stem, f)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    for a in ("LEGS", "ROUND_TOML", "STABE", "STABE_R4", "TASKS_NLP5", "SRC"):
        if hasattr(mod, a):
            setattr(m, a, getattr(mod, a))
    print(f"MUTANT {name}: {f} blob {qc.git_blob(str(f))} (current {qc.git_blob(mod.__file__)})", flush=True)
    return m


def proc_case(cid, desc, argv, want_rc, rx):
    r = subprocess.run(argv, capture_output=True, text=True)
    text = r.stdout + r.stderr
    ok = r.returncode == want_rc and all(re.search(x, text, re.M) for x in rx)
    R.append(ok)
    print(f"CASE {cid} expect rc={want_rc} got rc={r.returncode} {'PASS' if ok else 'FAIL'} -- {desc}\n    "
          + "\n    ".join(l[:240] for l in text.splitlines() if l.startswith(("R-SELF", "RESULT", "STABE", "EQUAL", "DERIVED", "selftest"))), flush=True)


def mirror(name, rel, suffix="", reps=(), instr_drop=None, skip=()):
    m = SCRATCH / f"mirror-{name}"
    if m.exists():
        shutil.rmtree(m)
    for r in ("legs/qpdcore.py", "legs/g6_input_check.py", "legs/stabe_r4.py", "legs/g6_run.sh", "readings/stabe-cells.txt",
              "tools/tasks_nlp5_x.tsv", "round.toml"):
        if r in skip:
            continue
        (m / r).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROUND / r, m / r)
    shutil.copytree(LEGS / "interp", m / "legs" / "interp")
    src = (ROUND / rel).read_text()
    for a, b in reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    (m / rel).write_text(src + suffix)
    it = (ROUND / "INSTRUMENTS.txt").read_text()
    if instr_drop:
        it = "\n".join(l for l in it.splitlines() if f" {instr_drop} " not in l) + "\n"
    (m / "INSTRUMENTS.txt").write_text(it)
    return m


def main() -> int:
    global POS_SUMMARY
    print(f"REHEARSAL G6 g6_run.sh {qc.git_blob(str(LEGS / 'g6_run.sh'))} g6_input_check.py {qc.git_blob(gi.__file__)} "
          f"stabe_r4.py {qc.git_blob(sr.__file__)} rehearse {qc.git_blob(__file__)} cells {len(CELLS)} tasks {len(TASKS)}", flush=True)
    pre("cells-714", len(CELLS) == 714 and len(TASKS) == 205)
    w_kit = ("TRAIN-238", 117, "BT7", "default")
    pre("w_kit-cell", any((t[1], t[3], t[4]) == ("TRAIN-238", "BT7", "default") for t in CELLS))
    w_cap = ("CAP-238-1", 130, "hs010", "sqp-qn")
    pre("w_cap-cell", any((t[1], t[3], t[4]) == ("CAP-238-1", "hs010", "sqp-qn") for t in CELLS))
    tw = "STEENBRD__NLP-46__default__x120"
    pre("tw-task", any(t[0] == tw for t in TASKS))
    # ---- positive control
    root, store, corun, rr, vrc = fixture("pos")
    pre("pos-view-built", vrc == 0)
    POS_SUMMARY = check("pos", "clean store + nlp5 + r4 list: rc 0", 0, "", root, store, corun, rr)
    sys.path.insert(0, str(gi.LEGS.parent / "tools"))
    import power
    try:
        prow = power.load_rows("/home/ghecht/Projects/hven-bench-qpc", str(root / "view"), str(root / "view" / "nlp5"),
                               str(gi.STABE_R4))
        okp = len(prow) == 714 and all(int(c.sum()) == 41 for *_, c in prow)
        msg = f"{len(prow)} cells, row sums {sorted({int(c.sum()) for *_, c in prow})}"
    except BaseException as exc:
        okp, msg = False, f"{type(exc).__name__}: {exc}"
    R.append(okp)
    print(f"CASE pos-power expect power.py load_rows reads the view (714 cells x 41 rows, corpus harness e80654847) "
          f"{'PASS' if okp else 'FAIL'} -- {msg}", flush=True)
    proc_case("power-selftest", "tools/power.py --selftest (blob 335aa1d6, unedited)", [PY, str(ROUND / "tools" / "power.py"),
              "--selftest"], 0, [r"^selftest ok$"])
    # ---- walls (kit rows and .row files)
    a = fixture("9", {w_kit: ("dnf_wall", None, "pool", False)})
    check("9", "a dnf_wall kit row with no solo re-run record (tiers final_phase pool)", 2, "WALL-NORERUN", *a[:4])
    a = fixture("23a", {w_cap: ("dnf_wall", None, "pool", False)})
    check("23a", "G6: a dnf_wall row (CAP-238-1, hs) with no solo record", 2, "WALL-NORERUN", *a[:4])
    a = fixture("37a", walls=(tw,))
    check("37a", "a co-run NLP5 wall (timeout, no CELL_END) with no I-21 mapping", 2, "WALL-NORERUN", *a[:4])
    a = fixture("37b-kit", {w_kit: ("optimal", "optimal", "exclusive", False)})
    check("37b-kit", "co-run wall replaced by the kit's exclusive re-run (final row reached): rc 0, = pos", 0, "", *a[:4],
          summary_eq=POS_SUMMARY)
    a = fixture("37b-row", walls=(tw,), maps=((tw, "REPLACING", "ok"),))
    check("37b-row", "NLP5 co-run wall + REPLACING re-run row: rc 0, = pos", 0, "", *a[:4], summary_eq=POS_SUMMARY)
    a = fixture("37c-kit", {w_kit: ("dnf_wall", None, "exclusive", False)})
    check("37c-kit", "reproduced wall (kit exclusive re-run walled): rc 0, DEVIATION, class F", 0, "", *a[:4], want_dev=1,
          extra=lambda ls: any(re.match(r"CLASS O=\d+ A=0 F=1 ", l) for l in ls))
    a = fixture("37c-row", walls=(tw,), maps=((tw, "REPRODUCED-WALL", "wall"),))
    check("37c-row", "NLP5 reproduced wall (REPRODUCED-WALL mapping): rc 0, DEVIATION, class F", 0, "", *a[:4], want_dev=1,
          extra=lambda ls: any(re.match(r"CLASS O=\d+ A=0 F=1 ", l) for l in ls))
    a = fixture("46a-kit", {w_kit: ("dnf_wall", None, "pool", True)})
    check("46a-kit", "zero-work dnf_wall (0 iterations, 0 f-evals, null measures), no re-run: WALL-NORERUN, not VOID", 2,
          "WALL-NORERUN", *a[:4])
    a = fixture("46a-row", walls=(tw,))
    check("46a-row", "zero-work .row wall (echo lines only + timeout), no re-run: WALL-NORERUN", 2, "WALL-NORERUN", *a[:4])
    a = fixture("46b", walls=(tw,), maps=((tw, "REPLACING", "ok"),), edits={w_kit: ("optimal", "optimal", "exclusive", False)})
    check("46b", "zero-work walls with replacing solo rows (kit and .row): rc 0, = pos", 0, "", *a[:4], summary_eq=POS_SUMMARY)
    a = fixture("46c", walls=(tw,), maps=((tw, "REPRODUCED-WALL", "wall"),), edits={w_kit: ("dnf_wall", None, "exclusive", True)})
    check("46c", "zero-work reproduced walls (kit and .row): rc 0, 2 DEVIATION lines, class F", 0, "", *a[:4], want_dev=2)
    a = fixture("46e-kit", {w_kit: ("error", "error", "pool", True)})
    check("46e-kit", "the zero-work row with outcome error (not a wall): rc 1 VOID", 1, "VOID", *a[:4])
    a = fixture("46e-row", rows={tw: "error"})
    check("46e-row", "an NLP5 row with status error: rc 1 VOID", 1, "VOID", *a[:4])
    a = fixture("46f", walls=(tw,), maps=((tw, "REPLACING", "threw"),))
    check("46f", "a replacing solo row that is itself void (threw=1): rc 1 VOID", 1, "VOID", *a[:4])
    # ---- settler ruling C786: R-ERR to the frozen definition (DECL:647-661)
    fourk = [("TRAIN-238", 117, "BT7", "default"), ("CAP-238-1", 130, "hs010", "sqp-qn"), ("TRAIN-238", 101, "BT7", "default"),
             ("CAP-238-1", 141, "hs010", "sqp-qn")]
    sst = ("stalled", "diverging", "numerical_error", "interrupted")
    a = fixture("c786-se-kit", {k: ("error", st, "pool", False) for k, st in zip(fourk, sst)})
    check("c786-se-kit", "four kit rows outcome error, statuses stalled/diverging/numerical_error/interrupted, iterations 5 and "
          "eval_f 6 (solver failures): rc 0, class F (PREFREEZE-GATES.md:231)", 0, "", *a[:4],
          extra=lambda ls: any(re.match(r"CLASS O=\d+ A=0 F=4 ", l) for l in ls))
    a = fixture("c786-void-kit", {w_kit: ("error", "stalled", "pool", True)})
    check("c786-void-kit", "a kit row outcome error status stalled with 0 iterations and 0 f-evaluations (not a wall): rc 1 VOID "
          "(DECL:654)", 1, "VOID", *a[:4])
    a = fixture("c786-void-kit-b", {w_cap: ("dnf_budget", "max_iter", "pool", True)})
    check("c786-void-kit-b", "a kit row outcome dnf_budget status max_iter with 0 iterations and 0 f-evaluations: rc 1 VOID "
          "(DECL:654, any non-wall outcome)", 1, "VOID", *a[:4])
    a = fixture("c786-thrown-kit", {w_kit: ("error", "null", "pool", False)}, thrown=(w_kit,))
    check("c786-thrown-kit", "a thrown kit cell (solver_exceptions.csv; outcome error, status null): rc 1 VOID (DECL:655)", 1,
          "VOID", *a[:4])
    a = fixture("c786-staterr-kit", {w_kit: ("error", "error", "pool", False)})
    check("c786-staterr-kit", "a kit row with status error and work done (a harness error; the lane never writes it): rc 1 VOID",
          1, "VOID", *a[:4])
    a = fixture("c786-null-kit", {w_kit: ("error", "null", "pool", False)})
    check("c786-null-kit", "a kit row outcome error with a null status, not thrown: rc 2 R-ERR (DECL:657)", 2, "R-ERR", *a[:4])
    cap01 = [(t[1], s, t[3], t[4]) for t in CELLS if t[1] == "CAP-238-01" for s in range(101, 142)]
    a = fixture("c786-all7b-kit", {k: ("error", "stalled", "pool", False) for k in cap01})
    check("c786-all7b-kit", f"D-13 7(b): every CAP-238-01 row ({len(cap01)}) outcome error with iterations > 0: rc 2 R-ERR "
          "(DECL:658)", 2, "R-ERR", *a[:4], extra=lambda ls: "DECL:658" in ls[-1])
    a = fixture("c786-all7a-kit", {k: ("error", "null", "pool", True) for k in cap01})
    check("c786-all7a-kit", "D-13 7(a): every CAP-238-01 row a void error, no solve: rc 2 R-ERR by the 100% rule (DECL:658)", 2, "R-ERR",
          *a[:4], extra=lambda ls: "DECL:658" in ls[-1])
    a = fixture("c786-se-row", rows={t[0]: f"se-{st}" for t, st in zip(TASKS[:4], sst)})
    check("c786-se-row", "four NLP5 rows outcome error, statuses stalled/diverging/numerical_error/interrupted, work done: rc 0, "
          "class F", 0, "", *a[:4], extra=lambda ls: any(re.match(r"CLASS O=\d+ A=0 F=4 ", l) for l in ls))
    a = fixture("c786-void-row", rows={tw: "void-stalled"})
    check("c786-void-row", "an NLP5 row (CELL_END) outcome error status stalled with 0 iterations and 0 eval_f: rc 1 VOID "
          "(DECL:654)", 1, "VOID", *a[:4])
    a = fixture("c786-thrown-row", rows={tw: "threw"})
    check("c786-thrown-row", "an NLP5 co-run row with threw=1: rc 1 VOID (DECL:661)", 1, "VOID", *a[:4])
    a = fixture("c786-all7b-row", rows={t[0]: "se-stalled" for t in TASKS})
    check("c786-all7b-row", "D-13 7(b): every NLP5 row outcome error with work done: rc 2 R-ERR (DECL:658)", 2, "R-ERR", *a[:4])
    a = fixture("c786-all7c-row", rows={t[0]: "threw" for t in TASKS})
    check("c786-all7c-row", "D-13 7(c): every NLP5 row threw=1: rc 2 R-ERR (DECL:661)", 2, "R-ERR", *a[:4])
    # ---- 23(b): an NLP5 .row missing for one seed (view without it, manifest consistent)
    root, store, corun, rr, _ = fixture("23b")
    (root / "view" / "nlp5" / f"{tw}.row").unlink()
    remanifest(root / "view", f"nlp5/{tw}.row")
    check("23b", "an NLP5 .row missing for one seed", 2, "COUNT", root, store, corun, rr)
    # ---- spike cells: r4-3 item 2 makes g6_input_check require their rows
    a = fixture("spike", {("TRAIN-238", 117, "CRESC100", "default"): "DROP"})
    check("spike", "a spike cell (TRAIN-238 CRESC100 default) missing for x117 in kit and view alike", 2, "COUNT", *a[:4])
    # ---- 23(c) and 21: the lists
    root, store, corun, rr, _ = (SCRATCH / "pos", SCRATCH / "pos" / "store", SCRATCH / "pos" / "corun" / "PROD-R",
                                 SCRATCH / "pos" / "rr", 0)
    ed = SCRATCH / "_lists"
    ed.mkdir(exist_ok=True)
    (ed / "stabe-cells.txt").write_text(gi.STABE.read_text().replace("COMPLEMENT CAP-238-01 hs hs003 default STABLE",
                                                                      "COMPLEMENT CAP-238-01 hs hs003 default UNSTABLE", 1))
    pre("23c-edited", qc.git_blob(str(ed / "stabe-cells.txt")) != gi.STABE_BLOB)
    real = gi.STABE
    gi.STABE = ed / "stabe-cells.txt"
    check("23c-G", "stabe-cells.txt not blob ec8bc88", 2, "STABE-SRC", root, store, corun, rr)
    gi.STABE = real
    sr_real = sr.SRC
    sr.SRC = ed / "stabe-cells.txt"
    try:
        sr.derive(); xr, xt = 0, ""
    except qc.Stop as s:
        xr, xt = s.rc, s.token
    sr.SRC = sr_real
    R.append((xr, xt) == (2, "STABE-SRC"))
    print(f"CASE 23c-X expect rc=2 STABE-SRC got rc={xr} {xt} {'PASS' if R[-1] else 'FAIL'} -- stabe_r4 on a source that is not blob ec8bc88", flush=True)
    six = gi.STABE_R4.read_text().splitlines(keepends=True)
    (ed / "r4-six.txt").write_text("".join(six[:100] + six[101:]))
    pre("21-sixth-removed", len((ed / "r4-six.txt").read_text().splitlines()) == 713)
    real4 = gi.STABE_R4
    gi.STABE_R4 = ed / "r4-six.txt"
    check("21-G", "stabe-cells-r4.txt with a sixth line removed", 2, "STABE", root, store, corun, rr)
    gi.STABE_R4 = real4
    proc_case("21-X", "stabe_r4.py check on the file with a sixth line removed", [PY, str(LEGS / "stabe_r4.py"), "check",
              str(ed / "r4-six.txt")], 2, [r"^RESULT stabe_r4 rc=2 STABE$"])
    proc_case("X-pos", "stabe_r4.py check on the committed readings/stabe-cells-r4.txt", [PY, str(LEGS / "stabe_r4.py"), "check",
              str(gi.STABE_R4)], 0, [r"^EQUAL ", r"^DERIVED readings/stabe-cells-r4.txt lines=714 sha256=" + gi.STABE_R4_SHA256])
    proc_case("X-write", "stabe_r4.py write reproduces the committed file", [PY, str(LEGS / "stabe_r4.py"), "write",
              str(ed / "r4-written.txt")], 0, [r"^WROTE "])
    R[-1] = R[-1] and (ed / "r4-written.txt").read_bytes() == gi.STABE_R4.read_bytes()
    proc_case("X-exists", "stabe_r4.py write refuses an existing file", [PY, str(LEGS / "stabe_r4.py"), "write",
              str(ed / "r4-written.txt")], 2, [r"^RESULT stabe_r4 rc=2 EXISTS$"])
    # ---- the three VIEW faults (+ a file edited outside the rows)
    vfiles = {}
    for vid in ("v1", "v2", "v3", "v0"):
        a = fixture(vid)
        vfiles[vid] = a
    part = Path("TRAIN-238") / "R@x117" / "default" / "sd"
    root = vfiles["v1"][0]
    f = root / "view" / part / "results.csv"
    f.write_text("".join(l for l in f.read_text().splitlines(keepends=True) if "/BT7/" not in l))
    remanifest(root / "view", str(part / "results.csv"))
    check("v1", "VIEW fault: a row dropped from the view (manifest re-hashed)", 2, "VIEW", *vfiles["v1"][:4])
    root = vfiles["v2"][0]
    f = root / "view" / part / "counters-hven-sqp.csv"
    txt = f.read_text().splitlines(keepends=True)
    i = next(j for j, l in enumerate(txt) if "/BT7/" in l)
    txt[i] = txt[i].replace(",0,", ",1,", 1)
    f.write_text("".join(txt))
    remanifest(root / "view", str(part / "counters-hven-sqp.csv"))
    check("v2", "VIEW fault: one counter changed in the view (manifest re-hashed)", 2, "VIEW", *vfiles["v2"][:4])
    root = vfiles["v3"][0]
    f = root / "view" / part / "results.csv"
    txt = f.read_text().splitlines(keepends=True)
    extra = next(l for l in txt if "/BT7/" in l).replace("/BT7/", "/BT7X/").replace(",BT7,", ",BT7X,")
    f.write_text("".join(txt) + extra)
    remanifest(root / "view", str(part / "results.csv"))
    check("v3", "VIEW fault: an extra row in the view (manifest re-hashed)", 2, "VIEW", *vfiles["v3"][:4])
    root = vfiles["v0"][0]
    f = root / "view" / part / "results.csv"
    f.write_text(f.read_text().replace("# rehearsal: synthetic", "# rehearsal: edited", 1))
    check("v0", "a view file edited outside its data rows, manifest not re-hashed", 2, "VIEW", *vfiles["v0"][:4])
    # ---- mutations: each guard removed -> a different, wrong outcome
    m = mutant(gi, "nowall", [('''                if t is None or t.get("final_phase") != "exclusive":
                    raise qc.Stop("WALL-NORERUN",''', '''                if False:
                    raise qc.Stop("WALL-NORERUN",''')])
    check("mut-wall-kit", "MUTATION: kit WALL-NORERUN removed, case 9's input: no WALL-NORERUN (guarded: rc 2)", 0, "",
          *(SCRATCH / "9", SCRATCH / "9" / "store", SCRATCH / "9" / "corun" / "PROD-R", SCRATCH / "9" / "rr"), mod=m)
    m = mutant(gi, "norowwall", [('''        if cwall and m is None:
            raise''', '''        if False:
            raise''')])
    check("mut-wall-row", "MUTATION: .row WALL-NORERUN removed, case 37(a)'s input: rc 1 VOID instead of rc 2 WALL-NORERUN", 1,
          "VOID", *(SCRATCH / "37a", SCRATCH / "37a" / "store", SCRATCH / "37a" / "corun" / "PROD-R", SCRATCH / "37a" / "rr"),
          mod=m)
    m = mutant(gi, "nodiff", [('''                if kl[cid] != vl[cid]:
                    raise''', '''                if False:
                    raise''')])
    check("mut-view-diff", "MUTATION: the differing-row check removed, v2's input: rc 0", 0, "", *vfiles["v2"][:4], mod=m)
    m = mutant(gi, "nomissing", [('''                if cid not in vl:
                    raise''', '''                if False:
                    raise''')])
    check("mut-view-missing", "MUTATION: the missing-row check removed, v1's input: the checker crashes (KeyError) instead of "
          "refusing rc 2 VIEW", 99, "CRASH", *vfiles["v1"][:4], mod=m)
    m = mutant(gi, "noextra", [('''                if cid not in kl:
                    raise''', '''                if False:
                    raise''')])
    check("mut-view-extra", "MUTATION: the extra-row check removed, v3's input: the checker crashes (KeyError) instead of "
          "refusing rc 2 VIEW", 99, "CRASH", *vfiles["v3"][:4], mod=m)
    m = mutant(gi, "nomanifest", [('''        if sha((view / rel).read_bytes()) != h:
            raise''', '''        if False:
            raise''')])
    check("mut-manifest", "MUTATION: the manifest re-hash removed, v0's input: rc 0", 0, "", *vfiles["v0"][:4], mod=m)
    fx = lambda c: (SCRATCH / c, SCRATCH / c / "store", SCRATCH / c / "corun" / "PROD-R", SCRATCH / c / "rr")
    m = mutant(gi, "noharness", [('''    if thrown or status == "error":''', '''    if False:''')])
    check("mut-void-kit", "MUTATION: the harness-error guard removed (thrown / status error), c786-staterr-kit's input: rc 0",
          0, "", *fx("c786-staterr-kit"), mod=m)
    check("mut-harness-thrown", "MUTATION: the same, c786-thrown-kit's input: rc 2 R-ERR (null status) instead of rc 1 VOID",
          2, "R-ERR", *fx("c786-thrown-kit"), mod=m)
    m = mutant(gi, "novoidrule", [('''    if outcome != "dnf_wall" and iterations == "0" and eval_f == "0":''',
                                   '''    if False:''')])
    check("mut-void-rule-kit", "MUTATION: the void rule (DECL:654) removed, c786-void-kit's input: the zero-work row wrongly "
          "passes, rc 0", 0, "", *fx("c786-void-kit"), mod=m)
    check("mut-void-rule-row", "MUTATION: the void rule removed, c786-void-row's input: the zero-work .row wrongly passes, rc 0",
          0, "", *fx("c786-void-row"), mod=m)
    m = mutant(gi, "nonull", [('''    if status in (None, "", "null"):''', '''    if False:''')])
    check("mut-null-kit", "MUTATION: the null-status rule (DECL:657) removed, c786-null-kit's input: rc 0", 0, "",
          *fx("c786-null-kit"), mod=m)
    m = mutant(gi, "noall", [('''        if n and bad == n:''', '''        if False:''')])
    check("mut-all-kit", "MUTATION: the 100%-error rule (DECL:658) removed, c786-all7b-kit's input: rc 0", 0, "",
          *fx("c786-all7b-kit"), mod=m)
    check("mut-all-kit-7a", "MUTATION: the same, c786-all7a-kit's input: rc 2 R-ERR from the null status, not the 100% rule",
          2, "R-ERR", *fx("c786-all7a-kit"), mod=m, extra=lambda ls: "null status" in ls[-1])
    check("mut-all-row", "MUTATION: the same, c786-all7b-row's input: rc 0", 0, "", *fx("c786-all7b-row"), mod=m)
    check("mut-all-row-7c", "MUTATION: the same, c786-all7c-row's input: rc 1 VOID instead of rc 2", 1, "VOID",
          *fx("c786-all7c-row"), mod=m)
    m = mutant(gi, "norowvoid", [('''        elif kv.get("threw") != "0" or kv.get("status") in (None, "", "error"):''',
                                  '''        elif False:''')])
    check("mut-void-row", "MUTATION: the .row VOID check removed, 46(f)'s input (threw=1 re-run row): rc 0", 0, "",
          *(SCRATCH / "46f", SCRATCH / "46f" / "store", SCRATCH / "46f" / "corun" / "PROD-R", SCRATCH / "46f" / "rr"), mod=m)
    m = mutant(gi, "nocount5", [('''    if have != set(tasks):
        raise''', '''    if False:
        raise''')])
    check("mut-count-nlp5", "MUTATION: the NLP5 task-set check removed, 23(b)'s input: crashes (no row file) instead of rc 2 "
          "COUNT", 99, "CRASH", *(SCRATCH / "23b", SCRATCH / "23b" / "store", SCRATCH / "23b" / "corun" / "PROD-R",
                                  SCRATCH / "23b" / "rr"), mod=m)
    m = mutant(gi, "nostabe", [('''    if len(lines) != 714 or lines != want or sha(got) != STABE_R4_SHA256:''', '''    if False:''')])
    m.STABE_R4 = ed / "r4-six.txt"
    check("mut-stabe-G", "MUTATION: the r4-list check removed, 21's input: rc 0", 0, "", *(SCRATCH / "pos", SCRATCH / "pos" / "store",
          SCRATCH / "pos" / "corun" / "PROD-R", SCRATCH / "pos" / "rr"), mod=m)
    m = mutant(gi, "noblob", [('''    if qc.git_blob(str(STABE)) != STABE_BLOB:''', '''    if False:''')])
    m.STABE = ed / "stabe-cells.txt"
    check("mut-blob-G", "MUTATION: the stabe-cells.txt blob check removed, 23(c)'s input: caught later by STABE (blob guard is "
          "what yields STABE-SRC)", 2, "STABE", *(SCRATCH / "pos", SCRATCH / "pos" / "store", SCRATCH / "pos" / "corun" / "PROD-R",
                                                  SCRATCH / "pos" / "rr"), mod=m)
    ms = mutant(sr, "noblob", [('''    if qc.git_blob(str(SRC)) != SRC_BLOB:''', '''    if False:''')])
    ms.SRC = ed / "stabe-cells.txt"
    try:
        ms.derive(); xr, xt = 0, ""
    except qc.Stop as s:
        xr, xt = s.rc, s.token
    R.append((xr, xt) == (0, ""))
    print(f"CASE mut-blob-X expect rc=0 got rc={xr} {xt} {'PASS' if R[-1] else 'FAIL'} -- MUTATION: stabe_r4's source blob check "
          f"removed, 23(c)'s input: derives from the edited source (guarded: rc 2 STABE-SRC)", flush=True)
    m_ = mirror("mut-check-X", "legs/stabe_r4.py", reps=[("            if got != want:", "            if False:")])
    # (the mirror's INSTRUMENTS.txt still pins the real blob: so the mutant is refused R-SELF unless R-SELF is removed too)
    m2 = mirror("mut-check-X2", "legs/stabe_r4.py", reps=[("            if got != want:", "            if False:"),
                                                          ("        blob = qc.self_check(SELF_REL, SELF_PATH, LEG, instr=INSTR)",
                                                           "        blob = qc.git_blob(SELF_PATH)")])
    proc_case("mut-check-X", "MUTATION: stabe_r4 check's compare (and its R-SELF) removed, 21's input: rc 0 (guarded: rc 2 STABE)",
              [PY, str(m2 / "legs" / "stabe_r4.py"), "check", str(ed / "r4-six.txt")], 0, [r"^EQUAL ", r"^RESULT stabe_r4 rc=0$"])
    proc_case("mut-check-X-rself", "the same mutant WITH R-SELF: refused rc 2 R-SELF (an edited instrument never runs)",
              [PY, str(m_ / "legs" / "stabe_r4.py"), "check", str(ed / "r4-six.txt")], 2, [r"^RESULT stabe_r4 rc=2 R-SELF$"])
    # g6_run.sh's builder defect is caught by the checker's re-derivation (independence)
    mg = mirror("mut-g6run", "legs/g6_run.sh", reps=[("REPLACING) src=$(field \"$ml\" rerun_row); kind=replacing; nrep=$((nrep+1)) ;;",
                                                    "REPLACING) kind=replacing; nrep=$((nrep+1)) ;;"),
                                                   ('rs=$("$PY" "$legs/qpdcore.py" rself --rel "$SELF_REL" --path "$self" --leg "$LEG" 2>&1); rsrc=$?',
                                                    'rs="R-SELF (removed in this mutant)"; rsrc=0')])
    root = SCRATCH / "mut-g6run-fx"
    if root.exists():
        shutil.rmtree(root)
    store = make_store(root)
    corun, rr = make_nlp5(root, (tw,))
    add_mapping(rr, corun, tw, "REPLACING", "ok")
    _, vrc = build_view(root, store, corun, rr, script=mg / "legs" / "g6_run.sh")
    pre("mut-g6run-view-built", vrc == 0)
    check("mut-g6run", "MUTATION (builder): g6_run.sh's REPLACING substitution removed, 37(b)'s input: the checker's "
          "re-derivation refuses VIEW (guarded builder: rc 0)", 2, "VIEW", root, store, corun, rr)
    # ---- R-SELF 14(i)/(ii) for each instrument (process runs in mirror trees) + one guard-removal mutant
    pos = SCRATCH / "pos"
    gi_args = ["--store", str(pos / "store"), "--view", str(pos / "view"), "--nlp5", str(pos / "corun" / "PROD-R"),
               "--rerun-root", str(pos / "rr")]
    for rel, argv in (("legs/g6_input_check.py", gi_args), ("legs/stabe_r4.py", ["check", str(gi.STABE_R4)]),
                      ("legs/g6_run.sh", ["gate", "--view", str(pos / "view"), "--out", str(SCRATCH / "never.json")])):
        run = (lambda mm: (["bash", str(mm / rel)] if rel.endswith(".sh") else [PY, str(mm / rel)]) + argv)
        tok = Path(rel).stem
        mi = mirror(f"{tok}-14i", rel, suffix="# rehearsal 14(i): one appended comment line\n")
        proc_case(f"14i-{tok}", f"{rel} with one appended comment line: rc 2 R-SELF", run(mi), 2,
                  [r"^R-SELF .*!= [0-9a-f]{40}, the INSTRUMENTS.txt line for leg G6", r"^RESULT \S+ rc=2 R-SELF"])
        mii = mirror(f"{tok}-14ii", rel, instr_drop=rel)
        proc_case(f"14ii-{tok}", f"INSTRUMENTS.txt without {rel}'s line: rc 2 R-SELF", run(mii), 2,
                  [r"^R-SELF .*(no blob line|has 0 blob lines|no INSTRUMENTS.txt line)", r"^RESULT \S+ rc=2 R-SELF"])
    mm = mirror("mut-rself-gi", "legs/g6_input_check.py", suffix="# rehearsal 14(i): one appended comment line\n",
                reps=[("        blob = qc.self_check(SELF_REL, SELF_PATH, LEG, instr=INSTR)", "        blob = qc.git_blob(SELF_PATH)")],
                skip=("round.toml",))     # no round file in this mirror: (i) refuses without reading any store
    proc_case("mut-rself-gi", "MUTATION: g6_input_check's R-SELF removed, 14(i)'s input: passes R-SELF and runs on to (i) KIT-LOAD "
              "(guarded: rc 2 R-SELF)", [PY, str(mm / "legs" / "g6_input_check.py")] + gi_args, 2, [r"^RESULT g6_input_check rc=2 KIT-LOAD$"])
    # ---- g6_run.sh gate refusals reachable on fixtures (its INPUT-CHECK / power.py / K paths need real G6 rows: deferred)
    proc_case("gate-noview", "gate on a directory without VIEW.prov: rc 2 ARGS", ["bash", str(LEGS / "g6_run.sh"), "gate", "--view",
              str(SCRATCH / "_lists"), "--out", str(SCRATCH / "never2.json")], 2, [r"^RESULT g6_run rc=2 ARGS$"])
    proc_case("view-exists", "view onto an existing directory: rc 2 ARGS", ["bash", str(LEGS / "g6_run.sh"), "view", "--store",
              str(pos / "store"), "--nlp5", str(pos / "corun" / "PROD-R"), "--rerun-root", str(pos / "rr"), "--out", str(pos / "view")],
              2, [r"^RESULT g6_run rc=2 ARGS$"])
    proc_case("view-notg6", "view from a sub-run that is not I-25's G6 nlp5 run: rc 2 VIEW", ["bash", str(LEGS / "g6_run.sh"), "view",
              "--store", str(pos / "store"), "--nlp5", str(SCRATCH / "_lists"), "--rerun-root", str(pos / "rr"), "--out",
              str(SCRATCH / "view-x")], 2, [r"^RESULT g6_run rc=2 VIEW$"])
    n = sum(R)
    rc = 0 if n == len(R) and all(PRE) else 1
    print(f"RESULT rehearse_g6 rc={rc} cases={len(R)} pass={n} preconditions={sum(PRE)}/{len(PRE)} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
