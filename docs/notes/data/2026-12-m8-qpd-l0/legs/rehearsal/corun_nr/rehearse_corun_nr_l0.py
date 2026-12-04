#!/usr/bin/env python3
"""QPD-L0 COPY (settler ruling C802 Q2) of 2026-11-m8-qpd/legs/rehearsal/corun_nr/rehearse_corun_nr.py (blob 50ab6b72), re-run
against the L0 round config.  It imports corun_nr from THIS round's legs/ (HERE.parent.parent: the copy, blob ed835913).

NOT a paths-only adaptation: the source driver hard-codes the terminated round's arm QP, conditions R1TC-QP / N0-QP / NCAPc,
legs N0-QP / ER / LAND and a rendered LAND template argument, none of which exist in round 2026-12-qpd-l0.  The changes, in
full (every other line is the source's):
  argv           <round.toml> <scratch-dir>; the LAND template argument is dropped (no L0 LAND template exists yet).
  m1, m4, m5     arm "QP" -> "Q0" (pick tuple and plant key); condition "R1TC-QP" -> "R1TC-Q0" (the same tail_guard block,
                 PARAM-EQUALITY BYTE-EQUAL apart from the arm).  Expectations unchanged.
  m6             fixture legs ["EA", "N0-QP"] -> ["EA", "EAN", "CERT-QB"]; conditions ("R1TC-QP", "N0-QP", "NCAPc") ->
                 ("R1TC-Q0", "R1NLP-Q0", "ZC-Q0-EA", "ZC-Q0-EAN", "V2-QB"): paired on EA, paired on EAN, single
                 (ZC-Q0-EA / ZC-Q0-EAN, NCAPc's reader, C804) on EA and on EAN, certs (the step-11 V2-QB pass-through).  L0 has no identity condition, so the identity path is not
                 exercised.  The mutation (a filter that drops a pair) is unchanged.
  m2 (F2 NCAP)   NOT RUN: L0 produces no F2 / NCAP-POP (DECLARATION-QPD-L0 section 5); `--ncap` is never passed.  The
                 ncap_population path (hard-coded legs EA/EAN, arms QB/Q0, member 0) stays dead code in L0.
  m3 (F3 LAND)   NOT RUN, OWED: the L0 LAND template is copied with its own pin only after SHIP-CAP (section 4 "Landing");
                 its F3 rehearsal is owed with that copy, before the LAND round's first read.
  c1-c4          NOT RUN: they need a same-round cache SOURCE leg (ER); L0 has none and `[run] cache = false`.  Replaced by
  x1             (new) a CachedAttempt planted in EA citing another round (2026-12-qpd-x / ER) must be refused
                 CORUN-NR-SOURCE; with the source lookup removed (the c1-c4 mutation) it is silently classified instead.
Synthetic, never evidence.  Source docstring follows.

Rehearsal / mutation cases m1-m6 of legs/corun_nr.py (DECLARATION-QPD-EXEC M-2, rulings C751-1, C752-N1, C752-N2).

    rehearse_corun_nr_l0.py <round.toml> <scratch-dir>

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

ROUND, SCRATCH = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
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

    # ---- m1 / m5 / m4 / m6 on EA (L0 COPY: arm Q0, condition R1TC-Q0; m6 adds EAN and CERT-QB, no identity path)
    def m1():
        reset_mutations()
        st = fixture(lr, ["EA"], "m1")
        key, cells = pick(st, "EA", ("QB", "Q0"))
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["Q0"].uid: ["pool-wall", "excl-wall"]})
        rec, vb = run_cond(st, "R1TC-Q0", SCRATCH / "out-m1")
        forced = [f["key"] for f in rec["forced_pairs"]]
        pos = forced == [key] and rec["forced_pairs"][0]["kit_class"] == "ONE_WALL" and not rec["byte_equal"]
        cn.FORCING = False
        rec2, vb2 = run_cond(st, "R1TC-Q0", SCRATCH / "out-m1-mut")
        reset_mutations()
        bites = rec2["forced_pairs"] == [] and vb2 != vb
        return pos and bites, (f"filtered: forced={forced} kit_class=ONE_WALL->NOT_REACHED self_check ok rc={rec['filtered_verdict_rc']} "
                               f"| filter removed: forced={len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m1", "standard condition: pool-walled on both arms, QB's exclusive re-run reached -> NOT_REACHED", m1)

    def m4():
        reset_mutations()
        st = fixture(lr, ["EA"], "m4")
        key, cells = pick(st, "EA", ("QB", "Q0"))
        plant(st, "EA", {cells["QB"].uid: ["pool-error", "solo-wall", "excl-ok"], cells["Q0"].uid: ["pool-wall", "excl-wall"]})
        rec, vb = run_cond(st, "R1TC-Q0", SCRATCH / "out-m4")
        pos = rec["forced_pairs"] == [] and rec["byte_equal"]
        cn.FLAG_ONLY = True
        rec2, vb2 = run_cond(st, "R1TC-Q0", SCRATCH / "out-m4-mut")
        reset_mutations()
        bites = [f["key"] for f in rec2["forced_pairs"]] == [key] and vb2 != vb
        return pos and bites, (f"phase rule: forced=0 (pair stays a DIFF, byte_equal=1) | flag-only rule: forced="
                               f"{len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m4", "pool error -> solo wall -> exclusive reached on QB, QP pool-walled: NOT forced", m4)

    def m5():
        reset_mutations()
        st = fixture(lr, ["EA"], "m5")
        key, cells = pick(st, "EA", ("QB", "Q0"))
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["Q0"].uid: ["pool-wall", "excl-ok"]})
        rec, vb = run_cond(st, "R1TC-Q0", SCRATCH / "out-m5")
        forced = [f["key"] for f in rec["forced_pairs"]]
        pos = forced == [key] and rec["forced_pairs"][0]["kit_class"] == "BOTH_REACHED"
        cn.FORCING = False
        rec2, vb2 = run_cond(st, "R1TC-Q0", SCRATCH / "out-m5-mut")
        reset_mutations()
        bites = rec2["forced_pairs"] == [] and vb2 != vb
        return pos and bites, (f"filtered: forced={forced} kit_class=BOTH_REACHED->NOT_REACHED | filter removed: "
                               f"forced={len(rec2['forced_pairs'])} verdict_changed={int(vb2 != vb)}")
    case("m5", "pool-walled on both arms, both exclusive re-runs reached -> MUST be NOT_REACHED", m5)

    def m6():
        reset_mutations()
        st = fixture(lr, ["EA", "EAN", "CERT-QB"], "m6")
        ctx = ctx_of(st)
        lines = []
        ok = True
        for cid in ("R1TC-Q0", "R1NLP-Q0", "ZC-Q0-EA", "ZC-Q0-EAN", "V2-QB"):
            rec, vb = run_cond(st, cid, SCRATCH / f"out-m6-{cid}")
            cond = next(c for c in st.lr.round.condition if c.id == cid)
            kb = canonical(engine.build_verdict_file(ctx, cond))
            good = rec["forced_pairs"] == [] and rec["byte_equal"] and vb == kb
            ok = ok and good
            lines.append(f"{cid}({rec['population']}) byte_equal={int(vb == kb)}")
        # walls exist in the fixture (OutcomeModel walled_problems=1): kit NOT_REACHED pairs, which the filter leaves as they are
        pop = engine.POPULATIONS["paired"](ctx, next(c for c in st.lr.round.condition if c.id == "R1TC-Q0"), None,
                                           engine.load_legs(ctx, next(c for c in st.lr.round.condition if c.id == "R1TC-Q0")))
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
            run_cond(st, "R1TC-Q0", SCRATCH / "out-m6-mut")
            bites, tok = False, "no refusal"
        except cn.Stop as s:
            bites, tok = s.token == "CORUN-NR-REPRO", s.token
        finally:
            cn.filter_population = orig
        return ok and n_nr > 0 and bites, (" ".join(lines) + f" (kit NOT_REACHED pairs present: {n_nr}) | mutated filter: "
                                           f"refused {tok}")
    case("m6", "no CORUN-NR pair the kit admits: filtered file == the kit's own hvb read file, byte for byte", m6)

    # ---- x1 (L0 COPY, new; replaces c1-c4): a cache hit from ANOTHER round must be refused (L0 runs with cache = false, so
    # no CachedAttempt is expected at all; if one appears it must not be classified).  Fixture: a loader-accepted synthetic EA
    # with the planted QB pool-wall -> exclusive-ok and Q0 pool-wall -> exclusive-wall (the kit population is taken from that
    # load), THEN EA's journal on disk rewritten so the QB uid's only record is a CachedAttempt citing round 2026-12-qpd-x /
    # ER (the c1-c4 construction, run/leg.py:571 form).  corun_nr reads the journal from disk and must refuse
    # CORUN-NR-SOURCE.  Mutation: the source-leg lookup removed (c1-c4's `lookup_removed`) -> no refusal.
    from hvb.store import cache as kcache
    from hvb.store.journal import CacheSource, CachedAttempt
    orig_outcome = cn.Journals.outcome

    def lookup_removed(self, leg_id, uid, depth=0):
        rep, plan, _ = self.replay(leg_id)
        recs = rep.records.get(uid)
        if recs and isinstance(recs[-1], CachedAttempt):
            a = recs[-1].attempt
            return ("wall" if (a.phase == "pool" and a.verdict == "wall") else "reached"), [{"leg": leg_id, "uid": uid, "lookup": "removed"}]
        return orig_outcome(self, leg_id, uid, depth)

    def x1():
        reset_mutations()
        cn.Journals.outcome = orig_outcome
        st = fixture(lr, ["EA"], "x1")
        key, cells = pick(st, "EA", ("QB", "Q0"))
        plant(st, "EA", {cells["QB"].uid: ["pool-wall", "excl-ok"], cells["Q0"].uid: ["pool-wall", "excl-wall"]})
        ctx = ctx_of(st)
        cond = next(c for c in st.lr.round.condition if c.id == "R1TC-Q0")
        legs = engine.load_legs(ctx, cond)
        pop = engine.POPULATIONS["paired"](ctx, cond, None, legs)
        rep = finals(st, "EA")
        src_att = rep.final(cells["QB"].uid)
        lc = faults.LegCopy(st.root, st.legs["EA"].plan)
        recs = [r for r in lc.journal() if r.get("uid") != cells["QB"].uid]
        sid = faults._slice_ids(recs, "corun")[0]
        b, e = faults._slice_bounds(recs, sid)
        doc = {"format": "qpd-rehearsal-hit/1", "pins": {"uid": cells["QB"].uid}, "env": {}}
        src = CacheSource(round_id="2026-12-qpd-x", leg_id="ER", uid=cells["QB"].uid, manifest_sha256="0" * 64,
                          grade="GOVERNED", relaxations=(), kit_tree="5" * 40, measured_utc=src_att.start_utc,
                          tier=kcache.tier_of(src_att))
        hit = CachedAttempt(type="cached", v=2, slice=sid, uid=cells["QB"].uid, n=1, key=kcache.key_of(doc), doc=doc,
                            cls=kcache.class_of(src_att), source=src, attempt=src_att, applied_utc=src_att.end_utc, final=True)
        recs.insert(e if e is not None else len(recs), hit.model_dump(mode="json"))
        lc.set_journal(recs)
        lc.restore_modes()
        qrec = finals(st, "EA").records[cells["QB"].uid]
        assert len(qrec) == 1 and isinstance(qrec[0], CachedAttempt), "EA QB uid is not a lone CachedAttempt"
        try:
            cn.filter_population(pop, [rl.leg for rl in legs.values()], cn.Journals(ctx))
            pos, tok = False, "no refusal (classified)"
        except cn.Stop as s:
            pos, tok = s.token == "CORUN-NR-SOURCE", s.token
        cn.Journals.outcome = lookup_removed
        try:
            new2, forced2 = cn.filter_population(pop, [rl.leg for rl in legs.values()], cn.Journals(ctx))
            bites, tok2 = True, f"no refusal, class={kit_class(new2, key)} forced={len(forced2)}"
        except Exception as exc:                          # noqa: BLE001
            bites, tok2 = False, f"refused {type(exc).__name__}"
        finally:
            cn.Journals.outcome = orig_outcome
        return pos and bites, f"cache hit from round 2026-12-qpd-x: refused {tok} | lookup removed: {tok2}"
    case("x1", "a cache hit citing ANOTHER round (L0 runs cache = false) -> refused CORUN-NR-SOURCE, never classified", x1)

    n = sum(RESULTS)
    rc = 0 if n == len(RESULTS) else 1
    print(f"RESULT rehearse_corun_nr rc={rc} cases={len(RESULTS)} pass={n} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main())
