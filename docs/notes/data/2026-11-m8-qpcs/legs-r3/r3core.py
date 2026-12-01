#!/usr/bin/env python3
"""Shared core of the corpus-side R3 instruments (DECLARATION-QPCS-legs-r3 r3-4.1, as amended by r4).

Not run directly.  Imported by qpcs_compare_r3.py, sensq_compare_r3.py, qpcs_l3_reader.py, l2w_cells_r3.py, l5_cells_r3.py and
qpcs_l5_report.py.  It carries the rules every store reader applies (R-SELF, R-NAMES, R-ROOT, R-PIN, R-PROV, R-PROTO, R-SCHEMA,
R-EXCLUDE, R-MODE, R-COUNT, R-ERR) and the comparison core.  Its own git blob sha is pinned in INSTRUMENTS.txt for every leg it
serves and is checked by every importer (R-SELF), so it cannot change after a leg's first row.

rc semantics (all readers): 0 PASS; 1 bar failure or declared DIFF; 2 input refused (fail closed); 3 non-vacuity failure.
Every refusal or failure line begins with its rule token (R-PIN, R-NAMES, R-ROOT, R-PROV, R-PROTO, R-SCHEMA, R-MODE, R-COUNT, R-ERR,
R-SELF, DIFF, WITNESS-OFF, L3-ID, NONVAC, RUNMODE, BUDGET, CELL_FAIL).

Interface files this core reads (their format is defined HERE and is what build_r3.sh / the runners must emit):
  runner-r3/BINARIES.txt        one line per arm: `declare <ARM> hven_sha=<40hex> lane_sha256=<64hex> lane_src=<sha> prefix=<path>
                                grid_sha256=<64hex> census_build_blob=<sha> CMAKE_BUILD_TYPE=<t> compiler=<quoted line> D:<name>=<value>...`
                                (shell-quoted tokens; at least one D: entry).
  runner-r3/COLUMNS-<kind>.txt  one column name per line, kind in {results, counters-hven-sqp, sensq}; the B8 column set.
  runner-r3/OPTIONS-DIGESTS.txt lines `<arm> <options_label> <set_version...> <options_digest>` (INTERPRETATIONS-r4 reading 17: the
                                expected digest is keyed by (arm, label, set_version); set_version may hold spaces).
  runner-r3/L5-RUNMODE.txt      one line: the serial `run.mode` value.
  <store>/sensq/<arm>.csv, .prov, .log   `.prov` lines `key: value` (hven.pin.sha, grid.binary.sha256, hven.pin.compiler, host.name,
                                host.cpu, generated.utc, mkl.num_threads, omp.num_threads).
  INSTRUMENTS.txt              lines `<leg> <repo-relative path> <git blob sha> <rehearsal evidence path> <stage-2 commit sha>`.
"""
import csv
import datetime
import os
import re
import shlex
import socket
import subprocess
import sys

HARNESS_SHA = "903675bc42ed8122862d09c87977f7cb3cb085a3"
B8_SHA_PREFIX = "f02e11035"  # r4-1: B' = m8 f02e11035
ARMS_ALL = ("B8", "X8", "RD8", "RD8ON")
OFF_ARMS = ("B8", "X8", "RD8")
WITNESS_ARMS = ("RD8", "RD8ON")  # arms whose counters / SENS-Q files carry the 26 witness.* columns
SUF = "+qp.stationarity_witness_reading=true"
OPT_KEY = "qp.stationarity_witness_reading"
WITNESS = [
    "witness_column_local_passes", "witness_exact_passes", "witness_floor_passes", "witness_component_only_k4",
    "witness_component_only_k8", "witness_component_only_k16", "witness_component_only_kinf", "witness_rowless_refusals",
    "witness_refusals", "witness_size_skips", "witness_numerical_skips", "witness_sign_refusals", "witness_bound_sign_flips",
    "witness_data_half_refusals", "witness_scale_floor_binds", "witness_scale_relative_stationarity_refusals",
    "witness_scale_relative_sign_refusals", "witness_scale_relative_witnessed", "witness_factorizations",
    "witness_factorization_work", "witness_reads", "witness_rounding_excused_passes", "witness_magnitude_dependent_passes",
    "witness_clean_passes", "witness_contract_errors", "witness_exit_data_half_refusals"]
assert len(WITNESS) == 26
TIER11 = WITNESS[:11]
WCOLS = ["witness." + w for w in WITNESS]
CORPUS_COUNTS = {"TRAIN-238": 238, "CAP-238-1": 238, "CAP-238-01": 238, "NLP-46": 46}
SENSQ_ROWS = 134
CONTROL_FILES = ("C10_STEENBRB_qp2.txt", "C10_STEENBRB_qp3.txt", "A0_YORKNET_qp3.txt")
CONTROL_KEYS = [(f, a) for f in CONTROL_FILES for a in ("refactorize", "border")]
OUTCOMES = {"optimal", "infeasible", "dnf_budget", "dnf_wall", "error"}
RES_EXCLUDE = {"wall_s", "options_label", "options_digest"}
SENSQ_EXCLUDE = {"grid_hven_pin_sha", "grid_witness_mode"} | set(WCOLS)
COLFILES = {"results": "COLUMNS-results.txt", "counters": "COLUMNS-counters-hven-sqp.txt", "sensq": "COLUMNS-sensq.txt"}
# SENS-Q columns that are not integer counters (everything else must parse as an integer; witness.* always)
SENSQ_NONINT = {"file", "algebra", "objective_hex", "objective", "x_fnv", "feas_tol", "opt_tol", "grid_hven_pin_sha", "grid_witness_mode"}
SENSQ_NONINT_PREFIX = ("d_", "k_")


