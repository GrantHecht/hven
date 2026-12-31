#!/usr/bin/env python3
"""The problems reserved for final evaluation: HS1, HS24, HS38 and HS76. They are not to be used in
development runs. Every script here that runs, converts, judges or counts problems reads its lists, or the
names in its folders, through this module, which ends the program with exit code 3 at such a name, before
a problem is read or anything is run or written. It does not skip them: a list without them is
the caller's to make. Standard library only; reserved_names_selftest.py is its test.

A name is HS and the number, in upper or lower case, with any leading zeros, with or without one of "-",
"_", "." or a space between, in any folder and with any ending. Letters after the number are a variant
of the problem and reserved too (HS76I). HS10, HS100 or HS240 are other problems.

What is only looked up by a problem's name is not checked: the manifests of judge.py and
run_corpus.sh, the skip file of corpus_a.py, --lifted of kernel_judge.py.

usage: reserved_names.py LISTFILE   prints the list if it names none of them (run_corpus.sh)"""
import os
import re
import sys

EXIT = 3
NAME = re.compile(r'(?<![A-Za-z])HS[-_. ]?0*(?:1|24|38|76)(?![0-9])[A-Za-z]*', re.IGNORECASE)


def refuse(entries, where):
    """Ends the program if one of the entries names a reserved problem; else returns them as a list."""
    entries = list(entries)
    for i, e in enumerate(entries, 1):
        m = NAME.search(e)
        if m:
            print(f'{where}, entry {i}: {m.group()} is one of the problems reserved for final evaluation; not to be '
                  'used in development runs', file=sys.stderr)
            sys.exit(EXIT)
    return entries


def read_lines(path):
    """The lines of a list or a table of problems, read once, so that it can be a pipe."""
    with open(path, encoding='utf-8', errors='replace') as f:
        return refuse(f, path)


def split_pair(spec, sep=os.pathsep):
    """The two paths of an argument that joins them with the platform's path list separator: ':', or
    ';' on Windows, where a path itself has a ':' after the drive letter."""
    parts = spec.split(sep)
    if len(parts) != 2 or not all(parts):
        raise ValueError(f'{spec!r} is not two paths joined by {sep!r}')
    return tuple(parts)


def read_ids(path):
    return [l.strip() for l in read_lines(path) if l.strip()]


def names_in(folder):
    return refuse(sorted(os.listdir(folder)), folder)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    sys.stdout.writelines(read_lines(sys.argv[1]))
