#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""hvcheck: the shared measurement kit's round-independent verdict tool.

Three subcommands; every per-round table is DATA (TOML under tools/hvcheck/tables/), never code.

  hvcheck pass-set        --table T --xml X [--xml Y ...] [--out R]     ctest --output-junit pass set
  hvcheck pass-set        --table T --xml X --expand OUT                expand globs, write explicit table
  hvcheck mutations       --table T --output RUNNER_OUTPUT [--out R]    mutation-runner verdict
  hvcheck object-identity --table T --a DIR --b DIR [--a-src D --b-src D] [--out R]
  (table: [prefix_map], [[archive]], objects = [...], [install], [[executable]], [nm]; see tables/qpd-seam.toml)

rc: 0 pass; 1 finding (tokens FAILED REQUIRED-ABSENT REQUIRED-SKIPPED | SURVIVOR PARITY RESTORE-DIRTY |
OBJECT-DIFFERS INSTALL-DIFFERS SYMBOL-PRESENT); 2 refusal (INPUT, BASELINE, INVALID, COUNT, TABLE-DRIFT,
PREFIX-MAP); 3 vacuous (NONVAC). Precedence when several apply: 2, then 3, then 1.

--out writes a JSON file of schema "hvcheck-result/1" (see build_result). The lines printed to stdout are
the result's `lines`, followed by one trailer line `RESULT rc=<n> <tokens>` that is not part of the JSON.
Python 3.11+ standard library only. Builds nothing; runs only `nm` (object-identity --nm).
"""
import argparse
import ast
import datetime
import fnmatch
import glob as globmod
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import tomllib
import xml.etree.ElementTree as ET

SCHEMA = "hvcheck-result/1"
HERE = os.path.dirname(os.path.abspath(__file__))
RC2_TOKENS = {"INPUT", "BASELINE", "INVALID", "COUNT", "TABLE-DRIFT", "PREFIX-MAP"}
RC3_TOKENS = {"NONVAC"}
INFO_TOKENS = {"EQUIVALENT", "EXPANDED"}  # listed in `lines`, never findings: not in `tokens`, never move rc


class Refusal(Exception):
    """An input the tool cannot judge: becomes an INPUT finding, rc 2."""


class Report:
    def __init__(self, check, table_path):
        self.check = check
        self.table_path = os.path.abspath(table_path) if table_path else None
        self.lines = []
        self.counts = {}
        self.inputs = {}

    def find(self, token, text=""):
        self.lines.append("%s %s" % (token, text) if text else token)

    def add_input(self, path):
        p = os.path.abspath(path)
        if p not in self.inputs and os.path.isfile(p):
            self.inputs[p] = sha256_file(p)

    @property
    def tokens(self):
        return sorted({ln.split(" ", 1)[0] for ln in self.lines} - INFO_TOKENS)

    def rc(self):
        toks = set(self.tokens)
        if toks & RC2_TOKENS:
            return 2
        if toks & RC3_TOKENS:
            return 3
        return 1 if toks else 0


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def read_text(path, **kw):
    with open(path, **kw) as f:
        return f.read()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def git_blob_sha(path):
    data = read_bytes(path)
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def repo_info():
    """-> (toplevel or None, HEAD sha or None) of the checkout this tool lives in."""
    def run(*a):
        try:
            r = subprocess.run(["git", "-C", HERE] + list(a), capture_output=True, text=True)
        except OSError:
            return None
        return r.stdout.strip() if r.returncode == 0 else None
    top = run("rev-parse", "--show-toplevel")
    head = run("rev-parse", "HEAD")
    if head is not None and not re.fullmatch(r"[0-9a-f]{40}", head):
        head = None
    return top, head


def build_result(rep, rc):
    top, head = repo_info()
    me = os.path.abspath(__file__)
    rel = os.path.relpath(me, top) if top else "tools/hvcheck/hvcheck.py"
    table = None
    if rep.table_path and os.path.isfile(rep.table_path):
        table = {"path": rep.table_path, "sha256": sha256_file(rep.table_path)}
    else:
        table = {"path": rep.table_path or "", "sha256": ""}
    return {
        "format": SCHEMA,
        "check": rep.check,
        "rc": rc,
        "tokens": rep.tokens,
        "counts": rep.counts,
        "table": table,
        "inputs": [{"path": p, "sha256": s} for p, s in sorted(rep.inputs.items())],
        "tool": {"files": {rel.replace(os.sep, "/"): git_blob_sha(me)}},
        "hven_sha": head,
        "lines": list(rep.lines),
        "utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }


def finish(rep, out):
    rc = rep.rc()
    for ln in rep.lines:
        print(ln)
    print("RESULT rc=%d %s" % (rc, " ".join(rep.tokens) if rep.tokens else "PASS"))
    if out:
        with open(out, "w") as f:
            json.dump(build_result(rep, rc), f, indent=1)
            f.write("\n")
    return rc


def load_table(rep, path):
    if not path or not os.path.isfile(path):
        raise Refusal("table %s: missing" % path)
    rep.add_input(path)
    try:
        with open(path, "rb") as f:
            return tomllib.load(f)
    except (tomllib.TOMLDecodeError, OSError) as e:
        raise Refusal("table %s: unparseable (%s)" % (path, e))


def str_list(table, key, path="table"):
    v = table.get(key)
    if not isinstance(v, list) or not all(isinstance(s, str) for s in v):
        raise Refusal("%s: `%s` must be a list of strings" % (path, key))
    return v


# =================================================================================================
# pass-set
# =================================================================================================
def read_junit(path):
    """-> {name: 'passed'|'failed'|'skipped'}. A testcase is failed on a <failure>/<error> child,
    skipped on a <skipped> child or status="disabled", passed on status="run" with neither;
    any other shape is an unknown status (Refusal). A duplicate name is a Refusal."""
    if not os.path.isfile(path):
        raise Refusal("%s: missing" % path)
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as e:
        raise Refusal("%s: unparseable (%s)" % (path, e))
    cases = list(root.iter("testcase"))
    if not cases:
        raise Refusal("%s: no testcase element" % path)
    out = {}
    for tc in cases:
        name = tc.get("name")
        if not name:
            raise Refusal("%s: a testcase without a name" % path)
        if name in out:
            raise Refusal("%s: duplicate test name %s" % (path, name))
        tags = {c.tag for c in tc}
        if "failure" in tags or "error" in tags:
            out[name] = "failed"
        elif "skipped" in tags or tc.get("status") == "disabled":
            out[name] = "skipped"
        elif tc.get("status") == "run":
            out[name] = "passed"
        else:
            raise Refusal("%s: testcase %s has unknown status %r (not passed/failed/skipped)"
                          % (path, name, tc.get("status")))
    return out


def is_glob(pat):
    return any(c in pat for c in "*?[")


def cmd_pass_set(a):
    rep = Report("pass-set", a.table)
    rep.counts = {"tests_total": 0, "required": 0, "required_passed": 0, "failed": 0}
    try:
        table = load_table(rep, a.table)
        required = str_list(table, "required", a.table)
        xmls = list(a.xml or []) + list(a.xmls or [])
        if not xmls:
            raise Refusal("no XML given")
        runs = []
        bad = False
        for x in xmls:
            rep.add_input(x)
            try:
                runs.append((x, read_junit(x)))
            except Refusal as e:
                rep.find("INPUT", str(e))
                bad = True
        if bad:
            return finish(rep, a.out)
        labels = {}
        for x, _ in runs:
            labels[x] = os.path.basename(x)
        if len(set(labels.values())) != len(labels):
            labels = {x: x for x, _ in runs}
        union = sorted({n for _, r in runs for n in r})
        rep.counts["tests_total"] = sum(len(r) for _, r in runs)
        rep.counts["failed"] = sum(1 for _, r in runs for s in r.values() if s == "failed")
        explicit, unmatched = [], []
        for pat in required:
            if is_glob(pat):
                m = [n for n in union if fnmatch.fnmatchcase(n, pat)]
                if m:
                    explicit.extend(m)
                else:
                    unmatched.append(pat)
            else:
                explicit.append(pat)
        explicit = sorted(set(explicit))
        if a.expand:
            if unmatched:
                for pat in unmatched:
                    rep.find("REQUIRED-ABSENT", "%s: glob matched no test in any XML" % pat)
                return finish(rep, a.out)
            if not explicit:
                rep.find("NONVAC", "the required list is empty")
                return finish(rep, a.out)
            with open(a.expand, "w") as f:
                f.write("# Expanded by `hvcheck pass-set --expand` from %s (sha256 %s)\n"
                        % (os.path.abspath(a.table), sha256_file(a.table)))
                f.write("# against: %s\n" % ", ".join(os.path.abspath(x) for x, _ in runs))
                f.write("required = [\n")
                for n in explicit:
                    f.write("  %s,\n" % json.dumps(n))
                f.write("]\n")
            rep.counts["required"] = len(explicit)
            rep.find("EXPANDED", "%d names -> %s" % (len(explicit), os.path.abspath(a.expand)))
            return finish(rep, a.out)
        if not required:
            rep.find("NONVAC", "the required list is empty")
        for x, r in runs:
            for n in sorted(r):
                if r[n] == "failed":
                    rep.find("FAILED", "%s: %s" % (labels[x], n))
        for pat in unmatched:
            rep.find("REQUIRED-ABSENT", "%s: glob matched no test in any XML" % pat)
        passed_all = 0
        for n in explicit:
            ok = True
            for x, r in runs:
                st = r.get(n)
                if st is None:
                    rep.find("REQUIRED-ABSENT", "%s: %s" % (labels[x], n))
                    ok = False
                elif st == "skipped":
                    rep.find("REQUIRED-SKIPPED", "%s: %s" % (labels[x], n))
                    ok = False
                elif st == "failed":
                    ok = False  # already a FAILED finding
            passed_all += ok
        rep.counts["required"] = len(explicit) + len(unmatched)
        rep.counts["required_passed"] = passed_all
        return finish(rep, a.out)
    except Refusal as e:
        rep.find("INPUT", str(e))
        return finish(rep, a.out)


# =================================================================================================
# mutations
# =================================================================================================
KILLED_SUFFIX = re.compile(r"^(.*?)(\((?:CRASHED|NO TEST RAN)\))?$")
QPD_ROW = re.compile(r"^\| (?P<id>\S+) \| (?P<what>.*) \| (?P<killers>[^|]*) \| "
                     r"(?P<res>KILLED|SURVIVED|BUILD-FAIL|BAD-SPEC \([^|]*\)) \| (?P<fail>[^|]*) \|$")
QPCS_ROW = re.compile(r"^(?P<st>KILLED|SURVIVED|PARITY) (?P<id>\S+) killers=(?P<k>\[.*?\]) "
                      r"killed_by=(?P<kb>\[.*?\]) failed=(?P<f>\[.*?\])  # ")
L4_ROW = re.compile(r"^(?P<id>\S+)\s+(?P<st>KILLED|SURVIVED|INVALID)\s")


class Row:
    def __init__(self, mid, status, killers=None, failing=(), line=""):
        self.id, self.status, self.killers, self.failing, self.line = mid, status, killers, list(failing), line


class Parsed:
    def __init__(self):
        self.rows = []
        self.baseline_ok = False
        self.baseline_bad = []   # lines
        self.invalid = []        # (id or None, text)
        self.restored = None
        self.result_rc = None
        self.errors = []


def parse_qpd_md(text):
    p = Parsed()
    for ln in text.splitlines():
        if ln.startswith("BASELINE ABORT") or ln.startswith("BASELINE BUILD FAILED"):
            p.baseline_bad.append(ln[:200])
        elif re.match(r"^baseline: all \d+ named killers run and pass clean", ln):
            p.baseline_ok = True
        elif ln.startswith("|"):
            if re.match(r"^\| id \|", ln) or re.match(r"^\|[-| ]+\|$", ln):
                continue
            m = QPD_ROW.match(ln)
            if not m:
                p.errors.append("unparseable table row: %s" % ln[:160])
                continue
            fail = [s.strip() for s in m["fail"].split(",") if s.strip()]
            kl = [s for s in m["killers"].strip().split(":") if s]
            p.rows.append(Row(m["id"], m["res"].split(" ")[0], kl, fail, ln))
        else:
            m = re.match(r"^restored tree rebuilt and killers pass clean: (True|False)$", ln)
            if m:
                p.restored = m[1] == "True"
    return p


def parse_qpcs_run(text):
    p = Parsed()
    for ln in text.splitlines():
        m = QPCS_ROW.match(ln)
        if m:
            try:
                k, kb, f = (ast.literal_eval(m[g]) for g in ("k", "kb", "f"))
            except (ValueError, SyntaxError):
                p.errors.append("unparseable row: %s" % ln[:160])
                continue
            p.rows.append(Row(m["id"], m["st"], list(k), list(f), ln))
        elif ln.startswith("INVALID "):
            mm = re.match(r"^INVALID (\S+?)(?::| \()", ln)
            p.invalid.append((mm[1] if mm else None, ln[:200]))
        elif ln.startswith("BASELINE "):
            p.baseline_bad.append(ln[:200])
        elif re.match(r"^baseline: \S+ passes all \d+ named killers", ln):
            p.baseline_ok = True
        else:
            m = re.match(r"^RESULT rc=(\d+)", ln)
            if m:
                p.result_rc = int(m[1])
    return p


def parse_l4_run(text):
    p = Parsed()
    summary = False
    for ln in text.splitlines():
        if ln.startswith("ANCHOR CHECK FAILED"):
            p.invalid.append((None, ln[:200]))
        elif ln.startswith("baseline (unmutated replay vs offline)"):
            p.baseline_ok = True
        elif ln.startswith("summary:"):
            summary = True
        elif ln.startswith(("DIAG ", "    ")):
            continue
        else:
            m = L4_ROW.match(ln)
            if m:
                if m["st"] == "INVALID":
                    p.invalid.append((m["id"], ln[:200]))
                else:
                    p.rows.append(Row(m["id"], m["st"], None, [], ln))
    if not summary:
        p.errors.append("no `summary:` line (the runner did not finish)")
    return p


PARSERS = {"qpd-md": parse_qpd_md, "qpcs-run": parse_qpcs_run, "l4-run": parse_l4_run}


def strip_suffix(name):
    m = KILLED_SUFFIX.match(name)
    return m[1], (m[2] or "")


def cmd_mutations(a):
    rep = Report("mutations", a.table)
    rep.counts = {"mutants": 0, "killed": 0, "equivalent": 0, "survivors": 0}
    try:
        table = load_table(rep, a.table)
        fmt = table.get("format")
        if fmt not in PARSERS:
            raise Refusal("table: format must be one of %s, got %r" % (sorted(PARSERS), fmt))
        expected = table.get("expected_count")
        if not isinstance(expected, int) or isinstance(expected, bool) or expected < 0:
            raise Refusal("table: expected_count must be a non-negative integer")
        muts = table.get("mutants")
        if not isinstance(muts, dict):
            raise Refusal("table: [mutants.<id>] tables missing")
        equiv = table.get("equivalent", {})
        if not isinstance(equiv, dict):
            raise Refusal("table: `equivalent` must be a table id = reason")
        for mid, spec in muts.items():
            if not isinstance(spec, dict) or not isinstance(spec.get("killers", []), list):
                raise Refusal("table: mutants.%s needs a `killers` list" % mid)
        if not os.path.isfile(a.output):
            raise Refusal("runner output %s: missing" % a.output)
        rep.add_input(a.output)
        text = read_text(a.output, errors="replace")
        p = PARSERS[fmt](text)
    except Refusal as e:
        rep.find("INPUT", str(e))
        return finish(rep, a.out)

    status_only = fmt == "l4-run"
    for e in p.errors:
        rep.find("INPUT", e)
    for ln in p.baseline_bad:
        rep.find("BASELINE", ln)
    if not p.baseline_ok and not p.baseline_bad:
        rep.find("INPUT", "no baseline-clean line in the runner output (a truncated or foreign file)")
    for mid, ln in p.invalid:
        rep.find("INVALID", ln)
    if fmt == "qpd-md" and p.restored is None and not p.baseline_bad:
        rep.find("INPUT", "no `restored tree ... clean:` line in the runner output")
    if p.result_rc == 2 and not (p.baseline_bad or p.invalid or p.errors):
        rep.find("INPUT", "the runner itself reported rc=2")
    if fmt == "qpcs-run" and p.result_rc is None and not p.baseline_bad:
        rep.find("INPUT", "no `RESULT rc=` line in the runner output")

    ids = [r.id for r in p.rows]
    for d in sorted({i for i in ids if ids.count(i) > 1}):
        rep.find("INPUT", "duplicate mutant row %s" % d)
    rep.counts["mutants"] = len(p.rows)
    rep.counts["equivalent"] = len(equiv)
    if len(p.rows) != expected:
        rep.find("COUNT", "runner output has %d mutants, the table expects %d" % (len(p.rows), expected))
    known = set(muts) | set(equiv)
    for i in sorted(set(ids) - known):
        rep.find("COUNT", "mutant %s is not in the table" % i)
    for i in sorted(set(muts) - set(ids)):
        rep.find("COUNT", "table mutant %s is missing from the runner output" % i)
    if expected == 0:
        rep.find("NONVAC", "the table expects no mutants")

    killed = survivors = 0
    for i, r in sorted((r.id, r) for r in p.rows):
        if i in equiv:
            continue
        spec = muts.get(i)
        if spec is None:
            continue
        tk = list(spec.get("killers", []))
        parity = bool(spec.get("parity", False))
        if r.status in ("BUILD-FAIL", "BAD-SPEC"):
            rep.find("INVALID", "%s: runner status %s (a mutant that did not apply or compile kills nothing)"
                     % (i, r.status))
            continue
        if r.killers is not None and set(r.killers) != set(tk):
            rep.find("TABLE-DRIFT", "%s: runner names killers %s, the table names %s"
                     % (i, sorted(r.killers), sorted(tk)))
            continue
        if status_only:
            if r.status == "KILLED":
                killed += 1
            else:
                survivors += 1
                rep.find("SURVIVOR", "%s: %s" % (i, r.status))
            continue
        # which failing names are real failures (not a filter that matched no test)
        fails = []
        for f in r.failing:
            name, suf = strip_suffix(f)
            if suf != "(NO TEST RAN)":
                fails.append(name)
        named = [k for k in tk if k in fails]
        ok, why, tok = True, "", "SURVIVOR"
        if r.status not in ("KILLED",):
            ok, tok, why = False, ("PARITY" if r.status == "PARITY" else "SURVIVOR"), "runner status %s" % r.status
        if ok and not named:
            ok, why = False, ("killed only by unnamed tests %s" % sorted(set(fails))) if fails else "no named killer failed"
        if ok and parity and len(named) != len(tk):
            ok, tok, why = False, "PARITY", "parity mutant: killed by %s, named %s" % (named, tk)
        if ok:
            killed += 1
        else:
            survivors += 1
            rep.find(tok, "%s: %s" % (i, why))
    rep.counts["killed"] = killed
    rep.counts["survivors"] = survivors
    for i, why in sorted(equiv.items()):
        rep.find("EQUIVALENT", "%s: %s" % (i, why))
    if fmt == "qpd-md" and p.restored is False:
        rep.find("RESTORE-DIRTY", "the restored tree's killers do not pass clean")
    return finish(rep, a.out)


# =================================================================================================
# object-identity
# =================================================================================================
def read_ar(path):
    """-> [(name, bytes)] of an `ar` archive in member order (symbol tables excluded), equivalent to
    `ar t` plus `ar p` per member; long names (GNU `//`, BSD `#1/N`) resolved."""
    data = read_bytes(path)
    if data.startswith(b"!<thin>\n"):
        raise Refusal("%s: thin archives are not supported" % path)
    if not data.startswith(b"!<arch>\n"):
        raise Refusal("%s: not an ar archive" % path)
    pos, longnames, out = 8, b"", []
    while pos < len(data):
        hdr = data[pos:pos + 60]
        if len(hdr) < 60 or hdr[58:60] != b"`\n":
            raise Refusal("%s: corrupt member header at offset %d" % (path, pos))
        raw = hdr[:16].decode("latin-1").rstrip()
        try:
            size = int(hdr[48:58])
        except ValueError:
            raise Refusal("%s: corrupt member size at offset %d" % (path, pos))
        body = data[pos + 60:pos + 60 + size]
        pos += 60 + size + (size & 1)
        if raw in ("/", "/SYM64/"):
            continue
        if raw == "//":
            longnames = body
            continue
        if raw.startswith("/") and raw[1:].isdigit():
            off = int(raw[1:])
            end = longnames.find(b"/\n", off)
            name = longnames[off:end if end >= 0 else None].decode("latin-1")
        elif raw.startswith("#1/"):
            n = int(raw[3:])
            name = body[:n].rstrip(b"\0").decode("latin-1")
            body = body[n:]
        else:
            name = raw[:-1] if raw.endswith("/") else raw
        if name in ("__.SYMDEF", "__.SYMDEF SORTED", "__.SYMDEF_64"):
            continue
        out.append((name, body))
    return out


def norm_bytes(data, repl):
    for old, new in repl:
        data = data.replace(old, new)
    return data


def root_forms(path):
    forms = {os.path.abspath(path).rstrip("/"), os.path.realpath(path).rstrip("/")}
    return sorted(f for f in forms if f)


def replacements(pairs):
    """pairs: [(path, token)] -> [(bytes old, bytes new)], longest old first."""
    r = []
    for path, token in pairs:
        for f in root_forms(path):
            r.append((f.encode(), token.encode()))
    return sorted(r, key=lambda t: -len(t[0]))


def tree_files(root):
    out = {}
    for dp, dns, fns in os.walk(root):
        dns.sort()
        for fn in sorted(fns):
            full = os.path.join(dp, fn)
            out[os.path.relpath(full, root).replace(os.sep, "/")] = full
    return out


def read_norm(full, repl):
    if os.path.islink(full):
        return b"L:" + norm_bytes(os.readlink(full).encode(), repl)
    return b"F:" + norm_bytes(read_bytes(full), repl)


LIB_RE = re.compile(r"\.(a|so(\.\d+)*|dylib|lib)$")


def link_libs(line, cwd, roots_in_tree):
    """The library tokens of a link line -> {abs path: realpath}; Refusal on a missing library."""
    libs = {}
    for tok in shlex.split(line):
        if tok.startswith("-") or not LIB_RE.search(tok):
            continue
        p = tok if os.path.isabs(tok) else os.path.join(cwd, tok)
        if not os.path.exists(p):
            raise Refusal("link line library %s does not exist" % p)
        libs[os.path.normpath(p)] = os.path.realpath(p)
    return libs


def cmd_object_identity(a):
    rep = Report("object-identity", a.table)
    rep.counts = {"archive_members": 0, "install_files": 0, "executables": 0, "objects_compared": 0}
    try:
        table = load_table(rep, a.table)
        trees = {}
        for lab, d in (("A", a.a), ("B", a.b)):
            if not d or not os.path.isdir(d):
                raise Refusal("tree %s: %s is not a directory" % (lab, d))
            trees[lab] = os.path.abspath(d)
        srcs = {"A": a.a_src, "B": a.b_src}
        archives = table.get("archive", [])
        install = table.get("install")
        exes = table.get("executable", [])
        nm = table.get("nm")
        pm = table.get("prefix_map", {})
        loose = table.get("objects", [])
        if not archives and not install and not exes and not loose:
            rep.find("NONVAC", "the table configures no archive, install tree or executable")
            return finish(rep, a.out)

        # --- the -ffile-prefix-map precondition
        if pm.get("require"):
            ccps = pm.get("compile_commands", "compile_commands.json")
            ccps = [ccps] if isinstance(ccps, str) else list(ccps)
            for lab, ccp in [(l, c) for c in ccps for l in trees]:
                root = trees[lab]
                p = os.path.join(root, ccp)
                if not os.path.isfile(p):
                    raise Refusal("tree %s: %s is missing" % (lab, p))
                rep.add_input(p)
                try:
                    cc = json.loads(read_text(p))
                except (ValueError, OSError) as e:
                    raise Refusal("tree %s: %s unparseable (%s)" % (lab, p, e))
                if not isinstance(cc, list) or not cc:
                    rep.find("PREFIX-MAP", "tree %s: %s has no entries" % (lab, p))
                    continue
                lacking = [e.get("file", "?") for e in cc
                           if "-ffile-prefix-map" not in (e.get("command") or " ".join(e.get("arguments") or []))]
                if lacking:
                    rep.find("PREFIX-MAP", "tree %s: %d of %d compile commands lack -ffile-prefix-map (first: %s)"
                             % (lab, len(lacking), len(cc), lacking[0]))
        if "PREFIX-MAP" in rep.tokens:
            return finish(rep, a.out)

        # --- archives
        for ent in archives:
            rel = ent["path"] if isinstance(ent, dict) else ent
            mem = {}
            for lab, root in trees.items():
                p = os.path.join(root, rel)
                if not os.path.isfile(p):
                    raise Refusal("tree %s: archive %s is missing" % (lab, p))
                rep.add_input(p)
                mem[lab] = read_ar(p)
            na = [n for n, _ in mem["A"]]
            nb = [n for n, _ in mem["B"]]
            if not na:
                rep.find("NONVAC", "archive %s has no members in tree A" % rel)
            rep.counts["archive_members"] += len(na)
            if na != nb:
                oa, ob = sorted(set(na) - set(nb)), sorted(set(nb) - set(na))
                if oa or ob or sorted(na) != sorted(nb):
                    rep.find("OBJECT-DIFFERS", "%s: member list differs (only in A: %s; only in B: %s)"
                             % (rel, oa or "-", ob or "-"))
                else:
                    rep.find("OBJECT-DIFFERS", "%s: member order differs" % rel)
                da, db = dict(mem["A"]), dict(mem["B"])
                for n in sorted(set(da) & set(db)):
                    rep.counts["objects_compared"] += 1
                    if da[n] != db[n]:
                        rep.find("OBJECT-DIFFERS", "%s: member %s bytes differ" % (rel, n))
            else:
                for (n, ba), (_, bb) in zip(mem["A"], mem["B"]):
                    rep.counts["objects_compared"] += 1
                    if ba != bb:
                        rep.find("OBJECT-DIFFERS", "%s: member %s bytes differ" % (rel, n))

        # --- loose object files, byte for byte
        for o in loose:
            pa, pb = (os.path.join(trees[t], o) for t in "AB")
            for lab, p in (("A", pa), ("B", pb)):
                if not os.path.isfile(p):
                    raise Refusal("tree %s: object %s is missing" % (lab, p))
            rep.add_input(pa)
            rep.add_input(pb)
            rep.counts["objects_compared"] += 1
            if read_bytes(pa) != read_bytes(pb):
                rep.find("OBJECT-DIFFERS", "object %s bytes differ" % o)

        # --- the normalized install tree
        if install:
            idir = install["dir"]
            files = {}
            for lab, root in trees.items():
                p = os.path.join(root, idir)
                if not os.path.isdir(p):
                    raise Refusal("tree %s: install dir %s is missing" % (lab, p))
                if install.get("require_src_root", True) and not srcs[lab]:
                    raise Refusal("tree %s: --%s-src (the source root to normalize) is required" % (lab, lab.lower()))
                pairs = [(p, "/hven-install")] + ([(srcs[lab], "/hven-src")] if srcs[lab] else [])
                repl = replacements(pairs)
                files[lab] = {rel: read_norm(full, repl) for rel, full in tree_files(p).items()}
            union = sorted(set(files["A"]) | set(files["B"]))
            if not union:
                rep.find("NONVAC", "the install tree has no files")
            rep.counts["install_files"] = len(union)
            for rel in union:
                if rel not in files["B"]:
                    rep.find("INSTALL-DIFFERS", "%s: only in A" % rel)
                elif rel not in files["A"]:
                    rep.find("INSTALL-DIFFERS", "%s: only in B" % rel)
                elif files["A"][rel] != files["B"][rel]:
                    rep.find("INSTALL-DIFFERS", "%s: bytes differ after normalization" % rel)

        # --- executables
        for ex in exes:
            name = ex["name"]
            objs = {}
            for lab, root in trees.items():
                found = set()
                for o in ex.get("objects", []):
                    if not os.path.isfile(os.path.join(root, o)):
                        raise Refusal("tree %s: %s object %s is missing" % (lab, name, o))
                    found.add(o)
                for g in ex.get("object_globs", []):
                    for p in globmod.glob(os.path.join(root, g), recursive=True):
                        if os.path.isfile(p):
                            found.add(os.path.relpath(p, root).replace(os.sep, "/"))
                objs[lab] = sorted(found)
            rep.counts["executables"] += 1
            if not objs["A"]:
                rep.find("NONVAC", "executable %s has no objects in tree A" % name)
            for o in sorted(set(objs["A"]) - set(objs["B"])):
                rep.find("OBJECT-DIFFERS", "%s: object %s only in A" % (name, o))
            for o in sorted(set(objs["B"]) - set(objs["A"])):
                rep.find("OBJECT-DIFFERS", "%s: object %s only in B" % (name, o))
            for o in sorted(set(objs["A"]) & set(objs["B"])):
                pa, pb = (os.path.join(trees[t], o) for t in "AB")
                rep.add_input(pa)
                rep.add_input(pb)
                rep.counts["objects_compared"] += 1
                if read_bytes(pa) != read_bytes(pb):
                    rep.find("OBJECT-DIFFERS", "%s: object %s bytes differ" % (name, o))
            lf = ex.get("link_file")
            if lf:
                lines, libs = {}, {}
                for lab, root in trees.items():
                    p = os.path.join(root, lf)
                    if not os.path.isfile(p):
                        raise Refusal("tree %s: %s link file %s is missing" % (lab, name, p))
                    rep.add_input(p)
                    raw = read_text(p).strip()
                    build = os.path.join(root, ex.get("build_dir", "build"))
                    pairs = [(build, "/hven-build"), (root, "/hven-tree")] + \
                            ([(srcs[lab], "/hven-src")] if srcs[lab] else [])
                    repl = replacements(pairs)
                    lines[lab] = norm_bytes(raw.encode(), repl).decode(errors="replace")
                    cwd = os.path.join(root, ex.get("link_cwd", "."))
                    ext = {}
                    for ap, rp in link_libs(raw, cwd, []).items():
                        inside = any(rp == r or rp.startswith(r + "/")
                                     for r in root_forms(build) + ([os.path.realpath(srcs[lab])] if srcs[lab] else []))
                        if not inside:
                            key = norm_bytes(ap.encode(), repl).decode(errors="replace")
                            ext[key] = sha256_file(rp)
                    libs[lab] = ext
                if lines["A"] != lines["B"]:
                    rep.find("OBJECT-DIFFERS", "%s: link line differs after prefix mapping" % name)
                for k in sorted(set(libs["A"]) | set(libs["B"])):
                    sa, sb = libs["A"].get(k), libs["B"].get(k)
                    if sa != sb:
                        rep.find("OBJECT-DIFFERS", "%s: external library %s sha256 differs (A %s, B %s)"
                                 % (name, k, sa or "absent", sb or "absent"))

        # --- the nm check
        if nm:
            rx = re.compile(nm["regex"])
            for lab, root in trees.items():
                for rel in nm["targets"]:
                    p = os.path.join(root, rel)
                    if not os.path.isfile(p):
                        raise Refusal("tree %s: nm target %s is missing" % (lab, p))
                    try:
                        r = subprocess.run(["nm", "-C", p], capture_output=True, text=True)
                    except OSError as e:
                        raise Refusal("nm cannot run (%s)" % e)
                    if r.returncode != 0:
                        raise Refusal("nm failed on %s: %s" % (p, r.stderr.strip()[:200]))
                    hits = [ln for ln in r.stdout.splitlines() if rx.search(ln)]
                    for h in hits[:20]:
                        rep.find("SYMBOL-PRESENT", "%s %s: %s" % (lab, rel, h.strip()))
        return finish(rep, a.out)
    except Refusal as e:
        rep.find("INPUT", str(e))
        return finish(rep, a.out)


# =================================================================================================
def main(argv=None):
    ap = argparse.ArgumentParser(prog="hvcheck", description=__doc__.split("\n")[1])
    sub = ap.add_subparsers(dest="cmd", required=True)
    ps = sub.add_parser("pass-set")
    ps.add_argument("--table", required=True)
    ps.add_argument("--xml", action="append")
    ps.add_argument("xmls", nargs="*")
    ps.add_argument("--expand", metavar="OUT", help="write the expanded explicit-list table to OUT instead of judging")
    ps.add_argument("--out")
    ps.set_defaults(fn=cmd_pass_set)
    mu = sub.add_parser("mutations")
    mu.add_argument("--table", required=True)
    mu.add_argument("--output", required=True, help="the mutation runner's output file")
    mu.add_argument("--out")
    mu.set_defaults(fn=cmd_mutations)
    oi = sub.add_parser("object-identity")
    oi.add_argument("--table", required=True)
    oi.add_argument("--a", required=True, help="tree A root")
    oi.add_argument("--b", required=True, help="tree B root")
    oi.add_argument("--a-src", help="tree A's source root, normalized to /hven-src")
    oi.add_argument("--b-src", help="tree B's source root, normalized to /hven-src")
    oi.add_argument("--out")
    oi.set_defaults(fn=cmd_object_identity)
    args = ap.parse_args(argv)
    try:
        return args.fn(args)
    except Exception as e:  # never a traceback as a verdict: an unexpected failure is an INPUT refusal
        rep = Report(args.cmd, getattr(args, "table", None))
        rep.find("INPUT", "internal error: %s: %s" % (type(e).__name__, e))
        return finish(rep, getattr(args, "out", None))


if __name__ == "__main__":
    sys.exit(main())