class Stop(Exception):
    """Structural refusal: abort the run (rc 2) after printing `token message`."""
    def __init__(self, token, msg):
        super().__init__(msg)
        self.token, self.msg = token, msg


class Report:
    def __init__(self):
        self.refusals = self.diffs = self.nonvac = 0
        self._seen = set()

    def out(self, line):
        print(line)

    def refuse(self, token, msg):
        line = "%s %s" % (token, msg)
        if line in self._seen:
            return
        self._seen.add(line)
        print(line)
        self.refusals += 1

    def diff(self, msg, token="DIFF"):
        print("%s %s" % (token, msg))
        self.diffs += 1

    def fail_nonvac(self, msg):
        print("NONVAC %s" % msg)
        self.nonvac += 1

    def rc(self):
        return 2 if self.refusals else 1 if self.diffs else 3 if self.nonvac else 0

    def finish(self, label):
        rc = self.rc()
        print("RESULT %s rc=%d refusals=%d diffs=%d nonvac=%d" % (label, rc, self.refusals, self.diffs, self.nonvac))
        return rc


# ------------------------------------------------------------------------------------------------------------------ git / self
def _git(cwd, *args):
    p = subprocess.run(["git", "-C", cwd] + list(args), capture_output=True, text=True)
    return p.returncode, p.stdout.strip(), p.stderr.strip()


def repo_root(path):
    rc, out, _ = _git(os.path.dirname(os.path.abspath(path)), "rev-parse", "--show-toplevel")
    if rc != 0:
        raise Stop("R-SELF", "cannot find the git repository of %s" % path)
    return out


def blob_sha(path):
    rc, out, err = _git(os.path.dirname(os.path.abspath(path)), "hash-object", os.path.abspath(path))
    if rc != 0:
        raise Stop("R-SELF", "git hash-object failed for %s: %s" % (path, err))
    return out


def read_instruments(path):
    if not os.path.exists(path):
        raise Stop("R-SELF", "INSTRUMENTS file %s is missing" % path)
    rows = []
    for ln in open(path):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        t = ln.split()
        if len(t) != 5:
            raise Stop("R-SELF", "malformed INSTRUMENTS line: %s" % ln)
        rows.append(dict(leg=t[0], path=t[1], blob=t[2], evidence=t[3], commit=t[4]))
    return rows


def commit_time(root, sha):
    rc, out, _ = _git(root, "show", "-s", "--format=%ct", sha + "^{commit}")
    if rc != 0 or not out.isdigit():
        raise Stop("R-SELF", "stage-2 commit %s does not resolve" % sha)
    return int(out)


def self_check(script, leg, instruments_path, support=()):
    """R-SELF.  Prints the instrument line and the provenance stamp first.  Returns (stage2 commit time, repo root)."""
    root = repo_root(script)
    rel = lambda p: os.path.relpath(os.path.realpath(p), os.path.realpath(root))
    me = blob_sha(script)
    rc, head, _ = _git(root, "rev-parse", "HEAD")
    rc2, gv, _ = _git(root, "--version")
    print("INSTRUMENT %s blob=%s leg=%s" % (rel(script), me, leg))
    print("STAMP toolchain=python%s;%s host=%s utc=%s qpcs-m8=%s" % (
        sys.version.split()[0], gv or "git", socket.gethostname(),
        datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), head))
    rows = read_instruments(instruments_path)
    mine = [r for r in rows if r["leg"] == leg]
    if not mine:
        raise Stop("R-SELF", "INSTRUMENTS has no line for leg %s" % leg)
    for p in [script] + list(support):
        want = [r for r in mine if r["path"] == rel(p)]
        if len(want) != 1:
            raise Stop("R-SELF", "INSTRUMENTS has %d lines for %s at leg %s (need exactly 1)" % (len(want), rel(p), leg))
        have = blob_sha(p)
        if have != want[0]["blob"]:
            raise Stop("R-SELF", "%s blob %s != INSTRUMENTS %s (leg %s)" % (rel(p), have, want[0]["blob"], leg))
    return max(commit_time(root, r["commit"]) for r in mine), root


# ------------------------------------------------------------------------------------------------------------------ runner files
def load_binaries(path):
    if not os.path.exists(path):
        raise Stop("R-PIN", "BINARIES.txt %s is missing" % path)
    bins = {}
    for ln in open(path):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        try:
            toks = shlex.split(ln)
        except ValueError as e:
            raise Stop("R-PIN", "unparseable BINARIES line (%s)" % e)
        if len(toks) < 2 or toks[0] != "declare":
            raise Stop("R-PIN", "malformed BINARIES line: %s" % ln[:80])
        kv, d = {}, {}
        for t in toks[2:]:
            k, _, v = t.partition("=")
            (d.__setitem__(k[2:], v) if k.startswith("D:") else kv.__setitem__(k, v))
        kv["D"] = d
        if toks[1] in bins:
            raise Stop("R-PIN", "BINARIES has two lines for %s" % toks[1])
        bins[toks[1]] = kv
    return bins


BIN_FIELDS = ("hven_sha", "lane_sha256", "lane_src", "prefix", "grid_sha256", "census_build_blob", "CMAKE_BUILD_TYPE", "compiler")


