#!/usr/bin/env python3
"""binaries_line_r3.py -- writes one arm's line of runner-r3/BINARIES.txt (DECLARATION-QPCS-legs-r3 r3-2 as read under r4 and
INTERPRETATIONS-r4 reading 16).  Called by build_r3.sh after an arm's hven build, lane build and grid build.

  binaries_line_r3.py --arm B8|X8|RD8 --hven-sha SHA --prefix P --hven-cache CMakeCache.txt --lane-cache CMakeCache.txt
        --lane-bin FILE --lane-src SHA --grid-bin FILE --census-script FILE --compiler-line "clang version ..." --out BINARIES.txt
  binaries_line_r3.py --arm RD8ON --alias-of RD8 --out BINARIES.txt      (the same binary as RD8; a copy of its line)

The line is the one r3core.load_binaries parses: `declare <ARM> hven_sha= lane_sha256= lane_src= prefix= grid_sha256= census_build_blob=
CMAKE_BUILD_TYPE= compiler="..." D:name=value ...` (shell-quoted tokens).  `D:` entries are every -D name census_build.sh passes (parsed
from the script text, so a script change that adds one is caught), read back from the build's CMakeCache.txt, prefixed `hven.` (the
hven build) or `lane.` (the lane build), EXCEPT the closed list of path/identity entries (reading 16): CMAKE_INSTALL_PREFIX,
CMAKE_PREFIX_PATH, HVEN_I19_ARM_SHA, HVEN_I19_ARM_PREFIX.  Each excluded entry must equal this arm's own `prefix=` or `hven_sha`
value.  They do not change compiled code beyond the arm identity the lane hash already captures.

Fail closed (rc 2, no line written): an excluded entry that is absent or differs from the arm's own prefix / hven_sha; a -D name in
census_build.sh outside the known lists; an entry outside the closed list absent from its cache; any other arm's line that already
exists in --out with a different census_build blob or different recorded D entries; an arm that already has a line; a non-clang-22.1.8
compiler line; a build type other than Release; a non-40-hex sha."""
import argparse
import hashlib
import os
import re
import shlex
import subprocess
import sys

CLOSED_LIST = {"CMAKE_INSTALL_PREFIX": "prefix", "CMAKE_PREFIX_PATH": "prefix", "HVEN_I19_ARM_PREFIX": "prefix", "HVEN_I19_ARM_SHA": "sha"}
HVEN_NAMES = ["CMAKE_BUILD_TYPE", "CMAKE_CXX_COMPILER", "HVEN_BUILD_TESTS", "HVEN_BUILD_BENCH", "HVEN_LINK_TIME_OPT",
              "HVEN_MKL_THREADING", "CMAKE_INSTALL_PREFIX"]
LANE_NAMES = ["CMAKE_BUILD_TYPE", "CMAKE_CXX_COMPILER", "CMAKE_PREFIX_PATH", "HVEN_I19_ARM_SHA", "HVEN_I19_ARM_PREFIX"]


def die(msg):
    print("R-PIN " + msg)
    sys.exit(2)


def cache(path):
    d = {}
    if not os.path.exists(path):
        die("cache %s is missing" % path)
    for ln in open(path):
        m = re.match(r"^([A-Za-z0-9_.+-]+)(?::[A-Z]+)?=(.*)$", ln.rstrip("\n"))
        if m:
            d[m.group(1)] = m.group(2)
    return d


def script_names(path):
    return set(re.findall(r"-D([A-Za-z0-9_]+)", open(path).read()))


