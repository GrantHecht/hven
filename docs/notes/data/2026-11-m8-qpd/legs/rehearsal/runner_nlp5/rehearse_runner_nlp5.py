#!/usr/bin/env python3
"""Rehearsal / mutation cases of legs/runner_nlp5_check.py (DECLARATION-QPD-EXEC-ADD1 A-9; settler ruling C782).

    HVB_DATA=$HVB_DATA/tmp/qpd-x-add1/data  $HVB_DATA/venvs/kit-p5/bin/python  rehearse_runner_nlp5.py <scratch-dir>
    (run with the scratch data root's own interpreter path, <HVB_DATA>/venvs/kit-p5/bin/python, so qpdcore.start's
    INTERP check sees the pinned path under the data root it is given; no PYTHONPATH: the kit is put on sys.path from the
    data root's kits/ link, as qpdcore.start does)

ONLY ACOPP30__default__H0, QB arm, the existing artifacts (no solve): the I-25 sub-run of the ROW-MAP derivation
($HVB_DATA/tmp/qpd-x-add1/i25/PROD-R; I-25 REHEARSAL-QC rq-corpus on build 3eabb217; its committed copy is legs/add1/i25/) and
kit leg K1 of the UNGOVERNED scratch round legs/add1/round.toml (store $HVB_DATA/tmp/qpd-x-add1/data/stores/2026-12-qpd-add1).
The round store 2026-12-qpd-x and the pilot store are never opened for writing; no row is produced.

Case forms (synthetic, never evidence):
  in-process   run() of the checker's REHEARSAL profile (1 cell, kit member m0, I-25 member H0, kit leg K1) on a fixture copy
               of the I-25 sub-run (RUN.prov, tasks.tsv, runcells2.log, the .row; edits applied to the copy, tasks_sha256
               recomputed when tasks.tsv is edited), I-26 not run (it runs in the main() cases).  Kit-side cases inject at
               the documented seam `kit_hook` (a function applied to the loaded Kit before any rule reads it): the kit's
               sealed store is never edited.
  main()       the checker as a process: e0 rehearsal end to end with I-26 (the RESULT line names the mode); e1-e3 the mode
               switch; r1-r5 R-SELF in MIRROR trees (INSTRUMENTS.txt + the files the checker reads, copied).
  verify       `runner_nlp5_check.py verify` as a process with HVB_DATA = a FIXTURE data root F (links to the real
               venvs/kits/builds/decoded/sources; stores/2026-12-qpd-x/legs/H5 = a COPY of K1's leg directory; rows/
               2026-12-qpd-x/H5R/PROD-R = five synthetic x101 .row files, the ACOPP30 row's bytes under the five H5R task
               names, with RUN.prov/tasks.tsv/runcells2.log) and a FORGED governed-shaped SOURCE.json whose input hashes are
               computed by the checker's own bindings() on F: it exercises verify's checks only (mode, params, rc, blobs,
               config, kit tree, locations, input hashes) -- a governed result cannot be produced before H5 exists.
  mutations    the CURRENT checker source with one guard removed (exact text replacement, asserted to occur once), loaded as a
               module (in-process) or written into a mirror (main()/verify): each must give the WRONG outcome (a pass where the
               guarded case fails) on the guarded case's own input, or -- where the guard is backed by a later layer -- the
               outcome of that layer, with the layers removed together giving the wrong pass.
"""
from __future__ import annotations

import dataclasses
import hashlib
import importlib.util
import json
import math
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEGS = HERE.parent.parent
ROUND = LEGS.parent
SD = os.environ["HVB_DATA"]
KIT_ROOT = os.path.join(SD, "kits", "kit-p6b-qpd-1a1a0c1")
sys.path.insert(0, KIT_ROOT)
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                    # noqa: E402
import runner_nlp5_check as rc_mod                      # noqa: E402

SCRATCH = Path(sys.argv[1]).resolve()
SRC = "/home/ghecht/hvb-data/tmp/qpd-x-add1/i25/PROD-R"
TASK = "ACOPP30__default__H0"
PY = sys.executable
R: list[bool] = []
PRE: list[bool] = []
RCS: dict[str, tuple] = {}


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def pre(pid, ok):
    PRE.append(bool(ok))
    print(f"PRECONDITION {'ok' if ok else 'FAIL'} {pid}", flush=True)


# ------------------------------------------------------------------------------------------------ fixtures
def make(name, row_edit=None, prov_edit=None, tasks_edit=None, extra=None, log=None):
    d = SCRATCH / "fx" / name
    if d.exists():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    tasks = Path(SRC, "tasks.tsv").read_text().splitlines()
    if tasks_edit:
        tasks = tasks_edit(tasks)
    (d / "tasks.tsv").write_text("".join(t + "\n" for t in tasks))
    (d / "runcells2.log").write_text(log if log is not None else Path(SRC, "runcells2.log").read_text())
    lines = Path(SRC, f"{TASK}.row").read_text().splitlines()
    rname = TASK
    if row_edit:
        out = row_edit(lines)
        if isinstance(out, tuple):
            rname, lines = out
        else:
            lines = out
    if lines is not None:
        (d / f"{rname}.row").write_text("\n".join(lines) + "\n")
    prov = [l.split("=", 1) for l in Path(SRC, "RUN.prov").read_text().splitlines()]
    prov = [[k, sha(d / "tasks.tsv")] if k == "tasks_sha256" else [k, v] for k, v in prov]
    if prov_edit:
        prov = prov_edit(prov)
    (d / "RUN.prov").write_text("".join(f"{k}={v}\n" for k, v in prov))
    if extra:
        extra(d)
    return str(d)


def set_key(key, val):
    return lambda ls: [(f"{key}={val}" if l.startswith(key + "=") else l) for l in ls]


def set_prov(key, val):
    return lambda pv: [[k, val] if k == key else [k, v] for k, v in pv]


def wall_row(ls):
    return [l for l in ls if l.split("=", 1)[0] in ("CELL_BEGIN", "problem", "problem_set", "options_label")]


def ulp(line, n=1):
    k, v = line.split("=", 1)
    x = float(v)
    for _ in range(n):
        x = math.nextafter(x, math.inf)
    return f"{k}={repr(x)}"


# kit hooks (the seam: applied to the loaded Kit before any rule reads it)
def kit_results(**vals):
    def f(kit):
        c = kit.cells[0]
        r = dict(c.results); r.update(vals)
        return dataclasses.replace(kit, cells=[dataclasses.replace(c, results=r)] + kit.cells[1:])
    return f


def kit_counter(name, val):
    def f(kit):
        c = kit.cells[0]
        r = dict(c.counters); r[name] = val
        return dataclasses.replace(kit, cells=[dataclasses.replace(c, counters=r)] + kit.cells[1:])
    return f


def kit_cell(**kw):
    def f(kit):
        return dataclasses.replace(kit, cells=[dataclasses.replace(kit.cells[0], **kw)] + kit.cells[1:])
    return f


def kit_wall(confirmed):
    return kit_cell(wall=True, confirmed=confirmed, results={}, counters={})


def kit_dup(kit):
    return dataclasses.replace(kit, cells=kit.cells + [kit.cells[0]])


def kit_drop(kit):
    return dataclasses.replace(kit, cells=[])


def kit_arm(key, val):
    def f(kit):
        m = json.loads(json.dumps(kit.manifest))
        m["arms"]["QB"][key] = val
        return dataclasses.replace(kit, manifest=m)
    return f


def kit_exc(kit):
    return dataclasses.replace(kit, exception_cell_ids=frozenset({kit.cells[0].cell_id}))