def arm_pin(bins, arm):
    b = bins.get(arm)
    if b is None:
        raise Stop("R-PIN", "BINARIES.txt has no line for arm %s" % arm)
    for f in BIN_FIELDS:
        if not b.get(f):
            raise Stop("R-PIN", "BINARIES line of %s lacks field %s" % (arm, f))
    if not b["D"]:
        raise Stop("R-PIN", "BINARIES line of %s records no -D cache entry" % arm)
    if b["CMAKE_BUILD_TYPE"] != "Release":
        raise Stop("R-PIN", "%s CMAKE_BUILD_TYPE is %s, not Release" % (arm, b["CMAKE_BUILD_TYPE"]))
    if "clang version 22.1.8" not in b["compiler"]:
        raise Stop("R-PIN", "%s compiler line lacks 'clang version 22.1.8': %s" % (arm, b["compiler"]))
    if arm == "B8" and not b["hven_sha"].startswith(B8_SHA_PREFIX):
        raise Stop("R-PIN", "B8 hven_sha %s is not the r4 base %s" % (b["hven_sha"], B8_SHA_PREFIX))
    return b


def check_build_identity(bins, arms):
    ids = [a for a in ("B8", "X8", "RD8") if a in bins]
    for a in arms:
        arm_pin(bins, a)
    ref = bins[ids[0]] if ids else None
    for a in ids[1:]:
        if bins[a]["census_build_blob"] != ref["census_build_blob"]:
            raise Stop("R-PIN", "census_build.sh blob differs between %s and %s" % (ids[0], a))
        if bins[a]["D"] != ref["D"]:
            raise Stop("R-PIN", "recorded -D entries differ between %s and %s" % (ids[0], a))
    if "RD8ON" in bins and "RD8" in bins and bins["RD8ON"]["hven_sha"] != bins["RD8"]["hven_sha"]:
        raise Stop("R-PIN", "RD8ON is not the RD8 binary (hven_sha differs)")


def load_columns(rdir):
    out = {}
    for k, fn in COLFILES.items():
        p = os.path.join(rdir, fn)
        if not os.path.exists(p):
            raise Stop("R-SCHEMA", "%s is missing" % p)
        cols = [ln.strip() for ln in open(p) if ln.strip() and not ln.startswith("#")]
        if len(set(cols)) != len(cols) or not cols:
            raise Stop("R-SCHEMA", "%s is empty or has a duplicate column" % p)
        if any(c.startswith("witness.") for c in cols):
            raise Stop("R-SCHEMA", "%s carries a witness. column (the B8 set carries none)" % p)
        out[k] = cols
    return out


def load_digests(rdir):
    p = os.path.join(rdir, "OPTIONS-DIGESTS.txt")
    if not os.path.exists(p):
        raise Stop("R-MODE", "OPTIONS-DIGESTS.txt %s is missing" % p)
    d = {}
    for ln in open(p):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        t = ln.split()
        if len(t) < 4:
            raise Stop("R-MODE", "malformed OPTIONS-DIGESTS line (need arm label set_version digest): %s" % ln)
        key = (t[0], t[1], " ".join(t[2:-1]))
        if key in d:
            raise Stop("R-MODE", "OPTIONS-DIGESTS has two lines for %s" % (key,))
        d[key] = t[-1]
    return d


# ------------------------------------------------------------------------------------------------------------------ context
class Ctx:
    pass


def make_ctx(args, script, support, rep, arms, leg_needs_runner=True):
    """Run R-SELF, load the runner files, validate arm names.  Raises Stop on refusal."""
    ctx = Ctx()
    ctx.leg = args.leg
    here = os.path.dirname(os.path.abspath(script))
    data = os.path.dirname(here)
    ctx.data_dir = data
    instr = args.instruments or os.path.join(here, "INSTRUMENTS.txt")
    ctx.stage_time, ctx.repo = self_check(script, args.leg, instr, support)
    for a in arms:
        if a not in ARMS_ALL:
            raise Stop("R-NAMES", "arm name %r is not one of %s" % (a, "/".join(ARMS_ALL)))
    ctx.arms = list(arms)
    ctx.rdir = args.runner_dir or os.path.join(data, "runner-r3")
    ctx.root = os.path.realpath(args.store)
    if not os.path.isdir(ctx.root):
        raise Stop("R-ROOT", "store root %s is not a directory" % args.store)
    ctx.bins = load_binaries(os.path.join(ctx.rdir, "BINARIES.txt"))
    check_build_identity(ctx.bins, ctx.arms)
    ctx.cols = load_columns(ctx.rdir)
    ctx.digests = load_digests(ctx.rdir)
    ctx.out_dir = args.out_dir or os.path.join(data, "compare-r3")
    ctx.host = socket.gethostname()
    return ctx


def add_common_args(ap):
    ap.add_argument("--leg", required=True, help="the leg this run serves (selects the INSTRUMENTS.txt lines)")
    ap.add_argument("--store", required=True, help="store root (every file read must resolve inside it)")
    ap.add_argument("--instruments", default=None)
    ap.add_argument("--runner-dir", default=None)
    ap.add_argument("--out-dir", default=None)


# ------------------------------------------------------------------------------------------------------------------ safe io
def inside(ctx, path):
    rp = os.path.realpath(path)
    return rp == ctx.root or rp.startswith(ctx.root + os.sep)


def read_text_lines(ctx, rep, path):
    if not inside(ctx, path):
        rep.refuse("R-ROOT", "%s resolves outside the store root (%s)" % (path, os.path.realpath(path)))
        return None
    with open(path, newline="") as h:
        return h.read().splitlines()


