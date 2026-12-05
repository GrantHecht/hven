#!/usr/bin/env python3
"""Descriptive row-identity check, QB vs Q0, legs EA and EAN of round 2026-12-qpd-l0.

Reads the store READ-ONLY through the kit's own loader (hvb.store.load.load_leg), which verifies the leg exactly as
`hvb verify` does and returns the original CSV byte strings.  Not part of the pre-registered decision.  Writes nothing
to the store.  Usage: identity_qb_q0.py <round.toml> <out_dir>
Env: HVB_DATA, TMPDIR (under $HVB_DATA/tmp).
"""
import collections, copy, json, math, re, struct, sys
from pathlib import Path

KIT = "/home/ghecht/hvb-data/kits/kit-p6b-qpd-1a1a0c1"
sys.path.insert(0, KIT)
from hvb.cli import Deps, _kit, _governed, _store_root          # noqa: E402
from hvb.config.load import load_round                          # noqa: E402
from hvb.run.context import make_context                        # noqa: E402
from hvb.store import layout, load as L                         # noqa: E402
from hvb.store.reading import ReachedRow, WalledRow             # noqa: E402
from hvb.schema import columns as schema                        # noqa: E402
from hvb.schema.side_columns import MEASURE_COLUMNS             # noqa: E402

INT_RE = re.compile(r"^(0|-?[1-9][0-9]*)$")
KLASS = {c.name: c.klass for c in schema.COLUMNS}
# class (i): identity/provenance, excluded from comparison.  These are the kit's own identity-reader exclusions
# (hvb.compare.identity IdentitySpec.exclude_results) minus wall_s, which is class (ii).
EXCL_ID = ("cell_id", "options_label", "options_digest")     # plus the counters file's own cell_id column
EXCL_TIME = ("wall_s",)
PIN_CHECK = [c.name for c in schema.COLUMNS if c.klass == "pin" and c.name not in EXCL_ID]   # compared exactly as a pairing sanity check
RES_III = [c.name for c in schema.COLUMNS if c.klass in ("counter", "status")]
RES_IV = [c.name for c in schema.COLUMNS if c.klass == "measure"]


def bits(s):
    return struct.pack(">d", float(s))


def reldiff(a, b):
    """(rel, abs); None when not both finite floats."""
    try:
        x, y = float(a), float(b)
    except ValueError:
        return None
    if not (math.isfinite(x) and math.isfinite(y)):
        return None
    d = abs(x - y)
    s = max(abs(x), abs(y))
    return (0.0 if d == 0 else (d / s if s else float("inf")), d)


def load(round_toml):
    deps = Deps()
    lr = load_round(Path(round_toml), corpora_dir=deps.corpora_dir)
    store = _store_root(lr)
    legs = {}
    for leg in ("EA", "EAN"):
        ctx = make_context(lr, leg, cfg=deps.cfg(), kit=_kit(deps), governed=_governed(lr, deps), store_root=store, sets_dir=deps.sets_dir)
        res = L.load_leg(layout.leg_dir(store, leg), ctx)
        if not isinstance(res, L.Loaded):
            raise SystemExit(f"leg {leg} did not load: rc {res.rc}")
        legs[leg] = res.leg
    return legs


def flatten(leg, arms=("QB", "Q0")):
    """{arm: {(corpus, pair_key): row}}; also returns member of each key."""
    out = {a: {} for a in arms}
    for (member_arm, corpus), rows in leg._rows.items():
        arm = member_arm.split("@")[0]
        if arm not in out:
            continue
        for uid, row in rows.items():
            out[arm][(corpus, row.planned.pair_key)] = row
    return out


