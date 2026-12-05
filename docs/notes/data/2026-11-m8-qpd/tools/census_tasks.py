#!/usr/bin/env python3
"""READ-ONLY on the census store: build runcells2 task lines + expected rows for (corpus, base, problem, members).
usage: census_tasks.py <out.tsv> <expected.tsv> CORPUS:BASE:PROBLEM:MEMBER[,MEMBER...] ...   (MEMBER: H0, x1.., t1..)"""
import sys, glob, csv, os
S = "/home/ghecht/Projects/hven-bench-ens/.scratch/census-m8/store"
out, exp = open(sys.argv[1], "w"), open(sys.argv[2], "w")
KEYS = ["status", "iterations", "factorizations", "eval_f", "eval_jac", "objective"]
for spec in sys.argv[3:]:
    corpus, base, prob, mems = spec.split(":")
    for m in mems.split(","):
        arm = "H0" if m == "H0" else "H0@" + m
        hit = None
        for f in glob.glob(f"{S}/{corpus}/{arm}/{base}/*/*/results.csv"):
            for r in csv.DictReader(l for l in open(f) if not l.startswith("#")):
                if r["problem"] == prob: hit = r
        if hit is None: print("NO ROW", spec, m); continue
        name = f"{prob}__{corpus}__{base}__{m}"
        bf = hit["budget_facts"] if hit["budget_facts"] not in ("", "none", "None", "null") else "-1"
        out.write(f"{name}\t{prob}\t{hit['options_label']}\t{bf}\t-\n")
        exp.write(name + "\t" + "\t".join(f"{k}={hit[k]}" for k in KEYS) + f"\tbudget_wall_s={hit['budget_wall_s']}\toutcome={hit['outcome']}\n")
