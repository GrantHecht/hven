#!/usr/bin/env python3
"""Rehearsal reader for one EXEC-table I-25 sub-run (legs/runcells_qpd.sh, legs H5R / G6 / LANE-NLP5 / REHEARSAL-QC; C763 task 2).
    check_subrun.py <sub-run dir> <i19|corpus>        (pinned interpreter; PYTHONPATH = the kit export; HVB_DATA set)
RUN.prov: profile PROD-R, binary QB, timeout_s 300, mkl/omp 1, width 4, rerun 0, box_lane 0|1 (exclusive 0), core_map = 4 cpus
on 4 distinct physical cores (legs/TOPOLOGY.txt) inside box_lane_cpus, harness = hven-bench-qpc @ e80654847, lane_build and
build_id as asked, binary_path inside $HVB_DATA/builds/<build_id>/ re-hashing to binary_sha256, tasks.tsv hashing to
tasks_sha256, runcells2_rc 0.  Rows: the qpdcore I-3 pieces nlp5_lane_check.py uses (kit .row parser, R-SCHEMA, PARSE, R-ERR,
REL-CNT): every row reached.  Prints CHECK ok / CHECK-FAIL lines and RESULT check_subrun rc=0|1.  It prints no counter."""
import hashlib, os, sys
from pathlib import Path
LEGS = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(LEGS))
import qpdcore as qc  # noqa: E402

sub_dir, lk = sys.argv[1], sys.argv[2]
HVB = os.environ["HVB_DATA"]
KIT = os.path.join(HVB, "kits", "kit-p5-qpd-f5a8437")
BUILD = {"i19": "41e9bd90f0a03ecf", "corpus": "3eabb21723212e26"}[lk]
fails = []


def chk(name, ok, detail=""):
    print(f"{'CHECK ok' if ok else 'CHECK-FAIL'} {name}{(' ' + detail) if detail else ''}")
    if not ok:
        fails.append(name)


def sha(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


s = qc.SubRun(sub_dir)
p = s.prov
for k, v in {"env_profile": "PROD-R", "binary_id": "QB", "timeout_s": "300", "mkl_num_threads": "1", "omp_num_threads": "1",
             "width": "4", "rerun": "0", "exclusive": "0", "harness": "/home/ghecht/Projects/hven-bench-qpc",
             "harness_sha": "e80654847013a53f5d5676b03a495811e2cc2907", "lane_build": lk, "build_id": BUILD,
             "runcells2_rc": "0", "env_hven": "HVEN_PDIV_LOG=,HVEN_PDIV_VEC="}.items():
    chk(f"prov:{k}", p.get(k) == v, f"{p.get(k)!r} want {v!r}")
chk("prov:box_lane", p.get("box_lane") in ("0", "1"), repr(p.get("box_lane")))
bdir = os.path.realpath(os.path.join(HVB, "builds", BUILD)) + os.sep
bp = os.path.realpath(p.get("binary_path", ""))
chk("prov:binary_path in build", bp.startswith(bdir) and os.path.isfile(bp), bp)
chk("prov:binary_sha256", os.path.isfile(bp) and sha(bp) == p.get("binary_sha256"))
chk("prov:tasks_sha256", sha(os.path.join(s.path, "tasks.tsv")) == p.get("tasks_sha256"))
topo = {}
for line in open(LEGS / "TOPOLOGY.txt"):
    if line.strip() and not line.startswith("#"):
        f = line.split()
        topo[f[0]] = (f[1], f[2])
cm = p.get("core_map", "").split(",")
aff = set()
for part in p.get("box_lane_cpus", "").split(","):
    a, _, b = part.partition("-")
    aff |= {str(i) for i in range(int(a), int(b or a) + 1)} if a else set()
chk("prov:core_map 4 distinct physical cores in the hold", len(cm) == 4 and all(c in topo and c in aff for c in cm)
    and len({topo[c] for c in cm if c in topo}) == 4, f"{cm} hold {sorted(aff, key=int)}")
qc.parse_rows(s, KIT)
qc.schema(s)
qc.parse_check(s)
cls = qc.r_err(s)
qc.rel_cnt(s, cls)
chk("rows: .row set == task set", set(s.rows) == {n for n, _ in s.tasks}, f"{sorted(s.rows)}")
chk("rows: every row reached", bool(cls) and all(v == "reached" for v in cls.values()), f"{cls}")
rc = 1 if fails else 0
print(f"RESULT check_subrun rc={rc} {sub_dir}")
sys.exit(rc)
