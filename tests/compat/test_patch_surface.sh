#!/usr/bin/env bash
# PatchSurface.SyntheticRanges: the self-test of scripts/check_patch_surface.sh. One throw-away
# repository per rule, each with one synthetic commit on top of a minimal base; the script must
# pass the ranges a patch may contain and fail the ones it may not.
# Usage: test_patch_surface.sh <path to check_patch_surface.sh>
set -uo pipefail
SCRIPT=$1
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
failures=0

base_repo() {
    local r=$1
    mkdir -p "$r" && cd "$r" || exit 2
    git init -q . && git config user.email t@t && git config user.name t
    mkdir -p include/hven/solver include/hven/experimental include/hven/detail/core src docs \
        tests/solver/fixtures/options_dump tests/solver/fixtures/experimental_dump tests/compat/manifest
    printf '#pragma once\n/// The stable struct.\nstruct S {\n    int a = 1; // a\n};\n' > include/hven/solver/s.h
    printf '#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)\n' > include/hven/experimental/option_list.h
    printf 'inline int d() { return 1; }\n' > include/hven/detail/core/d.h
    printf 'int f() { return 1; }\n' > src/f.cpp
    printf '# Options reference\n' > docs/options-reference.md
    printf 'a = 1\n' > tests/solver/fixtures/options_dump/sqp_default.txt
    printf '# README\n' > tests/solver/fixtures/experimental_dump/README.md
    printf 'static_assert(sizeof(S) == 4);\n' > tests/solver/test_options_dump.cpp
    printf 'layout sizeof hven::S 4\n' > tests/compat/manifest/v0.2.0.txt
    git add -A && git commit -qm base
}

# case <name> <expect: pass|fail> <shell edit run in the repository>
case_() {
    local name=$1 expect=$2 edit=$3 r="$WORK/$1"
    (base_repo "$r") > /dev/null || { echo "SETUP FAILED $name"; failures=$((failures + 1)); return; }
    (cd "$r" && eval "$edit" && git add -A && git commit -qm "$name") ||
        { echo "EDIT FAILED $name"; failures=$((failures + 1)); return; }
    HVEN_PATCH_SURFACE_REPO="$r" "$SCRIPT" HEAD~1 HEAD > "$WORK/$name.out" 2>&1
    local rc=$?
    local got=fail
    [ $rc -eq 0 ] && got=pass
    if [ $rc -eq 2 ] || [ "$got" != "$expect" ]; then
        echo "FAIL $name: expected $expect, script exited $rc"
        sed 's/^/    /' "$WORK/$name.out"
        failures=$((failures + 1))
    else
        echo "ok   $name ($expect)"
    fi
}

# says_ <name> <text>: the output of case <name> contains <text>, so it failed for that reason.
says_() {
    if grep -qF -- "$2" "$WORK/$1.out"; then
        echo "ok   $1 says: $2"
    else
        echo "FAIL $1: the output does not say: $2"
        sed 's/^/    /' "$WORK/$1.out"
        failures=$((failures + 1))
    fi
}

# case2_ <name> <shell edit>: a range the script must refuse as a malformed declaration (exit 2).
case2_() {
    local name=$1 edit=$2 r="$WORK/$1"
    (base_repo "$r") > /dev/null || { echo "SETUP FAILED $name"; failures=$((failures + 1)); return; }
    (cd "$r" && eval "$edit" && git add -A && git commit -qm "$name") ||
        { echo "EDIT FAILED $name"; failures=$((failures + 1)); return; }
    HVEN_PATCH_SURFACE_REPO="$r" "$SCRIPT" HEAD~1 HEAD > "$WORK/$name.out" 2>&1
    local rc=$?
    if [ $rc -eq 2 ] && grep -q 'bad declaration file' "$WORK/$name.out"; then
        echo "ok   $name (exit 2)"
    else
        echo "FAIL $name: expected exit 2 (bad declaration file), script exited $rc"
        sed 's/^/    /' "$WORK/$name.out"
        failures=$((failures + 1))
    fi
}

