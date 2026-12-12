#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""header_docs_no_loss.py BASE [--json DOCS_JSON] [--reference FILE] -- the proof that moving the
option structs' member comments into the option tables lost nothing.

Run once, in the commit that migrates a table's header text into its rows (the output goes in the
commit message). It reads, at git revision BASE (the commit before the migration):
  - every option table `#define HVEN_*_FIELDS(X...)` in include/hven/detail/**/*_fields.h, its
    `X(member, ...)` rows and their doc literals (the old one-line summaries), and the struct each
    table lists (the `owner = "..."` of the walker that expands it);
  - each struct's definition, found by `^struct <Name> {` in include/hven/**/*.h, and for every
    row's member the contiguous `///` block directly above its declaration.
Then, for every member, after normalizing whitespace, BOTH the old comment and the old summary
must be contained in:
  - the member's doc text in the working tree's table (its row's literals, concatenated);
  - the member's `///` block in the working tree's header (the generated comment);
  - with --json, the member's entry in `hven_options_reference --header-docs` output;
  - with --reference, at least one row of the generated options reference whose option name is
    the member or ends in `.member` (`<br><br>` and `\\|` read back as a space and `|`); a member
    with no row (the `experimental` container) is looked for on the whole page.
This script shares no code with the migration or with scripts/sync_header_docs.py. Exit 0 when
nothing was lost, 1 otherwise (each loss listed), 2 on an input it cannot read.
"""

import glob
import json
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def git_show(rev, path):
    return subprocess.run(
        ["git", "-C", REPO, "show", f"{rev}:{path}"], check=True, capture_output=True, text=True
    ).stdout


def git_ls(rev, pattern):
    out = subprocess.run(
        ["git", "-C", REPO, "ls-tree", "-r", "--name-only", rev, "include/hven"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.split()
    return [p for p in out if re.fullmatch(pattern, p)]


def norm(s):
    return " ".join(s.split())


def literals(text):
    """Concatenated C string literals of text, unescaped."""
    out = []
    for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', text):
        i = 0
        while i < len(lit):
            if lit[i] == "\\":
                out.append({"n": "\n", "t": "\t", "\\": "\\", '"': '"'}[lit[i + 1]])
                i += 2
            else:
                out.append(lit[i])
                i += 1
    return "".join(out)


def tables(fields_text):
    """{struct: {member: summary-or-doc}} from one fields header's text."""
    flat = re.sub(r"\\\n", "\n", fields_text)
    bodies = {}
    for m in re.finditer(r"^#define (HVEN_\w+_FIELDS)\(X(?:, G)?\)\s*\n(.*?)(?=\n\s*\n|\n#|\n//)",
                         flat, re.M | re.S):
        rows = {}
        parts = re.split(r"^\s*(?=[XG]\()", m.group(2), flags=re.M)
        for part in parts:
            part = part.strip()
            if not part.startswith("X("):
                continue
            member = re.match(r"X\((\w+)", part).group(1)
            # The doc is the last argument: the literals after the range argument. The range's own
            # literal (r_text("...")) sits inside parentheses before the second top-level comma.
            depth, commas, k = 0, 0, 2
            while k < len(part):
                c = part[k]
                if c == '"':
                    k += 1
                    while part[k] != '"':
                        k += 2 if part[k] == "\\" else 1
                elif c in "([":
                    depth += 1
                elif c in ")]":
                    depth -= 1
                elif c == "," and depth == 0:
                    commas += 1
                    if commas == 2:
                        break
                k += 1
            rows[member] = literals(part[k + 1 :])
        bodies[m.group(1)] = rows
    owners = {}
    for m in re.finditer(r'owner = "(\w+)";(.*?)\n}', flat, re.S):
        used = re.search(r"(HVEN_\w+_FIELDS)\(X", m.group(2))
        if used:
            owners[m.group(1)] = bodies[used.group(1)]
    return owners


def struct_comments(header_text, struct, members):
    """{member: comment text} for the struct's members (the `///` block above each declaration)."""
    lines = header_text.split("\n")
    starts = [i for i, ln in enumerate(lines) if re.match(r"^struct " + struct + r"\s*\{", ln)]
    if len(starts) != 1:
        return None
    s = starts[0]
    e = next(i for i in range(s, len(lines)) if lines[i].startswith("};"))
    out = {}
    for member in members:
        decl = [
            i
            for i in range(s + 1, e)
            if not lines[i].lstrip().startswith("//")
            and re.search(r"\b" + member + r"\s*(=|\{|;)", lines[i].split("//")[0])
        ]
        if not decl:
            out[member] = None
            continue
        k = decl[0] - 1
        block = []
        while k > s and lines[k].lstrip().startswith("///"):
            block.insert(0, re.sub(r"^\s*/// ?", "", lines[k]))
            k -= 1
        out[member] = "\n".join(block)
    return out


def struct_headers(rev_or_none, names):
    found = {}
    paths = (
        git_ls(rev_or_none, r"include/hven/.*\.h")
        if rev_or_none
        else [os.path.relpath(p, REPO) for p in glob.glob(f"{REPO}/include/hven/**/*.h", recursive=True)]
    )
    for p in paths:
        text = git_show(rev_or_none, p) if rev_or_none else open(f"{REPO}/{p}").read()
        for n in names:
            if re.search(r"^struct " + n + r"\s*\{", text, re.M):
                found.setdefault(n, []).append((p, text))
    return found


def reference_rows(path):
    """(rows: [(option name, normalized row)], the whole page normalized)."""
    rows = []
    text = open(path, encoding="utf-8").read()
    for ln in text.split("\n"):
        m = re.match(r"^\| `([^`]+)` \|", ln)
        if m:
            rows.append((m.group(1), norm(ln.replace("<br><br>", " ").replace("\\|", "|"))))
    return rows, norm(text.replace("<br><br>", " ").replace("\\|", "|"))


def main(argv):
    if len(argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    base = argv[1]
    opts = dict(zip(argv[2::2], argv[3::2]))
    fields_paths = git_ls(base, r"include/hven/detail/.*_fields\.h")
    old_tables, new_tables = {}, {}
    for p in fields_paths:
        old_tables.update(tables(git_show(base, p)))
        new_tables.update(tables(open(f"{REPO}/{p}", encoding="utf-8").read()))
    old_hdr = struct_headers(base, old_tables)
    new_hdr = struct_headers(None, old_tables)
    js = json.load(open(opts["--json"])) if "--json" in opts else None
    ref = reference_rows(opts["--reference"]) if "--reference" in opts else None
    json_docs = {}
    if js:
        for structs in js.values():
            for st, entry in structs.items():
                for mem, doc in entry["members"].items():
                    json_docs[(st, mem)] = doc

    found = migrated = contained = 0
    losses = []
    no_comment = []
    no_row = set()
    for struct, rows in old_tables.items():
        if len(old_hdr.get(struct, [])) != 1 or len(new_hdr.get(struct, [])) != 1:
            print(f"cannot place struct {struct} in exactly one header", file=sys.stderr)
            return 2
        old_c = struct_comments(old_hdr[struct][0][1], struct, rows)
        new_c = struct_comments(new_hdr[struct][0][1], struct, rows)
        for member, summary in rows.items():
            if old_c[member] is None:
                print(f"{struct}::{member}: declaration not found at {base}", file=sys.stderr)
                return 2
            found += 1
            if member in new_tables.get(struct, {}):
                migrated += 1
            if not old_c[member].strip():
                no_comment.append(f"{struct}::{member}")
            needles = [("comment", norm(old_c[member])), ("summary", norm(summary))]
            targets = [("table", new_tables.get(struct, {}).get(member)), ("header", new_c[member])]
            if js is not None:
                targets.append(("json", json_docs.get((struct, member))))
            ok = True
            for tname, ttext in targets:
                for nname, needle in needles:
                    if ttext is None or needle not in norm(ttext):
                        ok = False
                        losses.append(f"{struct}::{member}: old {nname} not in the new {tname}")
            if ref is not None:
                cands = [t for n, t in ref[0] if n == member or n.endswith("." + member)]
                if not cands:
                    # A member with no row of its own (the `experimental` container): its text
                    # must be on the page.
                    no_row.add(f"{struct}::{member}")
                    cands = [ref[1]]
                for nname, needle in needles:
                    if not any(needle in t for t in cands):
                        ok = False
                        losses.append(f"{struct}::{member}: old {nname} not in the reference")
            contained += ok
    print(f"no-loss check against {base}:")
    print(f"  option members found in the headers at {base}: {found}")
    print(f"  rows migrated (present in the working tree's tables): {migrated}")
    checked = "table, header" + (", json" if js is not None else "") + (
        ", reference" if ref is not None else "")
    print(f"  members whose old comment AND old summary are contained in every target "
          f"({checked}): {contained}")
    print(f"  members with no comment of their own at {base}: {len(no_comment)}"
          + (f" ({', '.join(no_comment)})" if no_comment else ""))
    if ref is not None:
        print(f"  members with no reference row, checked against the whole page: {len(no_row)}"
              + (f" ({', '.join(sorted(no_row))})" if no_row else ""))
    for l in losses:
        print("  LOSS: " + l)
    return 0 if not losses and contained == found == migrated else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
