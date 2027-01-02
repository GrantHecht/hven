#!/usr/bin/env bash
# Runs the Linux gate jobs of .github/workflows/ci.yml (linux-clang-release,
# linux-gcc-install-smoke, linux-release-checks) on this machine, step for step,
# and fails if any step a job would fail on fails. That includes the checks of
# linux-release-checks, which GitHub does NOT run on every push (only weekly, by
# hand, and on a ready pull request to main): running them here before a push is
# what makes leaving them out of the push run acceptable.
#
# Why it exists: the local checks a release candidate usually gets (a native
# Release and Debug build, a parallel ctest, the install smoke on the system
# compiler) skip several of the jobs' steps -- the PCH byte-identity check,
# the stubbed Accelerate syntax check, the clang and sequential-MKL install
# smokes and the export-contract assertion -- and build with different flags
# (-march=native instead of the jobs' x86-64-v3, no preset). A candidate can
# pass all of them and still fail CI. This script runs what CI runs.
#
# What it does not cover: the macOS and Windows jobs (no Accelerate, no
# clang-cl/MSVC headers here) and the main-only coverage job
# (scripts/run_coverage.sh). Their failures still need CI.
#
# Steps (names as in ci.yml; one machine, so one after the other):
#   Configure          cmake --preset linux-clang-release -DHVEN_SIMD_ARCH=x86-64-v3
#                      -DHVEN_WITH_SPRAL=ON
#                      (the preset's binary dir, <repo>/build, as in CI: the
#                      Accelerate syntax check reads that tree's googletest)
#   Runner CPU and MKL dispatch (informational)
#   Build
#   Test               MKL_NUM_THREADS=1 ctest --parallel 4 --output-on-failure
#                      --timeout 300 (4 = the cores of the hosted runner; see
#                      HVEN_CI_LOCAL_CTEST_JOBS)
#   Slow suite (scheduled)  only with HVEN_CI_LOCAL_SLOW=1 (see Environment)
#   Accelerate backend syntax check (a SKIP counts as a failure here: in CI
#                      the build tree it needs always exists)
#   Assert PCH neutrality
#   Install smoke: system compiler, clang++ (installs the tree Build made),
#                      clang++ with sequential MKL (+ the job's configure-log
#                      grep and readelf check)
#   Assert installed export contract: of the system compiler's install
#                      (HVEN_WITH_SPRAL=OFF) and of the clang++ one (ON)
# As in CI, the steps after Build run whether or not Test passed (they are
# gated on the build only). The compiler cache CI sets up is not reproduced:
# CMake uses a local ccache, with its own configuration, if there is one.
#
# Environment:
#   HVEN_CI_LOCAL_WORKDIR      Directory for the install-smoke trees and the
#                              step logs (default: a fresh mktemp directory,
#                              kept, and printed).
#   HVEN_CI_LOCAL_JOBS         Build parallelism for every build (default 6, as CI).
#   HVEN_CI_LOCAL_CTEST_JOBS   ctest --parallel (default 4, as on the hosted
#                              runner).
#   HVEN_CI_LOCAL_STEP_PREFIX  A command every step is run under, split on
#                              spaces (e.g. a scheduler that grants a machine
#                              slot per step). Default: none.
#   HVEN_CI_LOCAL_SLOW         1 adds the workflow's scheduled "Slow suite"
#                              step (ScaleF7Slow.* in the three executables
#                              that hold it) after Test: about five minutes
#                              in Release. Route pins in it are asserted
#                              only on the reference dispatch.
#                              Default: unset (step not run).

set -uo pipefail

HVEN_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="${HVEN_CI_LOCAL_WORKDIR:-$(mktemp -d /tmp/hven-ci-local.XXXXXX)}"
JOBS="${HVEN_CI_LOCAL_JOBS:-6}"
CTEST_JOBS="${HVEN_CI_LOCAL_CTEST_JOBS:-4}"
read -r -a PREFIX <<< "${HVEN_CI_LOCAL_STEP_PREFIX:-}"
mkdir -p "${WORK}/logs"
cd "${HVEN_ROOT}" || exit 1

echo "hven CI (Linux jobs) locally: ${HVEN_ROOT} at $(git rev-parse --short HEAD 2>/dev/null || echo '?')"
echo "work dir: ${WORK}"