def chain(*fs):
    def f(kit):
        for g in fs:
            kit = g(kit)
        return kit
    return f


# ------------------------------------------------------------------------------------------------ in-process cases
def mutated(name, reps):
    src = Path(rc_mod.__file__).read_text()
    for a, b in reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    d = SCRATCH / "_mut"
    d.mkdir(parents=True, exist_ok=True)
    f = d / f"runner_nlp5_check_{name}.py"
    f.write_text(src)
    spec = importlib.util.spec_from_file_location(f"runner_nlp5_check_{name}", f)
    m = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = m                          # dataclasses resolve their module through sys.modules
    spec.loader.exec_module(m)
    m.LEGS, m.ROUND, m.ROWMAP, m.ROUND_TOML, m.CENSUS = rc_mod.LEGS, rc_mod.ROUND, rc_mod.ROWMAP, rc_mod.ROUND_TOML, rc_mod.CENSUS
    m.INSTR = rc_mod.INSTR
    print(f"MUTANT {name} {f} blob {qc.git_blob(str(f))} (current blob {qc.git_blob(rc_mod.__file__)})", flush=True)
    return m


def run_case(cid, desc, want_rc, want_tok, fx, hook=None, mod=None, setup=None, teardown=None, line_rx=None):
    m = mod or rc_mod
    if setup:
        setup(m)
    try:
        r, counts, lines, tok, _v, _i = m.run(m.REHEARSAL, fx, SD, KIT_ROOT, holdout=False, kit_hook=hook)
    except qc.Stop as s:
        r, counts, lines, tok = (s.rc or 2), {}, [f"{s.token} {s.msg}"], s.token
    finally:
        if teardown:
            teardown(m)
    ok = r == want_rc and (want_tok is None or tok == want_tok) and (line_rx is None or any(re.search(line_rx, l) for l in lines))
    R.append(ok)
    RCS[cid] = (r, tok)
    show = [l for l in lines if not l.startswith("SAME")][:3] or lines[:1]
    print(f"CASE {cid} expect rc={want_rc}{' ' + want_tok if want_tok else ''} got rc={r}{' ' + tok if tok else ''} "
          f"{'PASS' if ok else 'FAIL'} -- {desc}", flush=True)
    for l in show:
        print(f"    | {l[:230]}", flush=True)


def mut_case(cid, desc, guarded, want_rc, fx, hook=None, mod=None, setup=None, teardown=None):
    """A mutation case: the guard-removed module on the guarded case's input must give want_rc (the wrong outcome), and that
    must differ from the guarded outcome."""
    run_case(cid, desc, want_rc, None, fx, hook=hook, mod=mod, setup=setup, teardown=teardown)
    g = RCS.get(guarded)
    differ = g is not None and RCS[cid][0] != g[0]
    R.append(differ)
    print(f"MUT {cid} {'PASS' if differ else 'FAIL'}: guard removed rc={RCS[cid][0]} vs guarded {guarded} rc={g[0] if g else '?'}"
          f"{'' if differ else ' (the guard does not bind) -- STOP'}", flush=True)


# ------------------------------------------------------------------------------------------------ main()/verify processes
def proc(cid, desc, argv, want_rc, regexes, *, env_root=SD, script=None, out=None, out_should_exist=None, src_check=None):
    py = os.path.join(env_root, "venvs", "kit-p5", "bin", "python")
    env = dict(os.environ, HVB_DATA=env_root, TMPDIR=str(SCRATCH / "tmp"), MKL_NUM_THREADS="1", OMP_NUM_THREADS="1")
    env.pop("PYTHONPATH", None)
    r = subprocess.run([py, str(script or rc_mod.__file__)] + argv, capture_output=True, text=True, env=env, cwd=str(SCRATCH))
    text = r.stdout + r.stderr
    print(f"----- case {cid}: {' '.join(argv)} (HVB_DATA={env_root})")
    print("\n".join("    " + l[:260] for l in text.splitlines() if not l.startswith("STEP ")), flush=True)
    miss = [rx for rx in regexes if not re.search(rx, text, re.M)]
    ok = r.returncode == want_rc and not miss
    if out_should_exist is not None:
        ok = ok and Path(out).exists() == out_should_exist
    if ok and src_check:
        ok = bool(src_check(json.loads(Path(out).read_text())))
    R.append(ok)
    RCS[cid] = (r.returncode, "")
    print(f"CASE {cid} expect rc={want_rc} got rc={r.returncode} missing={miss} {'PASS' if ok else 'FAIL'} -- {desc}", flush=True)
    return text


def mirror(name, file_reps=(), file_suffix="", instr_edit=None, retag=False):
    m = SCRATCH / f"mirror-{name}"
    if m.exists():
        shutil.rmtree(m)
    (m / "legs").mkdir(parents=True)
    for rel in ("round.toml", "legs/qpdcore.py", "legs/holdout_check.py", "legs/COLUMNS-QB-row.txt", "legs/MEASURE-COLUMNS.txt",
                "legs/ROW-MAP.txt", "legs/TOPOLOGY.txt", "tools/tasks_nlp5_x.tsv", "readings/stabe-cells.txt",
                "legs/rehearsal/i25x/tasks_rehearsal_qc.tsv", "legs/add1/round.toml"):
        (m / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROUND / rel, m / rel)
    for d in ("legs/interp", "legs/add1/corpora"):
        shutil.copytree(ROUND / d, m / d)
    src = Path(rc_mod.__file__).read_text()
    for a, b in file_reps:
        assert src.count(a) == 1, (name, a)
        src = src.replace(a, b)
    (m / "legs" / "runner_nlp5_check.py").write_text(src + file_suffix)
    it = (ROUND / "INSTRUMENTS.txt").read_text()
    if retag:                                           # the line re-pointed at the mutant's blob (isolates the mutated guard)
        cur, new = qc.git_blob(rc_mod.__file__), qc.git_blob(str(m / "legs" / "runner_nlp5_check.py"))
        a = f"{cur} legs/runner_nlp5_check.py legs={{RUNNER-NLP5,H5R,G6,STAB}}"
        assert it.count(a) == 1
        it = it.replace(a, f"{new} legs/runner_nlp5_check.py legs={{RUNNER-NLP5,H5R,G6,STAB}}")
    (m / "INSTRUMENTS.txt").write_text(instr_edit(it) if instr_edit else it)
    return m


def fixture_root():
    """F: a fixture data root for verify (see the module docstring).  Returns (F, rows dir, H5 leg dir)."""
    F = SCRATCH / "F"
    if F.exists():
        subprocess.run(["chmod", "-R", "u+w", str(F / "stores")], check=False)
        shutil.rmtree(F)
    F.mkdir()
    for d in ("venvs", "kits", "builds", "decoded", "sources"):
        os.symlink(f"/home/ghecht/hvb-data/{d}", F / d)
    leg = F / "stores" / "2026-12-qpd-x" / "legs" / "H5"
    shutil.copytree(Path(SD) / "stores" / "2026-12-qpd-add1" / "legs" / "K1", leg, symlinks=False)
    subprocess.run(["chmod", "-R", "u+w", str(leg)], check=True)          # the copy only: the kit store keeps its modes
    rows = F / "rows" / "2026-12-qpd-x" / "H5R" / "PROD-R"
    rows.mkdir(parents=True)
    h5r = [l for l in (ROUND / "tools" / "tasks_nlp5_x.tsv").read_text().splitlines() if l.split("\t")[0].endswith("__x101")]
    (rows / "tasks.tsv").write_text("".join(l + "\n" for l in h5r))
    (rows / "runcells2.log").write_text("".join(f"     1.0s done {l.split(chr(9))[0]} rc=0\n" for l in h5r))
    body = Path(SRC, f"{TASK}.row").read_bytes()
    for l in h5r:
        (rows / f"{l.split(chr(9))[0]}.row").write_bytes(body)
    (rows / "RUN.prov").write_text("format=qpd-run-prov/1\nleg=H5R\nrun=h5r\nnote=FIXTURE (synthetic, never evidence)\n")
    return F, rows, leg


