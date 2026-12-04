#!/usr/bin/env python3
"""QPD-L0 round-local instrument `legs/ready_check.py` -- the source of precondition READY (settler ruling C803 L0-2, L0-5).
Pinned interpreter, PYTHONPATH = the kit export, HVB_DATA set.

    ready_check.py <round.toml> --out SOURCE.json [--runner-log FILE]

Writes an `hvb-external/1` document (kit store/precondition.py) for `hvb precondition record <round.toml> READY --from
SOURCE.json`; READY is a member of NOSTOP, so a false READY is a STOP and an absent record refuses the decision.  rc 0 iff
EVERY item below holds; rc 1 otherwise (each failing item printed `FAIL <item> ...`); rc 2 on an unreadable input.

  A1        the runner log (default $HVB_DATA/tmp/qpd-l0/run/run_l0.log) holds, for each of EA, EAN, CERT-QB, CERT, an
            `A-1 <leg> origin/m8=<sha> names: ...` line BEFORE that leg's first `SLICE-START` line, whose name list touches
            no src/ include/ tests/ cmake/ bench/ dep/ path, no CMakeLists.txt and not .gitmodules (EXEC A-1); and no
            `RESULT run_l0 rc=1` line naming A-1.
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
Counts (non-vacuity, declared in round.toml): legs_complete (4 when every leg is COMPLETE), rehearsals_checked.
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
BAD_PATH = re.compile(r"^(src|include|tests|cmake|bench|dep)/|(^|/)CMakeLists\.txt$|^\.gitmodules$")
HERE = Path(__file__).resolve().parent


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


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


def check_a1(log: Path, fails: list, counts: dict):
    try:
        lines = log.read_text().splitlines()
    except OSError as exc:
        fails.append(f"A1 runner log {log} unreadable: {exc}")
        return
    ok = 0
    for leg in LEGS:
        a1 = [i for i, l in enumerate(lines) if l.startswith(f"A-1 {leg} origin/m8=")]
        first = next((i for i, l in enumerate(lines) if re.match(rf"^SLICE-START \d+ leg={re.escape(leg)} ", l)), None)
        if not a1:
            fails.append(f"A1 no A-1 line for leg {leg}")
            continue
        if first is None or a1[0] > first:
            fails.append(f"A1 leg {leg}: no A-1 line before its first SLICE-START (a1={a1[0]} first_slice={first})")
            continue
        names = lines[a1[0]].split("names:", 1)[1].split() if "names:" in lines[a1[0]] else None
        if names is None:
            fails.append(f"A1 leg {leg}: the A-1 line has no name list")
            continue
        bad = [n for n in names if BAD_PATH.search(n)]
        if bad:
            fails.append(f"A1 leg {leg}: origin/m8 touched {bad}")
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


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("round")
    ap.add_argument("--out", required=True)
    ap.add_argument("--runner-log", default=os.path.join(os.environ.get("HVB_DATA", "/home/ghecht/hvb-data"),
                                                         "tmp", "qpd-l0", "run", "run_l0.log"))
    a = ap.parse_args(argv[1:])
    rp = Path(a.round).resolve()
    rd = rp.parent
    lr, ctx, store, jr, cn = context(rp)
    jr._ctx = lambda _p: (lr, ctx, cn)
    fails: list[str] = []
    counts: dict[str, int] = {}
    values: dict = {}
    check_a1(Path(a.runner_log), fails, counts)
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
    for p in [Path(a.runner_log), store / "BINARIES.json", OLD_BINARIES] + [store / "legs" / l / "MANIFEST.json" for l in LEGS]:
        try:
            inputs.append({"path": str(p), "sha256": sha(p.read_bytes())})
        except OSError:
            inputs.append({"path": str(p), "sha256": None})
    values.update({"round_id": lr.round.round.id, "config_sha256": lr.config_sha256, "fails": len(fails),
                   "instrument_sha256": sha(Path(__file__).read_bytes())})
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
