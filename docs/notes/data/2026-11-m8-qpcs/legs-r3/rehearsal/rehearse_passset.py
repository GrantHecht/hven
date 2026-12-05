#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""Rehearsal driver for ctest_passset.py (DECLARATION-QPCS-legs-r3 r3-8 cases 29 and 35).

usage: rehearse_passset.py [--keep]

Input: passset/rda-release-names.txt, the committed ctest name list of the RDA' build (one name per line,
tab and the word `skipped` after the name for a test ctest reports skipped). The generator below turns
it into the four ctest-junit-shaped XML files the instrument reads: RDA' = the list; B' = the list minus
the 69 r3-5 names (a stand-in for B' = f02e11035, whose names are RDA' without NEW by construction of
the r3-5 list; the real B' XML is produced by the leg, not here). Each planted defect is applied to the
named file only. Prints the evidence table; exit 0 iff every case matches.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(os.path.dirname(HERE), "ctest_passset.py")
NAMES = os.path.join(HERE, "passset", "rda-release-names.txt")


def load_new():
    src = open(TOOL).read()
    block = src[src.index("NEW_TESTS = ["):src.index("]\n", src.index("NEW_TESTS = ["))]
    return re.findall(r'"([^"]+)"', block)


def read_names():
    out = []
    for ln in open(NAMES):
        ln = ln.rstrip("\n")
        if not ln:
            continue
        p = ln.split("\t")
        out.append((p[0], len(p) > 1 and p[1] == "skipped"))
    return out


def write_xml(path, tests):
    """tests: list of (name, state) with state in passed|failed|skipped|weird."""
    root = ET.Element("testsuite", name="Linux", tests=str(len(tests)))
    for name, state in tests:
        tc = ET.SubElement(root, "testcase", name=name, classname=name.split(".")[0],
                           time="0.01", status="notrun" if state == "skipped" else ("weird" if state == "weird" else "run"))
        if state == "failed":
            ET.SubElement(tc, "failure", message="Failed")
        elif state == "skipped":
            ET.SubElement(tc, "skipped", message="Skipped")
    ET.ElementTree(root).write(path, xml_declaration=True, encoding="UTF-8")


def blob(path):
    return subprocess.run(["git", "hash-object", path], capture_output=True, text=True).stdout.strip()


def tool(args):
    r = subprocess.run([sys.executable, TOOL] + args, capture_output=True, text=True)
    res = [l for l in r.stdout.splitlines() if l.startswith("RESULT ")]
    toks = set(res[-1].split()[2:]) if res else {"<no RESULT line>"}
    return r.returncode, toks


def main():
    keep = "--keep" in sys.argv
    new = load_new()
    assert len(new) == 69
    names = read_names()
    newset = set(new)
    have = {n for n, _ in names}
    if not newset <= have:
        print("INPUT ERROR: the names file lacks %d of the 69 r3-5 names: %s" % (len(newset - have), sorted(newset - have)[:5]))
        return 2
    rda = [(n, "skipped" if s else "passed") for n, s in names]
    bprime = [(n, st) for n, st in rda if n not in newset]
    base_names = [n for n, _ in bprime]
    tmp = tempfile.mkdtemp(prefix="passset-rehearsal-")

    def build(tag, rda_rel=None, rda_dbg=None, b_rel=None, b_dbg=None, drop_rda_dbg=False, dup=None):
        d = os.path.join(tmp, tag)
        os.makedirs(d)
        files = {"b-release": b_rel or bprime, "rda-release": rda_rel or rda,
                 "b-debug": b_dbg or bprime, "rda-debug": rda_dbg or rda}
        args = []
        for k, v in files.items():
            if k == "rda-debug" and drop_rda_dbg:
                args += ["--" + k, os.path.join(d, k + ".xml")]  # never written
                continue
            write_xml(os.path.join(d, k + ".xml"), v)
            args += ["--" + k, os.path.join(d, k + ".xml")]
        return args

    def mark(lst, name, state):
        return [(n, state if n == name else s) for n, s in lst]

    plain = [n for n, st in bprime if st == "passed"]
    first, second = plain[0], plain[1]
    cases = []
    cases.append(("29-control", "none (RDA' = B' union NEW, all passed)", build("ctrl"), 0, {"PASS"}))
    cases.append(("29a", "RDA' Release: %s failed, %s removed" % (first, second),
                  build("a", rda_rel=[(n, s) for n, s in mark(rda, first, "failed") if n != second]), 1,
                  {"FAILED", "MISSING"}))
    cases.append(("29b", "RDA' Release adds StationarityWitness.FX7_Extra",
                  build("b", rda_rel=rda + [("StationarityWitness.FX7_Extra", "passed")]), 1, {"UNDECLARED"}))
    cases.append(("29c", "RDA' Release lacks %s (ABSENT)" % new[0],
                  build("c", rda_rel=[(n, s) for n, s in rda if n != new[0]]), 1, {"ABSENT"}))
    cases.append(("29d", "RDA' Release: %s skipped" % new[1], build("d", rda_rel=mark(rda, new[1], "skipped")), 1,
                  {"SKIP-MISMATCH"}))
    cases.append(("29e", "B' Release carries %s (COLLIDING)" % new[2], build("e", b_rel=bprime + [(new[2], "passed")]), 1,
                  {"COLLIDING"}))
    cases.append(("29f", "RDA' Debug XML missing", build("f", drop_rda_dbg=True), 2, {"XML"}))
    cases.append(("29g", "RDA' Release: duplicate test name %s" % first, build("g", rda_rel=rda + [(first, "passed")]), 2, {"XML"}))
    cases.append(("29h", "RDA' Release: %s with status 'weird'" % first, build("h", rda_rel=mark(rda, first, "weird")), 2,
                  {"XML"}))
    # reading 18: value-parametrized names whose printed parameter is gtest's raw byte dump
    dumped = [n for n, st in bprime if "-byte object <" in n and st == "passed"]
    assert len(dumped) > 10, "the names file carries no byte-dump names"
    d0 = dumped[0]
    d0canon = re.sub(r"(\d+)-byte object <[0-9A-Fa-f -]*>", r"\1-byte object <*>", d0)
    group = [n for n in dumped if re.sub(r"(\d+)-byte object <[0-9A-Fa-f -]*>", r"\1-byte object <*>", n) == d0canon]
    swap = str.maketrans("01", "10")

    def respell(n):  # a bijective respelling of the dump bytes: what a different address would do
        return re.sub(r"<[0-9A-Fa-f -]*>", lambda m: m.group(0).translate(swap), n) if "-byte object <" in n else n

    cases.append(("R18a", "dump bytes respelled in RDA' Release+Debug (%d dumped names), %s" % (
        sum(1 for n, _ in rda if "-byte object <" in n), "addresses differ only"),
        build("r18a", rda_rel=[(respell(n), s) for n, s in rda], rda_dbg=[(respell(n), s) for n, s in rda]), 0, {"PASS"}))
    cases.append(("R18b", "one of %d instances of canonical %s dropped from RDA' Release (count %d vs %d)" % (
        len(group), d0canon, len(group), len(group) - 1),
        build("r18b", rda_rel=[(n, s) for n, s in rda if n != d0]), 1, {"MISSING"}))
    cases.append(("R18b2", "an extra instance of canonical %s in RDA' Release (count %d vs %d)" % (
        d0canon, len(group), len(group) + 1),
        build("r18b2", rda_rel=rda + [(respell(d0).replace("<", "<AB-", 1), "passed")]), 1, {"UNDECLARED"}))
    cases.append(("R18c", "one dumped instance (%s) failed in RDA' Release" % d0canon,
                  build("r18c", rda_rel=mark(rda, d0, "failed")), 1, {"FAILED"}))
    cases.append(("R18d", "one dumped instance skipped in RDA' Release only",
                  build("r18d", rda_rel=mark(rda, d0, "skipped")), 1, {"SKIP-MISMATCH"}))
    print("passset rehearsal: tool blob %s; input %s (%d names, %d in B')" % (blob(TOOL), os.path.relpath(NAMES, HERE),
                                                                              len(names), len(bprime)))
    print("| case | planted defect | expected | observed | match |")
    print("|---|---|---|---|---|")
    bad = 0
    for cid, desc, args, erc, etok in cases:
        rc, toks = tool(args)
        ok = rc == erc and toks == etok
        bad += not ok
        print("| %s | %s | rc %d %s | rc %d %s | %s |" % (cid, desc, erc, " ".join(sorted(etok)), rc, " ".join(sorted(toks)),
                                                      "PASS" if ok else "**FAIL**"))
    # case 35: R-SELF
    top = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
    rel = os.path.relpath(TOOL, top)
    ctrl_args = build("self")
    for label, sha, erc, etok in (("altered blob", "0" * 40, 2, {"R-SELF"}), ("correct blob", blob(TOOL), 0, {"PASS"})):
        ip = os.path.join(tmp, "INSTRUMENTS-%s.txt" % label.replace(" ", "-"))
        open(ip, "w").write("L0 %s %s legs-r3/rehearsal-L0.txt 0000000\n" % (rel, sha))
        rc, toks = tool(ctrl_args + ["--instruments", ip])
        ok = rc == erc and toks == etok
        bad += not ok
        print("| 35 (%s) | INSTRUMENTS.txt line | rc %d %s | rc %d %s | %s |" % (
            label, erc, " ".join(sorted(etok)), rc, " ".join(sorted(toks)), "PASS" if ok else "**FAIL**"))
    if not keep:
        shutil.rmtree(tmp, ignore_errors=True)
    print("passset rehearsal: %s" % ("ALL PASS" if not bad else "%d FAILING" % bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
