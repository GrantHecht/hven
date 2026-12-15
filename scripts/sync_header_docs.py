#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""sync_header_docs.py (--write | --check) DOCS_JSON... [--repo ROOT] -- the member comments of the
option and counter structs are generated from their tables; this writes them, or checks them.

Each DOCS_JSON is `hven_options_reference --header-docs`'s or `hven_counters_reference
--header-docs`'s output (a struct listed by two of them is an error):
  {"<header>": {"<struct>": {"table": "<table macro>", "members": {"<member>": "<doc>"}}}}
For each listed member, the contiguous `///` block directly above its declaration in its struct
is replaced by the doc text: one `///` line per doc line (an empty doc line is a bare `///`), a
line too long for 100 columns wrapped at spaces with its own leading spaces kept on the
continuation lines. The line directly above each listed struct is
  /// Member comments are generated from `<table macro>`; edit the table.
A member the JSON does not list (a nested-struct member) keeps its hand-written comment.

--write rewrites the headers in place. --check changes nothing and exits 1 on any difference,
printing the diff and the regeneration command. Exit 2: usage, an unreadable input, a struct or
member not found, a declaration the scanner cannot read. Regenerate with
`cmake --build <dir> --target header-docs`.
"""

import difflib
import json
import os
import re
import sys

COLUMNS = 100
MARKER = "/// Member comments are generated from `{table}`; edit the table."


class SyncError(Exception):
    pass


def code_part(line):
    """The line's code before any `//` comment, string and char literals blanked."""
    out = []
    i = 0
    while i < len(line):
        c = line[i]
        if c in "\"'":
            j = i + 1
            while j < len(line) and line[j] != c:
                j += 2 if line[j] == "\\" else 1
            out.append(c + " " * max(0, min(j, len(line)) - i - 1) + c)
            i = j + 1
            continue
        if line.startswith("//", i):
            break
        out.append(c)
        i += 1
    return "".join(out)


def find_struct(lines, struct):
    """(index of the `struct S {` line, index of its closing line)."""
    pat = re.compile(r"^struct " + re.escape(struct) + r"\b[^;]*\{\s*$")
    hits = [i for i, ln in enumerate(lines) if pat.match(ln)]
    if len(hits) != 1:
        raise SyncError(f"struct {struct}: {len(hits)} definitions found (need exactly 1)")
    start = hits[0]
    depth = 0
    for i in range(start, len(lines)):
        code = code_part(lines[i])
        depth += code.count("{") - code.count("}")
        if depth == 0:
            return start, i
    raise SyncError(f"struct {struct}: no closing brace")


def declarations(lines, start, end, struct):
    """member name -> index of the first line of its declaration, for depth-1 declarations."""
    out = {}
    depth = 0
    decl_start = None
    for i in range(start + 1, end):
        code = code_part(lines[i]).strip()
        if depth == 0 and decl_start is None and code:
            decl_start = i
        depth += code.count("{") + code.count("(") - code.count("}") - code.count(")")
        if decl_start is not None and depth == 0 and code.endswith(";"):
            decl = " ".join(code_part(lines[k]).strip() for k in range(decl_start, i + 1))
            # Drop brace initializers, then everything from an `=` initializer on.
            prev = None
            while prev != decl:
                prev, decl = decl, re.sub(r"\{[^{}]*\}", " ", decl)
            decl = re.sub(r"=.*", "", decl).rstrip("; ")
            m = re.search(r"(\w+)\s*$", decl)
            if m is None:
                raise SyncError(f"struct {struct}: cannot read the declaration at line {i + 1}")
            out.setdefault(m.group(1), decl_start)
            decl_start = None
        elif decl_start is not None and depth == 0 and code.endswith(("{", "}", ":")):
            decl_start = None  # a nested definition or an access specifier, not a member
    return out


