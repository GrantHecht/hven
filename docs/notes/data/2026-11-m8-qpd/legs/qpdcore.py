#!/usr/bin/env python3
# QPD I-3 shared core (DECLARATION-QPD D-6 I-3 `legs/qpdcore.py`; D-6.1 reader rules; C739 rulings 2, 6) for runcells2 `.row`
# sets with their I-25 RUN.prov.  Written once; I-19 and every later runcells2 reader import it (no reader keeps its own copy).
# Where the kit implements a rule for its own artifacts its code is used: the `.row` parser (hvb.store.artifact.parse_row_file,
# the rows-artifact syntax), the interpreter/kit identity (hvb.guard.self.kit_identity); the measure gate is the harness's own
# schema/compare.py `measures_agree`, imported from the harness checkout at its pinned sha (D-6.1 R-MEASURE), applied to the
# measure keys of legs/MEASURE-COLUMNS.txt only (C741 ruling 1; the file re-derived from the harness on every read).
#
# Rules applied to one runcells2 sub-run (<out>/<profile>/ of I-25), in the D-6.1 processing order, each failure a Stop with
# its rule token first and the D-6.1 rc:
#   1 R-ROOT, R-NAMES (closed binary ids; problem names through I-26 legs/holdout_check.py --rows), R-PIN (production or
#     diagnostic, D-2.4: record line, pin, lane sha256, stale pin, DIAG-STAMP, DIAG-IN-PROD, the diag tree re-derived from the
#     committed patch blobs in a throwaway worktree, flags equal to the base arm's, DIAG-SCHEMA), R-PROV, R-PROTO with
#     ENV-PROFILE (D-2.4.1);  2 R-SCHEMA (COLUMNS-QB-row.txt exactly; diag rows add nothing);  3 PARSE;  4 REL-RES (COUNT);
#   5 R-ERR (wall analogue = no CELL_END + runcells2's timeout record `done <task> rc=124`);  6 REL-CNT.
# Step 8 R-WALL and the I-21 mapping are `classify` / `substitute`; `filtered_view` builds the C739-ruling-6 view (a walled
# cell's partial .diag excluded; a replacing solo re-run in place of the co-run cell, journalled) and records it by sha256.
# CLI (the I-3 reading of `.row` sets; used for the P18 observation, D-5.1):
#   qpdcore.py rows --leg LEG --run RUN --root ROOT --stage2 SHA SUBRUN...      every rule above on each sub-run
#   qpdcore.py p18 --root ROOT --rerun-root RR --stage2 SHA --corun SUBRUN      the D-5.1 P18 resolution test
#   qpdcore.py rself --rel REL --path PATH --leg LEG                             leg-scoped R-SELF for the shell shims
# R-SELF is LEG-SCOPED (settler ruling 2026-12-03, INTERPRETATIONS-QPD I-RSELF-LEG): an INSTRUMENTS.txt line carries
# `<blob> <path>` and exactly one `legs={L1,L2,...}` token; R-SELF for (path, leg) takes the lines naming the path, refuses any
# of them without exactly one legs={} token, and needs exactly one line whose leg set contains the leg, with the file's blob
# (none, two or more, or another blob: rc 2 R-SELF).  The core checks its own line for the same leg.
import datetime, glob, hashlib, json, os, re, shutil, subprocess, sys, tempfile

LEGS = os.path.dirname(os.path.abspath(__file__))
ROUND = os.path.dirname(LEGS)
REPO_SUB = "docs/notes/data/2026-11-m8-qpd"
INSTR = os.path.join(ROUND, "INSTRUMENTS.txt")
SELF_REL = "legs/qpdcore.py"
EXTRA = os.path.join(LEGS, "lbuild", "BINARIES-extra.txt")
COLUMNS = os.path.join(LEGS, "COLUMNS-QB-row.txt")
DIAGCOLS = os.path.join(LEGS, "diag", "DIAG-COLUMNS.txt")
MEASURECOLS = os.path.join(LEGS, "MEASURE-COLUMNS.txt")
TOPO = os.path.join(LEGS, "TOPOLOGY.txt")
ROSTER = os.path.join(ROUND, "tools", "tasks_pdiv26.tsv")
ROSTER_BLOB = "d214416a660b71e1d1bdba2c3277adfcf6f9a220"
HARNESS = "/home/ghecht/Projects/hven-bench-qpdr-i19"
HARNESS_SHA = "56fa03fdf40acb38275f0a46058ddbd2da925f0e"
HVEN_REPO = os.environ.get("HVEN_REPO", os.path.expanduser("~/Projects/hven"))
STORE_BINARIES = "stores/2026-12-qpd/BINARIES.json"          # under $HVB_DATA: the round store's arm builds (QB's declare sha)
PDIV6_PATCHES = ("a70c79e34", "1b3b5e06d", "c3b4b8f1d", "964ea80ec", "10f0b4699", "fd8fb73f7")
# D-2.4.1 closed lists, copied from the frozen table
DIAG_COLUMNS_PDIV6 = ("side.backend_solves_detector", "side.backend_solve_rhs_detector", "side.backend_solve_refine_detector")
PROFILES_PDIV6 = ("PDIV-DIAG", "PDIV-DIAG-SEED-1", "PDIV-DIAG-SEED-2", "PDIV-SEEDONLY-1", "PDIV-SEEDONLY-2")
DIAG_IDS = ("Q0+reach-r2", "QP+reach-r2", "QB+pdiv6", "QP+pdiv6", "QmA+pdiv6", "QmB+pdiv6", "QmC+pdiv6", "QmD+pdiv6")
ARMS = ("QB", "Q0", "QP", "QmA", "QmB", "QmC", "QmD")
REFUSED_NAMES = ("R", "R'", "H0", "QPD", "PRIMARY", "OFF", "-R1a", "-R1b", "-R1c", "-R1d", "QPD-P", "QX", "B8", "QPC", "QPC-C1", "QPC-C2")
# D-2.4.1 profile expansion (the HVEN_* list exactly; <sub> = the sub-run directory, <task> = the task name)
PROFILE_ENV = {
    "PROD-R": ("HVEN_PDIV_LOG=", "HVEN_PDIV_VEC="),
    "PDIV-DIAG": ("HVEN_PDIV_LOG=<sub>/<task>.diag", "HVEN_PDIV_VEC=<sub>/<task>.vec"),
    "PDIV-DIAG-SEED-1": ("HVEN_PDIV_LOG=<sub>/<task>.diag", "HVEN_PDIV_VEC=<sub>/<task>.vec", "HVEN_PDIV_X0_SEED=1"),
    "PDIV-DIAG-SEED-2": ("HVEN_PDIV_LOG=<sub>/<task>.diag", "HVEN_PDIV_VEC=<sub>/<task>.vec", "HVEN_PDIV_X0_SEED=2"),
    "PDIV-SEEDONLY-1": ("HVEN_PDIV_LOG=", "HVEN_PDIV_VEC=", "HVEN_PDIV_X0_SEED=1"),
    "PDIV-SEEDONLY-2": ("HVEN_PDIV_LOG=", "HVEN_PDIV_VEC=", "HVEN_PDIV_X0_SEED=2"),
}
# (leg, run, binary, member) -> profile: D-2.4.1 with r4-2's run names; PREFLIGHT / P18 / REHEARSAL as I-25's leg table
def allowed_profile(leg, run, binary, member):
    g1b = {("g1b", "QB+pdiv6", "H0"): "PDIV-DIAG", ("g1b", "QB+pdiv6", "P"): "PDIV-DIAG",
           ("g1b", "QB+pdiv6", "X1"): "PDIV-DIAG-SEED-1", ("g1b", "QB+pdiv6", "X2"): "PDIV-DIAG-SEED-2",
           ("g1bR", "QB", "H0"): "PROD-R", ("g1bR", "QB", "P"): "PROD-R",
           ("g1bS", "QB+pdiv6", "X1"): "PDIV-SEEDONLY-1", ("g1bS", "QB+pdiv6", "X2"): "PDIV-SEEDONLY-2"}
    if leg in ("G1-B", "REHEARSAL"):
        return g1b.get((run, binary, member))
    if leg == "PREFLIGHT" and run == "health":
        return {("QB", "H0"): "PROD-R", ("QB", "P"): "PROD-R", ("QB+pdiv6", "H0"): "PDIV-DIAG", ("QB+pdiv6", "P"): "PDIV-DIAG",
                ("QB+pdiv6", "X1"): "PDIV-DIAG-SEED-1", ("QB+pdiv6", "X2"): "PDIV-DIAG-SEED-2"}.get((binary, member))
    if leg == "P18" and run == "p18":
        return {("QB", "H0"): "PROD-R", ("QB", "P"): "PROD-R"}.get((binary, member))
    return None
