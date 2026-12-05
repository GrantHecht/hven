#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""L0 pass-set reader (DECLARATION-QPCS-legs-r3 r3-4.7; "new" is computed against B' = f02e11035 per
DECLARATION-QPCS-legs-r4 r4-3).

usage: ctest_passset.py --b-release XML --rda-release XML --b-debug XML --rda-debug XML
                        [--instruments FILE]

The four inputs are `ctest --output-junit` files: B' (f02e11035) and RDA' (the pinned qpcs-m8 head),
Release and Debug. The r3-5 list of 69 NEW test names is embedded below verbatim (R-SELF pins this
script's blob sha, so the list cannot change without a successor declaration). Per build type:

  MISSING        names in B' not in RDA'
  UNDECLARED     names in RDA' that are not in B' and not in the r3-5 list
  ABSENT         names in the r3-5 list not in RDA'
  COLLIDING      names in the r3-5 list that are in B'
  FAILED         names that failed in B' or in RDA'
  SKIP-MISMATCH  the skipped name sets of B' and RDA' differ (so no NEW test is skipped)

rc 0 iff all six are empty for both build types; rc 1 otherwise; rc 2 (token XML) on a missing or
unparseable XML, a duplicate test name in one XML, or a testcase whose status is none of
passed/failed/skipped. Test names are the ctest names (gtest_discover_tests: `Suite.Name`). A testcase
is `failed` when it has a <failure> or <error> child, `skipped` when it has a <skipped> child, and
`passed` when ctest ran it (status="run") with neither; any other shape is rc 2.
(status="disabled", ctest's `Not Run (Disabled)`, carries no <skipped> child and is read as skipped).

Canonical identity (reading 18 of INTERPRETATIONS-r4): a value-parametrized gtest name whose printed
parameter is gtest's raw byte dump (`<N>-byte object <hex ...>`, alone or inside a tuple) carries
memory addresses, so the raw name differs between two builds. Each dump is canonicalized to
`<N>-byte object <*>` (N kept). Names with no dump keep exact string identity. Per canonical name the
two builds are compared as a multiset: the instance COUNTS must be equal, the FAILED count is read per
instance, and the skipped COUNTS must be equal. A raw duplicate name in one XML is still rc 2.

Output: first lines the R-SELF blob line and a provenance stamp; then per build type the counts and
one line per offending name beginning with its token; the last line `RESULT rc=<n> <tokens>`.
"""
import collections
import datetime
import hashlib
import os
import platform
import re
import socket
import subprocess
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))

# The immutable r3-5 list (DECLARATION-QPCS-legs-r3 r3-5), 69 names, exactly as frozen.
NEW_TESTS = [
    "Gate.HoldsOnAnExactPoint",
    "Gate.BoundHalfRefusesFirstAndStopsTheSequence",
    "Gate.SignHalfRefusesAWrongSignedRow",
    "Gate.GrayRowDefersOrIsRecorded",
    "Gate.DataHalfIsNotRead",
    "Gate.ExtractedNeutral",
    "Gate.SignPrecedesRowContract",
    "Witness.ScaffoldingIsNeutral",
    "StationarityWitness.F1_ProbeW_NoPassTier",
    "StationarityWitness.F2_ProbeZ_RowlessRefusal",
    "StationarityWitness.F3_ReviewProbe_RowlessRefusal",
    "StationarityWitness.F4_DecoupledSmallCRowlessRefusal",
    "StationarityWitness.F5_InflationRecipeIsNotAPassTier",
    "StationarityWitness.F6_StaleScaleIsARefusal",
    "StationarityWitness.F7_NoiseRowMultiplierIsExactViaSnap",
    "StationarityWitness.F8_ZeroObjectiveScaleFloorReadings",
    "StationarityWitness.F9_LocalFloorBoundary",
    "StationarityWitness.F10_ResidualAtFiveOtolIsColumnLocal",
    "StationarityWitness.F11_BoundSignFlipAndSignRefusal",
    "StationarityWitness.F12_SlackRowPricedOnlyByTheWitness",
    "StationarityWitness.F13_OversizeComponentIsASizeSkip",
    "StationarityWitness.F13b_ExplicitStoredZeroNeverJoins",
    "StationarityWitness.F14_OverflowAndNaNAreNumericalSkips",
    "StationarityWitness.SkipsFoldAsSkipsNeverPasses",
    "StationarityWitness.F15_PowerOfTwoMetamorphic",
    "StationarityWitness.F16_SmallObjectiveTiersAreIdentical",
    "StationarityWitness.F17_TestedWeightsRecoverTheSmallColumn",
    "StationarityWitness.F21_ProbeV6_EngineLevel",
    "StationarityWitness.F1_ProbeW_EngineLevel",
    "StationarityWitness.EngineLevel_DecoupledProbesReadRowless",
    "StationarityWitness.F18_ReadingIsNeutral",
    "StationarityWitness.OptionIsOffByDefault",
    "StationarityWitness.F22_ThreadInvariant",
    "StationarityWitness.F23_CheckRunsOverTheComponentNotTheFailingColumns",
    "StationarityWitness.ShapeMismatchIsAContractErrorNotASkip",
    "StationarityWitness.NonPositiveOrNonFiniteToleranceIsAContractError",
    "StationarityWitness.FoldWritesExactlyOneTierPerReading",
    "StationarityWitness.CleanExactPassAndAllowanceReadings",
    "StationarityWitness.FS1_NoiseRowSnapsWhateverTheNoise",
    "StationarityWitness.FS2_SmallNeededMultiplierIsNeverSnapped",
    "StationarityWitness.FS3_JointNoiseRowsSnapTogether",
    "StationarityWitness.FF_FlipCountsBeyondTheNoiseShare",
    "StationarityWitness.FR_RefinementWinsInStageOne",
    "StationarityWitness.FH_ZeroMagnitudeColumnHeldInStageOne",
    "StationarityWitness.FN_NullWinsWhenTheRowIsVisible",
    "StationarityWitness.FB_BoundaryCaseIsAPassEitherSubTier",
    "StationarityWitness.FBd_ResidualInsideTheExactAllowanceIsExact",
    "StationarityWitness.FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible",
    "StationarityWitness.FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible",
    "StationarityWitness.FI_InequalityRowSnapAndOutsideInequalityRow",
    "StationarityWitness.F3P_ThreePassEvictionChain",
    "StationarityWitness.FS2W_StageTwoWinnerIsReadThroughTheSnap",
    "StationarityWitness.FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare",
    "StationarityWitness.FF2_FlipNoiseShareOnAPinnedColumnWithPositiveScale",
    "StationarityWitness.FX1_ColumnLocalExitRowPastTenFeasTolRefuses",
    "StationarityWitness.FX2_ExactKktPointExitHolds",
    "StationarityWitness.FX4_ContractErrorCountsNoExitRefusal",
    "StationarityWitness.FX5_SearchedExactTierReadsTheExportedMultipliers",
    "StationarityWitness.FX6_NonPassTierStillReadsTheExit",
    "HsBattery.WitnessReadingPartitionIdentityAndNeutrality",
    "QpWitnessSeam.WitnessReadsAnchorTheExitSeamCounts",
    "QpWitnessSeam.OptionOffTakesNoReading",
    "QpWitnessSeam.C2Guard_DataHalfFailingPointCertifiesKOptimal",
    "QpWitnessSeam.FX3_KnownC2RefusalIsReadAndCountedOnBothAlgebras",
    "SqpWitnessFold.MainSubproblemReadsAreFolded",
    "SqpWitnessFold.SocResolveReadsAreFolded",
    "SqpWitnessFold.CapRetryReadsAreFolded",
    "SqpWitnessFold.ElasticRungReadsAreFolded",
    "SqpWitnessFold.RestorationPhaseReadsAreFolded",
]


class XmlRefusal(Exception):
    pass


def self_blob():
    r = subprocess.run(["git", "hash-object", os.path.abspath(__file__)], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else hashlib.sha1(
        b"blob %d\0" % os.path.getsize(__file__) + open(__file__, "rb").read()).hexdigest()


def repo_toplevel():
    r = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def stamp(blob):
    top = repo_toplevel()
    commit = "unknown"
    if top:
        r = subprocess.run(["git", "-C", top, "rev-parse", "HEAD"], capture_output=True, text=True)
        commit = r.stdout.strip() or "unknown"
    print("R-SELF blob %s %s" % (blob, os.path.relpath(os.path.abspath(__file__), top) if top else __file__))
    print("STAMP toolchain=python%s host=%s utc=%s qpcs-m8=%s"
          % (platform.python_version(), socket.gethostname(),
             datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), commit))


def check_self(blob, instruments):
    path = instruments or os.path.join(HERE, "INSTRUMENTS.txt")
    if not os.path.exists(path):
        if instruments:
            return "INSTRUMENTS file %s does not exist" % instruments
        print("R-SELF UNPINNED (no INSTRUMENTS.txt next to the script; stage-2 rehearsal use)")
        return None
    top = repo_toplevel()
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


DUMP_RE = re.compile(r"(\d+)-byte object <[0-9A-Fa-f -]*>")


def canon(name):
    """The canonical test identity: every gtest byte dump reduced to its size."""
    return DUMP_RE.sub(lambda m: "%s-byte object <*>" % m.group(1), name)


def read_junit(path):
    """-> (names, failed, skipped) as Counters keyed by canonical name. Raises XmlRefusal."""
    if not os.path.isfile(path):
        raise XmlRefusal("%s: missing" % path)
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as e:
        raise XmlRefusal("%s: unparseable (%s)" % (path, e))
    raw = set()
    names, failed, skipped = collections.Counter(), collections.Counter(), collections.Counter()
    cases = list(root.iter("testcase"))
    if not cases:
        raise XmlRefusal("%s: no testcase element" % path)
    for tc in cases:
        name = tc.get("name")
        if not name:
            raise XmlRefusal("%s: a testcase without a name" % path)
        if name in raw:
            raise XmlRefusal("%s: duplicate test name %s" % (path, name))
        raw.add(name)
        name = canon(name)
        names[name] += 1
        tags = {c.tag for c in tc}
        if "failure" in tags or "error" in tags:
            failed[name] += 1
        elif "skipped" in tags:
            skipped[name] += 1
        elif tc.get("status") == "disabled":
            skipped[name] += 1  # ctest's `Not Run (Disabled)`: a not-run test, read as skipped
        elif tc.get("status") == "run":
            pass
        else:
            raise XmlRefusal("%s: testcase %s has status %r and no failure/skipped child (not "
                             "passed/failed/skipped)" % (path, name, tc.get("status")))
    return names, failed, skipped


def main():
    argv = sys.argv[1:]
    instruments = None
    if "--instruments" in argv:
        k = argv.index("--instruments")
        instruments = argv[k + 1]
        del argv[k:k + 2]
    opts = {}
    keys = ("--b-release", "--rda-release", "--b-debug", "--rda-debug")
    i = 0
    while i < len(argv):
        if argv[i] in keys and i + 1 < len(argv):
            opts[argv[i]] = argv[i + 1]
            i += 2
        else:
            print(__doc__)
            return 2
    if set(opts) != set(keys):
        print(__doc__)
        return 2
    blob = self_blob()
    stamp(blob)
    bad = check_self(blob, instruments)
    if bad:
        print("R-SELF %s" % bad)
        print("RESULT rc=2 R-SELF")
        return 2
    assert len(NEW_TESTS) == 69 and len(set(NEW_TESTS)) == 69
    new = set(NEW_TESTS)
    tokens = []
    for bt, bk, rk in (("Release", "--b-release", "--rda-release"), ("Debug", "--b-debug", "--rda-debug")):
        try:
            bn, bf, bs = read_junit(opts[bk])
            rn, rf, rs = read_junit(opts[rk])
        except XmlRefusal as e:
            print("XML %s: %s" % (bt, e))
            print("RESULT rc=2 XML")
            return 2

        def lab(nm, a, b):
            # plain names print as before; a dumped (canonical) name also shows its instance counts
            return nm if "-byte object <*>" not in nm else "%s (B' %d, RDA' %d)" % (nm, a, b)

        res = {
            "MISSING": sorted(lab(n, bn[n], rn[n]) for n in bn if bn[n] > rn[n]),
            "UNDECLARED": sorted(lab(n, bn[n], rn[n]) for n in rn if n not in new and rn[n] > bn[n]),
            "ABSENT": sorted(n for n in new if rn[n] == 0),
            "COLLIDING": sorted(n for n in new if bn[n] > 0),
            "FAILED": sorted(n if "-byte object <*>" not in n else "%s (failed instances: B' %d, RDA' %d)" % (n, bf[n], rf[n])
                             for n in set(bf) | set(rf)),
            "SKIP-MISMATCH": sorted(n if "-byte object <*>" not in n else "%s (skipped: B' %d, RDA' %d)" % (n, bs[n], rs[n])
                                    for n in set(bs) | set(rs) if bs[n] != rs[n]),
        }
        print("%s: B' %d tests (%d skipped, %d failed), RDA' %d tests (%d skipped, %d failed), NEW %d"
              % (bt, sum(bn.values()), sum(bs.values()), sum(bf.values()), sum(rn.values()),
                 sum(rs.values()), sum(rf.values()), len(new)))
        for tok, lst in res.items():
            if lst:
                tokens.append(tok)
                for nm in lst:
                    print("%s %s: %s" % (tok, bt, nm))
            else:
                print("%s %s: none" % (tok, bt))
    toks = sorted(set(tokens))
    rc = 1 if toks else 0
    print("RESULT rc=%d %s" % (rc, " ".join(toks) if toks else "PASS"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
