#!/usr/bin/env python3
"""Must-kill mutation runner for the QP walk engine's default-path code.

Each mutation is an exact-once text replacement in one source file. The runner:
  1. BASELINE: builds the unmutated tree and runs the union of every named killer; ABORTS (exit 2)
     if any named killer fails clean -- a killer that fails on the head kills nothing.
  2. For each selected mutation: applies it, rebuilds, runs ITS named killers (gtest filters on the
     given test executable). KILLED = at least one named killer fails (a killer that starts and then
     dies before gtest's summary is a failure, marked CRASHED); SURVIVED = all pass;
     BUILD-FAIL = the mutated tree did not compile (reported, never counted as a kill).
  3. Restores the file (git checkout of that path), rebuilds, and re-runs the baseline killers so the
     tree ends verified clean.

Usage: qpd_mutations.py --root ROOT --build BUILD_DIR [--exe PATH] [--target hven_qp_tests]
                        [--seam-exe PATH] [--seam-target hven_qp_seam_tests]
                        [--ids M1d-1,M1d-2] [--jobs N] [--out FILE]
Run it serialized on a quiet machine (BOX_LANE_JOBS gives -j). The tree must have no uncommitted
change in a mutated file. Mutations name `killers` as gtest filters (colon-joined patterns) run on
the ordinary executable, and `seam` killers the same on the seam executable (the walk's own
records). Every killer must RUN at least one test (zero tests matched is a failure, in the
baseline and per mutation), every subprocess has a timeout, and the log goes under .scratch of the
root.
"""
import argparse, os, re, subprocess, sys, time

BUILD_TIMEOUT = 3600  # seconds, one (re)build
TEST_TIMEOUT = 900    # seconds, one killer filter

WE = "src/qp/walk/walk_engine.cpp"

# id -> dict(file, old, new, killers, what)
MUTATIONS = {}

def mut(id, what, file, old, new, killers, seam=""):
    MUTATIONS[id] = dict(what=what, file=file, old=old, new=new, killers=killers, seam=seam)

# The degeneracy arms R1a-R1d (and their mutations) were removed in 0.2.0. What survives is
# default-path code: the zero-motion cap (killer in seam/test_qp_zero_motion_cap.cpp) and the
# degeneracy perturbation the cycle-proof memory arms.

# ---- the zero-motion cap -------------------------------------------------------------
# M-R1-1, M-R1-2 (the rank repair's per-solve budget) and M-N4-1, M-N4-2 (the cap's size) are not
# registered since the 0.2.0 removal: their killers were seam tests whose QPs reach the repair
# loop only under degeneracy arm R1a, which was removed; no default-path killer is known for them.
mut("M-N4-4", "no zero-motion cap", WE,
    "        if (eff_opts.independent_working_set &&\n            seen.pt_events >\n                HVEN_QPD_ZERO_MOTION_CAP_SIZE(",
    "        if (false && eff_opts.independent_working_set &&\n            seen.pt_events >\n                HVEN_QPD_ZERO_MOTION_CAP_SIZE(",
    "", seam="QpZeroMotionCap.EndsTheSolve")

# ---- degeneracy perturbation
# ------------------------------------------------------------------------------------ M-P1 (no
# restoration at a KKT point reached on perturbed data) is not registered since the 0.2.0 removal:
# its killer (Perturb.TerminalRestores) reached that site only through the removed
# degeneracy_perturbation option, and no default-path test (QpCycleProof.* included) reaches it.
mut("M-P2", "restoration leaves the pins at the perturbed bounds", WE,
    "    for (std::size_t i = 0; i < bs.size(); ++i) {\n        const Index c = static_cast<Index>(i);",
    "    for (std::size_t i = 0; i < 0; ++i) {\n        const Index c = static_cast<Index>(i);",
    "Perturb.RestoreIsExact")
mut("M-P4", "restoration does not clamp free coordinates into the exact box", WE,
    "            x(c) = std::min(std::max(x(c), st.exact_lower(c)), st.exact_upper(c));",
    "            (void)c;",
    "Perturb.RestoreClampsFreeCoordinates")
mut("M-P3", "rows relaxed inward instead of outward", WE,
    "                st.work->bi(m.idx) = st.exact_bi(m.idx) + st.eps_row[k];",
    "                st.work->bi(m.idx) = st.exact_bi(m.idx) - st.eps_row[k];",
    "Perturb.ActivationBreaksTie")

def sh(cmd, cwd, log=None, check=False, timeout=TEST_TIMEOUT):
    try:
        r = subprocess.run(cmd, cwd=cwd, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, timeout=timeout)
        out, rc = r.stdout, r.returncode
    except subprocess.TimeoutExpired as e:
        out = (e.stdout.decode() if isinstance(e.stdout, bytes) else (e.stdout or "")) + f"\nTIMEOUT after {timeout} s\n"
        rc = 124
    if log is not None:
        log.write(f"$ {cmd}\n{out}\n")
        log.flush()
    if check and rc != 0:
        raise SystemExit(f"command failed ({rc}): {cmd}\n{out[-2000:]}")
    return subprocess.CompletedProcess(cmd, rc, out)