def parse_csv(ctx, rep, path, kind, arm):
    """(header dict, columns, rows[list of lists]) or None (refusal printed)."""
    lines = read_text_lines(ctx, rep, path)
    if lines is None:
        return None
    hdr = {}
    for ln in lines:
        if ln.startswith("#"):
            k, sep, v = ln[1:].lstrip().partition(":")
            if sep and k not in hdr:
                hdr[k.strip()] = v.strip()
    data = [ln for ln in lines if not ln.startswith("#")]
    if not data:
        rep.refuse("R-COUNT", "%s has no header row" % path)
        return None
    cols = next(csv.reader([data[0]]))
    rows = list(csv.reader(data[1:])) if len(data) > 1 else []
    if len(set(cols)) != len(cols):
        rep.refuse("R-SCHEMA", "%s has a duplicate column %s" % (path, sorted({c for c in cols if cols.count(c) > 1})))
        return None
    if kind is not None:
        check_schema(ctx, rep, path, kind, arm, cols)
    return hdr, cols, [r for r in rows if r]


def expected_columns(ctx, kind, arm):
    base = list(ctx.cols[kind])
    if kind in ("counters", "sensq") and arm in WITNESS_ARMS:
        return set(base) | set(WCOLS)
    return set(base)


def check_schema(ctx, rep, path, kind, arm, cols):
    want, have = expected_columns(ctx, kind, arm), set(cols)
    if have != want:
        miss, extra = sorted(want - have), sorted(have - want)
        rep.refuse("R-SCHEMA", "%s (%s, %s): column set differs from the frozen set; missing %s extra %s" % (
            path, kind, arm, miss[:6] + (["..."] if len(miss) > 6 else []), extra[:6] + (["..."] if len(extra) > 6 else [])))


# ------------------------------------------------------------------------------------------------------------------ R-PIN / R-PROV / R-PROTO
def parse_utc(s):
    return datetime.datetime.strptime(s, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc).timestamp()


def sysfs(n, leaf):
    try:
        return open("/sys/devices/system/cpu/cpu%d/topology/%s" % (n, leaf)).read().strip()
    except OSError:
        return None


def siblings(n):
    s = sysfs(n, "thread_siblings_list")
    out = set()
    for part in (s or "").split(","):
        if "-" in part:
            a, b = part.split("-")
            out |= set(range(int(a), int(b) + 1))
        elif part.strip().isdigit():
            out.add(int(part))
    return out


def check_pin_prov(ctx, rep, path, hdr, arm, proto):
    """R-PIN, R-PROV (and R-PROTO when proto) on the `# key: value` header of one store file."""
    b = ctx.bins[arm]
    for key, want in (("hven.pin.sha", b["hven_sha"]), ("hven.pin.compiler", b["compiler"]), ("harness.sha", HARNESS_SHA)):
        if not hdr.get(key):
            rep.refuse("R-PIN", "%s: header '# %s:' missing" % (path, key))
        elif hdr[key] != want:
            rep.refuse("R-PIN", "%s: %s %s != %s" % (path, key, hdr[key], want))
    lane = hdr.get("lane.binary.sha256")
    if not lane:
        rep.refuse("R-PIN", "%s: header '# lane.binary.sha256:' missing" % path)
    else:
        lane_hash = lane.partition("=")[2] or lane
        if lane_hash != b["lane_sha256"]:
            rep.refuse("R-PIN", "%s: lane.binary.sha256 %s != BINARIES %s" % (path, lane_hash, b["lane_sha256"]))
    for key in ("hven.pin.compiler", "host.name", "host.cpu", "generated.utc", "hven.pin.sha"):
        if key != "hven.pin.sha" and key != "hven.pin.compiler" and not hdr.get(key):
            rep.refuse("R-PROV", "%s: header '# %s:' missing or empty" % (path, key))
    if hdr.get("host.name") and hdr["host.name"] != ctx.host:
        rep.refuse("R-PROV", "%s: host.name %s != reading host %s" % (path, hdr["host.name"], ctx.host))
    if hdr.get("generated.utc"):
        try:
            if parse_utc(hdr["generated.utc"]) <= ctx.stage_time:
                rep.refuse("R-PROV", "%s: generated.utc %s is not later than the leg's stage-2 commit" % (path, hdr["generated.utc"]))
        except ValueError:
            rep.refuse("R-PROV", "%s: unparseable generated.utc %r" % (path, hdr["generated.utc"]))
    if proto:
        check_proto(rep, path, hdr)


def check_proto(rep, path, hdr):
    """R-PROTO.  co-run files carry the run.corun.* headers; serial (exclusive-tier) files carry none (see r3core docstring and the
    hand-back note: the spec text names only the co-run headers, and the NLP-46 store necessarily holds serial legs)."""
    if hdr.get("mkl.num_threads") != "1":
        rep.refuse("R-PROTO", "%s: mkl.num_threads %r != 1" % (path, hdr.get("mkl.num_threads")))
    mode = hdr.get("run.mode")
    if mode == "serial":
        return
    if mode != "co-run":
        rep.refuse("R-PROTO", "%s: run.mode %r is neither co-run nor serial" % (path, mode))
        return
    thr = hdr.get("run.corun.threads", "")
    if "MKL_NUM_THREADS=1" not in thr or "OMP_NUM_THREADS=1" not in thr:
        rep.refuse("R-PROTO", "%s: run.corun.threads lacks MKL_NUM_THREADS=1 / OMP_NUM_THREADS=1" % path)
    try:
        if int(hdr.get("run.corun.width", "x")) > 4:
            rep.refuse("R-PROTO", "%s: run.corun.width %s > 4" % (path, hdr["run.corun.width"]))
    except ValueError:
        rep.refuse("R-PROTO", "%s: run.corun.width missing or not an integer" % path)
    cm = hdr.get("run.corun.core_map", "")
    seen, cpus = set(), []
    for ent in [e for e in cm.split(",") if e.strip()]:
        m = re.fullmatch(r"pkg(\d+)/core(\d+)=cpu(\d+)", ent.strip())
        if not m:
            rep.refuse("R-PROTO", "%s: core_map entry %r is malformed" % (path, ent))
            continue
        pkg, core, cpu = (int(x) for x in m.groups())
        if sysfs(cpu, "physical_package_id") != str(pkg) or sysfs(cpu, "core_id") != str(core):
            rep.refuse("R-PROTO", "%s: core_map entry %s is not (package %d, core %d) in this host's sysfs" % (path, ent, pkg, core))
        if (pkg, core) in seen:
            rep.refuse("R-PROTO", "%s: core_map names (pkg%d, core%d) twice" % (path, pkg, core))
        seen.add((pkg, core))
        cpus.append(cpu)
    if not cpus:
        rep.refuse("R-PROTO", "%s: run.corun.core_map missing or empty" % path)
    for i, a in enumerate(cpus):
        for c in cpus[i + 1:]:
            if c in siblings(a):
                rep.refuse("R-PROTO", "%s: core_map names SMT siblings cpu%d and cpu%d" % (path, a, c))


