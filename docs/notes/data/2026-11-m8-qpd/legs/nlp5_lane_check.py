#!/usr/bin/env python3
"""QPD owed instrument `legs/nlp5_lane_check.py` -- precondition LANE-NLP5, the unperturbed cross-lane check
(DECLARATION-QPD-EXEC A-6; round.toml [[precondition]] LANE-NLP5, kind external, nonvac compared_cells).

    nlp5_lane_check.py <i19-subrun> <corpus-subrun> --out SOURCE.json      (pinned interpreter; PYTHONPATH = the kit export)

The two sub-runs are I-25 (legs/runcells_qpd.sh, its LANE-NLP5 table) runs of the five NLP5 cells at H0 -- each problem at
exactly its census label (A-6: "their census labels"), with no ens_member / x0_perturb_* key, budget_facts 250000, wall 300 s,
profile PROD-R -- on QB's two lane builds:
i19 41e9bd90f0a03ecf (BINARIES-extra.txt) and corpus 3eabb21723212e26 (store BINARIES.json).  Checks, in order:
  file level: RUN.prov binary_id = QB, env_profile = PROD-R, timeout_s = 300, mkl/omp threads 1, binary_path inside the
      expected build directory and re-hashing to binary_sha256, tasks.tsv hashing to tasks_sha256; tasks = exactly the five
      NLP5 problems (tools/tasks_nlp5_x.tsv) at H0, the same task set on both sides; I-26 (legs/holdout_check.py) on the rows;
      the census label of each problem is read from the committed census readings/stabe-cells.txt (blob ec8bc88e, the
      `STAB-E NLP-46` lines; DECL:360), cross-checked against the base label (text before the first `+`) of every line of
      tools/tasks_nlp5_x.tsv for that problem; a task whose label is not exactly its problem's census label is refused
      (rc 2 COUNT).  (Blob ae76805d accepted only the label `default`, which refuses SAWPATH at its census label sqp-qn.)
  rows (legs/qpdcore.py, the I-3 .row rules): the kit's .row parser, R-SCHEMA (COLUMNS-QB-row.txt), PARSE, R-ERR (wall first),
      REL-CNT;
  compare (per task, R-WALL first): both reached -> every key exact (hven_pin_sha included: equal by construction, both
      builds are f02e11035) except the measure keys, which go by the harness R-MEASURE gate (legs/MEASURE-COLUMNS.txt);
      a wall on one side only = a difference; walled on both = not compared.
Writes SOURCE.json (`hvb-external/1`): rc 0 iff no difference, no one-sided wall and compared_cells >= 1; rc 1 on a difference
or a one-sided wall; on any refusal rc = that refusal's rc (2, or 1 for R-ERR) -- ALWAYS written, so `hvb precondition record
LANE-NLP5` records passed = false for anything but a clean pass.  Exit code = the result's rc.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

LEGS = Path(__file__).resolve().parent
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                  # noqa: E402

KIT = os.environ.get("HVB_KIT", "/home/ghecht/hvb-data/kits/kit-p5-qpd-f5a8437")
BUILD_I19 = "41e9bd90f0a03ecf"
BUILD_COR = "3eabb21723212e26"
TASKS_NLP5 = LEGS.parent / "tools" / "tasks_nlp5_x.tsv"
TASKS_NLP5_BLOB = "a2508b8b"
FACTS = "250000"
WALL = "300"
CENSUS = LEGS.parent / "readings" / "stabe-cells.txt"
CENSUS_BLOB = "ec8bc88eae015e4de7c1fde27d6ddf9118a8a877"


def sha(p) -> str:
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def nlp5_problems() -> list[str]:
    if not qc.git_blob(str(TASKS_NLP5)).startswith(TASKS_NLP5_BLOB):
        raise qc.Stop("COUNT", f"tools/tasks_nlp5_x.tsv is not blob {TASKS_NLP5_BLOB}")
    probs = sorted({l.split("\t")[1] for l in open(TASKS_NLP5) if l.strip() and not l.startswith("#")})
    if len(probs) != 5:
        raise qc.Stop("COUNT", f"tools/tasks_nlp5_x.tsv names {len(probs)} problems, not 5")
    return probs


def census_labels(probs: list[str]) -> dict[str, str]:
    """{problem: census label} for the five NLP5 problems, from the census's `STAB-E NLP-46 nlp <problem> <label> ...` lines,
    cross-checked against tools/tasks_nlp5_x.tsv's base labels.  Any disagreement or gap is rc 2 COUNT."""
    if qc.git_blob(str(CENSUS)) != CENSUS_BLOB:
        raise qc.Stop("COUNT", f"readings/stabe-cells.txt is not blob {CENSUS_BLOB}")
    lab: dict[str, str] = {}
    for line in open(CENSUS):
        f = line.split()
        if len(f) >= 5 and f[0] == "STAB-E" and f[1] == "NLP-46":
            if f[3] in lab:
                raise qc.Stop("COUNT", f"census names {f[3]} twice among the STAB-E NLP-46 lines")
            lab[f[3]] = f[4]
    if sorted(lab) != probs:
        raise qc.Stop("COUNT", f"census STAB-E NLP-46 problems {sorted(lab)} != the five NLP5 problems {probs}")
    for p, l in lab.items():
        if not l or "+" in l or "ens_member" in l or "x0_perturb" in l:
            raise qc.Stop("COUNT", f"census label {l!r} of {p} is not a bare H0 label")
    for line in open(TASKS_NLP5):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if f[2].split("+", 1)[0] != lab[f[1]]:
            raise qc.Stop("COUNT", f"tools/tasks_nlp5_x.tsv {f[0]}: base label {f[2].split('+', 1)[0]!r} != census label "
                                   f"{lab[f[1]]!r} of {f[1]}")
    return lab


