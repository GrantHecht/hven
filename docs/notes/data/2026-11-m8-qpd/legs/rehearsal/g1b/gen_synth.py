#!/usr/bin/env python3
# D-13 durable rehearsal input for I-19 (legs/g1b_read.py): a synthetic G1-B run set, generated from committed files only
# (D-13 "gen_synth.py plus seed plus the committed health-store file it reads"):
#   legs/health/QB/PROD-R/ACOPP30__default__H0.row           the canonical i19 row template (QB)
#   legs/health/QB+pdiv6/PDIV-DIAG/ACOPP30__default__H0.row  its three detector keys are the diagnostic rows' values
#   legs/lbuild/BINARIES-extra.txt                           pins, lane sha256s and compiler lines
#   tools/tasks_pdiv26.tsv, legs/g1b/tasks_g1bR.tsv, legs/g1b/tasks_g1bS.tsv
# Every row is the template with its echo lines (problem, problem_set=cutest, options_label) and pin rewritten, so a diagnostic
# row and its control differ in the three detector keys and nowhere else (D-13 case 44 (e) is the clean set itself).  The
# *__H0.diag files carry ENGINEERED B / X / W / HR lines on which every frozen constant stands under band.py and
# calib_extra.py (kappa_H, eta, delta_m pick their provisional grid points with mass 0; eta_d and tau_d pick 1.78e-6 and 1e-20;
# R1b's primary share is 1% of drops), so the clean set is I-19's positive control (case 16).  These are synthetic files no
# solver produced: they are never a G1-B row.
#   gen_synth.py --out ROOT --boxlog LOG [--seed N]       (the seed fixes nothing random today; it is recorded for D-13's form)
import argparse, hashlib, os, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
LEGS = os.path.dirname(os.path.dirname(HERE))
ROUND = os.path.dirname(LEGS)
QB_ROW = os.path.join(LEGS, "health", "QB", "PROD-R", "ACOPP30__default__H0.row")
DG_ROW = os.path.join(LEGS, "health", "QB+pdiv6", "PDIV-DIAG", "ACOPP30__default__H0.row")
DET = ("side.backend_solves_detector", "side.backend_solve_rhs_detector", "side.backend_solve_refine_detector")
SUBRUNS = (("PDIV-DIAG", "g1b", "QB+pdiv6", ("H0", "P")), ("PDIV-DIAG-SEED-1", "g1b", "QB+pdiv6", ("X1",)),
           ("PDIV-DIAG-SEED-2", "g1b", "QB+pdiv6", ("X2",)), ("PROD-R", "g1bR", "QB", ("H0", "P")),
           ("PDIV-SEEDONLY-1", "g1bS", "QB+pdiv6", ("X1",)), ("PDIV-SEEDONLY-2", "g1bS", "QB+pdiv6", ("X2",)))
ENV = {"PROD-R": "HVEN_PDIV_LOG=,HVEN_PDIV_VEC=",
       "PDIV-DIAG": "HVEN_PDIV_LOG=<sub>/<task>.diag,HVEN_PDIV_VEC=<sub>/<task>.vec",
       "PDIV-DIAG-SEED-1": "HVEN_PDIV_LOG=<sub>/<task>.diag,HVEN_PDIV_VEC=<sub>/<task>.vec,HVEN_PDIV_X0_SEED=1",
       "PDIV-DIAG-SEED-2": "HVEN_PDIV_LOG=<sub>/<task>.diag,HVEN_PDIV_VEC=<sub>/<task>.vec,HVEN_PDIV_X0_SEED=2",
       "PDIV-SEEDONLY-1": "HVEN_PDIV_LOG=,HVEN_PDIV_VEC=,HVEN_PDIV_X0_SEED=1",
       "PDIV-SEEDONLY-2": "HVEN_PDIV_LOG=,HVEN_PDIV_VEC=,HVEN_PDIV_X0_SEED=2"}


def utc(t=None):
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(t))


def records():
    out = {}
    for line in open(os.path.join(LEGS, "lbuild", "BINARIES-extra.txt")):
        f = dict(x.split("=", 1) for x in line.rstrip("\n").split("\t")[1:] if "=" in x and not x.startswith("D:"))
        if line.startswith("declare\t") and f.get("arm") == "QB":
            out["QB"] = {"pin": f["hven_sha"], **f}
        elif line.startswith("diag\t") and f.get("diag_id") == "QB+pdiv6":
            out["QB+pdiv6"] = {"pin": f["derived_commit"], **f}
    return out


def template(path):
    return [l.rstrip("\n") for l in open(path)]


def row_text(tmpl, det_from, task, pin):
    name, prob, label = task[0], task[1], task[2]
    det = {l.split("=", 1)[0]: l for l in det_from if l.split("=", 1)[0] in DET}
    out = []
    for l in tmpl:
        k = l.split("=", 1)[0]
        if k == "problem":
            l = f"problem={prob}"
        elif k == "problem_set":
            l = "problem_set=cutest"
        elif k == "options_label":
            l = f"options_label={label}"
        elif k == "hven_pin_sha":
            l = f"hven_pin_sha={pin}"
        elif k in det:
            l = det[k]
        out.append(l)
    return "\n".join(out) + "\n"


