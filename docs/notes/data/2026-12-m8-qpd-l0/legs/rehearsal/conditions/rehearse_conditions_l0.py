#!/usr/bin/env python3
"""QPD-L0 rehearsal of the round's conditions (settler ruling C804): the ZC-Q0 split and the member-set rule.

    rehearse_conditions_l0.py <round.toml> <scratch-dir>

Fixtures: the kit's synthetic COMPLETE stores over this round (corpora cut to one problem per set, as the corun_nr
rehearsal), under a scratch data root.  Synthetic, never evidence.

  z1  static, every condition: the row legs a condition reads (its own legs; a certificates leg's of_legs) have ONE member
      set per the kit planner on the LIVE config (real corpora).  A certificates condition reads per-task readings, which the
      kit pools across member sets by design, and is listed but not required to be uniform.  Mutation: the pre-C804 ZC-Q0
      (legs EA + EAN) is reported mixed.
  z2  dynamic, every condition: each condition of the round read through legs/corun_nr.py's F1 on a fixture holding every
      leg; no verdict carries STATS-MEMBERS.  Mutation: the pre-C804 ZC-Q0 (the same block with legs EA + EAN) is refused
      rc 2 STATS-MEMBERS by the kit on the same fixture.
  z3  ZC-Q0-EA and ZC-Q0-EAN: on a fixture whose Q0 rows carry 0 in every qpd.* column (the journal's synthetic values
      zeroed, then re-rendered with the kit's own editor) both are rc 0 (true); one non-zero qpd.* counter on one Q0 cell of
      EA makes ZC-Q0-EA rc 1 (false, NCAP-NONZERO) and leaves ZC-Q0-EAN rc 0; the same on EAN flips only ZC-Q0-EAN.
"""
from __future__ import annotations

import dataclasses
import os
import shutil
import sys
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent.parent))            # legs/ (corun_nr.py)
ROUND, SCRATCH = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
DATA = SCRATCH / "data"
os.environ["HVB_DATA"] = str(DATA)

import corun_nr as cn                                  # noqa: E402
from hvb.config.load import default_corpora_dir, load_round   # noqa: E402
from hvb.read import engine                            # noqa: E402
from hvb.rehearse import faults, synth                 # noqa: E402
from hvb.rehearse.command import rehearsal_bindings    # noqa: E402
from hvb.rehearse.reduce import reduce_corpora         # noqa: E402
from hvb.run.plan import find_leg, plan_leg            # noqa: E402

R: list[bool] = []


def case(cid, desc, fn):
    try:
        ok, detail = fn()
    except Exception as exc:                           # an error is a FAIL
        ok, detail = False, f"ERROR {type(exc).__name__}: {exc} | {traceback.format_exc(limit=3)}"
    R.append(ok)
    print(f"CASE {cid} {'PASS' if ok else 'FAIL'} -- {desc} :: {detail}", flush=True)


def reduced():
    lr = load_round(ROUND)
    cdir = SCRATCH / "corpora"
    if not cdir.exists():
        reduce_corpora([cu.use for cu in lr.round.corpus], 1, default_corpora_dir(), cdir)
    return dataclasses.replace(load_round(ROUND, corpora_dir=cdir), corpora_governed=True)


def fixture(lr, legs):
    root = DATA / "stores" / lr.round.round.id
    if root.exists():
        faults.unlock(root)
        shutil.rmtree(root)
    root.parent.mkdir(parents=True, exist_ok=True)
    return synth.synthesize(lr, root, legs=legs, bindings=rehearsal_bindings(lr))


def ctx_of(st):
    cache = {}

    def loader(leg_id):
        if leg_id not in cache:
            cache[leg_id] = st.load(leg_id)
        return cache[leg_id]
    return engine.Ctx(st.lr, st.root, DATA, loader, reading_host=synth.HOST["name"])


def row_legs(lr, cond):
    out = []
    for lid in cond.legs:
        lg = find_leg(lr, lid)
        out += list(lg.of_legs) if lg.kind == "certificates" else [lid]
    return out


def member_sets(lr, legs, plans):
    return {lid: frozenset(c.member.code() for c in plans[lid].cells) for lid in legs}