def compare(left, right, keymap=lambda k: k, names=("L", "R")):
    """left/right: {key: row}.  keymap maps a key to the pairing key.  Returns a result dict."""
    l = {keymap(k): r for k, r in left.items()}
    r = {keymap(k): v for k, v in right.items()}
    res = dict(paired=0, unpaired_left=sorted(set(l) - set(r)), unpaired_right=sorted(set(r) - set(l)), walled=[], reached_pairs=0,
               eq_iii=0, diff_iii=[], measure_bit_equal=collections.Counter(), measure_total=collections.Counter(),
               measure_gate_ok=0, rel=[], only_left_cols=set(), only_right_cols=set(), pin_diffs=[], float_counter_cols=set())
    for k in sorted(set(l) & set(r)):
        a, b = l[k], r[k]
        res["paired"] += 1
        wa, wb = isinstance(a, WalledRow), isinstance(b, WalledRow)
        if wa or wb:
            res["walled"].append((k, names[0] if wa and not wb else names[1] if wb and not wa else "both"))
            continue
        res["reached_pairs"] += 1
        bad = False
        for c in PIN_CHECK:
            if a.raw(c) != b.raw(c):
                res["pin_diffs"].append((k, c, a.raw(c), b.raw(c)))
        for c in RES_III:
            if a.raw(c) != b.raw(c):
                res["diff_iii"].append((k, c, a.raw(c), b.raw(c))); bad = True
        ca, cb = a._c, b._c
        res["only_left_cols"] |= set(ca) - set(cb)
        res["only_right_cols"] |= set(cb) - set(ca)
        for c in ca:
            if c in cb:
                if c in MEASURE_COLUMNS or c == "cell_id":      # cell_id: class (i) identity column repeated in the counters file
                    continue
                if ca[c] != cb[c]:
                    res["diff_iii"].append((k, "counters:" + c, ca[c], cb[c])); bad = True
        for c in ca:                          # information: float-valued counter columns (compared exactly, as the kit does)
            if c not in MEASURE_COLUMNS and ca[c] not in ("null",) and not INT_RE.match(ca[c]):
                try:
                    float(ca[c]); res["float_counter_cols"].add(c)
                except ValueError:
                    pass
        meas = [(c, a.raw(c), b.raw(c)) for c in RES_IV] + [("counters:" + c, ca[c], cb[c]) for c in sorted(MEASURE_COLUMNS) if c in ca and c in cb]
        for c, x, y in meas:
            res["measure_total"][c] += 1
            if x == y:
                res["measure_bit_equal"][c] += 1
            else:
                try:
                    if bits(x) == bits(y):
                        res["measure_bit_equal"][c] += 1; continue
                except ValueError:
                    pass
                rd = reldiff(x, y)
                res["rel"].append((rd[0] if rd else float("inf"), rd[1] if rd else float("inf"), k, c, x, y))
        if not bad:
            res["eq_iii"] += 1
    return res


def fmt_key(k):
    return "/".join(str(x) for x in k) if isinstance(k, tuple) else str(k)


def report(title, res, out, topn=20, maxdiff=None):
    P = lambda s="": print(s, file=out)
    P(f"== {title}")
    P(f"cells paired (key in both arms): {res['paired']}; unpaired-left {len(res['unpaired_left'])}, unpaired-right {len(res['unpaired_right'])}")
    P(f"cells where either arm walled / not reached (not compared): {len(res['walled'])}")
    cw = collections.Counter(w for _, w in res["walled"])
    P(f"  by arm: {dict(cw)}")
    P(f"reached in both arms (compared): {res['reached_pairs']}")
    P(f"  exactly equal on class (iii) [status, outcome, iterations, factorizations, eval_*, every counters column except the residual-class ones]: {res['eq_iii']}")
    P(f"  differing on class (iii): {len({d[0] for d in res['diff_iii']})} cells, {len(res['diff_iii'])} (cell, column) differences")
    for k, c, x, y in (res["diff_iii"] if maxdiff is None else res["diff_iii"][:maxdiff]):
        P(f"    DIFF-III {fmt_key(k)} | {c} | {x} | {y}")
    P(f"  pin-column differences (pairing sanity; must be none): {len(res['pin_diffs'])}")
    for d in res["pin_diffs"][:20]:
        P(f"    PIN {fmt_key(d[0])} {d[1:]}")
    tot = sum(res["measure_total"].values()); be = sum(res["measure_bit_equal"].values())
    P(f"  class (iv) residual-class values compared: {tot}; bit-equal: {be}; not bit-equal: {tot - be}")
    for c in sorted(res["measure_total"]):
        P(f"    {c}: {res['measure_bit_equal'][c]}/{res['measure_total'][c]} bit-equal")
    rel = sorted(res["rel"], key=lambda t: -t[0])
    if rel:
        P(f"  worst relative differences (top {topn} of {len(rel)}): rel | abs | cell | column | value_{{left}} | value_{{right}}")
        for t in rel[:topn]:
            P(f"    {t[0]:.3e} | {t[1]:.3e} | {fmt_key(t[2])} | {t[3]} | {t[4]} | {t[5]}")
        P(f"  max relative difference: {rel[0][0]:.3e}; max absolute difference: {max(t[1] for t in rel):.3e}")
    else:
        P("  max relative difference: 0 (no class (iv) value differs)")
    P(f"  columns present only in left arm's counters: {sorted(res['only_left_cols'])}")
    P(f"  columns present only in right arm's counters: {sorted(res['only_right_cols'])}")
    P()


