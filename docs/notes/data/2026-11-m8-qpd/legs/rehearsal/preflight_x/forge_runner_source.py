#!/usr/bin/env python3
"""Preflight rehearsal helper (DECLARATION-QPD-EXEC-ADD1 A-9): write a FORGED, governed-shaped runner-check result for a
FIXTURE data root, so that preflight's RUNNER PASS path can be rehearsed before H5 exists.  Synthetic, never evidence.

    HVB_DATA=<fixture root> forge_runner_source.py <round dir of the tree> <out SOURCE.json> [key=value-json ...]

The input bindings are computed by the tree's own legs/runner_nlp5_check.py bindings() on the fixture's declared locations
(<HVB_DATA>/stores/2026-12-qpd-x/legs/H5 and <HVB_DATA>/rows/2026-12-qpd-x/H5R/PROD-R); every other field is what a
governed rc-0 result of that checker at that tree carries.  `values.<k>=<json>` / `counts.<k>=<json>` / `<k>=<json>`
override fields (rehearsal faults).  It exercises `verify` and preflight's handling of its rc, not the comparison.
"""
import json
import os
import sys
from pathlib import Path

rnd = Path(sys.argv[1]).resolve()
out = Path(sys.argv[2])
sys.path.insert(0, os.path.join(os.environ["HVB_DATA"], "kits", "kit-p6b-qpd-1a1a0c1"))
sys.path.insert(0, str(rnd / "legs"))
import qpdcore as qc                                   # noqa: E402
import runner_nlp5_check as rc                         # noqa: E402
from hvb.config.load import kit_root, load_round       # noqa: E402
from hvb.data.paths import store_root                  # noqa: E402
from hvb.guard.self import kit_identity                # noqa: E402

lr = load_round(rc.ROUND_TOML)
leg = os.path.join(str(store_root(lr.round.round.id)), "legs", "H5")
doc = {"format": rc.FORMAT, "rc": 0,
       "counts": {"cells": 5, "compared_cells": 5, "differing_cells": 0, "differences": 0, "one_side_walls": 0, "both_walls": 0,
                  "traced_violations": 0},
       "values": {"instrument": rc.SELF_REL, "instrument_blob": qc.git_blob(rc.__file__), "core_blob": qc.git_blob(qc.__file__),
                  "kit_tree": kit_identity(kit_root()).tree, "config_sha256": lr.config_sha256, "mode": "governed",
                  "params": rc.GOVERNED.params(), "token": "", "build": rc.BUILD, "rowmap_blob": qc.git_blob(str(rc.ROWMAP)),
                  "note": "FORGED synthetic fixture (preflight rehearsal); never evidence"},
       "inputs": rc.bindings(leg, "H5", rc.declared_rows(os.environ["HVB_DATA"]))}
for kv in sys.argv[3:]:
    k, v = kv.split("=", 1)
    sect, _, key = k.rpartition(".")
    (doc[sect] if sect else doc)[key] = json.loads(v)
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(json.dumps(doc, sort_keys=True, indent=1) + "\n")
print(f"FORGED {out} inputs kit={doc['inputs']['kit']['manifest']} i25={doc['inputs']['i25']['path']} "
      f"({len(doc['inputs']['i25']['files'])} files)")