LEG_WALLS = {"G1-B": (3600,), "REHEARSAL": (600,), "PREFLIGHT": (3600,), "P18": (1, 3600)}   # C739 ruling 4; I-25 table
OUTCOMES = ("optimal", "infeasible", "dnf_budget", "dnf_wall", "error")
INT_KEYS = ("iterations", "factorizations", "eval_f", "eval_g", "eval_jac", "eval_hess")
ECHO = ("problem_set", "problem", "options_label")


class Stop(Exception):
    def __init__(self, token, msg, rc=2):
        super().__init__(f"{token} {msg}"); self.token, self.msg, self.rc = token, msg, rc


def git_blob(path):
    data = open(path, "rb").read()
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def sha256f(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def utcnow():
    return datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def parse_utc(s):
    return datetime.datetime.strptime(s, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=datetime.timezone.utc)


def step(name, msg=""):
    print(f"STEP {name}{(' ' + msg) if msg else ''}", flush=True)


# ------------------------------------------------------------------------------------------------ identity (R-SELF, INTERP, KIT)
def _instr_text(instr=INSTR):
    try:
        return open(instr).read()
    except OSError:
        raise Stop("R-SELF", f"no INSTRUMENTS.txt at {instr}")


LEG_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9-]*\Z")
LEGSET = re.compile(r"\blegs=\{([^}]*)\}")


def instrument_lines(rel, itext):
    """[(blob, [leg-set strings], line)] of every INSTRUMENTS.txt line naming `<40-hex blob> <rel>`."""
    pat = re.compile(r"(?<![0-9a-f])([0-9a-f]{40}) " + re.escape(rel) + r"(?=[\s|,;)]|$)")
    out = []
    for ln in itext.splitlines():
        m = pat.search(ln)
        if m:
            out.append((m.group(1), LEGSET.findall(ln), ln))
    return out


def self_check(rel, path, leg, instr=INSTR):
    """Leg-scoped R-SELF (I-RSELF-LEG): exactly one INSTRUMENTS.txt line for `rel` whose legs={...} set contains `leg`,
    carrying `path`'s blob; every line naming `rel` must carry exactly one legs={...} token."""
    if not isinstance(leg, str) or not LEG_NAME.match(leg):
        raise Stop("R-SELF", f"no valid leg given for the leg-scoped R-SELF of {rel} ({leg!r})")
    blob = git_blob(path)
    lines = instrument_lines(rel, _instr_text(instr))
    if not lines:
        raise Stop("R-SELF", f"INSTRUMENTS.txt has no blob line for {rel}")
    for b, sets, _ln in lines:
        if len(sets) != 1:
            raise Stop("R-SELF", f"an INSTRUMENTS.txt line for {rel} (blob {b}) carries {len(sets)} legs={{...}} tokens "
                                 f"(need exactly 1: an unscoped line is refused)")
    cover = [(b, sets[0]) for b, sets, _ln in lines if leg in [x.strip() for x in sets[0].split(",")]]
    if not cover:
        raise Stop("R-SELF", f"no INSTRUMENTS.txt line for {rel} covers leg {leg} (lines: "
                             + "; ".join(f"{b[:12]} legs={{{s[0]}}}" for b, s, _ in lines) + ")")
    if len(cover) > 1:
        raise Stop("R-SELF", f"{len(cover)} INSTRUMENTS.txt lines for {rel} cover leg {leg} (blobs "
                             + ", ".join(b[:12] for b, _ in cover) + "): ambiguous")
    if cover[0][0] != blob:
        raise Stop("R-SELF", f"{rel} blob {blob} != {cover[0][0]}, the INSTRUMENTS.txt line for leg {leg} (legs={{{cover[0][1]}}})")
    return blob


def start(rel, path, argv, *, leg):
    """Every reader's first lines: INSTRUMENT, STAMP, R-SELF of the reader and of this core (both scoped to `leg`), INTERP,
    KIT.  Returns kit info."""
    blob = git_blob(path)
    print(f"INSTRUMENT {rel} blob {blob}")
    print(f"STAMP host={os.uname().nodename} utc={utcnow()} python={sys.executable} leg={leg} argv={' '.join(argv)}", flush=True)
    step("R-SELF")
    self_check(rel, path, leg)
    core = self_check(SELF_REL, os.path.abspath(__file__), leg)
    print(f"R-SELF {rel} {blob} ok for leg {leg}; {SELF_REL} {core} ok for leg {leg}")
    itext = _instr_text()
    hvb_data = os.environ.get("HVB_DATA", "")
    m = re.search(r"kit-p5\.pip-freeze\.txt, sha256 ([0-9a-f]{64})", itext)
    pv = re.search(r"\), Python (\d+\.\d+\.\d+), created", itext)
    if not hvb_data or not m or not pv:
        raise Stop("INTERP", "HVB_DATA unset or INSTRUMENTS.txt carries no interpreter pin")
    pin_py = os.path.join(hvb_data, "venvs", "kit-p5", "bin", "python")
    if os.path.abspath(sys.executable) != os.path.abspath(pin_py) or sys.version.split()[0] != pv.group(1):
        raise Stop("INTERP", f"interpreter {sys.executable} {sys.version.split()[0]} is not the pinned {pin_py} {pv.group(1)}")
    freeze = subprocess.run([sys.executable, "-m", "pip", "freeze"], capture_output=True).stdout
    if hashlib.sha256(freeze).hexdigest() != m.group(1):
        raise Stop("INTERP", f"live pip freeze sha256 {hashlib.sha256(freeze).hexdigest()} != pinned {m.group(1)}")
    print(f"INTERP python={sys.executable} version={pv.group(1)} freeze_sha256={m.group(1)}")
    kt = re.search(r"KIT-TREE ([0-9a-f]{40})", itext)
    kexp = re.search(r"read-only export: \$HVB_DATA/(kits/[^/\s]+)/", itext)
    if not kt or not kexp:
        raise Stop("KIT", "INSTRUMENTS.txt names no KIT-TREE / export")
    kit_root = os.path.join(hvb_data, kexp.group(1))
    if kit_root not in sys.path:
        sys.path.insert(0, kit_root)
    try:
        from pathlib import Path
        from hvb.guard.self import kit_identity
        import hvb.store.artifact as kit_artifact
        kid = kit_identity(Path(kit_root))
    except Exception as exc:
        raise Stop("KIT", f"kit export {kit_root}: {type(exc).__name__}: {exc}")
    if not os.path.abspath(kit_artifact.__file__).startswith(os.path.abspath(kit_root) + os.sep) or kid.tree != kt.group(1) or kid.dirty:
        raise Stop("KIT", f"kit {kit_artifact.__file__} tree {kid.tree} dirty={kid.dirty} != pinned export {kit_root} {kt.group(1)}")
    print(f"KIT version={kid.version} tree={kid.tree} export={kit_root}", flush=True)
    return {"blob": blob, "core_blob": core, "kit_tree": kid.tree, "kit_root": kit_root, "hvb_data": hvb_data}