def main():
    round_toml, out_dir = sys.argv[1], Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    legs = load(round_toml)
    rep = open(out_dir / "identity-report.txt", "w")
    P = lambda s="": print(s, file=rep)
    P("Row identity QB (left) vs Q0 (right), round 2026-12-qpd-l0, descriptive, outside the pre-registered decision.")
    P("Loader: hvb.store.load.load_leg of the pinned kit export (KIT-TREE d87a6d8c), read-only.")
    P("Classes: (i) excluded identity/provenance: " + ", ".join(EXCL_ID) + " (the kit identity reader's own exclusions) and, being a per-arm build/host stamp, everything in the CSV comment headers and journal (not loaded);")
    P("  (ii) excluded wall-clock: " + ", ".join(EXCL_TIME) + " (no counters column is a time);")
    P("  (iii) exact: " + ", ".join(RES_III) + ", plus every counters column not in (iv); pin columns " + ", ".join(PIN_CHECK) + " are checked equal as pairing sanity;")
    P("  (iv) residual-class floats: " + ", ".join(RES_IV) + "; counters columns " + ", ".join(sorted(MEASURE_COLUMNS)) + " (the kit's MEASURE_COLUMNS).")
    P("  Class (iii) is deliberately strict: counters columns holding floats (listed per leg below) are compared byte-exact, as the kit does.")
    P()
    all_res = {}
    for leg in ("EA", "EAN"):
        flat = flatten(legs[leg])
        qb, q0 = flat["QB"], flat["Q0"]
        P(f"##### LEG {leg}: QB rows {len(qb)}, Q0 rows {len(q0)}")
        res = compare(qb, q0, names=("QB", "Q0"))
        report(f"{leg} all corpora", res, rep)
        all_res[leg] = res
        P(f"float-valued counters columns seen in {leg} (info): {sorted(res['float_counter_cols'])}")
        P()
        for corpus in sorted({k[0] for k in qb}):
            sub = lambda d: {k: v for k, v in d.items() if k[0] == corpus}
            report(f"{leg} corpus {corpus}", compare(sub(qb), sub(q0), names=("QB", "Q0")), rep)
        # qpd.* columns and cap-related columns
        # split by the round's [exclude] list (pair keys without member part exclude every member)
        import tomllib
        excl = set(tomllib.load(open(round_toml, "rb"))["exclude"]["cells"])
        is_ex = lambda k: k[1].rsplit("/", 1)[0] in excl or k[1] in excl
        ex_keys = [k for k in sorted(set(qb) & set(q0)) if is_ex(k)]
        P(f"--- {leg}: split by round.toml [exclude] ({len(excl)} pair keys, spike-touched cells absent from every population a condition reads)")
        P(f"    paired cells in the exclude list: {len(ex_keys)}; not in it: {res['paired'] - len(ex_keys)}")
        dk = sorted({d[0] for d in res["diff_iii"]})
        P(f"    cells differing on class (iii): {len(dk)}; of them in the exclude list: {sum(1 for k in dk if is_ex(k))}")
        P(f"    walled/not-reached pairs in the exclude list: {sum(1 for k, w in res['walled'] if is_ex(k))}; reached-pairs compared outside the exclude list: {sum(1 for k in set(qb) & set(q0) if not is_ex(k) and not isinstance(qb[k], WalledRow) and not isinstance(q0[k], WalledRow))}")
        P()
        P(f"--- {leg}: Q0-only qpd.* columns, count of reached Q0 rows with value != 0 (and QB: column absent)")
        reached = [r for r in q0.values() if isinstance(r, ReachedRow)]
        qpdcols = sorted(c for c in reached[0]._c if c.startswith("qpd."))
        for c in qpdcols:
            nz = sum(1 for r in reached if r._c[c] not in ("0", "null"))
            nl = sum(1 for r in reached if r._c[c] == "null")
            P(f"  {c}: nonzero {nz}, null {nl}, of {len(reached)} Q0 rows; present in QB rows: {any(c in r._c for r in qb.values() if isinstance(r, ReachedRow))}")
        P(f"--- {leg}: rows where the zero-motion cap term could matter; counters present in rows: harness_qpsum_zero_motion_cap_hits, harness_qpsum_zero_motion_exhausted.")
        P("    No column carries pt_repair_rereleases (or rank_repairs / rank_repair_releases) in either arm's rows.")
        for arm, rows in (("QB", qb), ("Q0", q0)):
            rr = [r for r in rows.values() if isinstance(r, ReachedRow)]
            for c in ("harness_qpsum_zero_motion_cap_hits", "harness_qpsum_zero_motion_exhausted"):
                nz = sum(1 for r in rr if r._c.get(c, "0") not in ("0",))
                P(f"    {arm} {c}: rows nonzero {nz} of {len(rr)} reached rows; max {max(int(r._c[c]) for r in rr)}")
        P()
    # ---------------- controls
    P("##### INSTRUMENT CONTROLS (the script must detect a difference)")
    flat = flatten(legs["EAN"])
    qb = flat["QB"]
    # control 1: same loaded data, perturbed in memory (the originals are immutable, so shallow stand-ins carry the changes)
    class Fake:
        def __init__(self, row, data_over=None, cnt_over=None):
            self.planned = row.planned; self._row = row
            self._d = dict(row._d); self._c = dict(row._c)
            self._d.update(data_over or {}); self._c.update(cnt_over or {})
        def raw(self, c): return self._d[c]
    keys = [k for k, v in sorted(qb.items()) if isinstance(v, ReachedRow)]
    k1, k2, k3, k4 = keys[3], keys[20], keys[40], keys[60]
    pert = dict(qb)
    pert[k1] = Fake(qb[k1], cnt_over={"major_iters": str(int(qb[k1]._c["major_iters"]) + 1)})
    pert[k2] = Fake(qb[k2], data_over={"status": "optimal_x"})
    last = struct.unpack(">d", struct.pack(">Q", struct.unpack(">Q", bits(qb[k3].raw("objective")))[0] + 1))[0]
    pert[k3] = Fake(qb[k3], data_over={"objective": repr(last)})
    pert[k4] = Fake(qb[k4], cnt_over={"sqp_kkt_residual": "1.5e-3"})
    for r in pert.values():
        pass
    ctl = compare(qb, pert, names=("QB", "QB-perturbed"))
    P("control 1: EAN QB rows vs a copy with 4 cells perturbed in memory: (a) major_iters+1, (b) status altered, (c) objective +1 ulp, (d) counters sqp_kkt_residual set to 1.5e-3")
    P("  perturbed cells: " + "; ".join(fmt_key(k) for k in (k1, k2, k3, k4)))
    report("control 1", ctl, rep)
    # control 2: QB member m0 (member 0) vs QB member x1 (different perturbed start point; real differences expected)
    def strip_member(k):
        corpus, pk = k
        return (corpus, pk.rsplit("/", 1)[0])
    def only(d, m):
        return {k: v for k, v in d.items() if k[1].rsplit("/", 1)[1] == m}
    ctl2 = compare(only(qb, "m0"), only(qb, "x1"), keymap=strip_member, names=("QB@0", "QB@x1"))
    P("control 2: EAN QB member m0 (member 0) vs QB member x1 (real runs from different start points)")
    report("control 2", ctl2, rep, maxdiff=12)
    rep.close()
    # machine-readable diffs
    with open(out_dir / "identity-diffs.json", "w") as f:
        json.dump({leg: dict(paired=r["paired"], reached_pairs=r["reached_pairs"], eq_iii=r["eq_iii"], diff_iii=[(fmt_key(d[0]),) + d[1:] for d in r["diff_iii"]],
                             walled=[(fmt_key(k), w) for k, w in r["walled"]], measure_not_bit_equal=len(r["rel"]),
                             max_rel=max([t[0] for t in r["rel"]], default=0.0)) for leg, r in all_res.items()}, f, indent=1)


if __name__ == "__main__":
    main()