# ------------------------------------------------------------------------------------------------------------------ names
def check_arm_dirs(ctx, rep, corpus):
    d = os.path.join(ctx.root, corpus)
    if not os.path.isdir(d):
        return
    for e in sorted(os.listdir(d)):
        if os.path.isdir(os.path.join(d, e)) and e not in ARMS_ALL:
            rep.refuse("R-NAMES", "%s/%s: arm directory name %r is not one of %s" % (corpus, e, e, "/".join(ARMS_ALL)))


# ------------------------------------------------------------------------------------------------------------------ corpus loader
def norm(s):
    return s.replace(SUF, "")


def int_ok(v):
    return re.fullmatch(r"-?\d+", v) is not None


def load_corpus_arm(ctx, rep, corpus, arm, counters=True, proto=True, results_only=False):
    """{normalized cell_id: dict(row, side, leaf)} of one arm of one corpus, with every per-file and per-row rule applied; None if
    the arm store is missing or holds no results file."""
    base = os.path.join(ctx.root, corpus, arm)
    legs = []
    if os.path.isdir(base):
        for dp, dn, fn in sorted(os.walk(base)):
            if "results.csv" in fn:
                legs.append(dp)
    if not legs:
        rep.refuse("R-COUNT", "%s/%s: missing or empty arm store" % (corpus, arm))
        return None
    cells, thrown, nerr, nrows = {}, set(), 0, 0
    for leaf in legs:
        rp = os.path.join(leaf, "results.csv")
        res = parse_csv(ctx, rep, rp, "results", arm)
        if res is None:
            continue
        hdr, cols, rows = res
        check_pin_prov(ctx, rep, rp, hdr, arm, proto)
        if getattr(ctx, "runmode", None) is not None and hdr.get("run.mode") != ctx.runmode:
            rep.refuse("RUNMODE", "%s: run.mode %r != the serial value %r recorded in L5-RUNMODE.txt" % (rp, hdr.get("run.mode"), ctx.runmode))
        skip = set()
        sp = os.path.join(leaf, "superseded.txt")
        if os.path.exists(sp):
            skip = {ln.strip() for ln in (read_text_lines(ctx, rep, sp) or []) if ln.strip()}
        ep = os.path.join(leaf, "solver_exceptions.csv")
        if os.path.exists(ep):
            lines = [ln for ln in (read_text_lines(ctx, rep, ep) or []) if not ln.startswith("#")]
            if len(lines) > 1:
                for r in list(csv.DictReader(lines)):
                    thrown.add(r.get("cell_id", "?"))
        side = {}
        cp = os.path.join(leaf, "counters-hven-sqp.csv")
        if counters and os.path.exists(cp):
            cr = parse_csv(ctx, rep, cp, "counters", arm)
            if cr is not None:
                chdr, ccols, crows = cr
                check_pin_prov(ctx, rep, cp, chdr, arm, proto)
                for r in crows:
                    if len(r) != len(ccols):
                        rep.refuse("R-COUNT", "%s: malformed row (%d fields, header has %d)" % (cp, len(r), len(ccols)))
                        continue
                    d = dict(zip(ccols, r))
                    for w in WCOLS:
                        if w in d and not int_ok(d[w]):
                            rep.refuse("R-COUNT", "%s: %s %s: non-integer %s=%r" % (cp, arm, d["cell_id"], w, d[w]))
                    side[norm(d["cell_id"])] = d
        for r in rows:
            if len(r) != len(cols):
                rep.refuse("R-COUNT", "%s: malformed row (%d fields, header has %d)" % (rp, len(r), len(cols)))
                continue
            d = dict(zip(cols, r))
            cid = norm(d["cell_id"])
            if d["cell_id"] in skip:
                continue
            nrows += 1
            oc = d.get("outcome", "")
            if oc not in OUTCOMES:
                rep.refuse("R-ERR", "%s %s %s: outcome %r is outside %s" % (corpus, arm, cid, oc, sorted(OUTCOMES)))
            if oc == "error":
                nerr += 1
                if d.get("status", "") in ("", "null"):
                    rep.refuse("R-ERR", "%s %s %s: error row with empty or null status" % (corpus, arm, cid))
                if d.get("iterations") in ("0", "", None) and d.get("eval_f") in ("0", "", None):
                    rep.diff("%s %s %s: void error row (0 iterations, 0 f-evaluations)" % (corpus, arm, cid), "R-ERR")
            elif d.get("status", "") == "":
                rep.refuse("R-COUNT", "%s: %s empty status (malformed row)" % (rp, cid))
            if cid in cells:
                rep.refuse("R-COUNT", "%s %s: cell %s measured twice" % (corpus, arm, cid))
            cells[cid] = dict(row=d, side=side.get(cid), leaf=leaf)
            if arm not in ("B8", "X8", "RD8", "RD8ON"):
                continue
            check_mode(ctx, rep, corpus, arm, leaf, d)
            if corpus == "L2W" and (d.get("budget_iters") != "2" or d.get("budget_wall_s") not in ("1200.0", "1200")):
                rep.refuse("BUDGET", "%s %s %s: budget_iters=%s budget_wall_s=%s (need 2 and 1200.0)" % (
                    corpus, arm, cid, d.get("budget_iters"), d.get("budget_wall_s")))
    for t in sorted(thrown):
        rep.diff("%s %s: solver exception on cell %s" % (corpus, arm, t), "R-ERR")
    print("ERRCOUNT %s %s errors=%d rows=%d" % (corpus, arm, nerr, nrows))
    if nrows and nerr == nrows:
        rep.refuse("R-ERR", "%s %s: 100%% of rows are outcome=error (harness exit 0 is never read alone)" % (corpus, arm))
    # option-off witness zero (RD8 is the only option-off arm that carries witness.* columns)
    if arm == "RD8":
        for cid, c in sorted(cells.items()):
            if c["side"] is not None:
                nz = [w for w in WCOLS if w in c["side"] and int_ok(c["side"][w]) and int(c["side"][w]) != 0]
                if nz:
                    rep.diff("%s %s %s: option-off row with non-zero %s" % (corpus, arm, cid, nz[:3]), "WITNESS-OFF")
    return cells


