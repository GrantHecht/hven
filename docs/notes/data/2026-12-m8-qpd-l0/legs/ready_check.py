#!/usr/bin/env python3
"""QPD-L0 round-local instrument `legs/ready_check.py` -- the source of precondition READY (settler rulings C803 L0-2, L0-5;
C807 L0-10, L0-11).  Pinned interpreter, PYTHONPATH = the kit export, HVB_DATA set.

    ready_check.py <round.toml> --out SOURCE.json [--runner-log FILE] [--a1-records FILE]
    ready_check.py <round.toml> --verify-record DOC --verify-mode identity|full --want-config SHA --want-blob BLOB

Writes an `hvb-external/1` document (kit store/precondition.py) for `hvb precondition record <round.toml> READY --from
SOURCE.json`; READY is a member of NOSTOP, so a false READY is a STOP and an absent record refuses the decision.  rc 0 iff
EVERY item below holds; rc 1 otherwise (each failing item printed `FAIL <item> ...`); rc 2 on an unreadable input.

  A1        (C807 L0-11) the A-1 records (default: A1.jsonl beside the runner log, written by legs/run_l0.sh): for each of EA,
            EAN, CERT-QB, CERT EXACTLY ONE record, with ok true, rc fetch/rev_parse/diff all 0, base = QB's sha, origin_m8 a
            40-hex sha, names a list whose sha256 (one name per line) equals names_sha256, no name under src/ include/ tests/
            cmake/ bench/ dep/, no CMakeLists.txt, not .gitmodules (EXEC A-1), an empty list only when origin_m8 is the base
            itself, dated (UTC, to the second) no later than that leg's first `SLICE-START` line of the runner log, and the
            runner log's `A-1 <leg> ... record_sha256=<sha256 of the record line>` line before that SLICE-START; and no
            `RESULT run_l0 rc=1` line naming A-1.  An absent, empty or failed A-1 fails this item.
  BINARIES  the store's BINARIES.json holds exactly QB and Q0, each entry byte-equal (canonical JSON) to the entry of
            $HVB_DATA/stores/2026-12-qpd-x/BINARIES.json, which must hash to OLD_BINARIES_SHA; build ids = WANT_BUILDS.
  REHEARSAL the REHEARSE-RECORD line of INSTRUMENTS.txt names a committed file hashing to it, rc 0, 0 non-PASS cells, of the
            LIVE config_sha256 and the pinned kit tree; legs/rehearsal/KIT-LEGS.txt holds a `REHEARSED <path> <blob>
            <evidence> <sha256> PASS` line at the LIVE blob for each of REQUIRED_REHEARSED, its evidence hashing to the line
            and holding a `RESULT ... rc=0` line.
  BUDGET    legs/journal_read.py budget --legs EA,EAN returns rc 0 (re-runs <= 60 on the shared E-A cap).
  COMPLETE  every leg of LEGS is COMPLETE and loads under the kit loader; for EA and EAN the summed ERRCOUNT rows equal the
            kit planner's cell count and EXPECT_ROWS, with exception=0 and harness_error=0 on every ERRCOUNT line.
  ATTEMPTS  no leg has prior attempts: LEG.json `prior_attempts` empty and no `<leg>.attempt-*` directory (`--new-attempt`
            is forbidden in L0, C803 L0-5).
  ERRORS    legs/journal_read.py errors --legs EA,EAN returns rc 0 (the L0 copy returns rc 1 on a reproduced error).
Counts (non-vacuity, declared in round.toml): legs_complete (4 when every leg is COMPLETE), rehearsals_checked (7 when every
record is present: the REHEARSE record + 6 REHEARSED lines).
Values (C807 L0-10): round_id, config_sha256 (the kit loader's), checker_blob (the git blob of THIS file as run), plus
instrument_sha256 and diagnostics.  The kit recorder ignores `values` (it validates format, rc and the non-vacuity counts
only: a kit rider), so the binding is checked here, by --verify-record, which the runner calls on the fresh source before
recording it (mode identity: round_id, config_sha256, checker_blob) and on the RECORDED READY immediately before decide (mode
full: identity plus legs_complete == EXACT_COUNTS and rehearsals_checked == 7; for an `hvb-precondition/1` record also its
top-level round id / config / precondition, and its cited source re-hashed, re-checked and equal in counts and values).
--verify-record prints `VERIFY ok|FAIL <field> ...` lines and `RESULT ready_check-verify rc=0|1` (rc 2 unreadable).
"""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import io
import json
import os
import re
import subprocess
import sys
from pathlib import Path

