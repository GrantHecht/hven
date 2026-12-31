#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""declared_text.py -- the description-text half of scripts/check_patch_surface.sh.

A patch release may correct the DESCRIPTION of an entry in a stable header's table, provided the
change is declared. The declaration is tests/compat/declared_text_changes.txt: one line per entry,
fields separated by ` | `:

    header | table | entry | old sha256 | new sha256

`table` is the table macro (HVEN_SSN_COUNTERS_FIELDS), `entry` the first column of the row, and the
hashes those of the description before and after: the text between the quotes as the header spells
it (escapes unread), adjacent literals joined, in UTF-8. The texts run to thousands of characters
and are in the header's own diff, hence hashes. Blank lines and lines starting with `#` are ignored.

Only a description can be declared, and that is checked, at the base and at the head alike:
  - the table is one `#define TABLE(X) X(...) X(...) ...`, and the entry is one of its rows, once;
  - the row is `X(identifier, identifier, string literals)`, so no name or key is a literal in it;
  - the header expands the table, and every macro it expands it with is defined there with three
    parameters, the third called `doc`.
A table that names its third column otherwise, or has a string in another one, is refused.

Subcommands:
  headers DECL                  Prints the declared headers, one per line.
  compare DECL HEADER BASE HEAD BASE and HEAD: files with the comment-stripped token streams of
                                HEADER. Exits 0 if they are equal but for the declared
                                descriptions; else prints one line per problem and exits 1. An
                                undeclared description change is printed as the line to declare.
