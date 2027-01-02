#!/usr/bin/env bash
# check_patch_surface.sh BASE HEAD -- fails a commit range that a PATCH release may not contain
# (docs/stability.md: a patch changes no public API and no stable layout; until 1.0 it may change
# the default VALUE of an option, but only a DECLARED one).
# A range fails when it changes, between BASE and HEAD:
#   - a header under include/hven/ outside experimental/ and detail/ (added, removed or edited):
#     comment-only edits pass, because both versions are compared with comments stripped and
#     whitespace normalized, so generated header docs may improve in a patch. The other
#     differences allowed are a declared default value and a declared description text (below).
#     The stripper is scripts/strip_cxx_comments.py, a small C++ lexer with its own self-test
#     (PatchSurface.CommentLexer): clang's driver has no `-fpreprocessed`, and GCC's is not on
#     every platform hven builds on;
#   - anything under tests/solver/fixtures/options_dump/ (the stable options-dump fixtures), except
#     the declared default lines;
#   - a sizeof pin: an added or removed line, anywhere, matching `static_assert(sizeof(`;
#     of these only a removed line fails the range. An edited or moved pin is a removed line too,
#     and the message says which it is. A pin removed or edited can hide a layout that moved; a pin
#     only added cannot, it constrains more. Lines are read as text: a pin in a comment counts;
#   - any edit or removal under tests/compat/manifest/ (the released ABI manifests).
# Declared default changes: HEAD's tests/compat/declared_default_changes.txt lists, per member,
# the header initializer and the options-dump line before and after (format in
# scripts/declared_defaults.py). The range must contain exactly those changes: an undeclared one
# fails, a declaration the range does not contain (stale) fails, and the first CHANGELOG section
# at HEAD must name every declared member. Types, names, order and everything else still fail.
# Declared description texts: HEAD's tests/compat/declared_text_changes.txt lists, per table entry
# of a stable header, the sha256 of its description before and after (format, and how a description
# is told from a name, in scripts/declared_text.py). Again the range must contain exactly those
# changes. The CHANGELOG need not name them: no value, name or behaviour changes with them.
# Declared added lines: HEAD's tests/compat/declared_header_additions.txt lists, per line, a stable
# header, the line and a reason. Only a forward declaration of a type of namespace detail and a
# friend declaration of one may be listed, compared byte for byte; the rules, with what else fails
# a header that has such lines, are in scripts/declared_additions.py. An entry whose line the
# header does not hold at HEAD, or held at BASE already, fails.
# Everything else passes: src/, detail/, the experimental surface, the generated references,
# tests/solver/fixtures/experimental_dump/.
#
# Environment: HVEN_PATCH_SURFACE_REPO (default: this script's repository); python3 is required.
# Exit 0: the range is patch-clean; 1: it is not (every offending item printed); 2: usage or a
# step that could not run (fails closed).
set -uo pipefail