# What a patch may contain.
case_ experimental-key-appended pass \
    "printf '#define HVEN_EXPERIMENTAL_OPTION_KEYS(X) X(K, 7, \"qp.k\", bool)\n' > include/hven/experimental/option_list.h"
case_ detail-change pass "printf 'inline int d() { return 2; }\n' > include/hven/detail/core/d.h"
case_ src-change pass "printf 'int f() { return 2; }\n' > src/f.cpp"
case_ comment-only-stable-header pass \
    "printf '#pragma once\n/// The stable struct, better explained.\nstruct S {\n    int a = 1; /* the a */\n};\n' > include/hven/solver/s.h"
case_ regenerated-reference pass "printf '# Options reference\nmore\n' > docs/options-reference.md"
case_ experimental-dump-fixture pass \
    "printf 'experimental.qp.k = true\n' > tests/solver/fixtures/experimental_dump/sqp_experimental_perturbed.txt"
# What it may not.
case_ stable-header-token-change fail \
    "printf '#pragma once\n/// The stable struct.\nstruct S {\n    int a = 2; // a\n};\n' > include/hven/solver/s.h"
case_ stable-header-added fail "printf 'struct T {};\n' > include/hven/solver/t.h"
case_ options-dump-fixture-change fail "printf 'a = 2\n' > tests/solver/fixtures/options_dump/sqp_default.txt"
case_ sizeof-pin-change fail "printf 'static_assert(sizeof(S) == 8);\n' > tests/solver/test_options_dump.cpp"
says_ sizeof-pin-change "a sizeof pin is edited in tests/solver/test_options_dump.cpp: static_assert(sizeof(S) == 4); -> static_assert(sizeof(S) == 8);"
case_ manifest-change fail "printf 'layout sizeof hven::S 8\n' > tests/compat/manifest/v0.2.0.txt"

case_ options-dump-fixture-moved-away fail \
    "git mv tests/solver/fixtures/options_dump/sqp_default.txt docs/sqp_default.txt"

# A sizeof pin may be added, on its own or beside other changes; one that was there may not be
# removed, edited or moved, in any directory.
PINS=tests/solver/test_options_dump.cpp
case_ sizeof-pin-added pass "printf 'static_assert(sizeof(T) == 8);\n' >> $PINS"
case_ sizeof-pin-added-with-other-changes pass \
    "printf 'struct T { long a; };\nstatic_assert(sizeof(T) == 8);\nint f() { return 2; }\n' > src/f.cpp && printf '# Options reference\nmore\n' > docs/options-reference.md"
case_ sizeof-pin-added-in-a-stable-header fail "printf 'static_assert(sizeof(S) == 4);\n' >> include/hven/solver/s.h"
says_ sizeof-pin-added-in-a-stable-header "the stable header include/hven/solver/s.h changes"
case_ sizeof-pin-removed fail "printf '// none\n' > $PINS"
says_ sizeof-pin-removed "a sizeof pin is removed from $PINS: static_assert(sizeof(S) == 4);"
case_ sizeof-pin-removed-another-type-added fail "printf 'static_assert(sizeof(T) == 8);\n' > $PINS"
says_ sizeof-pin-removed-another-type-added "a sizeof pin is removed from $PINS: static_assert(sizeof(S) == 4);"
case_ sizeof-pin-removed-and-added-elsewhere fail \
    "printf '// none\n' > $PINS && printf 'static_assert(sizeof( S ) == 8);\n' >> src/f.cpp"
says_ sizeof-pin-removed-and-added-elsewhere "(another pin of the same type is added in src/f.cpp: static_assert(sizeof( S ) == 8);)"
case_ sizeof-pin-moved fail "printf '// none\n' > $PINS && printf 'static_assert(sizeof(S) == 4);\n' >> src/f.cpp"
says_ sizeof-pin-moved "(the identical line is added in src/f.cpp)"
case_ sizeof-pin-commented-out fail "printf '// static_assert(sizeof(S) == 4);\n' > $PINS"
says_ sizeof-pin-commented-out "a sizeof pin is edited in $PINS"

