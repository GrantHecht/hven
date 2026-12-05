#!/usr/bin/env python3
# QPD I-7 verdict wrapper (DECLARATION-QPD D-6.2): a shim, no logic. usage: mut_verdict.py --output RUNNER_OUTPUT [--out R]
import os, sys
ROOT = os.environ.get("HVCHECK_ROOT") or os.path.abspath(os.path.join(os.path.dirname(__file__), *[".."] * 5))  # INSTRUMENTS.txt pins it
sys.path.insert(0, os.path.join(ROOT, "tools", "hvcheck"))
import hvcheck
sys.exit(hvcheck.main(["mutations", "--table", os.path.join(ROOT, "tools/hvcheck/tables/qpd-mutations.toml")] + sys.argv[1:]))
