#!/usr/bin/env python3
"""Rehearsal of legs/ready_check.py (precondition READY; settler ruling C803 L0-2, L0-5): a positive control and ONE fault per
item, each fault required to fail exactly its own item.  Synthetic, never evidence.

    rehearse_ready.py <round.toml> <scratch-dir>

Fixture: the kit's synthetic COMPLETE store of EA, EAN, CERT-QB, CERT over this round (corpora cut to one problem per set),
under a scratch data root; EA carries one planted DIFF wall (QB pool-wall -> exclusive-wall: one counted re-run).  The
module's `context` is pointed at the fixture (as the journal_read rehearsal points `_ctx`), and four constants are set to
the fixture's values for the run, disclosed: EXPECT_ROWS (the fixture planner's cell counts), WANT_BUILDS and OLD_BINARIES /
OLD_BINARIES_SHA (a reference BINARIES.json written from the fixture's synthetic builds; the store gets a byte copy).  The
REHEARSAL item reads a scratch copy of this round directory (round.toml, INSTRUMENTS.txt, the legs/*.py instruments, the
REHEARSE record) with a synthetic KIT-LEGS.txt naming each required instrument at its live blob with a stub evidence file;
the rehearse record's config_sha256 must equal the live round's (the record is the committed one).  The runner log is a
synthetic text with an A-1 line before each leg's first SLICE-START.

  p0     positive control: rc 0, counts legs_complete=4, rehearsals_checked>0; the document parses as the kit's
         hvb-external/1 and is accepted by `hvb precondition record` semantics (store.precondition.parse_source + nonvac_ok).
  f-a1   the A-1 line of CERT moved after CERT's first SLICE-START                     -> FAIL A1 only
  f-bin  the reference QB entry's lane_sha256 changed (reference sha re-pinned)        -> FAIL BINARIES only
  f-reh  the journal_read.py evidence file edited after its KIT-LEGS line              -> FAIL REHEARSAL only
  f-bud  the cap lowered to 0 (one counted re-run in the fixture)                       -> FAIL BUDGET only
  f-cmp  EXPECT_ROWS["EA"] one more than the store's rows                              -> FAIL COMPLETE only
  f-att  a directory legs/EA.attempt-1 beside EA (an archived --new-attempt)           -> FAIL ATTEMPTS only
  f-err  a Q0 uid of EA rewritten on disk to pool-error -> solo-error (final error); the loader's earlier accepted load is
         kept, as in journal_read case j6b                                              -> FAIL ERRORS only
"""
from __future__ import annotations

import contextlib
import dataclasses
import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEGS = HERE.parent.parent
RD = LEGS.parent
sys.path.insert(0, str(LEGS))
ROUND, SCRATCH = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
DATA = SCRATCH / "data"
os.environ["HVB_DATA"] = str(DATA)

import corun_nr as cn                                  # noqa: E402
import journal_read as jr                              # noqa: E402
import ready_check as rc_mod                           # noqa: E402
from hvb.config.load import default_corpora_dir, load_round   # noqa: E402
from hvb.read import engine                            # noqa: E402
from hvb.rehearse import faults, synth                 # noqa: E402
from hvb.rehearse.command import rehearsal_bindings    # noqa: E402
from hvb.rehearse.reduce import reduce_corpora         # noqa: E402

R: list[bool] = []
ITEMS = ("A1", "BINARIES", "REHEARSAL", "BUDGET", "COMPLETE", "ATTEMPTS", "ERRORS")


def case(cid, desc, fn):
    try:
        ok, detail = fn()
    except Exception as exc:                           # an error is a FAIL
        ok, detail = False, f"ERROR {type(exc).__name__}: {exc} | {traceback.format_exc(limit=4)}"
    R.append(ok)
    print(f"CASE {cid} {'PASS' if ok else 'FAIL'} -- {desc} :: {detail}", flush=True)


def plant(st, leg_id, plans, check=True):
    leg = faults.LegCopy(st.root, st.legs[leg_id].plan)
    recs = leg.journal()
    for uid, steps in plans.items():
        recs = faults.rewrite_cell(recs, uid, steps)
    leg.set_journal(recs)
    if check:
        leg.rerender()
    leg.restore_modes()


