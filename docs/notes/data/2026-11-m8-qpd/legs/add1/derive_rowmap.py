#!/usr/bin/env python3
"""DECLARATION-QPD-EXEC-ADD1 (DRAFT) item 1: derive legs/ROW-MAP.txt exactly as M-11 / I-ROWMAP say, from ONE health cell,
ACOPP30__default__H0, run both ways on QB's corpus-lane build 3eabb21723212e26: the I-25 `.row` (runcells_qpd.sh, pseudo-leg
REHEARSAL-QC, run rq-corpus) and the kit row (leg K1 of the ungoverned scratch round legs/add1/round.toml).

  derive_rowmap.py --row <I-25 .row> --round <scratch round.toml> --corpora-dir <dir> --kit-leg K1 --arm QB --member m0
                   --rexclude-round <round.toml of 2026-12-qpd-x> --rexclude-condition RUNNER-NLP5 --out <ROW-MAP.txt>

THE RULE (fixed before the cell is read; no value enters it):
  - the canonical columns are the kit's (hvb/stats/row_identity.py): every results column `hvb.schema.columns.NAMES` under its
    own name, and `counters.<c>` for every counters column <c> of the kit's reached row;
  - the declared R-EXCLUDE set is the `exclude_columns` of the condition that reads the rows leg (RUNNER-NLP5, round.toml,
    read through the kit loader, verbatim);
  - a `.row` key K maps to K when K is a results column; to `counters.<c>` when K = `side.<c>` and <c> is a counters column of
    the kit row (the spelling hvb/stats/row_identity.py's docstring names: "a counters column X is side.X on a harness's
    stdout"); every other key, and every key whose target is an R-EXCLUDE column, maps to `none` (I-ROWMAP: "no target is an
    R-EXCLUDE column");
  - I-ROWMAP: every compared canonical column (canonical minus R-EXCLUDE) must have EXACTLY ONE source key.  A compared column
    with zero or two-plus sources is rc 2 ROW-MAP with the unmatched columns and keys listed, and NO map is written (no
    hand-edit: a failure is a STOP).
Informational (not part of the rule): per compared column, whether this cell's two values agree (exact; measure columns by the
kit's R-MEASURE gate `measures_agree`), so the derivation log shows what row_identity will see on this cell.
rc 0 = map written; rc 2 = refusal (token first).
"""
from __future__ import annotations

import argparse
import hashlib
import os
import sys
from pathlib import Path


class Stop(Exception):
    def __init__(self, token, msg):
        super().__init__(f"{token} {msg}"); self.token, self.msg = token, msg