def forge(F, rows, leg, path, **over):
    """A governed-shaped SOURCE.json for verify (FORGED synthetic fixture), inputs hashed by the checker's own bindings()."""
    from hvb.config.load import load_round
    from hvb.guard.self import kit_identity
    from hvb.config.load import kit_root
    doc = {"format": rc_mod.FORMAT, "rc": 0, "counts": {"cells": 5, "compared_cells": 5, "differing_cells": 0, "differences": 0,
                                                     "one_side_walls": 0, "both_walls": 0, "traced_violations": 0},
           "values": {"instrument": rc_mod.SELF_REL, "instrument_blob": qc.git_blob(rc_mod.__file__),
                      "core_blob": qc.git_blob(qc.__file__), "kit_tree": kit_identity(kit_root()).tree,
                      "config_sha256": load_round(rc_mod.ROUND_TOML).config_sha256, "mode": "governed",
                      "params": rc_mod.GOVERNED.params(), "token": "", "build": rc_mod.BUILD,
                      "rowmap_blob": qc.git_blob(str(rc_mod.ROWMAP)), "note": "FORGED synthetic fixture for verify"},
           "inputs": rc_mod.bindings(str(leg), "H5", str(rows))}
    for k, v in over.items():
        sect, key = k.split("__")
        if sect == "top":
            doc[key] = v
        else:
            doc[sect][key] = v
    Path(path).write_text(json.dumps(doc, sort_keys=True, indent=1) + "\n")
    return path