def check_mode(ctx, rep, corpus, arm, leaf, d):
    prob = d.get("problem", "?")
    cid = d["cell_id"]
    op = os.path.join(leaf, "options", "%s-hven-sqp.txt" % prob)
    lines = None
    if os.path.exists(op):
        lines = read_text_lines(ctx, rep, op)
    if lines is None:
        if not os.path.exists(op):
            rep.refuse("R-MODE", "%s %s %s: options dump %s is missing" % (corpus, arm, cid, op))
        return
    hits = [ln.strip() for ln in lines if ln.strip().startswith(OPT_KEY)]
    label = d.get("options_label", "")
    if arm in ("B8", "X8"):
        if hits:
            rep.refuse("R-MODE", "%s %s %s: options dump contains %s (absent on %s)" % (corpus, arm, cid, OPT_KEY, arm))
    else:
        want = "%s = %s" % (OPT_KEY, "true" if arm == "RD8ON" else "false")
        if hits != [want]:
            rep.refuse("R-MODE", "%s %s %s: options dump lines %s, need exactly [%r]" % (corpus, arm, cid, hits, want))
        if arm == "RD8ON" and not label.endswith(SUF):
            rep.refuse("R-MODE", "%s %s %s: options_label %r does not end in %s" % (corpus, arm, cid, label, SUF))
        if arm == "RD8" and label.endswith(SUF):
            rep.refuse("R-MODE", "%s %s %s: RD8 options_label carries the on-suffix" % (corpus, arm, cid))
    sv = d.get("set_version", "")
    dg = ctx.digests.get((arm, label, sv))
    if dg is None:
        rep.refuse("R-MODE", "%s %s %s: no OPTIONS-DIGESTS entry for (%s, %s, %s)" % (corpus, arm, cid, arm, label, sv))
    elif dg != d.get("options_digest"):
        rep.refuse("R-MODE", "%s %s %s: options_digest %s != OPTIONS-DIGESTS %s" % (corpus, arm, cid, d.get("options_digest"), dg))


def parse_corpora(rep, arg):
    out = []
    for c in arg.split(","):
        name, _, n = c.partition(":")
        if not n.isdigit():
            raise Stop("R-COUNT", "corpus argument %r is not name:count" % c)
        n = int(n)
        if name in CORPUS_COUNTS and n != CORPUS_COUNTS[name]:
            raise Stop("R-COUNT", "corpus %s must have %d cells (r3-2), argument says %d" % (name, CORPUS_COUNTS[name], n))
        if name not in CORPUS_COUNTS and name != "L2W":
            raise Stop("R-COUNT", "corpus %r is not one of %s or L2W" % (name, "/".join(CORPUS_COUNTS)))
        out.append((name, n))
    return out


def load_corpus(ctx, rep, corpus, want, arms, counters=True, proto=True):
    """{arm: cells} after R-COUNT (count, key-set equality).  None if any arm is missing."""
    check_arm_dirs(ctx, rep, corpus)
    tabs = {}
    for arm in arms:
        t = load_corpus_arm(ctx, rep, corpus, arm, counters=counters, proto=proto)
        if t is not None:
            tabs[arm] = t
            if len(t) != want:
                rep.refuse("R-COUNT", "%s/%s: %d cells, want %d" % (corpus, arm, len(t), want))
    if any(a not in tabs for a in arms):
        return None
    ks = {a: set(t) for a, t in tabs.items()}
    allk = set().union(*ks.values())
    for a in arms:
        if ks[a] != allk:
            rep.refuse("R-COUNT", "%s: arm %s lacks %d cells present on other arms (e.g. %s)" % (corpus, a, len(allk - ks[a]), sorted(allk - ks[a])[:2]))
    return tabs


