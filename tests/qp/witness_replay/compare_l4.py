#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Compares the L4 replay (hven_witness_replay) against the aligned offline reference
(witness_eval_aligned.py), dump by dump.

usage: compare_l4.py <offline.tsv> <replay.tsv> [--name NAME] [--quiet] [--expect N]
                     [--instruments FILE]

THE EXIT DATA-HALF FIELD (AMENDMENT-QPCS-M8 section 3 and section 5 row 12; DECLARATION-QPCS-legs-r3
r3-4.8). `exit_data_half_refusal` (the certificate's data half read on the EXPORTED point and
multipliers, whatever the tier) is ASSERTED: any dump on which the two sides disagree is a DISAGREE,
rc 1, with no band tolerance (it is a verdict, not a rounding-scale sub-classification). Both inputs
must carry the column, and exactly N dumps (`--expect`, default 1116: the p7 corpus), or the run is
refused (rc 2, tokens FIELD and COUNT). The first output lines are the R-SELF blob line and a
provenance stamp (r3-4.1 R-SELF; `--instruments` names the INSTRUMENTS.txt to check, default
legs-r3/INSTRUMENTS.txt of the repository; absent, the instrument reports UNPINNED and runs). The last
line is `RESULT rc=<n> <tokens>`.

Pass condition (design v3 delta section 7, L4; settler C601 A12; amended by the settler's ruling
on the row-snap L4 result, option (a)): tier agreement on every dump outside the band rho in
[0.5, 2], borderline cases listed, any other difference stops the round -- where EXACT vs FLOOR is
a rounding-level sub-classification of PASS and is REPORTED, not asserted. What is asserted: pass
vs non-pass, every non-pass tier (column_local is asserted as its own tier), the sign, flip and
data-half readings and -- when both sides carry it, i.e. replay against replay (strict build
against production build) -- `clean`, on EVERY dump, with the other fields below.

THE PRINCIPLE (settler ruling after the qpcs_151312_00001 STOP, by DEFINITION, not by observed
agreement): a reading is asserted across builds unless it is defined by comparing a
rounding-scale residual against a threshold (or depends on the exact/floor split); such readings
are REPORTED. Reported: exact vs floor, snapped_rows (it counts rows the snap zeroed; a row an
exact cancellation leaves at 0.0 in one arithmetic and ~1e-37 under FMA is counted only in the
second), the winning class, rounding_excused (|r*| > tau t*, with r* inside the rounding
allowance) and magnitude_dependent (|r*| minus an allowance whose 100 u mA term exists only on the
floor tier, against tau t*). Asserted: clean = !(sign || flip || data half), set on the pass
class only -- a function of asserted readings.

usage for the cross-build pair: compare_l4.py <replay-strict.tsv> <replay-production.tsv>
(the first file plays "offline" in the output).

EXACT/FLOOR. The two tiers differ only in whether the winning candidate's residual sits within the
exact allowance c u m* or within the floor allowance c u m* + kappa_w u mA*. On a self-relative
column (t = |r|, a homogeneous column balanced by order-100 multipliers) the computed residual sits
between the two at a few u m*, so an ulp-level change in the multipliers (FMA contraction, a
different LAPACK, summation order) can move a dump across, and no finite allowance removes that
boundary. An exact/floor difference is listed with each side's residual against both allowances
(r_over_exact = |r|/(c u m), r_over_floor = |r|/(c u m + kappa_w u mA) at the deciding column dcol,
plus rho and rho_loc). It is accepted ONLY on the dumps PREDICTED before the stage-2 rerun
(AMENDMENT-QPCS-SNAP.md section 6.3 and its addendum; `PREDICTED` below); on any other dump it is a
STOP. On a dump whose exact/floor sub-classification differs, a different candidate wins by
construction, so its winning class and snapped_rows follow the sub-classification and are reported
with it rather than asserted.

A tier disagreement is BORDERLINE when a deciding quantity of EITHER side lies in the band
[0.5, 2] -- the deciding quantities being rho(lambda^) and rho of the winning candidate (both
sides) and rho_loc and rho_comp of the winning candidate (offline only; the library does not
expose them). Otherwise it is a STOP. Differences in the other ASSERTED fields (F, C, U,
rho(lambda^) to a relative 1e-2, the bucket, the three flags, and -- replay against replay --
clean) are counted and listed apart from the tier, with the same band rule applied to them. The
winning candidate class, the rows the snap zeroed, rounding_excused and magnitude_dependent are
compared and REPORTED only.