def sha256(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    for k in ("--row", "--round", "--corpora-dir", "--kit-leg", "--arm", "--member", "--rexclude-round", "--rexclude-condition",
              "--out"):
        ap.add_argument(k, required=True)
    a = ap.parse_args(argv[1:])
    from hvb.cli import Deps, _governed, _kit, _store_root
    from hvb.config.load import load_round
    from hvb.run.context import make_context
    from hvb.schema import columns as schema
    from hvb.schema.measure import measures_agree
    from hvb.schema.side_columns import MEASURE_COLUMNS
    from hvb.store import artifact as A
    from hvb.store import layout
    from hvb.store import load as store_load
    from hvb.store.load import Loaded
    from hvb.store.reading import ReachedRow

    blob = hashlib.sha1(b"blob %d\0" % len(d := open(__file__, "rb").read()) + d).hexdigest()
    print(f"INSTRUMENT legs/add1/derive_rowmap.py blob {blob}")
    print(f"STAMP host={os.uname().nodename} python={sys.executable} argv={' '.join(argv[1:])}")
    # ---- the declared R-EXCLUDE set (the reading condition's exclude_columns, verbatim)
    main_lr = load_round(Path(a.rexclude_round))
    conds = [c for c in main_lr.round.condition if c.id == a.rexclude_condition]
    if len(conds) != 1 or conds[0].test != "row_identity":
        raise Stop("ARGS", f"{a.rexclude_round}: need exactly one row_identity condition {a.rexclude_condition}")
    rexclude = list(conds[0].params.get("exclude_columns", []))
    print(f"REXCLUDE {a.rexclude_condition} config_sha256={main_lr.config_sha256} exclude_columns={rexclude}")
    # ---- the I-25 `.row`
    rb = Path(a.row).read_bytes()
    complete, items = A.parse_row_file(rb, a.row)
    if not complete:
        raise Stop("ROW", f"{a.row} has no CELL_END (a wall): the health cell must be reached")
    keys = [k for k, _ in items]
    rvals = dict(items)
    print(f"ROW {a.row} sha256={sha256(rb)} keys={len(keys)} problem={rvals.get('problem')} options_label={rvals.get('options_label')}")
    # ---- the kit row (the scratch round's kit leg, through the kit loader)
    lr = load_round(Path(a.round), corpora_dir=Path(a.corpora_dir))
    deps = Deps(); store = _store_root(lr)
    ctx = make_context(lr, a.kit_leg, cfg=deps.cfg(), kit=_kit(deps), governed=_governed(lr, deps), store_root=store,
                       sets_dir=deps.sets_dir)
    res = store_load.load_leg(layout.leg_dir(store, a.kit_leg), ctx)
    if not isinstance(res, Loaded):
        raise Stop("KIT-LOAD", f"leg {a.kit_leg}: {res}")
    leg = res.leg
    cells = [c for c in leg.plan.cells if c.arm == a.arm and c.member.code() == a.member
             and c.problem == rvals.get("problem") and c.base_label == rvals.get("options_label")]
    if len(cells) != 1:
        raise Stop("KIT-LOAD", f"leg {a.kit_leg}: {len(cells)} planned cells of arm {a.arm} at {a.member} join the .row")
    c = cells[0]
    krow = leg.rows(c.member_arm, c.corpus)[c.uid]
    if not isinstance(krow, ReachedRow):
        raise Stop("KIT-LOAD", f"{c.uid}: the kit row is not reached")
    ccols = list(krow.counters().columns())
    print(f"KIT leg={a.kit_leg} store={store} manifest_sha256={leg.manifest_sha256} uid={c.uid} results_columns={len(schema.NAMES)} "
          f"counters_columns={len(ccols)}")
    canon = list(schema.NAMES) + [f"counters.{x}" for x in ccols]
    bad = [e for e in rexclude if e not in canon]
    if bad:
        raise Stop("REXCLUDE", f"exclude_columns {bad} are not canonical columns of the kit row")
    compared = [x for x in canon if x not in rexclude]
    # ---- the rule
    rowmap, sources = [], {}
    for k in keys:
        if k in schema.NAMES:
            t = k
        elif k.startswith("side.") and k[5:] in ccols:
            t = f"counters.{k[5:]}"
        else:
            t = A.ROW_NONE
        if t in rexclude:
            t = A.ROW_NONE
        rowmap.append((k, t))
        if t != A.ROW_NONE:
            sources.setdefault(t, []).append(k)
    zero = [x for x in compared if x not in sources]
    many = {x: v for x, v in sources.items() if len(v) > 1}
    none_keys = [k for k, t in rowmap if t == A.ROW_NONE]
    print(f"MAP keys={len(keys)} mapped={len(keys) - len(none_keys)} none={len(none_keys)} compared_columns={len(compared)} "
          f"excluded_columns={len(rexclude)}")
    print(f"MAP-NONE {' '.join(none_keys)}")
    if zero or many:
        side_unmatched = [k for k in keys if k.startswith("side.") and k[5:] not in ccols]
        print(f"UNMATCHED compared columns with no source: {zero}")
        print(f"UNMATCHED compared columns with 2+ sources: {many}")
        print(f"UNMATCHED .row side.* keys with no kit counters column: {side_unmatched}")
        raise Stop("ROW-MAP", f"the bijection fails on the compared surface ({len(zero)} with no source, {len(many)} with 2+): "
                              f"no map written")
    print(f"BIJECTION ok: {len(compared)} compared columns, each exactly one source key; {len(none_keys)} keys -> none")
    # ---- informational: this cell's values on the compared surface
    diffs = 0
    for col in compared:
        rv = rvals[sources[col][0]]
        if col.startswith("counters."):
            n = col[9:]; kv = krow.counters().raw(n); meas = n in MEASURE_COLUMNS
        else:
            kv = krow.raw(col); meas = schema.KLASS_OF[col] == "measure"
        if not (measures_agree(rv, kv) if meas else rv == kv):
            diffs += 1
            print(f"VALUE-DIFF {col} row({sources[col][0]})={rv} kit={kv}")
    print(f"VALUES compared={len(compared)} differ={diffs} (informational; row_identity reports these as DIFF)")
    out = Path(a.out)
    text = ["# legs/ROW-MAP.txt -- DECLARATION-QPD-EXEC-ADD1 (DRAFT); M-11 / I-ROWMAP: `.row` key -> canonical column | none.",
            "# Derived by legs/add1/derive_rowmap.py (rule in its docstring) from ONE health cell, ACOPP30__default__H0 on QB's",
            "# corpus-lane build 3eabb21723212e26, run both ways: the I-25 .row (REHEARSAL-QC rq-corpus) and the kit row (scratch",
            f"# round 2026-12-qpd-add1 leg K1).  R-EXCLUDE = RUNNER-NLP5 exclude_columns.  Never hand-edited.",
            ""] + [f"{k} {t}" for k, t in rowmap]
    data = ("\n".join(text) + "\n").encode()
    out.write_bytes(data)
    print(f"WROTE {out} sha256={sha256(data)} lines={len(rowmap)}")
    print("RESULT derive_rowmap rc=0")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except Stop as s:
        print(f"{s.token} {s.msg}"); print(f"RESULT derive_rowmap rc=2 {s.token}"); sys.exit(2)
