#!/usr/bin/env python3
"""QPD owed instrument `legs/stabe_r4.py` (DECLARATION-QPD I-18; PREFREEZE-GATES-r4 r4-3 item 2; D-13 column X, cases 21, 23).

    stabe_r4.py write <out>      write the derived list (refuses an existing <out>)
    stabe_r4.py check <file>     rc 0 iff <file> equals the derivation byte for byte

The derivation: readings/stabe-cells.txt (719 lines; must be git blob ec8bc88eae015e4de7c1fde27d6ddf9118a8a877) with EXACTLY
the five spike-touched lines of r4-3 item 2 OMITTED (not relabelled: power.py reads every line whose first token is not
`STAB-E` as COMPLEMENT), each found exactly once:
    TRAIN-238 CRESC100 default, TRAIN-238 CRESC50 sqp-qn, CAP-238-01 DEMBO7 sqp-qn, NLP-46 BRITGAS default,
    NLP-46 STEENBRE default.
The result has 714 lines, in the source order.  Its sha256 is printed (DERIVED line); the committed
readings/stabe-cells-r4.txt and the sha256 g6_input_check.py requires are that output.
R-SELF first (house style, I-RSELF-LEG, leg G6): this file and the I-3 core against their one INSTRUMENTS.txt line covering G6.
rc 0 = derived / equal; rc 2 = R-SELF, STABE-SRC (source blob, a spike line not found exactly once, a line count), STABE (the
checked file differs from the derivation: a sixth line removed, a line added or edited), EXISTS, ARGS.
"""
from __future__ import annotations

import hashlib
import os
import sys
from pathlib import Path

LEGS = Path(__file__).resolve().parent
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                  # noqa: E402

SELF_REL = "legs/stabe_r4.py"
LEG = "G6"
SELF_PATH = os.path.abspath(__file__)
INSTR = qc.INSTR
SRC = LEGS.parent / "readings" / "stabe-cells.txt"
SRC_BLOB = "ec8bc88eae015e4de7c1fde27d6ddf9118a8a877"
SRC_LINES = 719
SPIKE = (("TRAIN-238", "CRESC100", "default"), ("TRAIN-238", "CRESC50", "sqp-qn"), ("CAP-238-01", "DEMBO7", "sqp-qn"),
         ("NLP-46", "BRITGAS", "default"), ("NLP-46", "STEENBRE", "default"))
OUT_LINES = 714


def derive() -> bytes:
    if qc.git_blob(str(SRC)) != SRC_BLOB:
        raise qc.Stop("STABE-SRC", f"readings/stabe-cells.txt is blob {qc.git_blob(str(SRC))}, not {SRC_BLOB}")
    lines = SRC.read_bytes().decode().splitlines(keepends=True)
    if len(lines) != SRC_LINES:
        raise qc.Stop("STABE-SRC", f"readings/stabe-cells.txt has {len(lines)} lines, not {SRC_LINES}")
    keep, hit = [], {s: 0 for s in SPIKE}
    for ln in lines:
        t = ln.split()
        key = (t[1], t[3], t[4]) if len(t) >= 5 and t[0] == "STAB-E" else None
        if key in hit:
            hit[key] += 1
            continue
        keep.append(ln)
    bad = {s: n for s, n in hit.items() if n != 1}
    if bad:
        raise qc.Stop("STABE-SRC", f"spike lines not found exactly once as STAB-E lines: {bad}")
    if len(keep) != OUT_LINES:
        raise qc.Stop("STABE-SRC", f"derived list has {len(keep)} lines, not {OUT_LINES}")
    out = "".join(keep).encode()
    print(f"DERIVED readings/stabe-cells-r4.txt lines={len(keep)} sha256={hashlib.sha256(out).hexdigest()} "
          f"(source blob {SRC_BLOB}; omitted: " + "; ".join(" ".join(s) for s in SPIKE) + ")", flush=True)
    return out


def main(argv) -> int:
    print(f"INSTRUMENT {SELF_REL} blob {qc.git_blob(SELF_PATH)}", flush=True)
    try:
        blob = qc.self_check(SELF_REL, SELF_PATH, LEG, instr=INSTR)
        core = qc.self_check(qc.SELF_REL, os.path.abspath(qc.__file__), LEG, instr=INSTR)
        print(f"R-SELF {SELF_REL} {blob} ok for leg {LEG}; {qc.SELF_REL} {core} ok for leg {LEG}", flush=True)
        if len(argv) != 3 or argv[1] not in ("write", "check"):
            raise qc.Stop("ARGS", "usage: stabe_r4.py write <out> | check <file>")
        want = derive()
        p = Path(argv[2])
        if argv[1] == "write":
            if p.exists():
                raise qc.Stop("EXISTS", f"{p} exists")
            p.write_bytes(want)
            print(f"WROTE {p}")
        else:
            got = p.read_bytes() if p.is_file() else None
            if got != want:
                n = None if got is None else len(got.decode(errors="replace").splitlines())
                raise qc.Stop("STABE", f"{p} ({n} lines, sha256 {hashlib.sha256(got).hexdigest() if got else None}) != the derivation")
            print(f"EQUAL {p}")
    except qc.Stop as s:
        print(f"{s.token} {s.msg}")
        print(f"RESULT stabe_r4 rc={s.rc} {s.token}")
        return s.rc
    print("RESULT stabe_r4 rc=0")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
