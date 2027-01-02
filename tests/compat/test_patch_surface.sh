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
    cat > include/hven/solver/c.h << 'EOF'
#pragma once
#define T_COUNTERS(X)                                                                              \
    X(n, never,                                                                                    \
      "How many, \"n\" (of `S`).\n"                                                                \
      "More.")                                                                                     \
    X(m, never, "The m.")
#define OFFSET_ONE(f, absent, doc) offsetof(C, f),
constexpr int kOffsets[] = {T_COUNTERS(OFFSET_ONE)};
#define T_KEYS(X) X(k, never, "qp.k")
#define KEY_ONE(id, absent, key) key,
constexpr const char *kKeys[] = {T_KEYS(KEY_ONE)};
#define T_NAMED(X) X("qp.v", never, "The v.")
#define NAMED_ONE(name, absent, doc) name,
constexpr const char *kNames[] = {T_NAMED(NAMED_ONE)};
EOF
    cat > include/hven/solver/i.h <<'EOF'
struct I {
    double lower = -std::numeric_limits<double>::infinity();
    double upper = std::numeric_limits<double>::infinity();
    double cap = kInfinity;
};
EOF
    cat > include/hven/solver/d.h << 'EOF'
#pragma once
/// A designated initializer.
struct D {
    int x = 0;
    int a = 0;
};
inline D make_d() { return D{.x = 1, .a = 5}; }
EOF
    cat > include/hven/solver/m.h << 'EOF'
#pragma once
/// A designated initializer of a longer name.
struct M {
    int max_a = 0;
};
inline M make_m() { return M{.max_a = 5}; }
EOF
    cat > include/hven/solver/dup.h << 'EOF'
#pragma once
/// The same value spelled as a member and designated.
struct Dup {
    int a = 5;
};
inline Dup make_dup() { return Dup{.a = 5}; }
EOF
    cat > include/hven/solver/e.h << 'EOF'
#pragma once
/// An enumerator.
enum class E {
    a = 5,
    b = 6
};
EOF
    printf '#define HVEN_EXPERIMENTAL_OPTION_KEYS(X)\n' > include/hven/experimental/option_list.h
    printf 'inline int d() { return 1; }\n' > include/hven/detail/core/d.h
    printf 'int f() { return 1; }\n' > src/f.cpp
    printf '# Options reference\n' > docs/options-reference.md
    printf 'a = 1\n' > tests/solver/fixtures/options_dump/sqp_default.txt
    printf 'a = 2\n' > tests/solver/fixtures/options_dump/sqp_perturbed.txt
    printf 'a = 2\n' > tests/solver/fixtures/options_dump/ipm_default.txt
    printf '# README\n' > tests/solver/fixtures/experimental_dump/README.md
    printf 'static_assert(sizeof(S) == 4);\n' > tests/solver/test_options_dump.cpp
    printf 'layout sizeof hven::S 4\n' > tests/compat/manifest/v0.2.0.txt
    printf '%s\n' '#pragma once' 'namespace detail {' 'class Other;' '} // namespace detail' \
        'class F {' '  public:' '    int a = 1;' '  private:' '    int b = 2;' '};' \
        'class G {' '    // closed to users \' '  public:' '    int c = 3;' '};' > include/hven/solver/f.h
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
# infinite_ LOWER UPPER CAP -- an edit: the header of infinite defaults with these three initializers.
infinite_() {
    printf 'struct I {\n    double lower = %s;\n    double upper = %s;\n    double cap = %s;\n};\n' \
        "$1" "$2" "$3" > include/hven/solver/i.h
}
CALL='std::numeric_limits<double>::infinity()'
case_ infinite-default-respelled pass "infinite_ -kInfinity kInfinity '$CALL'"
# What it may not.
case_ infinite-default-changes-sign fail "infinite_ kInfinity '$CALL' kInfinity"
case_ infinite-call-changes-sign fail "infinite_ '$CALL' '$CALL' kInfinity"
case_ infinite-call-becomes-finite fail "infinite_ '-$CALL' 1e20 kInfinity"
case_ infinite-default-becomes-finite fail "infinite_ '-$CALL' '$CALL' 1.7976931348623157e308"
case_ stable-header-token-change fail \
    "printf '#pragma once\n/// The stable struct.\nstruct S {\n    int a = 2; // a\n};\n' > include/hven/solver/s.h"