Exit status: 0 = pass (no STOP, no unexplained field difference and no exit data-half DISAGREE),
1 = otherwise (tokens STOP, DISAGREE); 2 = input refused (tokens FIELD, COUNT, R-SELF).
"""
import collections
import datetime
import hashlib
import os
import platform
import socket
import subprocess
import sys

BAND = (0.5, 2.0)
PASS_SUB = ("exact", "floor")
# Named BEFORE the rerun under the ruling: the dumps the stage-1 PAMP=4 stress test (section 6.3)
# moved exact <-> floor (150727_00021, 151002_00001, 151323_00001, 151385_00001) plus
# 150945_00001, the shape-identical twin of 151323_00001 that section 6.3 names in the same
# near-threshold family. Do not edit this set to absorb a result.
PREDICTED = frozenset("qpcs_%s.txt" % s for s in (
    "150727_00021", "150945_00001", "151002_00001", "151323_00001", "151385_00001"))
RTOL = 1e-2  # rho comparisons: rho = (|r| - c u m) / (tau t) cancels, so summation-order noise reaches ~7e-3 relative on the corpus


HERE = os.path.dirname(os.path.abspath(__file__))
REQUIRED = ("file", "F", "C", "U", "rho_hat", "tier", "bucket", "winning_candidate", "rho", "sign_refusal",
            "bound_sign_flip", "data_half_refusal", "exit_data_half_refusal")


def self_blob():
    r = subprocess.run(["git", "hash-object", os.path.abspath(__file__)], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else hashlib.sha1(
        b"blob %d\0" % os.path.getsize(__file__) + open(__file__, "rb").read()).hexdigest()


def stamp(blob):
    r = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True)
    top = r.stdout.strip() if r.returncode == 0 else None
    commit = "unknown"
    if top:
        r = subprocess.run(["git", "-C", top, "rev-parse", "HEAD"], capture_output=True, text=True)
        commit = r.stdout.strip() or "unknown"
    print("R-SELF blob %s %s" % (blob, os.path.relpath(os.path.abspath(__file__), top) if top else __file__))
    print("STAMP toolchain=python%s host=%s utc=%s qpcs-m8=%s"
          % (platform.python_version(), socket.gethostname(),
             datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), commit))
    return top


def check_self(blob, top, instruments):
    path = instruments or (os.path.join(top, "docs", "notes", "data", "2026-11-m8-qpcs", "legs-r3", "INSTRUMENTS.txt")
                           if top else None)
    if not path or not os.path.exists(path):
        if instruments:
            return "INSTRUMENTS file %s does not exist" % instruments
        print("R-SELF UNPINNED (no legs-r3/INSTRUMENTS.txt; stage-2 rehearsal use)")
        return None
    rel = os.path.relpath(os.path.abspath(__file__), top) if top else os.path.basename(__file__)
    seen = 0
    for line in open(path):
        f = line.split()
        if len(f) >= 3 and (f[1] == rel or f[1].endswith("/" + os.path.basename(__file__))):
            seen += 1
            if f[2] != blob:
                return "blob %s differs from the INSTRUMENTS.txt line (%s)" % (blob, f[2])
    if seen == 0:
        return "no INSTRUMENTS.txt line names this instrument"
    print("R-SELF PASS (%d INSTRUMENTS.txt line(s))" % seen)
    return None


def read(path):
    rows = {}
    with open(path) as f:
        head = f.readline().rstrip("\n").split("\t")
        for line in f:
            p = line.rstrip("\n").split("\t")
            if len(p) > 1 and p[1] == "LOADERROR":
                rows[p[0]] = {"file": p[0], "LOADERROR": p[2] if len(p) > 2 else ""}
                continue
            rows[p[0]] = dict(zip(head, p))
    return rows


def fl(s):
    return float(s)


def cls_of(win):
    """Candidate ids of the amended reading (settler C621): 0 lambda^, 1 snap(lambda^), 2 null,
    3-5 stage 1, 6-8 stage 2 (each read through the snap)."""
    w = int(win)
    return {-1: "none", 0: "lambda_hat", 1: "snap_hat", 2: "null"}.get(w, "stage1" if 3 <= w <= 5 else "stage2")


def in_band(*vals):
    return any(BAND[0] <= v <= BAND[1] for v in vals)


def close(a, b, rtol=RTOL):
    if a == b:
        return True
    if a != a and b != b:
        return True
    return abs(a - b) <= rtol * max(abs(a), abs(b))


def compare(off, rep):
    """Returns (rows, summary) where rows = per-file dicts of differences."""
    diffs = []
    names = sorted(set(off) | set(rep))
    for nm in names:
        o, r = off.get(nm), rep.get(nm)
        if o is None or r is None or "LOADERROR" in o or "LOADERROR" in r:
            diffs.append(dict(file=nm, kind="MISSING/LOADERROR", fields=["load"], band=False))
            continue
        fields = []
        sub = o["tier"] != r["tier"] and o["tier"] in PASS_SUB and r["tier"] in PASS_SUB
        if sub:
            fields.append("exact_floor" if nm in PREDICTED else "exact_floor_unpredicted")
        elif o["tier"] != r["tier"]:
            fields.append("tier")
        for k in ("F", "C", "U"):
            if o[k] != r[k]:
                fields.append(k)
        if not close(fl(o["rho_hat"]), fl(r["rho_hat"])):
            fields.append("rho_hat")
        if cls_of(o["winning_candidate"]) != cls_of(r["winning_candidate"]):
            # Candidates whose rho differ only in the last digits tie: which of them the strict
            # (rank, rho, order) selection returns is then decided by rounding, not by the algorithm.
            # A winning-class difference with the final rho and tier AGREEING is that tie and is
            # counted apart ("tie_class"); with a different rho or tier it is a real difference.
            if o["tier"] == r["tier"] and close(fl(o["rho"]), fl(r["rho"])):
                fields.append("tie_class")
            elif sub:
                fields.append("exact_floor_class")
            else:
                fields.append("winning_class")
        if o["bucket"] != r["bucket"]:
            fields.append("bucket")
        for k in ("sign_refusal", "bound_sign_flip", "data_half_refusal"):
            if o[k] != r[k]:
                fields.append(k)
        if o["exit_data_half_refusal"] != r["exit_data_half_refusal"]:
            fields.append("exit_data_half_refusal")  # asserted, no band tolerance (see usage)
        # rows the snap zeroed in the winning candidate (offline `nsnap`, replay `snapped_rows`)
        so = o.get("nsnap", o.get("snapped_rows"))
        if so is not None and "snapped_rows" in r and so != r["snapped_rows"]:
            fields.append("snapped_rows")  # reported, not asserted (rider L4)
        for k in ("rounding_excused", "magnitude_dependent", "clean"):  # the first two reported only
            if k in o and k in r and o[k] != r[k]:
                fields.append(k)
        if not fields:
            continue
        band = in_band(fl(o["rho_hat"]), fl(r["rho_hat"]), fl(o["rho"]), fl(r["rho"]),
                       fl(o.get("rho_loc", "0")), fl(o.get("rho_comp", "0")))
        diffs.append(dict(file=nm, kind="diff", fields=fields, band=band, o=o, r=r))
    return diffs


def main():
    args = sys.argv[1:]
    opt = {}
    for key in ("--name", "--expect", "--instruments"):
        if key in args:
            k = args.index(key)
            opt[key] = args[k + 1]
            del args[k:k + 2]
    quiet = "--quiet" in args
    argv = [a for a in args if not a.startswith("--")]
    name = opt.get("--name", "corpus")
    if len(argv) != 2:
        print(__doc__)
        return 2
    blob = self_blob()
    top = stamp(blob)
    bad = check_self(blob, top, opt.get("--instruments"))
    if bad:
        print("R-SELF %s" % bad)
        print("RESULT rc=2 R-SELF")
        return 2
    expect = int(opt.get("--expect", "1116"))
    refused = []
    for label, path in (("offline", argv[0]), ("replay", argv[1])):
        with open(path) as fh:
            head = fh.readline().rstrip("\n").split("\t")
            nrows = sum(1 for ln in fh if ln.strip())
        miss = [c for c in REQUIRED if c not in head]
        if miss:
            refused.append("FIELD %s input %s lacks the reading field(s) %s" % (label, path, miss))
        if nrows != expect:
            refused.append("COUNT %s input %s has %d dumps, expected %d" % (label, path, nrows, expect))
    if refused:
        for line in refused:
            print(line)
        print("RESULT rc=2 %s" % " ".join(sorted({l.split()[0] for l in refused})))
        return 2
    off, rep = read(argv[0]), read(argv[1])
    diffs = compare(off, rep)
    both = [n for n in off if n in rep and "LOADERROR" not in off[n] and "LOADERROR" not in rep[n]]
    tiers = ["column_local", "exact", "floor", "component_only", "rowless", "refusal", "size_skip",
             "numerical_skip", "contract_error"]
    co = collections.Counter(off[n]["tier"] for n in both)
    cr = collections.Counter(rep[n]["tier"] for n in both)
    tier_diff = [d for d in diffs if "tier" in d["fields"]]
    tier_stop = [d for d in tier_diff if not d["band"]]
    tier_border = [d for d in tier_diff if d["band"]]
    # exact/floor: reported on the PREDICTED dumps, a STOP on any other (the band rule still lists
    # an in-band case as borderline, as for any tier difference).
    ef = [d for d in diffs if {"exact_floor", "exact_floor_unpredicted"} & set(d["fields"])]
    ef_border = [d for d in ef if d["band"]]
    ef_reported = [d for d in ef if not d["band"] and "exact_floor" in d["fields"]]
    ef_stop = [d for d in ef if not d["band"] and "exact_floor_unpredicted" in d["fields"]]
    # Not asserted (the ruling's list is the asserted set): the rho-tied class, the exact/floor
    # split and its consequent class, snapped_rows (rider L4), and the WINNING CLASS of a read
    # (which candidate won, or was best among non-passing ones): it is not a verdict, and is
    # listed below.
    not_asserted = {"tie_class", "exact_floor", "exact_floor_unpredicted", "exact_floor_class",
                    "snapped_rows", "winning_class", "rounding_excused", "magnitude_dependent"}
    other = [dict(d, fields=[f for f in d["fields"] if f not in not_asserted]) for d in diffs
             if "tier" not in d["fields"] and set(d["fields"]) - not_asserted]
    ties = [d for d in diffs if "tie_class" in d["fields"]]
    other_stop = [d for d in other if not d["band"]]
    other_border = [d for d in other if d["band"]]
    print("## %s: %d dumps compared (offline %d, replay %d)" % (name, len(both), len(off), len(rep)))
    print()
    print("| tier | offline | replay |")
    print("|---|---|---|")
    for t in tiers:
        if co[t] or cr[t]:
            print("| %s | %d | %d |" % (t, co[t], cr[t]))
    print()
    print("asserted tier agreement (exact and floor read as one pass class): %d of %d (tier differences: "
          "%d borderline in the band [0.5, 2], %d STOP)"
          % (len(both) - len(tier_diff), len(both), len(tier_border), len(tier_stop)))
    print("exact/floor sub-classification differences (reported, not asserted): %d on predicted dumps, "
          "%d in the band, %d on UNPREDICTED dumps (STOP)" % (len(ef_reported), len(ef_border), len(ef_stop)))
    fcount = collections.Counter(f for d in diffs for f in d["fields"])
    print("dumps with any compared-field difference: %d; by field: %s" % (len(diffs), dict(fcount)))
    print("rho-tied winning-class differences (same tier, rho equal to 1e-2; not asserted): %d" % len(ties))
    print("other non-tier differences: %d in band, %d outside the band" % (len(other_border), len(other_stop)))
    if not quiet:
        for title, lst in (("TIER BORDERLINE", tier_border), ("TIER STOP", tier_stop),
                           ("EXACT/FLOOR in band (borderline)", ef_border),
                           ("EXACT/FLOOR on an UNPREDICTED dump: STOP", ef_stop),
                           ("OTHER-FIELD DIFFERENCE, in band", other_border),
                           ("OTHER-FIELD DIFFERENCE, outside band", other_stop)):
            if not lst:
                continue
            print()
            print(title)
            for d in lst:
                if "o" not in d:
                    print("  %s %s" % (d["file"], d["kind"]))
                    continue
                o, r = d["o"], d["r"]
                print("  %s fields=%s | offline tier=%s win=%s rho_hat=%.4g rho=%.4g rho_loc=%.4g rho_comp=%.4g F/C/U=%s/%s/%s"
                      " | replay tier=%s win=%s rho_hat=%.4g rho=%.4g F/C/U=%s/%s/%s"
                      % (d["file"], ",".join(d["fields"]), o["tier"], o["winning_candidate"], fl(o["rho_hat"]),
                         fl(o["rho"]), fl(o.get("rho_loc", "nan")), fl(o.get("rho_comp", "nan")), o["F"], o["C"], o["U"], r["tier"],
                         r["winning_candidate"], fl(r["rho_hat"]), fl(r["rho"]), r["F"], r["C"], r["U"]))
    # The exact/floor report: every dump whose sub-classification differs, with each side's residual
    # against both allowances; then every dump that is floor on either side.
    def res_str(row):
        g = lambda k: fl(row.get(k, "nan"))
        return ("tier=%s win=%s rho=%.4g rho_loc=%.4g dcol=%s |r|/(c u m)=%.4g |r|/(c u m + 100 u mA)=%.4g"
                % (row["tier"], row["winning_candidate"], g("rho"), g("rho_loc"), row.get("dcol", "?"),
                   g("r_over_exact"), g("r_over_floor")))
    print()
    print("EXACT/FLOOR REPORT (reported, not asserted; predicted set: %s)" % ", ".join(sorted(PREDICTED)))
    for d in ef:
        tag = "predicted" if d["file"] in PREDICTED else "UNPREDICTED -> STOP"
        print("  %s [%s]%s\n      offline: %s\n      replay:  %s"
              % (d["file"], tag, " (in band)" if d["band"] else "", res_str(d["o"]), res_str(d["r"])))
    if not ef:
        print("  (no exact/floor difference)")
    wc = [d for d in diffs if "winning_class" in d.get("fields", [])]
    print("winning-class differences (reported, not asserted): %d" % len(wc))
    for d in wc:
        print("  %s tier %s/%s win %s/%s rho %.4g/%.4g" % (
            d["file"], d["o"]["tier"], d["r"]["tier"], d["o"]["winning_candidate"], d["r"]["winning_candidate"],
            fl(d["o"]["rho"]), fl(d["r"]["rho"])))
    for k in ("rounding_excused", "magnitude_dependent"):
        lst = [d for d in diffs if k in d.get("fields", [])]
        print("%s differences (reported, not asserted; rounding-scale by definition): %d" % (k, len(lst)))
        for d in lst:
            print("  %s tier %s/%s win %s/%s %s %s/%s" % (d["file"], d["o"]["tier"], d["r"]["tier"],
                  d["o"]["winning_candidate"], d["r"]["winning_candidate"], k, d["o"][k], d["r"][k]))
    sr = [d for d in diffs if "snapped_rows" in d.get("fields", [])]
    print("snapped_rows differences (reported, not asserted; rider L4): %d" % len(sr))
    for d in sr:
        print("  %s tier %s/%s win %s/%s snapped %s/%s" % (
            d["file"], d["o"]["tier"], d["r"]["tier"], d["o"]["winning_candidate"], d["r"]["winning_candidate"],
            d["o"].get("nsnap", d["o"].get("snapped_rows")), d["r"]["snapped_rows"]))
    floors = [n for n in both if "floor" in (off[n]["tier"], rep[n]["tier"])]
    print("dumps that are floor on either side: %d" % len(floors))
    for n in floors:
        print("  %s\n      offline: %s\n      replay:  %s" % (n, res_str(off[n]), res_str(rep[n])))
    # Every dump with a deciding quantity in the band, agreeing or not (the "borderline list").
    band_all = []
    for n in both:
        o, r = off[n], rep[n]
        qs = [fl(o["rho_hat"]), fl(r["rho_hat"]), fl(o["rho"]), fl(r["rho"]), fl(o.get("rho_loc", "0")), fl(o.get("rho_comp", "0"))]
        if in_band(*qs):
            band_all.append((n, o, r))
    print("dumps with a deciding quantity in the band [0.5, 2] (borderline list), agreeing or not: %d" % len(band_all))
    for n, o, r in band_all:
        print("  %s tier offline=%s replay=%s | offline rho_hat=%.4g rho=%.4g rho_loc=%.4g rho_comp=%.4g | replay rho_hat=%.4g rho=%.4g%s"
              % (n, o["tier"], r["tier"], fl(o["rho_hat"]), fl(o["rho"]), fl(o.get("rho_loc", "nan")), fl(o.get("rho_comp", "nan")),
                 fl(r["rho_hat"]), fl(r["rho"]), "" if o["tier"] == r["tier"] else "  <-- tiers differ"))
    exit_dis = [d for d in diffs if "exit_data_half_refusal" in d.get("fields", [])]
    print("exit data-half (exit_data_half_refusal, asserted, no band): %d of %d agree, %d DISAGREE"
          % (len(both) - len(exit_dis), len(both), len(exit_dis)))
    for d in exit_dis:
        if "o" in d:
            print("DISAGREE %s offline=%s replay=%s" % (d["file"], d["o"]["exit_data_half_refusal"],
                                                        d["r"]["exit_data_half_refusal"]))
        else:
            print("DISAGREE %s %s" % (d["file"], d["kind"]))
    ok = not tier_stop and not ef_stop and not other_stop and not exit_dis
    print()
    print("L4 %s: %s" % (name, "PASS" if ok else "STOP"))
    toks = [t for t, c in (("STOP", tier_stop or ef_stop or other_stop), ("DISAGREE", exit_dis)) if c]
    print("RESULT rc=%d %s" % (0 if ok else 1, " ".join(toks) if toks else "PASS"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