def parse_line(ln):
    toks = shlex.split(ln)
    kv, d = {}, {}
    for t in toks[2:]:
        k, _, v = t.partition("=")
        (d.__setitem__(k[2:], v) if k.startswith("D:") else kv.__setitem__(k, v))
    return toks[1], kv, d


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--arm", required=True)
    ap.add_argument("--alias-of")
    ap.add_argument("--hven-sha")
    ap.add_argument("--prefix")
    ap.add_argument("--hven-cache")
    ap.add_argument("--lane-cache")
    ap.add_argument("--lane-bin")
    ap.add_argument("--lane-src")
    ap.add_argument("--grid-bin")
    ap.add_argument("--census-script")
    ap.add_argument("--compiler-line")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    if a.arm not in ("B8", "X8", "RD8", "RD8ON"):
        die("arm name %s outside B8 X8 RD8 RD8ON" % a.arm)
    existing = {}
    if os.path.exists(a.out):
        for ln in open(a.out):
            if ln.strip() and not ln.startswith("#"):
                n, kv, d = parse_line(ln)
                existing[n] = (kv, d, ln.rstrip("\n"))
    if a.arm in existing:
        die("BINARIES already has a line for %s" % a.arm)
    if a.alias_of:
        if a.arm != "RD8ON" or a.alias_of != "RD8" or "RD8" not in existing:
            die("--alias-of is only RD8ON of an existing RD8 line")
        line = existing["RD8"][2].replace("declare RD8 ", "declare RD8ON ", 1)
        open(a.out, "a").write(line + "\n")
        print("WROTE %s (alias of RD8)" % a.arm)
        return 0
    for f in ("hven_sha", "prefix", "hven_cache", "lane_cache", "lane_bin", "lane_src", "grid_bin", "census_script", "compiler_line"):
        if not getattr(a, f):
            die("missing --%s" % f.replace("_", "-"))
    if not re.fullmatch(r"[0-9a-f]{40}", a.hven_sha):
        die("hven sha %s is not 40 hex" % a.hven_sha)
    if "clang version 22.1.8" not in a.compiler_line:
        die("compiler line lacks 'clang version 22.1.8': %s" % a.compiler_line)
    hc, lc = cache(a.hven_cache), cache(a.lane_cache)
    # the -D names census_build.sh passes must be exactly the two lists
    known = set(HVEN_NAMES) | set(LANE_NAMES)
    found = script_names(a.census_script)
    if found - known:
        die("census_build.sh passes -D names outside the declared lists: %s" % sorted(found - known))
    if known - found:
        die("declared -D names census_build.sh does not pass: %s" % sorted(known - found))
    own = {"prefix": os.path.realpath(a.prefix), "sha": a.hven_sha}
    D = {}
    for pre, names, c in (("hven.", HVEN_NAMES, hc), ("lane.", LANE_NAMES, lc)):
        for n in names:
            if n not in c:
                die("%s%s is absent from its CMakeCache.txt" % (pre, n))
            v = c[n]
            if n in CLOSED_LIST:
                want = own[CLOSED_LIST[n]]
                got = os.path.realpath(v) if CLOSED_LIST[n] == "prefix" else v
                if got != want:
                    die("%s%s=%s differs from this arm's own %s %s" % (pre, n, v, CLOSED_LIST[n], want))
                continue
            D[pre + n] = v
    if hc["CMAKE_BUILD_TYPE"] != "Release" or lc["CMAKE_BUILD_TYPE"] != "Release":
        die("CMAKE_BUILD_TYPE is not Release")
    blob = subprocess.run(["git", "hash-object", a.census_script], capture_output=True, text=True, check=True).stdout.strip()
    for n, (kv, d, _) in existing.items():
        if n == "RD8ON":
            continue
        if kv.get("census_build_blob") != blob:
            die("census_build.sh blob %s differs from %s's %s" % (blob, n, kv.get("census_build_blob")))
        if d != D:
            die("recorded -D entries differ from %s's: %s" % (n, sorted(set(d.items()) ^ set(D.items()))))
    lane_sha = hashlib.sha256(open(a.lane_bin, "rb").read()).hexdigest()
    grid_sha = hashlib.sha256(open(a.grid_bin, "rb").read()).hexdigest()
    toks = ["declare", a.arm, "hven_sha=" + a.hven_sha, "lane_sha256=" + lane_sha, "lane_src=" + a.lane_src, "prefix=" + own["prefix"],
            "grid_sha256=" + grid_sha, "census_build_blob=" + blob, "CMAKE_BUILD_TYPE=Release", "compiler=" + a.compiler_line]
    toks += ["D:%s=%s" % (k, v) for k, v in sorted(D.items())]
    open(a.out, "a").write(" ".join(shlex.quote(t) for t in toks) + "\n")
    print("WROTE %s hven_sha=%s lane_sha256=%s grid_sha256=%s" % (a.arm, a.hven_sha, lane_sha, grid_sha))
    return 0


if __name__ == "__main__":
    sys.exit(main())
