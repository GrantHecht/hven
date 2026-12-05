#!/usr/bin/env python3
"""QPD owed instrument `legs/freeze_write.py` (DECLARATION-QPD-EXEC M-7; also the LAND round, M-15).

    freeze_write.py <round.toml> <freeze-commit> [--instruments INSTRUMENTS.txt] [--repo DIR]

Run with the pinned interpreter and PYTHONPATH = the kit export.  Writes FREEZE.json beside the round file (where the kit's
`load_freeze` reads it), holding exactly the kit's FreezeInfo fields:
  format = "hvb-freeze/1"; round_id, config_sha256, raw_sha256 from the kit loader on the round file; kit_version, kit_tree
  from `kit_identity` of the export (kit_tree must equal INSTRUMENTS.txt's KIT-TREE, and the export must be clean);
  commit_utc = the committer time of <freeze-commit> in UTC, YYYY-MM-DDTHH:MM:SSZ.
The round file must be committed and unmodified at <freeze-commit>'s descendant HEAD (its bytes equal `git show HEAD:<path>`).
It validates the document with the strict FreezeInfo model and round-trips it through `load_freeze` (equal to the inputs).
rc 2 FREEZE-EXISTS if FREEZE.json already exists; rc 2 FREEZE-INPUT on any other refusal.  Never overwrites.
"""
from __future__ import annotations

import argparse
import datetime
import json
import os
import re
import subprocess
import sys
from pathlib import Path


class Stop(Exception):
    def __init__(self, token, msg):
        super().__init__(msg)
        self.token = token


def git(repo: Path, *args: str) -> str:
    done = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True)
    if done.returncode != 0:
        raise Stop("FREEZE-INPUT", f"git {' '.join(args)} failed: {done.stderr.strip()[-200:]}")
    return done.stdout.strip()


def build(round_path: Path, commit: str, instruments: Path, repo: Path) -> dict:
    from hvb.config.load import kit_root, load_round
    from hvb.guard.self import kit_identity
    if not re.fullmatch(r"[0-9a-f]{7,40}", commit):
        raise Stop("FREEZE-INPUT", f"freeze commit {commit!r} is not a hex sha")
    full = git(repo, "rev-parse", "--verify", f"{commit}^{{commit}}")
    if subprocess.run(["git", "-C", str(repo), "merge-base", "--is-ancestor", full, "HEAD"]).returncode != 0:
        raise Stop("FREEZE-INPUT", f"{full} is not an ancestor of HEAD")
    rel = os.path.relpath(round_path.resolve(), Path(git(repo, "rev-parse", "--show-toplevel")))
    head_bytes = subprocess.run(["git", "-C", str(repo), "show", f"HEAD:{rel}"], capture_output=True).stdout
    if head_bytes != round_path.read_bytes():
        raise Stop("FREEZE-INPUT", f"{rel} differs from its committed bytes at HEAD (or is not committed)")
    epoch = int(git(repo, "show", "-s", "--format=%ct", full))
    commit_utc = datetime.datetime.fromtimestamp(epoch, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    lr = load_round(round_path)
    kit = kit_identity(kit_root())
    if kit.dirty:
        raise Stop("FREEZE-INPUT", "the kit export is dirty")
    m = re.search(r"KIT-TREE ([0-9a-f]{40})", instruments.read_text())
    if not m or m.group(1) != kit.tree:
        raise Stop("FREEZE-INPUT", f"kit tree {kit.tree} != INSTRUMENTS.txt KIT-TREE {m.group(1) if m else None}")
    return {"format": "hvb-freeze/1", "round_id": lr.round.round.id, "kit_version": kit.version, "kit_tree": kit.tree,
            "config_sha256": lr.config_sha256, "raw_sha256": lr.raw_sha256, "commit_utc": commit_utc}


def write(round_path: Path, doc: dict) -> Path:
    from hvb.config.load import load_freeze
    from hvb.guard.self import FreezeInfo
    out = round_path.parent / "FREEZE.json"
    if out.exists():
        raise Stop("FREEZE-EXISTS", f"{out} already exists: never overwritten")
    info = FreezeInfo.model_validate_json(json.dumps(doc))
    data = (json.dumps(info.model_dump(mode="json"), sort_keys=True, indent=1) + "\n").encode()
    fd = os.open(out, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
    try:
        os.write(fd, data)
        os.fsync(fd)
    finally:
        os.close(fd)
    back = load_freeze(round_path)
    if back is None or back.model_dump(mode="json") != doc:
        raise Stop("FREEZE-INPUT", f"{out} does not round-trip through load_freeze to the inputs")
    return out


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("round")
    ap.add_argument("commit")
    ap.add_argument("--instruments")
    ap.add_argument("--repo")
    a = ap.parse_args(argv[1:])
    rp = Path(a.round).resolve()
    instr = Path(a.instruments) if a.instruments else Path(__file__).resolve().parent.parent / "INSTRUMENTS.txt"
    repo = Path(a.repo) if a.repo else rp.parent
    out = rp.parent / "FREEZE.json"
    if out.exists():
        raise Stop("FREEZE-EXISTS", f"{out} already exists: never overwritten")
    doc = build(rp, a.commit, instr, repo)
    p = write(rp, doc)
    import hashlib
    print(f"FREEZE {p} sha256={hashlib.sha256(p.read_bytes()).hexdigest()} " + " ".join(f"{k}={v}" for k, v in doc.items()))
    print("RESULT freeze_write rc=0")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except Stop as s:
        print(f"{s.token} {s}")
        print(f"RESULT freeze_write rc=2 {s.token}")
        sys.exit(2)
