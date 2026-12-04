#!/usr/bin/env python3
"""QPD-L0 COPY of the terminated round's legs/journal_read.py (blob 1aff4d17) with ONE declared change (settler ruling
C803 L0-7): `errors` returns rc 1 (RESULT ... rc=1 ERROR-REPRODUCED) when any final attempt of a pool-errored uid remains
`error`.  Every other line is the source's.  Rehearsal: legs/rehearsal/journal_read/ (case j6b).

QPD owed instrument `legs/journal_read.py` (DECLARATION-QPD-EXEC M-2 `walls`, M-3 `budget` (incl. the LAND run, C752-N4),
A-7 `errors`, M-10 `cache`).  Pinned interpreter, PYTHONPATH = the kit export, HVB_DATA set.  Reads the kit journals of the
store of <round.toml> (kit loader for each leg's plan; Journal.replay); never writes outside --out.

  journal_read.py walls  <round.toml> --legs L1,L2,...           every CORUN-NR pair per comparison, with the kit's final
                                                                 class on each side (M-2)
  journal_read.py budget <round.toml> --legs L1,L2,... [--rows-reruns DECLARED=FILE ...]
        per DECLARED leg (M-3 map), the I-21 re-runs: exclusive attempts of the leg's own (non-cached) uids that follow
        (a) a pool-phase wall that is a DIFF in at least one comparison, (b) a pool-phase wall of a uid in no comparison
        (one-arm population, G6), or (c) a solo-phase wall after a pool error (A-7); each uid once; plus the I-21 re-runs of
        the leg's runcells2 rows (FILE: one re-run per non-comment line).  Logged, not counted: re-runs of CORUN-NR pairs,
        the solo attempts of replaced co-run errors, planned exclusive-tier attempts.  > 60 on a declared leg: rc 1
        BUDGET-EXCEEDED (STOP 9).  An unreadable journal, a missing or unloadable leg, a leg with no declared-leg mapping:
        rc 2.  Fail-closed.
  journal_read.py errors <round.toml> --legs L1,...               every replaced co-run error: leg, arm, uid, every attempt's
                                                                 phase / verdict / exit (A-7); a solo-reproduced error is
                                                                 listed as REPRODUCED, and then the command returns rc 1
                                                                 (QPD-L0 change, ruling C803 L0-7: the source returned rc 0
                                                                 whatever it listed)
  journal_read.py cache  <round.toml> --legs L1,... [--keys-only]
        (M-10) every planned QB cell of EA/EAN/EAT/PILOT must be a governed cache hit sourced in ER/ERN/ERT/ERP, and every QB
        TRAIN/CAP cell of NUL/STAB/COMP-* a governed hit sourced in G6; a miss: rc 2 QB-NOT-CACHED.  --keys-only (before
        G6, no rows): each such QB cell's row-cache key document (KeyContext pins, from the planner and the store's
        BINARIES/MODE) must equal that of exactly one G6 cell, with the same tier; else rc 2 QB-KEY-MISMATCH.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

CAP = 60
DECLARED = {"ER": "E-R", "ERN": "E-R", "ERT": "E-R", "ERP": "E-R",
            "EA": "E-A", "EAN": "E-A", "EAT": "E-A", "PILOT": "E-A",
            "G6": "G6", "NUL": "STAB", "STAB": "STAB",
            "COMP-QP": "COMP", "COMP-A": "COMP", "COMP-B": "COMP", "COMP-C": "COMP", "COMP-D": "COMP",
            "N0-QP": "N0/N1", "N0-A": "N0/N1", "N0-B": "N0/N1", "N0-C": "N0/N1", "N0-D": "N0/N1",
            "LAND": "LAND", "H5": None}
CACHE_SOURCE = {"EA": "ER", "EAN": "ERN", "EAT": "ERT", "PILOT": "ERP"}
G6_SOURCED = ("NUL", "STAB", "COMP-QP", "COMP-A", "COMP-B", "COMP-C", "COMP-D")
NLP5_CORPORA = ("qpd-stabe-nlp@1",)               # A-5: QB's NLP5 rows in NUL/STAB are measured there, not G6 hits


class Stop(Exception):
    def __init__(self, token, msg, rc=2):
        super().__init__(msg)
        self.token, self.rc = token, rc


def _ctx(round_path: Path):
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import corun_nr
    from hvb.config.load import load_round
    lr = load_round(round_path)
    ctx = corun_nr.make_ctx(lr)
    return lr, ctx, corun_nr


def _legs(arg: str | None) -> list[str]:
    if not arg:
        raise Stop("JOURNAL-LEGS", "--legs is required")
    return [x for x in arg.split(",") if x]


def _attempts(rep, uid):
    from hvb.store.journal import Attempt
    return [r for r in rep.records.get(uid, ()) if isinstance(r, Attempt)]


def comparisons(lr):
    """[(cond id, arms tuple, leg ids, selector)] for every paired / identity condition of the round."""
    from hvb.run.plan import find_leg
    from hvb.stats import REGISTRY
    out = []
    for c in lr.round.condition:
        r = REGISTRY.get(c.test)
        if r is None:
            continue
        if r.population == "paired":
            base = str(c.params.get("baseline", lr.round.baseline.arm))
            arm = c.params.get("arm")
            if arm is None:
                arms = sorted({a for lid in c.legs for a in find_leg(lr, lid).arms} - {base})
                if len(arms) != 1:
                    continue
                arm = arms[0]
            out.append((c.id, (base, str(arm)), tuple(c.legs)))
        elif r.population == "identity":
            lg = find_leg(lr, c.legs[0])
            out.append((c.id, (lg.a, lg.b), tuple(c.legs)))
    return out


def classify_walls(lr, ctx, cn, legs_wanted):
    """Per comparison over legs whose planned cells are available: CORUN-NR and DIFF home uids."""
    j = cn.Journals(ctx)
    ex = lr.round.exclude
    excl = frozenset(ex.cells) if ex else frozenset()
    diff_home, nr_home, compared_home = set(), {}, set()
    rows = []
    for cid, arms, legs in comparisons(lr):
        if not set(legs) & set(legs_wanted) and not any(CACHE_SOURCE.get(l) in legs_wanted for l in legs) \
                and not any(l in G6_SOURCED and "G6" in legs_wanted for l in legs):
            continue
        try:
            plans = {l: j.plan_of(l) for l in legs}
        except cn.Stop:
            continue                                   # a comparison whose legs are not all run yet
        idx = {}
        for l, p in plans.items():
            for c in p.cells:
                if c.arm in arms:
                    idx.setdefault(c.pair_key, {})[c.arm] = (l, c.uid)
        for key, per in sorted(idx.items()):
            if len(per) != len(arms) or key.rsplit("/", 1)[0] in excl:
                continue
            outs = {}
            for a, (l, uid) in per.items():
                o, chain = j.outcome(l, uid)
                home = next(((x["leg"], x["uid"]) for x in reversed(chain) if "phase" in x), (l, uid))
                outs[a] = (o, home, chain)
                compared_home.add(home)
            walled = [a for a in arms if outs[a][0] == "wall"]
            if walled and len(walled) == len(arms):
                for a in arms:
                    nr_home.setdefault(outs[a][1], []).append(cid)
                rows.append((cid, key, {a: (outs[a][1], outs[a][2]) for a in arms}))
            elif walled:
                for a in walled:
                    diff_home.add(outs[a][1])
    return j, diff_home, nr_home, compared_home, rows


def cmd_walls(a) -> int:
    lr, ctx, cn = _ctx(Path(a.round))
    legs = _legs(a.legs)
    _j, _d, _nr, _c, rows = classify_walls(lr, ctx, cn, legs)
    for cid, key, per in rows:
        sides = " ".join(f"{arm}:{home[0]}/{home[1]}:final={ch[-1].get('verdict')}" for arm, (home, ch) in per.items())
        print(f"CORUN-NR {cid} {key} {sides}")
    print(f"RESULT journal_read walls rc=0 corun_nr_pairs={len(rows)}")
    return 0


def cmd_budget(a) -> int:
    lr, ctx, cn = _ctx(Path(a.round))
    legs = _legs(a.legs)
    for l in legs:
        if l not in DECLARED:
            raise Stop("JOURNAL-LEGS", f"leg {l} has no declared-leg mapping (M-3)")
    j, diff_home, nr_home, compared_home, _rows = classify_walls(lr, ctx, cn, legs)
    counted: dict[str, set] = {}
    logged = []
    for l in legs:
        try:
            rep, plan, _ = j.replay(l)
        except cn.Stop as s:
            raise Stop(s.token, f"leg {l}: {s}")
        tiers = {c.uid: c.tier for c in plan.cells}
        dl = DECLARED[l]
        for uid in sorted(rep.records):
            at = _attempts(rep, uid)
            if not any(r.phase == "exclusive" for r in at) or rep.cached(uid) is not None:
                continue
            pool_wall = any(r.phase == "pool" and r.verdict == "wall" for r in at)
            solo_wall = any(r.phase == "solo" and r.verdict == "wall" for r in at)
            home = (l, uid)
            if tiers.get(uid) == "exclusive" and not pool_wall and not solo_wall:
                logged.append(f"LOGGED planned-exclusive {l} {uid}")
                continue
            if solo_wall:
                why = "solo-wall-after-pool-error"
            elif pool_wall and home in diff_home:
                why = "diff"
            elif pool_wall and home not in compared_home:
                why = "one-arm"
            elif pool_wall and home in nr_home:
                logged.append(f"LOGGED corun-nr-rerun {l} {uid} comparisons={','.join(sorted(set(nr_home[home])))}")
                continue
            else:
                raise Stop("JOURNAL-STATE", f"{l}/{uid}: an exclusive attempt this reader cannot classify")
            if dl is None:
                logged.append(f"LOGGED health {l} {uid} {why}")
                continue
            counted.setdefault(dl, set()).add((l, uid))
            print(f"RERUN {dl} {l} {uid} {why}")
        for uid in sorted(rep.records):
            at = _attempts(rep, uid)
            if any(r.phase == "pool" and r.verdict == "error" for r in at):
                logged.append(f"LOGGED replaced-corun-error {l} {uid} " + ",".join(f"{r.phase}:{r.verdict}" for r in at))
    for spec in a.rows_reruns or []:
        dl, _, f = spec.partition("=")
        try:
            n = [ln for ln in Path(f).read_text().splitlines() if ln.strip() and not ln.startswith("#")]
        except OSError as exc:
            raise Stop("JOURNAL-ROWS", f"cannot read {f}: {exc}")
        for ln in n:
            counted.setdefault(dl, set()).add(("rows", ln))
        print(f"ROWS-RERUNS {dl} {len(n)} from {f}")
    for ln in logged:
        print(ln)
    worst = 0
    for dl in sorted({DECLARED[l] for l in legs if DECLARED[l]} | set(counted)):
        n = len(counted.get(dl, ()))
        over = n > CAP
        worst = max(worst, 1 if over else 0)
        print(f"BUDGET {dl} reruns={n} cap={CAP} {'EXCEEDED (STOP 9)' if over else 'ok'}")
    if worst:
        print("RESULT journal_read budget rc=1 BUDGET-EXCEEDED")
        return 1
    print("RESULT journal_read budget rc=0")
    return 0


def cmd_errors(a) -> int:
    lr, ctx, cn = _ctx(Path(a.round))
    j = cn.Journals(ctx)
    n = 0
    nrep = 0
    for l in _legs(a.legs):
        rep, plan, _ = j.replay(l)
        arm_of = {c.uid: c.arm for c in plan.cells}
        for uid in sorted(rep.records):
            at = _attempts(rep, uid)
            if any(r.phase == "pool" and r.verdict == "error" for r in at):
                n += 1
                fin = at[-1].verdict
                kind = "REPRODUCED" if fin == "error" else "REPLACED"
                nrep += kind == "REPRODUCED"
                print(f"ERROR-{kind} {l} {arm_of.get(uid)} {uid} " +
                      " ".join(f"{r.phase}:{r.verdict}:exit={r.exit}" for r in at))
    if nrep:
        print(f"RESULT journal_read errors rc=1 ERROR-REPRODUCED corun_errors={n} reproduced={nrep}")
        return 1
    print(f"RESULT journal_read errors rc=0 corun_errors={n}")
    return 0


def cmd_cache(a) -> int:
    lr, ctx, cn = _ctx(Path(a.round))
    legs = _legs(a.legs)
    base = lr.round.baseline.arm
    from hvb.run.plan import plan_leg
    if a.keys_only:
        from hvb.guard.mode import load_mode_table
        from hvb.run import context
        from hvb.run.context import host_info
        from hvb.store.cache import KeyContext, key_of
        from hvb.config.load import kit_root
        builds = context.load_binaries(ctx.store_root, [base])
        kc = KeyContext(builds=builds, mode=load_mode_table(ctx.store_root), kit_root=kit_root(), host=host_info(""))
        from hvb.store.bindings import mode_bindings
        bound = mode_bindings(lr, ctx.store_root)
        g6 = {}
        for c in plan_leg(lr, "G6", bindings=bound).cells:
            g6.setdefault(key_of(kc.doc(c)), []).append(c)
        bad = 0
        n = 0
        for l in legs:
            if l not in G6_SOURCED:
                raise Stop("JOURNAL-LEGS", f"--keys-only reads NUL/STAB/COMP-* legs, not {l}")
            for c in plan_leg(lr, l, bindings=bound).cells:
                if c.arm != base:
                    continue
                if any(c.corpus == lr.corpora[r].display for r in NLP5_CORPORA if r in lr.corpora):
                    continue
                n += 1
                hit = g6.get(key_of(kc.doc(c)), [])
                if len(hit) != 1 or hit[0].tier != c.tier:
                    bad += 1
                    print(f"QB-KEY-MISMATCH {l} {c.uid} g6_matches={len(hit)} tier={c.tier}"
                          f"{' g6_tier=' + hit[0].tier if hit else ''}")
        if bad:
            raise Stop("QB-KEY-MISMATCH", f"{bad} of {n} QB TRAIN/CAP cells have no unique same-tier G6 key")
        print(f"RESULT journal_read cache rc=0 keys_only=1 qb_cells={n} g6_keys={len(g6)}")
        return 0
    j = cn.Journals(ctx)
    miss = 0
    n = 0
    for l in legs:
        want = CACHE_SOURCE.get(l) or ("G6" if l in G6_SOURCED else None)
        if want is None:
            raise Stop("JOURNAL-LEGS", f"leg {l}: no QB cache source is declared for it (M-10)")
        rep, plan, _ = j.replay(l)
        nlp5 = {lr.corpora[r].display for r in NLP5_CORPORA if r in lr.corpora}
        for c in plan.cells:
            if c.arm != base or (want == "G6" and c.corpus in nlp5):
                continue
            n += 1
            cr = rep.cached(c.uid)
            ok = (cr is not None and cr.source.leg_id == want and cr.source.round_id == lr.round.round.id
                  and cr.source.grade == "GOVERNED")
            if not ok:
                miss += 1
                print(f"QB-NOT-CACHED {l} {c.uid} " + (f"source={cr.source.round_id}/{cr.source.leg_id} grade={cr.source.grade}"
                                                     if cr else "measured here"))
    if miss:
        raise Stop("QB-NOT-CACHED", f"{miss} of {n} QB cells are not governed hits of their declared source leg")
    print(f"RESULT journal_read cache rc=0 qb_cells={n}")
    return 0


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["walls", "budget", "errors", "cache"])
    ap.add_argument("round")
    ap.add_argument("--legs")
    ap.add_argument("--rows-reruns", action="append")
    ap.add_argument("--keys-only", action="store_true")
    a = ap.parse_args(argv[1:])
    return {"walls": cmd_walls, "budget": cmd_budget, "errors": cmd_errors, "cache": cmd_cache}[a.cmd](a)


if __name__ == "__main__":
    from hvb.errors import HvbError
    try:
        sys.exit(main(sys.argv))
    except Stop as s:
        print(f"{s.token} {s}")
        print(f"RESULT journal_read rc={s.rc} {s.token}")
        sys.exit(s.rc)
    except HvbError as e:
        print(f"{e.token} {e.message}")
        print(f"RESULT journal_read rc=2 {e.token}")
        sys.exit(2)
    except Exception as e:                        # fail-closed: any reader failure is rc 2
        print(f"JOURNAL-READ {type(e).__name__}: {e}")
        print("RESULT journal_read rc=2 JOURNAL-READ")
        sys.exit(2)
