#!/usr/bin/env python3
"""Rehearsal of legs/journal_read.py (DECLARATION-QPD-EXEC M-2 walls, M-3 budget incl. fail-closed, A-7 errors, M-10 cache).

    rehearse_journal_read.py <round.toml> <scratch-dir> <real-store-root>

Synthetic fixtures as in legs/rehearsal/corun_nr/ (the kit's synthesize over the round, corpora cut to one problem per set,
journals planted with the kit's own editors); journal_read's commands are run in-process with the fixture's loader (the
module's `_ctx` is pointed at the fixture).  `cache --keys-only` runs on the REAL store (planner + BINARIES.json + MODE only;
no row exists or is produced) and once with one G6 cell removed (must refuse).  Synthetic, never evidence.
"""
from __future__ import annotations

import contextlib
import dataclasses
import io
import os
import shutil
import sys
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
LEGS = HERE.parent.parent
sys.path.insert(0, str(LEGS))
ROUND, SCRATCH, REAL = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
DATA = SCRATCH / "data"
REAL_DATA = os.environ["HVB_DATA"]

import corun_nr as cn                                   # noqa: E402
import journal_read as jr                               # noqa: E402
from hvb.config.load import default_corpora_dir, load_round   # noqa: E402
from hvb.read import engine                             # noqa: E402
from hvb.rehearse import faults, synth                  # noqa: E402
from hvb.rehearse.command import rehearsal_bindings     # noqa: E402
from hvb.rehearse.reduce import reduce_corpora          # noqa: E402

R: list[bool] = []


# ---- planting helpers, verbatim from legs/rehearsal/corun_nr/rehearse_corun_nr.py
def finals(st, leg_id):
    from hvb.store.journal import Journal
    rep = Journal.replay((st.root / "legs" / leg_id / "cells.jsonl").read_bytes(), st.legs[leg_id].plan, allow_torn_tail=False)
    return rep


def pick(st, leg_id, arms, member0=False, skip=()):
    """A pair key where every arm's cell is co-run tier and its final attempt is `ok` (reached)."""
    rep = finals(st, leg_id)
    by = {}
    for c in st.legs[leg_id].plan.cells:
        if c.arm in arms and c.tier == "corun" and (not member0 or c.member.seed == 0):
            by.setdefault(c.pair_key, {})[c.arm] = c
    for k in sorted(by):
        if k in skip or len(by[k]) != len(arms):
            continue
        if all(rep.final(c.uid) is not None and rep.final(c.uid).verdict == "ok" for c in by[k].values()):
            return k, by[k]
    raise RuntimeError(f"no reachable pair for {arms} in {leg_id}")


def plant(st, leg_id, plans):
    """plans: {uid: [step...]} with 'okfinal' steps filled from the uid's original final attempt."""
    leg = faults.LegCopy(st.root, st.legs[leg_id].plan)
    recs = leg.journal()
    for uid, steps in plans.items():
        orig = faults._final(recs, uid)
        real = []
        for s in steps:
            if s == "pool-wall":
                real.append(faults._step("pool", "wall", {}, None, "corun-ended-on-wall", None, False))
            elif s == "pool-error":
                real.append(faults._step("pool", "error", {}, 1, "corun-error", None, False))
            elif s == "solo-wall":
                real.append(faults._step("solo", "wall", {}, None, "corun-ended-on-wall", None, False))
            elif s == "excl-wall":
                real.append(faults._step("exclusive", "wall", {}, None, None, None, True))
            elif s == "excl-ok":
                real.append(faults._step("exclusive", "ok", dict(orig["fields"]), orig["exit"], None, None, True))
            else:
                raise ValueError(s)
        recs = faults.rewrite_cell(recs, uid, real)
    leg.set_journal(recs)
    leg.rerender()
    leg.restore_modes()
    res = st.load(leg_id)
    from hvb.store.load import Loaded
    if not isinstance(res, Loaded):
        raise RuntimeError(f"planted {leg_id} is refused by the kit loader: " + "; ".join(res.findings.lines()[:5]))




def case(cid, desc, fn):
    try:
        ok, detail = fn()
    except Exception as exc:                            # an error is a FAIL
        ok, detail = False, f"ERROR {type(exc).__name__}: {exc} | {traceback.format_exc(limit=3)}"
    R.append(ok)
    print(f"CASE {cid} {'PASS' if ok else 'FAIL'} -- {desc} :: {detail}", flush=True)


