#!/usr/bin/env python3
"""QPD rows_pack.py (DECLARATION-QPD-EXEC-ADD1, DRAFT): one I-25 sub-run -> the kit `rows` artifact source tree.

  rows_pack.py --leg LEG --subrun <I-25 out>/<profile> --out DIR [--arm QB]
  then, separately:  <python> -m hvb ingest <round.toml> LEG DIR        (PYTHONPATH = the pinned kit export)

The kit's `rows` artifact (hvb/store/artifact.py, docstring "rows" and _check_rows) needs exactly <arm>/RUN.prov (keys
mkl_num_threads=1, omp_num_threads=1, hven_pin_sha, binary_sha256, member, utc), <arm>/ROW-MAP.txt and <arm>/rows/<name>.row,
nothing else.  I-25 (legs/runcells_qpd.sh, unchanged) writes <out>/<profile>/ with RUN.prov (`members=`, no `member`), tasks.tsv,
runcells2.log, tmp/, <task>.row, <task>.err, <task>.jsonl and no ROW-MAP.  This script, fail-closed, every refusal rc 2 with
its token first:
  R-SELF/INTERP/KIT  legs/qpdcore.py start(): this file's and qpdcore's leg-scoped INSTRUMENTS.txt lines, the pinned
                     interpreter, the pinned kit export.
  ROW-MAP            legs/ROW-MAP.txt: its own leg-scoped INSTRUMENTS.txt (data-file) line at its blob (qpdcore.self_check), the
                     kit's parse_rowmap, no key listed twice.
  PROV               the sub-run's RUN.prov (kit parse_prov): no key twice; format=qpd-run-prov/1; leg = --leg; runcells2_rc=0;
                     no `member` key already; tasks_sha256 = sha256(tasks.tsv); tasks = the task count.
  MEMBER             `members=` holds exactly ONE member; H0 -> m0 (the kit's code of member 0: no ens_member/x0_perturb key),
                     x<n> -> x<n>; anything else refused; every task name ends in `__<that member>`.
  COUNT              tasks.tsv names unique; the sub-run's top-level `.row` files are EXACTLY the task names (missing, extra).
  ECHO               every `.row` parses (kit parse_row_file) and echoes its task's problem and options_label (I-25 R-PROTO).
  ROW-MAP            every key of every `.row` is listed in ROW-MAP.txt (else the kit refuses it at ingest).
  OUT                --out must not exist; written: <arm>/RUN.prov = the sub-run's RUN.prov bytes + `member=<m>`,
                     `rows_pack=legs/rows_pack.py:<blob>`, `row_map=legs/ROW-MAP.txt:<blob>`; <arm>/ROW-MAP.txt (byte copy);
                     <arm>/rows/<task>.row (byte copies of the tasks' rows only).  Re-walked: exactly that file set, each
                     copy hashing to its source; then the kit's own population_of + check_structure on the tree (the
                     validation `hvb ingest` runs first).  A refusal after writing removes nothing silently: OUT is left and
                     named, and rc 2.
rc 0 = tree written and validated (the PACKED line carries every file's sha256 and the ingest command).
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qpdcore as qc  # noqa: E402

SELF_REL = "legs/rows_pack.py"
ROWMAP_REL = "legs/ROW-MAP.txt"
MEMBER_X = re.compile(r"x[1-9][0-9]*\Z")


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--leg", required=True)
    ap.add_argument("--subrun", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--arm", default="QB")
    a = ap.parse_args(argv[1:])
    me = os.path.abspath(__file__)
    info = qc.start(SELF_REL, me, argv, leg=a.leg)
    from hvb.errors import Refusal
    from hvb.store import artifact as A
    # ---- ROW-MAP (data file, leg-scoped line)
    qc.step("ROW-MAP")
    rm_path = os.path.join(qc.ROUND, ROWMAP_REL)
    if not os.path.isfile(rm_path):
        raise qc.Stop("ROW-MAP", f"{ROWMAP_REL} does not exist")
    rm_blob = qc.self_check(ROWMAP_REL, rm_path, a.leg)
    rm_bytes = open(rm_path, "rb").read()
    try:
        rowmap = A.parse_rowmap(rm_bytes, ROWMAP_REL)
    except Refusal as r:
        raise qc.Stop("ROW-MAP", f"{r}")
    listed = {}
    for k, t in rowmap:
        if k in listed:
            raise qc.Stop("ROW-MAP", f"{ROWMAP_REL}: key {k} listed twice")
        listed[k] = t
    print(f"ROW-MAP {ROWMAP_REL} blob {rm_blob} keys={len(listed)}")
    # ---- PROV
    qc.step("PROV", a.subrun)
    sub = os.path.abspath(a.subrun)
    pp, tp = os.path.join(sub, "RUN.prov"), os.path.join(sub, "tasks.tsv")
    if not os.path.isfile(pp) or not os.path.isfile(tp):
        raise qc.Stop("PROV", f"{sub}: RUN.prov or tasks.tsv missing")
    pbytes, tbytes = open(pp, "rb").read(), open(tp, "rb").read()
    try:
        items = A.parse_prov(pbytes, f"{sub}/RUN.prov", "PROV")
    except Refusal as r:
        raise qc.Stop("PROV", f"{r}")
    prov = {}
    for k, v in items:
        if k in prov:
            raise qc.Stop("PROV", f"RUN.prov key {k} appears twice")
        prov[k] = v
    need = {"format": "qpd-run-prov/1", "leg": a.leg, "runcells2_rc": "0"}
    for k, v in need.items():
        if prov.get(k) != v:
            raise qc.Stop("PROV", f"RUN.prov {k}={prov.get(k)!r}, need {v!r}")
    if "member" in prov:
        raise qc.Stop("PROV", f"RUN.prov already carries member={prov['member']!r}: not an I-25 sub-run as declared")
    if prov.get("tasks_sha256") != sha(tbytes):
        raise qc.Stop("PROV", f"tasks.tsv sha256 {sha(tbytes)} != RUN.prov tasks_sha256 {prov.get('tasks_sha256')}")
    # ---- MEMBER
    qc.step("MEMBER")
    mems = [m for m in prov.get("members", "").split(",") if m]
    if len(mems) != 1:
        raise qc.Stop("MEMBER", f"RUN.prov members={prov.get('members')!r}: exactly one member per packed sub-run")
    m = mems[0]
    if m == "H0":
        code = "m0"
    elif MEMBER_X.match(m):
        code = m
    else:
        raise qc.Stop("MEMBER", f"member {m!r} has no kit member code (H0 -> m0, x<n> -> x<n>; nothing else)")
    tasks = []
    for n, ln in enumerate(tbytes.decode("ascii").splitlines(), 1):
        if not ln.strip():
            continue
        f = ln.split("\t")
        if len(f) < 5:
            raise qc.Stop("COUNT", f"tasks.tsv line {n}: {len(f)} fields")
        if not f[0].endswith(f"__{m}"):
            raise qc.Stop("MEMBER", f"task {f[0]} is not member {m} (RUN.prov members={m})")
        tasks.append(f)
    print(f"MEMBER members={m} -> member={code} tasks={len(tasks)}")
    # ---- COUNT
    qc.step("COUNT")
    names = [f[0] for f in tasks]
    if len(set(names)) != len(names):
        raise qc.Stop("COUNT", "a task listed twice in tasks.tsv")
    if prov.get("tasks") != str(len(names)):
        raise qc.Stop("COUNT", f"RUN.prov tasks={prov.get('tasks')} != {len(names)} task lines")
    have = sorted(e[:-4] for e in os.listdir(sub) if e.endswith(".row") and os.path.isfile(os.path.join(sub, e)))
    missing, extra = sorted(set(names) - set(have)), sorted(set(have) - set(names))
    if missing or extra:
        raise qc.Stop("COUNT", f".row set != tasks.tsv (missing {missing[:5]}, extra {extra[:5]})")
    # ---- ECHO + ROW-MAP coverage
    qc.step("ECHO")
    rows = {}
    for f in tasks:
        b = open(os.path.join(sub, f[0] + ".row"), "rb").read()
        try:
            complete, kv = A.parse_row_file(b, f"{f[0]}.row")
        except Refusal as r:
            raise qc.Stop("ECHO", f"{r}")
        d = dict(kv)
        if d.get("problem") != f[1] or d.get("options_label") != f[2] or not d.get("problem_set"):
            raise qc.Stop("ECHO", f"{f[0]}.row echoes {d.get('problem')}/{d.get('options_label')}, task {f[1]}/{f[2]}")
        unl = [k for k, _ in kv if k not in listed]
        if unl:
            raise qc.Stop("ROW-MAP", f"{f[0]}.row keys not in {ROWMAP_REL}: {unl[:5]}")
        rows[f[0]] = (b, complete)
    print(f"ECHO rows={len(rows)} reached={sum(1 for b, c in rows.values() if c)} walls={sum(1 for b, c in rows.values() if not c)}")
    # ---- OUT
    qc.step("OUT", a.out)
    out = os.path.abspath(a.out)
    if os.path.lexists(out):
        raise qc.Stop("OUT", f"{out} exists (a packed tree is never reused or overwritten)")
    arm = a.arm
    newprov = pbytes + (b"" if pbytes.endswith(b"\n") else b"\n") + \
        f"member={code}\nrows_pack={SELF_REL}:{info['blob']}\nrow_map={ROWMAP_REL}:{rm_blob}\n".encode()
    want = {f"{arm}/RUN.prov": newprov, f"{arm}/ROW-MAP.txt": rm_bytes}
    for n in names:
        want[f"{arm}/rows/{n}.row"] = rows[n][0]
    for rel, b in sorted(want.items()):
        p = os.path.join(out, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as fh:
            fh.write(b)
    got = {}
    for root, dirs, files in os.walk(out):
        for fn in files:
            p = os.path.join(root, fn)
            got[os.path.relpath(p, out)] = open(p, "rb").read()
    if set(got) != set(want) or any(sha(got[k]) != sha(want[k]) for k in want):
        raise qc.Stop("OUT", f"{out}: the written tree does not re-read as written (left in place for inspection)")
    files = {rel[len(arm) + 1:]: b for rel, b in got.items()}
    try:
        pop = A.population_of(a.leg, "rows", [arm], {f"{arm}/{k}": v for k, v in files.items()}, "", excluded=frozenset())
        A.check_structure(pop, [arm])
    except Refusal as r:
        raise qc.Stop("OUT", f"the kit refuses the tree (left in place): {r}")
    for rel in sorted(got):
        print(f"FILE {rel} sha256={sha(got[rel])}")
    print(f"PACKED leg={a.leg} member={code} rows={len(names)} out={out} rows_pack={info['blob']} row_map={rm_blob}")
    print(f"INGEST-CMD {info['hvb_data']}/venvs/kit-p5/bin/python -m hvb ingest <round.toml> {a.leg} {out}  "
          f"(PYTHONPATH={info['kit_root']})")
    print("RESULT rows_pack rc=0")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except qc.Stop as s:
        print(f"{s.token} {s.msg}"); print(f"RESULT rows_pack rc={s.rc} {s.token}"); sys.exit(s.rc)