def diag_block():
    """Engineered pdiv lines (formats: tools/band.py, tools/calib_extra.py)."""
    L = []
    kv = [9e-5, 1.1e-3] + [10 ** (e / 4) for e in range(-20, -17)] + [10 ** (e / 4) for e in range(-10, 9)]
    for v in kv:                        # B: runner-up kappa v (kappa_H mass 0 exactly at 3.16e-4, > 0 everywhere else)
        L.append(f"B 1 0 0 0.5 1 0 1 1 1 0 0 0:0:0:1 1:1:{v!r}:0.5")
    uv = [4e-7, 8e-6] + [10 ** (x / 4) for x in range(-32, -26)] + [10 ** (x / 4) for x in range(-19, -3)]
    for u in uv:                        # B: |T| = 2 at kappa_H (other kappa 1e-6, below every kappa_H window); u = 1 - pi/max pi
        L.append(f"B 3 0 0 0.5 1 0 1 1 1 0 0 0:0:0:1 1:1:1e-06:{1.0 - u!r}")
    dv = [9e-5, 1.1e-3] + [10 ** (x / 4) for x in range(-24, -17)] + [10 ** (x / 4) for x in range(-10, 9)]
    for v in dv:                        # X: exchange runner-up e = v (delta_m/otol mass 0 exactly at 3.16e-4)
        L.append(f"X 0 0 0 0 0 1e-09 1 0 1:1:{v!r}:0:2:10")
    for i in range(1000):               # W: 1000 drops; 10 window-edge near-ties (R1b primary 1%); 20 in-window gaps u = 0.5 (eta_d)
        if i < 10:
            L.append(f"W {i} 1 1 0.999999999999 -1 -1")
        elif i < 30:
            L.append(f"W {i} 2 1 0.5 1 0.5")
        else:
            L.append(f"W {i} 1 1 0.5 -1 -1")
    tv = [5e-20] + [10 ** (x / 2) for x in range(-37, -7)]
    L.append("HR 1 0 " + " ".join(f"{i}:{v!r}" for i, v in enumerate(tv)))   # tau_d mass 0 exactly at 1e-20
    return "\n".join(L) + "\n"


def make(root, boxlog, seed=0, now=None):
    now = now or time.time()
    t0 = utc(now)
    recs = records()
    qb, dg = template(QB_ROW), template(DG_ROW)
    roster = [l.rstrip("\n").split("\t") for l in open(os.path.join(ROUND, "tools", "tasks_pdiv26.tsv")) if l.strip()]
    block = diag_block()
    os.makedirs(root, exist_ok=True)
    hold = [f"box-lane: lane 1 acquired {time.strftime('%Y-%m-%dT%H:%M:%S%z', time.localtime(now))}"]
    for i, (prof, run, bid, mems) in enumerate(SUBRUNS):
        sub = os.path.join(root, prof)
        os.makedirs(sub)
        tasks = [t for t in roster if t[0].rsplit("__", 1)[-1] in mems]
        tsv = "".join("\t".join(t) + "\n" for t in tasks)
        open(os.path.join(sub, "tasks.tsv"), "w").write(tsv)
        rec = recs[bid]
        for t in tasks:
            det_src = dg if run == "g1b" else qb
            open(os.path.join(sub, t[0] + ".row"), "w").write(row_text(qb, det_src, t, rec["pin"]))
            if prof.startswith("PDIV-DIAG"):
                open(os.path.join(sub, t[0] + ".diag"), "w").write(block if t[0].endswith("__H0") else "Q 0 synthetic\n")
        open(os.path.join(sub, "runcells2.log"), "w").write("".join(f"{0.5 + j:8.1f}s done {t[0]} rc=0\n" for j, t in enumerate(tasks)))
        pid = 7000 + i
        hold.append(f"HOLD lane=1 cpus=4-7,12-15 holder={pid} acquired='lane 1 acquired' start={t0} leg=G1-B run={run} pid={pid}")
        hold.append(f"HOLD-END lane=1 end={t0} leg=G1-B run={run} pid={pid}")
        prov = {"format": "qpd-run-prov/1", "leg": "G1-B", "run": run, "env_profile": prof, "env_hven": ENV[prof].replace("<sub>", sub),
                "binary_id": bid, "hven_pin_sha": rec["pin"], "binary_path": rec["lane_path"], "binary_sha256": rec["lane_sha256"],
                "binaries_record": "legs/lbuild/BINARIES-extra.txt", "members": ",".join(mems), "tasks_file": os.path.join(sub, "tasks.tsv"),
                "tasks_source": "synthetic", "tasks_sha256": hashlib.sha256(tsv.encode()).hexdigest(), "tasks": str(len(tasks)),
                "harness": "/home/ghecht/Projects/hven-bench-qpdr-i19", "harness_sha": "56fa03fdf40acb38275f0a46058ddbd2da925f0e",
                "runcells2": "tools/runcells2.py:64f99796bdab704178b6ede4c95ff4853957a666", "instrument": "synthetic (gen_synth.py)",
                "timeout_s": "3600", "rerun": "0", "mkl_num_threads": "1", "omp_num_threads": "1", "width": "4", "exclusive": "0",
                "core_map": "4,5,6,7", "box_lane": "1", "box_lane_cpus": "4-7,12-15", "box_lane_log": os.path.abspath(boxlog),
                "hold_start": t0, "compiler": rec["compiler"], "host": os.uname().nodename,
                "host_cpu": open("/proc/cpuinfo").read().split("model name")[1].split(":", 1)[1].split("\n")[0].strip(),
                "utc": t0, "utc_end": t0, "runcells2_rc": "0", "timeouts": "", "echo_written": "", "synthetic_seed": str(seed)}
        open(os.path.join(sub, "RUN.prov"), "w").write("".join(f"{k}={v}\n" for k, v in prov.items()))
    open(boxlog, "w").write("\n".join(hold) + "\n")
    return t0