# ------------------------------------------------------------------------------------------------------------------ comparison core
def load_xhash(xdir, arm):
    d = {}
    p = os.path.join(xdir, "xhash-%s.csv" % arm)
    if os.path.exists(p):
        for ln in open(p):
            ln = ln.rstrip("\n")
            if not ln:
                continue
            pr, rest = ln.split(",", 1)
            lab, h = rest.rsplit(",", 1)
            d[(pr, norm(lab))] = h
    return d


def try_bench(bench):
    """Informational near-ulp verdict support (never used to pass)."""
    try:
        sys.path.insert(0, os.path.join(bench, "schema"))
        import columns as schema  # noqa
        import compare as sc  # noqa
        return {c.name: c.klass for c in schema.COLUMNS}, sc
    except Exception:
        return {}, None


def compare_corpus(ctx, rep, corpus, tabs, base, arms, xh, bench_info, stats):
    """R-EXCLUDE byte comparison of `arms` against `base` on every cell, with the r3-9 dnf_wall rule."""
    klass, sc = bench_info
    cids = sorted(tabs[base])
    nr, compared, diffs0 = [], 0, rep.diffs
    allarms = [base] + list(arms)
    for cid in cids:
        recs = {a: tabs[a][cid] for a in allarms}
        wall = {a: recs[a]["row"].get("outcome") == "dnf_wall" for a in allarms}
        has_side = {a: recs[a]["side"] is not None for a in allarms}
        if all(wall.values()) and not any(has_side.values()):
            sts = {a: (recs[a]["row"].get("status"), recs[a]["row"].get("outcome")) for a in allarms}
            if len(set(sts.values())) != 1:
                rep.diff("%s %s NOT-REACHED rows disagree on status/outcome %s" % (corpus, cid, sts))
            else:
                nr.append(cid)
            continue
        if any(wall.values()):
            if any(has_side.values()):
                rep.diff("%s %s counters row on some arms only %s with dnf_wall rows" % (corpus, cid, has_side))
            else:
                rep.diff("%s %s dnf_wall on %s only (wall-dependent; re-run ALONE under box-lane --exclusive before calling it a deviation)" % (
                    corpus, cid, [a for a in allarms if wall[a]]))
            continue
        if len(set(has_side.values())) != 1 or not all(has_side.values()):
            rep.diff("%s %s counters row on some arms only %s" % (corpus, cid, has_side))
            continue
        compared += 1
        ra, sa = recs[base]["row"], recs[base]["side"]
        for arm in arms:
            rb, sb = recs[arm]["row"], recs[arm]["side"]
            for col in sorted(set(ra) | set(rb)):
                if col in RES_EXCLUDE:
                    continue
                va, vb = ra.get(col), rb.get(col)
                if col == "cell_id":
                    va, vb = norm(va), norm(vb)
                if va != vb:
                    g = klass.get(col) == "measure" and sc is not None and sc.measures_agree(va, vb)
                    rep.diff("%s %s %s row.%s %s != %s%s" % (corpus, cid, arm, col, va, vb, "  [near-ulp gate would agree]" if g else ""))
            for col in sorted(set(sa) | set(sb)):
                if col.startswith("witness."):
                    continue
                va, vb = sa.get(col), sb.get(col)
                if col == "cell_id":
                    va, vb = norm(va), norm(vb)
                if va != vb:
                    rep.diff("%s %s %s side.%s %s != %s" % (corpus, cid, arm, col, va, vb))
            k = (ra["problem"], norm(ra["options_label"]))
            if k not in xh[base] or k not in xh[arm]:
                rep.diff("%s %s %s x hash missing (%s)" % (corpus, cid, arm, [a for a in (base, arm) if k not in xh[a]]))
            elif xh[base][k] != xh[arm][k]:
                rep.diff("%s %s %s x_hash %s != %s" % (corpus, cid, arm, xh[base][k], xh[arm][k]))
    stats["cells"] += len(cids)
    stats["compared"] += compared
    stats["not_reached"] += len(nr)
    print("CORPUS %s: cells=%d compared=%d NOT-REACHED=%d differences=%d" % (corpus, len(cids), compared, len(nr), rep.diffs - diffs0))
    if nr:
        print("NOT-REACHED %s (dnf_wall on every arm, no counters row on any arm; compared on status/outcome only, NOT counted toward the pass): %s" % (corpus, " ".join(nr)))
    return nr


# ------------------------------------------------------------------------------------------------------------------ L3 rules
def l3_checks(rep, corpus, cid, v):
    """(b)-(d) on one RD8ON counters row; v = {witness name: int}."""
    reads = v["witness_reads"]
    part = sum(v[c] for c in TIER11) + v["witness_contract_errors"]
    if part != reads:
        rep.diff("%s %s identity (b): tiers %d + contract_errors %d != reads %d" % (
            corpus, cid, part - v["witness_contract_errors"], v["witness_contract_errors"], reads), "L3-ID")
    if v["witness_contract_errors"] != 0:
        rep.diff("%s %s identity (c): witness_contract_errors = %d" % (corpus, cid, v["witness_contract_errors"]), "L3-ID")
    if v["witness_exit_data_half_refusals"] > reads - v["witness_contract_errors"]:
        rep.diff("%s %s identity (d): exit_data_half_refusals %d > reads %d - contract_errors %d" % (
            corpus, cid, v["witness_exit_data_half_refusals"], reads, v["witness_contract_errors"]), "L3-ID")


def witness_ints(rep, where, d):
    out = {}
    for w in WITNESS:
        v = d.get("witness." + w)
        if v is None or not int_ok(v):
            rep.refuse("R-COUNT", "%s: witness.%s is %r (not an integer)" % (where, w, v))
            return None
        out[w] = int(v)
    return out