case_ stable-header-added fail "printf 'struct T {};\n' > include/hven/solver/t.h"
case_ options-dump-fixture-change fail "printf 'a = 2\n' > tests/solver/fixtures/options_dump/sqp_default.txt"
case_ sizeof-pin-change fail "printf 'static_assert(sizeof(S) == 8);\n' > tests/solver/test_options_dump.cpp"
says_ sizeof-pin-change "a sizeof pin is edited in tests/solver/test_options_dump.cpp: static_assert(sizeof(S) == 4); -> static_assert(sizeof(S) == 8);"
case_ manifest-change fail "printf 'layout sizeof hven::S 8\n' > tests/compat/manifest/v0.2.0.txt"
case_ manifest-add pass "printf 'layout sizeof hven::S 4\\n' > tests/compat/manifest/v0.2.1.txt"
case_ manifest-remove fail "git rm -q tests/compat/manifest/v0.2.0.txt"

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
FIXPERT="printf 'a = 1\\n' > tests/solver/fixtures/options_dump/sqp_perturbed.txt"
FIXDEFREV="printf 'a = 1\\n' > tests/solver/fixtures/options_dump/ipm_default.txt"
LOG2="printf '### Unreleased\\n- a is now 2 (was 1)\\n' > CHANGELOG.md"
DH=include/hven/solver/d.h
MH=include/hven/solver/m.h
DUPH=include/hven/solver/dup.h
EH=include/hven/solver/e.h
D_HDR2="printf '#pragma once\\n/// A designated initializer.\\nstruct D {\\n    int x = 0;\\n    int a = 0;\\n};\\ninline D make_d() { return D{.x = 1, .a = 2}; }\\n' > $DH"
D_HDR_X2="printf '#pragma once\\n/// A designated initializer.\\nstruct D {\\n    int x = 0;\\n    int a = 0;\\n};\\ninline D make_d() { return D{.x = 2, .a = 2}; }\\n' > $DH"
D_DECL="mkdir -p tests/compat && printf '$DH | a | 5 | 2 | a | 1 | 2\\n' > $DECL"
D_DECL_BAD_OLD="mkdir -p tests/compat && printf '$DH | a | 4 | 2 | a | 1 | 2\\n' > $DECL"
M_HDR2="printf '#pragma once\\n/// A designated initializer of a longer name.\\nstruct M {\\n    int max_a = 0;\\n};\\ninline M make_m() { return M{.max_a = 2}; }\\n' > $MH"
M_DECL="mkdir -p tests/compat && printf '$MH | a | 5 | 2 | a | 1 | 2\\n' > $DECL"
DUP_HDR2="printf '#pragma once\\n/// The same value spelled as a member and designated.\\nstruct Dup {\\n    int a = 2;\\n};\\ninline Dup make_dup() { return Dup{.a = 2}; }\\n' > $DUPH"
D_LOG2="printf '### Unreleased\\n- a is now 2 (was 5)\\n' > CHANGELOG.md"
DUP_DECL="mkdir -p tests/compat && printf '$DUPH | a | 5 | 2 | a | 1 | 2\\n' > $DECL"
E_HDR2="printf '#pragma once\\n/// An enumerator.\\nenum class E {\\n    a = 2,\\n    b = 6\\n};\\n' > $EH"
E_DECL="mkdir -p tests/compat && printf '$EH | a | 5 | 2 | a | 1 | 2\\n' > $DECL"
case_ declared-default-change pass "$HDR2 && $DECLARE && $FIX2 && $LOG2"
# A declared default change appears forward in a defaults fixture and reversed in a perturbed one;
# the reversed pair is accepted only as a complete pair in the same perturbed file, and never
# stands in for the forward pair in the defaults fixture.
case_ declared-default-change-perturbed-reversed pass \
    "$HDR2 && $DECLARE && $FIX2 && $FIXPERT && $LOG2"
