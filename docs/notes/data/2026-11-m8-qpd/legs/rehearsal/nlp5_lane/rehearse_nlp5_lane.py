#!/usr/bin/env python3
"""Rehearsal / mutation cases of legs/nlp5_lane_check.py (DECLARATION-QPD-EXEC A-6).

    rehearse_nlp5_lane.py <scratch-dir>          (pinned interpreter; PYTHONPATH = the kit export; HVB_DATA set)

Fixture sub-runs (synthetic, never evidence): RUN.prov / tasks.tsv for the five NLP5 problems at H0 against QB's two real
lane binaries (i19 41e9bd90f0a03ecf, corpus 3eabb21723212e26; re-hashed), and .row files built from the committed G-13 spike
row legs/spike-g13/i19-at-i19/ACOPP30__default__H0.row with the echo lines set to each problem.  Each case removes one
guarded property and requires the documented rc / token.  I-26 (holdout_check.py --leg LANE-NLP5) is NOT rehearsed here: it
needs a LANE-NLP5 line in INSTRUMENTS.txt (held while the kit rehearsal runs); its own D-13 rehearsal is owed with that line.

Run 3 (C763 task 1): the fixture tasks carry each problem's CENSUS label (readings/stabe-cells.txt, via the module's
census_labels; SAWPATH = sqp-qn), where runs 1-2 used `default` for all five.  New cases n13-n17 (census-label positive,
wrong-label refusals, census-source guards) and o13/o14: the OLD blob ae76805d (extracted from git, blob-checked) on n13's
positive input (must FAIL: it refuses sqp-qn) and on n14's wrong-label input (it wrongly passes: the defect).

Run 4 (C768 task 2, blob with R-SELF + one harness + the HARNESS-SPLIT control).  Fixture RUN.prov files now carry
harness / harness_sha (the corpus harness, as runcells_qpd.sh's LANE-NLP5 table writes them).  n0-n17 unchanged in intent;
o13/o14 (the old blob ae76805d, which imports the R-MEASURE gate from the i19 checkout) run in a fresh child process each,
since the new blob imports the same-named harness modules from the corpus checkout.  New cases:
  n18/n19  RUN.prov harness_sha / harness of one sub-run is the i19 checkout's -> rc 2 R-PROV
  h1/h2    a throwaway clone of the corpus harness with one committed change (sets/split-v1.json; schema/compare.py), pointed
           at as the corpus harness -> rc 2 HARNESS-SPLIT; h3 the i19 sha unresolvable -> rc 2 HARNESS-SPLIT
  e0       the checker's main() as a process on n0's fixtures, with I-26 run: rc 0; R-SELF ok; HARNESS-SPLIT equal; I-26's
           HARNESS line and the R-MEASURE line name hven-bench-qpc at e80654847; SOURCE.json values.harness = it
  r1-r5    R-SELF through main() in a MIRROR tree (INSTRUMENTS.txt + legs/ + tools/ + readings/ copies, the run_lane_nlp5.sh
           14(i)/(ii) form): r1 the file with one appended comment (blob mismatch); r2 INSTRUMENTS.txt without its line;
           r3 its line scoped to another leg; r4 a second line covering LANE-NLP5; r5 the core's LANE-NLP5 line re-scoped --
           each rc 2 R-SELF, no SOURCE.json written
  mutations (guard removed -> a different, wrong outcome): mut-rself (r1's input, the rself() call removed: rc 0, the
           undeclared file writes a passing SOURCE.json), mut-split (h1's input, the control call removed: rc 0),
           mut-prov (n18's input, the harness keys removed from the RUN.prov check: rc 0)
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEGS = HERE.parent.parent
sys.path.insert(0, str(LEGS))
import nlp5_lane_check as nl                            # noqa: E402
import qpdcore as qc                                    # noqa: E402

SCRATCH = Path(sys.argv[1]).resolve()
ONLY = sys.argv[3] if len(sys.argv) > 3 and sys.argv[2] == "--only" else None
REAL_COR, REAL_COR_SHA = nl.HARNESS_COR, nl.HARNESS_COR_SHA
PY = sys.executable
HVB = os.environ["HVB_DATA"]
SPIKE = LEGS / "spike-g13" / "i19-at-i19" / "ACOPP30__default__H0.row"
R: list[bool] = []


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


CENSUS_LABEL = nl.census_labels(nl.nlp5_problems())
OLD = None


def old_module():
    """legs/nlp5_lane_check.py at blob ae76805d, from git, loaded with the committed census / task paths."""
    global OLD
    if OLD is None:
        import importlib.util
        d = SCRATCH / "_old"
        d.mkdir(parents=True, exist_ok=True)
        f = d / "nlp5_lane_check_ae76805d.py"
        f.write_bytes(subprocess.run(["git", "cat-file", "blob", "ae76805dd3ae4ea188ee29460239bf032733ecfb"], check=True,
                                     capture_output=True, cwd=LEGS).stdout)
        assert qc.git_blob(str(f)) == "ae76805dd3ae4ea188ee29460239bf032733ecfb"
        spec = importlib.util.spec_from_file_location("nlp5_lane_check_old", f)
        OLD = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(OLD)
        OLD.LEGS = LEGS
        OLD.TASKS_NLP5 = nl.TASKS_NLP5
        print(f"OLD-BLOB {f} blob {qc.git_blob(str(f))}", flush=True)
    return OLD


def make(d: Path, build: str, edit=None, prov_edit=None, tasks_edit=None):
    if d.exists():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    probs = nl.nlp5_problems()
    tasks = [(f"{p}__NLP-46__{CENSUS_LABEL[p]}__H0", p, CENSUS_LABEL[p], nl.FACTS, "-") for p in probs]
    if tasks_edit:
        tasks = tasks_edit(tasks)
    (d / "tasks.tsv").write_text("".join("\t".join(t) + "\n" for t in tasks))
    base = SPIKE.read_text().splitlines()
    for t in tasks:
        lines = [(f"problem={t[1]}" if l.startswith("problem=") else
                  f"options_label={t[2]}" if l.startswith("options_label=") else l) for l in base]
        if edit:
            lines = edit(t[0], lines)
        if lines is not None:
            (d / f"{t[0]}.row").write_text("\n".join(lines) + "\n")
    bp = json.load(open(f"{HVB}/builds/{build}/BUILD.json"))["lane_path"]
    prov = {"format": "qpd-run-prov/1", "leg": "LANE-NLP5", "run": "lane", "env_profile": "PROD-R", "binary_id": "QB",
            "binary_path": bp, "binary_sha256": sha(bp), "tasks_sha256": sha(d / "tasks.tsv"), "timeout_s": nl.WALL,
            "mkl_num_threads": "1", "omp_num_threads": "1", "harness": nl.HARNESS_COR, "harness_sha": nl.HARNESS_COR_SHA}
    if prov_edit:
        prov_edit(prov)
    (d / "RUN.prov").write_text("".join(f"{k}={v}\n" for k, v in prov.items()))
    return d


def case(cid, desc, want_rc, want_tok, a_kw=None, b_kw=None, extra=None, mod=None):
    a = make(SCRATCH / cid / "i19", nl.BUILD_I19, **(a_kw or {}))
    b = make(SCRATCH / cid / "cor", nl.BUILD_COR, **(b_kw or {}))
    if extra:
        extra(a, b)
    try:
        rc, counts, lines, tok = (mod or nl).run(str(a), str(b), HVB, holdout=False)
    except qc.Stop as s:
        rc, counts, lines, tok = s.rc, {}, [s.msg], s.token
    ok = rc == want_rc and (want_tok is None or tok == want_tok)
    R.append(ok)
    print(f"CASE {cid} expect rc={want_rc}{' ' + want_tok if want_tok else ''} got rc={rc}{' ' + tok if tok else ''} "
          f"counts={counts} {'PASS' if ok else 'FAIL'} -- {desc}", flush=True)


def set_key(key, val, only=None):
    def f(name, lines):
        if only and only not in name:
            return lines
        return [(f"{key}={val}" if l.startswith(key + "=") else l) for l in lines]
    return f


def wall(only):
    def f(name, lines):
        if only not in name:
            return lines
        keep = [l for l in lines if l.split("=", 1)[0] in ("CELL_BEGIN", "problem_set", "problem", "options_label", "lane",
                                                            "set_version")]
        return keep
    return f


def ulp_bump(line):
    """`key=v` with v moved by one ulp (run 1 of this case edited the exponent's last digit instead: a fixture bug, see
    rehearse_nlp5_lane-run1.log)."""
    import math
    k, v = line.split("=", 1)
    return f"{k}={repr(math.nextafter(float(v), math.inf))}"


def relabel(prob, label):
    return lambda t: [((f"{x[1]}__NLP-46__{label}__H0", x[1], label, x[3], x[4]) if x[1] == prob else x) for x in t]


def mutated(name, reps):
    """The CURRENT blob's source with `reps` applied (each old text must occur exactly once), loaded as a module whose
    committed-path constants point at the real round."""
    import importlib.util
    src = Path(nl.__file__).read_text()
    for a, b in reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    d = SCRATCH / "_mut"
    d.mkdir(parents=True, exist_ok=True)
    f = d / f"nlp5_lane_check_{name}.py"
    f.write_text(src)
    spec = importlib.util.spec_from_file_location(f"nlp5_lane_check_{name}", f)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.LEGS, m.TASKS_NLP5, m.CENSUS = LEGS, nl.TASKS_NLP5, nl.CENSUS
    print(f"MUTANT {name} {f} blob {qc.git_blob(str(f))} (current blob {qc.git_blob(nl.__file__)})", flush=True)
    return m


def fake_harness(name, path, suffix):
    """A throwaway clone of the corpus harness at e80654847 with ONE committed change (`suffix` appended to `path`)."""
    d = SCRATCH / "_harness" / name
    if d.exists():
        shutil.rmtree(d)
    d.parent.mkdir(parents=True, exist_ok=True)
    g = lambda *a: subprocess.run(["git", "-C", str(d), *a], check=True, capture_output=True, text=True).stdout.strip()
    subprocess.run(["git", "clone", "-q", "--shared", "--no-checkout", REAL_COR, str(d)], check=True)
    g("checkout", "-q", "--detach", REAL_COR_SHA)
    with open(d / path, "a") as h:
        h.write(suffix)
    g("-c", "user.name=rehearsal", "-c", "user.email=rehearsal@localhost", "commit", "-q", "-am", "rehearsal mutation (never pushed)")
    sha_ = g("rev-parse", "HEAD")
    real = subprocess.run(["git", "-C", REAL_COR, "rev-parse", f"{REAL_COR_SHA}:{path}"], capture_output=True, text=True).stdout.strip()
    pre(f"{name}-differs", g("rev-parse", f"{sha_}:{path}") != real and g("diff", "--name-only", REAL_COR_SHA, sha_) == path)
    return str(d), sha_


PRE: list[bool] = []


def pre(pid, ok):
    PRE.append(bool(ok))
    print(f"PRECONDITION {'ok' if ok else 'FAIL'} {pid}", flush=True)


def with_cor(mods, d, sha_, fn):
    saved = [(m, m.HARNESS_COR, m.HARNESS_COR_SHA) for m in mods]
    for m in mods:
        m.HARNESS_COR, m.HARNESS_COR_SHA = d, sha_
    try:
        fn()
    finally:
        for m, a, b in saved:
            m.HARNESS_COR, m.HARNESS_COR_SHA = a, b


def child_o13():
    case("o13", "OLD blob ae76805d on n13's positive input (SAWPATH at its census label): FAILS -- refuses sqp-qn", 2, "COUNT",
         mod=old_module())


def child_o14():
    case("o14", "OLD blob ae76805d on n14's wrong-label input (SAWPATH at default): wrongly PASSES", 0, "",
         a_kw={"tasks_edit": relabel("SAWPATH", "default")}, b_kw={"tasks_edit": relabel("SAWPATH", "default")}, mod=old_module())


def child_mut_split():
    m = mutated("nosplit", [("    harness_split_control()\n    probs = nlp5_problems()", "    probs = nlp5_problems()")])
    d, s_ = fake_harness("h1m", "sets/split-v1.json", "\n")
    with_cor([nl, m], d, s_, lambda: case(
        "mut-split", "MUTATION: the HARNESS-SPLIT control call removed, h1's input (split-v1.json differs): NOT refused, rc 0 "
        "(guarded: h1 rc 2 HARNESS-SPLIT)", 0, "", mod=m))


CHILD = {"o13": child_o13, "o14": child_o14, "mut-split": child_mut_split}


def spawn(cid):
    r = subprocess.run([PY, __file__, str(SCRATCH), "--only", cid], capture_output=True, text=True)
    out = r.stdout + r.stderr
    print("\n".join("  [child] " + l for l in out.splitlines() if not l.startswith("STEP ")), flush=True)
    ok = r.returncode == 0 and any(l.startswith(f"CASE {cid} ") and l.split(" -- ")[0].endswith("PASS") for l in out.splitlines())
    R.append(ok)
    print(f"CHILD {cid} rc={r.returncode} {'PASS' if ok else 'FAIL'}", flush=True)


def mirror(name, file_suffix="", file_reps=(), instr_edit=None):
    """A mirror tree (the run_lane_nlp5.sh 14(i)/(ii) form): INSTRUMENTS.txt and copies of what main() reads."""
    rnd = LEGS.parent
    m = SCRATCH / f"mirror-{name}"
    if m.exists():
        shutil.rmtree(m)
    (m / "legs").mkdir(parents=True)
    for rel in ("legs/qpdcore.py", "legs/holdout_check.py", "legs/COLUMNS-QB-row.txt", "legs/MEASURE-COLUMNS.txt",
                "tools/tasks_nlp5_x.tsv", "readings/stabe-cells.txt"):
        (m / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(rnd / rel, m / rel)
    shutil.copytree(rnd / "legs" / "interp", m / "legs" / "interp")
    src = (rnd / "legs" / "nlp5_lane_check.py").read_text()
    for a, b in file_reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    (m / "legs" / "nlp5_lane_check.py").write_text(src + file_suffix)
    it = (rnd / "INSTRUMENTS.txt").read_text()
    (m / "INSTRUMENTS.txt").write_text(instr_edit(it) if instr_edit else it)
    return m


def main_case(cid, desc, script, want_rc, regexes, out_should_exist, a, b, src_check=None):
    import re
    out = SCRATCH / f"{cid}.SOURCE.json"
    r = subprocess.run([PY, str(script), str(a), str(b), "--out", str(out)], capture_output=True, text=True)
    text = r.stdout + r.stderr
    print(f"----- case {cid}: {script} {a} {b} --out {out}")
    print("\n".join("    " + l for l in text.splitlines() if not l.startswith("STEP ")), flush=True)
    miss = [rx for rx in regexes if not re.search(rx, text, re.M)]
    ok = r.returncode == want_rc and not miss and out.exists() == out_should_exist
    if ok and src_check:
        ok = src_check(json.loads(out.read_text()))
    R.append(ok)
    print(f"CASE {cid} expect rc={want_rc} got rc={r.returncode} SOURCE.json {'written' if out.exists() else 'absent'} "
          f"missing={miss} {'PASS' if ok else 'FAIL'} -- {desc}", flush=True)


def main() -> int:
    if ONLY:
        CHILD[ONLY]()
        return 0 if all(R) and all(PRE) and R else 1
    case("n0", "identical rows on both lanes: pass, compared 5", 0, "")
    case("n1", "one counter differs on one cell", 1, "", b_kw={"edit": set_key("iterations", "99999", "SAWPATH")})
    case("n2", "a non-measure status differs", 1, "", b_kw={"edit": set_key("status", "numerical_error", "BRITGAS")})
    case("n3", "hven_pin_sha differs (exact, no exception)", 1, "", b_kw={"edit": set_key("hven_pin_sha", "0" * 40, "ACOPP118")})

    def walled_one(a, b):
        (b / "runcells2.log").write_text(" 300.1s done STEENBRD__NLP-46__default__H0 rc=124\n")
    case("n4", "a wall on one side only", 1, "", b_kw={"edit": wall("STEENBRD")}, extra=walled_one)

    def walled_both(a, b):
        for d in (a, b):
            (d / "runcells2.log").write_text(" 300.1s done STEENBRD__NLP-46__default__H0 rc=124\n")
    case("n5", "walled on both sides: not compared, still passes (compared 4)", 0, "",
         a_kw={"edit": wall("STEENBRD")}, b_kw={"edit": wall("STEENBRD")}, extra=walled_both)
    case("n6", "corpus sub-run run on the i19 binary (binary_path outside build 3eabb217)", 2, "R-PIN",
         b_kw={"prov_edit": lambda p: p.update(binary_path=json.load(open(f"{HVB}/builds/{nl.BUILD_I19}/BUILD.json"))["lane_path"])})
    case("n7", "a perturbed member label (not H0)", 2, "COUNT",
         a_kw={"tasks_edit": lambda t: [(t[0][0], t[0][1], "default+ens_member=x101", t[0][3], t[0][4])] + t[1:]})
    case("n8", "profile not PROD-R", 2, "R-PROV", a_kw={"prov_edit": lambda p: p.update(env_profile="PDIV-DIAG")})
    case("n9", "wall 3600 s instead of 300 s", 2, "R-PROV", b_kw={"prov_edit": lambda p: p.update(timeout_s="3600")})
    case("n10", "a threw=1 row (R-ERR before compare)", 1, "R-ERR", b_kw={"edit": set_key("threw", "1", "SAWPATH")})
    case("n11", "a task missing from one side", 2, "COUNT", b_kw={"tasks_edit": lambda t: t[:4]})
    case("n12", "a measure key within the R-MEASURE gate (last-digit residual) still passes", 0, "",
         b_kw={"edit": lambda n, ls: [ulp_bump(l) if l.startswith("kkt_stationarity=") else l for l in ls]})
    # ---- C763 task 1: census labels
    assert CENSUS_LABEL["SAWPATH"] == "sqp-qn", CENSUS_LABEL
    print(f"CENSUS-LABELS {CENSUS_LABEL}", flush=True)

    case("n13", "census-label non-default task: SAWPATH at sqp-qn on both lanes passes (compared 5)", 0, "")
    case("n14", "wrong label for SAWPATH (default, not its census sqp-qn) on both sides: refused", 2, "COUNT",
         a_kw={"tasks_edit": relabel("SAWPATH", "default")}, b_kw={"tasks_edit": relabel("SAWPATH", "default")})
    case("n15", "a census label of another problem on ACOPP118 (sqp-qn, census default) on both sides: refused", 2, "COUNT",
         a_kw={"tasks_edit": relabel("ACOPP118", "sqp-qn")}, b_kw={"tasks_edit": relabel("ACOPP118", "sqp-qn")})

    def with_census(text, blob_pin):
        def ex(a, b):
            c = SCRATCH / "_census" / "stabe-cells.txt"
            c.parent.mkdir(parents=True, exist_ok=True)
            c.write_text(text)
            nl.CENSUS = c
            if blob_pin:
                nl.CENSUS_BLOB = qc.git_blob(str(c))
        return ex
    real_census, real_blob = nl.CENSUS, nl.CENSUS_BLOB
    edited = real_census.read_text().replace("STAB-E NLP-46 nlp SAWPATH sqp-qn", "STAB-E NLP-46 nlp SAWPATH default")
    case("n16", "census file edited (SAWPATH default): blob pin refuses", 2, "COUNT",
         extra=with_census(edited, False))
    nl.CENSUS, nl.CENSUS_BLOB = real_census, real_blob
    case("n17", "census edited AND its blob pin moved: the tasks_nlp5_x.tsv cross-check refuses (base label sqp-qn)", 2, "COUNT",
         a_kw={"tasks_edit": relabel("SAWPATH", "default")}, b_kw={"tasks_edit": relabel("SAWPATH", "default")},
         extra=with_census(edited, True))
    nl.CENSUS, nl.CENSUS_BLOB = real_census, real_blob
    # the OLD blob on the same inputs (mutation evidence of C763 task 1: the defect, shown) -- each in a fresh process
    spawn("o13")
    spawn("o14")
    # ---- C768 task 2: one harness (RUN.prov), the HARNESS-SPLIT control, R-SELF
    case("n18", "corpus sub-run RUN.prov harness_sha = the i19 checkout's sha: refused", 2, "R-PROV",
         b_kw={"prov_edit": lambda p: p.update(harness_sha=nl.HARNESS_I19_SHA)})
    case("n19", "i19 sub-run RUN.prov harness = the i19 checkout: refused", 2, "R-PROV",
         a_kw={"prov_edit": lambda p: p.update(harness=nl.HARNESS_I19)})
    d1, s1 = fake_harness("h1", "sets/split-v1.json", "\n")
    with_cor([nl], d1, s1, lambda: case("h1", "corpus harness whose sets/split-v1.json differs from the i19 checkout's: refused",
                                        2, "HARNESS-SPLIT"))
    d2, s2 = fake_harness("h2", "schema/compare.py", "# rehearsal h2\n")
    with_cor([nl], d2, s2, lambda: case("h2", "corpus harness whose schema/compare.py (R-MEASURE) differs: refused", 2,
                                        "HARNESS-SPLIT"))
    saved = nl.HARNESS_I19_SHA
    nl.HARNESS_I19_SHA = "0" * 40
    case("h3", "the i19 sha cannot be resolved in the i19 checkout: refused", 2, "HARNESS-SPLIT")
    nl.HARNESS_I19_SHA = saved
    m = mutated("noprov", [(',\n            "harness": HARNESS_COR, "harness_sha": HARNESS_COR_SHA}', "}")])
    case("mut-prov", "MUTATION: the harness keys removed from the RUN.prov check, n18's input: NOT refused, rc 0 (guarded: n18 "
         "rc 2 R-PROV)", 0, "", b_kw={"prov_edit": lambda p: p.update(harness_sha=nl.HARNESS_I19_SHA)}, mod=m)
    spawn("mut-split")
    # ---- main() as a process: end to end with I-26, and R-SELF through mirrors
    a = make(SCRATCH / "e0" / "i19", nl.BUILD_I19)
    b = make(SCRATCH / "e0" / "cor", nl.BUILD_COR)
    cor = REAL_COR
    main_case("e0", "real tree, n0's fixtures, I-26 run: rc 0 on the corpus harness", nl.__file__, 0,
              [r"^R-SELF legs/nlp5_lane_check.py [0-9a-f]{40} ok for leg LANE-NLP5; legs/qpdcore.py [0-9a-f]{40} ok for leg LANE-NLP5$",
               r"^HARNESS-SPLIT equal at i19 56fa03fdf and corpus e80654847: sets=",
               rf"^I-26 HARNESS {cor} head={REAL_COR_SHA} sets/schema dirty=0 \| RESULT holdout_check rc=0 names=5$",
               rf"^R-MEASURE harness={cor} sha={REAL_COR_SHA}$", r"^RESULT nlp5_lane_check rc=0$"], True, a, b,
              src_check=lambda d: d["rc"] == 0 and d["counts"]["compared_cells"] == 5 and d["values"]["harness"] == REAL_COR
              and d["values"]["harness_sha"] == REAL_COR_SHA)
    import re as _re
    nlpath = lambda mm: mm / "legs" / "nlp5_lane_check.py"
    LINE = _re.compile(r"^.* legs/nlp5_lane_check\.py .*$", _re.M)
    m1 = mirror("r1", file_suffix="# rehearsal r1: one appended comment line\n")
    pre("r1-differs", nlpath(m1).read_bytes() != Path(nl.__file__).read_bytes())
    main_case("r1", "R-SELF 14(i): the file with one appended comment line (blob mismatch): rc 2, no SOURCE.json", nlpath(m1), 2,
              [r"^R-SELF legs/nlp5_lane_check.py blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS.txt line for leg LANE-NLP5",
               r"^RESULT nlp5_lane_check rc=2 R-SELF \(no SOURCE.json written\)$"], False, a, b)
    m2 = mirror("r2", instr_edit=lambda t: LINE.sub("# (line removed: rehearsal r2)", t))
    pre("r2-removed", "legs/nlp5_lane_check.py" not in (m2 / "INSTRUMENTS.txt").read_text().replace("# (line removed", "")
        and len(LINE.findall((LEGS.parent / "INSTRUMENTS.txt").read_text())) >= 1)
    main_case("r2", "R-SELF 14(ii): INSTRUMENTS.txt without the file's line: rc 2, no SOURCE.json", nlpath(m2), 2,
              [r"^R-SELF INSTRUMENTS.txt has no blob line for legs/nlp5_lane_check.py$"], False, a, b)
    cur = qc.git_blob(nl.__file__)
    m3 = mirror("r3", instr_edit=lambda t: t.replace(f"{cur} legs/nlp5_lane_check.py legs={{LANE-NLP5}}",
                                                     f"{cur} legs/nlp5_lane_check.py legs={{G6}}"))
    pre("r3-rescoped", f"{cur} legs/nlp5_lane_check.py legs={{G6}}" in (m3 / "INSTRUMENTS.txt").read_text())
    main_case("r3", "R-SELF: the file's line scoped to another leg: rc 2", nlpath(m3), 2,
              [r"^R-SELF no INSTRUMENTS.txt line for legs/nlp5_lane_check.py covers leg LANE-NLP5"], False, a, b)
    m4 = mirror("r4", instr_edit=lambda t: t + f"#   rehearsal r4 | duplicate | {cur} legs/nlp5_lane_check.py legs={{LANE-NLP5}} |\n")
    pre("r4-dup", (m4 / "INSTRUMENTS.txt").read_text().count(f"{cur} legs/nlp5_lane_check.py legs={{LANE-NLP5}}") == 2)
    main_case("r4", "R-SELF: two lines covering LANE-NLP5: rc 2 (ambiguous)", nlpath(m4), 2,
              [r"^R-SELF 2 INSTRUMENTS.txt lines for legs/nlp5_lane_check.py cover leg LANE-NLP5"], False, a, b)
    core = qc.git_blob(qc.__file__)
    m5 = mirror("r5", instr_edit=lambda t: t.replace(f"{core} legs/qpdcore.py legs={{LANE-NLP5}}",
                                                     f"{core} legs/qpdcore.py legs={{REHEARSAL-NONE}}"))
    pre("r5-rescoped", f"{core} legs/qpdcore.py legs={{REHEARSAL-NONE}}" in (m5 / "INSTRUMENTS.txt").read_text())
    main_case("r5", "R-SELF of the I-3 core: its LANE-NLP5 line re-scoped away: rc 2", nlpath(m5), 2,
              [r"^R-SELF no INSTRUMENTS.txt line for legs/qpdcore.py covers leg LANE-NLP5"], False, a, b)
    mm = mirror("mut-rself", file_suffix="# rehearsal r1: one appended comment line\n",
                file_reps=[("        blob = rself()", "        blob = qc.git_blob(SELF_PATH)")])
    main_case("mut-rself", "MUTATION: the rself() call removed, r1's input (blob mismatch): NOT refused, rc 0 and a passing "
              "SOURCE.json from an undeclared file (guarded: r1 rc 2 R-SELF)", nlpath(mm), 0,
              [r"^RESULT nlp5_lane_check rc=0$"], True, a, b)
    n = sum(R)
    rc = 0 if n == len(R) and all(PRE) else 1
    print(f"RESULT rehearse_nlp5_lane rc={rc} cases={len(R)} pass={n} preconditions={sum(PRE)}/{len(PRE)} "
          f"(synthetic, never evidence; I-26 runs in e0 and r*/mut-rself; its own LANE-NLP5 rehearsal is run_kit_legs.sh LANE-NLP5)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
