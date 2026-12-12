#!/usr/bin/env python3
# QPD I-26 (DECLARATION-QPD D-6.2; D-4 HOLDOUT; D-12 STOP 16; rehearsal cases 14, 16, 36).
#   holdout_check.py --leg LEG --harness HARNESS_CHECKOUT --harness-sha SHA (--pairs FILE | --task-file TSV | --rows DIR | --store DIR)...
# --leg names the leg the call serves: R-SELF is leg-scoped (INTERPRETATIONS-QPD I-RSELF-LEG), through legs/qpdcore.py's
# self_check (the one implementation), for this file and for the core.
# Every problem name must be TRAIN under the harness's split pins.  The split policy and the guard are the KIT's
# (settler rule: call the kit where it provides the function): hvb.schema.split (the harness's schema/split.py, blob
# 261455e9, import path only changed) and hvb.guard.holdout (the harness's schema/holdout_guard.py, blob d15c06df, import
# path only changed, plus known_names), applied to the HARNESS checkout's own pin files.  The declared harness scripts run
# as well: `schema/split.py --verify` in the harness, and `schema/holdout_guard.py` on the small-dense names (its blob must
# be d15c06df947dd7a8f50be26e2a83efb8c436b2e5).
#   --pairs FILE     lines `<problem_set> <problem>` (# and blank lines skipped)
#   --task-file TSV  runcells2 task file (problem = column 2); problem_set = the one set whose committed pin lists the name
#   --rows DIR       runcells2 `.row` files (echo lines problem_set=, problem=); every *.row under DIR
#   --store DIR      every results.csv under DIR (columns problem_set, problem)
# rc 0 iff every name is TRAIN (and at least one name was read); rc 2 token HOLDOUT on a HOLDOUT or unknown name, an
# ambiguous set, a pin that fails --verify, the guard's rc 3 or a guard blob mismatch; rc 2 R-SELF / INTERP / KIT / INPUT on
# refused inputs; rc 3 NONVAC when no name was read.  Every refusal line starts with its token.
import csv, glob, hashlib, os, re, subprocess, sys

LEGS = os.path.dirname(os.path.abspath(__file__))
ROUND = os.path.dirname(LEGS)
INSTR = os.path.join(ROUND, "INSTRUMENTS.txt")
SELF_REL = "legs/holdout_check.py"
GUARD_BLOB = "d15c06df947dd7a8f50be26e2a83efb8c436b2e5"


def git_blob(path):
    data = open(path, "rb").read()
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def done(rc, tok="", names=0):
    print(f"RESULT holdout_check rc={rc}{(' ' + tok) if tok else ''} names={names}")
    sys.exit(rc)


def refuse(tok, msg, rc=2):
    print(f"{tok} {msg}")
    done(rc, tok)


blob = git_blob(os.path.abspath(__file__))
print(f"INSTRUMENT {SELF_REL} blob {blob}")
hvb_data = os.environ.get("HVB_DATA", "")
print(f"STAMP host={os.uname().nodename} utc={__import__('datetime').datetime.now(__import__('datetime').timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')} "
      f"python={sys.executable} version={sys.version.split()[0]} argv={' '.join(sys.argv[1:])}")

# --- R-SELF (D-6.1), leg-scoped (I-RSELF-LEG): the line for this file whose legs={...} covers --leg, and the core's
leg = None
for j, a in enumerate(sys.argv[1:]):
    if a == "--leg" and j + 2 < len(sys.argv):
        leg = sys.argv[j + 2]
try:
    itext = open(INSTR).read()
except OSError:
    refuse("R-SELF", f"no INSTRUMENTS.txt at {INSTR}")
sys.path.insert(0, LEGS)
import qpdcore as qc  # noqa: E402  (stdlib-only at import; its blob is checked next, scoped to the same leg)
try:
    qc.self_check(SELF_REL, os.path.abspath(__file__), leg, INSTR)
    core = qc.self_check(qc.SELF_REL, os.path.abspath(qc.__file__), leg, INSTR)
except qc.Stop as exc:
    refuse(exc.token, exc.msg)
print(f"R-SELF {SELF_REL} {blob} ok for leg {leg}; {qc.SELF_REL} {core} ok for leg {leg}")

# --- interpreter pin (settler ruling 2026-12-03, INSTRUMENTS.txt INTERPRETER PIN)
m = re.search(r"kit-p5\.pip-freeze\.txt, sha256 ([0-9a-f]{64})", itext)
pv = re.search(r"\), Python (\d+\.\d+\.\d+), created", itext)
if not hvb_data:
    refuse("INTERP", "HVB_DATA is not set")
pin_py = os.path.join(hvb_data, "venvs", "kit-p5", "bin", "python")
if not m or not pv:
    refuse("INTERP", "INSTRUMENTS.txt carries no interpreter pin (freeze sha256 / version)")
