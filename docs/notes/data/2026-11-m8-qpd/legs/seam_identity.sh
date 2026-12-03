#!/usr/bin/env bash
# QPD I-24 (DECLARATION-QPD D-6.2): a shim, no logic. The BUILD part of I-24 is a separate, later step; this
# only compares two PRE-BUILT trees: seam_identity.sh --a TREE_H --b TREE_H_SEAM_REVERTED --a-src SRC --b-src SRC [--out R]
ROOT="${HVCHECK_ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../../.." && pwd)}"   # INSTRUMENTS.txt pins it
if [ "$#" -eq 0 ]; then echo "INPUT no pre-built trees given (--a/--b); this instrument builds nothing"; exit 2; fi
exec python3 "$ROOT/tools/hvcheck/hvcheck.py" object-identity --table "$ROOT/tools/hvcheck/tables/qpd-seam.toml" "$@"
