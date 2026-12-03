# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""hvcheck self-tests. Run: python3 -m unittest discover tools/hvcheck/tests  (or python3 -m pytest).

Case numbers refer to DECLARATION-QPD D-13 (rehearsal cases 16, 25, 26, 28, 41). Fixtures are synthetic and
built in temp dirs; nothing here builds hven or runs ctest.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL_DIR = os.path.dirname(HERE)
TOOL = os.path.join(TOOL_DIR, "hvcheck.py")
TABLES = os.path.join(TOOL_DIR, "tables")
REPO = os.path.abspath(os.path.join(TOOL_DIR, "..", ".."))
# QPD's shims live with the round (branch qpd-decl, stage 2); point QPD_LEGS at that legs/ directory to test them here
LEGS = os.environ.get("QPD_LEGS") or os.path.join(REPO, "docs", "notes", "data", "2026-11-m8-qpd", "legs")
sys.path.insert(0, TOOL_DIR)
import hvcheck  # noqa: E402

SCHEMA_KEYS = ["format", "check", "rc", "tokens", "counts", "table", "inputs", "tool", "hven_sha", "lines", "utc"]


def tload(path):
    with open(path, "rb") as f:
        return tomllib.load(f)


def jload(path):
    with open(path) as f:
        return json.load(f)


def slurp(path):
    with open(path) as f:
        return f.read()


def run(*args, cwd=None):
    r = subprocess.run([sys.executable, TOOL] + [str(a) for a in args], capture_output=True, text=True, cwd=cwd)
    return r.returncode, r.stdout


class Tmp(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="hvcheck-test-")
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)

    def p(self, *parts):
        path = os.path.join(self.tmp, *parts)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        return path

    def write(self, rel, text, mode="w"):
        path = self.p(rel)
        with open(path, mode) as f:
            f.write(text)
        return path

    def toml(self, rel, text):
        return self.write(rel, text)

    def judge(self, cmd, *args):
        out = self.p("result.json")
        rc, stdout = run(cmd, *args, "--out", out)
        res = jload(out)
        self.assertEqual(res["rc"], rc)
        self.assertEqual(list(res), SCHEMA_KEYS)
        return rc, res, stdout


# ---------------------------------------------------------------------------------------------
# pass-set
# ---------------------------------------------------------------------------------------------
def junit(cases):
    rows = []
    for name, st in cases.items():
        if st == "passed":
            rows.append('<testcase name="%s" status="run" classname="x" time="0.1"/>' % name)
        elif st == "failed":
            rows.append('<testcase name="%s" status="run"><failure message="boom"/></testcase>' % name)
        elif st == "error":
            rows.append('<testcase name="%s" status="run"><error message="boom"/></testcase>' % name)
        elif st == "skipped":
            rows.append('<testcase name="%s" status="notrun"><skipped message="Skipped"/></testcase>' % name)
        elif st == "disabled":
            rows.append('<testcase name="%s" status="disabled"/>' % name)
        else:
            rows.append('<testcase name="%s" status="%s"/>' % (name, st))
    return '<?xml version="1.0"?><testsuite name="x" tests="%d">%s</testsuite>' % (len(cases), "".join(rows))


REQ_TABLE = 'required = ["A.one", "A.two", "G.*"]\n'
BASE = {"A.one": "passed", "A.two": "passed", "G.x": "passed", "G.y": "passed", "Other.z": "passed"}


