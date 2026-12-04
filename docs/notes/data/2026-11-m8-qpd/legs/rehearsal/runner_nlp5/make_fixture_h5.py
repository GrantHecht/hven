#!/usr/bin/env python3
"""Rehearsal FIXTURE builder (DECLARATION-QPD-EXEC-ADD1 A-9, settler ruling C785 R1): the governed inputs of the runner check
RUNNER-NLP5 -- a kit leg H5 of round.toml and an I-25 sub-run H5R -- written SYNTHETICALLY into a fixture data root, so that
`runner_nlp5_check.py check` (governed defaults) can produce a governed result ITSELF and `verify` can re-run it, before H5 or
H5R exists.  Synthetic, never evidence: no process is run, no solver is involved, no row of any round is produced.

    HVB_DATA=<F> <F>/venvs/kit-p5/bin/python make_fixture_h5.py <round dir> <K1 leg dir> <I-25 source sub-run> \
        [--solver-failure PROBLEM ...] [--wall PROBLEM ...]

<F> must be a fixture root, never $HVB_DATA's real root: <F>/stores/2026-12-qpd-x must already hold a COPY of the round store's
BINARIES.json and MODE/ (the real files, read-only copied) and no legs/H5; <F>/rows/2026-12-qpd-x/H5R must not exist.

The kit side is written by the KIT'S OWN writer, exactly as `hvb run` writes a leg (hvb/run/leg.py:835-856): the plan, the
builds, the mode table and the load context are `hvb.run.context.make_context(round.toml, "H5", ...)` on <F>'s store (the
real BINARIES.json and MODE copy, so the leg binds to the real build 3eabb21723212e26 and the real mode table); a journal
(LegBegin, one SliceBegin, one Attempt per planned cell, SliceEnd) appended through hvb.store.journal.Journal; the leg
published by hvb.store.write.complete_leg with hvb.run.cell.make_row and hvb.store.load.audit_staged as its audit, so the
loader accepts it or the builder fails.  The journal's shape (slice record, host block, TOPOLOGY) is copied from the real
scratch leg K1 (ACOPP30, QB, the ROW-MAP derivation); every attempt's stdout block is K1's ACOPP30 block with the cell's own
echo (problem, problem_set, set_version, options_label, budget_facts, the kit's hessian_provenance for the cell) and its
options dump the real mode table's text for (QB, lane, label, budget_facts).

The I-25 side: tasks.tsv = the five x101 lines of tools/tasks_nlp5_x.tsv; each `.row` = the I-25 ACOPP30 `.row` (key order and
the keys the kit does not read) with every key the attempt block carries set to the block's value, and traced=1; RUN.prov =
the source RUN.prov with leg H5R, run h5r, members x101, the tasks file and its sha256, tasks=5; runcells2.log one `done`
line per task.  So the two sides agree on every compared column by construction.

--wall PROBLEM: that cell walls on both runners: the kit's solo-confirmed wall (a co-run wall, then the exclusive re-run's wall;
hvb/rehearse/synth.py `_steps`), and on the I-25 side an echo-only wall file with a runcells2 timeout record (rc=124).

--solver-failure PROBLEM: that cell ends in a SOLVER failure on both sides (status numerical_error, outcome error -- the lane's
own normalisation, hven-bench lanes/hven/hven_bench_cell.cpp:166-184 at e80654847), a legitimate result the runner check must
compare like any other (ruling C785 R3(ii)).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import sys
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument("round_dir")
ap.add_argument("k1_leg")
ap.add_argument("i25_src")
ap.add_argument("--solver-failure", action="append", default=[])
ap.add_argument("--wall", action="append", default=[])
a = ap.parse_args()
F = Path(os.environ["HVB_DATA"]).resolve()
if str(F) == "/home/ghecht/hvb-data" or not str(F).startswith("/home/ghecht/hvb-data/tmp/"):
    sys.exit(f"FIXTURE-REFUSE HVB_DATA={F} is not a fixture root under /home/ghecht/hvb-data/tmp")
KITX = F / "kits" / "kit-p6b-qpd-1a1a0c1"
sys.path.insert(0, str(KITX))
RND = Path(a.round_dir).resolve()
STORE = F / "stores" / "2026-12-qpd-x"
ROWS = F / "rows" / "2026-12-qpd-x" / "H5R" / "PROD-R"
for p, want in ((STORE / "BINARIES.json", True), (STORE / "MODE" / "MODE.json", True), (STORE / "legs" / "H5", False), (ROWS.parent, False)):
    if p.exists() != want:
        sys.exit(f"FIXTURE-REFUSE {p} {'missing' if want else 'already exists'}")

from hvb.config.load import kit_root, load_round                       # noqa: E402
from hvb.guard import mode as mode_mod                                 # noqa: E402
from hvb.guard.provenance import HeaderContext, external_lines         # noqa: E402
from hvb.guard.self import kit_identity                                # noqa: E402
from hvb.run.cell import make_row                                      # noqa: E402
from hvb.run.context import make_context                               # noqa: E402
from hvb.run.corun_info import cpu_model, physical_cores               # noqa: E402
from hvb.run.lane import default_lane_config                           # noqa: E402
from hvb.schema import columns as schema                               # noqa: E402
from hvb.store import layout, planutil                                 # noqa: E402
from hvb.store import load as load_mod                                 # noqa: E402
from hvb.store.journal import Attempt, Journal, LegBegin, SliceBegin, SliceEnd, SliceRecord   # noqa: E402
from hvb.store.manifest import verdict_of                              # noqa: E402
from hvb.store.write import complete_leg                               # noqa: E402

lr = load_round(RND / "round.toml")
ctx = make_context(lr, "H5", cfg=default_lane_config(), kit=kit_identity(kit_root()), governed=bool(lr.corpora_governed),
                   store_root=STORE, sets_dir=None)
plan = ctx.plan
k1 = Path(a.k1_leg)
recs = [json.loads(l) for l in (k1 / "cells.jsonl").read_text().splitlines()]
lb0 = next(r for r in recs if r["type"] == "leg-begin")
sb0 = next(r for r in recs if r["type"] == "slice-begin")
at0 = next(r for r in recs if r["type"] == "attempt")
se0 = next(r for r in recs if r["type"] == "slice-end")
leg_dir = layout.leg_dir(STORE, "H5")
leg_dir.mkdir(parents=True)
(leg_dir / "tmp").mkdir()
(leg_dir / "plan.jsonl").write_bytes(planutil.jsonl_bytes(plan.cells))
shutil.copyfile(k1 / "TOPOLOGY.txt", leg_dir / "TOPOLOGY.txt")
build = ctx.builds["QB"]
lb = dict(lb0, round_id=lr.round.round.id, config_sha256=lr.config_sha256, raw_sha256=lr.raw_sha256, leg_id="H5",
          leg_kind=plan.kind if hasattr(plan, "kind") else lb0["leg_kind"], leg_path=str(leg_dir), plan_sha256=plan.sha256,
          plan_cells=len(plan.cells), mode_table_sha256=ctx.mode.sha256,
          kit=dict(lb0["kit"], tree=ctx.kit.tree, version=ctx.kit.version),
          arms={"QB": {"build_id": build.build_id, "hven_sha": build.hven_sha, "lane_sha256": build.lane_sha256,
                       "compiler": build.compiler, "lib_closure_sha256": build.lib_closure_sha256}})
legbegin = LegBegin.model_validate_json(json.dumps(lb))
from hvb.canon import canonical_bytes, canonical_json, sha256_hex      # noqa: E402
(leg_dir / "LEG.json").write_bytes(canonical_bytes(legbegin.model_dump(mode="json")))
j = Journal(leg_dir / "cells.jsonl")
j.append(legbegin)
srec = json.loads(json.dumps(sb0["record"]).replace(str(k1), str(leg_dir)))
fields0 = dict(at0["fields"])
blocks = {}
cells = sorted(plan.cells, key=lambda c: c.uid)
# every attempt as (slice mode, cell, n, verdict, flag, final): a walled cell is the kit's solo-confirmed wall (hvb/rehearse/synth.py
# _steps "wall": a co-run wall that ends its pool attempt, then the exclusive re-run's wall; an exclusive-tier cell walls solo once)
steps = []
for c in cells:
    if c.problem in a.wall:
        if c.tier == "exclusive":
            steps.append(("exclusive", c, 1, "wall", None, True))
        else:
            steps += [("corun", c, 1, "wall", "corun-ended-on-wall", False), ("exclusive", c, 2, "wall", None, True)]
    else:
        steps.append(("exclusive" if c.tier == "exclusive" else "corun", c, 1, "ok", None, True))
nslice = 0
for mode in ("corun", "exclusive"):
    group = [st for st in steps if st[0] == mode]
    if not group:
        continue
    nslice += 1
    sid = f"s{nslice:04d}"
    rec = dict(srec, slice=sid, mode=mode)
    if mode == "exclusive":                         # one solo cell at a time, both lane locks held (hvb/guard/protocol.py:78-82)
        hold = dict(srec["hold"], box_lane="all", affinity=list(range(16)), lock_inodes={"0": 1, "1": 2},
                    lock_paths={"0": "/tmp/box-lane-0.lock", "1": "/tmp/box-lane-1.lock"})
        rec.update(width=1, core_map=srec["core_map"][:1], hold=hold)
    rec["env_sha256"] = sha256_hex(canonical_json(rec["env"]).encode("ascii"))
    j.append(SliceBegin(type="slice-begin", v=2, record=SliceRecord.model_validate_json(json.dumps(rec))))
    for _m, c, n, verdict, flag, final in group:
        phase = "exclusive" if mode == "exclusive" else "pool"
        if verdict == "wall":
            at = dict(at0, uid=c.uid, n=n, fields={}, exit=None, dump_sha256=None, slice=sid, phase=phase, verdict="wall", flag=flag,
                      final=final, wall_s="300.25", cpu=rec["core_map"][0][1], stderr_tail="")
            j.append(Attempt.model_validate_json(json.dumps(at)))
            blocks[c.problem] = (c, None)
            continue
        f = dict(fields0)
        f.update(problem=c.problem, problem_set=c.problem_set, set_version=c.set_version, options_label=c.label, lane=c.lane,
                 budget_facts="null" if c.budget_facts is None else str(c.budget_facts),
                 hessian_provenance=schema.hessian_provenance_for(c.lane, c.hessian_provenance_declared, c.label),
                 source_path=f"fixture/{c.problem}.SIF")
        if c.problem in a.solver_failure:
            f.update(status="numerical_error", outcome="error")
        e = mode_mod.expected(ctx.mode, c.arm, c.lane, c.label, c.budget_facts)
        text = (STORE / e.text_path).read_bytes()
        dsha = hashlib.sha256(text).hexdigest()
        layout.tmp_dump_path(leg_dir, c.uid, n).write_bytes(text)
        at = dict(at0, uid=c.uid, n=n, fields=f, dump_sha256=dsha, slice=sid, phase=phase, cpu=rec["core_map"][0][1])
        j.append(Attempt.model_validate_json(json.dumps(at)))
        blocks[c.problem] = (c, f)
    j.append(SliceEnd.model_validate_json(json.dumps(dict(se0, slice=sid))))
j.close()
replay = Journal.replay((leg_dir / "cells.jsonl").read_bytes(), plan, allow_torn_tail=False)
hctx = HeaderContext(kit=ctx.kit, round_id=lr.round.round.id, config_sha256=lr.config_sha256, leg_id="H5", part="", build=build,
                     lane=plan.cells[0].lane, host_name=os.uname().nodename, host_cpu=cpu_model(), physical_cores=physical_cores(),
                     completed_utc=se0["end_utc"], run_mode="co-run", wall_quotable=False, external_lines=external_lines(kit_root()))
captured = {}


def audit(core):
    res = load_mod.audit_staged(leg_dir, core, ctx)
    captured["res"] = res
    return verdict_of(res, ctx)


m = complete_leg(leg_dir, plan, replay, hctx, make_row, audit)
if m.run_verdict.rc != 0:
    res = captured.get("res")
    sys.exit("FIXTURE-FAIL the kit's audit refused the fixture leg: rc %s %s" % (
        m.run_verdict.rc, "\n".join(res.findings.lines()) if res is not None and hasattr(res, "findings") else m.run_verdict))
print(f"FIXTURE kit leg H5 {leg_dir} cells={len(plan.cells)} run_verdict rc 0 manifest "
      f"{hashlib.sha256((leg_dir / 'MANIFEST.json').read_bytes()).hexdigest()}")

# ---- the I-25 side
src = Path(a.i25_src)
ROWS.mkdir(parents=True)
h5r = [l for l in (RND / "tools" / "tasks_nlp5_x.tsv").read_text().splitlines() if l.split("\t")[0].endswith("__x101")]
(ROWS / "tasks.tsv").write_text("".join(l + "\n" for l in h5r))
tsha = hashlib.sha256((ROWS / "tasks.tsv").read_bytes()).hexdigest()
base = src.joinpath("ACOPP30__default__H0.row").read_text().splitlines()
for l in h5r:
    task, prob = l.split("\t")[0], l.split("\t")[1]
    c, f = blocks[prob]
    if f is None:                                   # the runner's wall: no CELL_END, the echo lines runcells2 writes (echo_written)
        (ROWS / f"{task}.row").write_text(f"CELL_BEGIN\nproblem={c.problem}\nproblem_set={c.problem_set}\noptions_label={c.label}\n")
        continue
    out = []
    for ln in base:
        k, eq, v = ln.partition("=")
        if eq and k in f:
            v = f[k]
        if eq and k == "traced":
            v = "1"
        out.append(f"{k}={v}" if eq else ln)
    (ROWS / f"{task}.row").write_text("\n".join(out) + "\n")
walled = [l.split("\t")[0] for l in h5r if l.split("\t")[1] in a.wall]
prov = []
for ln in src.joinpath("RUN.prov").read_text().splitlines():
    k, _eq, v = ln.partition("=")
    v = {"leg": "H5R", "run": "h5r", "members": "x101", "tasks_file": str(ROWS / "tasks.tsv"), "tasks_sha256": tsha,
         "tasks": str(len(h5r)), "tasks_source": "FIXTURE (synthetic, never evidence): the x101 lines of tools/tasks_nlp5_x.tsv",
         "timeouts": ",".join(walled), "echo_written": ",".join(walled)}.get(k, v)
    prov.append(f"{k}={v}")
(ROWS / "RUN.prov").write_text("\n".join(prov) + "\n")
(ROWS / "runcells2.log").write_text("".join(f"   300.1s done {t} rc=124\n" if t in walled else f"     1.0s done {t} rc=0\n"
                                             for t in (l.split(chr(9))[0] for l in h5r)))
print(f"FIXTURE I-25 sub-run {ROWS} rows={len(h5r)} solver_failure={a.solver_failure or 'none'} walls={a.wall or 'none'}")
