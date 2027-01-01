#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""declared_defaults.py -- the default-value half of scripts/check_patch_surface.sh.

Until 1.0 a patch release may change the default VALUE of a public option, provided the change
is declared. The declaration is tests/compat/declared_default_changes.txt: one line per member,
fields separated by ` | `:

    header | member | old | new | dump key | dump old | dump new

`header` is the stable header holding the member initializer, `old`/`new` the initializer as
written there, and `dump key`/`dump old`/`dump new` the member's line in the options-dump fixtures
(tests/solver/fixtures/options_dump/). Blank lines and lines starting with `#` are ignored. `member` must be a plain identifier and
`old`/`new` must not contain ; { } ( ) , = # (see the checks below); a violation is exit 2.

Subcommands (a failure prints one line per problem to stdout and exits 1):
  apply DECL HEADER   stdin: the comment-stripped token stream of HEADER at BASE. Prints the stream
                      with each declared default of HEADER replaced by the new value. A declared
                      default is accepted in exactly two forms: `member = old;` with no leading
                      dot, or designated `.member = old` closed by `,` or `}`. The member name
                      must not be the tail of a longer name or of a member access. Fails if a
                      declaration matches the stream other than exactly once.
  fixtures DECL DIFF  DIFF is `git diff -U0` of the options-dump fixtures. Every changed line must
                      be a declared `-key = old` / `+key = new` line, and every declaration must
                      appear in the diff as both those lines. A perturbed fixture (its file name
                      contains `perturbed`) may also change a declared option by the reversed
                      `-key = new` / `+key = old` pair, but only when both lines are in that same
                      file and without counting toward the declaration's own appearance.
  headers DECL        Prints the declared headers, one per line.
  changelog DECL LOG  Fails unless the first CHANGELOG section names every declared member and gives its
                      old and new value within 120 characters after the name (numbers compare as
                      numbers, so 1e-3 matches 1.0e-3; `Type::` prefixes are ignored). The first
                      section opens at the first `## ` or `### ` heading and ends at the next
                      heading of the same or a higher level; its sub-headings stay inside it.
  consumer DECL OUT   OUT: the output of the base release's compat consumer (scripts/check_patch_compat.sh).
                      Accepts it only if its failure lines are EXACTLY the declared default changes,
                      each as the consumer words it: `<Engine>Options: stable default of '<key>' is
                      '<new>' in the library but '<old>' in this object`, and its failure count
                      equals their number. The engine is the declared header's struct; a `common.`
                      member of common_options.h is worded as the engine that carries it, and is
                      accepted from SqpOptions, IpmOptions or both, at least one.
                      Prints `declared default change: ...` per accepted line.