if os.path.abspath(sys.executable) != os.path.abspath(pin_py):
    refuse("INTERP", f"interpreter {sys.executable} is not the pinned {pin_py}")
if sys.version.split()[0] != pv.group(1):
    refuse("INTERP", f"python {sys.version.split()[0]} != pinned {pv.group(1)}")
freeze = subprocess.run([sys.executable, "-m", "pip", "freeze"], capture_output=True).stdout
committed = os.path.join(LEGS, "interp", "kit-p5.pip-freeze.txt")
if sha256(freeze) != m.group(1) or not os.path.isfile(committed) or sha256(open(committed, "rb").read()) != m.group(1):
    refuse("INTERP", f"live pip freeze sha256 {sha256(freeze)} / committed file != pinned {m.group(1)}")
print(f"INTERP python={sys.executable} version={pv.group(1)} freeze_sha256={m.group(1)}")

# --- the kit export pinned in INSTRUMENTS.txt (KIT-TREE verified by the kit's own self check)
kt = re.search(r"KIT-TREE ([0-9a-f]{40})", itext)
kexp = re.search(r"read-only export: \$HVB_DATA/(kits/[^/\s]+)/", itext)
if not kt or not kexp:
    refuse("KIT", "INSTRUMENTS.txt names no KIT-TREE / export")
kit_root = os.path.join(hvb_data, kexp.group(1))
sys.path.insert(0, kit_root)
try:
    from pathlib import Path
    from hvb.guard.self import kit_identity
    from hvb.schema import split as kit_split
    from hvb.guard import holdout as kit_holdout
    kid = kit_identity(Path(kit_root))
except Exception as exc:  # a refusal of the kit's self check, or a missing export
    refuse("KIT", f"kit export {kit_root}: {type(exc).__name__}: {exc}")
if not os.path.abspath(kit_split.__file__).startswith(os.path.abspath(kit_root) + os.sep):
    refuse("KIT", f"hvb imported from {kit_split.__file__}, not the pinned export {kit_root}")
if kid.tree != kt.group(1) or kid.dirty:
    refuse("KIT", f"kit tree {kid.tree} dirty={kid.dirty} != INSTRUMENTS.txt KIT-TREE {kt.group(1)}")
print(f"KIT version={kid.version} tree={kid.tree} export={kit_root}")

# --- arguments
args = sys.argv[1:]
harness = None
harness_sha = None
sources = []
i = 0
while i < len(args):
    a = args[i]
    if a in ("--leg", "--harness", "--harness-sha", "--pairs", "--task-file", "--rows", "--store") and i + 1 < len(args):
        if a == "--leg":
            pass                                   # read above for R-SELF
        elif a == "--harness":
            harness = os.path.abspath(args[i + 1])
        elif a == "--harness-sha":
            harness_sha = args[i + 1]
        else:
            sources.append((a[2:], os.path.abspath(args[i + 1])))
        i += 2
    else:
        refuse("INPUT", f"unknown or incomplete argument {a}")
if not harness or not harness_sha or not sources:
    refuse("INPUT", "need --harness, --harness-sha and at least one of --pairs/--task-file/--rows/--store")
split_pin = os.path.join(harness, "sets", "split-v1.json")
sd_pin = os.path.join(harness, "sets", "cutest-small-dense.json")
guard = os.path.join(harness, "schema", "holdout_guard.py")
for p in (split_pin, sd_pin, guard, os.path.join(harness, "schema", "split.py")):
    if not os.path.isfile(p):
        refuse("HOLDOUT", f"harness file missing: {p}")
