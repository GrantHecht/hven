#!/usr/bin/env python3
"""QPD owed check `legs/freeze_check.py` -- the fail-closed FREEZE refusal of every governed leg's preflight
(DECLARATION-QPD-EXEC M-7, M-9).  Called by legs/preflight_leg.sh before a leg's first act.

    freeze_check.py <round.toml>          (pinned interpreter, PYTHONPATH = the kit export)

rc 2 FREEZE if FREEZE.json beside the round file is absent; not valid as the kit's strict FreezeInfo (an extra field, a
missing field, a malformed commit_utc); or differs from the live round file in round_id, config_sha256 or raw_sha256 (kit
loader), or from the export in kit_tree or kit_version (kit_identity; a dirty export is refused too).  rc 0 otherwise.
"""
from __future__ import annotations

import hashlib
import sys
from pathlib import Path


def main(argv) -> int:
    from hvb.config.load import kit_root, load_round
    from hvb.guard.self import FreezeInfo, kit_identity
    rp = Path(argv[1]).resolve()
    fp = rp.parent / "FREEZE.json"

    def refuse(msg: str) -> int:
        print(f"FREEZE {msg}")
        print("RESULT freeze_check rc=2 FREEZE")
        return 2
    if not fp.is_file():
        return refuse(f"{fp} is absent")
    data = fp.read_bytes()
    try:
        info = FreezeInfo.model_validate_json(data)
    except Exception as exc:                       # noqa: BLE001 -- any validation failure refuses
        return refuse(f"{fp} is not a valid FreezeInfo: {str(exc).splitlines()[0]}")
    lr = load_round(rp)
    kit = kit_identity(kit_root())
    bad = []
    if info.round_id != lr.round.round.id:
        bad.append(f"round_id {info.round_id} != {lr.round.round.id}")
    if info.config_sha256 != lr.config_sha256:
        bad.append("config_sha256 differs from the live round file")
    if info.raw_sha256 != lr.raw_sha256:
        bad.append("raw_sha256 differs from the live round file")
    if info.kit_tree != kit.tree:
        bad.append(f"kit_tree {info.kit_tree} != export {kit.tree}")
    if info.kit_version != kit.version:
        bad.append(f"kit_version {info.kit_version} != export {kit.version}")
    if kit.dirty:
        bad.append("the kit export is dirty")
    if bad:
        return refuse("; ".join(bad))
    print(f"FREEZE-OK {fp} sha256={hashlib.sha256(data).hexdigest()} round={info.round_id} commit_utc={info.commit_utc}")
    print("RESULT freeze_check rc=0")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
