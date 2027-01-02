#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""declared_additions.py -- the added-line half of scripts/check_patch_surface.sh.

A patch release may add two kinds of line to a stable header, and only if declared in
tests/compat/declared_header_additions.txt: a forward declaration of one type of namespace detail
(`struct X;`, standing directly inside a `namespace ... detail`), and a friend declaration of one
such type (`friend struct detail::X;`). The declaration file holds one line per added line,
`header | the added line | reason`. Blank lines and lines starting with `#` are ignored; anything
else in the file is an error of the gate.

The added line is compared byte for byte, indentation included. Lines are split at line feed only.
A header with declared lines fails when a line that differs from the base ends in a backslash or
holds a control or line-separator character other than line feed, and when the line before a
difference ends in a backslash.

An entry covers one line of the header, one that is code: a line inside a comment or a literal is
not held.

Subcommands:
  headers DECL                  Prints the declared headers, one per line.
  strip DECL HEADER BASE HEAD OUT
                                BASE and HEAD: the header's text at the two commits (empty when it
                                does not exist). Writes HEAD without the declared lines to OUT, for
                                the caller to compare with BASE. Exits 0; 1 with one line per
                                problem.
A malformed declaration, or a header that cannot be lexed, exits 2.
"""
import difflib
import os
import re
import sys
import unicodedata

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from strip_cxx_comments import LexError, strip  # noqa: E402

NAME = r"[A-Za-z_][A-Za-z0-9_]*"
FORWARD = re.compile(rf" *(?:struct|class) {NAME};")
FRIEND = re.compile(rf" *friend (?:struct|class) (?:hven::(?:{NAME}::)?)?detail::{NAME};")
DETAIL_NAMESPACE = re.compile(rf"(?:inline )?namespace (?:{NAME}::)*detail")
LITERAL = re.compile(r'"(?:\\.|[^"\\])*"')
MARK = "`"  # no C++ token holds one outside a literal


def read_lines(path):
    """The lines of a file, split at line feed and nowhere else."""
    with open(path, encoding="utf-8", newline="") as f:
        lines = f.read().split("\n")
    if lines[-1] == "":
        lines.pop()
    return lines


def load(path):
    """The entries (header, line) of a declaration file; exits 2 on anything else in it."""
    rows = []
    try:
        text = read_lines(path)
    except (OSError, UnicodeDecodeError) as e:
        print(f"cannot read {path}: {e}", file=sys.stderr)
        sys.exit(2)
    for number, row in enumerate(text, 1):
        if not row.strip() or row.startswith("#"):
            continue
        fields = row.split(" | ", 2)
        ok = len(fields) == 3 and fields[2].strip()
        if ok:
            header, line, _ = fields
            ok = (re.fullmatch(r"include/hven/[A-Za-z0-9_./+-]+", header)
                  and not re.match(r"include/hven/(experimental|detail)/", header)
                  and (FORWARD.fullmatch(line) or FRIEND.fullmatch(line)))
        if not ok:
            print(f"{path}:{number}: want `stable header | forward or friend declaration of a "
                  f"detail type | reason`", file=sys.stderr)
            sys.exit(2)
        rows.append((header, line))
    return rows


def enclosing(lines, i):
    """What opened the innermost brace around line i ("" at file scope); None when line i is not
    code but part of a comment, a literal or a preprocessor directive."""
    text = "".join(line + "\n" for line in lines[:i] + [MARK] + lines[i + 1:])
    code = LITERAL.sub('""', strip(text))
    code = " ".join(line for line in code.split("\n") if not line.startswith("#"))
    if MARK not in code:
        return None
    code = code[:code.index(MARK)]
    opened, start = [], 0
    for m in re.finditer(r"[{};]", code):
        if m.group() == "{":
            opened.append(code[start:m.start()].strip())
        elif m.group() == "}" and opened:
            opened.pop()
        start = m.end()
    return opened[-1] if opened else ""


def holding(lines, wanted):
    """The index of a line of `lines` that is `wanted`, is code and stands where its kind may, or
    None; and whether one is code but stands elsewhere."""
    elsewhere = False
    for i, line in enumerate(lines):
        if line != wanted:
            continue
        scope = enclosing(lines, i)
        if scope is None:
            continue
        if FRIEND.fullmatch(wanted) or DETAIL_NAMESPACE.fullmatch(scope):
            return i, elsewhere
        elsewhere = True
    return None, elsewhere


def unreadable(base, head):
    """Problems of the differing lines that could make a compiler and this script read different
    code."""
    problems = {}
    matcher = difflib.SequenceMatcher(None, base, head, autojunk=False)
    for tag, _, _, first, last in matcher.get_opcodes():
        if tag == "equal":
            continue
        for j in range(max(first - 1, 0), last):
            if head[j].rstrip(" ").endswith("\\"):
                problems[j] = "ends in a backslash"
            if j >= first and any(unicodedata.category(c) in ("Cc", "Zl", "Zp") for c in head[j]):
                problems[j] = "holds a control or line-separator character"
    return [f"line {j + 1}, at or before a difference from the base, {what}"
            for j, what in sorted(problems.items())]


def main(argv):
    if len(argv) == 3 and argv[1] == "headers":
        for header in sorted({h for h, _ in load(argv[2])}):
            print(header)
        return 0
    if not (len(argv) == 7 and argv[1] == "strip"):
        print("usage: declared_additions.py headers DECL | strip DECL HEADER BASE HEAD OUT",
              file=sys.stderr)
        return 2
    decl, header, base_path, head_path, out_path = argv[2:]
    wanted = [line for h, line in load(decl) if h == header]
    try:
        base = read_lines(base_path)
        head = read_lines(head_path)
        problems = [f"{header}: {p}" for p in unreadable(base, head)]
        for line in wanted:
            if holding(base, line)[0] is not None:
                problems.append(f"the declared line of {header} stands there at the base already: "
                                f"{line}")
                continue
            i, elsewhere = holding(head, line)
            if i is None and elsewhere:
                problems.append(f"the declared forward declaration is not directly inside a "
                                f"namespace detail in {header}: {line}")
            elif i is None:
                problems.append(f"the declared line is not in {header}: stale declaration: {line}")
            else:
                del head[i]
    except (LexError, UnicodeDecodeError, OSError) as e:
        print(f"declared_additions: {header}: {e}", file=sys.stderr)
        return 2
    with open(out_path, "w", encoding="utf-8", newline="") as f:
        f.write("".join(line + "\n" for line in head))
    for p in problems:
        print(p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
