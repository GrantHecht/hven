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
(tests/solver/fixtures/options_dump/). Blank lines and lines starting with `#` are ignored.

Subcommands (a failure prints one line per problem to stdout and exits 1):
  apply DECL HEADER   stdin: the comment-stripped token stream of HEADER at BASE. Prints the stream
                      with each declared `member = old;` of HEADER replaced by `member = new;`.
                      Fails if a declaration matches the stream other than exactly once.
  fixtures DECL DIFF  DIFF: `git diff -U0` of the options-dump fixtures. Every changed line must be
                      a declared `-key = old` / `+key = new` line, and every declaration must
                      appear in the diff as both lines.
  headers DECL        Prints the declared headers, one per line.
  changelog DECL LOG  Fails unless the first CHANGELOG section names every declared member.
  consumer DECL OUT   OUT: the output of the base release's compat consumer (scripts/check_patch_compat.sh).
                      Accepts it only if its failure lines are EXACTLY the declared default changes,
                      each as the consumer words it: `<Engine>Options: stable default of '<key>' is
                      '<new>' in the library but '<old>' in this object`, and its failure count
                      equals their number. Prints `declared default change: ...` per accepted line.
"""
import re
import sys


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
        if len(f) != 7 or not all(f) or f[2] == f[3] or f[5] == f[6]:
            print(f"{path}:{n}: malformed declaration (want 7 fields, old != new): {raw}")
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
            pat = re.compile(r"(?<!\S)" + re.escape(f"{m} = {old};") + r"(?!\S)")
            hits = len(pat.findall(text))
            if hits != 1:
                bad.append(f"the declared change of {m} in {h} ({old} -> {new}) matches {hits} "
                           f"initializers in the base header, not exactly one: stale declaration")
            text = pat.sub(f"{m} = {new};", text)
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
        for _, m, _, _, k, do, dn in rows:
            allowed[f"-{k} = {do}"] = m
            allowed[f"+{k} = {dn}"] = m
        for l in open(argv[3], encoding="utf-8").read().splitlines():
            if l.startswith(("+++ ", "--- ", "@@")) or l[:1] not in "+-" or not l:
                continue
            if l in allowed:
                seen.add(l)
            else:
                bad.append(f"an options-dump fixture line changes without a declaration: {l}")
        for l, m in allowed.items():
            if l not in seen:
                bad.append(f"declared change of {m} is not in the options-dump fixture diff "
                           f"(missing line: {l}): stale declaration")
    elif cmd == "consumer":
        text = open(argv[3], encoding="utf-8", errors="replace").read().splitlines()
        want = []
        for h, m, _, _, k, do, dn in rows:
            stem = h.rsplit("/", 1)[-1].removesuffix(".h").split("_")
            eng = "".join(w.capitalize() for w in stem)
            want.append(f"consumer: FAIL: {eng}: stable default of '{k}' is '{dn}' in the library "
                        f"but '{do}' in this object")
        if not want:
            bad.append("the consumer failed and no default change is declared")
        got = [l for l in text if "FAIL" in l]
        for l in sorted(set(want) - set(got)):
            bad.append(f"the consumer did not report the declared default change: {l}")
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
        sec, started = [], False
        for l in open(argv[3], encoding="utf-8").read().splitlines():
            if l.startswith("### ") or l.startswith("## "):
                if started:
                    break
                started = True
                continue
            if started:
                sec.append(l)
        sec = "\n".join(sec)
        for _, m, old, new, *_ in rows:
            if not re.search(r"(?<![A-Za-z0-9_])" + re.escape(m) + r"(?![A-Za-z0-9_])", sec):
                bad.append(f"the CHANGELOG's first section does not name the changed default {m}")
    else:
        print(__doc__)
        return 2
    if bad:
        print("\n".join(bad))
        return 1
    return 0


sys.exit(main(sys.argv))
