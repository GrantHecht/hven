#!/usr/bin/env python3
"""Rehearsal / mutation cases of legs/nlp5_lane_check.py (DECLARATION-QPD-EXEC A-6).

    rehearse_nlp5_lane.py <scratch-dir>          (pinned interpreter; PYTHONPATH = the kit export; HVB_DATA set)

Fixture sub-runs (synthetic, never evidence): RUN.prov / tasks.tsv for the five NLP5 problems at H0 against QB's two real
lane binaries (i19 41e9bd90f0a03ecf, corpus 3eabb21723212e26; re-hashed), and .row files built from the committed G-13 spike
row legs/spike-g13/i19-at-i19/ACOPP30__default__H0.row with the echo lines set to each problem.  Each case removes one
guarded property and requires the documented rc / token.  I-26 (holdout_check.py --leg LANE-NLP5) is NOT rehearsed here: it
needs a LANE-NLP5 line in INSTRUMENTS.txt (held while the kit rehearsal runs); its own D-13 rehearsal is owed with that line.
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
HVB = os.environ["HVB_DATA"]
SPIKE = LEGS / "spike-g13" / "i19-at-i19" / "ACOPP30__default__H0.row"
R: list[bool] = []


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def make(d: Path, build: str, edit=None, prov_edit=None, tasks_edit=None):
    if d.exists():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    probs = nl.nlp5_problems()
    tasks = [(f"{p}__NLP-46__default__H0", p, "default", nl.FACTS, "-") for p in probs]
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
            "mkl_num_threads": "1", "omp_num_threads": "1"}
    if prov_edit:
        prov_edit(prov)
    (d / "RUN.prov").write_text("".join(f"{k}={v}\n" for k, v in prov.items()))
    return d


def case(cid, desc, want_rc, want_tok, a_kw=None, b_kw=None, extra=None):
    a = make(SCRATCH / cid / "i19", nl.BUILD_I19, **(a_kw or {}))
    b = make(SCRATCH / cid / "cor", nl.BUILD_COR, **(b_kw or {}))
    if extra:
        extra(a, b)
    try:
        rc, counts, lines, tok = nl.run(str(a), str(b), HVB, holdout=False)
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


def main() -> int:
    import contextlib, io
    sink = io.StringIO()
    with contextlib.redirect_stdout(sink):
        pass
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
    n = sum(R)
    rc = 0 if n == len(R) else 1
    print(f"RESULT rehearse_nlp5_lane rc={rc} cases={len(R)} pass={n} (synthetic, never evidence; I-26 not rehearsed here)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