def tests_run(out):
    """The number of tests gtest STARTED (its `[ RUN      ]` lines; 0 when the filter matched
    nothing). Counted from the start lines, not the closing summary: a killer that fails and then
    aborts (a mutant can index out of range after the assertions have already failed) never prints
    the summary, and must not be mistaken for a filter that matched nothing."""
    return len(re.findall(r"^\[ RUN      \] ", out, re.M))

def finished(out):
    """gtest printed its closing summary (the process did not die mid-test)."""
    return re.search(r"^\[==========\] \d+ tests? from .* ran", out, re.M) is not None

def killer_list(m):
    return [(k, "ord") for k in m["killers"].split(":") if k] + [(k, "seam") for k in m["seam"].split(":") if k]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", required=True)
    ap.add_argument("--build", required=True)
    ap.add_argument("--target", default="hven_qp_tests")
    ap.add_argument("--exe", default=None)
    ap.add_argument("--seam-target", default="hven_qp_seam_tests")
    ap.add_argument("--seam-exe", default=None)
    ap.add_argument("--ids", default=None)
    ap.add_argument("--jobs", default=os.environ.get("BOX_LANE_JOBS", "4"))
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    build = os.path.abspath(a.build)
    exe = a.exe or os.path.join(build, "tests", "qp", a.target)
    # Both executables are built in the same directory (tests/qp of the build tree).
    seam_exe = a.seam_exe or os.path.join(os.path.dirname(exe), a.seam_target)
    ids = a.ids.split(",") if a.ids else list(MUTATIONS)
    for i in ids:
        if i not in MUTATIONS:
            raise SystemExit(f"unknown mutation {i}")
    out = open(a.out, "w") if a.out else sys.stdout
    os.makedirs(os.path.join(root, ".scratch"), exist_ok=True)
    log = open(a.out + ".log" if a.out else os.path.join(root, ".scratch", "qpd_mutations.log"), "w")
    exes = {"ord": exe, "seam": seam_exe}
    targets = [a.target] + ([a.seam_target] if any(MUTATIONS[i]["seam"] for i in ids) else [])

    def build_it():
        return sh(f"cmake --build {build} --target {' '.join(targets)} -j{a.jobs}", root, log,
                  timeout=BUILD_TIMEOUT)

    def run_killer(k, kind):
        return sh(f"{exes[kind]} --gtest_filter='{k}'", root, log)

    all_killers = sorted({kk for i in ids for kk in killer_list(MUTATIONS[i])})
    out.write(f"# QPD mutation run {time.strftime('%Y-%m-%d %H:%M:%S')} root={root}\n")
    out.write(f"# commit {sh('git rev-parse HEAD', root).stdout.strip()}\n")
    # --- baseline
    r = build_it()
    if r.returncode != 0:
        out.write("BASELINE BUILD FAILED\n")
        out.write(r.stdout[-3000:])
        sys.exit(2)
    for k, kind in all_killers:
        r = run_killer(k, kind)
        if r.returncode != 0 or tests_run(r.stdout) == 0:
            out.write(f"BASELINE ABORT: named killer {k} ({kind}) fails or runs zero tests on the unmutated tree\n")
            out.write(r.stdout[-3000:])
            sys.exit(2)
    out.write(f"baseline: all {len(all_killers)} named killers run and pass clean\n")
    # --- mutations
    table = []
    for i in ids:
        m = MUTATIONS[i]
        path = os.path.join(root, m["file"])
        src = open(path).read()
        n = src.count(m["old"])
        names = ":".join(k for k, _ in killer_list(m))
        if n != 1:
            table.append((i, m["what"], names, f"BAD-SPEC (old text occurs {n}x)", ""))
            continue
        open(path, "w").write(src.replace(m["old"], m["new"], 1))
        try:
            rb = build_it()
            if rb.returncode != 0:
                table.append((i, m["what"], names, "BUILD-FAIL", ""))
            else:
                failed = []
                for k, kind in killer_list(m):
                    rk = run_killer(k, kind)
                    if tests_run(rk.stdout) == 0:
                        failed.append(k + "(NO TEST RAN)")
                    elif rk.returncode != 0:
                        failed.append(k if finished(rk.stdout) else k + "(CRASHED)")
                killed = any("NO TEST RAN" not in f for f in failed)
                table.append((i, m["what"], names, "KILLED" if killed else "SURVIVED", ",".join(failed)))
        finally:
            sh(f"git checkout -- {m['file']}", root, log)
    # --- restore and re-verify
    rb = build_it()
    clean_ok = rb.returncode == 0
    for k, kind in all_killers:
        rk = run_killer(k, kind)
        clean_ok = clean_ok and rk.returncode == 0 and tests_run(rk.stdout) > 0
    out.write("\n| id | mutation | killer(s) | result | failing killer(s) |\n|---|---|---|---|---|\n")
    for row in table:
        out.write("| " + " | ".join(row) + " |\n")
    out.write(f"\nrestored tree rebuilt and killers pass clean: {clean_ok}\n")
    out.flush()
    bad = [r for r in table if r[3] != "KILLED"]
    sys.exit(1 if bad or not clean_ok else 0)

if __name__ == "__main__":
    main()