class PassSet(Tmp):
    def go(self, cases, table=REQ_TABLE, extra=()):
        t = self.toml("t.toml", table)
        x = self.write("a.xml", junit(cases))
        return self.judge("pass-set", "--table", t, "--xml", x, *extra)

    def test_positive_control_rc0_and_counts(self):  # case 16 positive control
        rc, res, _ = self.go(BASE)
        self.assertEqual(rc, 0)
        self.assertEqual(res["tokens"], [])
        self.assertEqual(res["counts"], {"tests_total": 5, "required": 4, "required_passed": 4, "failed": 0})
        self.assertEqual(res["check"], "pass-set")
        self.assertEqual(res["format"], "hvcheck-result/1")
        self.assertEqual(res["table"]["sha256"], hvcheck.sha256_file(os.path.join(self.tmp, "t.toml")))
        self.assertTrue(os.path.isabs(res["table"]["path"]))
        self.assertEqual([i["path"] for i in res["inputs"]].count(os.path.join(self.tmp, "a.xml")), 1)
        (rel, blob), = res["tool"]["files"].items()
        self.assertEqual(rel, "tools/hvcheck/hvcheck.py")
        self.assertEqual(blob, hvcheck.git_blob_sha(TOOL))
        self.assertRegex(res["utc"], r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$")

    def test_planted_failed_rc1(self):  # case 26
        rc, res, out = self.go(dict(BASE, **{"Other.z": "failed"}))
        self.assertEqual(rc, 1)
        self.assertEqual(res["tokens"], ["FAILED"])
        self.assertEqual(res["counts"]["failed"], 1)
        self.assertIn("FAILED a.xml: Other.z", out)

    def test_error_child_is_failed(self):
        rc, res, _ = self.go(dict(BASE, **{"A.one": "error"}))
        self.assertEqual((rc, res["tokens"]), (1, ["FAILED"]))
        self.assertEqual(res["counts"]["required_passed"], 3)

    def test_required_absent_rc1(self):  # case 26
        cases = {k: v for k, v in BASE.items() if k != "A.two"}
        rc, res, out = self.go(cases)
        self.assertEqual((rc, res["tokens"]), (1, ["REQUIRED-ABSENT"]))
        self.assertIn("REQUIRED-ABSENT a.xml: A.two", out)

    def test_required_skipped_rc1(self):  # case 26
        for st in ("skipped", "disabled"):
            rc, res, _ = self.go(dict(BASE, **{"A.two": st}))
            self.assertEqual((rc, res["tokens"]), (1, ["REQUIRED-SKIPPED"]), st)

    def test_nonrequired_skipped_is_fine(self):
        rc, _, _ = self.go(dict(BASE, **{"Other.z": "skipped"}))
        self.assertEqual(rc, 0)

    def test_xml_missing_rc2(self):  # case 26
        t = self.toml("t.toml", REQ_TABLE)
        rc, res, _ = self.judge("pass-set", "--table", t, "--xml", self.p("nope.xml"))
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))

    def test_xml_unparseable_duplicate_unknown_status_rc2(self):
        t = self.toml("t.toml", REQ_TABLE)
        bad = self.write("bad.xml", "<testsuite><testcase")
        rc, res, _ = self.judge("pass-set", "--table", t, "--xml", bad)
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        dup = self.write("dup.xml", '<testsuite><testcase name="A.one" status="run"/>'
                                    '<testcase name="A.one" status="run"/></testsuite>')
        rc, res, out = self.judge("pass-set", "--table", t, "--xml", dup)
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        self.assertIn("duplicate test name A.one", out)
        rc, res, out = self.go(dict(BASE, **{"A.one": "weird"}))
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        self.assertIn("unknown status", out)

    def test_empty_required_is_nonvac_rc3(self):  # empty-input non-vacuity
        rc, res, _ = self.go(BASE, table="required = []\n")
        self.assertEqual((rc, res["tokens"]), (3, ["NONVAC"]))
        self.assertEqual(res["counts"]["required"], 0)

    def test_glob_matching_nothing_is_absent(self):
        rc, res, out = self.go(BASE, table='required = ["A.one", "Nope.*"]\n')
        self.assertEqual((rc, res["tokens"]), (1, ["REQUIRED-ABSENT"]))
        self.assertIn("Nope.*", out)

    def test_expand_writes_explicit_list_that_judges_the_same(self):
        t = self.toml("t.toml", REQ_TABLE)
        x = self.write("a.xml", junit(BASE))
        outt = self.p("expanded.toml")
        rc, out = run("pass-set", "--table", t, "--xml", x, "--expand", outt)
        self.assertEqual(rc, 0, out)
        d = tload(outt)
        self.assertEqual(d["required"], ["A.one", "A.two", "G.x", "G.y"])
        rc, res, _ = self.judge("pass-set", "--table", outt, "--xml", x)
        self.assertEqual((rc, res["counts"]["required"]), (0, 4))
        # an expanded list is stricter than the glob: a later run missing G.y is ABSENT
        x2 = self.write("b.xml", junit({k: v for k, v in BASE.items() if k != "G.y"}))
        rc, res, _ = self.judge("pass-set", "--table", outt, "--xml", x2)
        self.assertEqual((rc, res["tokens"]), (1, ["REQUIRED-ABSENT"]))

    def test_expand_with_unmatched_glob_refuses_and_writes_nothing(self):
        t = self.toml("t.toml", 'required = ["Nope.*"]\n')
        x = self.write("a.xml", junit(BASE))
        outt = self.p("expanded.toml")
        rc, _ = run("pass-set", "--table", t, "--xml", x, "--expand", outt)
        self.assertEqual(rc, 1)
        self.assertFalse(os.path.exists(outt))

    def test_two_xmls_each_must_hold_the_names(self):
        t = self.toml("t.toml", 'required = ["A.one"]\n')
        r = self.write("rel/a.xml", junit({"A.one": "passed"}))
        d = self.write("dbg/a.xml", junit({"A.one": "failed"}))
        rc, res, out = self.judge("pass-set", "--table", t, "--xml", r, "--xml", d)
        self.assertEqual((rc, res["tokens"]), (1, ["FAILED"]))
        self.assertEqual(res["counts"]["required_passed"], 0)
        self.assertEqual(res["counts"]["tests_total"], 2)
        # same name in two XMLs is not a duplicate
        d2 = self.write("dbg/a.xml", junit({"A.one": "passed"}))
        rc, res, _ = self.judge("pass-set", "--table", t, r, d2)
        self.assertEqual(rc, 0)

    def test_precedence_input_over_findings(self):
        t = self.toml("t.toml", REQ_TABLE)
        good = self.write("g.xml", junit(dict(BASE, **{"A.one": "failed"})))
        rc, res, _ = self.judge("pass-set", "--table", t, "--xml", good, "--xml", self.p("missing.xml"))
        self.assertEqual(rc, 2)

    def test_qpd_table_shape(self):
        d = tload(os.path.join(TABLES, "qpd-passset.toml"))
        for n in ("RatioBand.UnchangedPickIdentical", "ExchangeBand.NondegenerateNeutral",
                  "RepairOrder.NoNoiseIsNeutral", "DropBand.EqualNormsAreNeutral",
                  "QpdWalkSeam.FlagOffWhenOptionOff", "ClosingFloor.*", "QpdWalkSeam.ZeroMotionCap*",
                  "QpdWalkSeam.R1RepairLoopCharacterization", "QpdWalkSeam.KnownGapFreeBoundRepick77529",
                  "QpPolishFace.*"):
            self.assertIn(n, d["required"])
        self.assertEqual(len(d["required"]), 10)

    def test_qpd_table_against_synthetic_xml(self):
        names = ["RatioBand.UnchangedPickIdentical", "ExchangeBand.NondegenerateNeutral",
                 "RepairOrder.NoNoiseIsNeutral", "DropBand.EqualNormsAreNeutral",
                 "QpdWalkSeam.FlagOffWhenOptionOff", "ClosingFloor.A", "ClosingFloor.B",
                 "QpdWalkSeam.ZeroMotionCapEndsTheSolve", "QpdWalkSeam.R1RepairLoopCharacterization",
                 "QpdWalkSeam.KnownGapFreeBoundRepick77529", "QpPolishFace.P", "Misc.m"]
        x = self.write("a.xml", junit({n: "passed" for n in names}))
        rc, res, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpd-passset.toml"), "--xml", x)
        self.assertEqual((rc, res["counts"]["required"]), (0, 11))
        x = self.write("b.xml", junit({n: "passed" for n in names if n != "QpPolishFace.P"}))
        rc, res, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpd-passset.toml"), "--xml", x)
        self.assertEqual((rc, res["tokens"]), (1, ["REQUIRED-ABSENT"]))