case_ declared-default-change-reversed-in-defaults fail \
    "$HDR2 && $DECLARE && $FIX2 && $FIXDEFREV && $LOG2"
says_ declared-default-change-reversed-in-defaults \
    "an options-dump fixture line changes without a declaration: -a = 2"
case_ declared-default-change-perturbed-one-reversed-line fail \
    "$HDR2 && $DECLARE && $FIX2 && $LOG2 && printf '' > tests/solver/fixtures/options_dump/sqp_perturbed.txt"
says_ declared-default-change-perturbed-one-reversed-line \
    "an options-dump fixture line changes without a declaration: -a = 2"
case_ declared-default-change-perturbed-one-reversed-added-line fail \
    "$HDR2 && $DECLARE && $FIX2 && $LOG2 && printf 'a = 1\\n' > tests/solver/fixtures/options_dump/new_perturbed.txt"
says_ declared-default-change-perturbed-one-reversed-added-line \
    "an options-dump fixture line changes without a declaration: +a = 1"
case_ declared-default-change-perturbed-reversed-without-forward fail \
    "$HDR2 && $DECLARE && $FIXPERT && $LOG2"
says_ declared-default-change-perturbed-reversed-without-forward "missing line: -a = 1"
case_ declared-default-change-perturbed-undeclared-key fail \
    "$HDR2 && $DECLARE && $FIX2 && $LOG2 && printf 'a = 2\\nb = 5\\n' > tests/solver/fixtures/options_dump/sqp_perturbed.txt"
says_ declared-default-change-perturbed-undeclared-key \
    "an options-dump fixture line changes without a declaration: +b = 5"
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
# A declared default inside a designated initializer, closed by `,` or `}`: the member is matched
# by its exact name and exactly once, like a member initializer.
case_ designated-default-change pass "$D_HDR2 && $D_DECL && $FIX2 && $D_LOG2"
case_ designated-default-undeclared fail "$D_HDR2 && $FIX2 && $D_LOG2"
case_ designated-default-wrong-old-value fail "$D_HDR2 && $D_DECL_BAD_OLD && $FIX2 && $D_LOG2"
case_ designated-default-and-other-designated-value fail "$D_HDR_X2 && $D_DECL && $FIX2 && $D_LOG2"
case_ designated-default-longer-member-name fail "$M_HDR2 && $M_DECL && $FIX2 && $D_LOG2"
case_ designated-default-matches-twice fail "$DUP_HDR2 && $DUP_DECL && $FIX2 && $D_LOG2"
case_ declared-default-enumerator fail "$E_HDR2 && $E_DECL && $FIX2 && $D_LOG2"
says_ designated-default-undeclared "the stable header $DH changes"
says_ designated-default-wrong-old-value "the declared change of a in $DH (4 -> 2) matches 0 initializers"
says_ designated-default-and-other-designated-value "the stable header $DH changes"
says_ designated-default-longer-member-name "the declared change of a in $MH (5 -> 2) matches 0 initializers"
says_ designated-default-matches-twice "the declared change of a in $DUPH (5 -> 2) matches 2 initializers"
says_ declared-default-enumerator "the declared change of a in $EH (5 -> 2) matches 0 initializers"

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

