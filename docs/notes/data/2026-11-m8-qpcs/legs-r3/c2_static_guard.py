#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""The C2 static guard (leg L0; R1 on each commit).

Spec: AMENDMENT-QPCS-M8 section 1.2 (rules G1-G6 and the five fail-closed branches), frozen in
DECLARATION-QPCS-legs-r3 r3-4.6 and read under DECLARATION-QPCS-legs-r4 r4-4 row 4 (the base
argument is f02e11035; this script embeds no base: it is always an argument).

usage: c2_static_guard.py <repo> <base> <commit> [--require-src-change] [--instruments FILE]

  <repo>     path of the repository (any git work tree or bare repo holding both revisions)
  <base>     the baseline revision (f02e11035 under r4)
  <commit>   the commit under check
  --require-src-change   an empty changed-file list is rc 2 EMPTY-SET (R1 passes it at 2', 3', 4'
                         and RDA'); without it an empty list is rc 0 (the base-against-itself control)
  --instruments FILE     the INSTRUMENTS.txt to R-SELF-check against (default: legs-r3/INSTRUMENTS.txt
                         next to this script; when that file does not exist the instrument is reported
                         UNPINNED and runs, as at R1 and during stage-2 rehearsal, before it is
                         registered). When the file exists, every line naming this script must carry
                         this script's git blob sha, else rc 2 R-SELF.

Output: the first lines are the R-SELF blob line and a provenance stamp (r3-4.1 R-SELF). Then one
line per rule: `G<k> PASS` or `G<k> FAIL <file>:<line>: <text>`; a refusal line begins with its rule
token (R-SELF, BAD-COMMIT, PP-FORM, PP-UNBALANCED, UNREADABLE, EMPTY-SET). The last line is
`RESULT rc=<n> <tokens>`.

rc 0: G1-G6 pass.  rc 1: any rule failed.  rc 2: a fail-closed branch (precedence over rc 1):
  1. an HVEN_TESTING conditional in any form other than `#ifdef HVEN_TESTING` / `#else` / `#endif`
     (an `#elif` belonging to one included)                                              PP-FORM
  2. unbalanced preprocessor nesting (any #if-family opener without #endif, an #endif/#else/#elif with
     no opener, a second #else in one frame)                                             PP-UNBALANCED
  3. an unreadable changed file: a path `git diff --name-status` says exists at a revision (A: at
     <commit>; D: at <base>; M: both) where `git show` fails or the bytes are not valid UTF-8
     (a path absent on one side is an EXPECTED absence, read as the empty file)           UNREADABLE
  4. a revision argument that does not resolve                                           BAD-COMMIT
  5. with --require-src-change, an empty changed-file list                               EMPTY-SET
  (R-SELF: the blob sha of this script differs from its INSTRUMENTS.txt line)            R-SELF

The guard is a LEXICAL SCREEN, necessary and not sufficient (AMENDMENT 1.2, last paragraph): rc 0 is
never evidence that C2 is absent. It does not see indirect calls, status assignment through a
variable or ternary, an assignment moved under a new branch, or enforcement routed through a permitted
refusal kind. Comments are stripped (string literals are not: a token inside a string still counts).

Rules, over every file under src/ and include/ that the diff lists (added and deleted included), in
two views -- PRODUCTION (every `#ifdef HVEN_TESTING` arm dropped, the `#else` arm kept) and TEST
(HVEN_TESTING defined: the ifdef arm kept, the else arm dropped):
  G1  the token `kDataHalf` anywhere under src/ or include/ at <commit> (whole tree; the two views
      together cover all text, so the union is the comment-stripped text)
  G2  no `enum class CertificateRefusal { ... }` lists an enumerator outside {kNone, kBound, kSign,
      kRowGrayDefer} (an opaque declaration lists nothing and passes; absence passes)
  G3  no write of `certificate_gate_refusals` (prefix/postfix ++/--, any assignment operator but ==;
      a member declaration `Index certificate_gate_refusals = 0;` is not a write) beyond the number of
      writes present at <base> in that file and view
  G4  no text `certificate_reading(` or `certificate_data_half_holds(` outside
      src/qp/walk/stationarity_witness.cpp beyond the occurrences at <base> in that file and view
  G5  in src/qp/walk/stationarity_witness.cpp (both views, when the diff lists it and it exists at
      <commit>): none of the tokens QpStatus, `status =`, certificate_gate_refusals,
      certificate_bound_refusals, certificate_sign_refusals
  G6  production view, every changed file under src/: the multiset of RHS values of lines matching
      `status\\s*=\\s*QpStatus::k\\w+` added against <base> is a sub-multiset of the removed ones; test
      view: the same, plus exactly one additional `kNumericalError` allowed in all (the re-homed seam).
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

HERE = os.path.dirname(os.path.abspath(__file__))
ALLOWED_ENUMERATORS = {"kNone", "kBound", "kSign", "kRowGrayDefer"}
WITNESS_CPP = "src/qp/walk/stationarity_witness.cpp"
COND_RE = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif|elifdef|elifndef|else|endif)\b(.*)$", re.S)
TESTING_RE = re.compile(r"\bHVEN_TESTING\b")


class Refusal(Exception):
    def __init__(self, token, msg):
        super().__init__(msg)
        self.token = token
        self.msg = msg


def git(repo, *args, check=True):
    r = subprocess.run(["git", "-C", repo] + list(args), capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError("git %s failed: %s" % (" ".join(args), r.stderr.decode("utf-8", "replace").strip()))
    return r


# ---- R-SELF and the provenance stamp ---------------------------------------------------------------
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
    """Returns None when pinned and equal or UNPINNED; a message string on mismatch."""
    path = instruments or os.path.join(HERE, "INSTRUMENTS.txt")
    if not os.path.exists(path):
        if instruments:
            return "INSTRUMENTS file %s does not exist" % instruments
        print("R-SELF UNPINNED (no INSTRUMENTS.txt next to the script; stage-2 rehearsal / R1 use)")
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


# ---- lexing ----------------------------------------------------------------------------------------
def strip_comments(text):
    """Blank every comment (newlines kept, so line numbers survive); string and character literals
    are lexed (so `//` inside a string is not a comment) and kept verbatim."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = i
            while j < n and text[j] != "\n":
                if text[j] == "\\" and j + 1 < n and text[j + 1] == "\n":
                    out.append(" \n")
                    j += 2
                    continue
                out.append(" ")
                j += 1
            i = j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join("\n" if ch == "\n" else " " for ch in text[i:j]))
            i = j
        elif c == '"':
            # raw string literal: R"delim( ... )delim" (prefix letters already emitted)
            if i > 0 and text[i - 1] == "R" and (i < 2 or not (text[i - 2].isalnum() or text[i - 2] == "_")
                                                 or text[i - 2:i] in ("u8",) or text[i - 2] in "LuU"):
                m = re.match(r'"([^()\\ \t\n]{0,16})\(', text[i:])
                if m:
                    end = text.find(")" + m.group(1) + '"', i)
                    j = n if end < 0 else end + len(m.group(1)) + 2
                    out.append(text[i:j])
                    i = j
                    continue
            j = i + 1
            while j < n and text[j] != '"':
                if text[j] == "\\":
                    j += 1
                if j < n and text[j] == "\n":
                    break
                j += 1
            j = min(j + 1, n)
            out.append(text[i:j])
            i = j
        elif c == "'":
            k = i - 1
            while k >= 0 and (text[k].isalnum() or text[k] in "_."):
                k -= 1
            tok = text[k + 1:i]
            if tok and tok[0].isdigit():  # a digit separator, 1'000
                out.append(c)
                i += 1
                continue
            j = i + 1
            while j < n and text[j] != "'":
                if text[j] == "\\":
                    j += 1
                if j < n and text[j] == "\n":
                    break
                j += 1
            j = min(j + 1, n)
            out.append(text[i:j])
            i = j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def views(path, text):
    """The (production, test) views of one file's comment-stripped text: two lists of
    (line number, text) with every conditional-directive line blanked and the inactive arms of
    `#ifdef HVEN_TESTING` frames removed. Raises Refusal on a non-canonical or unbalanced form."""
    lines = strip_comments(text).split("\n")
    prod, test = [], []
    stack = []  # frames: dict(kind='testing'|'other', arm='if'|'else')
    i = 0
    while i < len(lines):
        ln = lines[i]
        lineno = i + 1
        m = COND_RE.match(ln) if ln.lstrip().startswith("#") else None
        if m:
            # a directive may continue over backslash-newline
            full = ln
            extra = 0
            while full.rstrip().endswith("\\") and i + extra + 1 < len(lines):
                extra += 1
                full = full.rstrip()[:-1] + " " + lines[i + extra]
            m = COND_RE.match(full)
            kw, rest = m.group(1), m.group(2)
            opener = kw in ("if", "ifdef", "ifndef")
            if opener:
                if TESTING_RE.search(rest):
                    if not (kw == "ifdef" and re.fullmatch(r"\s*HVEN_TESTING\s*", rest)):
                        raise Refusal("PP-FORM", "%s:%d: HVEN_TESTING conditional not in the form "
                                      "`#ifdef HVEN_TESTING`: %s" % (path, lineno, full.strip()))
                    stack.append(dict(kind="testing", arm="if", line=lineno))
                else:
                    stack.append(dict(kind="other", arm="if", line=lineno))
            elif kw in ("elif", "elifdef", "elifndef"):
                if not stack:
                    raise Refusal("PP-UNBALANCED", "%s:%d: #%s with no opener" % (path, lineno, kw))
                if stack[-1]["kind"] == "testing" or TESTING_RE.search(rest):
                    raise Refusal("PP-FORM", "%s:%d: #%s on an HVEN_TESTING conditional: %s"
                                  % (path, lineno, kw, full.strip()))
            elif kw == "else":
                if not stack or stack[-1]["arm"] == "else":
                    raise Refusal("PP-UNBALANCED", "%s:%d: #else with no (or an already-else) opener"
                                  % (path, lineno))
                stack[-1]["arm"] = "else"
            else:  # endif
                if not stack:
                    raise Refusal("PP-UNBALANCED", "%s:%d: #endif with no opener" % (path, lineno))
                stack.pop()
            for k in range(extra + 1):
                prod.append((i + k + 1, ""))
                test.append((i + k + 1, ""))
            i += extra + 1
            continue
        in_prod = all(not (f["kind"] == "testing" and f["arm"] == "if") for f in stack)
        in_test = all(not (f["kind"] == "testing" and f["arm"] == "else") for f in stack)
        prod.append((lineno, ln if in_prod else ""))
        test.append((lineno, ln if in_test else ""))
        i += 1
    if stack:
        raise Refusal("PP-UNBALANCED", "%s:%d: conditional opened here is never closed"
                      % (path, stack[-1]["line"]))
    return prod, test


# ---- the rule scanners over one view -----------------------------------------------------------------
WRITE_AFTER = re.compile(r"\s*(\+\+|--|<<=|>>=|[-+*/%&|^]=|=(?!=))")
WRITE_BEFORE = re.compile(r"(\+\+|--)\s*[\w:.\[\]()>-]*$")  # ++counters.certificate_gate_refusals


def g3_writes(view):
    """Lines carrying a write of certificate_gate_refusals."""
    hits = []
    for lineno, ln in view:
        for m in re.finditer(r"\bcertificate_gate_refusals\b", ln):
            before, after = ln[:m.start()], ln[m.end():]
            if WRITE_BEFORE.search(before):
                hits.append((lineno, ln.strip()))
                continue
            if re.match(r"\s*\[", after):
                continue
            if not WRITE_AFTER.match(after):
                continue
            # a member declaration `Index certificate_gate_refusals = 0;`: the token follows a type
            # name directly (an identifier char before it that is not a member access)
            prev = before.rstrip()
            if prev and (prev[-1].isalnum() or prev[-1] == "_") and not before.endswith((".", ">")):
                if not re.search(r"(\.|->)\s*$", before):
                    continue
            hits.append((lineno, ln.strip()))
    return hits


def g4_calls(view):
    return [(n, ln.strip()) for n, ln in view
            if re.search(r"\b(certificate_reading|certificate_data_half_holds)\s*\(", ln)]


STATUS_RE = re.compile(r"status\s*=\s*QpStatus::(k\w+)")


def status_multiset(view):
    c = collections.Counter()
    for _n, ln in view:
        for m in STATUS_RE.finditer(ln):
            c[m.group(1)] += 1
    return c


G5_TOKENS = [re.compile(p) for p in (r"\bQpStatus\b", r"\bstatus\s*=(?!=)", r"\bcertificate_gate_refusals\b",
                                     r"\bcertificate_bound_refusals\b", r"\bcertificate_sign_refusals\b")]


def g2_enum_violations(view):
    """Enumerators outside the allowed four in any `enum class CertificateRefusal {...}`."""
    text = "\n".join(ln for _n, ln in view)
    bad = []
    for m in re.finditer(r"\benum\s+class\s+CertificateRefusal\b\s*(?::\s*[\w:\s]+?)?\s*(\{|;)", text):
        if m.group(1) == ";":
            continue
        end = text.find("}", m.end())
        body = text[m.end():end if end >= 0 else len(text)]
        line = text.count("\n", 0, m.start()) + 1
        for item in body.split(","):
            name = re.match(r"\s*(\w+)", item)
            if name and name.group(1) not in ALLOWED_ENUMERATORS:
                bad.append((line, "enumerator %s" % name.group(1)))
    return bad


# ---- reading revisions -------------------------------------------------------------------------------
def read_rev(repo, rev, path, strict):
    r = git(repo, "show", "%s:%s" % (rev, path), check=False)
    if r.returncode != 0:
        raise Refusal("UNREADABLE", "%s: git show %s:%s failed: %s"
                      % (path, rev, path, r.stderr.decode("utf-8", "replace").strip()))
    try:
        return r.stdout.decode("utf-8")
    except UnicodeDecodeError as e:
        if strict:
            raise Refusal("UNREADABLE", "%s: bytes at %s are not valid UTF-8 (%s)" % (path, rev, e))
        return r.stdout.decode("latin-1")


def main():
    argv = sys.argv[1:]
    require = "--require-src-change" in argv
    argv = [a for a in argv if a != "--require-src-change"]
    instruments = None
    if "--instruments" in argv:
        k = argv.index("--instruments")
        instruments = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) != 3:
        print(__doc__)
        return 2
    repo, base_arg, commit_arg = argv
    blob = self_blob()
    stamp(blob)
    bad = check_self(blob, instruments)
    if bad:
        print("R-SELF %s" % bad)
        print("RESULT rc=2 R-SELF")
        return 2
    try:
        return run(repo, base_arg, commit_arg, require)
    except Refusal as e:
        print("%s %s" % (e.token, e.msg))
        print("RESULT rc=2 %s" % e.token)
        return 2


def resolve(repo, rev):
    r = git(repo, "rev-parse", "--verify", "--quiet", rev + "^{commit}", check=False)
    if r.returncode != 0 or not r.stdout.strip():
        raise Refusal("BAD-COMMIT", "revision does not resolve to a commit: %s" % rev)
    return r.stdout.decode().strip()


def run(repo, base_arg, commit_arg, require):
    commit = resolve(repo, commit_arg)
    base = resolve(repo, base_arg)
    print("BASE %s COMMIT %s" % (base, commit))
    ns = git(repo, "diff", "--name-status", "--no-renames", "-z", base, commit, "--", "src", "include").stdout
    parts = ns.decode("utf-8", "replace").split("\0")
    changed = []  # (status, path)
    k = 0
    while k + 1 < len(parts):
        st, p = parts[k], parts[k + 1]
        if st:
            changed.append((st[0], p))
        k += 2
    print("CHANGED %d file(s) under src/ include/" % len(changed))
    if not changed and require:
        raise Refusal("EMPTY-SET", "the changed-file list is empty and --require-src-change was given")

    fails = collections.OrderedDict((g, []) for g in ("G1", "G2", "G3", "G4", "G5", "G6"))

    # reading + views of every changed file, both revisions; fail-closed first
    data = {}
    for st, path in changed:
        head_t = read_rev(repo, commit, path, True) if st in "AMT" else ""
        base_t = read_rev(repo, base, path, True) if st in "DMT" else ""
        data[path] = (st, views(path, base_t), views(path, head_t), head_t)

    # G1: the whole tree at <commit>
    ls = git(repo, "ls-tree", "-r", "-z", "--name-only", commit, "--", "src", "include").stdout
    for p in ls.decode("utf-8", "replace").split("\0"):
        if not p:
            continue
        if p in data:
            text = data[p][3]
        else:
            text = read_rev(repo, commit, p, False)
        for lineno, ln in enumerate(strip_comments(text).split("\n"), 1):
            if re.search(r"\bkDataHalf\b", ln):
                fails["G1"].append("%s:%d: %s" % (p, lineno, ln.strip()))

    test_extra_allow = 1  # one additional test-view kNumericalError, in all
    for path, (st, (bprod, btest), (hprod, htest), _head_text) in data.items():
        for vname, hv in (("prod", hprod), ("test", htest)):
            for lineno, txt in g2_enum_violations(hv):
                fails["G2"].append("%s:%d [%s view]: %s" % (path, lineno, vname, txt))
        for vname, hv, bv in (("prod", hprod, bprod), ("test", htest, btest)):
            hw, bw = g3_writes(hv), g3_writes(bv)
            if len(hw) > len(bw):
                for lineno, txt in hw:
                    fails["G3"].append("%s:%d [%s view; %d writes at head, %d at base]: %s"
                                       % (path, lineno, vname, len(hw), len(bw), txt))
            if path != WITNESS_CPP:
                hc, bc = g4_calls(hv), g4_calls(bv)
                if len(hc) > len(bc):
                    for lineno, txt in hc:
                        fails["G4"].append("%s:%d [%s view; %d at head, %d at base]: %s"
                                           % (path, lineno, vname, len(hc), len(bc), txt))
        if path == WITNESS_CPP and st in "AMT":
            for vname, hv in (("prod", hprod), ("test", htest)):
                for lineno, ln in hv:
                    for rx in G5_TOKENS:
                        if rx.search(ln):
                            fails["G5"].append("%s:%d [%s view]: %s" % (path, lineno, vname, ln.strip()))
                            break
        if path.startswith("src/"):
            for vname, hv, bv in (("prod", hprod, bprod), ("test", htest, btest)):
                h, b = status_multiset(hv), status_multiset(bv)
                added, removed = h - b, b - h
                excess = added - removed
                if vname == "test":
                    for _ in range(test_extra_allow):
                        if excess.get("kNumericalError", 0) > 0:
                            excess["kNumericalError"] -= 1
                            test_extra_allow -= 1
                            break
                excess = +excess
                if excess:
                    fails["G6"].append("%s [%s view]: added status assignments not matched by removed ones: %s"
                                       % (path, vname, dict(excess)))

    tokens = []
    for g, lst in fails.items():
        if lst:
            tokens.append(g)
            for item in lst:
                print("%s FAIL %s" % (g, item))
        else:
            print("%s PASS" % g)
    rc = 1 if tokens else 0
    print("RESULT rc=%d %s" % (rc, " ".join(tokens) if tokens else "PASS"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