# ---------------------------------------------------------------------------------------------
# pass-set equivalence with the QPC-S legacy script (run from its git blob)
# ---------------------------------------------------------------------------------------------
LEGACY_REV = "63b840325:docs/notes/data/2026-11-m8-qpcs/legs-r3/ctest_passset.py"


class PassSetLegacyEquivalence(Tmp):
    def setUp(self):
        super().setUp()
        r = subprocess.run(["git", "-C", REPO, "show", LEGACY_REV], capture_output=True)
        if r.returncode != 0:
            self.skipTest("git object 63b840325 (qpcs-m8) not available in this clone")
        self.legacy = self.write("legacy/ctest_passset.py", r.stdout.decode(), "w")
        self.new = tload(os.path.join(TABLES, "qpcs-passset.toml"))["required"]
        self.assertEqual(len(self.new), 69)

    def both(self, rda, base=None):
        base = base or {"Old.a": "passed", "Old.b": "passed"}
        paths = {}
        for tag, cases in (("b", base), ("r", rda)):
            for bt in ("rel", "dbg"):
                paths["%s-%s" % (tag, bt)] = self.write("%s-%s.xml" % (tag, bt), junit(cases))
        leg = subprocess.run([sys.executable, self.legacy, "--b-release", paths["b-rel"], "--rda-release", paths["r-rel"],
                              "--b-debug", paths["b-dbg"], "--rda-debug", paths["r-dbg"]], capture_output=True, text=True)
        rc, res, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpcs-passset.toml"),
                                "--xml", paths["r-rel"], "--xml", paths["r-dbg"])
        return leg, rc, res

    def rda(self, **chg):
        d = {"Old.a": "passed", "Old.b": "passed"}
        d.update({n: "passed" for n in self.new})
        for k, v in chg.items():
            d[k.replace("__", ".")] = v
        return d

    def test_clean_agrees(self):
        leg, rc, res = self.both(self.rda())
        self.assertEqual((leg.returncode, rc), (0, 0), leg.stdout)

    def test_failed_agrees(self):
        d = self.rda()
        d[self.new[3]] = "failed"
        leg, rc, res = self.both(d)
        self.assertEqual((leg.returncode, rc), (1, 1))
        self.assertIn("FAILED", leg.stdout)
        self.assertEqual(res["tokens"], ["FAILED"])

    def test_absent_agrees(self):
        d = self.rda()
        del d[self.new[0]]
        leg, rc, res = self.both(d)
        self.assertEqual((leg.returncode, rc), (1, 1))
        self.assertIn("ABSENT", leg.stdout)
        self.assertEqual(res["tokens"], ["REQUIRED-ABSENT"])

    def test_new_test_skipped_agrees(self):
        d = self.rda()
        d[self.new[5]] = "skipped"
        leg, rc, res = self.both(d)
        self.assertEqual((leg.returncode, rc), (1, 1))
        self.assertIn("SKIP-MISMATCH", leg.stdout)
        self.assertEqual(res["tokens"], ["REQUIRED-SKIPPED"])

    def test_xml_missing_agrees(self):
        leg = subprocess.run([sys.executable, self.legacy, "--b-release", self.p("n1"), "--rda-release", self.p("n2"),
                              "--b-debug", self.p("n3"), "--rda-debug", self.p("n4")], capture_output=True, text=True)
        rc, res, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpcs-passset.toml"), "--xml", self.p("n2"))
        self.assertEqual((leg.returncode, rc), (2, 2))

    def test_duplicate_and_unknown_status_agree(self):
        dup = self.write("dup.xml", '<testsuite><testcase name="X.a" status="run"/><testcase name="X.a" status="run"/></testsuite>')
        ok = self.write("ok.xml", junit(self.rda()))
        leg = subprocess.run([sys.executable, self.legacy, "--b-release", ok, "--rda-release", dup,
                              "--b-debug", ok, "--rda-debug", ok], capture_output=True, text=True)
        rc, _, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpcs-passset.toml"), "--xml", dup)
        self.assertEqual((leg.returncode, rc), (2, 2))
        weird = self.write("w.xml", junit(self.rda(Old__a="weird")))
        leg = subprocess.run([sys.executable, self.legacy, "--b-release", ok, "--rda-release", weird,
                              "--b-debug", ok, "--rda-debug", ok], capture_output=True, text=True)
        rc, _, _ = self.judge("pass-set", "--table", os.path.join(TABLES, "qpcs-passset.toml"), "--xml", weird)
        self.assertEqual((leg.returncode, rc), (2, 2))