# Declared description texts: a patch may correct the description of a stable table's entry, only if
# declared, and only where the header shows that the changed literal is a description.
C_H=include/hven/solver/c.h
TEXT_DECL=tests/compat/declared_text_changes.txt
swap_() { sed "$1" "$C_H" > c.tmp && cat c.tmp > "$C_H" && rm c.tmp; } # portable `sed -i`
sha_() { printf '%s' "$1" | python3 -I -c 'import hashlib, sys; print(hashlib.sha256(sys.stdin.buffer.read()).hexdigest())'; }
text_() { printf '%s | %s | %s | %s | %s\n' "$C_H" "$1" "$2" "$(sha_ "$3")" "$(sha_ "$4")" >> "$TEXT_DECL"; } # <table> <entry> <old> <new>
N_OLD='How many, \"n\" (of `S`).\nMore.'
N_NEW='How many, \"n\" (of `S`).\nLess.'
N_EDIT="swap_ s/More/Less/"
N_TEXT='text_ T_COUNTERS n "$N_OLD" "$N_NEW"'
UNDECLARED="a description changes without a declaration that matches: $C_H | T_COUNTERS"
BEYOND="the stable header $C_H changes beyond its comments"
case_ declared-text-change pass "$N_EDIT && $N_TEXT"
case_ declared-text-change-rewrapped pass "swap_ 's/\"More/\"Le\" \"ss/' && $N_TEXT"
case_ two-declared-text-changes pass "$N_EDIT && swap_ 's/The m/An m/' && $N_TEXT && text_ T_COUNTERS m 'The m.' 'An m.'"
case_ declared-text-and-declared-default pass "$HDR2 && $DECLARE && $FIX2 && $LOG2 && $N_EDIT && $N_TEXT"
case_ undeclared-text-change fail "$N_EDIT"
says_ undeclared-text-change "$UNDECLARED | n | $(sha_ "$N_OLD") | $(sha_ "$N_NEW")"
case_ declared-text-and-an-undeclared-one fail "$N_EDIT && swap_ 's/The m/An m/' && $N_TEXT"
says_ declared-text-and-an-undeclared-one "$UNDECLARED | m |"
case_ declared-text-header-unchanged fail "$N_TEXT"
says_ declared-text-header-unchanged "the declared text change in $C_H is not in the range: stale declaration"
case_ declared-text-stale-beside-another fail "$N_EDIT && $N_TEXT && text_ T_COUNTERS m 'The m.' 'An m.'"
says_ declared-text-stale-beside-another "does not match the header's new text: stale declaration"
case_ declared-text-differs fail "swap_ s/More/Fewer/ && $N_TEXT"
says_ declared-text-differs "does not match the header's new text: stale declaration"
case_ declared-text-wrong-old-text fail "$N_EDIT && text_ T_COUNTERS n 'What it was not.' \"\$N_NEW\""
says_ declared-text-wrong-old-text "does not match the header's old text: stale declaration"
# A name or key literal fails even when it is declared: the third column is not a `doc`, or the
# first one is a string.
case_ declared-key-literal-change fail "swap_ s/qp.k/qp.j/ && text_ T_KEYS k qp.k qp.j"
says_ declared-key-literal-change "the declared text change of k in T_KEYS ($C_H) is not the description of one entry"
says_ declared-key-literal-change "$BEYOND"
case_ declared-name-literal-change fail "swap_ s/qp.v/qp.w/ && text_ T_NAMED v qp.v qp.w"
says_ declared-name-literal-change "the declared text change of v in T_NAMED ($C_H) is not the description of one entry"
says_ declared-name-literal-change "$BEYOND"
case_ declared-text-and-renamed-entry fail "$N_EDIT && swap_ 's/X(n,/X(q,/' && $N_TEXT"
says_ declared-text-and-renamed-entry "is not the description of one entry of that table at the head"
# Any other token beside a declared text still fails.
case_ declared-text-and-other-token fail "$N_EDIT && swap_ 's/constexpr int/constexpr long/' && $N_TEXT"
says_ declared-text-and-other-token "$BEYOND"
case_ declared-text-and-other-column fail "$N_EDIT && swap_ 's/X(n, never/X(n, always/' && $N_TEXT"
says_ declared-text-and-other-column "$BEYOND"
case_ declared-text-and-added-entry fail "$N_EDIT && swap_ 's/X(m, never, \"The m.\")/& X(p, never, \"The p.\")/' && $N_TEXT"
says_ declared-text-and-added-entry "$BEYOND"
case2_ declared-text-malformed-hash "$N_EDIT && printf '$C_H | T_COUNTERS | n | 12 | 34\\n' > $TEXT_DECL"
case2_ declared-text-twice "$N_EDIT && $N_TEXT && $N_TEXT"