LEGS = ("EA", "EAN", "CERT-QB", "CERT")
ROW_LEGS = ("EA", "EAN")
EXPECT_ROWS = {"EA": 8568, "EAN": 276}
WANT_BUILDS = {"QB": "3eabb21723212e26", "Q0": "fc4defa86710f110"}
OLD_BINARIES = Path("/home/ghecht/hvb-data/stores/2026-12-qpd-x/BINARIES.json")
OLD_BINARIES_SHA = "271785d5d6372c38db098e094621e0e57dc12b09fae18a0d2178f19ab3bd393d"
KIT_TREE = "d87a6d8c6f959705499cfb10b36c21ab3fb267ff"
REQUIRED_REHEARSED = ("legs/rehearse_l0.py", "legs/corun_nr.py", "legs/journal_read.py", "legs/freeze_write.py",
                      "legs/freeze_check.py", "legs/ready_check.py")
QB_SHA = "f02e11035d117c17a76fcf4528cff4e2acaa4e6a"
EXACT_COUNTS = {"legs_complete": 4, "rehearsals_checked": 7}
SHA40 = re.compile(r"^[0-9a-f]{40}$")
BAD_PATH = re.compile(r"^(src|include|tests|cmake|bench|dep)/|(^|/)CMakeLists\.txt$|^\.gitmodules$")
HERE = Path(__file__).resolve().parent


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def git_blob(b: bytes) -> str:
    return hashlib.sha1(b"blob %d\0" % len(b) + b).hexdigest()


def canon(o) -> str:
    return json.dumps(o, sort_keys=True, separators=(",", ":"))


def context(round_path: Path):
    """(lr, ctx, store_root, journal_read module, corun_nr module) of the live round; the rehearsal replaces this function."""
    sys.path.insert(0, str(HERE))
    import corun_nr
    import journal_read
    from hvb.config.load import load_round
    lr = load_round(round_path)
    ctx = corun_nr.make_ctx(lr)
    return lr, ctx, Path(ctx.store_root), journal_read, corun_nr


