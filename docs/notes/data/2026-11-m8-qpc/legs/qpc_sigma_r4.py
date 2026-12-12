#!/usr/bin/env python3
"""QPC supplementary sigma reader (gate-QPC/DEVIATIONS.md item 16; DECLARATION-QPC-r4 r4-4).

  qpc_sigma_r4.py <bench> <store> <BINARIES> <freeze.json> <arm> --not-reached FILE [--no-exclude] [--json OUT]

Per family, sum p_H and sum p_R (H0) on the STRICT reading and on the OPTIMAL+ACCEPTABLE reading, with the NOT-REACHED cells
(listed by name in FILE) excluded from BOTH sides.  p is the pinned reader's: the fraction of members (member 0 + the
perturbed ones) whose row is strict-optimal (ens.strict_fraction) / optimal-or-acceptable (i19_rule.is_acc); the family
grouping is i19_rule.by_family; the slack is the freeze's sigma_p_slack.  Pass iff sum p_H >= sum p_R - slack.
The pinned harness is only imported, never modified.  With --no-exclude the cell set is the pinned reader's (all ids): the
A/A control against the committed read-*.json.
Fail closed (exit 2, no table): a listed name not in the store; a listed cell that is not not-ended in EVERY member of BOTH
H0 and the arm; a cell not-ended in every member of both that is not listed; an arm/H0 with no rows; a malformed list.
"""
import argparse
import json
import os
import sys
from fractions import Fraction


def stop(msg):
    sys.stderr.write("STOP: %s\n" % msg)
    sys.exit(2)


def parse_list(path):
    names = []
    with open(path) as f:
        for ln in f:
            ln = ln.strip()
            if not ln or ln.startswith("#"):
                continue
            try:
                corpus, rest = ln.split(None, 1)
            except ValueError:
                stop("malformed NOT-REACHED line %r" % ln)
            parts = rest.split("/")
            if len(parts) != 4 or parts[2] != "hven-sqp":
                stop("malformed NOT-REACHED line %r (want 'CORPUS set/PROBLEM/hven-sqp/BASE')" % ln)
            names.append((corpus, parts[1], parts[3], ln))
    if not names:
        stop("empty NOT-REACHED list %s" % path)
    return names


def main():
    ap = argparse.ArgumentParser()
    for a in ("bench", "store", "binaries", "freeze", "arm"):
        ap.add_argument(a)
    ap.add_argument("--not-reached", required=True)
    ap.add_argument("--no-exclude", action="store_true")
    ap.add_argument("--json")
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(os.path.realpath(a.bench), "tu"))
    import ens
    import i19_cells
    import i19_rule
    import i19_run
    spec = i19_run.load_spec()
    i19_cells.register_binary_arms(spec, i19_cells.read_declared_binaries(a.binaries))
    if not os.path.isfile(a.freeze):
        stop("freeze %s missing" % a.freeze)
    frozen = ens.load_freeze(a.freeze)
    params = ens.params_from_json(frozen["params"])
    corpora = frozen["source"]["corpora"]
    m = frozen["n_members"] - 1
    kind = frozen["kind"]
    base = ens.load_ensemble(a.store, "H0", corpora, m, kind, spec=spec)      # SystemExit "STOP: ... no rows" if absent
    arm = ens.load_ensemble(a.store, a.arm, corpora, m, kind, spec=spec)
    ens.check_baseline_matches(frozen, base)
    if base.ids != arm.ids:
        stop("H0 and %s have different cell sets" % a.arm)
    ids = list(base.ids)
    nr_listed = set()
    for corpus, prob, bs, ln in parse_list(a.not_reached):
        hit = [c for c in ids if c[0] == corpus and c[2] == prob and c[3] == bs]
        if corpus not in corpora:
            continue                                  # a name of the other corpus: not this freeze's population
        if len(hit) != 1:
            stop("listed NOT-REACHED name %r matches %d cells of the store (want exactly 1)" % (ln, len(hit)))
        nr_listed.add(hit[0])
    never = lambda e, c: not any(r["ended"] for r in e.recs(c))
    nr_derived = {c for c in ids if never(base, c) and never(arm, c)}
    for c in sorted(nr_listed - nr_derived):
        stop("listed cell %s is not not-ended in every member of both H0 and %s" % (ens.ckey(c), a.arm))
    for c in sorted(nr_derived - nr_listed):
        stop("cell %s is not-ended in every member of both H0 and %s but is not in the NOT-REACHED list" % (ens.ckey(c), a.arm))
    partial = sorted(ens.ckey(c) for c in ids if c not in nr_derived and
                     (not all(r["ended"] for r in base.recs(c)) or not all(r["ended"] for r in arm.recs(c))))
    keep = ids if a.no_exclude else [c for c in ids if c not in nr_listed]
    frac = {"strict": lambda e, c: ens.strict_fraction(e.recs(c)),
            "acceptable": lambda e, c: Fraction(sum(1 for r in e.recs(c) if i19_rule.is_acc(r)), len(e.recs(c)))}
    slack = Fraction(str(params["sigma_p_slack"])) if not isinstance(params["sigma_p_slack"], Fraction) else params["sigma_p_slack"]
    out = {"arm": a.arm, "freeze": os.path.basename(a.freeze), "corpora": corpora, "members": m + 1, "exclusion": not a.no_exclude,
           "excluded": [ens.ckey(c) for c in sorted(nr_listed)] if not a.no_exclude else [],
           "partial_not_excluded": partial, "slack": float(slack), "families": {}}
    ok_all = True
    for fam, fids in sorted(i19_rule.by_family(keep).items()):
        row = {"cells": len(fids)}
        for rd, f in frac.items():
            sh = sum(f(arm, c) for c in fids)
            sr = sum(f(base, c) for c in fids)
            ok = sh >= sr - slack
            ok_all &= ok
            row[rd] = {"sum_p_H": float(sh), "sum_p_R": float(sr), "margin": float(sh - sr + slack), "pass": bool(ok)}
        out["families"][fam] = row
    out["all_pass"] = ok_all
    print("SIGMA-R4 arm=%s corpora=%s members=%d exclusion=%s excluded=%d partial_kept=%d" % (
        a.arm, ",".join(corpora), m + 1, not a.no_exclude, 0 if a.no_exclude else len(nr_listed), len(partial)))
    for fam, row in out["families"].items():
        for rd in ("strict", "acceptable"):
            r = row[rd]
            print("SIGMA %-9s %-10s cells=%3d sum_p_H=%8.3f sum_p_R=%8.3f margin=%+7.3f %s" % (
                fam, rd, row["cells"], r["sum_p_H"], r["sum_p_R"], r["margin"], "PASS" if r["pass"] else "FAIL"))
    print("SIGMA-R4 ALL %s" % ("PASS" if ok_all else "FAIL"))
    if a.json:
        with open(a.json, "w") as h:
            json.dump(out, h, indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
