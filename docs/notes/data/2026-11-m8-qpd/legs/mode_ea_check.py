#!/usr/bin/env python3
"""QPD owed instrument `legs/mode_ea_check.py` (DECLARATION-QPD-EXEC M-6, A-2; DECL D-6.1 R-MODE, D-5.1 P4/P13).

    mode_ea_check.py <round.toml> <store>          run with the pinned interpreter, PYTHONPATH = the kit export

Reads the store's MODE/ through the kit's own `load_mode_table` (COMPLETE, every file hash-verified, COLUMNS agree with
MODE.json), and checks, independently of the kit's MODE-BIND:

  (1) P4 (A-2): for the lane `hven-sqp`, Q0's counters columns and those of every QPD arm are QB's columns plus exactly the
      14 `qpd.<f>` names, in QB's order with the 14 appended anywhere (the column DIFFERENCE is printed per arm).
  (2) R-MODE independence (M-6): for every MODE entry of a QPD arm (Q0, QP, QmA..QmD) the dump text equals, byte for byte,
      E_A(k) built from QB's dump of the same (lane, label, budget_facts):
        E_Q0(k) = E_QB(k) with the five `qp.degeneracy_*` lines inserted right after the one `qp.hessian_known_convex` line,
                  in the order repair_key, drop_band, ratio_band, exchange_band, perturbation, each copying that line's key
                  prefix, separator and boolean spelling, value false;
        E_A(k)  = E_Q0(k) with the arm's declared-true options (round.toml [[arm]] options) set to true.
      A QPD entry with no QB entry of the same (lane, label, budget_facts) is rc 2 MODE-KEY; a QB dump without exactly one
      `hessian_known_convex` line is rc 2 MODE.
  (3) every QB and QBN dump carries no `qp.degeneracy_*` line.
  (4) each entry's dump file hashes to its digest (already enforced by the manifest; re-checked here).

rc 0 = all hold (prints RESULT mode_ea_check rc=0 and the MODE.json / MANIFEST.json sha256); rc 2 with the first token
otherwise (MODE, MODE-KEY, MODE-COLUMNS, MODE-TABLE, CONFIG).  It never writes.
"""
from __future__ import annotations

import hashlib
import sys
from pathlib import Path

QPD_ARMS = ("Q0", "QP", "QmA", "QmB", "QmC", "QmD")
QB_ARMS = ("QB", "QBN")
LANE = "hven-sqp"
QPD_COUNTERS = ("qpd.repair_order_snaps", "qpd.drop_band_repicks", "qpd.ratio_band_ties", "qpd.ratio_band_repicks",
                "qpd.band_closing_repicks", "qpd.band_pin_shift_admits", "qpd.band_flag_extra_passes",
                "qpd.band_closing_passes", "qpd.band_budget_exhausted", "qpd.exchange_band_repicks",
                "qpd.exchange_leaver_residual_drops", "qpd.perturb_activations", "qpd.perturb_resets",
                "qpd.perturb_resumes")           # HVEN_QPD_COUNTERS_FIELDS at H (round.toml extra_counter_columns)
FIVE = ("degeneracy_repair_key", "degeneracy_drop_band", "degeneracy_ratio_band", "degeneracy_exchange_band",
        "degeneracy_perturbation")              # HVEN_QP_OPTIONS_FIELDS order at H (DECL:603-606)
ANCHOR = "hessian_known_convex"
BOOLS = {("true", "false"), ("1", "0")}


class Stop(Exception):
    def __init__(self, token: str, msg: str):
        super().__init__(msg)
        self.token = token


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def anchor_parts(text: str, what: str):
    """The one `<prefix>hessian_known_convex<sep><bool>` line: (index, prefix, sep, true_spelling, false_spelling)."""
    lines = text.split("\n")
    hits = [i for i, ln in enumerate(lines) if " = " in ln and ln.split(" = ", 1)[0].endswith("." + ANCHOR)]
    if len(hits) != 1:
        raise Stop("MODE", f"{what}: QB dump carries the `{ANCHOR}` line {len(hits)} times (DECL:607-608 needs exactly once)")
    i = hits[0]
    key, value = lines[i].split(" = ", 1)
    prefix = key[: -len(ANCHOR)]
    for t, f in BOOLS:
        if value in (t, f):
            return lines, i, prefix, " = ", t, f
    raise Stop("MODE", f"{what}: `{ANCHOR}` value {value!r} has no known boolean spelling")