# Declared default changes: until 1.0 a patch may change a default value, only if declared, in the
# header, the options-dump fixture and the CHANGELOG alike.
DECL=tests/compat/declared_default_changes.txt
HDR2="printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int a = 2; // a\\n};\\n' > include/hven/solver/s.h"
DECLARE="mkdir -p tests/compat && printf 'include/hven/solver/s.h | a | 1 | 2 | a | 1 | 2\\n' > $DECL"
FIX2="printf 'a = 2\\n' > tests/solver/fixtures/options_dump/sqp_default.txt"
LOG2="printf '### Unreleased\\n- a is now 2 (was 1)\\n' > CHANGELOG.md"
case_ declared-default-change pass "$HDR2 && $DECLARE && $FIX2 && $LOG2"
case_ undeclared-default-change fail "$HDR2 && $FIX2 && $LOG2"
case_ declared-but-header-unchanged fail "$DECLARE && $FIX2 && $LOG2"
case_ declared-but-fixture-unchanged fail "$HDR2 && $DECLARE && $LOG2"
case_ declared-default-fixture-differs fail "$HDR2 && $DECLARE && printf 'a = 3\\n' > tests/solver/fixtures/options_dump/sqp_default.txt && $LOG2"
case_ declared-default-not-in-changelog fail "$HDR2 && $DECLARE && $FIX2 && printf '### Unreleased\\n- nothing\\n' > CHANGELOG.md"
case_ declared-default-and-other-value fail \
    "$HDR2 && $DECLARE && $FIX2 && $LOG2 && printf 'a = 3\\n' >> tests/solver/fixtures/options_dump/sqp_default.txt"
case_ declared-default-wrong-new-value fail \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int a = 7; // a\\n};\\n' > include/hven/solver/s.h && $DECLARE && $FIX2 && $LOG2"
case_ declared-default-and-added-member fail \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int a = 2; // a\\n    int b = 5;\\n};\\n' > include/hven/solver/s.h && $DECLARE && $FIX2 && $LOG2"
case_ declared-default-and-changed-type fail \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    long a = 2; // a\\n};\\n' > include/hven/solver/s.h && $DECLARE && $FIX2 && $LOG2"
case_ declared-default-and-renamed-member fail \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int c = 2; // a\\n};\\n' > include/hven/solver/s.h && $DECLARE && $FIX2 && $LOG2"
case_ declared-default-and-reordered-members fail \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int b = 5;\\n    int a = 2;\\n};\\n' > include/hven/solver/s.h && $DECLARE && $FIX2 && $LOG2"

# A declared field cannot smuggle a second header change: old/new carry none of ; { } ( ) , = #, and
# member is a plain identifier.
case2_ declared-value-hides-a-header-change \
    "printf '#pragma once\\n/// The stable struct.\\nstruct S {\\n    int a = 2; }; int f(int extra_arg); struct U { int b = 0; // a\\n};\\n' > include/hven/solver/s.h && mkdir -p tests/compat && printf 'include/hven/solver/s.h | a | 1; }; int f() | 2; }; int f(int extra_arg) | a | 1 | 2\\n' > $DECL && $FIX2 && $LOG2"
case2_ declared-member-is-not-an-identifier \
    "$HDR2 && mkdir -p tests/compat && printf 'include/hven/solver/s.h | a = 1; int z | 1 | 2 | a | 1 | 2\\n' > $DECL && $FIX2 && $LOG2"
# The CHANGELOG must give the old and the new value near the member's name, not only the name.
case_ declared-default-changelog-without-values fail "$HDR2 && $DECLARE && $FIX2 && printf '### Unreleased\\n- a changed\\n' > CHANGELOG.md"
case_ declared-default-changelog-wrong-old-value fail "$HDR2 && $DECLARE && $FIX2 && printf '### Unreleased\\n- a is now 2 (was 5)\\n' > CHANGELOG.md"
# The first section runs to the next heading of its own level or higher: a declaration under one of
# its sub-headings is inside it, one only under the next release's heading is not.
case_ declared-default-under-a-sub-heading pass "$HDR2 && $DECLARE && $FIX2 && printf '# Changelog\\n\\n## 0.2.1\\n\\n### Interior point\\n- b\\n\\n### Other\\n- a is now 2 (was 1)\\n\\n## 0.2.0\\n- c\\n' > CHANGELOG.md"
case_ declared-default-only-in-the-older-section fail "$HDR2 && $DECLARE && $FIX2 && printf '# Changelog\\n\\n## 0.2.1\\n\\n### Interior point\\n- b\\n\\n## 0.2.0\\n- a is now 2 (was 1)\\n' > CHANGELOG.md"