def check_a1(log: Path, a1j: Path, fails: list, counts: dict):
    try:
        lines = log.read_text().splitlines()
        raw = a1j.read_text().splitlines()
    except OSError as exc:
        fails.append(f"A1 runner log {log} or A-1 records {a1j} unreadable: {exc}")
        return
    recs = []
    for i, ln in enumerate(raw):
        try:
            r = json.loads(ln)
        except ValueError:
            fails.append(f"A1 {a1j} line {i + 1} is not JSON")
            return
        recs.append((ln, r if isinstance(r, dict) else {}))
    ok = 0
    for leg in LEGS:
        mine = [(ln, r) for ln, r in recs if r.get("leg") == leg]
        if len(mine) != 1:
            fails.append(f"A1 leg {leg}: {len(mine)} A-1 record(s) in {a1j.name} (exactly one required)")
            continue
        ln, r = mine[0]
        bad = []
        names = r.get("names")
        sha_ = r.get("origin_m8")
        if not isinstance(sha_, str) or not SHA40.match(sha_):
            bad.append(f"origin_m8 {sha_!r} is not a 40-hex sha")
        if r.get("ok") is not True:
            bad.append(f"ok={r.get('ok')!r} ({r.get('why')})")
        if r.get("rc") != {"fetch": 0, "rev_parse": 0, "diff": 0}:
            bad.append(f"rc={r.get('rc')}")
        if r.get("base") != QB_SHA:
            bad.append(f"base {r.get('base')!r}")
        if not isinstance(names, list) or not all(isinstance(n, str) and n for n in names):
            bad.append("names is not a list of paths")
            names = []
        elif sha("".join(n + "\n" for n in names).encode()) != r.get("names_sha256"):
            bad.append("names_sha256 does not match the listed names")
        forb = [n for n in names if BAD_PATH.search(n)]
        if forb:
            bad.append(f"origin/m8 touched {forb}")
        if not names and sha_ != QB_SHA:
            bad.append("an empty diff against a moved origin/m8")
        first = next((i for i, l in enumerate(lines) if re.match(rf"^SLICE-START \d+ leg={re.escape(leg)} ", l)), None)
        rsha = sha((ln + "\n").encode())
        logi = next((i for i, l in enumerate(lines) if l.startswith(f"A-1 {leg} ") and f" record_sha256={rsha} " in l), None)
        if first is None:
            bad.append("no SLICE-START line for the leg in the runner log")
        else:
            m = re.search(r" (\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)Z", lines[first])
            utc = r.get("utc")
            if not m or not isinstance(utc, str) or not re.match(r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d", utc):
                bad.append(f"undated record or first slice (record utc {utc!r})")
            elif utc[:19] > m.group(1):
                bad.append(f"record dated {utc} after the leg's first slice {m.group(1)}")
            if logi is None or logi > first:
                bad.append(f"the runner log's A-1 line for this record is missing or after the first slice (a1={logi} first={first})")
        if bad:
            fails.append(f"A1 leg {leg}: " + "; ".join(bad))
            continue
        ok += 1
    if any(l.startswith("RESULT run_l0 rc=1") and "A-1" in l for l in lines):
        fails.append("A1 the runner log records an A-1 STOP")
    counts["a1_legs_checked"] = ok


def check_binaries(store: Path, fails: list, old: Path = None, old_sha: str = None):
    old = old or OLD_BINARIES
    old_sha = old_sha or OLD_BINARIES_SHA
    try:
        ob = old.read_bytes()
        new = json.loads((store / "BINARIES.json").read_bytes())
    except (OSError, ValueError) as exc:
        fails.append(f"BINARIES unreadable: {exc}")
        return
    if sha(ob) != old_sha:
        fails.append(f"BINARIES reference {old} no longer hashes to {old_sha}")
        return
    oldd = json.loads(ob)
    if sorted(new) != sorted(WANT_BUILDS):
        fails.append(f"BINARIES arms {sorted(new)} != {sorted(WANT_BUILDS)}")
        return
    for a, bid in WANT_BUILDS.items():
        if canon(new[a]) != canon(oldd.get(a)) or new[a].get("build_id") != bid:
            fails.append(f"BINARIES {a}: entry {canon(new[a])} != reference {canon(oldd.get(a))} (want build {bid})")


def check_rehearsals(rd: Path, fails: list, counts: dict):
    from hvb.config.load import load_round
    txt = (rd / "INSTRUMENTS.txt").read_text()
    n = 0
    m = re.search(r"^# REHEARSE-RECORD path=(\S+) sha256=([0-9a-f]{64})", txt, re.M)
    if not m:
        fails.append("REHEARSAL no REHEARSE-RECORD line in INSTRUMENTS.txt")
    else:
        p = rd / m.group(1)
        data = p.read_bytes() if p.is_file() else b""
        if sha(data) != m.group(2):
            fails.append(f"REHEARSAL {m.group(1)} does not hash to its INSTRUMENTS line")
        else:
            d = json.loads(data)
            live = load_round(rd / "round.toml").config_sha256
            if d.get("config_sha256") != live:
                fails.append(f"REHEARSAL {m.group(1)}: config_sha256 {d.get('config_sha256')} != live {live}")
            elif d.get("kit", {}).get("tree") != KIT_TREE or d.get("rc") != 0 or d.get("non_pass") or d.get("evidence") is not False:
                fails.append(f"REHEARSAL {m.group(1)}: kit tree / rc / non-PASS cells")
            else:
                n += 1
    kl = rd / "legs" / "rehearsal" / "KIT-LEGS.txt"
    rows = [l.split() for l in (kl.read_text().splitlines() if kl.is_file() else []) if l.startswith("REHEARSED ")]
    for need in REQUIRED_REHEARSED:
        live = subprocess.run(["git", "hash-object", str(rd / need)], capture_output=True, text=True).stdout.strip()
        hit = [r for r in rows if r[1:3] == [need, live]]
        if not hit:
            fails.append(f"REHEARSAL no REHEARSED line for {need} at its live blob {live or 'MISSING'}")
            continue
        good = False
        for r in hit:
            ev = rd / r[3]
            evb = ev.read_bytes() if ev.is_file() else b""
            if r[5] == "PASS" and sha(evb) == r[4] and re.search(rb"^RESULT \S+ rc=0\b", evb, re.M):
                good = True
        if good:
            n += 1
        else:
            fails.append(f"REHEARSAL {need}: evidence missing / not hashing to its line / no RESULT rc=0 / not PASS")
    counts["rehearsals_checked"] = n


def run_jr(jr, argv: list[str]) -> tuple[int, str]:
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        try:
            rc = jr.main(["journal_read.py"] + argv)
        except jr.Stop as s:
            print(f"RESULT journal_read rc={s.rc} {s.token} {s}")
            rc = s.rc
        except Exception as e:                             # noqa: BLE001 -- fail-closed, as the CLI
            print(f"RESULT journal_read rc=2 JOURNAL-READ {type(e).__name__}: {e}")
            rc = 2
    return rc, buf.getvalue()


def check_legs(lr, ctx, store: Path, fails: list, counts: dict, values: dict):
    from hvb.store.load import Loaded
    complete = 0
    for leg in LEGS:
        d = store / "legs" / leg
        if not (d / "MANIFEST.json").is_file():
            fails.append(f"COMPLETE leg {leg} is not COMPLETE (no MANIFEST.json)")
            continue
        res = ctx.loader(leg)
        if not isinstance(res, Loaded):
            fails.append(f"COMPLETE leg {leg} is refused by the kit loader (rc {getattr(res, 'rc', '?')})")
            continue
        planned = len(res.leg.plan.cells)
        values[f"planned_{leg}"] = planned
        if leg in ROW_LEGS:
            lines = [l for l in res.findings.lines() if l.startswith("ERRCOUNT ")]
            rows = sum(int(re.search(r" rows=(\d+)", l).group(1)) for l in lines)
            exc = sum(int(re.search(r" exception=(\d+)", l).group(1)) for l in lines)
            her = sum(int(re.search(r" harness_error=(\d+)", l).group(1)) for l in lines)
            values[f"rows_{leg}"] = rows
            if not lines or rows != planned or rows != EXPECT_ROWS[leg] or exc or her:
                fails.append(f"COMPLETE leg {leg}: rows={rows} planned={planned} expect={EXPECT_ROWS[leg]} exception={exc} "
                             f"harness_error={her} errcount_lines={len(lines)}")
                continue
        complete += 1
    counts["legs_complete"] = complete


def check_attempts(store: Path, fails: list):
    for leg in LEGS:
        d = store / "legs" / leg
        extra = sorted(p.name for p in (store / "legs").glob(f"{leg}.attempt-*"))
        try:
            pa = json.loads((d / "LEG.json").read_bytes()).get("prior_attempts", [])
        except (OSError, ValueError):
            pa = None
        if extra or pa:
            fails.append(f"ATTEMPTS leg {leg}: prior_attempts={pa} attempt dirs={extra} (--new-attempt is forbidden in L0)")


def verify_doc(data: bytes, mode: str, round_id: str, config: str, blob: str, read=lambda p: Path(p).read_bytes()) -> list[str]:
    """C807 L0-10: the problems of a READY document (an hvb-external/1 source or an hvb-precondition/1 record) against the
    live round id, the live kit config_sha256 and the pinned checker blob; mode full also requires the exact counts."""
    bad: list[str] = []
    try:
        d = json.loads(data)
    except ValueError as exc:
        return [f"document not JSON ({exc})"]
    if not isinstance(d, dict):
        return ["document is not an object"]
    fmt = d.get("format")
    if fmt == "hvb-precondition/1":
        if d.get("round_id") != round_id:
            bad.append(f"record round_id {d.get('round_id')!r} != live {round_id}")
        if d.get("config_sha256") != config:
            bad.append(f"record config_sha256 {d.get('config_sha256')!r} != live {config}")
        if d.get("precondition") != "READY" or d.get("kind") != "external":
            bad.append(f"record precondition {d.get('precondition')!r} kind {d.get('kind')!r}")
        src = d.get("source") if isinstance(d.get("source"), dict) else {}
        try:
            sb = read(src.get("path"))
        except (OSError, TypeError) as exc:
            bad.append(f"cited source {src.get('path')!r} unreadable ({exc})")
            sb = None
        if sb is not None:
            if sha(sb) != src.get("sha256"):
                bad.append("cited source does not hash to the record")
            else:
                s_ = json.loads(sb)
                if (s_.get("counts") or {}) != d.get("counts") or (s_.get("values") or {}) != d.get("values") or s_.get("rc") != d.get("rc"):
                    bad.append("cited source's rc / counts / values differ from the record's")
                bad += ["source: " + x for x in verify_doc(sb, mode, round_id, config, blob, read)]
    elif fmt != "hvb-external/1":
        return [f"format {fmt!r}"]
    v = d.get("values") if isinstance(d.get("values"), dict) else {}
    c = d.get("counts") if isinstance(d.get("counts"), dict) else {}
    if v.get("round_id") != round_id:
        bad.append(f"values.round_id {v.get('round_id')!r} != live {round_id}")
    if v.get("config_sha256") != config:
        bad.append(f"values.config_sha256 {v.get('config_sha256')!r} != live {config}")
    if v.get("checker_blob") != blob:
        bad.append(f"values.checker_blob {v.get('checker_blob')!r} != pinned {blob}")
    if mode == "full":
        for k, want in EXACT_COUNTS.items():
            if c.get(k) != want:
                bad.append(f"counts.{k}={c.get(k)!r} != {want}")
    return bad


def verify_main(rp: Path, a) -> int:
    from hvb.config.load import load_round
    if not (a.verify_mode and a.want_config and a.want_blob):
        print("RESULT ready_check-verify rc=2 --verify-mode, --want-config and --want-blob are required")
        return 2
    lr = load_round(rp)
    rid, cfg = lr.round.round.id, lr.config_sha256
    try:
        data = Path(a.verify_record).read_bytes()
    except OSError as exc:
        print(f"RESULT ready_check-verify rc=2 {a.verify_record} unreadable: {exc}")
        return 2
    bad = [] if a.want_config == cfg else [f"--want-config {a.want_config} != the kit loader's {cfg}"]
    bad += verify_doc(data, a.verify_mode, rid, cfg, a.want_blob)
    for x in bad:
        print(f"VERIFY FAIL {x}")
    if not bad:
        print(f"VERIFY ok {a.verify_record} mode={a.verify_mode} round_id={rid} config_sha256={cfg} checker_blob={a.want_blob}")
    rc = 1 if bad else 0
    print(f"RESULT ready_check-verify rc={rc}")
    return rc


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("round")
    ap.add_argument("--out")
    ap.add_argument("--a1-records")
    ap.add_argument("--verify-record")
    ap.add_argument("--verify-mode", choices=("identity", "full"))
    ap.add_argument("--want-config")
    ap.add_argument("--want-blob")
    ap.add_argument("--runner-log", default=os.path.join(os.environ.get("HVB_DATA", "/home/ghecht/hvb-data"),
                                                         "tmp", "qpd-l0", "run", "run_l0.log"))
    a = ap.parse_args(argv[1:])
    rp = Path(a.round).resolve()
    rd = rp.parent
    if a.verify_record:
        return verify_main(rp, a)
    if not a.out:
        ap.error("--out is required")
    lr, ctx, store, jr, cn = context(rp)
    jr._ctx = lambda _p: (lr, ctx, cn)
    fails: list[str] = []
    counts: dict[str, int] = {}
    values: dict = {}
    a1j = Path(a.a1_records) if a.a1_records else Path(a.runner_log).parent / "A1.jsonl"
    check_a1(Path(a.runner_log), a1j, fails, counts)
    check_binaries(store, fails)
    check_rehearsals(rd, fails, counts)
    rc_b, out_b = run_jr(jr, ["budget", str(rp), "--legs", "EA,EAN"])
    if rc_b != 0:
        fails.append(f"BUDGET journal_read budget rc={rc_b}: {out_b.strip().splitlines()[-1] if out_b.strip() else ''}")
    values["budget"] = " ".join(l for l in out_b.splitlines() if l.startswith("BUDGET "))
    check_legs(lr, ctx, store, fails, counts, values)
    check_attempts(store, fails)
    rc_e, out_e = run_jr(jr, ["errors", str(rp), "--legs", "EA,EAN"])
    if rc_e != 0:
        fails.append(f"ERRORS journal_read errors rc={rc_e}: {out_e.strip().splitlines()[-1] if out_e.strip() else ''}")
    rc = 1 if fails else 0
    inputs = []
    for p in [Path(a.runner_log), a1j, store / "BINARIES.json", OLD_BINARIES] + [store / "legs" / l / "MANIFEST.json" for l in LEGS]:
        try:
            inputs.append({"path": str(p), "sha256": sha(p.read_bytes())})
        except OSError:
            inputs.append({"path": str(p), "sha256": None})
    me = Path(__file__).resolve().read_bytes()
    values.update({"round_id": lr.round.round.id, "config_sha256": lr.config_sha256, "fails": len(fails),
                   "checker_blob": git_blob(me), "instrument_sha256": sha(me)})
    doc = {"format": "hvb-external/1", "rc": rc, "counts": counts, "values": values, "inputs": inputs}
    Path(a.out).write_text(json.dumps(doc, sort_keys=True, indent=1) + "\n")
    for f in fails:
        print(f"FAIL {f}")
    print(f"READY counts={counts} out={a.out} sha256={sha(Path(a.out).read_bytes())}")
    print(f"RESULT ready_check rc={rc}")
    return rc


if __name__ == "__main__":
    from hvb.errors import HvbError
    try:
        sys.exit(main(sys.argv))
    except HvbError as e:
        print(f"{e.token} {e.message}")
        print(f"RESULT ready_check rc=2 {e.token}")
        sys.exit(2)
