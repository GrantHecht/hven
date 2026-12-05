#!/usr/bin/env python3
"""READ-ONLY on the census store: runcells2 task lines for member 0 of TRAIN/CAP + NLP-46 (tasks_m0.tsv, labels and
budgets from the census H0 rows) and for the five NLP-46 pdiv cells at x0 members x101..x141 (tasks_nlp5_x.tsv).
usage: gen_tasks.py <census store> <outdir>"""
import csv, glob, os, sys
S, out = sys.argv[1:3]
REL = "3.552713678800501e-15"
rows = []
for corpus in ("TRAIN-238", "CAP-238-1", "CAP-238-01", "NLP-46"):
    seen = {}
    for f in sorted(glob.glob(f"{S}/{corpus}/H0/*/*/*/results.csv")):
        base = f.split("/")[-4]
        for r in csv.DictReader(l for l in open(f) if not l.startswith("#")):
            seen[(r["problem"], base)] = r          # exclusive-tier files sort after corun: the declared row wins
    for (prob, base), r in sorted(seen.items()):
        bf = r["budget_facts"] if r["budget_facts"] not in ("", "none", "None", "null") else "-1"
        rows.append((f"{prob}__{corpus}__{base}__H0", prob, r["options_label"], bf, corpus, base))
with open(f"{out}/tasks_m0.tsv", "w") as fo:
    for name, prob, label, bf, _, _ in rows: fo.write(f"{name}\t{prob}\t{label}\t{bf}\t-\n")
N5 = {("ACOPP118", "default"), ("STEENBRD", "default"), ("STEENBRE", "default"), ("BRITGAS", "default"), ("SAWPATH", "sqp-qn")}
with open(f"{out}/tasks_nlp5_x.tsv", "w") as fo:
    for name, prob, label, bf, corpus, base in rows:
        if corpus == "NLP-46" and (prob, base) in N5:
            for s in range(101, 142):
                fo.write(f"{prob}__NLP-46__{base}__x{s}\t{prob}\t{label}+ens_member=x{s}+x0_perturb_rel={REL}+x0_perturb_seed={s}\t{bf}\t-\n")
print(len(rows), "member-0 tasks;", {c: sum(1 for r in rows if r[4] == c) for c in ("TRAIN-238", "CAP-238-1", "CAP-238-01", "NLP-46")})