# ---------------------------------------------------------------------------------------------
# mutations
# ---------------------------------------------------------------------------------------------
def qpd_output(table, override=None, baseline="ok", restored="True", drop=(), extra=()):
    """The text qpd_mutations.py writes, built with the runner's own row expression."""
    override = override or {}
    out = ["# QPD mutation run 2026-12-02 00:00:00 root=/x", "# commit " + "0" * 40]
    if baseline == "ok":
        out.append("baseline: all 12 named killers run and pass clean")
    elif baseline == "abort":
        out.append("BASELINE ABORT: named killer RatioBand.X (ord) fails or runs zero tests on the unmutated tree")
    elif baseline == "build":
        out.append("BASELINE BUILD FAILED")
    rows = []
    for mid, spec in table["mutants"].items():
        if mid in drop:
            continue
        names = ":".join(spec["killers"])
        what = "mutation |a||p| and a (paren) text, M-ID " + mid
        status, failing = override.get(mid, ("KILLED", spec["killers"][:1] and [spec["killers"][0]] or []))
        rows.append((mid, what, names, status, ",".join(failing)))
    rows += list(extra)
    out.append("\n| id | mutation | killer(s) | result | failing killer(s) |\n|---|---|---|---|---|")
    for row in rows:
        out.append("| " + " | ".join(row) + " |")
    if restored is not None:
        out.append("\nrestored tree rebuilt and killers pass clean: %s" % restored)
    return "\n".join(out) + "\n"


class MutationsQpd(Tmp):
    def setUp(self):
        super().setUp()
        self.table_path = os.path.join(TABLES, "qpd-mutations.toml")
        self.table = tload(self.table_path)

    def go(self, **kw):
        o = self.write("out.txt", qpd_output(self.table, **kw))
        return self.judge("mutations", "--table", self.table_path, "--output", o)

    def test_table_has_61_mutants_and_one_equivalent(self):
        self.assertEqual(len(self.table["mutants"]), 61)
        self.assertEqual(self.table["expected_count"], 61)
        self.assertEqual(list(self.table["equivalent"]), ["A0-readd"])
        self.assertEqual(self.table["mutants"]["M1b-1"]["killers"],
                         ["DropBand.AngleNearTie", "DropBand.EngineRepicksOnNearEqualAngles"])
        self.assertEqual(self.table["mutants"]["M1a-17"]["killers"], ["QpdWalkSeam.ClosingFlagLifetime"])

    def test_positive_control_rc0(self):  # case 16 / 25 clean
        rc, res, out = self.go()
        self.assertEqual(rc, 0, out)
        self.assertEqual(res["counts"], {"mutants": 61, "killed": 61, "equivalent": 1, "survivors": 0})
        self.assertEqual(res["tokens"], [])
        self.assertTrue(any(l.startswith("EQUIVALENT A0-readd") for l in res["lines"]))

    def test_invalid_anchor_rc2(self):  # case 25
        rc, res, _ = self.go(override={"M1d-1": ("BAD-SPEC (old text occurs 0x)", [])})
        self.assertEqual(rc, 2)
        self.assertIn("INVALID", res["tokens"])

    def test_build_fail_is_invalid_rc2(self):
        rc, res, _ = self.go(override={"M1d-1": ("BUILD-FAIL", [])})
        self.assertEqual((rc, "INVALID" in res["tokens"]), (2, True))

    def test_survivor_rc1(self):  # case 25
        rc, res, out = self.go(override={"M1d-2": ("SURVIVED", [])})
        self.assertEqual(rc, 1, out)
        self.assertEqual(res["tokens"], ["SURVIVOR"])
        self.assertEqual((res["counts"]["killed"], res["counts"]["survivors"]), (60, 1))

    def test_killed_only_by_unnamed_is_survivor_rc1(self):
        rc, res, out = self.go(override={"M1d-2": ("KILLED", ["Some.OtherTest"])})
        self.assertEqual(rc, 1)
        self.assertIn("SURVIVOR M1d-2: killed only by unnamed", out)

    def test_no_test_ran_is_not_a_kill(self):
        rc, res, _ = self.go(override={"M1d-2": ("KILLED", ["RepairOrder.RelativeScale(NO TEST RAN)"])})
        self.assertEqual((rc, "SURVIVOR" in res["tokens"]), (1, True))

    def test_crashed_named_killer_is_a_kill(self):
        rc, _, _ = self.go(override={"M1d-2": ("KILLED", ["RepairOrder.RelativeScale(CRASHED)"])})
        self.assertEqual(rc, 0)

    def test_second_named_killer_suffices(self):
        rc, _, _ = self.go(override={"M1b-1": ("KILLED", ["DropBand.EngineRepicksOnNearEqualAngles"])})
        self.assertEqual(rc, 0)

    def test_baseline_abort_rc2(self):  # case 25
        for b in ("abort", "build"):
            rc, res, _ = self.go(baseline=b, restored=None, override={k: ("SURVIVED", []) for k in []})
            self.assertEqual(rc, 2)
            self.assertIn("BASELINE", res["tokens"])

    def test_count_mismatch_rc2(self):
        rc, res, _ = self.go(drop=("M1d-1",))
        self.assertEqual((rc, "COUNT" in res["tokens"]), (2, True))
        rc, res, out = self.go(extra=[("M-NEW", "w", "K.x", "KILLED", "K.x")])
        self.assertEqual((rc, "COUNT" in res["tokens"]), (2, True))
        self.assertIn("M-NEW is not in the table", out)

    def test_restored_tree_dirty_rc1_missing_rc2(self):
        rc, res, _ = self.go(restored="False")
        self.assertEqual((rc, "RESTORE-DIRTY" in res["tokens"]), (1, True))
        rc, res, _ = self.go(restored=None)
        self.assertEqual(rc, 2)

    def test_table_drift_rc2(self):
        rc, res, _ = self.go(extra=[])
        o = self.write("o.txt", qpd_output(self.table).replace("RepairOrder.NoiseSnap", "RepairOrder.Renamed", 1))
        rc, res, _ = self.judge("mutations", "--table", self.table_path, "--output", o)
        self.assertEqual((rc, "TABLE-DRIFT" in res["tokens"]), (2, True))

    def test_garbage_and_missing_output_rc2(self):
        o = self.write("g.txt", "hello\nworld\n")
        rc, res, _ = self.judge("mutations", "--table", self.table_path, "--output", o)
        self.assertEqual(rc, 2)
        rc, res, _ = self.judge("mutations", "--table", self.table_path, "--output", self.p("none.txt"))
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        o = self.write("h.txt", qpd_output(self.table) + "| M1d-1 | broken row\n")
        rc, res, _ = self.judge("mutations", "--table", self.table_path, "--output", o)
        self.assertEqual(rc, 2)

    def test_equivalent_present_in_output_is_never_a_survivor(self):
        t = self.toml("t.toml", 'format = "qpd-md"\nexpected_count = 2\n[equivalent]\nEQ = "by construction"\n'
                                '[mutants.A]\nkillers = ["K.a"]\n[mutants.EQ]\nkillers = ["K.eq"]\n')
        tbl = tload(t)
        o = self.write("o.txt", qpd_output(tbl, override={"EQ": ("SURVIVED", [])}))
        rc, res, _ = self.judge("mutations", "--table", t, "--output", o)
        self.assertEqual((rc, res["counts"]["survivors"], res["counts"]["equivalent"]), (0, 0, 1))

    def test_zero_expected_is_nonvac_rc3(self):
        t = self.toml("t.toml", 'format = "qpd-md"\nexpected_count = 0\n[mutants]\n')
        o = self.write("o.txt", qpd_output({"mutants": {}}))
        rc, res, _ = self.judge("mutations", "--table", t, "--output", o)
        self.assertEqual((rc, res["tokens"]), (3, ["NONVAC"]))