usage() { echo "usage: check_patch_surface.sh BASE HEAD" >&2; exit 2; }
[ $# -eq 2 ] || usage
REPO=${HVEN_PATCH_SURFACE_REPO:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}
LEXER="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/strip_cxx_comments.py"
DECLS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/declared_defaults.py"
TEXTS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/declared_text.py"
[ -f "$LEXER" ] || { echo "check_patch_surface: no $LEXER" >&2; exit 2; }
[ -f "$DECLS" ] || { echo "check_patch_surface: no $DECLS" >&2; exit 2; }
[ -f "$TEXTS" ] || { echo "check_patch_surface: no $TEXTS" >&2; exit 2; }
ADDS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/declared_additions.py"
[ -f "$ADDS" ] || { echo "check_patch_surface: no $ADDS" >&2; exit 2; }
command -v python3 > /dev/null || { echo "check_patch_surface: python3 is required" >&2; exit 2; }
BASE=$(git -C "$REPO" rev-parse --verify -q "$1^{commit}") || { echo "check_patch_surface: no commit '$1'" >&2; exit 2; }
HEAD=$(git -C "$REPO" rev-parse --verify -q "$2^{commit}") || { echo "check_patch_surface: no commit '$2'" >&2; exit 2; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
bad=0
offend() { echo "check_patch_surface: NOT A PATCH: $*"; bad=1; }

# Tokens of one header file, comments stripped (scripts/strip_cxx_comments.py, which
# fails closed on anything it cannot lex): empty when the file does not exist there. An infinite
# initializer reads the same in both of its spellings, `std::numeric_limits<double>::infinity()`
# and `kInfinity` (core/types.h): the value and the type are the same.
tokens_of() {
    python3 -I "$LEXER" "$1" |
        sed 's/ = \(-\{0,1\}\)std::numeric_limits<double>::infinity();/ = \1kInfinity;/g'
}
tokens() {
    if git -C "$REPO" cat-file -e "$1:$2" 2> /dev/null; then
        git -C "$REPO" show "$1:$2" > "$WORK/h.h" || return 2
        tokens_of "$WORK/h.h" || return 2
    fi
    return 0
}

# The declarations (empty when HEAD has none) and the header files the range changes.
DECL_PATH=tests/compat/declared_default_changes.txt
: > "$WORK/decl"
if git -C "$REPO" cat-file -e "$HEAD:$DECL_PATH" 2> /dev/null; then
    git -C "$REPO" show "$HEAD:$DECL_PATH" > "$WORK/decl" || exit 2
fi
python3 -I "$DECLS" headers "$WORK/decl" > "$WORK/decl_headers" || { echo "check_patch_surface: bad declaration file" >&2; exit 2; }
TEXT_DECL_PATH=tests/compat/declared_text_changes.txt
: > "$WORK/text_decl"
if git -C "$REPO" cat-file -e "$HEAD:$TEXT_DECL_PATH" 2> /dev/null; then
    git -C "$REPO" show "$HEAD:$TEXT_DECL_PATH" > "$WORK/text_decl" || exit 2
fi
python3 -I "$TEXTS" headers "$WORK/text_decl" > "$WORK/text_headers" || { echo "check_patch_surface: bad declaration file" >&2; exit 2; }
: > "$WORK/changed_headers"
# The declared added lines: each declared header of HEAD without them, as $WORK/add/<path>, is
# what the comparison below reads.
ADD_DECL_PATH=tests/compat/declared_header_additions.txt
: > "$WORK/add_decl"
if git -C "$REPO" cat-file -e "$HEAD:$ADD_DECL_PATH" 2> /dev/null; then
    git -C "$REPO" show "$HEAD:$ADD_DECL_PATH" > "$WORK/add_decl" || exit 2
fi
python3 -I "$ADDS" headers "$WORK/add_decl" > "$WORK/add_headers" || { echo "check_patch_surface: bad declaration file" >&2; exit 2; }
while IFS= read -r h; do
    mkdir -p "$WORK/add/$(dirname "$h")" || exit 2
    : > "$WORK/add_base"
    : > "$WORK/add_head"
    if git -C "$REPO" cat-file -e "$BASE:$h" 2> /dev/null; then
        git -C "$REPO" show "$BASE:$h" > "$WORK/add_base" || exit 2
    fi
    if git -C "$REPO" cat-file -e "$HEAD:$h" 2> /dev/null; then
        git -C "$REPO" show "$HEAD:$h" > "$WORK/add_head" || exit 2
    fi
    out=$(python3 -I "$ADDS" strip "$WORK/add_decl" "$h" "$WORK/add_base" "$WORK/add_head" "$WORK/add/$h")
    rc=$?
    [ $rc -le 1 ] || { echo "check_patch_surface: declaration check failed to run" >&2; exit 2; }
    [ $rc -eq 0 ] || while IFS= read -r l; do offend "$l"; done <<< "$out"
done < "$WORK/add_headers"
git -C "$REPO" diff --no-renames --name-status -z "$BASE" "$HEAD" > "$WORK/files" || { echo "check_patch_surface: git diff failed" >&2; exit 2; }
changed_files=0
while IFS= read -r -d '' status && IFS= read -r -d '' f; do
    changed_files=$((changed_files + 1))
    case "$f" in
    include/hven/experimental/* | include/hven/detail/*) ;;
    include/hven/*)
        a=$(tokens "$BASE" "$f") || { echo "check_patch_surface: cannot read or lex $f at BASE" >&2; exit 2; }
        if [ "$status" != D ] && grep -qxF "$f" "$WORK/add_headers"; then
            b=$(tokens_of "$WORK/add/$f") || { echo "check_patch_surface: cannot lex $f without its declared lines" >&2; exit 2; }
        else
            b=$(tokens "$HEAD" "$f") || { echo "check_patch_surface: cannot read or lex $f at HEAD" >&2; exit 2; }
        fi
        if [ "$a" != "$b" ]; then
            echo "$f" >> "$WORK/changed_headers"
            a=$(printf '%s\n' "$a" | python3 -I "$DECLS" apply "$WORK/decl" "$f")
            rc=$?
            [ $rc -le 1 ] || { echo "check_patch_surface: declaration check failed to run" >&2; exit 2; }
            [ $rc -eq 0 ] || { offend "$f: $a"; continue; }
            printf '%s\n' "$a" > "$WORK/a"
            printf '%s\n' "$b" > "$WORK/b"
            out=$(python3 -I "$TEXTS" compare "$WORK/text_decl" "$f" "$WORK/a" "$WORK/b")
            rc=$?
            [ $rc -le 1 ] || { echo "check_patch_surface: declaration check failed to run" >&2; exit 2; }
            [ $rc -eq 0 ] || while IFS= read -r l; do offend "$l"; done <<< "$out"
        fi
        ;;
    tests/compat/manifest/*)
        # Adding a saved record leaves previously recorded ABI baselines intact.
        [ "$status" = A ] || offend "the released ABI manifest $f changes"
        ;;
    esac
done < "$WORK/files"
while IFS= read -r h; do
    grep -qxF "$h" "$WORK/changed_headers" || offend "the declared default change in $h is not in the range: stale declaration"
done < "$WORK/decl_headers"
while IFS= read -r h; do
    grep -qxF "$h" "$WORK/changed_headers" || offend "the declared text change in $h is not in the range: stale declaration"
done < "$WORK/text_headers"
git -C "$REPO" diff --no-renames -U0 "$BASE" "$HEAD" -- tests/solver/fixtures/options_dump > "$WORK/fixdiff" || exit 2
if [ -s "$WORK/fixdiff" ] || [ -s "$WORK/decl_headers" ]; then
    out=$(python3 -I "$DECLS" fixtures "$WORK/decl" "$WORK/fixdiff")
    rc=$?
    [ $rc -le 1 ] || { echo "check_patch_surface: declaration check failed to run" >&2; exit 2; }
    [ $rc -eq 0 ] || while IFS= read -r l; do offend "$l"; done <<< "$out"
fi
if [ -s "$WORK/decl_headers" ]; then
    git -C "$REPO" show "$HEAD:CHANGELOG.md" > "$WORK/changelog" 2> /dev/null || { offend "a default change is declared but HEAD has no CHANGELOG.md"; : > "$WORK/changelog"; }
    out=$(python3 -I "$DECLS" changelog "$WORK/decl" "$WORK/changelog")
    rc=$?
    [ $rc -le 1 ] || { echo "check_patch_surface: declaration check failed to run" >&2; exit 2; }
    [ $rc -eq 0 ] || while IFS= read -r l; do offend "$l"; done <<< "$out"
fi
# The sizeof pins. Only a removed pin line decides the verdict; the added ones serve the message.
# Same type: the same text between the parentheses of `sizeof(`, whitespace normalized. A pin moved
# to another file is refused as removed there: it may be compiled under other conditions.
git -C "$REPO" diff --no-renames --no-color --no-ext-diff --src-prefix=a/ --dst-prefix=b/ -U0 "$BASE" "$HEAD" > "$WORK/diff" || { echo "check_patch_surface: git diff failed" >&2; exit 2; }
python3 -I - "$WORK/diff" > "$WORK/pins" << 'EOF' || { echo "check_patch_surface: the sizeof pin check failed to run" >&2; exit 2; }
import re
import sys

PIN = re.compile(r'static_assert\s*\(\s*sizeof\s*\(')


def pinned_type(text, start):
    """The argument of `sizeof(` that opens just before `start`; the rest of the line if it is not
    closed there."""
    depth = 1
    for i in range(start, len(text)):
        depth += {'(': 1, ')': -1}.get(text[i], 0)
        if depth == 0:
            return ' '.join(text[start:i].split())
    return ' '.join(text[start:].split())


removed, added = [], []  # (file, line text, types pinned on it)
path = {'-': '', '+': ''}
left = {'-': 0, '+': 0}  # lines the current hunk still has: a header is only read outside a hunk
with open(sys.argv[1], encoding='utf-8', errors='replace', newline='\n') as diff:
    for line in diff:
        sign, text = line[:1], line[1:]
        if left.get(sign, 0) > 0:
            left[sign] -= 1
            types = {pinned_type(text, m.end()) for m in PIN.finditer(text)}
            if types:
                pins = removed if sign == '-' else added
                pins.append((path[sign], ' '.join(text.split()), types))
        elif line.startswith(('--- ', '+++ ')):
            path[sign] = line[4:].strip().strip('"')[2:]
        elif line.startswith('@@ '):
            old, new = re.match(r'@@ -\d+(?:,(\d+))? \+\d+(?:,(\d+))? @@', line).groups()
            left = {'-': int(old or 1), '+': int(new or 1)}

for file, text, types in removed:
    same_type = [a for a in added if a[2] & types]
    here = [a for a in same_type if a[0] == file]
    identical = [a for a in same_type if a[1] == text]
    if here:
        print(f'a sizeof pin is edited in {file}: {text} -> {here[0][1]}')
    elif identical:
        print(f'a sizeof pin is removed from {file}: {text} (the identical line is added in {identical[0][0]})')
    elif same_type:
        print(f'a sizeof pin is removed from {file}: {text} '
              f'(another pin of the same type is added in {same_type[0][0]}: {same_type[0][1]})')
    else:
        print(f'a sizeof pin is removed from {file}: {text}')
EOF
while IFS= read -r l; do offend "$l"; done < "$WORK/pins"

if [ $bad -ne 0 ]; then
    echo "check_patch_surface: $1..$2 FAILS the patch rule"
    exit 1
fi
echo "check_patch_surface: $1..$2 is patch-clean ($changed_files files changed)"
exit 0