# Declared added lines: a patch may add a forward declaration of a detail type, or a friend
# declaration of one, to a stable header, only if declared. Exactly the declared lines, byte for
# byte: nothing beside them, none stale, none that the base held.
ADD_DECL=tests/compat/declared_header_additions.txt
F_H=include/hven/solver/f.h
NS='class Other;'                   # a line of f.h inside namespace detail
PRIV='    int b = 2;'               # the last line of F's private part
CLOSED='    // closed to users \'   # G's comment that already ends in a backslash
FWD='struct Door;'
FRIEND='    friend struct detail::Door;'
# ins_ <line of f.h> <lines...> -- puts the lines after the first line that reads as the first one.
ins_() {
    local after=$1 l done_=
    shift
    while IFS= read -r l; do
        printf '%s\n' "$l"
        if [ -z "$done_" ] && [ "$l" = "$after" ]; then
            printf '%s\n' "$@"
            done_=1
        fi
    done < "$F_H" > f.tmp
    cat f.tmp > "$F_H" && rm f.tmp
}
# repl_ <line of f.h> <new line>
repl_() {
    local l
    while IFS= read -r l; do
        if [ "$l" = "$1" ]; then printf '%s\n' "$2"; else printf '%s\n' "$l"; fi
    done < "$F_H" > f.tmp
    cat f.tmp > "$F_H" && rm f.tmp
}
add_() { mkdir -p tests/compat && printf '%s | %s | %s\n' "$F_H" "$1" "why" >> "$ADD_DECL"; } # <line>
both_="ins_ \"\$NS\" \"\$FWD\" && ins_ \"\$PRIV\" \"\$FRIEND\" && add_ \"\$FWD\" && add_ \"\$FRIEND\""
friend_="ins_ \"\$PRIV\" \"\$FRIEND\" && add_ \"\$FRIEND\""
CHANGES="the stable header $F_H changes beyond its comments"
STALE="the declared line is not in $F_H: stale declaration"
BACKSLASH="at or before a difference from the base, ends in a backslash"
CONTROL="holds a control or line-separator character"

case_ declared-added-lines pass "$both_"
case_ declared-added-lines-beside-a-comment pass "ins_ \"\$PRIV\" '    // the door' && $both_"
case_ undeclared-added-line fail "ins_ \"\$PRIV\" '    friend struct detail::Other;' && $friend_"
says_ undeclared-added-line "$CHANGES"
case_ declared-added-line-twice-in-the-header fail "ins_ \"\$PRIV\" \"\$FRIEND\" && $friend_"
says_ declared-added-line-twice-in-the-header "$CHANGES"
case_ declared-added-line-and-removed-line fail "repl_ '    int a = 1;' '' && $friend_"
says_ declared-added-line-and-removed-line "$CHANGES"
case_ declared-added-line-and-changed-line fail "repl_ '    int a = 1;' '    int a = 3;' && $friend_"
says_ declared-added-line-and-changed-line "$CHANGES"
case_ declared-added-line-stale fail "add_ \"\$FRIEND\""
says_ declared-added-line-stale "$STALE: $FRIEND"
case_ declared-added-line-only-in-a-comment fail \
    "ins_ \"\$PRIV\" '    /*' \"\$FRIEND\" '    */' && add_ \"\$FRIEND\""
says_ declared-added-line-only-in-a-comment "$STALE"
case_ declared-added-line-only-in-a-literal fail \
    "ins_ \"\$PRIV\" '    const char *s = R\"(' \"\$FRIEND\" ')\";' && add_ \"\$FRIEND\""
says_ declared-added-line-only-in-a-literal "$STALE"
case_ declared-added-line-at-the-base-already fail "add_ \"\$NS\""
says_ declared-added-line-at-the-base-already "the declared line of $F_H stands there at the base already: $NS"
case_ declared-forward-outside-detail fail "ins_ \"\$PRIV\" \"    \$FWD\" && add_ \"    \$FWD\""
says_ declared-forward-outside-detail "is not directly inside a namespace detail in $F_H"
case_ declared-added-line-spaced-differently fail \
    "ins_ \"\$PRIV\" '    friend  struct detail::Door;' && add_ \"\$FRIEND\""
says_ declared-added-line-spaced-differently "$STALE"
case_ declared-added-line-indented-differently fail "ins_ \"\$PRIV\" \"  \$FRIEND\" && add_ \"\$FRIEND\""
says_ declared-added-line-indented-differently "$STALE"
case_ declared-added-line-in-another-header fail \
    "printf '%s\n' \"\$FRIEND\" >> include/hven/solver/i.h && add_ \"\$FRIEND\""