def qpcs_output(table, failed=None, status=None, baseline=True, extra=(), invalid=(), result=None):
    """The lines run_mutations.py prints, with its own status rules."""
    out = ["R-SELF UNPINNED", "STAMP toolchain=python3 host=h utc=x qpcs-m8=y"]
    if baseline:
        out.append("baseline: hven_qp_tests passes all 3 named killers")
    failed = failed or {}
    n_surv = n_par = 0
    inval = []
    for mid, spec in table["mutants"].items():
        want = spec["killers"]
        if mid in invalid:
            out.append("INVALID %s: anchor occurs 0 times (want 1) in x.cpp: 'foo'" % mid)
            inval.append(mid)
            continue
        f = failed.get(mid, want)
        killed = [k for k in want if k in f]
        if spec["parity"]:
            st = "KILLED" if len(killed) == len(want) else ("PARITY" if killed else "SURVIVED")
        else:
            st = "KILLED" if killed else "SURVIVED"
        st = (status or {}).get(mid, st)
        n_surv += st == "SURVIVED"
        n_par += st == "PARITY"
        out.append("%s %s killers=%s killed_by=%s failed=%s  # desc" % (st, mid, want, killed, sorted(f)))
    out += list(extra)
    out.append("summary: n")
    if result is None:
        if inval:
            result = "RESULT rc=2 INVALID %s" % " ".join(inval)
        elif n_surv or n_par:
            result = "RESULT rc=1 SURVIVED"
        else:
            result = "RESULT rc=0 PASS"
    out.append(result)
    return "\n".join(out) + "\n"


class MutationsQpcs(Tmp):
    def setUp(self):
        super().setUp()
        self.tp = os.path.join(TABLES, "qpcs-witness-mutations.toml")
        self.table = tload(self.tp)

    def go(self, **kw):
        o = self.write("o.txt", qpcs_output(self.table, **kw))
        rc, res, out = self.judge("mutations", "--table", self.tp, "--output", o)
        return rc, res, o

    def runner_rc(self, o):
        for ln in slurp(o).splitlines():
            if ln.startswith("RESULT rc="):
                return int(ln.split("=")[1].split()[0])

    def test_table_has_52_with_parity(self):
        self.assertEqual(len(self.table["mutants"]), 52)
        self.assertEqual(sum(1 for m in self.table["mutants"].values() if m["parity"]), 10)

    def test_agrees_with_runner_verdict_clean(self):
        rc, res, o = self.go()
        self.assertEqual((rc, self.runner_rc(o)), (0, 0))
        self.assertEqual(res["counts"]["mutants"], 52)

    def test_agrees_with_runner_verdict_survivor(self):
        rc, res, o = self.go(failed={"M1": []})
        self.assertEqual((rc, self.runner_rc(o)), (1, 1))
        self.assertEqual(res["tokens"], ["SURVIVOR"])

    def test_parity_broken_agrees(self):
        ks = self.table["mutants"]["ME2"]["killers"]
        rc, res, o = self.go(failed={"ME2": ks[:2]})
        self.assertEqual((rc, self.runner_rc(o)), (1, 1))
        self.assertEqual(res["tokens"], ["PARITY"])
        # a non-parity mutant needs only one of its killers: unchanged
        rc, _, _ = self.go(failed={"M1": self.table["mutants"]["M1"]["killers"]})
        self.assertEqual(rc, 0)

    def test_invalid_and_baseline_agree(self):
        rc, res, o = self.go(invalid=("M1",))
        self.assertEqual((rc, self.runner_rc(o)), (2, 2))
        self.assertIn("INVALID", res["tokens"])
        rc, res, o = self.go(baseline=False, extra=["BASELINE FAILED on the unmutated hven_qp_tests: named killers x"],
                             result="RESULT rc=2 BASELINE")
        self.assertEqual(rc, 2)
        self.assertIn("BASELINE", res["tokens"])

    def test_runner_says_survived_but_failed_list_claims_kill_is_still_a_finding(self):
        rc, res, _ = self.go(status={"M1": "SURVIVED"}, result="RESULT rc=1 SURVIVED")
        self.assertEqual((rc, res["tokens"]), (1, ["SURVIVOR"]))

    def test_anchors_only_output_is_a_count_refusal(self):
        o = self.write("a.txt", "all anchors occur exactly once (52 mutants)\nRESULT rc=0 ANCHORS\n")
        rc, res, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual(rc, 2)

    def test_missing_result_line_rc2(self):
        o = self.write("a.txt", "\n".join(qpcs_output(self.table).splitlines()[:-1]) + "\n")
        rc, res, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual(rc, 2)