A malformed declaration exits 2.
"""
import hashlib
import json
import re
import sys

IDENT = r"[A-Za-z_][A-Za-z0-9_]*"
LITERAL = r'"(?:[^"\\]|\\.)*"'  # a literal as strip_cxx_comments.py prints it (JSON escaped)


def malformed(f):
    """The first reason a split declaration is unacceptable, or None."""
    if len(f) != 5 or f[3] == f[4]:
        return "want 5 fields, old != new"
    if not re.fullmatch(r"[A-Za-z0-9_./+-]+", f[0]):
        return "header is not a plain path"
    if not (re.fullmatch(IDENT, f[1]) and re.fullmatch(IDENT, f[2])):
        return "table and entry must be plain identifiers"
    if not all(re.fullmatch(r"[0-9a-f]{64}", h) for h in f[3:]):
        return "old/new is not a sha256 in lower-case hex"
    return None


def load(path):
    rows = []
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except (OSError, UnicodeDecodeError) as e:
        print(f"cannot read {path}: {e}", file=sys.stderr)
        sys.exit(2)
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        f = [x.strip() for x in line.split(" | ")]
        why = malformed(f)
        if not why and any(r[:3] == f[:3] for r in rows):
            why = "the entry is declared twice"
        if why:
            print(f"{path}:{n}: malformed declaration ({why}): {raw}", file=sys.stderr)
            sys.exit(2)
        rows.append(f)
    return rows


def split_rows(line, start, param):
    """The rows `param(a, b, ...)` that make up line[start:], each a list of (begin, end) argument
    spans; None if the text is anything else."""
    rows, i = [], start
    opening = re.compile(r"\s*" + re.escape(param) + r"\s*\(")
    literal = re.compile(LITERAL)
    while line[i:].strip():
        m = opening.match(line, i)
        if not m:
            return None
        i = begin = m.end()
        depth, args = 1, []
        while depth:
            if i >= len(line):
                return None
            c = line[i]
            if c == '"':
                m = literal.match(line, i)
                if not m:
                    return None
                i = m.end()
                continue
            depth += {"(": 1, ")": -1}.get(c, 0)
            if depth == 0 or (c == "," and depth == 1):
                args.append((begin, i))
                begin = i + 1
            i += 1
        rows.append(args)
    return rows


def descriptions(text):
    """{(table, entry): (begin, end, sha256)} of every field of `text` that is provably a
    description (see the module's docstring); a repeated table or entry is left out."""
    defines = {}
    pos = 0
    for line in text.splitlines(keepends=True):
        m = re.match(r"# ?define (" + IDENT + r")\(([^()]*)\) ?", line)
        if m:
            params = [p.strip() for p in m.group(2).split(",")]
            defines.setdefault(m.group(1), []).append((params, line.rstrip("\n"), m.end(), pos))
        pos += len(line)
    found, repeated = {}, set()
    for table, versions in defines.items():
        params, line, start, pos = versions[0]
        if len(versions) != 1 or len(params) != 1:
            continue
        uses = re.findall(r"(?<!\w)" + table + r"\s*\(\s*(" + IDENT + r")\s*\)", text)
        uses.remove(params[0])  # the table's own #define
        columns = [d[0] for u in uses for d in defines.get(u, [([], "", 0, 0)])]
        if not columns or any(len(c) != 3 or c[2] != "doc" for c in columns):
            continue
        for args in split_rows(line, start, params[0]) or []:
            cells = [line[b:e].strip() for b, e in args]
            if len(cells) != 3 or not all(re.fullmatch(IDENT, c) for c in cells[:2]):
                continue
            if not re.fullmatch(LITERAL + r"(?:\s*" + LITERAL + r")*", cells[2]):
                continue
            # Two layers of quotes: the stripper's JSON around the source's own.
            parts = [json.loads(s) for s in re.findall(LITERAL, cells[2])]
            if not all(p.startswith('"') for p in parts):  # a character or a raw string literal
                continue
            doc = "".join(p[1:-1] for p in parts)
            key = (table, cells[0])
            if key in found:
                repeated.add(key)
            b, e = args[2]
            found[key] = (pos + b, pos + e, hashlib.sha256(doc.encode()).hexdigest())
    return {k: v for k, v in found.items() if k not in repeated}


def compare(rows, header, base, head):
    bad = []
    old, new = descriptions(base), descriptions(head)
    accepted = set()
    for h, table, entry, was, now in rows:
        if h != header:
            continue
        key = (table, entry)
        what = f"the declared text change of {entry} in {table} ({h})"
        if key not in old or key not in new:
            where = "the base" if key not in old else "the head"
            bad.append(f"{what} is not the description of one entry of that table at {where}")
        elif old[key][2] != was or new[key][2] != now:
            side = "old" if old[key][2] != was else "new"
            bad.append(f"{what} does not match the header's {side} text: stale declaration")
        else:
            accepted.add(key)
    for key in sorted(old.keys() & new.keys()):
        if key not in accepted and old[key][2] != new[key][2]:
            bad.append("a description changes without a declaration that matches: "
                       + " | ".join((header, *key, old[key][2], new[key][2])))

    def without(text, spans, keys):
        for b, e, _ in sorted((spans[k] for k in keys), reverse=True):
            text = text[:b] + text[e:]
        return text

    # Every description change is accepted or already reported; what is left must be equal.
    reported = {k for k in old.keys() & new.keys() if old[k][2] != new[k][2]}
    if without(base, old, reported) != without(head, new, reported):
        bad.append(f"the stable header {header} changes beyond its comments, its declared defaults "
                   "and its declared description texts")
    return bad


def main(argv):
    if len(argv) == 3 and argv[1] == "headers":
        for h in sorted({r[0] for r in load(argv[2])}):
            print(h)
        return 0
    if len(argv) == 6 and argv[1] == "compare":
        texts = []
        for path in argv[4:]:
            with open(path, encoding="utf-8") as f:
                texts.append(f.read())
        bad = compare(load(argv[2]), argv[3], *texts)
        if bad:
            print("\n".join(bad))
        return 1 if bad else 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv))
    except Exception as e:  # an uncaught error exits 1 in Python, which here means "not a patch"
        print(f"declared_text: {type(e).__name__}: {e}", file=sys.stderr)
        sys.exit(2)