head = subprocess.run(["git", "-C", harness, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
dirty = subprocess.run(["git", "-C", harness, "status", "--porcelain", "--", "sets", "schema"], capture_output=True, text=True).stdout
print(f"HARNESS {harness} head={head or '?'} sets/schema dirty={1 if dirty.strip() else 0}")
full = subprocess.run(["git", "-C", harness, "rev-parse", "--verify", "-q", harness_sha + "^{commit}"], capture_output=True, text=True).stdout.strip()
if not head or full != head:
    refuse("HOLDOUT", f"harness {harness} is at {head or '?'}, not its pinned sha {harness_sha} ({full or 'unresolvable'})")

# --- the pins: split.py --verify (the harness's script, and the kit's regeneration) before any name is read
gb = git_blob(guard)
if gb != GUARD_BLOB:
    refuse("HOLDOUT", f"harness schema/holdout_guard.py blob {gb} != declared {GUARD_BLOB}")
hv = subprocess.run([sys.executable, os.path.join(harness, "schema", "split.py"), "--verify"], capture_output=True, text=True)
if hv.returncode != 0:
    refuse("HOLDOUT", f"PIN-VERIFY harness schema/split.py --verify rc {hv.returncode}: {(hv.stderr or hv.stdout).strip()[:300]}")
if open(split_pin, "rb").read() != kit_split.pin_bytes():
    refuse("HOLDOUT", f"PIN-VERIFY {split_pin} differs from the kit split policy's regeneration (hvb.schema.split.pin_bytes)")
try:
    sd_holdout = kit_holdout.holdout_members(sd_pin)   # fails closed if the small-dense pin disagrees with split.assign
except SystemExit as exc:
    refuse("HOLDOUT", f"PIN-VERIFY {exc}")
print(f"PINS split-v1 sha256={sha256(open(split_pin, 'rb').read())} small-dense sha256={sha256(open(sd_pin, 'rb').read())} verified")

# --- read the names
known = kit_holdout.known_names(os.path.join(harness, "sets"))
by_name = {}
for s, p in known:
    by_name.setdefault(p, set()).add(s)
pairs = []   # (problem_set or None, problem, where)
for kind, path in sources:
    if kind == "pairs":
        for n, line in enumerate(open(path), 1):
            t = line.split("#", 1)[0].split()
            if not t:
                continue
            if len(t) != 2:
                refuse("INPUT", f"{path}:{n}: expected `<problem_set> <problem>`")
            pairs.append((t[0], t[1], f"{path}:{n}"))
    elif kind == "task-file":
        for n, line in enumerate(open(path), 1):
            if not line.strip() or line.startswith("#"):
                continue
            f = line.rstrip("\n").split("\t")
            if len(f) < 5:
                refuse("INPUT", f"{path}:{n}: a task line has {len(f)} fields (need >= 5)")
            sets = by_name.get(f[1], set())
            if len(sets) > 1:
                refuse("HOLDOUT", f"{f[1]} ({path}:{n}) is listed under {sorted(sets)}: the set is ambiguous")
            pairs.append((next(iter(sets)) if sets else None, f[1], f"{path}:{n}"))
    elif kind == "rows":
        files = sorted(glob.glob(os.path.join(path, "**", "*.row"), recursive=True))
        if not files:
            refuse("INPUT", f"no .row file under {path}")
        for rf in files:
            kv = dict(l.rstrip("\n").split("=", 1) for l in open(rf) if "=" in l)
            if not kv.get("problem") or not kv.get("problem_set"):
                refuse("HOLDOUT", f"{rf}: no problem / problem_set echo line (the name cannot be checked)")
            pairs.append((kv["problem_set"], kv["problem"], rf))
    elif kind == "store":
        files = sorted(glob.glob(os.path.join(path, "**", "results.csv"), recursive=True))
        if not files:
            refuse("INPUT", f"no results.csv under {path}")
        for rf in files:
            with open(rf, newline="") as h:
                rows = csv.DictReader(l for l in h if not l.startswith("#"))
                if not rows.fieldnames or "problem" not in rows.fieldnames or "problem_set" not in rows.fieldnames:
                    refuse("INPUT", f"{rf}: no problem_set/problem columns")
                for n, r in enumerate(rows, 2):
                    pairs.append((r["problem_set"], r["problem"], f"{rf}:{n}"))

# --- the check: listed in a committed pin, TRAIN under the kit's split policy, not refused by the guard
bad = []
names = sorted({(s, p) for s, p, _ in pairs if s is not None})
for s, p, where in pairs:
    if s is None:
        bad.append(f"HOLDOUT {p} ({where}) is in no committed set pin (unknown)")
for (s, p) in names:
    if (s, p) not in known:
        bad.append(f"HOLDOUT {s}/{p} is in no committed set pin (unknown)")
    elif kit_split.assign(s, p) != kit_split.TRAIN:
        bad.append(f"HOLDOUT {s}/{p} is a HOLDOUT member ({kit_split.assign(s, p)})")
sd_doc = __import__("json").load(open(sd_pin))
sd_set = {(sd_doc["problem_set"], e["problem"]) for e in sd_doc["problems"]}
sd_names = sorted({p for s, p in names if (s, p) in sd_set})
if sd_names:
    g = subprocess.run([sys.executable, guard] + sd_names, capture_output=True, text=True)
    print(f"GUARD harness schema/holdout_guard.py on {len(sd_names)} small-dense name(s): rc {g.returncode}")
    if g.returncode == 3:
        bad.append(f"HOLDOUT holdout_guard.py rc 3: {g.stderr.strip()[:300]}")
    elif g.returncode != 0:
        bad.append(f"HOLDOUT holdout_guard.py rc {g.returncode} (not 0 or 3): {g.stderr.strip()[:300]}")
    for p in kit_holdout.refused(sd_names, sd_pin):
        bad.append(f"HOLDOUT {p} is refused by the kit's holdout guard (small-dense HOLDOUT)")
n = len({(s, p) for s, p, _ in pairs})
for line in bad:
    print(line)
if bad:
    done(2, "HOLDOUT", n)
if n == 0:
    refuse("NONVAC", "no problem name was read", rc=3)
print(f"TRAIN {n} name(s): " + " ".join(f"{s}/{p}" for s, p in names[:40]) + (" ..." if len(names) > 40 else ""))
done(0, "", n)