class MutationsL4(Tmp):
    def setUp(self):
        super().setUp()
        self.tp = os.path.join(TABLES, "qpcs-l4-mutations.toml")
        self.ids = list(tload(self.tp)["mutants"])

    def out(self, st=None, baseline=True, summary=True):
        st = st or {}
        o = []
        if baseline:
            o.append("baseline (unmutated replay vs offline): 10 dumps, 0 tier mismatches")
        for i in self.ids:
            o.append("%-20s %-8s tier-mismatches vs offline: 1 (baseline 0)  # d" % (i, st.get(i, "KILLED")))
            o.append("    fields moved vs baseline replay: {}")
        o.append("DIAG D1_strict_fp         tier-mismatches vs offline: 0 (baseline 0); dumps changed vs baseline replay: 0  # d")
        if summary:
            o.append("summary: 5 mutants")
        return "\n".join(o) + "\n"

    def test_l4_verdicts(self):
        o = self.write("o.txt", self.out())
        rc, res, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual((rc, res["counts"]["mutants"], res["counts"]["killed"]), (0, 5, 5))
        o = self.write("o.txt", self.out({"C2_null_removed": "SURVIVED"}))
        rc, res, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual((rc, res["tokens"]), (1, ["SURVIVOR"]))
        o = self.write("o.txt", self.out({"C2_null_removed": "INVALID"}))
        rc, res, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual(rc, 2)
        o = self.write("o.txt", self.out(summary=False))
        rc, _, _ = self.judge("mutations", "--table", self.tp, "--output", o)
        self.assertEqual(rc, 2)


# ---------------------------------------------------------------------------------------------
# object-identity
# ---------------------------------------------------------------------------------------------
HAVE_AR = shutil.which("ar") is not None
HAVE_NM = shutil.which("nm") is not None
CC = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")

OI_TABLE = """
objects = ["build/walk_engine.o"]
[prefix_map]
require = true
compile_commands = "build/compile_commands.json"
[[archive]]
path = "build/libhven.a"
[install]
dir = "install"
[[executable]]
name = "lane"
objects = ["build/lane/main.o"]
object_globs = ["build/lane/extra*.o"]
link_file = "build/lane/link.txt"
"""

# OI_TABLE plus the SENS-Q grid as its own executable (D-2.5's target table names it; case 41 (l)).
OI_TABLE_GRID = OI_TABLE + """
[[executable]]
name = "sensq_grid"
objects = ["build/grid/qp_dump_grid.o"]
"""


def make_tree(root, *, member_b=b"bbbb", extra_member=None, flag=True, header="// hven public header\n",
              extra_header=None, ext_lib=b"EXTLIB", link_extra="", lane_obj=b"MAIN", walk_obj=b"WALK",
              grid_obj=b"GRID", tests_src=b"// a unit test\n",
              order=("a_very_long_member_name_one.o", "b.o")):
    """A small synthetic build+install tree. Every path-bearing file embeds the tree's own roots."""
    root = os.path.abspath(root)
    src = os.path.join(root, "src-root")
    inst = os.path.join(root, "install")
    for d in (os.path.join(root, "build", "lane"), os.path.join(root, "ext"), inst + "/include", src):
        os.makedirs(d, exist_ok=True)
    members = {"a_very_long_member_name_one.o": b"aaaa-" + b"x" * 40, "b.o": member_b}
    if extra_member:
        members[extra_member] = b"extra"
    mdir = os.path.join(root, "build", "members")
    os.makedirs(mdir, exist_ok=True)
    paths = []
    for n in list(order) + [m for m in members if m not in order]:
        with open(os.path.join(mdir, n), "wb") as f:
            f.write(members[n])
        paths.append(os.path.join(mdir, n))
    lib = os.path.join(root, "build", "libhven.a")
    if os.path.exists(lib):
        os.remove(lib)
    subprocess.run(["ar", "rc", lib] + paths, check=True, capture_output=True, cwd=mdir)
    cmd = "clang -c x.cpp" + (" -ffile-prefix-map=%s=/hven-src" % src if flag else "")
    with open(os.path.join(root, "build", "compile_commands.json"), "w") as f:
        json.dump([{"directory": root, "command": cmd, "file": "x.cpp"}], f)
    with open(os.path.join(inst, "include", "hven.h"), "w") as f:
        f.write(header)
        f.write("// installed from %s built at %s\n" % (src, inst))
    if extra_header:
        with open(os.path.join(inst, "include", extra_header), "w") as f:
            f.write("// new\n")
    os.makedirs(os.path.join(root, "build", "grid"), exist_ok=True)
    os.makedirs(os.path.join(src, "tests"), exist_ok=True)
    for rel, data in (("build/lane/main.o", lane_obj), ("build/walk_engine.o", walk_obj),
                      ("build/grid/qp_dump_grid.o", grid_obj), ("src-root/tests/test_x.cpp", tests_src)):
        with open(os.path.join(root, rel), "wb") as f:
            f.write(data)
    with open(os.path.join(root, "ext", "libfoo.a"), "wb") as f:
        f.write(ext_lib)
    with open(os.path.join(root, "build", "lane", "link.txt"), "w") as f:
        f.write("clang++ -o %s/build/lane/lane %s/build/lane/main.o ext/libfoo.a %s/build/libhven.a -lm %s\n"
                % (root, root, root, link_extra))
    return root


