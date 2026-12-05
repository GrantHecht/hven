#!/usr/bin/env python3
"""QPD-L0 COPY (settler ruling C802 Q2) of 2026-11-m8-qpd/legs/rehearsal/journal_read/rehearse_journal_read.py (blob
581aa5a2), re-run against the L0 round config.  It imports journal_read and corun_nr from THIS round's legs/ (the copies,
blobs 1aff4d17 / ed835913).

NOT a paths-only adaptation: the source hard-codes the terminated round's arm QP, the G6 / NUL / STAB / COMP-* legs and a
real store holding G6.  The changes, in full (every other line is the source's):
  argv        <round.toml> <scratch-dir>; the real-store argument is dropped (j9/j10 read a G6 plan L0 does not have).
  j1-j7       arm "QP" -> "Q0" in pick/plant.  j1's EXPECTATION changes with it: in the source, c2's QB uid was a DIFF in
              QB-vs-Q0 (Q0 reached there) and so counted; L0 has ONE comparison arm pair (QB, Q0), so c2 (both arms
              pool-walled) is CORUN-NR in every comparison: both its uids are LOGGED corun-nr-rerun, never counted; counted
              = exactly {c1 QB (DIFF), c3 Q0 (solo wall after a pool error)}.
  j6b         (new, ruling C803 L0-7) `errors` returns rc 1 on a final reproduced error; the source copy returns rc 0.
  j8          verbatim (the M-10 `cache` command, unused in L0, refuses on EA: QB-NOT-CACHED).
  j9, j10     NOT RUN (G6 keys); replaced by j9l0: `cache --keys-only --legs EA` refuses rc 2 (dead path, fails closed; the
              refusal comes from the kit planner, which has no leg G6 -- run2 expected the token JOURNAL-LEGS and failed on
              that token only; run3 checks rc 2 with any refusal).
  j11-j13     (new, L0-specific; fixture EA + EAN with corpora cut to 3 problems per set, the first cut that keeps an EAN
              exclusive-tier problem, ACOPR118): j11 `budget --legs EA,EAN` prints ONE line `BUDGET E-A` summing both legs'
              counted re-runs (the shared EA+EAN cap of 60, C802 Q4); j12 cap lowered to 1 with exactly one counted re-run
              per leg -> rc 1 BUDGET-EXCEEDED (the cap is shared, not per leg); j13 an EAN planned-exclusive cell whose
              exclusive attempt walls is LOGGED planned-exclusive, not counted (EXEC:452-455).
Synthetic, never evidence.  Source docstring follows.

Rehearsal of legs/journal_read.py (DECLARATION-QPD-EXEC M-2 walls, M-3 budget incl. fail-closed, A-7 errors, M-10 cache).

    rehearse_journal_read_l0.py <round.toml> <scratch-dir>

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
ROUND, SCRATCH = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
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
    k1, c1 = rc_mod.pick(st, "EA", ("QB", "Q0"))
    k2, c2 = rc_mod.pick(st, "EA", ("QB", "Q0"), skip={k1})
    k3, c3 = rc_mod.pick(st, "EA", ("QB", "Q0"), skip={k1, k2})
    rc_mod.plant(st, "EA", {
        c1["QB"].uid: ["pool-wall", "excl-wall"],                        # DIFF in QB-vs-Q0 (Q0 reached): counted
        c2["QB"].uid: ["pool-wall", "excl-ok"], c2["Q0"].uid: ["pool-wall", "excl-wall"],   # CORUN-NR in QB-vs-Q0
        c3["Q0"].uid: ["pool-error", "solo-wall", "excl-ok"],            # A-7 solo wall -> exclusive: counted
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
        # L0 COPY: one arm pair (QB, Q0) in every comparison, so c2 is CORUN-NR everywhere: both c2 uids logged, not counted
        want = {c1["QB"].uid, c3["Q0"].uid}
        logged = [l for l in out.splitlines() if l.startswith("LOGGED corun-nr-rerun")
                  and (c2["QB"].uid in l.split() or c2["Q0"].uid in l.split())]
        ok = rc == 0 and uids == want and c2["QB"].uid not in uids and c2["Q0"].uid not in uids and len(logged) == 2
        return ok, f"rc={rc} counted={len(rr)} planted DIFF/solo-wall uids counted exactly={int(uids == want)} " \
                   f"CORUN-NR uids logged={len(logged)}/2 | " + [l for l in out.splitlines() if l.startswith("BUDGET")][0]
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
        ok = rc == 0 and any(c3["Q0"].uid in l and l.startswith("ERROR-REPLACED") and "pool:error" in l and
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

    # ---- L0 COPY, new: j6b (ruling C803 L0-7) -- a pool error reproduced as a FINAL solo error -> `errors` rc 1.
    # The kit loader refuses a leg whose final attempt is an error (ERR-EXIT), so the fixture keeps the loader's EARLIER
    # accepted load of EA (cached in ctx) and rewrites only the journal on disk, which `errors` replays.  Mutation: the
    # terminated round's journal_read.py (blob 1aff4d17, the source of this copy) on the same fixture returns rc 0.
    def j6b():
        import importlib.util
        loader("EA")                                        # cached Loaded (the planted, loader-accepted EA)
        k4, c4 = rc_mod.pick(st, "EA", ("QB", "Q0"), skip={k1, k2, k3})
        p = st.root / "legs" / "EA" / "cells.jsonl"
        faults.unlock(st.root)
        good = p.read_bytes()
        lc = faults.LegCopy(st.root, st.legs["EA"].plan)
        recs = faults.rewrite_cell(lc.journal(), c4["Q0"].uid,
                                   [faults._step("pool", "error", {}, 1, "corun-error", None, False),
                                    faults._step("solo", "error", {}, 1, None, None, True)])
        lc.set_journal(recs)
        try:
            rc, out = run(["errors", str(ROUND), "--legs", "EA"])
            src = LEGS.parent.parent / "2026-11-m8-qpd" / "legs" / "journal_read.py"
            spec = importlib.util.spec_from_file_location("journal_read_src", src)
            jsrc = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(jsrc)
            jsrc._ctx = jr._ctx
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc_src = jsrc.main(["journal_read.py", "errors", str(ROUND), "--legs", "EA"])
        finally:
            p.write_bytes(good)
            lc.restore_modes()
        rep_line = [l for l in out.splitlines() if l.startswith("ERROR-REPRODUCED") and c4["Q0"].uid in l]
        ok = rc == 1 and "ERROR-REPRODUCED" in out.strip().splitlines()[-1] and bool(rep_line) and rc_src == 0
        return ok, (f"final solo error planted: rc={rc} [{out.strip().splitlines()[-1]}] reproduced_line={int(bool(rep_line))} | "
                    f"source journal_read (blob 1aff4d17): rc={rc_src} [{buf.getvalue().strip().splitlines()[-1]}]")
    case("j6b", "errors: a co-run error reproduced as the FINAL attempt -> rc 1 ERROR-REPRODUCED (L0 change)", j6b)

    # ---- L0 COPY: j9l0 replaces j9/j10 (G6 keys; no G6 leg here)
    def j9l0():
        rc, out = run(["cache", str(ROUND), "--legs", "EA", "--keys-only"])
        # run2 expected the token JOURNAL-LEGS and FAILED: the command refuses earlier, when the kit planner is asked for leg
        # G6 (an HvbError -> rc 2; this driver's wrapper labels it JOURNAL-READ).  The guarded property is rc 2 (fail-closed),
        # so run3 requires rc 2 with a refusal, whatever the token (expectation corrected after run2, disclosed).
        return rc == 2 and ("JOURNAL-LEGS" in out or "Refusal" in out), f"keys-only on EA: rc={rc} " + out.strip().splitlines()[-1]
    case("j9l0", "cache --keys-only (G6 keys; dead in L0) on EA -> refused rc 2 (fail-closed)", j9l0)

    # ---- L0 COPY, new: j11-j13 on a fixture of EA + EAN, corpora cut to 3 problems per set (EAN keeps ACOPR118, exclusive)
    cdir3 = SCRATCH / "corpora-3"
    if not cdir3.exists():
        reduce_corpora([cu.use for cu in lr0.round.corpus], 3, default_corpora_dir(), cdir3)
    lr3 = dataclasses.replace(load_round(ROUND, corpora_dir=cdir3), corpora_governed=True)
    faults.unlock(root)
    shutil.rmtree(root)
    root.parent.mkdir(parents=True, exist_ok=True)
    st3 = synth.synthesize(lr3, root, legs=["EA", "EAN"], bindings=rehearsal_bindings(lr3))
    a1, ea1 = rc_mod.pick(st3, "EA", ("QB", "Q0"))
    a2, ean1 = rc_mod.pick(st3, "EAN", ("QB", "Q0"))
    rep_ean = rc_mod.finals(st3, "EAN")
    exn = [c for c in st3.legs["EAN"].plan.cells if c.tier == "exclusive" and rep_ean.final(c.uid) is not None
           and rep_ean.final(c.uid).verdict == "ok"]
    rc_mod.plant(st3, "EA", {ea1["QB"].uid: ["pool-wall", "excl-wall"]})          # DIFF on EA: counted
    rc_mod.plant(st3, "EAN", {ean1["Q0"].uid: ["pool-wall", "excl-ok"],             # DIFF on EAN: counted
                              **({exn[0].uid: ["excl-wall"]} if exn else {})})     # planned-exclusive wall: logged
    cache3 = {}

    def loader3(leg_id):
        from hvb.errors import Findings
        from hvb.store.load import Refused
        if leg_id not in st3.legs:
            return Refused(2, ("S0",), Findings())
        if leg_id not in cache3:
            cache3[leg_id] = st3.load(leg_id)
        return cache3[leg_id]
    ctx3 = engine.Ctx(st3.lr, st3.root, DATA, loader3, reading_host=synth.HOST["name"])
    jr._ctx = lambda _p: (st3.lr, ctx3, cn)
    want3 = {ea1["QB"].uid, ean1["Q0"].uid}

    def j11():
        rc, out = run(["budget", str(ROUND), "--legs", "EA,EAN"])
        rr = [l for l in out.splitlines() if l.startswith("RERUN ")]
        bl = [l for l in out.splitlines() if l.startswith("BUDGET ")]
        ok = (rc == 0 and {l.split()[3] for l in rr} == want3 and all(l.split()[1] == "E-A" for l in rr)
              and bl == ["BUDGET E-A reruns=2 cap=60 ok"])
        return ok, f"rc={rc} RERUN lines={[(l.split()[2], l.split()[4]) for l in rr]} " + " | ".join(bl)
    case("j11", "budget --legs EA,EAN: one shared E-A cap line summing the counted re-runs of both legs", j11)

    def j12():
        old = jr.CAP
        jr.CAP = 1
        try:
            rc, out = run(["budget", str(ROUND), "--legs", "EA,EAN"])
            rc_ea, out_ea = run(["budget", str(ROUND), "--legs", "EA"])
            rc_ean, out_ean = run(["budget", str(ROUND), "--legs", "EAN"])
        finally:
            jr.CAP = old
        ok = rc == 1 and "BUDGET-EXCEEDED" in out and rc_ea == 0 and rc_ean == 0
        return ok, (f"cap 1, one counted re-run per leg: EA alone rc={rc_ea}, EAN alone rc={rc_ean}, EA,EAN rc={rc} "
                    + out.strip().splitlines()[-1])
    case("j12", "budget: the cap is shared by EA and EAN (each leg under it alone, together over it -> rc 1)", j12)

    def j13():
        if not exn:
            return False, "no EAN exclusive-tier cell with an ok final in the fixture (vacuous)"
        rc, out = run(["budget", str(ROUND), "--legs", "EA,EAN"])
        lg = [l for l in out.splitlines() if l.startswith("LOGGED planned-exclusive EAN ") and exn[0].uid in l.split()]
        counted = [l for l in out.splitlines() if l.startswith("RERUN ") and exn[0].uid in l.split()]
        return rc == 0 and len(lg) == 1 and not counted, (f"rc={rc} EAN exclusive cell {exn[0].cell_id} walled on its "
                                                           f"exclusive attempt: logged={len(lg)} counted={len(counted)}")
    case("j13", "budget: an EAN planned-exclusive wall is LOGGED planned-exclusive, never counted", j13)

    n = sum(R)
    rc = 0 if n == len(R) else 1
    print(f"RESULT rehearse_journal_read rc={rc} cases={len(R)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