# The `consumer` subcommand: the base release's compat consumer may fail on EXACTLY the declared
# default changes, each as it words it, with the matching failure count.
DD="$(cd "$(dirname "$SCRIPT")" && pwd)/declared_defaults.py"
mkdir -p "$WORK/cons" && printf 'include/hven/solver/s.h | a | 1 | 2 | a | 1 | 2\ninclude/hven/solver/t.h | b | 3 | 4 | b | 3 | 4\n' > "$WORK/cons/decl"
CA="consumer: FAIL: S: stable default of 'a' is '2' in the library but '1' in this object"
CB="consumer: FAIL: T: stable default of 'b' is '4' in the library but '3' in this object"
consumer_() { # <name> <expect pass|fail> <failure count> <lines...>
    local name=$1 expect=$2 n=$3; shift 3
    { printf 'consumer: ok something\n'; for l in "$@"; do printf '%s\n' "$l"; done; printf 'consumer: done; %s failure(s)\n' "$n"; } > "$WORK/cons/$name.out"
    python3 -I "$DD" consumer "$WORK/cons/decl" "$WORK/cons/$name.out" > "$WORK/cons/$name.res" 2>&1
    local rc=$? got=fail
    [ $rc -eq 0 ] && got=pass
    if [ $rc -le 1 ] && [ "$got" = "$expect" ]; then echo "ok   consumer-$name ($expect)"
    else echo "FAIL consumer-$name: expected $expect, exit $rc"; sed 's/^/    /' "$WORK/cons/$name.res"; failures=$((failures + 1)); fi
}
consumer_ exact-set pass 2 "$CA" "$CB"
consumer_ missing-declared fail 1 "$CA"
consumer_ extra-undeclared fail 3 "$CA" "$CB" "consumer: FAIL: S: stable default of 'z' is '9' in the library but '8' in this object"
consumer_ unrelated-failure fail 2 "$CA" "consumer: FAIL: layout of S changed"
consumer_ wrong-count fail 5 "$CA" "$CB"

# Usage, a missing commit and a stable header the comment stripper cannot lex fail closed (exit 2).
r="$WORK/usage"
(base_repo "$r") > /dev/null
HVEN_PATCH_SURFACE_REPO="$r" "$SCRIPT" HEAD > /dev/null 2>&1
[ $? -eq 2 ] && echo "ok   usage (exit 2)" || { echo "FAIL usage"; failures=$((failures + 1)); }
HVEN_PATCH_SURFACE_REPO="$r" "$SCRIPT" HEAD no-such-ref > /dev/null 2>&1
[ $? -eq 2 ] && echo "ok   unknown ref (exit 2)" || { echo "FAIL unknown ref"; failures=$((failures + 1)); }

r="$WORK/unlexable"
(base_repo "$r") > /dev/null
(cd "$r" && printf 'struct S { /* never closed\n' > include/hven/solver/s.h && git commit -qam unlexable)
HVEN_PATCH_SURFACE_REPO="$r" "$SCRIPT" HEAD~1 HEAD > "$WORK/unlexable.out" 2>&1
[ $? -eq 2 ] && grep -q 'unterminated' "$WORK/unlexable.out" && echo "ok   unlexable stable header (exit 2)" ||
    { echo "FAIL unlexable stable header"; sed 's/^/    /' "$WORK/unlexable.out"; failures=$((failures + 1)); }

if [ $failures -ne 0 ]; then
    echo "PatchSurface.SyntheticRanges: $failures failure(s)"
    exit 1
fi
echo "PatchSurface.SyntheticRanges: all cases as expected"