def file_level(sub, build_id: str, probs: list[str], hvb_data: str) -> None:
    p = sub.prov
    want = {"binary_id": "QB", "env_profile": "PROD-R", "timeout_s": WALL, "mkl_num_threads": "1", "omp_num_threads": "1"}
    for k, v in want.items():
        if p.get(k) != v:
            raise qc.Stop("R-PROV", f"{sub.path}: RUN.prov {k}={p.get(k)!r}, expected {v}")
    bdir = os.path.realpath(os.path.join(hvb_data, "builds", build_id))
    bp = os.path.realpath(p.get("binary_path", ""))
    if not bp.startswith(bdir + os.sep) or not os.path.isfile(bp):
        raise qc.Stop("R-PIN", f"{sub.path}: binary_path {p.get('binary_path')} is not inside build {build_id}")
    if sha(bp) != p.get("binary_sha256"):
        raise qc.Stop("R-PIN", f"{sub.path}: {bp} does not hash to RUN.prov binary_sha256")
    if sha(os.path.join(sub.path, "tasks.tsv")) != p.get("tasks_sha256"):
        raise qc.Stop("COUNT", f"{sub.path}: tasks.tsv does not hash to RUN.prov tasks_sha256")
    labels = census_labels(probs)
    seen = []
    for name, f in sub.tasks:
        if len(f) < 4 or f[1] not in labels or f[2] != labels[f[1]] or f[3] != FACTS:
            raise qc.Stop("COUNT", f"{sub.path}: task {name} is not an H0 cell at its census label (label "
                                   f"{f[2] if len(f) > 2 else None!r}, census {labels.get(f[1]) if len(f) > 1 else None!r}, "
                                   f"facts {f[3] if len(f) > 3 else None!r})")
        seen.append(f[1])
    if sorted(seen) != probs:
        raise qc.Stop("COUNT", f"{sub.path}: tasks {sorted(seen)} != the five NLP5 problems {probs}")
    if set(sub.rows) != {n for n, _ in sub.tasks}:
        raise qc.Stop("COUNT", f"{sub.path}: .row set != task set")


def rows(sub) -> dict:
    qc.parse_rows(sub, KIT)
    return sub


def checked(sub) -> dict:
    qc.schema(sub)
    qc.parse_check(sub)
    cls = qc.r_err(sub)
    qc.rel_cnt(sub, cls)
    return cls