# ------------------------------------------------------------------------------------------------ the cases
def main() -> int:
    (SCRATCH / "tmp").mkdir(parents=True, exist_ok=True)
    pre("source-sub-run", Path(SRC, f"{TASK}.row").is_file() and sha(Path(SRC, f"{TASK}.row")) == sha(LEGS / "add1" / "i25" / f"{TASK}.row"))
    pre("profiles", rc_mod.GOVERNED.cells == 5 and rc_mod.GOVERNED.kit_member == "x101" and rc_mod.REHEARSAL.cells == 1)
    c0 = make("c0")
    run_case("c0", "clean: ACOPP30 H0 I-25 .row vs kit K1 row, 317 compared columns agree, traced 1/0", 0, "", c0,
             line_rx=r"^SAME 1 cells x 317 columns")
    # ---- differences
    c1 = make("c1", row_edit=set_key("side.qp_minor_iters", "483"))
    run_case("c1", "a counter changed on the I-25 side (side.qp_minor_iters 482 -> 483)", 1, "", c1,
             line_rx=r"^DIFF ACOPP30/default/m0 counters\.qp_minor_iters 483 != 482$")
    run_case("c1k", "a counter changed on the kit side (counters.qp_minor_iters -> 481)", 1, "", c0, hook=kit_counter("qp_minor_iters", "481"),
             line_rx=r"^DIFF .* counters\.qp_minor_iters 482 != 481$")
    c2 = make("c2", row_edit=set_key("status", "max_iter"))
    run_case("c2", "a status changed on the I-25 side (optimal -> max_iter)", 1, "", c2, line_rx=r"^DIFF .* status max_iter != optimal$")
    run_case("c2k", "a status changed on the kit side (status -> max_iter)", 1, "", c0, hook=kit_results(status="max_iter"),
             line_rx=r"^DIFF .* status optimal != max_iter$")
    c3 = make("c3", row_edit=set_key("traced", "0"))
    run_case("c3", "traced 0 on the I-25 side", 1, "", c3, line_rx=r"^TRACED ACOPP30__default__H0\.row traced='0'")
    run_case("c4", "traced 1 on the kit side", 1, "", c0, hook=kit_results(traced="1"), line_rx=r"^TRACED kit .* traced='1'")
    run_case("c5", "CONTROL: an excluded column changed on the kit side (wall_s, budget_wall_s, cell_id): still rc 0", 0, "", c0,
             hook=kit_results(wall_s="99.9", budget_wall_s="1.0", cell_id="x"))
    c5b = make("c5b", row_edit=set_key("source_path", "elsewhere/ACOPP30.SIF"))
    run_case("c5b", "CONTROL: a `none` key changed on the I-25 side (source_path): still rc 0", 0, "", c5b)
    c14 = make("c14", row_edit=lambda ls: [ulp(l) if l.startswith("kkt_stationarity=") else l for l in ls])
    run_case("c14", "CONTROL: a measure column one ulp off (kkt_stationarity): inside R-MEASURE, rc 0", 0, "", c14)
    c14b = make("c14b", row_edit=set_key("kkt_stationarity", "2.0e-09"))
    run_case("c14b", "a measure column outside the gate (kkt_stationarity 1.05e-09 -> 2.0e-09)", 1, "", c14b,
             line_rx=r"^DIFF .* kkt_stationarity 2\.0e-09 != ")
    # ---- walls
    log_to = f"   300.1s done {TASK} rc=124\n"
    c6 = make("c6", row_edit=wall_row, log=log_to)
    run_case("c6", "a wall on the I-25 side only (echo-only .row + runcells2 timeout record)", 1, "", c6, line_rx=r"^ONE-WALL .* walled=rows$")
    run_case("c6k", "a solo-confirmed wall on the kit side only", 1, "", c0, hook=kit_wall(True), line_rx=r"^ONE-WALL .* walled=kit$")
    run_case("c6u", "an UNCONFIRMED kit wall while the .row reached (row_identity.py:253-256)", 2, "WALL-UNCONFIRMED", c0, hook=kit_wall(False))
    run_case("c6b", "walled on both sides: NOT-REACHED, never compared -> compared 0 of 1: rc 3 NONVAC (cannot pass)", 3, "", c6,
             hook=kit_wall(False), line_rx=r"^NOT-REACHED .* unconfirmed=kit$")
    # ---- R-ERR, null
    c15 = make("c15", row_edit=set_key("threw", "1"))
    run_case("c15", "R-ERR: threw=1 on the I-25 row (threw maps to none: no compared column would show it); the one row is "
             "100% of rows: rc 2 (qpdcore r_err)", 2, "R-ERR", c15)
    run_case("c15k", "R-ERR: the kit cell is a solver exception (manifest exception_cells); 100% of rows: rc 2", 2, "R-ERR", c0, hook=kit_exc)
    c16 = make("c16", row_edit=set_key("side.soc_steps", ""))
    run_case("c16", "STATS-NULL: an empty compared value on the I-25 row (side.soc_steps=)", 2, "STATS-NULL", c16)
    # ---- COUNT: duplicate, missing, label, member
    dup = lambda d: Path(d, "AAA_dup__H0.row").write_text("\n".join(set_key("side.qp_minor_iters", "999")(
        Path(SRC, f"{TASK}.row").read_text().splitlines())) + "\n")
    c7 = make("c7", extra=dup)
    run_case("c7", "duplicate row: a stray second .row of the same cell (AAA_dup__H0.row, a counter changed)", 2, "COUNT", c7,
             line_rx=r"^COUNT .*\.row set != task set")
    c7t = make("c7t", tasks_edit=lambda t: t + t)
    run_case("c7t", "duplicate row: the task listed twice in tasks.tsv", 2, "COUNT", c7t)
    run_case("c7k", "duplicate row on the kit side (a second planned cell of the same key)", 2, "COUNT", c0, hook=kit_dup)
    c8 = make("c8", row_edit=lambda ls: None)
    run_case("c8", "missing row: the .row deleted", 2, "COUNT", c8)
    run_case("c8k", "missing row on the kit side (no planned cell)", 2, "COUNT", c0, hook=kit_drop)
    relab = lambda lab: dict(tasks_edit=lambda t: [x.replace(f"{TASK}\tACOPP30\tdefault", f"ACOPP30__{lab}__H0\tACOPP30\t{lab}") for x in t],
                             row_edit=lambda ls: (f"ACOPP30__{lab}__H0", set_key("options_label", lab)(ls)))
    c9 = make("c9", **relab("sqp-qn"))
    run_case("c9", "label not the census label: the I-25 task and echo at sqp-qn (census: default)", 2, "COUNT", c9)
    run_case("c9k", "label not the census label on the kit side (base and full label sqp-qn)", 2, "COUNT", c0,
             hook=kit_cell(base_label="sqp-qn", label="sqp-qn"))
    run_case("c9b", "label not the census label on BOTH sides (sqp-qn): still refused", 2, "COUNT", c9,
             hook=kit_cell(base_label="sqp-qn", label="sqp-qn"))
    c10 = make("c10", prov_edit=set_prov("members", "x101"))
    run_case("c10", "wrong member: RUN.prov members=x101 (the profile's I-25 member is H0)", 2, "COUNT", c10)
    c10t = make("c10t", tasks_edit=lambda t: [x.replace(f"{TASK}\t", "ACOPP30__default__x101\t") for x in t],
                row_edit=lambda ls: ("ACOPP30__default__x101", ls))
    run_case("c10t", "wrong member: the task named __x101", 2, "COUNT", c10t)
    run_case("c10k", "wrong member on the kit side (member x101)", 2, "COUNT", c0, hook=kit_cell(member="x101"))
    run_case("c10f", "kit cell planned at another budget_facts (250000; roster -1)", 2, "COUNT", c0, hook=kit_cell(budget_facts=250000))
    c10x = make("c10x", tasks_edit=lambda t: [x.replace("\tdefault\t-1\t", "\tdefault\t250000\t") for x in t])
    run_case("c10x", "tasks.tsv not the roster (budget_facts 250000 in the task line; the row unchanged)", 2, "COUNT", c10x)
    # ---- binary
    run_case("c11", "different build: the kit manifest's arms.QB lane_sha256 is another binary's", 2, "BINARY", c0,
             hook=kit_arm("lane_sha256", "0" * 64))
    run_case("c11h", "different build: the kit manifest's arms.QB hven_sha differs", 2, "BINARY", c0, hook=kit_arm("hven_sha", "1" * 40))
    c11b = make("c11b", prov_edit=set_prov("build_id", "41e9bd90f0a03ecf"))
    run_case("c11b", "different build: the I-25 RUN.prov build_id = the i19 build 41e9bd90", 2, "BINARY", c11b)
    c11c = make("c11c", prov_edit=set_prov("binary_sha256", "2" * 64))
    run_case("c11c", "different build: the I-25 RUN.prov binary_sha256 does not re-hash", 2, "BINARY", c11c)
    # ---- ROW-MAP
    rm_text = rc_mod.ROWMAP.read_text()
    w_map = SCRATCH / "rowmap-w.txt"
    w_map.write_text(rm_text.replace("\nthrew none\n", "\nthrew counters.soc_steps\n").replace("\nside.soc_steps counters.soc_steps\n",
                                                                                              "\nside.soc_steps none\n"))
    pre("rowmap-w-edited", w_map.read_text().count("threw counters.soc_steps") == 1 and "side.soc_steps none" in w_map.read_text())
    r_map = SCRATCH / "rowmap-r.txt"
    r_map.write_text(rm_text.replace("\nside.soc_steps counters.soc_steps\n", "\nside.soc_steps none\n"))
    pre("rowmap-r-edited", "side.soc_steps none" in r_map.read_text() and "counters.soc_steps" not in r_map.read_text())
    r_instr = SCRATCH / "INSTRUMENTS-r.txt"
    r_instr.write_text(Path(rc_mod.INSTR).read_text().replace(
        f"{qc.git_blob(str(rc_mod.ROWMAP))} legs/ROW-MAP.txt legs={{RUNNER-NLP5,G6,STAB}}",
        f"{qc.git_blob(str(r_map))} legs/ROW-MAP.txt legs={{RUNNER-NLP5,G6,STAB}}"))
    pre("instr-r-repointed", f"{qc.git_blob(str(r_map))} legs/ROW-MAP.txt legs={{RUNNER-NLP5" in r_instr.read_text())
    c12in = make("c12in", row_edit=set_key("side.soc_steps", "1"))

    def use_map(path, instr=None):
        def s(m):
            m._saved = (m.ROWMAP, m.INSTR)
            m.ROWMAP = Path(path)
            if instr:
                m.INSTR = str(instr)
        def t(m):
            m.ROWMAP, m.INSTR = m._saved
        return s, t
    s_, t_ = use_map(w_map)
    run_case("c12", "ROW-MAP edited (threw -> counters.soc_steps, side.soc_steps -> none: still a bijection) on an input whose "
             "side.soc_steps differs: the pin refuses", 2, "ROW-MAP", c12in, setup=s_, teardown=t_)
    s_, t_ = use_map(r_map, r_instr)
    run_case("c12r", "ROW-MAP edited (counters.soc_steps left with no source) AND its pin re-pointed: the bijection rule refuses",
             2, "ROW-MAP", c12in, setup=s_, teardown=t_)
    run_case("c12c", "control: the committed ROW-MAP on the same input: rc 1 DIFF counters.soc_steps", 1, "", c12in,
             line_rx=r"^DIFF .* counters\.soc_steps 1 != 0$")
    # ---- unreadable input, STALE
    run_case("c17", "unreadable input: the sub-run directory does not exist", 2, "R-PROV", str(SCRATCH / "fx" / "absent"))
    c17b = make("c17b", extra=lambda d: Path(d, "RUN.prov").write_text("this is not key=value\nno-equals-line\n"))
    run_case("c17b", "unreadable input: RUN.prov not key=value", 2, "R-PROV", c17b)
    c17c = make("c17c", extra=lambda d: Path(d, f"{TASK}.row").write_bytes(b"\xff\xfe garbage\n"))
    run_case("c17c", "unreadable input: the .row is not a cell block", 2, None, c17c)
    c18 = make("c18")
    tamper = lambda kit: (Path(c18, f"{TASK}.row").write_text(Path(c18, f"{TASK}.row").read_text().replace("side.qp_minor_iters=482", "side.qp_minor_iters=777")), kit)[1]
    run_case("c18", "STALE: the .row changes on disk after it was read (injected at the kit seam)", 2, "STALE", c18, hook=tamper)
    # ---- measure-set cross-check (the harness measure keys vs the kit's measure columns)
    c19in = make("c19in", row_edit=set_key("side.qp_minor_iters", "482.0000001"))

    def big_gate_setup(m):
        m._mg = m.measure_gate
        def g():
            agree, mk = m._mg()
            return agree, frozenset(mk | {"side.qp_minor_iters"})
        m.measure_gate = g
    def big_gate_teardown(m):
        m.measure_gate = m._mg
    run_case("c19", "R-MEASURE: the harness measure key set made to include side.qp_minor_iters (a kit counter compared exactly): "
             "refused", 2, "R-MEASURE", c19in, setup=big_gate_setup, teardown=big_gate_teardown)
    run_case("c19c", "control: the same input with the true key set: rc 1 DIFF (482.0000001 != 482)", 1, "", c19in)

    # ================= mutations (guard removed) =================
    m = mutated("nopin", [('    values["rowmap_blob"] = rowmap_pin()\n', '    values["rowmap_blob"] = qc.git_blob(str(ROWMAP))\n')])
    s_, t_ = use_map(w_map)
    mut_case("mut-pin", "MUTATION: the ROW-MAP pin removed, c12's input: the edited map hides the soc_steps difference, rc 0",
             "c12", 0, c12in, mod=m, setup=s_, teardown=t_)
    m = mutated("norules", [("    rowmap_rules(rowmap, canon, known, frozen)\n", "")])
    s_, t_ = use_map(r_map, r_instr)
    mut_case("mut-rules", "MUTATION: the ROW-MAP rules removed, c12r's input: counters.soc_steps silently uncompared, rc 0",
             "c12r", 0, c12in, mod=m, setup=s_, teardown=t_)
    m = mutated("nobinary", [('    values["binary"] = binary_identity(p, side, kit)\n', '    values["binary"] = {}\n')])
    mut_case("mut-binary", "MUTATION: the binary identity check removed, c11's input (kit lane_sha256 another binary's): rc 0",
             "c11", 0, c0, hook=kit_arm("lane_sha256", "0" * 64), mod=m)
    m = mutated("notraced", [("    tr = traced_control(side, kit, rowmap)\n", "    tr = []\n")])
    mut_case("mut-traced3", "MUTATION: the traced control removed, c3's input (traced 0 on the I-25 side): rc 0", "c3", 0, c3, mod=m)
    mut_case("mut-traced4", "MUTATION: the traced control removed, c4's input (traced 1 on the kit side): rc 0", "c4", 0, c0,
             hook=kit_results(traced="1"), mod=m)
    m = mutated("norerr", [("    side.cls = qc.r_err(side.sub)\n",
                            "    side.cls = {n: ('reached' if side.sub.rows[n][0] else 'wall') for n in side.sub.rows}\n")])
    mut_case("mut-rerr", "MUTATION: the I-25 R-ERR removed, c15's input (threw=1): rc 0", "c15", 0, c15, mod=m)
    m = mutated("nokitrerr", [("    kit_r_err(kit)\n    both, nr, one", "    both, nr, one")])
    mut_case("mut-kitrerr", "MUTATION: the kit R-ERR removed, c15k's input (a solver exception): rc 0", "c15k", 0, c0, hook=kit_exc, mod=m)
    m = mutated("noi25count", [("    i25_count(p, side, exp)\n", "")])
    mut_case("mut-i25count", "MUTATION: the I-25 COUNT check removed, c10x's input (tasks.tsv off the roster): rc 0", "c10x", 0, c10x, mod=m)
    mut_case("mut-i25count-m", "MUTATION: the I-25 COUNT check removed, c10's input (RUN.prov members=x101): rc 0", "c10", 0, c10, mod=m)
    run_case("mut-i25count-d", "LAYER: the I-25 COUNT check removed, c7's input (stray duplicate): the join's duplicate check "
             "refuses it (rc 2 COUNT, the next layer; message differs)", 2, "COUNT", c7, mod=m, line_rx=r"^COUNT two \.row files join ")
    m = mutated("noi25count-nojoindup", [("    i25_count(p, side, exp)\n", ""),
                                         ('            raise qc.Stop("COUNT", f"two .row files join {k}: {rk[k]} and {n}")\n',
                                          "            pass\n")])
    mut_case("mut-i25count-dup", "MUTATION: the I-25 COUNT check AND the join's duplicate check removed, c7's input: the differing "
             "duplicate is dropped, rc 0", "c7", 0, c7, mod=m)
    m = mutated("nokitcount", [("    kit_count(p, kit, exp)\n", "")])
    mut_case("mut-kitcount", "MUTATION: the kit COUNT check removed, c10f's input (kit cell at another budget): rc 0", "c10f", 0, c0,
             hook=kit_cell(budget_facts=250000), mod=m)
    m = mutated("nocount-all", [("    i25_count(p, side, exp)\n", ""), ("    kit_count(p, kit, exp)\n", ""),
                                ('    if set(rk) != set(kk):\n        raise qc.Stop("COUNT", f"the join is not one-to-one:',
                                 '    if False:\n        raise qc.Stop("COUNT", f"the join is not one-to-one:'),
                                ("    for k in sorted(rk):\n        lab =", "    for k in sorted(set(rk) & set(kk)):\n        lab =")])
    mut_case("mut-count-miss", "MUTATION: every COUNT layer removed (I-25, kit, join one-to-one), c8's input (missing row): "
             "compared 0 of 1 -> rc 3 NONVAC (the count layer)", "c8", 3, c8, mod=m)
    m = mutated("nocount-all-nonvac", [("    i25_count(p, side, exp)\n", ""), ("    kit_count(p, kit, exp)\n", ""),
                                       ('    if set(rk) != set(kk):\n        raise qc.Stop("COUNT", f"the join is not one-to-one:',
                                        '    if False:\n        raise qc.Stop("COUNT", f"the join is not one-to-one:'),
                                       ("    for k in sorted(rk):\n        lab =", "    for k in sorted(set(rk) & set(kk)):\n        lab ="),
                                       ("    rc = 1 if found else (3 if len(both) != p.cells else 0)\n", "    rc = 1 if found else 0\n")])
    mut_case("mut-count-miss-all", "MUTATION: every COUNT layer AND the compared_cells count removed, c8's input: rc 0 on no row",
             "c8", 0, c8, mod=m)
    m = mutated("nolabel", [("    i25_count(p, side, exp)\n", ""), ("    kit_count(p, kit, exp)\n", "")])
    mut_case("mut-label", "MUTATION: the I-25 and kit COUNT checks removed, c9b's input (both sides at the non-census label sqp-qn): rc 0",
             "c9b", 0, c9, hook=kit_cell(base_label="sqp-qn", label="sqp-qn"), mod=m)
    m = mutated("nononvac", [("    rc = 1 if found else (3 if len(both) != p.cells else 0)\n", "    rc = 1 if found else 0\n")])
    mut_case("mut-nonvac", "MUTATION: the compared_cells == cells requirement removed, c6b's input (both walled): a vacuous rc 0",
             "c6b", 0, c6, hook=kit_wall(False), mod=m)
    m = mutated("noonewall", [('            one.append(f"ONE-WALL {kstr(k)} walled=rows")\n',
                               '            nr.append(f"NOT-REACHED {kstr(k)}")\n')])
    mut_case("mut-onewall", "MUTATION: the one-sided (rows) wall treated as not-reached, c6's input: compared 0 -> rc 3 (the count layer)",
             "c6", 3, c6, mod=m)
    m = mutated("noonewall-nonvac", [('            one.append(f"ONE-WALL {kstr(k)} walled=rows")\n',
                                      '            nr.append(f"NOT-REACHED {kstr(k)}")\n'),
                                     ("    rc = 1 if found else (3 if len(both) != p.cells else 0)\n", "    rc = 1 if found else 0\n")])
    mut_case("mut-onewall-all", "MUTATION: one-sided wall AND the count removed, c6's input: rc 0", "c6", 0, c6, mod=m)
    m = mutated("nounconf", [('                raise qc.Stop("WALL-UNCONFIRMED", f"{kstr(k)}: the kit\'s wall is not confirmed by a solo re-run while the .row "\n'
                              '                                                  f"reached (row_identity.py:253-256)")\n', "                pass\n")])
    mut_case("mut-unconf", "MUTATION: WALL-UNCONFIRMED removed, c6u's input: rc 1 ONE-WALL (counted as a wall; never a pass)",
             "c6u", 1, c0, hook=kit_wall(False), mod=m)
    m = mutated("nonull", [('            if key not in kv or kv[key] == "":\n', "            if key not in kv:\n")])
    mut_case("mut-null", "MUTATION: STATS-NULL removed, c16's input: rc 1 DIFF (the empty value read as a value; never a pass)",
             "c16", 1, c16, mod=m)
    m = mutated("nostale", [('    if before["kit"]["manifest_sha256"] != kit.manifest_sha256 or before["i25"]["files"] != before_i25:\n',
                             "    if False:\n"), ("    if after != before:\n", "    if False:\n")])
    mut_case("mut-stale", "MUTATION: the STALE checks removed, c18's input: rc 0, the result bound to a file that is not what was read",
             "c18", 0, (c18b := make("c18b")), hook=lambda kit: (Path(c18b, f"{TASK}.row").write_text(Path(c18b, f"{TASK}.row").read_text().replace("side.qp_minor_iters=482", "side.qp_minor_iters=777")), kit)[1], mod=m)
    m = mutated("nomeasureset", [("    if ours != kits:\n", "    if False:\n"), ("    return kits\n\n\n# ----", "    return ours\n\n\n# ----")])
    mut_case("mut-measureset", "MUTATION: the measure-set cross-check removed, c19's input: the counter gated as a measure, rc 0",
             "c19", 0, c19in, mod=m, setup=big_gate_setup, teardown=big_gate_teardown)

    # ================= main(): the mode switch, end to end, R-SELF =================
    e0out = SCRATCH / "e0.SOURCE.json"
    proc("e0", "rehearsal end to end with I-26: rc 0, the RESULT line says REHEARSAL", ["check", "--rehearsal", "--rows", c0, "--out", str(e0out)],
         0, [r"^R-SELF legs/runner_nlp5_check\.py [0-9a-f]{40} ok for leg RUNNER-NLP5; legs/qpdcore\.py [0-9a-f]{40} ok for leg RUNNER-NLP5$",
             r"^I-26 HARNESS /home/ghecht/Projects/hven-bench-qpc head=e80654847013a53f5d5676b03a495811e2cc2907 .*RESULT holdout_check rc=0 names=1$",
             r"^RESULT runner_nlp5_check rc=0 mode=REHEARSAL\[cells=1 member=m0/H0 kit_leg=K1 i25_leg=REHEARSAL-QC; NOT the governed check\] compared_cells=1/1$"],
         out=e0out, out_should_exist=True,
         src_check=lambda d: d["rc"] == 0 and d["values"]["mode"] == "rehearsal" and d["values"]["params"]["cells"] == 1
         and d["counts"]["compared_cells"] == 1 and d["values"]["exclude_columns"][-1] == "traced")
    e1out = SCRATCH / "e1.SOURCE.json"
    proc("e1", "governed default (no flags): the declared H5R sub-run does not exist here -> rc 2, mode=GOVERNED, 0/5",
         ["check", "--out", str(e1out)], 2, [r"^RESULT runner_nlp5_check rc=2 R-PROV mode=GOVERNED compared_cells=0/5$"],
         out=e1out, out_should_exist=True, src_check=lambda d: d["values"]["mode"] == "governed" and d["values"]["params"]["kit_leg"] == "H5")
    proc("e2", "governed with --rows (the governed sub-run cannot be re-pointed): rc 2 ARGS, no SOURCE",
         ["check", "--rows", c0, "--out", str(SCRATCH / "e2.json")], 2, [r"^RESULT runner_nlp5_check rc=2 ARGS mode=GOVERNED"],
         out=SCRATCH / "e2.json", out_should_exist=False)
    proc("e3", "rehearsal without --rows: rc 2 ARGS", ["check", "--rehearsal", "--out", str(SCRATCH / "e3.json")], 2,
         [r"^RESULT runner_nlp5_check rc=2 ARGS mode=REHEARSAL"], out=SCRATCH / "e3.json", out_should_exist=False)
    proc("e4", "an existing --out is refused", ["check", "--rehearsal", "--rows", c0, "--out", str(e0out)], 2, [r"rc=2 EXISTS"])
    cur = qc.git_blob(rc_mod.__file__)
    LINE = f"{cur} legs/runner_nlp5_check.py legs={{RUNNER-NLP5,H5R,G6,STAB}}"
    m1 = mirror("r1", file_suffix="# rehearsal r1: one appended comment line\n")
    pre("r1-differs", qc.git_blob(str(m1 / "legs" / "runner_nlp5_check.py")) != cur)
    o = SCRATCH / "r1.json"
    proc("r1", "R-SELF: the file with one appended comment line: rc 2, no SOURCE", ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 2,
         [r"^R-SELF legs/runner_nlp5_check\.py blob [0-9a-f]{40} != [0-9a-f]{40}, the INSTRUMENTS\.txt line for leg RUNNER-NLP5",
          r"\(no SOURCE\.json written\)$"], script=m1 / "legs" / "runner_nlp5_check.py", out=o, out_should_exist=False)
    m2 = mirror("r2", instr_edit=lambda t: t.replace(LINE, "(line removed: rehearsal r2)"))
    pre("r2-removed", "legs/runner_nlp5_check.py legs=" not in (m2 / "INSTRUMENTS.txt").read_text())
    o = SCRATCH / "r2.json"
    proc("r2", "R-SELF: INSTRUMENTS.txt without the file's line", ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 2,
         [r"^R-SELF INSTRUMENTS\.txt has no blob line for legs/runner_nlp5_check\.py$"], script=m2 / "legs" / "runner_nlp5_check.py",
         out=o, out_should_exist=False)
    m3 = mirror("r3", instr_edit=lambda t: t.replace(LINE, f"{cur} legs/runner_nlp5_check.py legs={{G6}}"))
    o = SCRATCH / "r3.json"
    proc("r3", "R-SELF: the line scoped to another leg", ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 2,
         [r"^R-SELF no INSTRUMENTS\.txt line for legs/runner_nlp5_check\.py covers leg RUNNER-NLP5"], script=m3 / "legs" / "runner_nlp5_check.py",
         out=o, out_should_exist=False)
    m4 = mirror("r4", instr_edit=lambda t: t + f"#   rehearsal r4 | duplicate | {LINE} |\n")
    o = SCRATCH / "r4.json"
    proc("r4", "R-SELF: two lines covering RUNNER-NLP5 (ambiguous)", ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 2,
         [r"^R-SELF 2 INSTRUMENTS\.txt lines for legs/runner_nlp5_check\.py cover leg RUNNER-NLP5"], script=m4 / "legs" / "runner_nlp5_check.py",
         out=o, out_should_exist=False)
    core = qc.git_blob(qc.__file__)
    m5 = mirror("r5", instr_edit=lambda t: t.replace(f"{core} legs/qpdcore.py legs={{RUNNER-NLP5}}", f"{core} legs/qpdcore.py legs={{REHEARSAL-NONE}}"))
    pre("r5-rescoped", f"{core} legs/qpdcore.py legs={{REHEARSAL-NONE}}" in (m5 / "INSTRUMENTS.txt").read_text())
    o = SCRATCH / "r5.json"
    proc("r5", "R-SELF of the I-3 core: its RUNNER-NLP5 line re-scoped away", ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 2,
         [r"^R-SELF no INSTRUMENTS\.txt line for legs/qpdcore\.py covers leg RUNNER-NLP5"], script=m5 / "legs" / "runner_nlp5_check.py",
         out=o, out_should_exist=False)
    mm = mirror("mut-rself", file_suffix="# rehearsal r1: one appended comment line\n", file_reps=[(
        "        info = qc.start(SELF_REL, SELF_PATH, argv, leg=LEG)\n",
        "        info = {'blob': qc.git_blob(SELF_PATH), 'core_blob': qc.git_blob(qc.__file__), 'kit_tree': '', "
        "'kit_root': os.path.join(os.environ['HVB_DATA'], 'kits', 'kit-p6b-qpd-1a1a0c1')}; sys.path.insert(0, info['kit_root'])\n")])
    o = SCRATCH / "mut-rself.json"
    proc("mut-rself", "MUTATION: qpdcore.start (R-SELF) removed, r1's input: the undeclared file writes a PASSING result",
         ["check", "--rehearsal", "--rows", c0, "--out", str(o)], 0, [r"^RESULT runner_nlp5_check rc=0 mode=REHEARSAL"],
         script=mm / "legs" / "runner_nlp5_check.py", out=o, out_should_exist=True)
    R.append(RCS["mut-rself"][0] != RCS["r1"][0])
    print(f"MUT mut-rself {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS['mut-rself'][0]} vs guarded r1 rc={RCS['r1'][0]}", flush=True)

    # ================= verify (fixture data root F, forged governed-shaped SOURCE) =================
    F, rows, leg = fixture_root()
    pre("F-leg-copy", sha(leg / "MANIFEST.json") == sha(Path(SD) / "stores" / "2026-12-qpd-add1" / "legs" / "K1" / "MANIFEST.json"))
    pre("F-rows-5", len(list(rows.glob("*.row"))) == 5)
    vgood = forge(F, rows, leg, SCRATCH / "v0.SOURCE.json")
    proc("v0", "verify: a governed-shaped SOURCE bound to F's inputs: rc 0", ["verify", str(vgood)], 0,
         [r"^RUNNER-VERIFY ok .*governed, rc 0, compared_cells 5/5, inputs unchanged$", r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F))
    proc("v1", "verify: the REAL rehearsal-mode result of e0: refused (MODE first)", ["verify", str(e0out)], 2,
         [r"^VERIFY-FAIL MODE the result is mode 'rehearsal'", r"^RESULT runner_nlp5_check verify rc=2 MODE$"], env_root=str(F))
    vmode = forge(F, rows, leg, SCRATCH / "v1f.SOURCE.json", values__mode="rehearsal", values__params=rc_mod.REHEARSAL.params())
    proc("v1f", "verify: governed in every respect but mode/params = rehearsal: refused", ["verify", str(vmode)], 2,
         [r"^RESULT runner_nlp5_check verify rc=2 MODE$"], env_root=str(F))
    vrc = forge(F, rows, leg, SCRATCH / "v3.SOURCE.json", top__rc=1)
    proc("v3", "verify: rc 1 recorded", ["verify", str(vrc)], 2, [r"^RESULT runner_nlp5_check verify rc=2 RC$"], env_root=str(F))
    vcmp = forge(F, rows, leg, SCRATCH / "v3b.SOURCE.json", counts__compared_cells=4)
    proc("v3b", "verify: compared_cells 4 recorded", ["verify", str(vcmp)], 2, [r"^RESULT runner_nlp5_check verify rc=2 RC$"], env_root=str(F))
    vblob = forge(F, rows, leg, SCRATCH / "v4.SOURCE.json", values__instrument_blob="0" * 40)
    proc("v4", "verify: another instrument blob recorded", ["verify", str(vblob)], 2, [r"^RESULT runner_nlp5_check verify rc=2 BLOB$"], env_root=str(F))
    vrm = forge(F, rows, leg, SCRATCH / "v4r.SOURCE.json", values__rowmap_blob="0" * 40)
    proc("v4r", "verify: another ROW-MAP blob recorded", ["verify", str(vrm)], 2, [r"^VERIFY-FAIL BLOB recorded ROW-MAP blob 0{40}"], env_root=str(F))
    vcfg = forge(F, rows, leg, SCRATCH / "v5.SOURCE.json", values__config_sha256="0" * 64)
    proc("v5", "verify: another config sha recorded", ["verify", str(vcfg)], 2, [r"^RESULT runner_nlp5_check verify rc=2 CONFIG$"], env_root=str(F))
    proc("v6", "verify: an unreadable SOURCE file", ["verify", str(SCRATCH / "absent.json")], 2, [r"^RESULT runner_nlp5_check verify rc=2 VERIFY-READ$"], env_root=str(F))
    # stale inputs (each restored after)
    rowf = rows / "ACOPP118__NLP-46__default__x101.row"
    keep = rowf.read_bytes()
    rowf.write_bytes(keep.replace(b"side.qp_minor_iters=482", b"side.qp_minor_iters=483"))
    proc("v2", "verify: a recorded .row edited after the check: STALE", ["verify", str(vgood)], 2,
         [r"^VERIFY-FAIL STALE the inputs on disk differ from the recorded hashes \(i25\)$"], env_root=str(F))
    mv = mirror("mut-vstale", file_reps=[("        if live != inp:\n", "        if False:\n")], retag=True)
    rowf.write_bytes(keep)
    vms = forge(F, rows, leg, SCRATCH / "mut-vstale.SOURCE.json", values__instrument_blob=qc.git_blob(str(mv / "legs" / "runner_nlp5_check.py")))
    rowf.write_bytes(keep.replace(b"side.qp_minor_iters=482", b"side.qp_minor_iters=483"))
    proc("mut-vstale", "MUTATION: verify's input-hash comparison removed, v2's input (the mutant's own blob recorded): rc 0 on a "
         "stale result", ["verify", str(vms)], 0,
         [r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F), script=mv / "legs" / "runner_nlp5_check.py")
    rowf.write_bytes(keep)
    R.append(RCS["mut-vstale"][0] != RCS["v2"][0])
    print(f"MUT mut-vstale {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS['mut-vstale'][0]} vs guarded v2 rc={RCS['v2'][0]}", flush=True)
    (rows / "ZZZ_extra.row").write_bytes(keep)
    proc("v2b", "verify: an extra .row in the declared sub-run: STALE", ["verify", str(vgood)], 2, [r"^VERIFY-FAIL STALE"], env_root=str(F))
    (rows / "ZZZ_extra.row").unlink()
    kf = leg / "parts" / "ADD1-ACOPP30" / "QB" / "default" / "sd" / "results.csv"
    kkeep = kf.read_bytes()
    kf.write_bytes(kkeep + b"\n")
    proc("v2c", "verify: a kit part file edited after the check (manifest unchanged): STALE", ["verify", str(vgood)], 2,
         [r"^VERIFY-FAIL STALE the inputs on disk differ from the recorded hashes \(kit\)$"], env_root=str(F))
    kf.write_bytes(kkeep)
    mv2 = mirror("mut-vmode", file_reps=[('    if v.get("mode") != "governed" or v.get("params") != GOVERNED.params():\n', "    if False:\n")], retag=True)
    vmm = forge(F, rows, leg, SCRATCH / "mut-vmode.SOURCE.json", values__mode="rehearsal", values__params=rc_mod.REHEARSAL.params(),
                values__instrument_blob=qc.git_blob(str(mv2 / "legs" / "runner_nlp5_check.py")))
    proc("mut-vmode", "MUTATION: verify's mode/params check removed, v1f's input (the mutant's own blob recorded): rc 0 on a "
         "rehearsal-mode result", ["verify", str(vmm)], 0,
         [r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F), script=mv2 / "legs" / "runner_nlp5_check.py")
    R.append(RCS["mut-vmode"][0] != RCS["v1f"][0])
    print(f"MUT mut-vmode {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS['mut-vmode'][0]} vs guarded v1f rc={RCS['v1f'][0]}", flush=True)
    mv3 = mirror("mut-vrc", file_reps=[('    if d.get("rc") != 0 or c.get("compared_cells") != GOVERNED.cells or c.get("cells") != GOVERNED.cells:\n',
                                        "    if False:\n")], retag=True)
    vmr = forge(F, rows, leg, SCRATCH / "mut-vrc.SOURCE.json", counts__compared_cells=4,
                values__instrument_blob=qc.git_blob(str(mv3 / "legs" / "runner_nlp5_check.py")))
    proc("mut-vrc", "MUTATION: verify's rc/compared check removed, v3b's input (compared 4; the mutant's own blob recorded): rc 0",
         ["verify", str(vmr)], 0,
         [r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F), script=mv3 / "legs" / "runner_nlp5_check.py")
    R.append(RCS["mut-vrc"][0] != RCS["v3b"][0])
    print(f"MUT mut-vrc {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS['mut-vrc'][0]} vs guarded v3b rc={RCS['v3b'][0]}", flush=True)
    # the remaining verify guards (blob, config, kit tree, location) and the governed --rows refusal
    def vmut(cid, desc, guarded, rep, want_rc, regex, **over):
        mvx = mirror(cid, file_reps=[rep], retag=True)
        src = forge(F, rows, leg, SCRATCH / f"{cid}.SOURCE.json",
                    values__instrument_blob=qc.git_blob(str(mvx / "legs" / "runner_nlp5_check.py")), **over)
        proc(cid, desc, ["verify", str(src)], want_rc, [regex], env_root=str(F), script=mvx / "legs" / "runner_nlp5_check.py")
        if guarded:
            R.append(RCS[cid][0] != RCS[guarded][0])
            print(f"MUT {cid} {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS[cid][0]} vs guarded {guarded} rc={RCS[guarded][0]}", flush=True)
    vmut("mut-vblob", "MUTATION: verify's blob check removed, v4's input (another instrument blob... here the core blob 0s): rc 0", "v4",
         ('    if v.get("instrument_blob") != qc.git_blob(SELF_PATH) or v.get("core_blob") != qc.git_blob(qc.__file__):\n', "    if False:\n"),
         0, r"^RESULT runner_nlp5_check verify rc=0$", values__core_blob="0" * 40)
    vmut("mut-vcfg", "MUTATION: verify's config check removed, v5's input (another config sha): rc 0", "v5",
         ("    if v.get(\"config_sha256\") != lr.config_sha256:\n", "    if False:\n"), 0, r"^RESULT runner_nlp5_check verify rc=0$",
         values__config_sha256="0" * 64)
    vkit = forge(F, rows, leg, SCRATCH / "v7.SOURCE.json", values__kit_tree="1" * 40)
    proc("v7", "verify: another kit tree recorded", ["verify", str(vkit)], 2, [r"^RESULT runner_nlp5_check verify rc=2 KIT$"], env_root=str(F))
    vmut("mut-vkit", "MUTATION: verify's kit-tree check removed, v7's input: rc 0", "v7",
         ("    if v.get(\"kit_tree\") != kit_identity(kit_root()).tree:\n", "    if False:\n"), 0, r"^RESULT runner_nlp5_check verify rc=0$",
         values__kit_tree="1" * 40)
    # location: a result bound to an UNDECLARED copy of the inputs (identical bytes elsewhere)
    alt_rows = F / "elsewhere" / "PROD-R"
    shutil.copytree(rows, alt_rows)
    alt_leg = F / "elsewhere" / "H5"
    shutil.copytree(leg, alt_leg)
    def alt_inputs():
        return rc_mod.bindings(str(alt_leg), "H5", str(alt_rows))
    valt = forge(F, rows, leg, SCRATCH / "v8.SOURCE.json", top__inputs=alt_inputs())
    proc("v8", "verify: a result bound to an undeclared copy of the inputs (same bytes, other paths): LOCATION", ["verify", str(valt)], 2,
         [r"^RESULT runner_nlp5_check verify rc=2 LOCATION$"], env_root=str(F))
    LOCREP = ('    if (inp.get("kit") or {}).get("manifest") != os.path.abspath(os.path.join(leg_dir, "MANIFEST.json")) or \\\n',
              '    if False and \\\n')
    vmut("mut-vloc", "LAYER: verify's location check removed, v8's input: the input comparison (paths are part of it) refuses, rc 2 STALE",
         None, LOCREP, 2, r"^RESULT runner_nlp5_check verify rc=2 STALE$", top__inputs=alt_inputs())
    mvl = mirror("mut-vloc-all", file_reps=[LOCREP, ("        if live != inp:\n", "        if False:\n")], retag=True)
    srcl = forge(F, rows, leg, SCRATCH / "mut-vloc-all.SOURCE.json", top__inputs=alt_inputs(),
                 values__instrument_blob=qc.git_blob(str(mvl / "legs" / "runner_nlp5_check.py")))
    proc("mut-vloc-all", "MUTATION: location AND input comparison removed, v8's input: rc 0 on a result about undeclared inputs",
         ["verify", str(srcl)], 0, [r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F), script=mvl / "legs" / "runner_nlp5_check.py")
    R.append(RCS["mut-vloc-all"][0] != RCS["v8"][0])
    print(f"MUT mut-vloc-all {'PASS' if R[-1] else 'FAIL'}: guard removed rc={RCS['mut-vloc-all'][0]} vs guarded v8 rc={RCS['v8'][0]}", flush=True)
    mva = mirror("mut-args", file_reps=[("        if a.rehearsal != bool(a.rows):\n", "        if False:\n")], retag=True)
    o = SCRATCH / "mut-args.json"
    proc("mut-args", "LAYER: the governed --rows refusal removed, e2's input (governed, --rows = the REHEARSAL-QC sub-run): the "
         "governed profile still reads only the declared sub-run (absent here: rc 2 R-PROV), never the given one", ["check", "--rows", c0, "--out", str(o)], 2,
         [r"^R-PROV I-25 sub-run .*/rows/2026-12-qpd-x/H5R/PROD-R does not exist$", r"^RESULT runner_nlp5_check rc=2 R-PROV mode=GOVERNED compared_cells=0/5$"],
         script=mva / "legs" / "runner_nlp5_check.py")
    proc("v0b", "verify: v0 again after every restore: rc 0", ["verify", str(vgood)], 0, [r"^RESULT runner_nlp5_check verify rc=0$"], env_root=str(F))

    n = sum(R)
    rc = 0 if n == len(R) and all(PRE) else 1
    print(f"RESULT rehearse_runner_nlp5 rc={rc} checks={len(R)} pass={n} preconditions={sum(PRE)}/{len(PRE)} "
          f"(ACOPP30 H0 only, QB arm, existing artifacts; synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