# ------------------------------------------------------------------------------------------------------------------ SENS-Q
def sensq_dir(ctx):
    return os.path.join(ctx.root, "sensq")


def load_sensq(ctx, rep, arm, proto_prov=True):
    """{(file, algebra): row dict} of one arm's SENS-Q CSV with R-PIN/R-PROV (from .prov), R-SCHEMA, R-MODE, R-COUNT, CELL_FAIL."""
    d = sensq_dir(ctx)
    csvp, provp, logp = (os.path.join(d, arm + e) for e in (".csv", ".prov", ".log"))
    if not os.path.exists(csvp):
        rep.refuse("R-COUNT", "sensq/%s.csv is missing" % arm)
        return None
    res = parse_csv(ctx, rep, csvp, "sensq", arm)
    if res is None:
        return None
    _, cols, rows = res
    if not rows:
        rep.refuse("R-COUNT", "sensq/%s.csv holds no rows (empty arm store)" % arm)
        return None
    b = ctx.bins[arm]
    # .prov : R-PIN / R-PROV / protocol
    if not os.path.exists(provp):
        rep.refuse("R-MODE", "sensq/%s.prov is missing (the arm's pin/provenance binding file, R-PIN/R-PROV)" % arm)
    else:
        pl = read_text_lines(ctx, rep, provp) or []
        pv = {}
        for ln in pl:
            k, sep, v = ln.lstrip("# ").partition(":")
            if sep and k.strip() not in pv:
                pv[k.strip()] = v.strip()
        for key, want in (("hven.pin.sha", b["hven_sha"]), ("grid.binary.sha256", b["grid_sha256"]), ("hven.pin.compiler", b["compiler"])):
            if not pv.get(key):
                rep.refuse("R-PIN", "%s: field %s missing" % (provp, key))
            elif pv[key] != want:
                rep.refuse("R-PIN", "%s: %s %s != BINARIES %s" % (provp, key, pv[key], want))
        for key in ("host.name", "host.cpu", "generated.utc", "mkl.num_threads", "omp.num_threads"):
            if not pv.get(key):
                rep.refuse("R-PROV", "%s: field %s missing or empty" % (provp, key))
        if pv.get("host.name") and pv["host.name"] != ctx.host:
            rep.refuse("R-PROV", "%s: host.name %s != reading host %s" % (provp, pv["host.name"], ctx.host))
        if pv.get("generated.utc"):
            try:
                if parse_utc(pv["generated.utc"]) <= ctx.stage_time:
                    rep.refuse("R-PROV", "%s: generated.utc %s is not later than the leg's stage-2 commit" % (provp, pv["generated.utc"]))
            except ValueError:
                rep.refuse("R-PROV", "%s: unparseable generated.utc" % provp)
        for key in ("mkl.num_threads", "omp.num_threads"):
            if pv.get(key) and pv[key] != "1":
                rep.refuse("R-PROTO", "%s: %s %s != 1" % (provp, key, pv[key]))
    if not os.path.exists(logp):
        rep.refuse("R-PROV", "sensq/%s.log is missing (CELL_FAIL lines cannot be checked)" % arm)
    else:
        for ln in read_text_lines(ctx, rep, logp) or []:
            if "CELL_FAIL" in ln:
                rep.diff("%s: %s" % (arm, ln.strip()), "CELL_FAIL")
    out = {}
    want_mode = {"B8": "absent", "X8": "absent", "RD8": "0", "RD8ON": "1"}[arm]
    for r in rows:
        if len(r) != len(cols):
            rep.refuse("R-COUNT", "sensq/%s.csv: malformed row (%d fields, header has %d)" % (arm, len(r), len(cols)))
            continue
        d_ = dict(zip(cols, r))
        k = (d_["file"], d_["algebra"])
        if k in out:
            rep.refuse("R-COUNT", "sensq/%s.csv: duplicate row %s" % (arm, k))
        out[k] = d_
        for c, v in d_.items():
            if c in SENSQ_NONINT or c.startswith(SENSQ_NONINT_PREFIX):
                continue
            if not int_ok(v):
                rep.refuse("R-COUNT", "sensq/%s.csv %s: non-integer counter %s=%r" % (arm, k, c, v))
        if d_.get("grid_witness_mode") != want_mode:
            rep.refuse("R-MODE", "sensq/%s.csv %s: grid_witness_mode %r, need %r on %s" % (arm, k, d_.get("grid_witness_mode"), want_mode, arm))
        if d_.get("grid_hven_pin_sha") != b["hven_sha"]:
            rep.refuse("R-MODE", "sensq/%s.csv %s: grid_hven_pin_sha %r != arm SHA %s" % (arm, k, d_.get("grid_hven_pin_sha"), b["hven_sha"]))
    if len(out) != SENSQ_ROWS:
        rep.refuse("R-COUNT", "sensq/%s.csv: %d rows, want %d" % (arm, len(out), SENSQ_ROWS))
    if arm == "RD8":
        for k, r in sorted(out.items()):
            nz = [w for w in WCOLS if w in r and int_ok(r[w]) and int(r[w]) != 0]
            if nz:
                rep.diff("sensq %s %s: option-off row with non-zero %s" % (arm, k, nz[:3]), "WITNESS-OFF")
    return out


def check_sensq_names(ctx, rep):
    d = sensq_dir(ctx)
    if os.path.isdir(d):
        for e in sorted(os.listdir(d)):
            stem, ext = os.path.splitext(e)
            if ext in (".csv", ".prov", ".log") and stem not in ARMS_ALL:
                rep.refuse("R-NAMES", "sensq/%s: arm name %r is not one of %s" % (e, stem, "/".join(ARMS_ALL)))
