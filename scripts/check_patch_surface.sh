#!/usr/bin/env bash
# check_patch_surface.sh BASE HEAD -- fails a commit range that a PATCH release may not contain
# (docs/stability.md: a patch changes no public API, no stable layout and no stable default).
# A range fails when it changes, between BASE and HEAD:
#   - a header under include/hven/ outside experimental/ and detail/ (added, removed or edited):
#     comment-only edits pass, because both versions are compared with comments stripped and
#     whitespace normalized, so generated header docs may improve in a patch. The stripper is
#     scripts/strip_cxx_comments.py, a small C++ lexer with its own self-test
#     (PatchSurface.CommentLexer): clang's driver has no `-fpreprocessed`, and GCC's is not on
#     every platform hven builds on;
#   - anything under tests/solver/fixtures/options_dump/ (the stable options-dump fixtures);
#   - a sizeof pin: an added or removed line, anywhere, matching `static_assert(sizeof(`;
#   - anything under tests/compat/manifest/ (the released ABI manifests).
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
[ -f "$LEXER" ] || { echo "check_patch_surface: no $LEXER" >&2; exit 2; }
command -v python3 > /dev/null || { echo "check_patch_surface: python3 is required" >&2; exit 2; }
BASE=$(git -C "$REPO" rev-parse --verify -q "$1^{commit}") || { echo "check_patch_surface: no commit '$1'" >&2; exit 2; }
HEAD=$(git -C "$REPO" rev-parse --verify -q "$2^{commit}") || { echo "check_patch_surface: no commit '$2'" >&2; exit 2; }

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
bad=0
offend() { echo "check_patch_surface: NOT A PATCH: $*"; bad=1; }

# Tokens of one version of a header, comments stripped (scripts/strip_cxx_comments.py, which
# fails closed on anything it cannot lex): empty when the file does not exist there.
tokens() {
    if git -C "$REPO" cat-file -e "$1:$2" 2> /dev/null; then
        git -C "$REPO" show "$1:$2" > "$WORK/h.h" || return 2
        python3 -I "$LEXER" "$WORK/h.h" || return 2
    fi
    return 0
}

git -C "$REPO" diff --no-renames --name-only "$BASE" "$HEAD" > "$WORK/files" || { echo "check_patch_surface: git diff failed" >&2; exit 2; }
while IFS= read -r f; do
    case "$f" in
    include/hven/experimental/* | include/hven/detail/*) ;;
    include/hven/*)
        a=$(tokens "$BASE" "$f") || { echo "check_patch_surface: cannot read or lex $f at BASE" >&2; exit 2; }
        b=$(tokens "$HEAD" "$f") || { echo "check_patch_surface: cannot read or lex $f at HEAD" >&2; exit 2; }
        [ "$a" = "$b" ] || offend "the stable header $f changes beyond its comments"
        ;;
    tests/solver/fixtures/options_dump/*) offend "the stable options-dump fixture $f changes" ;;
    tests/compat/manifest/*) offend "the released ABI manifest $f changes" ;;
    esac
done < "$WORK/files"
git -C "$REPO" diff --no-renames -U0 "$BASE" "$HEAD" > "$WORK/diff" || { echo "check_patch_surface: git diff failed" >&2; exit 2; }
grep -Ev '^(\+\+\+|---) ' "$WORK/diff" |
    grep -E '^[+-].*static_assert[[:space:]]*\([[:space:]]*sizeof[[:space:]]*\(' > "$WORK/pins" || true
while IFS= read -r l; do offend "a sizeof pin moves: $l"; done < "$WORK/pins"

if [ $bad -ne 0 ]; then
    echo "check_patch_surface: $1..$2 FAILS the patch rule"
    exit 1
fi
echo "check_patch_surface: $1..$2 is patch-clean ($(wc -l < "$WORK/files") files changed)"
exit 0
