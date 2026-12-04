#!/usr/bin/env python3
"""QPD owed instrument `legs/corun_nr.py` -- the round-local CORUN-NR filter (DECLARATION-QPD-EXEC M-2, rulings C751-1,
C752-N1, C752-N2).  Run with the pinned interpreter, PYTHONPATH = the kit export, HVB_DATA set.

    corun_nr.py <round.toml> --out DIR (--condition ID ... | --all) [--kit-dir DIR] [--ncap] [--corpora-dir DIR]

--corpora-dir DIR is the kit's own option, passed to the kit's load_round: corpora read from DIR make the round UNGOVERNED
(SELF-CORPORA; a line `UNGOVERNED ...` is printed).  It exists for rehearsal rounds only (case c5, ruling C759-1); round
2026-12-qpd-x and the LAND round never pass it, and decide refuses an ungoverned verdict file of a governed round.

Rule (M-2, Terms).  The PLANNED-TIER OUTCOME of a kit uid is `wall` iff its journal record sequence holds an Attempt with
phase = "pool" and verdict = "wall" (the pool-phase wall transition, store/journal.py:149), or -- for an exclusive-tier cell --
its exclusive attempt has verdict `wall`; otherwise `reached`.  The flag `corun-ended-on-wall` is never read (a pool error ->
solo wall carries it too, :153).  A cache hit (CachedAttempt) is followed to its SOURCE leg's journal (source.leg_id /
source.uid, same round only; another round is refused rc 2 CORUN-NR-SOURCE).  A pair of a comparison whose planned-tier
outcome is `wall` on EVERY arm is CORUN-NR: forced to ("NOT_REACHED", key, corpus, frozenset()) whatever the kit's final
class (an exclusive re-run that reached never admits it).  Every other pair keeps the kit's class.

Artifacts (M-2 F1/F2; the filtered files are the ONLY inputs of decide, the certificate reads and N-CAP):
  F1  for every selected condition: DIR/filtered/<COND>.verdict.json and DIR/filtered/<COND>.corun-nr.json.
      paired / identity readers: the kit's own population (`load_legs`, `classify` / `identity_input`, exactly as `hvb read`)
      re-tagged in a new PairedPopulation (kit-private sentinels store/reading.py `_PRIVATE`, stats/identity_read.py
      `_TOKEN`; round-local use, disclosed), read by REGISTRY[test].fn with the condition's params verbatim, packed as the
      kit's VerdictFile, self-checked with the kit's `self_check` (decide's check_params / check_identity_counts /
      bind_manifests) and written with the kit's `write_verdict`.  Every other population kind (single, certs, artifact,
      rowmap): the filtered file IS the kit's file.  With no forced pair the filtered bytes must equal the kit's bytes
      (else rc 2 CORUN-NR-REPRO, the m6 guard).  --kit-dir DIR: the kit's `hvb read` file of the condition in DIR must equal
      the kit bytes computed here (else rc 2 CORUN-NR-KITFILE).
      The .corun-nr.json also lists every cache hit followed while the condition was filtered (`cache_hits_followed`: the
      hit's leg/uid, its planned-tier outcome and the chain resolved from the SOURCE leg's journal), so the source lookup is
      auditable for every examined pair, forced or not.
  F2  --ncap: DIR/filtered/NCAP-POP.json -- the member-0 Q0-vs-QB pair classes of legs EA and EAN after the filter, the forced
      pairs, and the sha256 of every cited manifest (the only population source of legs/n_cap.py).
  F3  the LAND round: the same F1 run on the LAND round's config (condition LAND-ID).

rc 0 = every selected artifact written and self-checked; rc 2 + token otherwise.  Lines: FILTER <COND> ... per condition.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path
from typing import Any, Mapping

FORMAT_REC = "qpd-corun-nr/1"
FORMAT_NCAP = "qpd-ncap-pop/1"
FORCING = True              # the guarded property; the rehearsal turns it off to show each mutation case bites
FLAG_ONLY = False           # rehearsal-only mutation (m4): the forbidden flag-only rule in place of the phase rule


class Stop(Exception):
    def __init__(self, token: str, msg: str):
        super().__init__(msg)
        self.token = token


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


# ------------------------------------------------------------------------------------------------ journals
class Journals:
    """Replays of the round's leg journals (cells.jsonl), with the loaded leg's plan; follows cache hits to their source."""

    def __init__(self, ctx):
        self.ctx = ctx
        self._rep: dict[str, Any] = {}
        self.followed: list[dict] = []      # every cache hit followed, in order (audit record; never read by the rule)

    def plan_of(self, leg_id: str):
        from hvb.store.load import Loaded
        res = self.ctx.loader(leg_id)
        if not isinstance(res, Loaded):
            raise Stop("CORUN-NR-LOAD", f"leg {leg_id}: the kit loader refused it (rc {getattr(res, 'rc', '?')})")
        return res.leg.plan

    def replay(self, leg_id: str):
        if leg_id not in self._rep:
            from hvb.store import layout
            from hvb.store.journal import Journal
            p = layout.leg_dir(self.ctx.store_root, leg_id) / "cells.jsonl"
            try:
                data = p.read_bytes()
            except OSError as exc:
                raise Stop("CORUN-NR-JOURNAL", f"leg {leg_id}: cannot read {p}: {exc}")
            plan = self.plan_of(leg_id)
            self._rep[leg_id] = (Journal.replay(data, plan, allow_torn_tail=False), plan, sha(data))
        return self._rep[leg_id]

    def outcome(self, leg_id: str, uid: str, depth: int = 0) -> tuple[str, list[dict]]:
        """(planned-tier outcome, the attempt chain as [{leg, uid, phase, verdict, flag, final}]) of one uid."""
        from hvb.store.journal import Attempt, CachedAttempt
        if depth > 4:
            raise Stop("CORUN-NR-SOURCE", f"{leg_id}/{uid}: cache-hit chain deeper than 4")
        rep, plan, _ = self.replay(leg_id)
        recs = rep.records.get(uid)
        if recs is None or rep.state.get(uid) != "FINAL" or not recs:
            raise Stop("CORUN-NR-JOURNAL", f"{leg_id}/{uid}: not a FINAL uid of the leg's journal")
        if isinstance(recs[-1], CachedAttempt):
            src = recs[-1].source
            if src.round_id != self.ctx.lr.round.round.id:
                raise Stop("CORUN-NR-SOURCE", f"{leg_id}/{uid}: cache hit from round {src.round_id}, not this round")
            out, chain = self.outcome(src.leg_id, src.uid, depth + 1)
            full = [{"leg": leg_id, "uid": uid, "cached_from": f"{src.leg_id}/{src.uid}"}] + chain
            self.followed.append({"leg": leg_id, "uid": uid, "outcome": out, "chain": full})
            return out, full
        tier = next(c.tier for c in plan.cells if c.uid == uid)
        chain = [{"leg": leg_id, "uid": uid, "phase": r.phase, "verdict": r.verdict, "flag": r.flag, "final": r.final,
                  "exit": r.exit} for r in recs if isinstance(r, Attempt)]
        if FLAG_ONLY:
            wall = any(r.flag == "corun-ended-on-wall" for r in recs if isinstance(r, Attempt))
        else:
            wall = any(r.phase == "pool" and r.verdict == "wall" for r in recs if isinstance(r, Attempt))
        if tier == "exclusive":
            ex = [r for r in recs if isinstance(r, Attempt) and r.phase == "exclusive"]
            wall = wall or bool(ex and ex[0].verdict == "wall")
        return ("wall" if wall else "reached"), chain


# ------------------------------------------------------------------------------------------------ the filter
def _index(legs, arms) -> dict[tuple[str, str], list[tuple[str, str]]]:
    """(arm, pair key) -> [(leg id, uid)] over the population's legs (the kit's `_collect` key set)."""
    idx: dict[tuple[str, str], list[tuple[str, str]]] = {}
    for leg in legs:
        for c in leg.plan.cells:
            if c.arm in arms:
                idx.setdefault((c.arm, c.pair_key), []).append((leg.leg_id, c.uid))
    return idx


def filter_population(pop, legs, journals: Journals):
    """(new PairedPopulation, forced records, per-class counts before/after)."""
    from hvb.store.reading import _PRIVATE, PairedPopulation
    arms = tuple(pop.arms)
    idx = _index(legs, arms)
    pairs, forced = [], []
    for cls, key, corpus, payload in pop._pairs:
        if cls in ("BOTH_REACHED", "ONE_WALL"):
            per = {}
            for a in arms:
                cand = idx.get((a, key), [])
                if len(cand) != 1:
                    raise Stop("CORUN-NR-KEY", f"arm {a} key {key}: {len(cand)} planned cells in the population's legs")
                per[a] = journals.outcome(*cand[0])
            if FORCING and all(o == "wall" for o, _ in per.values()):
                forced.append({"key": key, "corpus": corpus, "kit_class": cls,
                               "arms": {a: {"outcome": o, "attempts": ch} for a, (o, ch) in per.items()}})
                pairs.append(("NOT_REACHED", key, corpus, frozenset()))
                continue
        pairs.append((cls, key, corpus, payload))
    new = PairedPopulation(_token=_PRIVATE, arms=arms, relaxations=pop.relaxations, pairs=pairs, cache_hits=pop.cache_hits)
    return new, forced


def _counts(pop) -> dict[str, int]:
    return dict(pop.sizes().total)


# ------------------------------------------------------------------------------------------------ F1
def filtered_verdict(ctx, cond, journals: Journals):
    """(kit VerdictFile, filtered VerdictFile, forced pairs, population kind)."""
    from hvb.errors import HvbError
    from hvb.read import engine
    from hvb.stats import REGISTRY
    from hvb.stats.identity_read import IdentityInput, _TOKEN
    from hvb.stats.verdict import VerdictFile, make_verdict
    kit_vf = engine.build_verdict_file(ctx, cond)
    reader = REGISTRY[cond.test]
    kind = reader.population
    if kind not in ("paired", "identity"):
        return kit_vf, kit_vf, [], kind
    legs = engine.load_legs(ctx, cond)
    built = engine.POPULATIONS[kind](ctx, cond, reader, legs)
    pop = built.pop if kind == "identity" else built
    new_pop, forced = filter_population(pop, [rl.leg for rl in legs.values()], journals)
    inp = IdentityInput(new_pop, built.spec, built.leg_id, built.corpora, _TOKEN) if kind == "identity" else new_pop
    try:
        verdict = reader.fn(inp, dict(cond.params))
    except HvbError as exc:
        verdict = make_verdict(new_pop, cond.test, dict(cond.params), rc=exc.rc if exc.rc in (2, 3) else 2, sizes={},
                               values={}, lines=[f"!{exc.token} {exc.message}"], params={})
    rnd = ctx.lr.round
    vf = VerdictFile(round_id=rnd.round.id, config_sha256=ctx.lr.config_sha256, condition=cond.id, test=cond.test,
                     legs=tuple(cond.legs), manifests={k: rl.ref for k, rl in legs.items()},
                     read_records={k: rl.record for k, rl in legs.items()}, verdict=verdict)
    return kit_vf, vf, forced, kind


def run_condition(ctx, cond, out: Path, journals: Journals, kit_dir: Path | None) -> dict:
    from hvb.read import engine
    from hvb.stats.verdict import canonical
    n0 = len(journals.followed)
    kit_vf, vf, forced, kind = filtered_verdict(ctx, cond, journals)
    followed = journals.followed[n0:]
    kb, fb = canonical(kit_vf), canonical(vf)
    if not forced and kb != fb:
        raise Stop("CORUN-NR-REPRO", f"{cond.id}: no CORUN-NR pair, yet the filtered file differs from the kit's file")
    if kit_dir is not None:
        kp = Path(kit_dir) / f"{cond.id}.verdict.json"
        try:
            got = kp.read_bytes()
        except OSError as exc:
            raise Stop("CORUN-NR-KITFILE", f"{cond.id}: cannot read the kit's hvb read file {kp}: {exc}")
        if got != kb:
            raise Stop("CORUN-NR-KITFILE", f"{cond.id}: {kp} differs from the kit file computed here")
    bad = engine.self_check(ctx, cond, vf)
    if bad:
        raise Stop("READ-SELFCHECK", f"{cond.id}: decide would refuse the filtered file: " + "; ".join(bad))
    fdir = out / "filtered"
    path, fsha, _ = engine.write_verdict(fdir, vf)
    rec = {"format": FORMAT_REC, "round_id": ctx.lr.round.round.id, "config_sha256": ctx.lr.config_sha256,
           "condition": cond.id, "test": cond.test, "legs": list(cond.legs), "population": kind,
           "rule": "planned-tier outcome = wall iff an Attempt with phase=pool and verdict=wall (exclusive tier: its "
                   "exclusive attempt walled); a pair walled so on every arm is NOT_REACHED (DECLARATION-QPD-EXEC M-2)",
           "kit_file_sha256": sha(kb), "filtered_file_sha256": fsha, "byte_equal": kb == fb,
           "forced_pairs": forced, "kit_verdict_rc": kit_vf.verdict.rc, "filtered_verdict_rc": vf.verdict.rc,
           "cache_hits_followed": followed}
    rp = fdir / f"{cond.id}.corun-nr.json"
    data = (json.dumps(rec, sort_keys=True, indent=1) + "\n").encode()
    if rp.exists() and rp.read_bytes() != data:
        raise Stop("CORUN-NR-EXISTS", f"{rp} exists with different bytes")
    rp.write_bytes(data)
    print(f"FILTER {cond.id} test={cond.test} population={kind} forced={len(forced)} kit_rc={kit_vf.verdict.rc} "
          f"filtered_rc={vf.verdict.rc} byte_equal={int(kb == fb)} cache_hits_followed={len(followed)} file={path} sha256={fsha}")
    return rec


# ------------------------------------------------------------------------------------------------ F2
def ncap_population(ctx, journals: Journals, out: Path, legs_ids=("EA", "EAN"), arms=("QB", "Q0")) -> dict:
    from hvb.read import engine
    from hvb.run.members import Member
    from hvb.store.reading import classify
    rls = {}
    for lid in legs_ids:
        rls[lid] = engine._kit_leg(ctx, lid)
    pop = classify([rl.leg for rl in rls.values()], arms, members=[Member(None, 0)], exclude=engine._exclude(ctx),
                   baseline=ctx.lr.round.baseline.arm)
    new, forced = filter_population(pop, [rl.leg for rl in rls.values()], journals)
    doc = {"format": FORMAT_NCAP, "round_id": ctx.lr.round.round.id, "config_sha256": ctx.lr.config_sha256,
           "legs": {k: {"manifest": rl.ref.path, "sha256": rl.ref.sha256} for k, rl in rls.items()},
           "arms": list(arms), "member": "m0",
           "counts_kit": _counts(pop), "counts_filtered": _counts(new),
           "pairs": [{"key": k, "corpus": c, "class": cls} for cls, k, c, _p in new._pairs],
           "forced_pairs": forced}
    fdir = out / "filtered"
    fdir.mkdir(parents=True, exist_ok=True)
    data = (json.dumps(doc, sort_keys=True, indent=1) + "\n").encode()
    p = fdir / "NCAP-POP.json"
    if p.exists() and p.read_bytes() != data:
        raise Stop("CORUN-NR-EXISTS", f"{p} exists with different bytes")
    p.write_bytes(data)
    print(f"NCAP-POP pairs={len(doc['pairs'])} forced={len(forced)} counts={doc['counts_filtered']} file={p} sha256={sha(data)}")
    return doc


# ------------------------------------------------------------------------------------------------ CLI
def make_ctx(lr):
    from hvb.cli import Deps, _governed, _kit, _store_root
    from hvb.data import paths
    from hvb.read import engine
    from hvb.run.context import make_context
    from hvb.store import layout
    from hvb.store import load as store_load
    deps = Deps()
    store = _store_root(lr)

    def loader(leg_id: str):
        c = make_context(lr, leg_id, cfg=deps.cfg(), kit=_kit(deps), governed=_governed(lr, deps), store_root=store,
                         sets_dir=deps.sets_dir)
        return store_load.load_leg(layout.leg_dir(store, leg_id), c)

    cache: dict[str, Any] = {}

    def cached(leg_id: str):
        if leg_id not in cache:
            cache[leg_id] = loader(leg_id)
        return cache[leg_id]
    return engine.Ctx(lr, store, paths.data_root(), cached, reading_host=os.uname().nodename)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("round")
    ap.add_argument("--out", required=True)
    ap.add_argument("--condition", action="append", default=[])
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--kit-dir")
    ap.add_argument("--ncap", action="store_true")
    ap.add_argument("--corpora-dir")
    a = ap.parse_args(argv[1:])
    from hvb.config.load import load_round
    from hvb.read import engine
    lr = load_round(Path(a.round), corpora_dir=Path(a.corpora_dir) if a.corpora_dir else None)
    if not lr.corpora_governed:
        print(f"UNGOVERNED corpora read from {a.corpora_dir} (SELF-CORPORA): rehearsal use only, never a decision input")
    ctx = make_ctx(lr)
    journals = Journals(ctx)
    out = Path(a.out)
    conds = engine.select(lr, a.condition, a.all) if (a.condition or a.all) else []
    for cond in conds:
        run_condition(ctx, cond, out, journals, Path(a.kit_dir) if a.kit_dir else None)
    if a.ncap:
        ncap_population(ctx, journals, out)
    print(f"RESULT corun_nr rc=0 conditions={len(conds)} ncap={int(a.ncap)}")
    return 0


if __name__ == "__main__":
    from hvb.errors import HvbError
    try:
        sys.exit(main(sys.argv))
    except Stop as s:
        print(f"{s.token} {s}")
        print(f"RESULT corun_nr rc=2 {s.token}")
        sys.exit(2)
    except HvbError as e:
        print(f"{e.token} {e.message}")
        print(f"RESULT corun_nr rc=2 {e.token}")
        sys.exit(2)
