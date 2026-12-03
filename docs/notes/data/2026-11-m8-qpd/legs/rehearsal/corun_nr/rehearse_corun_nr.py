#!/usr/bin/env python3
"""Rehearsal / mutation cases m1-m6 of legs/corun_nr.py (DECLARATION-QPD-EXEC M-2, rulings C751-1, C752-N1, C752-N2).

    rehearse_corun_nr.py <round.toml> <land/round.toml.in rendered for SHIP-QP> <scratch-dir>

Fixtures are the kit's own synthetic COMPLETE stores (hvb.rehearse.synth.synthesize over the round, corpora reduced to one
problem per set exactly as `hvb rehearse --problems-per-set 1`), written under a scratch data root that stands in for
$HVB_DATA (so decide's bind_manifests resolves the cited manifests there).  A case plants journal sequences with the kit's
own rehearsal editors (faults.rewrite_cell + LegCopy.rerender: the kit loader accepts the result), runs corun_nr's code
against the store, then REMOVES the guarded property (corun_nr.FORCING = False; for m4 corun_nr.FLAG_ONLY = True; for m6 a
filter that drops one pair) and requires the guarded outcome to change.  A case whose mutation leaves the outcome unchanged
is FAIL (a failed instrument: STOP).  Synthetic, never evidence.
"""
from __future__ import annotations

import dataclasses
import json
import os
import shutil
import sys
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent.parent))          # legs/ (corun_nr.py)

ROUND, LAND, SCRATCH = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
DATA = SCRATCH / "data"
os.environ["HVB_DATA"] = str(DATA)

import corun_nr as cn                                 # noqa: E402
from hvb.config.load import default_corpora_dir, load_round   # noqa: E402
from hvb.read import engine                           # noqa: E402
from hvb.rehearse import faults, synth                # noqa: E402
from hvb.rehearse.command import rehearsal_bindings   # noqa: E402
from hvb.rehearse.reduce import reduce_corpora        # noqa: E402
from hvb.stats.verdict import canonical               # noqa: E402

RESULTS: list[bool] = []


def reduced(round_path: Path, tag: str):
    lr = load_round(round_path)
    refs = [cu.use for cu in lr.round.corpus]
    cdir = SCRATCH / f"corpora-{tag}"
    if not cdir.exists():
        reduce_corpora(refs, 1, default_corpora_dir(), cdir)
    lr = load_round(round_path, corpora_dir=cdir)
    return dataclasses.replace(lr, corpora_governed=True)


def fixture(lr, legs, name, model=None):
    root = DATA / "stores" / lr.round.round.id
    if root.exists():
        faults.unlock(root)
        shutil.rmtree(root)
    root.parent.mkdir(parents=True, exist_ok=True)
    st = synth.synthesize(lr, root, legs=legs, bindings=rehearsal_bindings(lr), model=model)
    return st


def ctx_of(st):
    cache = {}

    def loader(leg_id):
        if leg_id not in cache:
            cache[leg_id] = st.load(leg_id)
        return cache[leg_id]
    return engine.Ctx(st.lr, st.root, DATA, loader, reading_host=synth.HOST["name"])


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


def kit_class(pop, key):
    return next(p[0] for p in pop._pairs if p[1] == key)


def case(cid, desc, fn):
    try:
        ok, detail = fn()
    except Exception as exc:                          # an error is a FAIL, never a skip
        ok, detail = False, f"ERROR {type(exc).__name__}: {exc} | {traceback.format_exc(limit=3)}"
    RESULTS.append(ok)
    print(f"CASE {cid} {'PASS' if ok else 'FAIL'} -- {desc} :: {detail}", flush=True)


def reset_mutations():
    cn.FORCING, cn.FLAG_ONLY = True, False


def run_cond(st, cond_id, out):
    cond = next(c for c in st.lr.round.condition if c.id == cond_id)
    ctx = ctx_of(st)
    if out.exists():
        faults.unlock(out)
        shutil.rmtree(out)
    rec = cn.run_condition(ctx, cond, out, cn.Journals(ctx), None)
    vb = (out / "filtered" / f"{cond_id}.verdict.json").read_bytes()
    return rec, vb