"""
import re
import sys

# A declaration's fields are pasted into token streams and matched against them, so they are
# restricted: `member` is a plain identifier; `old`/`new` are one initializer expression, which
# today needs only identifiers, `::`, digits, `.`, signs and letters (1.0e-3, 0.1,
# IpmRestorationMode::kOff). None of ; { } ( ) , = # (or a newline) may appear: such a character
# could hide a second header change inside a declared value. A real default that needs one (a
# braced or called initializer) must extend this set with the narrowest class that admits it.
MEMBER_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
VALUE_FORBIDDEN = re.compile(r"[;{}(),=#\n\r]")
HEADER_RE = re.compile(r"[A-Za-z0-9_./+-]+")


def malformed(f):
    """The first reason a split declaration is unacceptable, or None."""
    if len(f) != 7 or not all(f) or f[2] == f[3] or f[5] == f[6]:
        return "want 7 fields, old != new"
    if not HEADER_RE.fullmatch(f[0]):
        return "header is not a plain path"
    if not MEMBER_RE.fullmatch(f[1]):
        return "member is not a plain identifier"
    for v in (f[2], f[3]):
        if VALUE_FORBIDDEN.search(v):
            return "old/new contains one of ; { } ( ) , = # or a newline"
    return None


def notation_tokens(text):
    """(floats, identifiers) in a stretch of CHANGELOG text; identifiers keep the last `::` part."""
    nums = [float(m) for m in re.findall(r"(?<![A-Za-z0-9_.])[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", text)]
    ids = {m.rsplit("::", 1)[-1] for m in re.findall(r"[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*", text)}
    return nums, ids


def value_in(value, nums, ids):
    v = value.rsplit("::", 1)[-1]
    try:
        f = float(v)
    except ValueError:
        return v in ids
    return any(abs(f - n) <= 1e-12 * max(1.0, abs(f)) for n in nums)


def load(path):
    rows = []
    try:
        text = open(path, encoding="utf-8").read()
    except OSError as e:
        print(f"cannot read {path}: {e}")
        sys.exit(2)
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        f = [x.strip() for x in line.split(" | ")]
        why = malformed(f)
        if why:
            print(f"{path}:{n}: malformed declaration ({why}): {raw}")
            sys.exit(2)
        rows.append(f)
    return rows


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, rows = argv[1], load(argv[2])
    bad = []
    if cmd == "apply":
        header, text = argv[3], sys.stdin.read()
        for h, m, old, new, *_ in rows:
            if h != header:
                continue
            # A declared default is either a member initializer `member = old;`
            # with no leading dot, or a designated `.member = old` closed by `,`
            # or `}`. The name is not the tail of a longer name or member access.
            pat = re.compile(r"(?<![A-Za-z0-9_.:>)\]])(?:(?P<dot>\.)" +
                             re.escape(f"{m} = {old}") + r"(?=\s*[,}])|" +
                             re.escape(f"{m} = {old}") + r"(?=\s*;))")
            hits = len(pat.findall(text))
            if hits != 1:
                bad.append(f"the declared change of {m} in {h} ({old} -> {new}) matches {hits} "
                           f"initializers in the base header, not exactly one: stale declaration")
            text = pat.sub(lambda mt: f"{mt.group('dot') or ''}{m} = {new}", text)
        if bad:
            print("\n".join(bad))
            return 1
        sys.stdout.write(text)
        return 0
    if cmd == "headers":
        for h in sorted({r[0] for r in rows}):
            print(h)
        return 0
    if cmd == "fixtures":
        seen = set()
        allowed = {}
        reversed_pairs = []
        for _, m, _, _, k, do, dn in rows:
            allowed[f"-{k} = {do}"] = m
            allowed[f"+{k} = {dn}"] = m
            reversed_pairs.append((f"-{k} = {dn}", f"+{k} = {do}"))
        changes = {}
        path = None
        for l in open(argv[3], encoding="utf-8").read().splitlines():
            if l.startswith("--- "):
                path = l[6:] if l.startswith("--- a/") else None
                continue
            if l.startswith("+++ "):
                if l.startswith("+++ b/"):
                    path = l[6:]
                continue
            if l.startswith("@@") or l[:1] not in "+-" or not l:
                continue
            changes.setdefault(path, []).append(l)
        for path, lines in changes.items():
            present = set(lines)
            reversed_ok = set()
            if "perturbed" in (path or "").rsplit("/", 1)[-1]:
                for minus, plus in reversed_pairs:
                    if minus in present and plus in present:
                        reversed_ok.update((minus, plus))
            for l in lines:
                if l in allowed:
                    seen.add(l)
                elif l not in reversed_ok:
                    bad.append(f"an options-dump fixture line changes without a declaration: {l}")
        for l, m in allowed.items():
            if l not in seen:
                bad.append(f"declared change of {m} is not in the options-dump fixture diff "
                           f"(missing line: {l}): stale declaration")
    elif cmd == "consumer":
        text = open(argv[3], encoding="utf-8", errors="replace").read().splitlines()
        got = [l for l in text if "FAIL" in l]
        want = []
        for h, m, _, _, k, do, dn in rows:
            stem = h.rsplit("/", 1)[-1].removesuffix(".h").split("_")
            engines = ["".join(w.capitalize() for w in stem)]
            # CommonOptions is no engine of the consumer: it reports a shared member under each
            # engine that carries it, and an engine with its own default does not report.
            if h == "include/hven/solver/common_options.h" and k.startswith("common."):
                engines = ["SqpOptions", "IpmOptions"]
            lines = [f"consumer: FAIL: {e}: stable default of '{k}' is '{dn}' in the library "
                     f"but '{do}' in this object" for e in engines]
            hit = [l for l in lines if l in got]
            if not hit:
                bad.append(f"the consumer did not report the declared default change: {lines[0]}")
            want += hit
        if not rows:
            bad.append("the consumer failed and no default change is declared")
        for l in sorted(set(got) - set(want)):
            bad.append(f"the consumer reports a failure that is not a declared default change: {l}")
        if len(got) != len(set(got)):
            bad.append("the consumer repeats a failure line")
        counts = [l for l in text if re.search(r"; \d+ failure\(s\)$", l)]
        if len(counts) != 1 or int(re.search(r"; (\d+) failure", counts[0]).group(1)) != len(want):
            bad.append(f"the consumer's failure count is not the {len(want)} declared defaults: {counts}")
        if not bad:
            for l in want:
                print("declared default change: " + l.split("FAIL: ", 1)[1])
    elif cmd == "changelog":
        # The first section opens at the first "## " or "### " heading and runs to the next heading
        # of the same or a higher level, so its own sub-headings stay inside it.
        sec, level = [], 0
        for l in open(argv[3], encoding="utf-8").read().splitlines():
            m = re.match(r"(#+) ", l)
            if level:
                if m and len(m.group(1)) <= level:
                    break
                sec.append(l)
            elif m and len(m.group(1)) in (2, 3):
                level = len(m.group(1))
        sec = "\n".join(sec)
        for _, m, old, new, *_ in rows:
            hits = list(re.finditer(r"(?<![A-Za-z0-9_])" + re.escape(m) + r"(?![A-Za-z0-9_])", sec))
            if not hits:
                bad.append(f"the CHANGELOG's first section does not name the changed default {m}")
                continue
            # the old and the new value within 120 characters after a mention (1e-3 reads as 1.0e-3)
            ok = False
            for h in hits:
                nums, ids = notation_tokens(sec[h.end():h.end() + 120])
                if value_in(old, nums, ids) and value_in(new, nums, ids):
                    ok = True
                    break
            if not ok:
                bad.append(f"the CHANGELOG's first section does not give the old value {old} and the new value "
                           f"{new} of {m} within 120 characters after its name")
    else:
        print(__doc__)
        return 2
    if bad:
        print("\n".join(bad))
        return 1
    return 0


sys.exit(main(sys.argv))