@unittest.skipUnless(HAVE_AR, "ar not available")
class ObjectIdentity(Tmp):
    def setUp(self):
        super().setUp()
        self.t = self.toml("t.toml", OI_TABLE)

    def go(self, a, b, table=None, extra=()):
        return self.judge("object-identity", "--table", table or self.t, "--a", a, "--b", b,
                          "--a-src", os.path.join(a, "src-root"), "--b-src", os.path.join(b, "src-root"), *extra)

    def trees(self, **kw_b):
        return make_tree(self.p("A", "x")), make_tree(self.p("B", "y"), **kw_b)

    def test_a_same_tree_twice_rc0(self):  # case 41(a)
        a, b = self.trees()
        rc, res, out = self.go(a, b)
        self.assertEqual(rc, 0, out)
        self.assertEqual(res["tokens"], [])
        self.assertEqual(res["counts"]["archive_members"], 2)
        self.assertEqual(res["counts"]["install_files"], 1)
        self.assertEqual(res["counts"]["executables"], 1)
        self.assertEqual(res["counts"]["objects_compared"], 2 + 1 + 1)  # members + loose + lane object
        self.assertTrue(len(res["inputs"]) >= 5)

    def test_same_dir_both_sides_rc0(self):
        a = make_tree(self.p("A"))
        rc, _, out = self.go(a, a)
        self.assertEqual(rc, 0, out)

    def test_c_one_object_differs_rc1(self):  # case 41(c), case 28 object form
        a, b = self.trees(member_b=b"BBBB")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("member b.o bytes differ", out)
        a, b = self.trees(walk_obj=b"WALK2")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("object build/walk_engine.o bytes differ", out)
        a, b = self.trees(lane_obj=b"MAIN2")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("lane: object build/lane/main.o bytes differ", out)

    def test_e_extra_archive_member_rc1(self):  # case 41(e)
        a, b = self.trees(extra_member="new_tu.o")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("only in B: ['new_tu.o']", out)

    def test_member_order_differs_rc1(self):
        a, b = self.trees(order=("b.o", "a_very_long_member_name_one.o"))
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("member order differs", out)

    def test_g_missing_prefix_map_flag_rc2(self):  # case 41(g)
        a, b = self.trees(flag=False)
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (2, ["PREFIX-MAP"]))
        self.assertIn("lack -ffile-prefix-map", out)

    def test_k_header_only_install_change_rc1_install_differs(self):  # case 41(k)
        a, b = self.trees(header="// hven public header, edited comment\n")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["INSTALL-DIFFERS"]))
        self.assertIn("include/hven.h: bytes differ", out)
        # the archive and every executable object were identical
        self.assertNotIn("OBJECT-DIFFERS", out)
        a, b = self.trees(extra_header="new.h")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["INSTALL-DIFFERS"]))
        self.assertIn("include/new.h: only in B", out)

    def test_i_test_only_change_rc0(self):  # case 41(i)
        # a tests/-only commit changes a source-tree file that no archive member, installed file, executable object
        # or link line is built from: the comparison is clean, rc 0 (the trees really do differ in tests/)
        a, b = self.trees(tests_src=b"// a unit test, edited\n")
        self.assertNotEqual(open(os.path.join(a, "src-root", "tests", "test_x.cpp"), "rb").read(),
                            open(os.path.join(b, "src-root", "tests", "test_x.cpp"), "rb").read())
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (0, []), out)
        self.assertEqual(res["counts"]["archive_members"], 2)

    def test_l_grid_only_change_rc1_names_the_grid(self):  # case 41(l)
        t = self.toml("tg.toml", OI_TABLE_GRID)
        a, b = self.trees(grid_obj=b"GRID2")
        rc, res, out = self.go(a, b, table=t)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]), out)
        self.assertIn("sensq_grid: object build/grid/qp_dump_grid.o bytes differ", out)
        # library and lane identical: nothing else is named
        self.assertNotIn("lane:", out)
        self.assertNotIn("member", out)
        self.assertEqual(res["counts"]["executables"], 2)
        # the same trees under a table that does not name the grid are identical (the table is what makes it a target)
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (0, []), out)
        # same grid on both sides: clean under the grid table
        a, b = self.trees()
        rc, res, out = self.go(a, b, table=t)
        self.assertEqual((rc, res["tokens"]), (0, []), out)

    def test_install_normalizes_only_the_two_roots(self):
        a, b = self.trees()
        # a stray absolute path that is NOT one of the roots must still count as a difference
        for tree, stray in ((a, "/opt/one"), (b, "/opt/two")):
            with open(os.path.join(tree, "install", "include", "hven.h"), "a") as f:
                f.write("// %s\n" % stray)
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["INSTALL-DIFFERS"]))

    def test_m_link_line_only_difference_rc1(self):  # case 41(m)
        a, b = self.trees(ext_lib=b"EXTLIB-v2")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("lane: external library", out)
        self.assertIn("sha256 differs", out)
        a, b = self.trees(link_extra="-lextra")
        rc, res, out = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (1, ["OBJECT-DIFFERS"]))
        self.assertIn("lane: link line differs", out)

    def test_unresolvable_input_rc2(self):  # case 28
        a, b = self.trees()
        rc, res, _ = self.go(a, self.p("nowhere"))
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        os.remove(os.path.join(b, "build", "libhven.a"))
        rc, res, _ = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        rc, res, _ = self.go(a, a, table=self.p("none.toml"))
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))
        rc, out = run("object-identity", "--table", self.t)  # no trees at all: usage refusal
        self.assertEqual(rc, 2)

    def test_install_needs_source_roots(self):
        a, b = self.trees()
        rc, res, out = self.judge("object-identity", "--table", self.t, "--a", a, "--b", b)
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))

    def test_missing_external_library_rc2(self):
        a, b = self.trees()
        os.remove(os.path.join(b, "ext", "libfoo.a"))
        rc, res, _ = self.go(a, b)
        self.assertEqual((rc, res["tokens"]), (2, ["INPUT"]))

    def test_empty_table_and_empty_archive_are_nonvac_rc3(self):
        a, b = self.trees()
        rc, res, _ = self.go(a, b, table=self.toml("e.toml", "# nothing\n"))
        self.assertEqual((rc, res["tokens"]), (3, ["NONVAC"]))
        for tree in (a, b):
            lib = os.path.join(tree, "build", "libhven.a")
            os.remove(lib)
            subprocess.run(["ar", "rc", lib], check=True, capture_output=True)  # an empty archive
        t = self.toml("e2.toml", '[[archive]]\npath = "build/libhven.a"\n')
        rc, res, _ = self.go(a, b, table=t)
        self.assertEqual((rc, res["tokens"]), (3, ["NONVAC"]))

    def test_read_ar_matches_ar_t(self):
        a = make_tree(self.p("A"))
        names = subprocess.run(["ar", "t", os.path.join(a, "build", "libhven.a")], capture_output=True, text=True).stdout.split()
        self.assertEqual([n for n, _ in hvcheck.read_ar(os.path.join(a, "build", "libhven.a"))], names)
        self.assertIn("a_very_long_member_name_one.o", names)

    @unittest.skipUnless(HAVE_NM and CC, "nm or a C compiler not available")
    def test_nm_forbidden_symbol(self):
        def tree(root, with_symbol):
            root = make_tree(root)
            c = os.path.join(root, "build", "s.c")
            self.write(os.path.relpath(c, self.tmp), "int hven_seam_probe(void){return 1;}\n" if with_symbol else "int hven_ok(void){return 1;}\n")
            obj = os.path.join(root, "build", "walk_engine.o")
            subprocess.run([CC, "-c", c, "-o", obj], check=True, capture_output=True)
            lib = os.path.join(root, "build", "libhven.a")
            os.remove(lib)
            subprocess.run(["ar", "rc", lib, obj], check=True, capture_output=True)
            return root
        t = self.toml("nm.toml", 'objects = ["build/walk_engine.o"]\n[[archive]]\npath = "build/libhven.a"\n'
                                 '[nm]\nregex = "hven_seam_probe"\ntargets = ["build/libhven.a", "build/walk_engine.o"]\n')
        a, b = tree(self.p("A"), False), tree(self.p("B"), False)
        rc, res, out = self.go(a, b, table=t)
        self.assertEqual(rc, 0, out)
        a, b = tree(self.p("A2"), True), tree(self.p("B2"), True)
        rc, res, out = self.go(a, b, table=t)
        self.assertEqual((rc, res["tokens"]), (1, ["SYMBOL-PRESENT"]))