def measures_agree(mfile=MEASURECOLS, columns=COLUMNS):
    """The harness's own gate (schema/compare.py at the pinned i19 sha), imported, never re-implemented (D-6.1 R-MEASURE),
    and the .row measure key set: legs/MEASURE-COLUMNS.txt (C741 ruling 1), which must equal its re-derivation from the
    harness's schema/columns.py (klass measure) and schema/side_columns.py MEASURE_COLUMNS (members whose `side.<name>` is a
    COLUMNS-QB-row.txt key).  Returns (gate, frozenset of .row measure keys)."""
    head = subprocess.run(["git", "-C", HARNESS, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if head != HARNESS_SHA:
        raise Stop("R-MEASURE", f"harness {HARNESS} at {head}, not {HARNESS_SHA}")
    sd = os.path.join(HARNESS, "schema")
    if subprocess.run(["git", "-C", HARNESS, "diff", "--quiet", HARNESS_SHA, "--", "schema/columns.py", "schema/side_columns.py",
                       "schema/compare.py"]).returncode != 0:
        raise Stop("R-MEASURE", f"harness schema/columns.py, side_columns.py or compare.py differ from {HARNESS_SHA}")
    if sd not in sys.path:
        sys.path.insert(0, sd)
    import compare as harness_compare       # noqa: E402  (schema/compare.py; it fixes its own path)
    import side_columns as harness_side     # noqa: E402
    import columns as harness_columns       # noqa: E402
    for mod in (harness_compare, harness_side, harness_columns):
        if os.path.dirname(os.path.abspath(mod.__file__)) != os.path.abspath(sd):
            raise Stop("R-MEASURE", f"{mod.__name__} imported from {mod.__file__}, not the harness")
    try:
        lines = [l.rstrip("\n").split("\t") for l in open(mfile) if l.strip() and not l.startswith("#")]
    except OSError:
        raise Stop("R-MEASURE", f"no {mfile}")
    if any(len(t) != 2 or t[0] not in ("results", "side") for t in lines):
        raise Stop("R-MEASURE", f"{mfile}: a line is not `results|side<TAB>name`")
    row = {l.strip() for l in open(columns) if l.strip()}
    derived = [["results", c.name] for c in harness_columns.COLUMNS if c.klass == "measure"] + \
              [["side", n] for n in sorted(harness_side.MEASURE_COLUMNS) if "side." + n in row]
    if lines != derived:
        raise Stop("R-MEASURE", f"legs/MEASURE-COLUMNS.txt {lines} != its re-derivation from the harness {derived}")
    keys = frozenset(n if kind == "results" else "side." + n for kind, n in lines)
    if not keys or not keys <= row:
        raise Stop("R-MEASURE", f"measure keys {sorted(keys - row)} are not COLUMNS-QB-row.txt keys (or the set is empty)")
    print(f"R-MEASURE {len(keys)} measure keys from legs/MEASURE-COLUMNS.txt (sha256 {sha256f(mfile)}) = the harness re-derivation", flush=True)
    return harness_compare.measures_agree, keys


def is_measure_key(key, measure_keys):
    return key in measure_keys


# ------------------------------------------------------------------------------------------------ records (BINARIES)
def load_records(extra=EXTRA):
    """legs/lbuild/BINARIES-extra.txt: `declare` / `diag` lines (TAB-separated key=value; `D:<name>=<value>` -D entries)."""
    if not os.path.isfile(extra):
        raise Stop("R-PIN", f"BINARIES record file {extra} is missing")
    recs = {}
    for n, line in enumerate(open(extra), 1):
        if not line.strip():
            continue
        parts = line.rstrip("\n").split("\t")
        kind, kv, dset = parts[0], {}, {}
        for p in parts[1:]:
            k, eq, v = p.partition("=")
            if not eq:
                raise Stop("R-PIN", f"{extra}:{n}: field {p!r} is not key=value")
            if k.startswith("D:"):
                dset[k[2:]] = v
            elif k in kv:
                raise Stop("R-PIN", f"{extra}:{n}: field {k} twice")
            else:
                kv[k] = v
        kv["_D"], kv["_kind"], kv["_line"] = dset, kind, n
        if kind == "declare":
            key = ("declare", kv.get("arm"), kv.get("lane"))
        elif kind == "diag":
            key = ("diag", kv.get("diag_id"), "i19")
        else:
            raise Stop("R-PIN", f"{extra}:{n}: unknown record kind {kind}")
        if key in recs:
            raise Stop("R-PIN", f"{extra}:{n}: a second record for {key}")
        recs[key] = kv
    return recs


def _norm_flags(rec):
    pre = rec.get("prefix", "")
    bdir = os.path.dirname(pre)
    sha = rec.get("derived_commit") or rec.get("hven_sha", "")
    out = {}
    for k, v in rec["_D"].items():
        v = v.replace(bdir + "/install", "@INSTALL@").replace(bdir + "/lanesrc", "@KIT@").replace(bdir + "/src", "@SRC@")
        out[k] = v.replace(sha, "@SHA@") if sha else v
    return (rec.get("recipe"), rec.get("build_type"), rec.get("compiler"), tuple(sorted(out.items())))


def qb_store_sha(hvb_data):
    p = os.path.join(hvb_data, STORE_BINARIES)
    try:
        return json.load(open(p))["QB"]
    except Exception as exc:
        raise Stop("R-PIN", f"cannot read QB from the round store's BINARIES.json {p}: {exc}")


def check_declare(rec, hvb_data):
    """D-6.1 R-PIN BINARIES-line rules for the QB lane=i19 declare line."""
    qb = qb_store_sha(hvb_data)
    if rec.get("build_type") != "Release":
        raise Stop("R-PIN", f"declare {rec.get('arm')}: CMAKE_BUILD_TYPE {rec.get('build_type')} (must be Release)")
    if rec.get("hven_sha") != qb["hven_sha"] or rec.get("base") != qb["hven_sha"]:
        raise Stop("R-PIN", f"declare {rec.get('arm')}: sha/base {rec.get('hven_sha')}/{rec.get('base')} != QB {qb['hven_sha']}")
    bj = os.path.join(hvb_data, "builds", qb["build_id"], "BUILD.json")
    try:
        qbb = json.load(open(bj))
    except Exception as exc:
        raise Stop("R-PIN", f"QB's corpus BUILD.json {bj}: {exc}")
    if rec.get("compiler") != qbb["compiler"] or rec.get("recipe") != f"{qbb['recipe']['id']}:{qbb['recipe']['sha256']}":
        raise Stop("R-PIN", f"declare QB lane=i19: compiler/recipe differ from QB's corpus build ({qbb['compiler']}, {qbb['recipe']['sha256']})")
    if rec.get("lib_closure_sha256") != qbb["lib_closure_sha256"]:
        raise Stop("R-PIN", f"declare QB lane=i19: library closure {rec.get('lib_closure_sha256')} != QB's {qbb['lib_closure_sha256']}")


def check_diag(rec, base, hvb_data, legs=LEGS):
    """D-2.4 R-PIN for a diag line (and I-1 --diag's schema checks): closed lists, base sha, patch blobs, the tree re-derived in a
    throwaway worktree, flags equal to the base arm's.  Returns the re-derived tree."""
    did = rec.get("diag_id")
    if did not in DIAG_IDS:
        raise Stop("R-NAMES", f"diag id {did} is not one of {', '.join(DIAG_IDS)}")
    if did != "QB+pdiv6":
        raise Stop("R-PIN", f"diag id {did} has no declared patch list at this blob")
    cols = tuple(c for c in rec.get("diag_columns", "").split(",") if c)
    if cols != DIAG_COLUMNS_PDIV6:
        raise Stop("DIAG-SCHEMA", f"diag {did}: diag_columns {list(cols)} != the D-2.4.1 closed list {list(DIAG_COLUMNS_PDIV6)}")
    try:
        dfile = tuple(l.strip() for l in open(DIAGCOLS) if l.strip())
    except OSError:
        raise Stop("DIAG-SCHEMA", f"{DIAGCOLS} is missing")
    if dfile != DIAG_COLUMNS_PDIV6:
        raise Stop("DIAG-SCHEMA", f"legs/diag/DIAG-COLUMNS.txt {list(dfile)} != the D-2.4.1 closed list")
    profs = tuple(p for p in rec.get("env_profiles", "").split(",") if p)
    if profs != PROFILES_PDIV6:
        raise Stop("DIAG-SCHEMA", f"diag {did}: env_profiles {list(profs)} != the D-2.4.1 closed list {list(PROFILES_PDIV6)}")
    if rec.get("base_arm") != "QB" or rec.get("base_sha") != base.get("hven_sha"):
        raise Stop("R-PIN", f"diag {did}: base {rec.get('base_arm')} {rec.get('base_sha')} != QB's declare sha {base.get('hven_sha')}")
    pats = [p for p in rec.get("patches", "").split(",") if p]
    if len(pats) != len(PDIV6_PATCHES):
        raise Stop("R-PIN", f"diag {did}: {len(pats)} patches recorded, D-2.4 lists {len(PDIV6_PATCHES)}")
    files = []
    for i, (p, c) in enumerate(zip(pats, PDIV6_PATCHES), 1):
        path, blob, s256 = (p.split(":") + ["", ""])[:3]
        if path != f"legs/diag/pdiv-{i}-{c}.patch":
            raise Stop("R-PIN", f"diag {did}: patch {i} is {path}, D-2.4's order needs legs/diag/pdiv-{i}-{c}.patch")
        full = os.path.join(os.path.dirname(legs), path)
        if not os.path.isfile(full) or git_blob(full) != blob or sha256f(full) != s256:
            raise Stop("R-PIN", f"diag {did}: {path} does not match its recorded blob/sha256 ({blob[:12]}/{s256[:12]})")
        files.append(full)
    memo_key = (rec["base_sha"], tuple(sha256f(f) for f in files))
    if memo_key in _TREE_MEMO:
        tree = _TREE_MEMO[memo_key]
        print(f"R-PIN diag {did}: re-derived tree {tree} (this process re-derived it from the same patch bytes already)")
    else:
        tree = _rederive(rec, files, did)
        _TREE_MEMO[memo_key] = tree
    return _check_derived(rec, base, did, tree)


_TREE_MEMO = {}


def _rederive(rec, files, did):
    wt = tempfile.mkdtemp(prefix="qpd-rederive-", dir=os.environ.get("TMPDIR") or None)
    os.rmdir(wt)
    try:
        r = subprocess.run(["git", "-C", HVEN_REPO, "worktree", "add", "-q", "--detach", wt, rec["base_sha"]], capture_output=True, text=True)
        if r.returncode:
            raise Stop("R-PIN", f"cannot make a throwaway worktree at {rec['base_sha']}: {r.stderr.strip()[:200]}")
        for f in files:
            r = subprocess.run(["git", "-C", wt, "-c", "user.name=qpd", "-c", "user.email=qpd@localhost", "am", "--keep-cr", "-q", f],
                               capture_output=True, text=True)
            if r.returncode:
                raise Stop("R-PIN", f"diag {did}: {os.path.basename(f)} does not apply in the re-derivation")
        tree = subprocess.run(["git", "-C", wt, "rev-parse", "HEAD^{tree}"], capture_output=True, text=True).stdout.strip()
    finally:
        subprocess.run(["git", "-C", HVEN_REPO, "worktree", "remove", "--force", wt], capture_output=True)
    print(f"R-PIN diag {did}: re-derived tree {tree} from the committed patches onto {rec['base_sha'][:12]} in a throwaway worktree")
    return tree


def _check_derived(rec, base, did, tree):
    if tree != rec.get("derived_tree"):
        raise Stop("R-PIN", f"diag {did}: re-derived tree {tree} != recorded derived_tree {rec.get('derived_tree')}")
    dt = subprocess.run(["git", "-C", HVEN_REPO, "rev-parse", rec.get("derived_commit", "") + "^{tree}"], capture_output=True, text=True).stdout.strip()
    if dt != tree:
        raise Stop("R-PIN", f"diag {did}: derived_commit {rec.get('derived_commit')} has tree {dt or '?'}, not {tree}")
    if _norm_flags(rec) != _norm_flags(base):
        a, b = _norm_flags(rec), _norm_flags(base)
        diff = sorted(set(a[3]) ^ set(b[3]))[:4] if a[:3] == b[:3] else [a[:3], b[:3]]
        raise Stop("R-PIN", f"diag {did}: flags differ from the base arm's (except prefix/sha): {diff}")
    return tree


# ------------------------------------------------------------------------------------------------ a sub-run
class SubRun:
    def __init__(self, path):
        self.path = os.path.abspath(path)
        self.real = os.path.realpath(path)
        pf = os.path.join(self.path, "RUN.prov")
        if not os.path.isfile(pf):
            raise Stop("R-PROV", f"{self.path}: no RUN.prov")
        self.prov = {}
        for n, line in enumerate(open(pf), 1):
            k, eq, v = line.rstrip("\n").partition("=")
            if not eq:
                raise Stop("R-PROV", f"{pf}:{n}: {line.strip()!r} is not key=value")
            if k in self.prov:
                raise Stop("R-PROV", f"{pf}:{n}: key {k} twice")
            self.prov[k] = v
        self.tasks = []                # (name, fields)
        tf = os.path.join(self.path, "tasks.tsv")
        if not os.path.isfile(tf):
            raise Stop("COUNT", f"{self.path}: no tasks.tsv")
        for line in open(tf):
            if line.strip() and not line.startswith("#"):
                self.tasks.append((line.split("\t")[0], line.rstrip("\n").split("\t")))
        self.timeouts = set()
        lg = os.path.join(self.path, "runcells2.log")
        if os.path.isfile(lg):
            for line in open(lg):
                m = re.match(r"^ *[0-9.]+s done (\S+) rc=124$", line.rstrip("\n"))
                if m:
                    self.timeouts.add(m.group(1))
        self.row_files = sorted(glob.glob(os.path.join(self.path, "*.row")))
        self.rows = {}                 # name -> (complete, items dict, ordered keys)

    def member(self, name):
        return name.rsplit("__", 1)[-1]


def _rel_ok(path, root):
    rp, rr = os.path.realpath(path), os.path.realpath(root)
    return rp == rr or rp.startswith(rr + os.sep)


def _topology():
    t = {}
    for line in open(TOPO):
        if line.startswith("#") or not line.strip():
            continue
        c, pkg, core, sib = line.split()
        t[int(c)] = ((int(pkg), int(core)), sib)
    return t


def _expand(s):
    out = set()
    for part in s.split(","):
        if not part:
            continue
        if "-" in part:
            a, b = part.split("-")
            out.update(range(int(a), int(b) + 1))
        else:
            out.add(int(part))
    return out


def file_level(sub, *, leg, run, root, stage2, records, hvb_data, mode, kit_root, legs=LEGS):
    """Step 1 (D-6.1): R-ROOT, R-NAMES, R-PIN, R-PROV, R-PROTO + ENV-PROFILE, on one sub-run.  `mode` is the binary class the
    reader expects of this sub-run: 'production' or 'diagnostic'.  Returns (pin, record)."""
    p = sub.prov
    step("R-ROOT", sub.path)
    for f in [sub.path] + sub.row_files + glob.glob(os.path.join(sub.path, "*.diag")) + [os.path.join(sub.path, x) for x in ("RUN.prov", "tasks.tsv", "runcells2.log")]:
        if os.path.lexists(f) and not _rel_ok(f, root):
            raise Stop("R-ROOT", f"{f} resolves to {os.path.realpath(f)}, outside the root {root}")
    step("R-NAMES")
    bid = p.get("binary_id", "")
    if bid in REFUSED_NAMES or (bid not in ARMS and bid not in DIAG_IDS):
        raise Stop("R-NAMES", f"{sub.path}: binary id {bid!r} is not a D-2.2 arm or a D-2.4 diag id")
    if p.get("leg") != leg or p.get("run") != run:
        raise Stop("R-NAMES", f"{sub.path}: RUN.prov leg/run {p.get('leg')}/{p.get('run')} != the reader's {leg}/{run}")
    if sub.row_files:
        hc = subprocess.run([sys.executable, os.path.join(legs, "holdout_check.py"), "--leg", leg, "--harness", HARNESS, "--harness-sha", HARNESS_SHA,
                             "--rows", sub.path, "--task-file", os.path.join(sub.path, "tasks.tsv")], capture_output=True, text=True)
        res = [l for l in hc.stdout.splitlines() if l.startswith(("RESULT", "HOLDOUT", "TRAIN", "R-SELF", "INPUT"))]
        for l in res[-3:]:
            print(f"  I-26 {l}")
        if hc.returncode != 0:
            raise Stop("HOLDOUT", f"{sub.path}: I-26 rc {hc.returncode}")
    step("R-PIN")
    diag_ids = {k[1]: v for k, v in records.items() if k[0] == "diag"}
    base = records.get(("declare", "QB", "i19"))
    if base is None:
        raise Stop("R-PIN", "no QB lane=i19 declare line in BINARIES-extra.txt")
    check_declare(base, hvb_data)
    lane = p.get("binary_sha256", "")
    pin_row = {n: (sub.rows[n][1].get("hven_pin_sha") if n in sub.rows else None) for n in sub.rows}
    if bid in DIAG_IDS:
        rec = diag_ids.get(bid)
        if rec is None:
            raise Stop("R-PIN", f"no diag line for {bid}")
        if mode == "production":
            raise Stop("DIAG-IN-PROD", f"{sub.path}: a production reader was given the diagnostic run {bid}")
        pin = rec["derived_commit"]
        check_diag(rec, base, hvb_data, legs)
    else:
        if bid != "QB":
            raise Stop("R-PIN", f"{bid}: no lane=i19 declare line (G1-B's only canonical i19 arm is QB)")
        rec, pin = base, base["hven_sha"]
        for d in diag_ids.values():
            if lane and lane == d.get("lane_sha256"):
                raise Stop("DIAG-STAMP", f"{sub.path}: RUN.prov names the production arm {bid} but its lane binary {lane[:12]} is diag {d.get('diag_id')}'s")
        if mode == "diagnostic":
            raise Stop("R-PIN", f"{sub.path}: the reader expects a diagnostic run here, got production {bid}")
    if lane != rec.get("lane_sha256"):
        raise Stop("R-PIN", f"{sub.path}: lane binary sha256 {lane[:16]} != record {rec.get('lane_sha256', '')[:16]}")
    for d in diag_ids.values():   # a diagnostic binary stamped with a production sha
        if lane == d.get("lane_sha256") and (p.get("hven_pin_sha") != d["derived_commit"]
                                             or any(v is not None and v != d["derived_commit"] for v in pin_row.values())):
            raise Stop("DIAG-STAMP", f"{sub.path}: rows of diag binary {d.get('diag_id')} stamped {p.get('hven_pin_sha')} / "
                                     f"{sorted({v for v in pin_row.values() if v})}, not its derived_commit {d['derived_commit']}")
    if p.get("hven_pin_sha") != pin:
        raise Stop("R-PIN", f"{sub.path}: RUN.prov pin {p.get('hven_pin_sha')} != {pin} (stale or foreign pin)")
    for n, v in pin_row.items():
        if v is not None and v != pin:
            raise Stop("R-PIN", f"{n}.row: hven_pin_sha {v} != {pin} (a stale pin)")
    step("R-PROV")
    for k in ("compiler", "host", "host_cpu", "utc", "hven_pin_sha"):
        if not p.get(k, "").strip():
            raise Stop("R-PROV", f"{sub.path}: RUN.prov field {k} is missing or empty")
    if p["host"] != os.uname().nodename:
        raise Stop("R-PROV", f"{sub.path}: host {p['host']} is not the reading host {os.uname().nodename}")
    if p.get("compiler") != rec.get("compiler"):
        raise Stop("R-PROV", f"{sub.path}: compiler {p.get('compiler')!r} != the record's {rec.get('compiler')!r}")
    s2 = subprocess.run(["git", "-C", HVEN_REPO, "show", "-s", "--format=%ct", stage2 + "^{commit}"], capture_output=True, text=True)
    if s2.returncode or not s2.stdout.strip():
        raise Stop("R-PROV", f"stage-2 commit {stage2} does not resolve")
    try:
        t = parse_utc(p["utc"])
    except ValueError:
        raise Stop("R-PROV", f"{sub.path}: utc {p['utc']!r} is not YYYY-MM-DDTHH:MM:SSZ")
    s2t = datetime.datetime.fromtimestamp(int(s2.stdout.strip()), datetime.timezone.utc)
    if not t > s2t:
        raise Stop("R-PROV", f"{sub.path}: RUN.prov utc {p['utc']} is not later than the leg's stage-2 commit {stage2[:12]} ({s2t:%Y-%m-%dT%H:%M:%SZ})")
    step("R-PROTO")
    if p.get("mkl_num_threads") != "1" or p.get("omp_num_threads") != "1":
        raise Stop("PROTO", f"{sub.path}: mkl_num_threads={p.get('mkl_num_threads')} omp_num_threads={p.get('omp_num_threads')} (both must be 1)")
    w, ex = p.get("width"), p.get("exclusive")
    if (w, ex) not in (("4", "0"), ("1", "1")):
        raise Stop("PROTO", f"{sub.path}: width={w} exclusive={ex} (4/0 co-run or 1/1 exclusive)")
    if p.get("rerun", "0") != ("1" if w == "1" else "0"):
        raise Stop("PROTO", f"{sub.path}: width {w} with rerun={p.get('rerun')} (width 1 is I-21's exclusive re-run only)")
    topo = _topology()
    try:
        cmap = [int(c) for c in p.get("core_map", "").split(",") if c]
        held = _expand(p.get("box_lane_cpus", ""))
    except ValueError:
        raise Stop("PROTO", f"{sub.path}: core_map/box_lane_cpus not integer lists")
    if len(cmap) != int(w) or len(set(cmap)) != len(cmap):
        raise Stop("PROTO", f"{sub.path}: core_map {cmap} does not have {w} distinct cpus")
    if len({topo[c][0] for c in cmap if c in topo}) != len(cmap) or any(c not in topo for c in cmap):
        raise Stop("PROTO", f"{sub.path}: core_map {cmap} puts two processes on one physical core (legs/TOPOLOGY.txt)")
    if not set(cmap) <= held:
        raise Stop("PROTO", f"{sub.path}: core_map {cmap} not inside the hold's cpus {p.get('box_lane_cpus')}")
    for c in cmap:
        if not _expand(topo[c][1]) <= held:
            raise Stop("PROTO", f"{sub.path}: the SMT sibling(s) {topo[c][1]} of cpu {c} are outside the hold (not kept idle)")
    bl = p.get("box_lane_log", "")
    if not bl:
        raise Stop("PROTO", f"{sub.path}: RUN.prov has no box_lane_log")
    if not os.path.isfile(bl):
        raise Stop("PROTO", f"{sub.path}: box_lane_log {bl} does not exist")
    want_lane = "all" if ex == "1" else p.get("box_lane")
    if (ex == "1") != (p.get("box_lane") == "all"):
        raise Stop("PROTO", f"{sub.path}: exclusive={ex} with box_lane={p.get('box_lane')}")
    hold = end = None
    for line in open(bl):
        f = dict(x.split("=", 1) for x in line.split() if "=" in x)
        if line.startswith("HOLD ") and f.get("start") == p.get("hold_start") and f.get("lane") == want_lane:
            hold = (f, line)
        elif line.startswith("HOLD-END ") and hold and f.get("pid") == hold[0].get("pid") and f.get("lane") == want_lane:
            end = f
    if not hold:
        raise Stop("PROTO", f"{sub.path}: no HOLD line lane={want_lane} start={p.get('hold_start')} in {bl}")
    if hold[0].get("cpus") != p.get("box_lane_cpus"):
        raise Stop("PROTO", f"{sub.path}: the hold's cpus {hold[0].get('cpus')} != RUN.prov box_lane_cpus {p.get('box_lane_cpus')}")
    if ex == "1" and "exclusive acquired" not in hold[1]:
        raise Stop("PROTO", f"{sub.path}: an exclusive run whose hold line is not an --exclusive acquisition")
    if not end:
        raise Stop("PROTO", f"{sub.path}: the hold started {p.get('hold_start')} has no HOLD-END line in {bl}")
    try:
        if not (parse_utc(p["hold_start"]) <= t and parse_utc(p.get("utc_end", "")) <= parse_utc(end["end"])):
            raise Stop("PROTO", f"{sub.path}: RUN.prov utc {p['utc']}..{p.get('utc_end')} is not inside the hold {p['hold_start']}..{end['end']}")
    except ValueError:
        raise Stop("PROTO", f"{sub.path}: hold or run times unparseable")
    step("ENV-PROFILE")
    prof = p.get("env_profile", "")
    if not prof or "env_hven" not in p:
        raise Stop("ENV-PROFILE", f"{sub.path}: RUN.prov lacks env_profile or env_hven")
    if prof not in PROFILE_ENV:
        raise Stop("ENV-PROFILE", f"{sub.path}: env_profile {prof} is not an allowed profile of a {bid} run")
    for name, fields in sub.tasks:
        if allowed_profile(leg, run, bid, sub.member(name)) != prof:
            raise Stop("ENV-PROFILE", f"{sub.path}: profile {prof} is not allowed for ({leg}, {run}, {bid}, {sub.member(name)}) (task {name})")
    exp = ",".join(PROFILE_ENV[prof]).replace("<sub>", sub.prov.get("tasks_file", "").rsplit("/", 1)[0])
    if p["env_hven"] != exp or os.path.realpath(p.get("tasks_file", "").rsplit("/", 1)[0] or "/nonexistent") != sub.real:
        raise Stop("ENV-PROFILE", f"{sub.path}: env_hven {p['env_hven']!r} is not the expansion of {prof} for this run directory")
    try:
        wall = int(p.get("timeout_s", ""))
    except ValueError:
        raise Stop("PROTO", f"{sub.path}: timeout_s {p.get('timeout_s')!r}")
    if wall not in LEG_WALLS.get(leg, ()):
        raise Stop("PROTO", f"{sub.path}: wall {wall} s is not a declared wall of leg {leg} {LEG_WALLS.get(leg)}")
    print(f"FILE-LEVEL ok {sub.path} binary={bid} pin={pin[:12]} profile={prof} width={w} core_map={p.get('core_map')} wall={wall}s")
    return pin, rec


def parse_rows(sub, kit_root):
    """Read every .row with the kit's own rows-artifact parser (hvb.store.artifact.parse_row_file)."""
    if kit_root not in sys.path:
        sys.path.insert(0, kit_root)
    from hvb.store.artifact import parse_row_file
    from hvb.errors import Refusal
    sub.parse_errors = []          # raised in D-6.1 order: a duplicate key at R-SCHEMA (step 2), any other at PARSE (step 3)
    for rf in sub.row_files:
        name = os.path.basename(rf)[:-4]
        try:
            complete, items = parse_row_file(open(rf, "rb").read(), rf)
        except Refusal as exc:
            sub.parse_errors.append(("R-SCHEMA" if "appears twice" in exc.message else "PARSE", exc.message))
            continue
        sub.rows[name] = (complete, {k: ("" if v is None else v) for k, v in items}, [k for k, _ in items])


def schema(sub, columns=COLUMNS):
    """Step 2 R-SCHEMA: a complete row's key set equals COLUMNS-QB-row.txt exactly (QB's set; a pdiv6 row adds nothing,
    D-2.4.1); a wall file (no CELL_END) carries keys of that set only, the echo lines included."""
    step("R-SCHEMA", sub.path)
    try:
        cols = [l.strip() for l in open(columns) if l.strip()]
    except OSError:
        raise Stop("R-SCHEMA", f"{columns} is missing")
    for tok, msg in getattr(sub, "parse_errors", []):
        if tok == "R-SCHEMA":
            raise Stop("R-SCHEMA", f"duplicate key: {msg}")
    cset = set(cols)
    if len(cset) != len(cols):
        raise Stop("R-SCHEMA", "COLUMNS-QB-row.txt lists a key twice")
    if any(c.startswith("qpd.") for c in cols):
        raise Stop("R-SCHEMA", "COLUMNS-QB-row.txt (QB) carries a qpd. key")
    for name, (complete, kv, order) in sorted(sub.rows.items()):
        ks = set(order)
        if complete:
            if ks != cset:
                miss, extra = sorted(cset - ks)[:5], sorted(ks - cset)[:5]
                raise Stop("R-SCHEMA", f"{name}.row: key set != COLUMNS-QB-row.txt (missing {miss}, extra {extra})")
        else:
            if not ks <= cset or not all(e in ks for e in ECHO):
                raise Stop("R-SCHEMA", f"{name}.row (no CELL_END): keys outside the schema or an echo line missing ({sorted(ks - cset)[:5]})")


def parse_check(sub):
    """Step 3: echo lines equal the task's (problem, options_label); integers where the schema holds counts; a status."""
    step("PARSE", sub.path)
    for tok, msg in getattr(sub, "parse_errors", []):
        raise Stop("PARSE", msg)
    task = {n: f for n, f in sub.tasks}
    for name, (complete, kv, order) in sorted(sub.rows.items()):
        f = task.get(name)
        if f is None:
            continue                                   # REL-RES reports it
        if kv.get("problem") != f[1] or kv.get("options_label") != f[2] or not kv.get("problem_set"):
            raise Stop("PARSE", f"{name}.row: echo problem/options_label {kv.get('problem')}/{kv.get('options_label')} != task {f[1]}/{f[2]}")
        if complete:
            if not kv.get("status") or kv.get("threw") not in ("0", "1"):
                raise Stop("PARSE", f"{name}.row: empty status or threw={kv.get('threw')!r}")
            for k in INT_KEYS:
                if not re.fullmatch(r"-?[0-9]+", kv.get(k, "")):
                    raise Stop("PARSE", f"{name}.row: {k}={kv.get(k)!r} is not an integer")


def rel_res(sub):
    """Step 4 REL-RES: the .row files are exactly the task file's tasks, each once; the task file is the one RUN.prov names and
    every line is a roster line."""
    step("REL-RES", sub.path)
    names = [n for n, _ in sub.tasks]
    if len(set(names)) != len(names):
        raise Stop("COUNT", f"{sub.path}: a task listed twice in tasks.tsv")
    if sha256f(os.path.join(sub.path, "tasks.tsv")) != sub.prov.get("tasks_sha256"):
        raise Stop("COUNT", f"{sub.path}: tasks.tsv does not hash to RUN.prov tasks_sha256")
    if git_blob(ROSTER) != ROSTER_BLOB:
        raise Stop("COUNT", f"tools/tasks_pdiv26.tsv blob is not {ROSTER_BLOB}")
    roster = {l.rstrip("\n") for l in open(ROSTER) if l.strip()}
    for n, f in sub.tasks:
        if "\t".join(f[:5]) not in roster:
            raise Stop("COUNT", f"{sub.path}: task {n} is not a roster line")
    have = set(sub.rows)
    if have != set(names):
        raise Stop("COUNT", f"{sub.path}: .row set != task set (missing {sorted(set(names) - have)[:5]}, extra {sorted(have - set(names))[:5]})")
    keys = [tuple(sub.rows[n][1].get(e) for e in ECHO) for n in names]
    if len(set(keys)) != len(keys):
        raise Stop("COUNT", f"{sub.path}: a duplicate (problem_set, problem, options_label) key")


def r_err(sub):
    """Step 5 R-ERR, wall first (D-6.1): returns {name: 'wall' | 'reached'}.  rc 1 on a void, crashed or threw row; rc 2 on an
    outcome outside the closed set, or when every row is an error row."""
    step("R-ERR", sub.path)
    cls, errs, bad = {}, [], []
    for name, (complete, kv, order) in sorted(sub.rows.items()):
        if not complete:
            if name in sub.timeouts:
                cls[name] = "wall"
                continue
            errs.append(f"CRASH {name}: no CELL_END and no timeout record"); cls[name] = "error"; continue
        oc = kv.get("outcome")
        if oc not in OUTCOMES:
            bad.append(f"{name}: outcome {oc!r} outside {OUTCOMES}")
        if kv.get("threw") == "1":
            errs.append(f"THREW {name}: threw=1"); cls[name] = "error"; continue
        if kv.get("status") == "error":
            errs.append(f"ERROR {name}: status error"); cls[name] = "error"; continue
        if oc != "dnf_wall" and kv.get("iterations") == "0" and kv.get("eval_f") == "0":
            errs.append(f"VOID {name}: 0 iterations and 0 f-evaluations, outcome {oc}"); cls[name] = "void"; continue
        cls[name] = "reached"
    n_err = sum(1 for v in cls.values() if v == "error")
    print(f"R-ERR {sub.path}: rows {len(cls)} reached {sum(v == 'reached' for v in cls.values())} walls {sum(v == 'wall' for v in cls.values())} errors {n_err} void {sum(v == 'void' for v in cls.values())}")
    if cls and n_err == len(cls):
        raise Stop("R-ERR", f"{sub.path}: 100% of rows are error rows ({n_err})")
    if bad:
        raise Stop("R-ERR", "; ".join(bad[:3]))
    if errs:
        tok = "VOID" if errs[0].startswith("VOID") else "R-ERR"
        raise Stop(tok, "; ".join(errs[:3]), rc=1)
    return cls


def rel_cnt(sub, cls):
    """Step 6 REL-CNT: a wall file carries no counter; a reached row carries every counter (R-SCHEMA has already required it)."""
    step("REL-CNT", sub.path)
    for name, c in cls.items():
        kv = sub.rows[name][1]
        counters = [k for k in kv if k.startswith("side.") or k in INT_KEYS]
        if c == "wall" and counters:
            raise Stop("REL-CNT-EXTRA", f"{name}.row: a wall (timeout record) that carries counters {counters[:3]}")
        if c == "reached" and not counters:
            raise Stop("REL-CNT-MISSING", f"{name}.row: a reached row without counters")
        if c == "reached" and name in sub.timeouts:
            raise Stop("REL-CNT-EXTRA", f"{name}.row: a complete row with a timeout record (a counters row for a dnf_wall key)")


def read_subrun(path, *, leg, run, root, stage2, records, hvb_data, mode, kit_root, legs=LEGS):
    """Steps 1-6 on one sub-run.  Returns (SubRun, pin, cls)."""
    sub = SubRun(path)
    parse_rows(sub, kit_root)
    pin, rec = file_level(sub, leg=leg, run=run, root=root, stage2=stage2, records=records, hvb_data=hvb_data, mode=mode,
                          kit_root=kit_root, legs=legs)
    schema(sub)
    parse_check(sub)
    rel_res(sub)
    cls = r_err(sub)
    rel_cnt(sub, cls)
    return sub, pin, cls


# ------------------------------------------------------------------------------------------------ I-21 mapping, R-WALL, the view
def load_mapping(rerun_root, leg):
    """<rerun_root>/MAPPING.txt (written by I-21): TAB lines `key=value`; returns the list of dicts."""
    mp = os.path.join(rerun_root, "MAPPING.txt") if rerun_root else ""
    if not rerun_root or not os.path.isfile(mp):
        return []
    out = []
    for n, line in enumerate(open(mp), 1):
        if not line.strip() or line.startswith("#"):
            continue
        d = dict(x.split("=", 1) for x in line.rstrip("\n").split("\t") if "=" in x)
        for k in ("leg", "run", "profile", "binary_id", "task", "member", "corun_row", "rerun_row", "rerun_subrun", "wall_s", "outcome"):
            if k not in d:
                raise Stop("MAPPING", f"{mp}:{n}: field {k} missing")
        if d["leg"] != leg:
            raise Stop("MAPPING", f"{mp}:{n}: leg {d['leg']} != {leg}")
        out.append(d)
    return out


def substitute(sub, cls, mapping, *, leg, run, root, rerun_root, stage2, records, hvb_data, mode, kit_root, legs=LEGS):
    """Apply the I-21 mapping to one co-run sub-run: a wall with a re-run at the co-run's own wall becomes 'reached' (the solo
    row replaces the co-run row and its .diag) or 'reproduced'.  Every re-run sub-run passes steps 1-6 itself (width 1,
    exclusive).  Returns {name: (state, row_path, diag_path_or_None, journal)}; state in reached | wall | reproduced."""
    wall = sub.prov.get("timeout_s")
    out = {}
    used = set()
    for name, c in cls.items():
        out[name] = ("reached" if c == "reached" else "wall", os.path.join(sub.path, name + ".row"),
                     os.path.join(sub.path, name + ".diag") if c == "reached" else None, "")
    for m in mapping:
        if m["run"] != run or m["profile"] != sub.prov.get("env_profile") or m["binary_id"] != sub.prov.get("binary_id"):
            continue
        name = m["task"]
        if os.path.realpath(m["corun_row"]) != os.path.realpath(os.path.join(sub.path, name + ".row")):
            continue
        if m["wall_s"] != wall:
            continue                                   # a re-run at another wall (P18's normal wall) never replaces
        if name not in cls:
            raise Stop("MAPPING", f"mapping names task {name}, not in {sub.path}")
        if cls[name] != "wall":
            raise Stop("MAPPING", f"mapping re-runs {name}, which is not a wall in {sub.path}")
        if name in used:
            raise Stop("MAPPING", f"two re-runs of {name} at wall {wall} s")
        used.add(name)
        if not _rel_ok(m["rerun_subrun"], rerun_root):
            raise Stop("R-ROOT", f"re-run {m['rerun_subrun']} is outside the re-run root {rerun_root}")
        rs, rpin, rcls = read_subrun(m["rerun_subrun"], leg=leg, run=run, root=rerun_root, stage2=stage2, records=records,
                                     hvb_data=hvb_data, mode=mode, kit_root=kit_root, legs=legs)
        if rs.prov.get("width") != "1" or rs.prov.get("exclusive") != "1" or rs.prov.get("timeout_s") != wall:
            raise Stop("MAPPING", f"re-run {rs.path}: width {rs.prov.get('width')} exclusive {rs.prov.get('exclusive')} wall {rs.prov.get('timeout_s')} (need 1, 1, {wall})")
        if set(rcls) != {name}:
            raise Stop("MAPPING", f"re-run {rs.path} holds {sorted(rcls)}, not exactly {name}")
        state = "reached" if rcls[name] == "reached" else "reproduced"
        if (m["outcome"] == "REPLACING") != (state == "reached"):
            raise Stop("MAPPING", f"mapping says {m['outcome']} for {name}, the re-run row says {state}")
        rrow = os.path.join(rs.path, name + ".row")
        if os.path.realpath(m["rerun_row"]) != os.path.realpath(rrow):
            raise Stop("MAPPING", f"mapping rerun_row {m['rerun_row']} != {rrow}")
        j = f"{'REPLACE' if state == 'reached' else 'REPRODUCED-WALL'} {run}/{name} corun={os.path.join(sub.path, name + '.row')} rerun={rrow} sha256={sha256f(rrow)[:16]}"
        out[name] = (state, rrow, os.path.join(rs.path, name + ".diag") if state == "reached" else None, j)
        print(j)
    return out


def classify(a, b):
    """R-WALL for one compared (cell, member) pair: a, b in reached | wall | reproduced."""
    if a == "reached" and b == "reached":
        return "BOTH-REACHED"
    if a != "reached" and b != "reached":
        return "NOT-REACHED"
    walled = a if a != "reached" else b
    return "DEVIATION" if walled == "reproduced" else "ONE-WALL"


def filtered_view(states, workdir, pattern_member="H0", kind="diag"):
    """C739 ruling 6: the band.py / calib_extra.py input.  One symlink per task of `pattern_member` whose state is reached (the
    co-run file, or the replacing solo re-run's); a walled cell's partial file is excluded (NOT-REACHED for the reader).
    Writes VIEW.json (task -> source, sha256, state) and returns (view dir, sha256 of VIEW.json, manifest)."""
    view = os.path.join(workdir, f"view-{kind}")
    if os.path.exists(view):
        shutil.rmtree(view)
    os.makedirs(view)
    man = {}
    for name, (state, row, diag, journal) in sorted(states.items()):
        if not name.endswith("__" + pattern_member):
            continue
        if state != "reached":
            man[name] = {"state": state, "source": None, "sha256": None, "excluded": "NOT-REACHED (C739 ruling 6)"}
            continue
        src = diag if kind == "diag" else row
        if not src or not os.path.isfile(src):
            raise Stop("VIEW", f"{name}: reached, but its {kind} file {src} is missing")
        os.symlink(src, os.path.join(view, os.path.basename(src)))
        man[name] = {"state": state, "source": src, "sha256": sha256f(src), "replaced": bool(journal)}
    data = json.dumps(man, sort_keys=True, indent=1).encode()
    open(os.path.join(workdir, f"VIEW-{kind}.json"), "wb").write(data)
    vsha = hashlib.sha256(data).hexdigest()
    print(f"VIEW {kind} {view} files={sum(1 for v in man.values() if v['source'])} excluded={sum(1 for v in man.values() if not v['source'])} VIEW-{kind}.json sha256={vsha}")
    return view, vsha, man


def corun_manifest(subdir):
    """sha256 of every file of a co-run sub-run (I-21 records it before a re-run; P18 checks the store is byte-unchanged)."""
    out = {}
    for dp, dn, fn in os.walk(subdir):
        dn[:] = [d for d in dn if d != "tmp"]
        for f in fn:
            p = os.path.join(dp, f)
            out[os.path.relpath(p, subdir)] = sha256f(p)
    return out


# ------------------------------------------------------------------------------------------------ CLI
def _cli(argv):
    import argparse
    ap = argparse.ArgumentParser(prog="qpdcore.py")
    sp = ap.add_subparsers(dest="cmd", required=True)
    r = sp.add_parser("rows")
    r.add_argument("--leg", required=True); r.add_argument("--run", required=True); r.add_argument("--root", required=True)
    r.add_argument("--stage2", required=True); r.add_argument("--mode", choices=("production", "diagnostic"), required=True)
    r.add_argument("subruns", nargs="+")
    q = sp.add_parser("p18")
    q.add_argument("--root", required=True); q.add_argument("--rerun-root", required=True); q.add_argument("--stage2", required=True)
    q.add_argument("--corun", required=True); q.add_argument("--normal-wall", type=int, default=3600)
    rs = sp.add_parser("rself")
    rs.add_argument("--rel", required=True); rs.add_argument("--path", required=True)
    rs.add_argument("--leg", default="")          # absent or empty: self_check refuses with its own R-SELF line (rehearsal noleg)
    a = ap.parse_args(argv)
    if a.cmd == "rself":                 # the shell shims' R-SELF (their first check); no kit import, no INTERP here
        core = git_blob(os.path.abspath(__file__))
        print(f"INSTRUMENT {SELF_REL} blob {core} (rself)")
        b = self_check(a.rel, a.path, a.leg)
        self_check(SELF_REL, os.path.abspath(__file__), a.leg)
        print(f"R-SELF {a.rel} {b} ok for leg {a.leg}; {SELF_REL} {core} ok for leg {a.leg}")
        return 0
    k = start(SELF_REL, os.path.abspath(__file__), argv, leg=a.leg if a.cmd == "rows" else "P18")
    recs = load_records()
    if a.cmd == "rows":
        for s in a.subruns:
            sub, pin, cls = read_subrun(s, leg=a.leg, run=a.run, root=a.root, stage2=a.stage2, records=recs, hvb_data=k["hvb_data"],
                                        mode=a.mode, kit_root=k["kit_root"])
            print(f"ROWS {s} pin={pin} " + " ".join(f"{n}={c}" for n, c in sorted(cls.items())))
        return 0
    # p18: D-5.1 -- both re-run rows read with R-SCHEMA, R-PIN, R-PROV passing (steps 1-6), each mapped to exactly one co-run
    # (arm, cell, member), the short-wall re-run a reproduced wall, the normal-wall re-run a replacing row, the co-run byte-unchanged
    sub, pin, cls = read_subrun(a.corun, leg="P18", run="p18", root=a.root, stage2=a.stage2, records=recs, hvb_data=k["hvb_data"],
                                mode="production", kit_root=k["kit_root"])
    walls = sorted(n for n, c in cls.items() if c == "wall")
    if len(walls) != 1 or len(cls) != 1:
        raise Stop("P18", f"the co-run sub-run must hold exactly one walled cell; classes {cls}")
    name = walls[0]
    maps = [m for m in load_mapping(a.rerun_root, "P18") if m["task"] == name]
    short = [m for m in maps if m["wall_s"] == sub.prov.get("timeout_s")]
    normal = [m for m in maps if m["wall_s"] == str(a.normal_wall)]
    if len(short) != 1 or len(normal) != 1 or len(maps) != 2:
        raise Stop("P18", f"need exactly one re-run at the co-run wall {sub.prov.get('timeout_s')} s and one at {a.normal_wall} s for {name}; got {[(m['wall_s'], m['outcome']) for m in maps]}")
    states = substitute(sub, cls, maps, leg="P18", run="p18", root=a.root, rerun_root=a.rerun_root, stage2=a.stage2, records=recs,
                        hvb_data=k["hvb_data"], mode="production", kit_root=k["kit_root"])
    if states[name][0] != "reproduced":
        raise Stop("P18", f"the short-wall re-run of {name} is {states[name][0]}, not a reproduced wall")
    m = normal[0]
    rs, rpin, rcls = read_subrun(m["rerun_subrun"], leg="P18", run="p18", root=a.rerun_root, stage2=a.stage2, records=recs,
                                 hvb_data=k["hvb_data"], mode="production", kit_root=k["kit_root"])
    if set(rcls) != {name} or rcls[name] != "reached" or m["outcome"] != "REPLACING":
        raise Stop("P18", f"the normal-wall re-run of {name} is {rcls} / {m['outcome']}, not a replacing row")
    if (rs.prov.get("binary_id"), rpin, rs.prov.get("env_profile")) != (sub.prov.get("binary_id"), pin, sub.prov.get("env_profile")):
        raise Stop("P18", "the normal-wall re-run is not the same (arm, pin, profile) as the co-run")
    for mm in maps:
        if os.path.realpath(mm["corun_row"]) != os.path.realpath(os.path.join(sub.path, name + ".row")) or mm["member"] != sub.member(name):
            raise Stop("P18", f"mapping line does not map to exactly the co-run (arm, cell, member) {sub.prov.get('binary_id')}/{name}")
    manf = os.path.join(a.rerun_root, "CORUN-MANIFEST." + os.path.basename(sub.path.rstrip("/")) + ".json")
    if not os.path.isfile(manf):
        raise Stop("P18", f"no co-run manifest {manf} (I-21 records it before the first re-run)")
    if json.load(open(manf)) != corun_manifest(sub.path):
        raise Stop("P18", "the co-run sub-run changed after I-21 recorded it")
    print(f"P18 RESOLVED {sub.prov.get('binary_id')}/{name}: co-run wall at {sub.prov.get('timeout_s')} s; solo re-run at "
          f"{short[0]['wall_s']} s = REPRODUCED-WALL ({short[0]['rerun_row']}); solo re-run at {a.normal_wall} s = REPLACING "
          f"({m['rerun_row']}, status {rs.rows[name][1].get('status')}); co-run byte-unchanged ({len(json.load(open(manf)))} files)")
    return 0


if __name__ == "__main__":
    try:
        rc = _cli(sys.argv[1:])
    except Stop as e:
        print(f"{e.token} {e.msg}")
        print(f"RESULT qpdcore rc={e.rc} {e.token}")
        sys.exit(e.rc)
    print(f"RESULT qpdcore rc={rc}")
    sys.exit(rc)