def main() -> int:
    SCRATCH.mkdir(parents=True, exist_ok=True)
    live = load_round(ROUND)
    from hvb.stats import REGISTRY
    plans = {lg.id: plan_leg(live, lg.id) for lg in live.round.leg if lg.kind != "certificates"}

    def z1():
        lines, ok = [], True
        for c in live.round.condition:
            pop = REGISTRY[c.test].population
            legs = row_legs(live, c)
            ms = member_sets(live, legs, plans)
            uniform = len(set(ms.values())) == 1
            if pop != "certs" and not uniform:
                ok = False
            lines.append(f"{c.id}({pop}:{'+'.join(legs)})={'one' if uniform else 'MIXED'}")
        old = member_sets(live, ["EA", "EAN"], plans)
        bites = len(set(old.values())) == 2
        return ok and bites, (" ".join(lines) + f" | pre-C804 ZC-Q0 (EA+EAN): {'MIXED' if bites else 'one'} "
                              f"EA={sorted(old['EA'])} EAN={sorted(old['EAN'])}")
    case("z1", "every non-certificate condition reads legs with ONE member set (live config, kit planner)", z1)

    lr = reduced()

    def z2():
        st = fixture(lr, ["EA", "EAN", "CERT-QB", "CERT"])
        ctx = ctx_of(st)
        lines, ok = [], True
        for c in st.lr.round.condition:
            vf = engine.build_verdict_file(ctx, c)
            toks = [l for l in vf.verdict.lines if "STATS-MEMBERS" in l]
            ok = ok and not toks
            lines.append(f"{c.id}:rc={vf.verdict.rc}{':STATS-MEMBERS' if toks else ''}")
        zc = next(c for c in st.lr.round.condition if c.id == "ZC-Q0-EA")
        old = zc.model_copy(update={"id": "ZC-Q0", "legs": ("EA", "EAN")})
        vf = engine.build_verdict_file(ctx, old)
        bites = vf.verdict.rc == 2 and any("STATS-MEMBERS" in l for l in vf.verdict.lines)
        return ok and bites, (" ".join(lines) + f" | pre-C804 ZC-Q0 (EA+EAN): rc={vf.verdict.rc} "
                              f"{[l[:60] for l in vf.verdict.lines][:1]}")
    case("z2", "every condition read on a fixture of every leg: no STATS-MEMBERS; the pre-C804 ZC-Q0 is refused", z2)

    def zero_q0(st, leg, nonzero_uid=None):
        lc = faults.LegCopy(st.root, st.legs[leg].plan)
        recs = lc.journal()
        arm_of = {c.uid: c.arm for c in st.legs[leg].plan.cells}
        n = 0
        for r in recs:
            if r.get("type") == "attempt" and arm_of.get(r.get("uid")) == "Q0":
                for k in list(r.get("fields", {})):
                    if k.startswith("side.qpd."):
                        r["fields"][k] = "1" if (r["uid"] == nonzero_uid and k == "side.qpd.perturb_activations") else "0"
                        n += 1
        lc.set_journal(recs)
        lc.rerender()
        lc.restore_modes()
        return n

    def read_zc(st):
        ctx = ctx_of(st)
        out = {}
        for cid in ("ZC-Q0-EA", "ZC-Q0-EAN"):
            c = next(c for c in st.lr.round.condition if c.id == cid)
            rec = cn.run_condition(ctx, c, SCRATCH / f"out-z3-{cid}-{os.urandom(4).hex()}", cn.Journals(ctx), None)
            out[cid] = (rec["filtered_verdict_rc"], rec["byte_equal"])
        return out

    def z3():
        st = fixture(lr, ["EA", "EAN"])
        before = read_zc(st)
        nz = zero_q0(st, "EA") + zero_q0(st, "EAN")
        clean = read_zc(st)
        q0_ea = next(c.uid for c in st.legs["EA"].plan.cells if c.arm == "Q0" and c.tier == "corun"
                     and finals_ok(st, "EA", c.uid))
        zero_q0(st, "EA", nonzero_uid=q0_ea)
        f_ea = read_zc(st)
        zero_q0(st, "EA")
        q0_ean = next(c.uid for c in st.legs["EAN"].plan.cells if c.arm == "Q0" and c.tier == "corun"
                      and finals_ok(st, "EAN", c.uid))
        zero_q0(st, "EAN", nonzero_uid=q0_ean)
        f_ean = read_zc(st)
        ok = (nz > 0 and clean == {"ZC-Q0-EA": (0, True), "ZC-Q0-EAN": (0, True)}
              and f_ea["ZC-Q0-EA"][0] == 1 and f_ea["ZC-Q0-EAN"][0] == 0
              and f_ean["ZC-Q0-EA"][0] == 0 and f_ean["ZC-Q0-EAN"][0] == 1)
        return ok, (f"synthetic counters (kit's own values): {before} | all qpd.* zeroed ({nz} values): {clean} | one non-zero "
                    f"on EA {q0_ea[:40]}: {f_ea} | one non-zero on EAN {q0_ean[:40]}: {f_ean}")
    case("z3", "ZC-Q0-EA / ZC-Q0-EAN: true on all-zero qpd.* counters; a non-zero counter flips only its own leg's condition", z3)

    n = sum(R)
    rc = 0 if n == len(R) else 1
    print(f"RESULT rehearse_conditions_l0 rc={rc} cases={len(R)} pass={n} (synthetic, never evidence)")
    return rc


def finals_ok(st, leg, uid):
    from hvb.store.journal import Journal
    rep = Journal.replay((st.root / "legs" / leg / "cells.jsonl").read_bytes(), st.legs[leg].plan, allow_torn_tail=False)
    f = rep.final(uid)
    return f is not None and f.verdict == "ok" and f.fields.get("outcome") != "dnf_wall"


if __name__ == "__main__":
    sys.exit(main())