declare -a NAMES=() RCS=()
step() { # step <name> <bash command>; output to ${WORK}/logs/<n>.log
    local name="$1" cmd="$2" n=$((${#NAMES[@]} + 1)) rc
    local log="${WORK}/logs/$(printf '%02d' "${n}").log"
    echo "-- [${n}] ${name}"
    (cd "${HVEN_ROOT}" && "${PREFIX[@]}" bash -c "set -euo pipefail; ${cmd}") > "${log}" 2>&1
    rc=$?
    NAMES+=("${name}")
    RCS+=("${rc}")
    echo "   rc=${rc} (${log})"
    return "${rc}"
}

SMOKE="${WORK}/hven-install-smoke"
SMOKE_CLANG="${WORK}/hven-install-smoke-clang"
SMOKE_SEQ="${WORK}/hven-install-smoke-seq"
rm -rf "${SMOKE}" "${SMOKE_CLANG}" "${SMOKE_SEQ}"

step "Configure" \
    "cmake --preset linux-clang-release -DHVEN_SIMD_ARCH=x86-64-v3 -DHVEN_WITH_SPRAL=ON" &&
    step "Runner CPU and MKL dispatch" "lscpu; cat build/tests/hven_mkl_dispatch.txt" &&
    step "Build" "cmake --build build --parallel ${JOBS}"
build_ok=$?

if [ "${build_ok}" -eq 0 ]; then
    step "Test" "MKL_NUM_THREADS=1 ctest --test-dir build --parallel ${CTEST_JOBS} --output-on-failure --timeout 300"
    if [ "${HVEN_CI_LOCAL_SLOW:-}" = "1" ]; then
        step "Slow suite (scheduled)" \
            "rc=0; for exe in model/hven_model_tests sqp/hven_sqp_tests warmstart/hven_warmstart_tests; do \
               MKL_NUM_THREADS=1 build/tests/\${exe} --gtest_filter='ScaleF7Slow.*' || rc=1; done; exit \${rc}"
    fi
    step "Accelerate backend syntax check (Linux, stubbed)" \
        "rc=0; out=\$(./scripts/check_accelerate_syntax_linux.sh 2>&1) || rc=\$?; echo \"\${out}\"; \
         if echo \"\${out}\" | grep -q '^SKIP'; then echo 'SKIP is a failure here' >&2; exit 1; fi; exit \${rc}"
    step "Assert PCH neutrality (Linux)" \
        "HVEN_PCH_NEUTRALITY_JOBS=${JOBS} ./scripts/check_pch_neutrality.sh"
    step "Run hven install smoke (configure/build/install/consume)" \
        "HVEN_INSTALL_SMOKE_WORKDIR=${SMOKE} HVEN_INSTALL_SMOKE_JOBS=${JOBS} ./scripts/check_install_smoke.sh"
    smoke_ok=$?
    step "Run hven install smoke, clang front end (Linux)" \
        "HVEN_INSTALL_SMOKE_WORKDIR=${SMOKE_CLANG} HVEN_INSTALL_SMOKE_JOBS=${JOBS} \
         HVEN_INSTALL_SMOKE_BUILD_DIR=build ./scripts/check_install_smoke.sh -DCMAKE_CXX_COMPILER=clang++"
    step "Assert installed export contract, HVEN_WITH_SPRAL=ON (Linux)" \
        "targets_file=\$(find '${SMOKE_CLANG}/hven-install' -name hvenTargets.cmake -print -quit); \
         test -n \"\${targets_file}\"; \
         align=\$(grep -m1 -oE 'EIGEN_MAX_ALIGN_BYTES=[0-9]+' build/compile_commands.json | head -n1 | cut -d= -f2); \
         ./scripts/check_export_contract.sh \"\${targets_file}\" linux \"\${align}\""
    step "Run hven install smoke, sequential MKL threading (Linux)" \
        "HVEN_INSTALL_SMOKE_WORKDIR=${SMOKE_SEQ} HVEN_INSTALL_SMOKE_JOBS=${JOBS} \
         ./scripts/check_install_smoke.sh -DCMAKE_CXX_COMPILER=clang++ -DHVEN_MKL_THREADING=sequential; \
         grep -q 'MKL threading layer = sequential' '${SMOKE_SEQ}/hven-configure.log'; \
         if readelf -d '${SMOKE_SEQ}/smoke-build/hven_install_smoke' | grep -q 'iomp5'; then \
           echo 'sequential consumer still needs libiomp5' >&2; exit 1; fi"
    if [ "${smoke_ok}" -eq 0 ]; then
        step "Assert installed export contract (Linux)" \
            "targets_file=\$(find '${SMOKE}/hven-install' -name hvenTargets.cmake -print -quit); \
             test -n \"\${targets_file}\"; \
             align=\$(grep -oE 'resolved to [0-9]+' '${SMOKE}/hven-configure.log' | grep -oE '[0-9]+'); \
             ./scripts/check_export_contract.sh \"\${targets_file}\" linux \"\${align}\""
    fi
fi

echo
echo "summary (${WORK}/logs):"
fail=0
for i in "${!NAMES[@]}"; do
    printf '  %-60s %s\n' "${NAMES[$i]}" "$([ "${RCS[$i]}" -eq 0 ] && echo PASS || echo "FAIL (rc=${RCS[$i]})")"
    [ "${RCS[$i]}" -eq 0 ] || fail=1
done
[ "${build_ok}" -eq 0 ] || fail=1
exit "${fail}"