says_ declared-added-line-in-another-header "the stable header include/hven/solver/i.h changes"

# A comment ending in a backslash swallows the next line for the compiler: the declared friend is
# no code, and taking it out would comment out the `public:` that follows instead.
case_ declared-friend-behind-a-backslash fail \
    "ins_ '  private:' '// \\' \"\$FRIEND\" '  public:' && add_ \"\$FRIEND\""
says_ declared-friend-behind-a-backslash "$BACKSLASH"
# The same with the backslash already in the base: the friend goes between it and `public:`.
case_ declared-friend-behind-a-backslash-of-the-base fail "ins_ \"\$CLOSED\" \"\$FRIEND\" && add_ \"\$FRIEND\""
says_ declared-friend-behind-a-backslash-of-the-base "$BACKSLASH"
# A form feed does not end a line, so the member behind `//` is gone from the layout. The other
# characters that some readers take for a line end are refused with it.
case_ declared-member-commented-with-a-form-feed fail \
    "repl_ '    int a = 1;' \$'//\\f    int a = 1;' && $friend_"
says_ declared-member-commented-with-a-form-feed "$CONTROL"
for c in 'vertical-tab:\v' 'carriage-return:\r' 'next-line:\xc2\x85' 'line-separator:\xe2\x80\xa8' \
    'paragraph-separator:\xe2\x80\xa9'; do
    name=declared-beside-a-${c%%:*}
    case_ "$name" fail "ins_ \"\$PRIV\" \"\$(printf '// x${c#*:} y')\" && $friend_"
    says_ "$name" "$CONTROL"
done

# Only the two kinds of line may be declared: anything else is an error of the gate.
case2_ declared-a-member "ins_ \"\$PRIV\" '    int extra;' && add_ '    int extra;'"
case2_ declared-an-access-specifier "ins_ \"\$PRIV\" '  private:' && add_ '  private:'"
case2_ declared-a-virtual-function "ins_ \"\$PRIV\" '    virtual void f();' && add_ '    virtual void f();'"
# A default argument that differs only in the spaces inside its literal.
case2_ declared-a-function-with-a-literal \
    "ins_ \"\$PRIV\" '    void f(const char *s = \"a  b\");' && add_ '    void f(const char *s = \"a b\");'"
case2_ declared-a-friend-outside-detail "ins_ \"\$PRIV\" '    friend struct Door;' && add_ '    friend struct Door;'"
case2_ declared-a-line-with-a-comment "ins_ \"\$PRIV\" \"\$FRIEND // x\" && add_ \"\$FRIEND // x\""
case2_ declared-added-line-without-a-reason "mkdir -p tests/compat && printf '$F_H | struct Door;\n' > $ADD_DECL"
case2_ declared-added-line-outside-the-stable-headers \
    "mkdir -p tests/compat && printf 'include/hven/detail/core/d.h | struct E; | why\n' > $ADD_DECL"

# A friend declaration in another class than the one meant: the gate does not ask which class.
# The declaration file says why that is harmless to users.
case_ declared-friend-in-another-class pass "ins_ 'class G {' \"\$FRIEND\" && add_ \"\$FRIEND\""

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
# A member of CommonOptions is reported under the engine that carries it, not under CommonOptions.
printf 'include/hven/solver/common_options.h | m | 1 | 2 | common.m | 1 | 2\n' > "$WORK/cons/decl"
cm() { printf "consumer: FAIL: %s: stable default of 'common.m' is '%s' in the library but '1' in this object" "$1" "$2"; }
consumer_ shared-one-engine pass 1 "$(cm SqpOptions 2)"
consumer_ shared-both-engines pass 2 "$(cm SqpOptions 2)" "$(cm IpmOptions 2)"
consumer_ shared-no-engine fail 0
consumer_ shared-other-struct fail 1 "$(cm QpOptions 2)"
consumer_ shared-other-value fail 2 "$(cm SqpOptions 2)" "$(cm IpmOptions 3)"
consumer_ shared-repeated fail 2 "$(cm SqpOptions 2)" "$(cm SqpOptions 2)"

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
