#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""check_doc_links.py -- every relative Markdown link in the user and contributor docs resolves.

Sources: README.md, CHANGELOG.md, examples/README.md and docs/**/*.md except docs/notes/** (dated
records that keep the paths of their day; a link FROM a checked page INTO docs/notes/ is still
checked as a target). For each inline link or image `[text](target)`, angle-bracket target
`[text](<target>)` and reference definition `[label]: target`:

  - a target with a URI scheme (https:, http:, mailto:, ...) is external and not checked;
  - the path part must name an existing file or directory, matched CASE-EXACTLY against the
    directory listing (macOS and Windows file systems are case-insensitive, GitHub is not);
  - a fragment on a Markdown target (or a bare `#fragment`, meaning the same page) must name an
    anchor of that page: a GitHub heading slug (lowercase; every character that is not a word
    character, `-` or a space dropped; spaces become `-`; the n-th repeat of a slug gets `-n`) or
    an explicit `<a id="...">` / `<a name="...">`. Headings inside fenced code blocks are not
    anchors. A fragment on a non-Markdown target is not checked.

Text inside fenced code blocks and inline code spans is not scanned for links.

Usage:
  check_doc_links.py [--repo ROOT]      check the tree (default ROOT: this script's repository)
  check_doc_links.py --include-notes    also report docs/notes/** links (never fails on them)
  check_doc_links.py --selftest         prove on a fixture tree that the checker passes good
                                        links and fails each kind of broken one

Exit 0: every checked link resolves; 1: at least one does not (each printed as
`path:line: <kind> <target>`); 2: usage error.
"""

import argparse
import os
import re
import sys
import tempfile
from pathlib import Path
from urllib.parse import unquote

INLINE = re.compile(r'(!?)\[((?:[^\]\[]|\[[^\]]*\])*)\]\(\s*(<[^>]*>|[^)\s]+)(?:\s+"[^"]*")?\s*\)')
REFDEF = re.compile(r'^\s{0,3}\[[^\]]+\]:\s*(<[^>]*>|\S+)')
HEADING = re.compile(r'^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$')
EXPLICIT = re.compile(r'<a\s+(?:id|name)\s*=\s*"([^"]+)"')
# A URI scheme, but not `file.md:12` (a path with a line suffix, which GitHub does not resolve).
SCHEME = re.compile(r'^[A-Za-z][A-Za-z0-9+.-]*:(?![0-9])')
FENCE = re.compile(r'^\s{0,3}(```|~~~)')
CODE_SPAN = re.compile(r'(`+)(?:(?!\1).)*?\1')


def slug(text):
    # GitHub's heading anchor: inline markup characters go with the punctuation rule.
    s = text.strip().lower()
    s = re.sub(r'[^\w\- ]', '', s)
    return s.replace(' ', '-')


def non_code_lines(path):
    """(line number, text) of every line outside a fenced code block."""
    fence = None
    with open(path, encoding='utf-8') as f:
        for n, line in enumerate(f, 1):
            m = FENCE.match(line)
            if m:
                if fence is None:
                    fence = m.group(1)
                elif m.group(1) == fence:
                    fence = None
                continue
            if fence is None:
                yield n, line.rstrip('\n')


_anchor_cache = {}


def anchors(path):
    key = str(path)
    if key not in _anchor_cache:
        out, seen = set(), {}
        for _, line in non_code_lines(path):
            m = HEADING.match(line)
            if m:
                s = slug(m.group(2))
                k = seen.get(s, 0)
                seen[s] = k + 1
                out.add(s if k == 0 else f'{s}-{k}')
            out.update(EXPLICIT.findall(line))
        _anchor_cache[key] = out
    return _anchor_cache[key]


def exists_case_exact(root, target):
    """True when `target` (absolute, inside or outside root) exists with this exact spelling."""
    target = Path(os.path.normpath(target))
    if not target.exists():
        return False
    # Walk the components below the deepest ancestor we can list, comparing spellings exactly.
    parts = target.parts
    cur = Path(parts[0])
    for part in parts[1:]:
        try:
            names = os.listdir(cur)
        except OSError:
            return True
        if part not in names:
            return False
        cur = cur / part
    return True


def sources(root, include_notes):
    root = Path(root)
    out = [root / 'README.md', root / 'CHANGELOG.md', root / 'examples' / 'README.md']
    notes = []
    for p in sorted((root / 'docs').rglob('*.md')):
        rel = p.relative_to(root).as_posix()
        (notes if rel.startswith('docs/notes/') else out).append(p)
    out = [p for p in out if p.exists()]
    return out, (notes if include_notes else [])


def links_of(path):
    for n, line in non_code_lines(path):
        text = CODE_SPAN.sub('', line)
        for m in INLINE.finditer(text):
            yield n, m.group(3)
        m = REFDEF.match(text)
        if m:
            yield n, m.group(1)


def check_file(root, path):
    problems = []
    for n, raw in links_of(path):
        target = raw[1:-1] if raw.startswith('<') and raw.endswith('>') else raw
        if SCHEME.match(target):
            continue
        part, _, frag = target.partition('#')
        part = unquote(part)
        dest = path if part == '' else Path(os.path.normpath(path.parent / part))
        rel = path.relative_to(root).as_posix()
        if not exists_case_exact(root, dest):
            problems.append(f'{rel}:{n}: missing {target}')
            continue
        if frag and dest.is_file() and dest.suffix.lower() == '.md':
            if unquote(frag) not in anchors(dest):
                problems.append(f'{rel}:{n}: no anchor {target}')
    return problems


def run(root, include_notes):
    root = Path(root).resolve()
    checked, notes = sources(root, include_notes)
    problems = [p for f in checked for p in check_file(root, f)]
    note_problems = [p for f in notes for p in check_file(root, f)]
    for p in problems:
        print(p)
    if note_problems:
        print(f'(informational, docs/notes/: {len(note_problems)} unresolved)')
        for p in note_problems:
            print('  ' + p)
    print(f'check_doc_links: {len(checked)} pages checked, {len(problems)} broken link(s)')
    if problems:
        print('Run standalone: python3 scripts/check_doc_links.py --repo <checkout>')
    return 1 if problems else 0


def selftest():
    fixture = {
        'README.md': '# Top\n\n[ok](docs/a.md) [ok anchor](docs/a.md#second-heading)\n'
                     '[external](https://example.com/x) [dir](docs/)\n'
                     '```\n[in a fence](nowhere.md)\n```\n'
                     'An inline span `[code](nowhere.md)` is not a link.\n',
        'CHANGELOG.md': '# Changes\n\n[self anchor](#changes)\n',
        'docs/a.md': '# A\n\n## Second heading\n\n## Second heading\n\n<a id="explicit"></a>\n\n'
                     '[dup](#second-heading-1) [explicit](#explicit) [up](../README.md)\n'
                     '[ref]: b.md\n[notes are a target](notes/n.md)\n',
        'docs/b.md': '# B\n',
        'docs/notes/n.md': '# Note\n\n[stale, not a source](gone.md)\n',
        # The broken ones, one per kind; each must be reported.
        'docs/broken.md': '# Broken\n\n[missing](nope.md)\n[bad anchor](a.md#no-such-heading)\n'
                          '[case](A.md)\n[bad self](#absent)\n[refdef]: missing-ref.md\n'
                          '[line suffix](b.md:12)\n',
    }
    expected = {
        'docs/broken.md:3: missing nope.md',
        'docs/broken.md:4: no anchor a.md#no-such-heading',
        'docs/broken.md:5: missing A.md',
        'docs/broken.md:6: no anchor #absent',
        'docs/broken.md:7: missing missing-ref.md',
        'docs/broken.md:8: missing b.md:12',
    }
    with tempfile.TemporaryDirectory() as d:
        root = Path(d).resolve()
        for rel, text in fixture.items():
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding='utf-8')
        _anchor_cache.clear()
        checked, _ = sources(root, False)
        got = {p for f in checked for p in check_file(root, f)}
    ok = True
    for e in sorted(expected - got):
        print(f'SELFTEST: not reported: {e}')
        ok = False
    for g in sorted(got - expected):
        print(f'SELFTEST: reported but expected to pass: {g}')
        ok = False
    print('check_doc_links selftest: ' + ('PASS' if ok else 'FAIL') +
          f' ({len(expected)} broken links expected, {len(got)} reported)')
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--repo', default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument('--include-notes', action='store_true')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not Path(a.repo).is_dir():
        print(f'check_doc_links: --repo {a.repo} is not a directory')
        return 2
    return run(a.repo, a.include_notes)


if __name__ == '__main__':
    sys.exit(main())