def expected_text(qb_text: str, arm_true: set[str], what: str) -> str:
    lines, i, prefix, sep, t, f = anchor_parts(qb_text, what)
    ins = [f"{prefix}{fld}{sep}{t if (prefix + fld) in arm_true else f}" for fld in FIVE]
    return "\n".join(lines[: i + 1] + ins + lines[i + 1:])


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print("usage: mode_ea_check.py <round.toml> <store>", file=sys.stderr)
        return 2
    round_path, store = Path(argv[1]), Path(argv[2])
    from hvb.config.load import load_round
    from hvb.guard.mode import load_mode_table
    from hvb.errors import HvbError
    try:
        lr = load_round(round_path)
    except HvbError as exc:
        raise Stop("CONFIG", f"kit loader refused {round_path}: {exc}")
    try:
        table = load_mode_table(store)
    except HvbError as exc:
        raise Stop("MODE-TABLE", f"kit load_mode_table refused {store}/MODE: {exc}")
    if table.config_sha256 != lr.config_sha256 or table.raw_sha256 != lr.raw_sha256:
        raise Stop("MODE-TABLE", f"MODE.json config {table.config_sha256}/{table.raw_sha256} != round "
                                 f"{lr.config_sha256}/{lr.raw_sha256}")
    arms = {a.name: a for a in lr.round.arm}
    for a in QPD_ARMS + QB_ARMS:
        if a not in arms:
            raise Stop("CONFIG", f"arm {a} not in the round")
    mode_json = (store / "MODE" / "MODE.json").read_bytes()
    manifest = (store / "MODE" / "MANIFEST.json").read_bytes()
    print(f"MODE MODE.json sha256={sha(mode_json)} MANIFEST.json sha256={sha(manifest)} table.sha256={table.sha256} "
          f"entries={len(table.entries)} config_sha256={table.config_sha256}")

    # (1) P4: columns
    cols = table.columns.get(LANE)
    if not cols or "QB" not in cols:
        raise Stop("MODE-COLUMNS", f"no QB columns for lane {LANE}")
    base = list(cols["QB"])
    for a in QPD_ARMS:
        if a not in cols:
            raise Stop("MODE-COLUMNS", f"no columns for {a} on lane {LANE}")
        got = list(cols[a])
        extra = [c for c in got if c not in base]
        missing = [c for c in base if c not in got]
        order_ok = [c for c in got if c in base] == base
        print(f"P4 arm={a} lane={LANE} qb_columns={len(base)} arm_columns={len(got)} "
              f"difference=+[{','.join(extra)}] -[{','.join(missing)}] qb_order_kept={int(order_ok)}")
        if missing or not order_ok or sorted(extra) != sorted(QPD_COUNTERS) or len(extra) != len(QPD_COUNTERS):
            raise Stop("MODE-COLUMNS", f"{a}: columns are not QB's plus exactly the 14 qpd.<f> names")
    if "QBN" in cols and list(cols["QBN"]) != base:
        raise Stop("MODE-COLUMNS", "QBN columns differ from QB's")

    # (2)-(4) dumps
    def text_of(e) -> bytes:
        b = (store / e.text_path).read_bytes()
        if sha(b) != e.digest:
            raise Stop("MODE", f"{e.text_path} does not hash to its entry digest")
        return b

    qb = {}
    n_qb = n_qpd = 0
    for e in table.entries:
        if e.arm in QB_ARMS:
            b = text_of(e)
            if any(ln.split(" = ", 1)[0].split(".")[-1].startswith("degeneracy_")
                   for ln in b.decode("utf-8", errors="replace").split("\n") if " = " in ln):
                raise Stop("MODE", f"{e.arm} dump {e.text_path} ({e.lane}, {e.label}, {e.budget_facts}) carries a "
                                   f"qp.degeneracy_* line")
            n_qb += 1
            if e.arm == "QB":
                qb[(e.lane, e.label, e.budget_facts)] = b
    for e in table.entries:
        if e.arm not in QPD_ARMS:
            continue
        what = f"({e.arm}, {e.lane}, {e.label}, {e.budget_facts})"
        src = qb.get((e.lane, e.label, e.budget_facts))
        if src is None:
            raise Stop("MODE-KEY", f"{what}: no QB MODE entry of the same (lane, label, budget_facts) to build E_A(k) from")
        arm = arms[e.arm]
        if arm.options_via != "build":
            raise Stop("CONFIG", f"{e.arm}: options_via {arm.options_via!r}; this check is written for 'build' arms")
        bad = [k for k in arm.options if k.split(".", 1)[-1] not in FIVE or arm.options[k] not in ("true", "false")]
        if bad or len(arm.options) != 5:
            raise Stop("CONFIG", f"{e.arm}: declared options are not exactly the five qp.degeneracy_* booleans: {bad}")
        arm_true = {k for k, v in arm.options.items() if v == "true"}
        want = expected_text(src.decode("utf-8"), arm_true, what).encode("utf-8")
        got = text_of(e)
        if got != want:
            dl = [i for i, (x, y) in enumerate(zip(got.split(b"\n"), want.split(b"\n"))) if x != y][:3]
            raise Stop("MODE", f"{what}: dump differs from E_A(k) built from QB's dump (first differing lines {dl}, "
                               f"len {len(got)} vs {len(want)})")
        n_qpd += 1
    per_arm = {a: sum(1 for e in table.entries if e.arm == a) for a in QPD_ARMS + QB_ARMS}
    print(f"P13 qpd_entries_equal_E_A={n_qpd} qb_qbn_entries_without_degeneracy={n_qb} per_arm="
          + ",".join(f"{a}:{n}" for a, n in per_arm.items()))
    print("RESULT mode_ea_check rc=0")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except Stop as s:
        print(f"{s.token} {s}")
        print(f"RESULT mode_ea_check rc=2 {s.token}")
        sys.exit(2)