# ---------------------------------------------------------------------------------------------
# the QPD shims at their declared instrument paths
# ---------------------------------------------------------------------------------------------
@unittest.skipUnless(os.path.isdir(LEGS), "QPD's shims are on branch qpd-decl: set QPD_LEGS to its legs/ directory")
class Shims(Tmp):
    def test_shims_exist_and_are_thin(self):
        for n in ("ctest_passset_qpd.py", "mut_verdict.py", "seam_identity.sh", "make_arm_defaults.py"):
            self.assertTrue(os.path.isfile(os.path.join(LEGS, n)), n)
        for n in ("ctest_passset_qpd.py", "mut_verdict.py", "seam_identity.sh"):
            self.assertLess(len(slurp(os.path.join(LEGS, n)).splitlines()), 40, n)

    def test_make_arm_defaults_is_verbatim(self):
        h = hvcheck.sha256_file(os.path.join(LEGS, "make_arm_defaults.py"))
        self.assertTrue(h.startswith("bc28400b798f58bc"), h)

    def test_passset_shim(self):
        names = ["RatioBand.UnchangedPickIdentical", "ExchangeBand.NondegenerateNeutral",
                 "RepairOrder.NoNoiseIsNeutral", "DropBand.EqualNormsAreNeutral",
                 "QpdWalkSeam.FlagOffWhenOptionOff", "ClosingFloor.A", "QpdWalkSeam.ZeroMotionCap1",
                 "QpdWalkSeam.R1RepairLoopCharacterization", "QpdWalkSeam.KnownGapFreeBoundRepick77529", "QpPolishFace.P"]
        x = self.write("a.xml", junit({n: "passed" for n in names}))
        r = subprocess.run([sys.executable, os.path.join(LEGS, "ctest_passset_qpd.py"), "--xml", x, "--out", self.p("r.json")],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        res = jload(self.p("r.json"))
        self.assertTrue(res["table"]["path"].endswith("tools/hvcheck/tables/qpd-passset.toml"))
        x = self.write("b.xml", junit({n: "passed" for n in names[:-1]}))
        r = subprocess.run([sys.executable, os.path.join(LEGS, "ctest_passset_qpd.py"), "--xml", x], capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)

    def test_mut_verdict_shim(self):
        table = tload(os.path.join(TABLES, "qpd-mutations.toml"))
        o = self.write("o.txt", qpd_output(table))
        r = subprocess.run([sys.executable, os.path.join(LEGS, "mut_verdict.py"), "--output", o], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stdout)
        o = self.write("o2.txt", qpd_output(table, override={"M1d-1": ("SURVIVED", [])}))
        r = subprocess.run([sys.executable, os.path.join(LEGS, "mut_verdict.py"), "--output", o], capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)

    @unittest.skipUnless(HAVE_AR, "ar not available")
    def test_seam_identity_shim_refuses_without_trees(self):
        r = subprocess.run(["bash", os.path.join(LEGS, "seam_identity.sh")], capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)
        self.assertIn("INPUT", r.stdout + r.stderr)
        r = subprocess.run(["bash", os.path.join(LEGS, "seam_identity.sh"), "--a", self.p("x"), "--b", self.p("y")],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 2)


if __name__ == "__main__":
    unittest.main()
