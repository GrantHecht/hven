#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""PatchSurface.CommentLexer: the self-test of scripts/strip_cxx_comments.py, the comment
stripper scripts/check_patch_surface.sh compares stable headers with.
Usage: test_strip_cxx_comments.py <path to strip_cxx_comments.py>"""

import importlib.util
import os
import subprocess
import sys
import tempfile

SCRIPT = sys.argv[1]
spec = importlib.util.spec_from_file_location('strip_cxx_comments', SCRIPT)
lexer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lexer)

failures = 0


def check(name, ok, detail=''):
    global failures
    if ok:
        print(f'ok   {name}')
    else:
        failures += 1
        print(f'FAIL {name} {detail}')


def same(name, a, b):
    sa, sb = lexer.strip(a), lexer.strip(b)
    check(name, sa == sb, f'\n    {sa!r}\n != {sb!r}')


def differ(name, a, b):
    sa, sb = lexer.strip(a), lexer.strip(b)
    check(name, sa != sb, f'\n    both {sa!r}')


def keeps(name, src, *parts):
    s = lexer.strip(src)
    check(name, all(p in s for p in parts), f'\n    {s!r} lacks one of {parts!r}')


def drops(name, src, *parts):
    s = lexer.strip(src)
    check(name, not any(p in s for p in parts), f'\n    {s!r} keeps one of {parts!r}')


# Comment-only changes compare equal; token changes do not.
same('comment edits are invisible', 'int a = 1; // one\n/* x */ int b;\n',
     '/// doc\nint a = 1; /* uno */\n\n// more\nint b;\n')
differ('a token change is visible', 'int a = 1; // c\n', 'int a = 2; // c\n')

# String and character literals containing // and /*.
keeps('// inside a string is text', 'const char *s = "a // b"; // gone\n', 'a\\u0020//\\u0020b')
keeps('/* inside a string is text', 'auto s = "x /* y */ z";\n', '/*\\u0020y\\u0020*/')
drops('the comment after the string goes', 'auto s = "a // b"; // gone\n', 'gone')
keeps("'/' is a character", "char c = '/'; char d = '*'; // x\n", '"\'/\'"', '"\'*\'"')
keeps('an escaped quote stays inside its literal', "char q = '\\''; auto s = \"\\\" // no\";\n",
      '//\\u0020no')
drops('a comment after escaped quotes goes', "char q = '\\''; // gone\n", 'gone')
keeps('prefixed literals', "auto a = u8\"//x\"; auto b = L'/';\n", 'u8"\\"//x', 'L"\'/\'"')
differ('whitespace inside a string is a token change', 'auto s = "a b";\n', 'auto s = "a  b";\n')

# Raw string literals.
keeps('a raw string keeps // and /*', 'auto r = R"(a // b /* c */)"; // gone\n', '//\\u0020b', '/*')
drops('a raw string is followed by a real comment', 'auto r = R"(a)"; // gone\n', 'gone')
keeps('a raw string with a delimiter', 'auto r = R"xy(")" // )xy"; int z;\n', 'int z;', '//')
keeps('a prefixed raw string', 'auto r = u8R"(// x)";\n', '//\\u0020x')
differ('a splice inside a raw string is kept verbatim', 'auto r = R"(a\\\nb)";\n',
       'auto r = R"(ab)";\n')
keeps('an identifier ending in R is not a raw string', 'int fooR = 1; // gone\nint g;\n',
      'int fooR = 1; int g;')

# Line continuations.
drops('a // comment continues across a splice', 'int a; // c \\\nint hidden;\nint b;\n', 'hidden')
keeps('without the splice the next line is code', 'int a; // c\nint shown;\n', 'int shown;')
same('a splice in code joins the line', 'int ab\\\ncd;\n', 'int abcd;\n')

# Comment-like sequences inside preprocessor directives.
keeps('// inside a directive string', '#define URL "http://x" // gone\n', '#define URL "\\"http://x\\""')
drops('a directive keeps no comment', '#define URL "http://x" // gone\n', 'gone')
keeps('a header name is not a comment', '#include <a/*b*/c.h>\nint x;\n', '<a/*b*/c.h>')
keeps('a header name with //', '#include <a//b.h>\n', '<a//b.h>')
keeps('__has_include with /*', '#if __has_include(<x/*y.h>)\n#endif\n', '<x/*y.h>')
same('a block comment inside a directive is one space', '#define D 1 /* a\nb */ + 2\n',
     '#define D 1 + 2\n')
differ('moving a newline out of a directive is a token change', '#define A 1\nint x;\n',
       '#define A 1 int x;\n')
same('directive line breaks are the only ones kept', '#pragma once\nstruct S {\n  int a;\n};\n',
     '#pragma once\nstruct S { int a; };\n')

# Digit separators.
drops("a digit separator opens no literal", "int x = 1'000; // it's gone\n", 'gone')
keeps('hex digit separators', "auto h = 0xFF'FF; // c\n", "0xFF'FF")

# Fails closed.
for name, src in [('an unterminated /*', 'int a; /* x\n'),
                  ('an unterminated string', 'auto s = "abc'),
                  ('a newline inside a string', 'auto s = "ab\ncd";\n'),
                  ('an unterminated character', "char c = 'a;\n"),
                  ('an unterminated raw string', 'auto r = R"(abc;\n'),
                  ('a malformed raw delimiter', 'auto r = R"a b(x)a b";\n')]:
    try:
        lexer.strip(src)
        check(f'refuses {name}', False, '(no LexError)')
    except lexer.LexError:
        check(f'refuses {name}', True)

with tempfile.TemporaryDirectory() as d:
    def run(data):
        p = os.path.join(d, 'h.h')
        with open(p, 'wb') as f:
            f.write(data)
        return subprocess.run([sys.executable, '-I', SCRIPT, p], capture_output=True).returncode
    check('the command exits 0 on a good file', run(b'int a; // c\n') == 0)
    check('the command exits 2 on an unlexable file', run(b'int a; /* c\n') == 2)
    check('the command exits 2 on text that is not UTF-8', run(b'int a; // \xff\xfe\n') == 2)
    check('the command exits 2 on a missing file',
          subprocess.run([sys.executable, '-I', SCRIPT, os.path.join(d, 'none.h')],
                         capture_output=True).returncode == 2)

if failures:
    print(f'PatchSurface.CommentLexer: {failures} failure(s)')
    sys.exit(1)
print('PatchSurface.CommentLexer: all cases as expected')
