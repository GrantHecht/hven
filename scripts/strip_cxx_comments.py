#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""strip_cxx_comments.py FILE -- print FILE's C++ text with every comment removed, in a normal
form that two versions of a header can be compared in (scripts/check_patch_surface.sh: a patch
may change a stable header's comments, never its tokens).

The lexer follows translation phases 2 and 3 as far as a comparison needs:
  - line splices (backslash-newline) are joined, so a `//` comment ending in a backslash runs on
    into the next line, as it does for the compiler; inside a raw string literal the splice is
    kept verbatim (the standard reverts it there);
  - string and character literals (with any encoding prefix), raw string literals and header
    names (`#include <...>`, `__has_include(<...>)`) are copied verbatim, so a `//` or `/*`
    inside one is text, not a comment; a `'` inside a number is a digit separator;
  - each comment is replaced by one space.
The normal form: every whitespace run outside a literal becomes one separator; preprocessor
directive lines keep their own line (a newline ends a directive, so moving one is a token change);
everything else is one space-joined stream. Literals are printed escaped (JSON string escapes, a
space as \\u0020) so whitespace inside a literal is never normalized away.

Fails closed: anything it cannot lex (an unterminated comment or literal, a newline inside an
ordinary literal, a malformed raw-string delimiter, text that is not UTF-8) exits 2 with the
reason and line, never a best-effort output. clang's driver has no `-fpreprocessed`, and GCC's is
not on every platform hven builds on, hence this lexer.
"""

import json
import re
import sys


class LexError(Exception):
    pass


_RAW = re.compile(r'(?:u8|u|U|L)?R"([^ ()\\\t\v\f\n]{0,16})\(')
_RAW_OPEN = re.compile(r'(?:u8|u|U|L)?R"')
_HEADER_NAME = re.compile(r'#[ \t]*(?:include|include_next|import)[ \t]*(<[^>\n]*>)')
_HAS_INCLUDE = re.compile(r'__has_include[ \t]*\([ \t]*(<[^>\n]*>)')
_IDENT = re.compile(r'[A-Za-z0-9_]')


def _literal(text):
    return json.dumps(text, ensure_ascii=False).replace(' ', '\\u0020')


def strip(src):
    """The comment-free normal form of `src` (a str); raises LexError when it cannot lex."""
    src = src.replace('\r\n', '\n')
    # Phase 2 on a copy, remembering where each logical character came from (raw strings are
    # re-read from the original text).
    chars, where = [], []
    i = 0
    while i < len(src):
        if src.startswith('\\\n', i):
            i += 2
            continue
        chars.append(src[i])
        where.append(i)
        i += 1
    s = ''.join(chars)
    n = len(s)

    def line_of(k):
        return src.count('\n', 0, where[k] if k < n else len(src)) + 1

    out = []  # code characters and escaped literals; whitespace as ' ' or '\n'
    at_line_start = True
    k = 0
    while k < n:
        c = s[k]
        if s.startswith('//', k):
            j = s.find('\n', k)
            k = n if j < 0 else j
            out.append(' ')
            continue
        if s.startswith('/*', k):
            j = s.find('*/', k + 2)
            if j < 0:
                raise LexError(f'unterminated /* comment at line {line_of(k)}')
            k = j + 2
            out.append(' ')
            continue
        prev_ident = k > 0 and _IDENT.match(s[k - 1]) is not None
        if c == '#' and at_line_start:
            m = _HEADER_NAME.match(s, k)
            if m:
                out.append(s[k:m.start(1)])
                out.append(_literal(m.group(1)))
                k = m.end()
                at_line_start = False
                continue
        if c == '_' and not prev_ident:
            m = _HAS_INCLUDE.match(s, k)
            if m:
                out.append(s[k:m.start(1)])
                out.append(_literal(m.group(1)))
                k = m.end()
                continue
        if c in 'uULR' and not prev_ident and _RAW_OPEN.match(s, k):
            m = _RAW.match(s, k)
            if not m:
                raise LexError(f'malformed raw string delimiter at line {line_of(k)}')
            # The raw string's body is the ORIGINAL text: splices are not joined inside it.
            o = where[m.end() - 1] + 1  # just past the opening '(' in the original
            close = ')' + m.group(1) + '"'
            e = src.find(close, o)
            if e < 0:
                raise LexError(f'unterminated raw string literal at line {line_of(k)}')
            e += len(close)
            out.append(_literal(src[where[k]:e]))
            while k < n and where[k] < e:
                k += 1
            at_line_start = False
            continue
        if c == "'":
            # A digit separator when it continues a number (pp-number: starts with a digit).
            j = k
            while j > 0 and re.match(r"[A-Za-z0-9_.']", s[j - 1]):
                j -= 1
            run = s[j:k]
            if run and (run[0].isdigit() or (run[0] == '.' and len(run) > 1 and run[1].isdigit())):
                out.append(c)
                k += 1
                continue
        if c in '"\'':
            j = k + 1
            while j < n and s[j] != c:
                if s[j] == '\n':
                    raise LexError(f'newline inside a {c}-literal at line {line_of(k)}')
                j += 2 if s[j] == '\\' else 1
            if j >= n:
                raise LexError(f'unterminated {c}-literal at line {line_of(k)}')
            # Any identifier prefix (u8, L, a user-defined-literal suffix) stays in the code text.
            out.append(_literal(s[k:j + 1]))
            k = j + 1
            at_line_start = False
            continue
        if c == '\n':
            out.append('\n')
            at_line_start = True
        elif c in ' \t\v\f':
            out.append(' ')
        else:
            out.append(c)
            at_line_start = False
        k += 1

    lines, stream = [], []
    for line in ''.join(out).split('\n'):
        t = ' '.join(line.split())
        if not t:
            continue
        if t.startswith('#'):
            if stream:
                lines.append(' '.join(stream))
                stream = []
            lines.append(t)
        else:
            stream.append(t)
    if stream:
        lines.append(' '.join(stream))
    return '\n'.join(lines) + '\n'


def main(argv):
    if len(argv) != 2:
        print('usage: strip_cxx_comments.py FILE', file=sys.stderr)
        return 2
    try:
        with open(argv[1], 'rb') as f:
            text = f.read().decode('utf-8')
        sys.stdout.write(strip(text))
    except (LexError, UnicodeDecodeError, OSError) as e:
        print(f'strip_cxx_comments: {argv[1]}: {e}', file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
