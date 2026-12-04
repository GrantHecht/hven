#!/usr/bin/env python3
"""Rehearsal / mutation cases m1-m6 of legs/corun_nr.py (DECLARATION-QPD-EXEC M-2, rulings C751-1, C752-N1, C752-N2).

    rehearse_corun_nr.py <round.toml> <land/round.toml.in rendered for SHIP-QP> <scratch-dir>

Cases m1-m6 (M-2) and c1-c4 (the cache-hit path, settler ruling C757 item 4; hybrid fixture, see c1-c4 below).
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

    # ---- c1-c4: the CACHE-HIT path (settler ruling C757 item 4; M-2 "a cache hit is read from the SOURCE leg's journal").
    # Every real EA QB row is a cache hit of ER.  The kit's rehearsal tooling cannot write a cache hit the kit LOADER accepts:
    # synth.synthesize writes Attempt / CertReading records only, faults.py has no cache editor, and a loader-accepted hit
    # needs the S7 re-derivations (key pins from the leg's build/host evidence, the slice's cache_env, check_source's native
    # load of the source leg), which only a real `hvb run` against a populated row cache produces (run/leg.py:571).  So the
    # fixture is a HYBRID, disclosed: (1) a loader-accepted synthetic store of ER + EA, with the planted ER QB sequence
    # pool-wall -> exclusive-ok and EA's QB uid carrying the same final attempt (so the kit's own population is exactly the one
    # a real hit gives: QB reached by its exclusive re-run, QP walled = ONE_WALL); the kit population and every leg's plan are
    # taken from that load; (2) THEN EA's journal on disk is rewritten so that the QB uid's only record is a real
    # `CachedAttempt` (the kit's pydantic model; Journal.replay's structural rules, cached_record_fault, accept it) citing
    # ER/<uid> with ER's final attempt, exactly as run/leg.py:571 writes it.  corun_nr's Journals reads the journals from disk,
    # so it sees the hit and must follow it.  What this does not exercise: the F1 self_check path over a cache-hit leg (decide's
    # bind_manifests would re-load the rewritten EA and refuse it), so c1-c4 call filter_population directly.
    from hvb.errors import HvbError
    from hvb.store import cache as kcache
    from hvb.store.journal import Attempt, CacheSource, CachedAttempt

    def lookup_removed(self, leg_id, uid, depth=0):
        """MUTATION: corun_nr's outcome with the source-leg lookup removed -- a cache hit is classified from the cached attempt
        itself (no pool attempt in this leg -> `reached`), never from the source leg's journal."""
        rep, plan, _ = self.replay(leg_id)
        recs = rep.records.get(uid)
        if recs and isinstance(recs[-1], CachedAttempt):
            a = recs[-1].attempt
            return ("wall" if (a.phase == "pool" and a.verdict == "wall") else "reached"), [{"leg": leg_id, "uid": uid, "lookup": "removed"}]
        return orig_outcome(self, leg_id, uid, depth)
    orig_outcome = cn.Journals.outcome

    def hit_fixture(tag):
        """(store, kit population of R1TC-QP's paired read, legs, pair key, EA QB uid, ER QB uid, ctx)."""
        st = fixture(lr, ["ER", "EA"], tag)
        rep_er = finals(st, "ER")
        er_by_key = {c.pair_key: c for c in st.legs["ER"].plan.cells if c.arm == "QB"}
        skip = set()
        while True:
            key, cells = pick(st, "EA", ("QB", "QP"), skip=skip)
            erc = er_by_key.get(key)
            if erc is not None and erc.tier == "corun" and rep_er.final(erc.uid) is not None and rep_er.final(erc.uid).verdict == "ok":
                break
            skip.add(key)
        plant(st, "ER", {erc.uid: ["pool-wall", "excl-ok"]})
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["QP"].uid: ["pool-wall", "excl-wall"]})
        ctx = ctx_of(st)
        cond = next(c for c in st.lr.round.condition if c.id == "R1TC-QP")
        legs = engine.load_legs(ctx, cond)                    # the kit loader accepts ER and EA here (before the rewrite)
        from hvb.store.load import Loaded
        assert isinstance(ctx.loader("ER"), Loaded), "the kit loader refuses the planted ER"   # cached in ctx: plan_of(ER)
        assert isinstance(ctx.loader("EA"), Loaded), "the kit loader refuses the planted EA"
        pop = engine.POPULATIONS["paired"](ctx, cond, None, legs)
        kc = kit_class(pop, key)
        # rewrite EA's QB uid into a CachedAttempt of ER/<uid> (run/leg.py:571 form)
        er_rep = finals(st, "ER")
        src_att = er_rep.final(erc.uid)
        er_man = st.root / "legs" / "ER" / "MANIFEST.json"
        lc = faults.LegCopy(st.root, st.legs["EA"].plan)
        recs = [r for r in lc.journal() if r.get("uid") != cells["QB"].uid]
        sid = faults._slice_ids(recs, "corun")[0]
        b, e = faults._slice_bounds(recs, sid)
        doc = {"format": "qpd-rehearsal-hit/1", "pins": {"uid": cells["QB"].uid}, "env": {}}
        src = CacheSource(round_id=st.lr.round.round.id, leg_id="ER", uid=erc.uid,
                          manifest_sha256=cn.sha(er_man.read_bytes()), grade="GOVERNED", relaxations=(),
                          kit_tree=str(getattr(er_rep.header, "kit_tree", None) or "5" * 40),
                          measured_utc=src_att.start_utc, tier=kcache.tier_of(src_att))
        hit = CachedAttempt(type="cached", v=2, slice=sid, uid=cells["QB"].uid, n=1, key=kcache.key_of(doc), doc=doc,
                            cls=kcache.class_of(src_att), source=src, attempt=src_att.model_copy(update={"uid": cells["QB"].uid}),
                            applied_utc=src_att.end_utc, final=True)
        recs.insert(e if e is not None else len(recs), hit.model_dump(mode="json"))
        lc.set_journal(recs)
        lc.restore_modes()
        # non-vacuity: the rewritten EA journal replays; its QB uid is a cache hit with NO pool attempt of its own
        rep_ea = finals(st, "EA")
        qrec = rep_ea.records[cells["QB"].uid]
        assert len(qrec) == 1 and isinstance(qrec[0], CachedAttempt), "EA QB uid is not a lone CachedAttempt"
        assert not any(isinstance(r, Attempt) and r.phase == "pool" for r in qrec)
        ersrc = er_rep.records[erc.uid]
        assert any(isinstance(r, Attempt) and r.phase == "pool" and r.verdict == "wall" for r in ersrc), "source carries no pool wall"
        return st, pop, [rl.leg for rl in legs.values()], key, cells["QB"].uid, erc.uid, ctx, kc

    def c1():
        reset_mutations()
        cn.Journals.outcome = orig_outcome
        st, pop, legs, key, quid, eruid, ctx, kc = hit_fixture("c1")
        new, forced = cn.filter_population(pop, legs, cn.Journals(ctx))
        fk = [f["key"] for f in forced]
        chain = forced[0]["arms"]["QB"]["attempts"] if forced else []
        followed = bool(chain) and chain[0].get("cached_from") == f"ER/{eruid}" and any(
            a.get("leg") == "ER" and a.get("phase") == "pool" and a.get("verdict") == "wall" for a in chain[1:])
        pos = fk == [key] and kit_class(new, key) == "NOT_REACHED" and kc in ("ONE_WALL", "BOTH_REACHED") and followed
        cn.Journals.outcome = lookup_removed
        try:
            new2, forced2 = cn.filter_population(pop, legs, cn.Journals(ctx))
        finally:
            cn.Journals.outcome = orig_outcome
        bites = forced2 == [] and kit_class(new2, key) == kc
        return pos and bites, (f"filtered: kit_class={kc} -> {kit_class(new, key)} forced={fk} QB chain cached_from="
                               f"{chain[0].get('cached_from') if chain else None} source pool wall followed={int(followed)} | "
                               f"source lookup removed: forced={len(forced2)} class={kit_class(new2, key)}")
    case("c1", "cache hit: QB (EA) is a hit of ER whose journal carries the POOL wall, QP pool-walled -> NOT_REACHED; "
               "removing the source-leg lookup changes the answer", c1)

    def c2():
        reset_mutations()
        cn.Journals.outcome = orig_outcome
        st, pop, legs, key, quid, eruid, ctx, kc = hit_fixture("c2")
        jp = st.root / "legs" / "ER" / "cells.jsonl"
        faults.unlock(st.root)
        jp.rename(jp.with_suffix(".jsonl.moved"))
        try:
            cn.filter_population(pop, legs, cn.Journals(ctx))
            pos, tok = False, "no refusal (treated as reached)"
        except cn.Stop as s:
            pos, tok = s.token == "CORUN-NR-JOURNAL", s.token
        cn.Journals.outcome = lookup_removed
        try:
            new2, forced2 = cn.filter_population(pop, legs, cn.Journals(ctx))
            bites, tok2 = True, f"no refusal, class={kit_class(new2, key)} forced={len(forced2)}"
        except Exception as exc:                          # noqa: BLE001
            bites, tok2 = False, f"refused {type(exc).__name__}"
        finally:
            cn.Journals.outcome = orig_outcome
        return pos and bites, f"source journal MISSING: refused {tok} | lookup removed: {tok2}"
    case("c2", "cache hit whose SOURCE journal is missing -> refused (fail-closed, CORUN-NR-JOURNAL), not reached", c2)

    def c3():
        reset_mutations()
        cn.Journals.outcome = orig_outcome
        st, pop, legs, key, quid, eruid, ctx, kc = hit_fixture("c3")
        jp = st.root / "legs" / "ER" / "cells.jsonl"
        faults.unlock(st.root)
        jp.write_bytes(b"{not json\n")
        try:
            cn.filter_population(pop, legs, cn.Journals(ctx))
            pos, tok = False, "no refusal (treated as reached)"
        except cn.Stop as s:
            pos, tok = False, f"Stop {s.token} (unexpected: not the kit's replay refusal)"
            pos = s.token in ("CORUN-NR-JOURNAL",)
        except HvbError as exc:
            pos, tok = exc.rc == 2, f"kit replay refusal {exc.token} rc {exc.rc} (corun_nr CLI: RESULT rc=2 {exc.token})"
        cn.Journals.outcome = lookup_removed
        try:
            new2, forced2 = cn.filter_population(pop, legs, cn.Journals(ctx))
            bites, tok2 = True, f"no refusal, class={kit_class(new2, key)} forced={len(forced2)}"
        except Exception as exc:                          # noqa: BLE001
            bites, tok2 = False, f"refused {type(exc).__name__}"
        finally:
            cn.Journals.outcome = orig_outcome
        return pos and bites, f"source journal UNREADABLE: {tok} | lookup removed: {tok2}"
    case("c3", "cache hit whose SOURCE journal is unreadable -> refused rc 2 (fail-closed), not reached", c3)

    def c4():
        reset_mutations()
        cn.Journals.outcome = orig_outcome
        st, pop, legs, key, quid, eruid, ctx, kc = hit_fixture("c4")
        lc = faults.LegCopy(st.root, st.legs["EA"].plan)
        recs = lc.journal()
        for r in recs:
            if r.get("type") == "cached" and r.get("uid") == quid:
                r["source"]["uid"] = "0" * len(eruid) if eruid else "missing-uid"
        lc.set_journal(recs)
        lc.restore_modes()
        try:
            cn.filter_population(pop, legs, cn.Journals(ctx))
            pos, tok = False, "no refusal (treated as reached)"
        except cn.Stop as s:
            pos, tok = s.token == "CORUN-NR-JOURNAL", s.token
        cn.Journals.outcome = lookup_removed
        try:
            new2, forced2 = cn.filter_population(pop, legs, cn.Journals(ctx))
            bites, tok2 = True, f"no refusal, class={kit_class(new2, key)} forced={len(forced2)}"
        except Exception as exc:                          # noqa: BLE001
            bites, tok2 = False, f"refused {type(exc).__name__}"
        finally:
            cn.Journals.outcome = orig_outcome
        return pos and bites, f"cache hit citing a uid ABSENT from the source journal: refused {tok} | lookup removed: {tok2}"
    case("c4", "cache hit citing a source uid the source journal does not hold -> refused (fail-closed)", c4)

    n = sum(RESULTS)
    rc = 0 if n == len(RESULTS) else 1
    print(f"RESULT rehearse_corun_nr rc={rc} cases={len(RESULTS)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