def main() -> int:
    SCRATCH.mkdir(parents=True, exist_ok=True)
    lr = reduced(ROUND, "round")
    llr = reduced(LAND, "land")

    # ---- m1 / m5 / m4 / m6 on EA (+ N0-QP for the identity path), condition R1TC-QP (tail_guard, paired)
    def m1():
        reset_mutations()
        st = fixture(lr, ["EA"], "m1")
        key, cells = pick(st, "EA", ("QB", "QP"))
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["QP"].uid: ["pool-wall", "excl-wall"]})
        rec, vb = run_cond(st, "R1TC-QP", SCRATCH / "out-m1")
        forced = [f["key"] for f in rec["forced_pairs"]]
        pos = forced == [key] and rec["forced_pairs"][0]["kit_class"] == "ONE_WALL" and not rec["byte_equal"]
        cn.FORCING = False
        rec2, vb2 = run_cond(st, "R1TC-QP", SCRATCH / "out-m1-mut")
        reset_mutations()
        bites = rec2["forced_pairs"] == [] and vb2 != vb
        return pos and bites, (f"filtered: forced={forced} kit_class=ONE_WALL->NOT_REACHED self_check ok rc={rec['filtered_verdict_rc']} "
                               f"| filter removed: forced={len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m1", "standard condition: pool-walled on both arms, QB's exclusive re-run reached -> NOT_REACHED", m1)

    def m4():
        reset_mutations()
        st = fixture(lr, ["EA"], "m4")
        key, cells = pick(st, "EA", ("QB", "QP"))
        plant(st, "EA", {cells["QB"].uid: ["pool-error", "solo-wall", "excl-ok"], cells["QP"].uid: ["pool-wall", "excl-wall"]})
        rec, vb = run_cond(st, "R1TC-QP", SCRATCH / "out-m4")
        pos = rec["forced_pairs"] == [] and rec["byte_equal"]
        cn.FLAG_ONLY = True
        rec2, vb2 = run_cond(st, "R1TC-QP", SCRATCH / "out-m4-mut")
        reset_mutations()
        bites = [f["key"] for f in rec2["forced_pairs"]] == [key] and vb2 != vb
        return pos and bites, (f"phase rule: forced=0 (pair stays a DIFF, byte_equal=1) | flag-only rule: forced="
                               f"{len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m4", "pool error -> solo wall -> exclusive reached on QB, QP pool-walled: NOT forced", m4)

    def m5():
        reset_mutations()
        st = fixture(lr, ["EA"], "m5")
        key, cells = pick(st, "EA", ("QB", "QP"))
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["QP"].uid: ["pool-wall", "excl-ok"]})
        rec, vb = run_cond(st, "R1TC-QP", SCRATCH / "out-m5")
        forced = [f["key"] for f in rec["forced_pairs"]]
        pos = forced == [key] and rec["forced_pairs"][0]["kit_class"] == "BOTH_REACHED"
        cn.FORCING = False
        rec2, vb2 = run_cond(st, "R1TC-QP", SCRATCH / "out-m5-mut")
        reset_mutations()
        bites = rec2["forced_pairs"] == [] and vb2 != vb
        return pos and bites, (f"filtered: forced={forced} kit_class=BOTH_REACHED->NOT_REACHED | filter removed: "
                               f"forced={len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m5", "pool-walled on both arms, both exclusive re-runs reached -> MUST be NOT_REACHED", m5)

    def m6():
        reset_mutations()
        st = fixture(lr, ["EA", "N0-QP"], "m6")
        ctx = ctx_of(st)
        lines = []
        ok = True
        for cid in ("R1TC-QP", "N0-QP", "NCAPc"):
            rec, vb = run_cond(st, cid, SCRATCH / f"out-m6-{cid}")
            cond = next(c for c in st.lr.round.condition if c.id == cid)
            kb = canonical(engine.build_verdict_file(ctx, cond))
            good = rec["forced_pairs"] == [] and rec["byte_equal"] and vb == kb
            ok = ok and good
            lines.append(f"{cid}({rec['population']}) byte_equal={int(vb == kb)}")
        # walls exist in the fixture (OutcomeModel walled_problems=1): kit NOT_REACHED pairs, which the filter leaves as they are
        pop = engine.POPULATIONS["paired"](ctx, next(c for c in st.lr.round.condition if c.id == "R1TC-QP"), None,
                                           engine.load_legs(ctx, next(c for c in st.lr.round.condition if c.id == "R1TC-QP")))
        n_nr = len(pop.not_reached())
        # mutation: a filter that drops one pair while forcing none -> the byte-equality guard must refuse (CORUN-NR-REPRO)
        orig = cn.filter_population

        def broken(p, legs, j):
            from hvb.store.reading import _PRIVATE, PairedPopulation
            new, forced = orig(p, legs, j)
            return PairedPopulation(_token=_PRIVATE, arms=new.arms, relaxations=new.relaxations, pairs=new._pairs[1:],
                                    cache_hits=new.cache_hits), forced
        cn.filter_population = broken
        try:
            run_cond(st, "R1TC-QP", SCRATCH / "out-m6-mut")
            bites, tok = False, "no refusal"
        except cn.Stop as s:
            bites, tok = s.token == "CORUN-NR-REPRO", s.token
        finally:
            cn.filter_population = orig
        return ok and n_nr > 0 and bites, (" ".join(lines) + f" (kit NOT_REACHED pairs present: {n_nr}) | mutated filter: "
                                           f"refused {tok}")
    case("m6", "no CORUN-NR pair the kit admits: filtered file == the kit's own hvb read file, byte for byte", m6)

    # ---- m2: N-CAP population (EA + EAN, member 0, Q0 vs QB)
    def m2():
        reset_mutations()
        st = fixture(lr, ["EA", "EAN"], "m2")
        key, cells = pick(st, "EA", ("QB", "Q0"), member0=True)
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["Q0"].uid: ["pool-wall", "excl-wall"]})
        ctx = ctx_of(st)
        out = SCRATCH / "out-m2"
        doc = cn.ncap_population(ctx, cn.Journals(ctx), out)
        cls = next(p["class"] for p in doc["pairs"] if p["key"] == key)
        pos = cls == "NOT_REACHED" and [f["key"] for f in doc["forced_pairs"]] == [key]
        cn.FORCING = False
        doc2 = cn.ncap_population(ctx, cn.Journals(ctx), SCRATCH / "out-m2-mut")
        reset_mutations()
        cls2 = next(p["class"] for p in doc2["pairs"] if p["key"] == key)
        bites = cls2 == "ONE_WALL" and doc2["counts_filtered"] != doc["counts_filtered"]
        return pos and bites, (f"NCAP-POP class={cls} counts={doc['counts_filtered']} | filter removed: class={cls2} "
                               f"counts={doc2['counts_filtered']} (legs/n_cap.py's own count change is owed with n_cap.py)")
    case("m2", "N-CAP: the planted pair NOT_REACHED in NCAP-POP.json; counts change without the filter", m2)

    # ---- m3: the LAND round (rendered template, SHIP-QP placeholder), condition LAND-ID (identity)
    def m3():
        reset_mutations()
        # arms without synthetic count effects, so the identity verdict turns only on the planted pair (run 1 FAILED this case
        # only because the default OutcomeModel moves non-baseline counts: both LAND arms are non-baseline, so DIFF rows made
        # rc 1 on both sides although the pair was forced and the verdict changed; see rehearse_corun_nr-run1.log)
        st = fixture(llr, ["LAND"], "m3", model=synth.OutcomeModel(arm_effect_every=0, arm_outcome_every=0))
        ship = next(a.name for a in st.lr.round.arm if a.name not in ("QB", "LAND"))
        key, cells = pick(st, "LAND", (ship, "LAND"))
        plant(st, "LAND", {cells[ship].uid: ["pool-wall", "excl-ok"], cells["LAND"].uid: ["pool-wall", "excl-wall"]})
        rec, vb = run_cond(st, "LAND-ID", SCRATCH / "out-m3")
        forced = [f["key"] for f in rec["forced_pairs"]]
        pos = forced == [key] and not rec["byte_equal"]
        cn.FORCING = False
        rec2, vb2 = run_cond(st, "LAND-ID", SCRATCH / "out-m3-mut")
        reset_mutations()
        v1, v2 = json.loads(vb), json.loads(vb2)
        ow1 = [ln for ln in v1["verdict"]["lines"] if ln.lstrip("!").startswith("ONE-WALL")]
        ow2 = [ln for ln in v2["verdict"]["lines"] if ln.lstrip("!").startswith("ONE-WALL")]
        pos = pos and not ow1 and rec["filtered_verdict_rc"] in (0, 3)
        bites = rec2["forced_pairs"] == [] and vb2 != vb and bool(ow2) and rec2["filtered_verdict_rc"] == 1
        return pos and bites, (f"LAND-ID filtered: forced={forced} rc={rec['filtered_verdict_rc']} one_wall_lines={len(ow1)} "
                               f"(kit rc={rec['kit_verdict_rc']}) | filter removed: rc={rec2['filtered_verdict_rc']} "
                               f"one_wall_lines={len(ow2)} verdict_changed={int(vb2 != vb)}")
    case("m3", "LAND round: planted pair NOT_REACHED in LAND-ID's filtered verdict; changes without the filter", m3)

    n = sum(RESULTS)
    rc = 0 if n == len(RESULTS) else 1
    print(f"RESULT rehearse_corun_nr rc={rc} cases={len(RESULTS)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