def run(argv) -> tuple[int, str]:
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        try:
            rc = jr.main(["journal_read.py"] + argv)
        except jr.Stop as s:
            print(f"{s.token} {s}")
            print(f"RESULT journal_read rc={s.rc} {s.token}")
            rc = s.rc
        except cn.Stop as s:
            print(f"RESULT journal_read rc=2 {s.token}")
            rc = 2
        except Exception as e:                          # the CLI's fail-closed branch
            print(f"RESULT journal_read rc=2 JOURNAL-READ {type(e).__name__}")
            rc = 2
    return rc, buf.getvalue()


def main() -> int:
    os.environ["HVB_DATA"] = str(DATA)
    lr0 = load_round(ROUND)
    cdir = SCRATCH / "corpora"
    if not cdir.exists():
        reduce_corpora([cu.use for cu in lr0.round.corpus], 1, default_corpora_dir(), cdir)
    lr = dataclasses.replace(load_round(ROUND, corpora_dir=cdir), corpora_governed=True)
    root = DATA / "stores" / lr.round.round.id
    if root.exists():
        faults.unlock(root)
        shutil.rmtree(root)
    root.parent.mkdir(parents=True, exist_ok=True)
    st = synth.synthesize(lr, root, legs=["EA"], bindings=rehearsal_bindings(lr))
    rc_mod = sys.modules[__name__]                      # planting helpers below (copied from legs/rehearsal/corun_nr/)
    k1, c1 = rc_mod.pick(st, "EA", ("QB", "QP"))
    k2, c2 = rc_mod.pick(st, "EA", ("QB", "QP"), skip={k1})
    k3, c3 = rc_mod.pick(st, "EA", ("QB", "QP"), skip={k1, k2})
    rc_mod.plant(st, "EA", {
        c1["QB"].uid: ["pool-wall", "excl-wall"],                        # DIFF in QB-vs-QP (QP reached): counted
        c2["QB"].uid: ["pool-wall", "excl-ok"], c2["QP"].uid: ["pool-wall", "excl-wall"],   # CORUN-NR in QB-vs-QP
        c3["QP"].uid: ["pool-error", "solo-wall", "excl-ok"],            # A-7 solo wall -> exclusive: counted
    })
    cache = {}

    def loader(leg_id):
        from hvb.errors import Findings
        from hvb.store.load import Refused
        if leg_id not in st.legs:                       # a leg the fixture never ran: the loader's refusal, as on a real store
            return Refused(2, ("S0",), Findings())
        if leg_id not in cache:
            cache[leg_id] = st.load(leg_id)
        return cache[leg_id]
    ctx = engine.Ctx(st.lr, st.root, DATA, loader, reading_host=synth.HOST["name"])
    jr._ctx = lambda _p: (st.lr, ctx, cn)

    def j1():
        rc, out = run(["budget", str(ROUND), "--legs", "EA"])
        rr = [l for l in out.splitlines() if l.startswith("RERUN ")]
        uids = {l.split()[3] for l in rr}
        # c2's QB uid is a DIFF in QB-vs-Q0 etc. (the other arms reached), so it counts too; QP's c2 uid is CORUN-NR only if
        # it walls in every comparison it is in -- here QP is in QB-vs-QP only (J1-* read STAB, not EA): logged
        want = {c1["QB"].uid, c3["QP"].uid, c2["QB"].uid}
        logged = [l for l in out.splitlines() if l.startswith("LOGGED corun-nr-rerun") and c2["QP"].uid in l]
        ok = rc == 0 and want <= uids and c2["QP"].uid not in uids and bool(logged)
        return ok, f"rc={rc} counted={len(rr)} planted DIFF/solo-wall/multi-comparison uids counted={int(want <= uids)} " \
                   f"CORUN-NR-only uid logged={int(bool(logged))} | " + [l for l in out.splitlines() if l.startswith("BUDGET")][0]
    case("j1", "budget: DIFF + solo-wall re-runs counted, CORUN-NR re-run logged not counted", j1)

    def j2():
        old = jr.CAP
        jr.CAP = 1
        try:
            rc, out = run(["budget", str(ROUND), "--legs", "EA"])
        finally:
            jr.CAP = old
        return rc == 1 and "BUDGET-EXCEEDED" in out, f"cap lowered to 1: rc={rc} " + out.strip().splitlines()[-1]
    case("j2", "budget: more re-runs than the cap -> rc 1 BUDGET-EXCEEDED (STOP 9)", j2)

    def j3():
        rc, out = run(["budget", str(ROUND), "--legs", "EA,ER"])
        return rc == 2, f"missing leg ER: rc={rc} " + out.strip().splitlines()[-1]
    case("j3", "budget fail-closed: a missing leg -> rc 2", j3)

    def j4():
        rc, out = run(["budget", str(ROUND), "--legs", "EA,XLEG"])
        return rc == 2, f"unmapped leg: rc={rc} " + out.strip().splitlines()[-1]
    case("j4", "budget fail-closed: a leg with no declared-leg mapping -> rc 2", j4)

    def j5():
        p = st.root / "legs" / "EA" / "cells.jsonl"
        faults.unlock(st.root)
        good = p.read_bytes()
        p.write_bytes(good[: len(good) // 2] + b"{garbage}\n")
        try:
            cache.clear()
            jr._ctx = lambda _p: (st.lr, engine.Ctx(st.lr, st.root, DATA, lambda l: loader(l) if l not in st.legs else st.load(l), reading_host="x"), cn)
            rc, out = run(["budget", str(ROUND), "--legs", "EA"])
        finally:
            p.write_bytes(good)
            jr._ctx = lambda _p: (st.lr, ctx, cn)
        return rc == 2, f"corrupt journal: rc={rc} " + out.strip().splitlines()[-1]
    case("j5", "budget fail-closed: an unreadable journal -> rc 2", j5)

    def j6():
        rc, out = run(["errors", str(ROUND), "--legs", "EA"])
        lines = [l for l in out.splitlines() if l.startswith("ERROR-")]
        ok = rc == 0 and any(c3["QP"].uid in l and l.startswith("ERROR-REPLACED") and "pool:error" in l and
                             "solo:wall" in l and "exclusive:ok" in l for l in lines)
        return ok, f"rc={rc} " + (lines[0][:160] if lines else "no ERROR line")
    case("j6", "errors: the replaced co-run error listed with all three attempts", j6)

    def j7():
        rc, out = run(["walls", str(ROUND), "--legs", "EA"])
        hit = [l for l in out.splitlines() if l.startswith("CORUN-NR ") and k2 in l]
        return rc == 0 and bool(hit), f"rc={rc} planted CORUN-NR pair listed in {len(hit)} comparison(s); " + out.strip().splitlines()[-1]
    case("j7", "walls: the planted CORUN-NR pair is listed with each side's final", j7)

    def j8():
        rc, out = run(["cache", str(ROUND), "--legs", "EA"])
        return rc == 2 and "QB-NOT-CACHED" in out, f"fixture QB cells measured in EA: rc={rc} " + out.strip().splitlines()[-1]
    case("j8", "cache: a QB cell of EA measured there instead of a hit of ER -> rc 2 QB-NOT-CACHED", j8)

    # ---- --keys-only on the REAL store (planner + BINARIES + MODE; no rows)
    os.environ["HVB_DATA"] = REAL_DATA
    lr_real = load_round(ROUND)
    real_ctx = engine.Ctx(lr_real, REAL, Path(REAL_DATA), lambda l: None, reading_host="x")
    jr._ctx = lambda _p: (lr_real, real_ctx, cn)
    legs = "NUL,STAB,COMP-QP,COMP-A,COMP-B,COMP-C,COMP-D"

    def j9():
        rc, out = run(["cache", str(ROUND), "--legs", legs, "--keys-only"])
        return rc == 0, out.strip().splitlines()[-1]
    case("j9", "cache --keys-only on the real store: every QB TRAIN/CAP cell of NUL/STAB/COMP-* has one same-tier G6 key", j9)

    def j10():
        import hvb.run.plan as plan_mod
        orig = plan_mod.plan_leg

        def dropped(lr_, leg_id, **kw):
            p = orig(lr_, leg_id, **kw)
            if leg_id == "G6":
                return plan_mod.make_plan(p.leg_id, p.kind, list(p.cells)[1:])
            return p
        plan_mod.plan_leg = dropped
        try:
            rc, out = run(["cache", str(ROUND), "--legs", legs, "--keys-only"])
        finally:
            plan_mod.plan_leg = orig
        return rc == 2 and "QB-KEY-MISMATCH" in out, f"one G6 cell removed: rc={rc} " + out.strip().splitlines()[-1]
    case("j10", "cache --keys-only: a STAB/NUL/COMP QB cell with no G6 key -> rc 2 QB-KEY-MISMATCH", j10)

    n = sum(R)
    rc = 0 if n == len(R) else 1
    print(f"RESULT rehearse_journal_read rc={rc} cases={len(R)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