def main() -> int:
    SCRATCH.mkdir(parents=True, exist_ok=True)
    live = load_round(ROUND)
    cdir = SCRATCH / "corpora"
    if not cdir.exists():
        reduce_corpora([cu.use for cu in live.round.corpus], 1, default_corpora_dir(), cdir)
    lr = dataclasses.replace(load_round(ROUND, corpora_dir=cdir), corpora_governed=True)
    root = DATA / "stores" / lr.round.round.id
    if root.exists():
        faults.unlock(root)
        shutil.rmtree(root)
    root.parent.mkdir(parents=True, exist_ok=True)
    # plant the DIFF wall in EA before the certificate legs are synthesized over it: synthesize EA first, plant, then the rest
    st = synth.synthesize(lr, root, legs=["EA", "EAN", "CERT-QB", "CERT"], bindings=rehearsal_bindings(lr))
    from hvb.store.journal import Journal
    rep = Journal.replay((root / "legs" / "EA" / "cells.jsonl").read_bytes(), st.legs["EA"].plan, allow_torn_tail=False)
    by = {}
    for c in st.legs["EA"].plan.cells:
        if c.tier == "corun" and rep.final(c.uid) is not None and rep.final(c.uid).verdict == "ok":
            by.setdefault(c.pair_key, {})[c.arm] = c
    keys = [k for k in sorted(by) if len(by[k]) == 2]
    k1, k2 = keys[0], keys[1]
    cache = {}

    def loader(leg_id):
        from hvb.errors import Findings
        from hvb.store.load import Refused
        if leg_id not in st.legs:
            return Refused(2, ("S0",), Findings())
        if leg_id not in cache:
            cache[leg_id] = st.load(leg_id)
        return cache[leg_id]
    # the counted re-run: QB of k1 walled in the pool and on its exclusive re-run (a DIFF: Q0 reached).  The certificate legs'
    # input pins name EA's manifest, so the plant is applied to the journal only (rerender would change EA's MANIFEST and the
    # certificate legs would no longer load); the loader's accepted load of EA is taken BEFORE the plant and kept (as f-err).
    for leg in ("EA", "EAN", "CERT-QB", "CERT"):
        assert type(loader(leg)).__name__ == "Loaded", f"fixture leg {leg} refused by the kit loader"
    plant(st, "EA", {by[k1]["QB"].uid: [faults._step("pool", "wall", {}, None, "corun-ended-on-wall", None, False),
                                        faults._step("exclusive", "wall", {}, None, None, None, True)]}, check=False)
    ctx = engine.Ctx(st.lr, st.root, DATA, loader, reading_host=synth.HOST["name"])
    rc_mod.context = lambda _p: (st.lr, ctx, st.root, jr, cn)
    # BINARIES fixture
    bins = {a: {"build_id": b.build_id, "hven_sha": b.hven_sha, "lane_sha256": b.lane_sha256,
                "lib_closure_sha256": b.lib_closure_sha256} for a, b in st.builds.items() if a in ("QB", "Q0")}
    ref = SCRATCH / "BINARIES-ref.json"
    ref.write_text(json.dumps(bins, sort_keys=True, indent=1) + "\n")
    faults.unlock(st.root)
    (st.root / "BINARIES.json").write_bytes(ref.read_bytes())
    rc_mod.OLD_BINARIES, rc_mod.OLD_BINARIES_SHA = ref, hashlib.sha256(ref.read_bytes()).hexdigest()
    rc_mod.WANT_BUILDS = {a: v["build_id"] for a, v in bins.items()}
    rc_mod.EXPECT_ROWS = {l: len(st.legs[l].plan.cells) for l in ("EA", "EAN")}
    # scratch round dir for REHEARSAL
    srd = SCRATCH / "rounddir"
    if srd.exists():
        shutil.rmtree(srd)
    (srd / "legs" / "rehearsal").mkdir(parents=True)
    for f in ("round.toml", "INSTRUMENTS.txt"):
        shutil.copy2(RD / f, srd / f)
    for p in LEGS.glob("*.py"):
        shutil.copy2(p, srd / "legs" / p.name)
    shutil.copy2(LEGS / "rehearsal" / "hvb-rehearse-l0.json", srd / "legs" / "rehearsal" / "hvb-rehearse-l0.json")
    stub_lines = []
    for need in rc_mod.REQUIRED_REHEARSED:
        ev = srd / "legs" / "rehearsal" / f"stub-{Path(need).stem}.log"
        ev.write_text(f"synthetic stub evidence for {need}\nRESULT stub rc=0\n")
        blob = subprocess.run(["git", "hash-object", str(srd / need)], capture_output=True, text=True).stdout.strip()
        stub_lines.append(f"REHEARSED {need} {blob} {ev.relative_to(srd)} {hashlib.sha256(ev.read_bytes()).hexdigest()} PASS")
    (srd / "legs" / "rehearsal" / "KIT-LEGS.txt").write_text("\n".join(stub_lines) + "\n")
    sround = srd / "round.toml"
    # runner log
    log = SCRATCH / "run_l0.log"

    def write_log(cert_a1_late=False):
        out = []
        for i, leg in enumerate(("EA", "EAN", "CERT-QB", "CERT")):
            a1 = f"A-1 {leg} origin/m8=b9b6fffc8 names: CLAUDE.md"
            sl = f"SLICE-START {i + 1} leg={leg} tier=corun 2026-12-04T00:00:00Z"
            out += [sl, a1] if (cert_a1_late and leg == "CERT") else [a1, sl]
        log.write_text("\n".join(out) + "\n")

    def run_ready(tag):
        write_log()
        out = SCRATCH / f"ready-{tag}.json"
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            code = rc_mod.main(["ready_check.py", str(sround), "--out", str(out), "--runner-log", str(log)])
        text = buf.getvalue()
        failed = sorted({ln.split()[1] for ln in text.splitlines() if ln.startswith("FAIL ")})
        return code, failed, text, out

    def expect_only(tag, item, setup, teardown):
        setup()
        try:
            code, failed, text, _ = run_ready(tag) if tag != "f-a1" else run_ready_a1()
        finally:
            teardown()
        ok = code == 1 and failed == [item]
        return ok, f"rc={code} failed_items={failed} {[l[:150] for l in text.splitlines() if l.startswith('FAIL ')]}"

    def run_ready_a1():
        write_log(cert_a1_late=True)
        out = SCRATCH / "ready-f-a1.json"
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            code = rc_mod.main(["ready_check.py", str(sround), "--out", str(out), "--runner-log", str(log)])
        text = buf.getvalue()
        return code, sorted({ln.split()[1] for ln in text.splitlines() if ln.startswith("FAIL ")}), text, out

    def p0():
        code, failed, text, out = run_ready("p0")
        from hvb.store import precondition as pc
        prec = next(p for p in live.round.precondition if p.id == "READY")
        fmt, rrc, counts, values = pc.parse_source(prec, out.read_bytes())
        nv, missing = pc.nonvac_ok(prec, counts)
        ok = code == 0 and not failed and rrc == 0 and nv and counts.get("legs_complete") == 4 and counts.get("rehearsals_checked", 0) > 0
        return ok, f"rc={code} counts={counts} parse_source={fmt} nonvac_ok={nv} missing={missing} budget={values.get('budget')}"
    case("p0", "positive control: every READY item holds", p0)

    case("f-a1", "A-1 of CERT after CERT's first slice -> FAIL A1 only",
         lambda: expect_only("f-a1", "A1", lambda: None, lambda: None))

    def bin_set():
        d = json.loads(ref.read_text())
        d["QB"]["lane_sha256"] = "0" * 64
        bad = SCRATCH / "BINARIES-ref-bad.json"
        bad.write_text(json.dumps(d, sort_keys=True, indent=1) + "\n")
        rc_mod.OLD_BINARIES, rc_mod.OLD_BINARIES_SHA = bad, hashlib.sha256(bad.read_bytes()).hexdigest()

    def bin_reset():
        rc_mod.OLD_BINARIES, rc_mod.OLD_BINARIES_SHA = ref, hashlib.sha256(ref.read_bytes()).hexdigest()
    case("f-bin", "reference QB lane_sha256 differs -> FAIL BINARIES only", lambda: expect_only("f-bin", "BINARIES", bin_set, bin_reset))

    evp = srd / "legs" / "rehearsal" / "stub-journal_read.log"
    evgood = evp.read_bytes()
    case("f-reh", "journal_read.py evidence edited after its KIT-LEGS line -> FAIL REHEARSAL only",
         lambda: expect_only("f-reh", "REHEARSAL", lambda: evp.write_bytes(evgood + b"edited\n"), lambda: evp.write_bytes(evgood)))

    def cap(v):
        jr.CAP = v
    case("f-bud", "cap 0 with one counted re-run -> FAIL BUDGET only",
         lambda: expect_only("f-bud", "BUDGET", lambda: cap(0), lambda: cap(60)))

    def rows(delta):
        rc_mod.EXPECT_ROWS["EA"] += delta
    case("f-cmp", "EXPECT_ROWS[EA] + 1 -> FAIL COMPLETE only",
         lambda: expect_only("f-cmp", "COMPLETE", lambda: rows(1), lambda: rows(-1)))

    att = st.root / "legs" / "EA.attempt-1"

    def att_set():
        faults.unlock(st.root)
        att.mkdir()

    case("f-att", "an archived EA.attempt-1 directory -> FAIL ATTEMPTS only",
         lambda: expect_only("f-att", "ATTEMPTS", att_set, lambda: att.rmdir()))

    jp = st.root / "legs" / "EA" / "cells.jsonl"
    jgood = jp.read_bytes()

    def err_set():
        faults.unlock(st.root)
        plant(st, "EA", {by[k2]["Q0"].uid: [faults._step("pool", "error", {}, 1, "corun-error", None, False),
                                            faults._step("solo", "error", {}, 1, None, None, True)]}, check=False)

    def err_reset():
        faults.unlock(st.root)
        jp.write_bytes(jgood)
    case("f-err", "a final reproduced error on disk -> FAIL ERRORS only", lambda: expect_only("f-err", "ERRORS", err_set, err_reset))

    n = sum(R)
    rc = 0 if n == len(R) else 1
    print(f"RESULT rehearse_ready rc={rc} cases={len(R)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
