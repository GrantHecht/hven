#!/usr/bin/env python3
"""G6.2: STAB-E and complement cell lists from the census selection seeds (READ-ONLY on the census store).
usage: <hven-bench-qpdr venv python> stabe.py <hven-bench-qpdr> <census store> <tasks_pdiv26.tsv> <out.txt>
Writes one line per TRAIN/CAP cell: SET corpus set_id problem base census_class [pdiv]; then the 5 NLP-46 pdiv cells."""
import os, sys
hb, store, tasks, out = sys.argv[1:5]
sys.path.insert(0, os.path.join(hb, "tu"))
import ens
CORP = ["TRAIN-238", "CAP-238-1", "CAP-238-01"]
e = ens.load_ensemble(store, "H0", CORP, 5, "x0")
cls = ens.classes_of(e, dict(ens.DEFAULT_PARAMS, members=5, kind="x0"))
pd = set(); nlp = []
for line in open(tasks):
    f = line.rstrip("\n").split("\t")
    if not f[0].endswith("__H0"): continue
    prob, label = f[1], f[2]
    base = label.split("+")[0]
    corpus = "CAP-238-01" if "caller_step_limit=0.1" in label else "CAP-238-1" if "caller_step_limit=1" in label else "TRAIN-238"
    if prob in ("BRITGAS", "SAWPATH", "ACOPP118", "STEENBRD", "STEENBRE"): nlp.append((prob, base)); continue
    pd.add((corpus, prob, base))
lines = []; hit = set()
for cid in sorted(cls):
    corpus, sid, prob, base = cid
    isp = (corpus, prob, base) in pd
    if isp: hit.add((corpus, prob, base))
    s = "STAB-E" if cls[cid] in (ens.STATUS_UNSTABLE, ens.COST_UNSTABLE) or isp else "COMPLEMENT"
    lines.append(f"{s} {corpus} {sid} {prob} {base} {cls[cid]}{' pdiv' if isp else ''}")
miss = pd - hit
assert not miss, f"pdiv cells not found in TRAIN/CAP: {miss}"
for prob, base in nlp: lines.append(f"STAB-E NLP-46 nlp {prob} {base} - pdiv")
open(out, "w").write("\n".join(lines) + "\n")
n = lambda k: sum(1 for l in lines if l.startswith(k + " "))
print(f"STAB-E {n('STAB-E')} cells (incl. 5 NLP-46), COMPLEMENT {n('COMPLEMENT')}; classes", {k: sum(1 for v in cls.values() if v == k) for k in set(cls.values())})
