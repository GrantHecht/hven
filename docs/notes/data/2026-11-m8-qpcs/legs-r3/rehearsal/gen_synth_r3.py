#!/usr/bin/env python3
"""gen_synth_r3.py -- deterministic generator of the SYNTHETIC rehearsal health set for the R3 corpus-side instruments (r3-8).

  gen_synth_r3.py --out <dir> [--utc 2026-12-01T00:00:00Z]

Reads synth_seed.json (committed beside it).  Writes under <out>:
  store/NLP-46/<arm>/<base>/nlp/<tier>-<id>/{results.csv,counters-hven-sqp.csv,options/}   arms B8 X8 RD8 RD8ON, 46 cells
  store/sensq/<arm>.{csv,prov,log}                                                      134 rows per arm
  store-l2w/L2W/<arm>/default/leg/...                                                   arms B8 X8 RD8, 3 cells (budget terms 2 / 1200.0)
  store-l5/NLP-46/<arm>/default/nlp/exclusive-l5/...                                    arms RD8 RD8ON, the cells with witness_factorizations > 0
  xhash/xhash-<arm>.csv
  runner/  BINARIES.txt (synthetic arms; B8 carries the real full SHA of f02e11035), and, via make_columns_r3.py, COLUMNS-*.txt,
           OPTIONS-DIGESTS.txt, L5-RUNMODE.txt
Everything is synthetic: values are functions of the cell index.  Two NLP-46 cells are dnf_wall on every arm with no counters row
(NOT-REACHED).  host.name, host.cpu and the co-run core map are read from THIS host so that R-PROV and R-PROTO hold on it.
"""
import argparse
import csv
import datetime
import hashlib
import json
import os
import socket
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SEED = json.load(open(os.path.join(HERE, "synth_seed.json")))
WITNESS = ["witness_column_local_passes", "witness_exact_passes", "witness_floor_passes", "witness_component_only_k4",
           "witness_component_only_k8", "witness_component_only_k16", "witness_component_only_kinf", "witness_rowless_refusals",
           "witness_refusals", "witness_size_skips", "witness_numerical_skips", "witness_sign_refusals", "witness_bound_sign_flips",
           "witness_data_half_refusals", "witness_scale_floor_binds", "witness_scale_relative_stationarity_refusals",
           "witness_scale_relative_sign_refusals", "witness_scale_relative_witnessed", "witness_factorizations",
           "witness_factorization_work", "witness_reads", "witness_rounding_excused_passes", "witness_magnitude_dependent_passes",
           "witness_clean_passes", "witness_contract_errors", "witness_exit_data_half_refusals"]
SUF = "+qp.stationarity_witness_reading=true"
ARMS = ["B8", "X8", "RD8", "RD8ON"]
sha256 = lambda s: hashlib.sha256(s.encode()).hexdigest()
sha1 = lambda s: hashlib.sha1(s.encode()).hexdigest()


def sysfs(n, leaf):
    try:
        return open("/sys/devices/system/cpu/cpu%d/topology/%s" % (n, leaf)).read().strip()
    except OSError:
        return None


def core_map():
    seen, out, n = set(), [], 0
    while len(out) < 4 and n < 4096:
        p, c = sysfs(n, "physical_package_id"), sysfs(n, "core_id")
        if p is not None and c is not None and (p, c) not in seen:
            seen.add((p, c))
            out.append("pkg%s/core%s=cpu%d" % (p, c, n))
        n += 1
    return ",".join(out)


def cpu_model():
    for ln in open("/proc/cpuinfo"):
        if ln.startswith("model name"):
            return ln.split(":", 1)[1].strip()
    return "unknown-cpu"