def make_rerun(rr, boxlog, corun_sub, task, state, seq=1, now=None):
    """A synthetic I-21 re-run of `task` of the co-run sub-run: width 1, exclusive, at the co-run's wall, plus its MAPPING line.
    state: reached (a replacing row = the co-run template row), wall (reproduced), void (a replacing row that is itself void)."""
    now = now or time.time()
    t0 = utc(now)
    prov = dict(l.rstrip("\n").split("=", 1) for l in open(os.path.join(corun_sub, "RUN.prov")))
    prof, wall = prov["env_profile"], prov["timeout_s"]
    base = os.path.join(rr, f"{seq:03d}-{task}-w{wall}")
    sub = os.path.join(base, prof)
    os.makedirs(sub)
    tl = [l for l in open(os.path.join(corun_sub, "tasks.tsv")) if l.split("\t")[0] == task]
    open(os.path.join(sub, "tasks.tsv"), "w").write("".join(tl))
    t = tl[0].rstrip("\n").split("\t")
    recs = records()
    rec = recs[prov["binary_id"]]
    qb, dg = template(QB_ROW), template(DG_ROW)
    if state == "wall":
        open(os.path.join(sub, task + ".row"), "w").write(f"CELL_BEGIN\nproblem={t[1]}\nproblem_set=cutest\noptions_label={t[2]}\n")
        log = f"  3600.0s done {task} rc=124\n"
    else:
        txt = row_text(qb, dg if prov["run"] == "g1b" else qb, t, rec["pin"])
        if state == "void":
            txt = "\n".join(("iterations=0" if l.startswith("iterations=") else "eval_f=0" if l.startswith("eval_f=") else l)
                            for l in txt.splitlines()) + "\n"
        open(os.path.join(sub, task + ".row"), "w").write(txt)
        if prof.startswith("PDIV-DIAG"):
            open(os.path.join(sub, task + ".diag"), "w").write(diag_block() if task.endswith("__H0") else "Q 0 synthetic\n")
        log = f"    12.0s done {task} rc=0\n"
    open(os.path.join(sub, "runcells2.log"), "w").write(log)
    pid = 9000 + seq
    with open(boxlog, "a") as f:
        f.write(f"box-lane: exclusive acquired {time.strftime('%Y-%m-%dT%H:%M:%S%z', time.localtime(now))}\n")
        f.write(f"HOLD lane=all cpus=0-15 holder={pid} acquired='exclusive acquired' start={t0} leg=G1-B run={prov['run']} pid={pid}\n")
        f.write(f"HOLD-END lane=all end={t0} leg=G1-B run={prov['run']} pid={pid}\n")
    np = dict(prov, env_hven=prov["env_hven"].replace(corun_sub, sub), tasks_file=os.path.join(sub, "tasks.tsv"),
              tasks_sha256=hashlib.sha256("".join(tl).encode()).hexdigest(), tasks="1", rerun="1", width="1", exclusive="1",
              core_map="0", box_lane="all", box_lane_cpus="0-15", hold_start=t0, utc=t0, utc_end=t0,
              timeouts=task if state == "wall" else "", echo_written=task if state == "wall" else "")
    open(os.path.join(sub, "RUN.prov"), "w").write("".join(f"{k}={v}\n" for k, v in np.items()))
    with open(os.path.join(rr, "MAPPING.txt"), "a") as f:
        f.write("\t".join(f"{k}={v}" for k, v in (("utc", t0), ("leg", "G1-B"), ("run", prov["run"]), ("profile", prof),
                ("binary_id", prov["binary_id"]), ("task", task), ("member", task.rsplit("__", 1)[-1]),
                ("corun_row", os.path.join(corun_sub, task + ".row")), ("rerun_row", os.path.join(sub, task + ".row")),
                ("rerun_subrun", sub), ("wall_s", wall), ("corun_wall_s", wall),
                ("outcome", "REPRODUCED-WALL" if state == "wall" else "REPLACING"), ("instrument", "synthetic"))) + "\n")
    return sub


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True); ap.add_argument("--boxlog", required=True); ap.add_argument("--seed", type=int, default=0)
    a = ap.parse_args()
    print("GENERATED", a.out, make(a.out, a.boxlog, a.seed))
