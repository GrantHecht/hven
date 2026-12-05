#!/usr/bin/env python3
"""QPD-L0 round-local rehearsal wrapper `legs/rehearse_l0.py` (settler ruling C802 Q1; DECLARATION-QPD-L0 section 9 Q1).
SYNTHETIC, NEVER EVIDENCE.  Pinned interpreter, PYTHONPATH = the kit export, HVB_DATA set.

    rehearse_l0.py <round.toml> --out FILE.json [--problems-per-set N] [--seed S]

What it is.  The kit's own `hvb rehearse` (hvb.cli.main(["rehearse", ...]): the same KIT / STAMP / matrix / REHEARSE / RESULT
lines, the same hvb.rehearse.command.run, the same hvb-rehearse/1 JSON) with ONE change: hvb.rehearse.matrix.instruments_of
is restricted to the readers whose population kind this round can supply.

Why.  The pinned kit (KIT-TREE d87a6d8c) crashes on a round without artifact legs: matrix.py:630 `_observe_artifact` indexes
`self.s.artifacts[...]` without the "no artifact leg: UNCOVERED" guard that `_expect_artifact` has (matrix.py:361-364), so
`hvb rehearse` on this round prints `KIT-BUG KeyError('reach')`, rc 4 (legs/dryrun/hvb-rehearse-kitbug.log).  Kit rider.

Instruments LEFT OUT (exactly these four, pinned in LEFT_OUT; any other set is refused rc 2 REHEARSE-L0-SET):
  reach, endpoint_classes, qp_certificates   population kind `artifact`: each reads a sealed artifact leg of kind reach /
                                             endpoint / sensq;
  row_identity                               population kind `rowmap`: reads a sealed `rows` artifact leg (QPD ROW-MAP).
This round declares no artifact leg (its legs are EA, EAN: ensemble; CERT-QB, CERT: certificates) and no condition uses any
of the four tests, so none of them can be read here.  Fail-closed: if the round DOES declare a leg of kind `artifact`, or a
condition whose test is one of the four, the wrapper refuses before the rehearsal (rc 2 REHEARSE-L0-ARTIFACT) -- the kit's
own `hvb rehearse` must then be used (after the kit fix).  The kit tree must equal KIT_TREE (rc 2 REHEARSE-L0-KIT).
The JSON written is the kit's document plus one key `l0_wrapper` (the left-out list, the reason, this file's sha256); its
"synthetic": true / "evidence": false keys are the kit's.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path

KIT_TREE = "d87a6d8c6f959705499cfb10b36c21ab3fb267ff"
LEFT_OUT = ("endpoint_classes", "qp_certificates", "reach", "row_identity")
LEFT_OUT_KINDS = ("artifact", "rowmap")
REASON = ("population kind artifact/rowmap: each reads a sealed artifact leg (reach, endpoint, sensq, rows) and this round "
          "declares no artifact leg; the pinned kit crashes observing them (KIT-BUG KeyError('reach'), rehearse/matrix.py:630 "
          "unguarded vs :361-364)")


def refuse(token: str, msg: str) -> int:
    print(f"{token} {msg}")
    print(f"RESULT rehearse_l0 rc=2 {token} (synthetic, never evidence)")
    return 2


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("round")
    ap.add_argument("--out", required=True)
    ap.add_argument("--problems-per-set", type=int, default=None)
    ap.add_argument("--seed", type=int, default=0)
    a = ap.parse_args(argv[1:])
    self_sha = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    print(f"REHEARSE-L0 wrapper legs/rehearse_l0.py sha256={self_sha} (synthetic, never evidence)")

    from hvb.config.load import kit_root, load_round
    from hvb.guard.self import kit_identity
    from hvb.rehearse import matrix
    kit = kit_identity(kit_root())
    if kit.tree != KIT_TREE or kit.dirty:
        return refuse("REHEARSE-L0-KIT", f"kit tree {kit.tree} dirty={int(bool(kit.dirty))}, wrapper pinned to {KIT_TREE} clean")

    lr = load_round(Path(a.round))
    art_legs = [lg.id for lg in lr.round.leg if lg.kind == "artifact"]
    art_conds = [c.id for c in lr.round.condition if c.test in LEFT_OUT]
    if art_legs or art_conds:
        return refuse("REHEARSE-L0-ARTIFACT", f"the round declares artifact legs {art_legs} / conditions on left-out readers "
                                              f"{art_conds}: this wrapper does not apply; use the kit's own hvb rehearse")

    full = matrix.instruments_of()
    keep = tuple(i for i in full if matrix.population_kind(i) not in LEFT_OUT_KINDS)
    dropped = tuple(sorted(set(full) - set(keep)))
    if dropped != LEFT_OUT:
        return refuse("REHEARSE-L0-SET", f"the kit's artifact/rowmap readers are {list(dropped)}, not the pinned {list(LEFT_OUT)}")
    print(f"INSTRUMENTS kept {len(keep)} of {len(full)}; LEFT OUT {list(dropped)}: {REASON}")
    matrix.instruments_of = lambda: keep

    from hvb import cli
    kargv = ["rehearse", a.round, "--out", a.out, "--seed", str(a.seed)]
    if a.problems_per_set is not None:
        kargv += ["--problems-per-set", str(a.problems_per_set)]
    rc = cli.main(kargv)

    out = Path(a.out)
    if out.is_file():
        doc = json.loads(out.read_bytes())
        if doc.get("instruments") != list(keep):
            return refuse("REHEARSE-L0-SET", "the kit's document does not list exactly the kept instruments")
        doc["l0_wrapper"] = {"path": "legs/rehearse_l0.py", "sha256": self_sha, "kit_tree": KIT_TREE,
                             "left_out": list(dropped), "reason": REASON}
        from hvb.config.load import canonical_json
        out.write_bytes((canonical_json(doc) + "\n").encode("ascii"))
        osha = hashlib.sha256(out.read_bytes()).hexdigest()
        print(f"REHEARSE-L0 out={out} sha256={osha} left_out={','.join(dropped)} (synthetic, never evidence)")
    print(f"RESULT rehearse_l0 rc={rc} (synthetic, never evidence)")
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