def b8_sha():
    root = subprocess.run(["git", "-C", HERE, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
    p = subprocess.run(["git", "-C", root, "rev-parse", SEED["base_ref"] + "^{commit}"], capture_output=True, text=True)
    if p.returncode != 0:
        sys.exit("cannot resolve %s: %s" % (SEED["base_ref"], p.stderr))
    return p.stdout.strip()


def arm_sha(arm):
    return B8SHA if arm == "B8" else sha1("synthetic-hven-" + ("RD8" if arm == "RD8ON" else arm))


def lane_sha(arm):
    return sha256("lane-" + ("RD8" if arm == "RD8ON" else arm))


def grid_sha(arm):
    return sha256("grid-" + ("RD8" if arm == "RD8ON" else arm))


def label_of(arm, base):
    return base + (SUF if arm == "RD8ON" else "")


def digest_of(arm, label):
    return sha256(("none:" if arm in ("B8", "X8") else "false:" if arm == "RD8" else "true:") + label)


def header(arm, mode, utc, extra=""):
    h = ["# problems.requested: SYN", "# set.version: synthetic v0", "# schema: v1", "# harness.sha: " + SEED["harness_sha"],
         "# hven.pin.sha: " + arm_sha(arm), "# hven.pin.compiler: " + SEED["compiler"], "# lane.binary.sha256: hven-sqp=" + lane_sha(arm),
         "# host.name: " + HOST, "# host.cpu: " + CPU, "# host.physical_cores: 8", "# generated.utc: " + utc, "# mkl.num_threads: 1",
         "# run.mode: " + mode]
    if mode == "co-run":
        h += ["# run.corun.width: 4", "# run.corun.core_map: " + CMAP, "# run.corun.threads: MKL_NUM_THREADS=1 OMP_NUM_THREADS=1 in every child"]
    return "\n".join(h) + "\n"


def write_csv(path, hdr, cols, rows):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="") as h:
        h.write(hdr)
        w = csv.writer(h, lineterminator="\n")
        w.writerow(cols)
        w.writerows(rows)


def cell(i):
    """The arm-independent facts of NLP-46 cell i."""
    wall = i in SEED["nlp_wall_cells"]
    base = "default" if i < SEED["nlp_base_split"] else "sqp-qn"
    excl = (i % SEED["nlp_exclusive_every"] == SEED["nlp_exclusive_every"] - 1) or wall
    return dict(i=i, prob="SYN%02d" % (i + 1), base=base, tier="exclusive" if excl else "corun", wall=wall)


def result_row(c, arm, set_digest, budget=(300, 300)):
    lab = label_of(arm, c["base"])
    i = c["i"]
    wall_s = "%.6f" % (1.0 + 0.01 * i + (0.003 * ARMS.index(arm)))
    st, oc = ("timeout", "dnf_wall") if c["wall"] else ("optimal", "optimal")
    it = 0 if c["wall"] else 5 + i % 9
    return ["cutest/%s/hven-sqp/%s" % (c["prob"], lab), "cutest", c["prob"], "synthetic v0", set_digest, "TRAIN", "hven-sqp", lab,
            digest_of(arm, lab), "exact", budget[0], 250000, budget[1], 0, st, oc, it, 10 * it, it + 1, it + 1, it, it,
            "%.17g" % (100.0 + i), "%.17g" % (1e-10 * (i + 1)), "%.17g" % (1e-13 * (i + 1)), 0, 0, wall_s]


def witness_row(arm, i):
    v = dict.fromkeys(WITNESS, 0)
    if arm == "RD8ON":
        r = (i % 5) + 1
        v["witness_reads"] = r
        v["witness_exact_passes"] = i % 2
        v["witness_column_local_passes"] = r - (i % 2)
        v["witness_factorizations"] = 2 if i % SEED["nlp_l5_every"] == 0 else 0
        v["witness_exit_data_half_refusals"] = i % 2
    return ["%d" % v[w] for w in WITNESS]


def counters_row(c, arm):
    i = c["i"]
    lab = label_of(arm, c["base"])
    return ["cutest/%s/hven-sqp/%s" % (c["prob"], lab), 5 + i % 9, 40 + i, 10 * (5 + i % 9), 5 + i % 9, i % 3, 0, "Cold",
            "%.17g" % (1e-10 * (i + 1)), "%.17g" % (1e-13 * (i + 1))] + (witness_row(arm, i) if arm in ("RD8", "RD8ON") else [])


def options_dump(arm):
    lines = ["common.optimality_tol = 1e-06", "common.feasibility_tol = 1e-06", "common.max_iterations = 300"]
    if arm == "RD8":
        lines.append("qp.stationarity_witness_reading = false")
    if arm == "RD8ON":
        lines.append("qp.stationarity_witness_reading = true")
    lines.append("advanced.elastic_witness_start = false")
    return "\n".join(lines) + "\n"


def write_leg(root, arm, leaf, cells, utc, mode, with_counters=True, budget=(300, 300), set_digest="sd0"):
    cols = SEED["results_columns"]
    ccols = SEED["counters_columns"] + (["witness." + w for w in WITNESS] if arm in ("RD8", "RD8ON") else [])
    hdr = header(arm, mode, utc)
    write_csv(os.path.join(leaf, "results.csv"), hdr, cols, [result_row(c, arm, set_digest, budget) for c in cells])
    if with_counters:
        write_csv(os.path.join(leaf, "counters-hven-sqp.csv"), hdr, ccols, [counters_row(c, arm) for c in cells if not c["wall"]])
    os.makedirs(os.path.join(leaf, "options"), exist_ok=True)
    for c in cells:
        open(os.path.join(leaf, "options", "%s-hven-sqp.txt" % c["prob"]), "w").write(options_dump(arm))


def build(out, utc):
    nlp = [cell(i) for i in range(SEED["nlp_cells"])]
    xh = {a: [] for a in ARMS}
    for arm in ARMS:
        for base in ("default", "sqp-qn"):
            for tier in ("corun", "exclusive"):
                cs = [c for c in nlp if c["base"] == base and c["tier"] == tier]
                if cs:
                    leaf = os.path.join(out, "store", "NLP-46", arm, base, "nlp", "%s-%s" % (tier, sha1(arm + base + tier)[:8]))
                    write_leg(out, arm, leaf, cs, utc, "co-run" if tier == "corun" else "serial")
        for c in nlp:
            if not c["wall"]:
                xh[arm].append("%s,%s,%s" % (c["prob"], label_of(arm, c["base"]), "%016x" % int(sha1("x" + c["prob"])[:15], 16)))
    # L2W
    # the L2W cells are exactly the NOT-REACHED cells of the L1/L2 store (rule r3-6), now reached under the 2-iteration budget
    l2w = [dict(cell(i), tier="corun", wall=False) for i in SEED["nlp_wall_cells"]]
    for arm in ("B8", "X8", "RD8") if l2w else ():
        for c in l2w:
            xh[arm].append("%s,%s,%s" % (c["prob"], label_of(arm, c["base"]), "%016x" % int(sha1("x" + c["prob"])[:15], 16)))
        write_leg(out, arm, os.path.join(out, "store-l2w", "L2W", arm, "default", "leg"), l2w, utc, "co-run", budget=(2, 1200.0))
    os.makedirs(os.path.join(out, "xhash"), exist_ok=True)
    for arm in ARMS:
        open(os.path.join(out, "xhash", "xhash-%s.csv" % arm), "w").write("\n".join(xh[arm]) + "\n")
    # L5: exclusive serial, the cells whose RD8ON witness_factorizations > 0
    l5 = [c for c in nlp if c["i"] % SEED["nlp_l5_every"] == 0 and not c["wall"]]
    for arm in ("RD8", "RD8ON"):
        write_leg(out, arm, os.path.join(out, "store-l5", "NLP-46", arm, "default", "nlp", "exclusive-l5"), l5, utc, "serial")
    # SENS-Q
    files = SEED["sensq_controls"] + ["Z%02d_synth_qp%d.txt" % (k, 2 + k % 2) for k in range(SEED["sensq_other_files"])]
    cols = SEED["sensq_columns"]
    d = os.path.join(out, "store", "sensq")
    os.makedirs(d, exist_ok=True)
    for arm in ARMS:
        rows = []
        for fi, f in enumerate(files):
            for alg in ("refactorize", "border"):
                k = fi * 2 + (alg == "border")
                row = [f, alg, 0, "-0x1.%xp+3" % (k + 1), "%.17g" % (-10.0 - k), "%016x" % (k * 7919 + 1), 3 + k % 5, k % 4, 7 + k % 6,
                       "%.17g" % (1e-16 * (k + 1)), "%.17g" % (1e-12 * (k + 1)), "1e-09", "1e-09", arm_sha(arm),
                       {"B8": "absent", "X8": "absent", "RD8": "0", "RD8ON": "1"}[arm]]
                if arm in ("RD8", "RD8ON"):
                    v = dict.fromkeys(WITNESS, 0)
                    if arm == "RD8ON":
                        r = 1 + (k % 3) if f in SEED["sensq_controls"] else k % 3
                        v["witness_reads"] = r
                        v["witness_exact_passes"] = r // 2
                        v["witness_column_local_passes"] = r - r // 2
                        v["witness_factorizations"] = k % 2
                    row += ["%d" % v[w] for w in WITNESS]
                rows.append(row)
        ccols = cols + (["witness." + w for w in WITNESS] if arm in ("RD8", "RD8ON") else [])
        with open(os.path.join(d, arm + ".csv"), "w", newline="") as h:
            w = csv.writer(h, lineterminator="\n")
            w.writerow(ccols)
            w.writerows(rows)
        open(os.path.join(d, arm + ".log"), "w").write("%s rows=%d fails=0\n" % (arm, len(rows)))
        open(os.path.join(d, arm + ".prov"), "w").write(
            "hven.pin.sha: %s\ngrid.binary.sha256: %s\nhven.pin.compiler: %s\nhost.name: %s\nhost.cpu: %s\ngenerated.utc: %s\n"
            "mkl.num_threads: 1\nomp.num_threads: 1\n" % (arm_sha(arm), grid_sha(arm), SEED["compiler"], HOST, CPU, utc))
    # runner dir
    rd = os.path.join(out, "runner")
    os.makedirs(rd, exist_ok=True)
    with open(os.path.join(rd, "BINARIES.txt"), "w") as h:
        h.write("# SYNTHETIC BINARIES.txt for the R3 corpus-side rehearsals (gen_synth_r3.py); not an arm record\n")
        for arm in ARMS:
            h.write('declare %s hven_sha=%s lane_sha256=%s lane_src=%s prefix=/synthetic/%s grid_sha256=%s census_build_blob=%s '
                    'CMAKE_BUILD_TYPE=Release compiler="%s" D:CMAKE_BUILD_TYPE=Release D:HVEN_LTO=OFF\n' % (
                        arm, arm_sha(arm), lane_sha(arm), "ea4463c7a8f2e5348d91fda937b942a7a4ac11ce", arm, grid_sha(arm),
                        sha1("census_build.sh"), SEED["compiler"]))
    mk = os.path.join(HERE, "..", "make_columns_r3.py")
    p = subprocess.run([sys.executable, mk, "--health", os.path.join(out, "store"), "--out", rd, "--l5-results",
                        os.path.join(out, "store-l5", "NLP-46", "RD8", "default", "nlp", "exclusive-l5", "results.csv")],
                       capture_output=True, text=True)
    if p.returncode != 0:
        sys.exit("make_columns_r3.py failed: " + p.stdout + p.stderr)


B8SHA = b8_sha()
HOST, CPU, CMAP = socket.gethostname(), cpu_model(), core_map()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--no-wall", action="store_true", help="variant with no dnf_wall cell (NOT-REACHED empty; no L2W store)")
    ap.add_argument("--utc", default=datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"))
    a = ap.parse_args()
    if os.path.exists(a.out) and os.listdir(a.out):
        sys.exit("refusing to write into a non-empty %s" % a.out)
    if a.no_wall:
        SEED["nlp_wall_cells"] = []
    build(a.out, a.utc)
    print("synthetic health set written to %s (host %s, B8 %s)" % (a.out, HOST, B8SHA))


if __name__ == "__main__":
    main()