def wrap(indent, text):
    prefix = indent + "///"
    if text == "":
        return [prefix]
    first = prefix + " " + text
    if len(first) <= COLUMNS:
        return [first]
    lead = text[: len(text) - len(text.lstrip(" "))]
    words = text.strip(" ").split(" ")
    out = []
    cur = prefix + " " + lead
    cur_has_word = False
    for w in words:
        if cur_has_word and len(cur) + 1 + len(w) > COLUMNS:
            out.append(cur)
            cur = prefix + " " + lead + w
        else:
            cur = cur + (" " if cur_has_word else "") + w
        cur_has_word = True
    out.append(cur)
    return out


def sync_text(text, structs, path):
    lines = text.split("\n")
    for struct, entry in structs.items():
        table = entry["table"]
        members = entry["members"]
        start, end = find_struct(lines, struct)
        # Members bottom-up, so the indices above each one stay valid.
        decls = declarations(lines, start, end, struct)
        missing = [m for m in members if m not in decls]
        if missing:
            raise SyncError(f"{path}: struct {struct} has no member {', '.join(missing)}")
        for member in sorted(members, key=lambda m: decls[m], reverse=True):
            at = decls[member]
            indent = lines[at][: len(lines[at]) - len(lines[at].lstrip())]
            top = at
            while top > start + 1 and lines[top - 1].strip().startswith("///"):
                top -= 1
            new = []
            for doc_line in members[member].split("\n"):
                new += wrap(indent, doc_line.rstrip(" "))
            lines[top:at] = new
        # The marker: the line directly above the struct.
        start, _ = find_struct(lines, struct)
        marker = MARKER.format(table=table)
        if lines[start - 1] != marker:
            if lines[start - 1].startswith("/// Member comments are generated from"):
                lines[start - 1] = marker
            elif lines[start - 1].startswith("///"):
                lines[start:start] = ["///", marker]
            else:
                lines[start:start] = [marker]
    return "\n".join(lines)


def main(argv):
    args = argv[1:]
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    if "--repo" in args:
        k = args.index("--repo")
        if k + 1 >= len(args):
            print(__doc__, file=sys.stderr)
            return 2
        repo = args[k + 1]
        del args[k : k + 2]
    if len(args) < 2 or args[0] not in ("--write", "--check"):
        print(__doc__, file=sys.stderr)
        return 2
    mode, docs_paths = args[0], args[1:]
    try:
        docs = {}
        for docs_path in docs_paths:
            with open(docs_path, encoding="utf-8") as f:
                one = json.load(f)
            if not isinstance(one, dict) or not one:
                raise SyncError(f"{docs_path}: no headers listed")
            for header, structs in one.items():
                if set(structs) & set(docs.get(header, {})):
                    raise SyncError(f"{docs_path}: a struct of {header} is listed twice")
                docs.setdefault(header, {}).update(structs)
        drift = []
        for header, structs in docs.items():
            path = os.path.join(repo, header)
            with open(path, encoding="utf-8", newline="") as f:
                raw = f.read()
            # A CRLF checkout (Windows) is compared and written in its own line endings.
            eol = "\r\n" if "\r\n" in raw else "\n"
            old = raw.replace("\r\n", "\n")
            new = sync_text(old, structs, header)
            if new == old:
                continue
            if mode == "--write":
                with open(path, "w", encoding="utf-8", newline="") as f:
                    f.write(new.replace("\n", eol))
                print(f"sync_header_docs: rewrote {header}")
            else:
                drift.append(header)
                sys.stdout.writelines(
                    difflib.unified_diff(
                        old.splitlines(True),
                        new.splitlines(True),
                        f"a/{header}",
                        f"b/{header} (generated)",
                    )
                )
    except (OSError, ValueError, KeyError, SyncError) as e:
        print(f"sync_header_docs: {e}", file=sys.stderr)
        return 2
    if drift:
        print(
            "sync_header_docs: the member comments of "
            + ", ".join(drift)
            + " differ from their tables. Edit the table row (detail/*/..._fields.h for an option, "
            "include/hven/core/solver_counters.h for a counter), then regenerate: cmake --build <dir> --target header-docs",
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