def compare(a, ca: dict, b, cb: dict, agree, measure_keys) -> tuple[dict, list[str]]:
    by_a = {n: sub_key(a, n) for n in a.rows}
    by_b = {sub_key(b, n): n for n in b.rows}
    counts = {"compared_cells": 0, "differing": 0, "one_side_walls": 0, "both_walls": 0, "cells": len(by_a)}
    lines = []
    if set(by_a.values()) != set(by_b):
        raise qc.Stop("COUNT", "the two sub-runs do not hold the same (problem, label) cells")
    for na, k in sorted(by_a.items()):
        nb = by_b[k]
        sa, sb = ca[na], cb[nb]
        if sa == "wall" and sb == "wall":
            counts["both_walls"] += 1
            lines.append(f"BOTH-WALL {k}")
            continue
        if (sa == "wall") != (sb == "wall"):
            counts["one_side_walls"] += 1
            lines.append(f"ONE-WALL {k} i19={sa} corpus={sb}")
            continue
        ka, kb = a.rows[na][1], b.rows[nb][1]
        diffs = []
        for key in sorted(set(ka) | set(kb)):
            x, y = ka.get(key), kb.get(key)
            if x == y:
                continue
            if x is None or y is None:
                diffs.append(f"{key} present on one side only")
            elif qc.is_measure_key(key, measure_keys) and agree(x, y):
                continue
            else:
                diffs.append(f"{key}: {x!r} vs {y!r}")
        counts["compared_cells"] += 1
        if diffs:
            counts["differing"] += 1
            lines.append(f"DIFF {k} " + "; ".join(diffs[:5]))
        else:
            lines.append(f"SAME {k}")
    return counts, lines


def sub_key(sub, name):
    kv = sub.rows[name][1]
    return (kv.get("problem"), kv.get("options_label"))


def run(a_dir: str, b_dir: str, hvb_data: str, *, holdout: bool = True) -> tuple[int, dict, list[str], str]:
    probs = nlp5_problems()
    subs = []
    for d, bid in ((a_dir, BUILD_I19), (b_dir, BUILD_COR)):
        s = qc.SubRun(d)
        rows(s)
        file_level(s, bid, probs, hvb_data)
        if holdout:
            import subprocess
            hc = subprocess.run([sys.executable, str(LEGS / "holdout_check.py"), "--leg", "LANE-NLP5", "--harness", qc.HARNESS,
                                 "--harness-sha", qc.HARNESS_SHA, "--rows", s.path, "--task-file",
                                 os.path.join(s.path, "tasks.tsv")], capture_output=True, text=True)
            if hc.returncode != 0:
                raise qc.Stop("HOLDOUT", f"{s.path}: I-26 rc {hc.returncode}: {hc.stdout.strip()[-200:]}")
        subs.append((s, checked(s)))
    agree, mkeys = qc.measures_agree()
    counts, lines = compare(subs[0][0], subs[0][1], subs[1][0], subs[1][1], agree, mkeys)
    rc = 0 if counts["differing"] == 0 and counts["one_side_walls"] == 0 and counts["compared_cells"] >= 1 else 1
    if rc == 0 and counts["compared_cells"] < 1:
        rc = 3
    return rc, counts, lines, ""


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("i19")
    ap.add_argument("corpus")
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv[1:])
    hvb_data = os.environ["HVB_DATA"]
    try:
        rc, counts, lines, tok = run(a.i19, a.corpus, hvb_data)
    except qc.Stop as s:
        rc, counts, lines, tok = (s.rc if getattr(s, "rc", None) else 2), {"compared_cells": 0}, [f"{s.token} {s.msg}"], s.token
    for ln in lines:
        print(ln)
    doc = {"format": "hvb-external/1", "rc": int(rc), "counts": {k: int(v) for k, v in counts.items()},
           "values": {"instrument": "legs/nlp5_lane_check.py", "instrument_blob": qc.git_blob(__file__), "token": tok or "",
                      "build_i19": BUILD_I19, "build_corpus": BUILD_COR, "utc": qc.utcnow()},
           "inputs": [{"path": os.path.abspath(d), "run_prov_sha256": sha(os.path.join(d, "RUN.prov"))}
                      for d in (a.i19, a.corpus) if os.path.isfile(os.path.join(d, "RUN.prov"))]}
    out = Path(a.out)
    if out.exists():
        print(f"RESULT nlp5_lane_check rc=2 EXISTS {out}")
        return 2
    out.write_text(json.dumps(doc, sort_keys=True, indent=1) + "\n")
    print(f"LANE-NLP5 rc={rc} counts={doc['counts']} out={out} sha256={sha(out)}")
    print(f"RESULT nlp5_lane_check rc={rc}{' ' + tok if tok else ''}")
    return int(rc)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
