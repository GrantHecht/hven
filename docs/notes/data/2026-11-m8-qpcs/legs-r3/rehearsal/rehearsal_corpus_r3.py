#!/usr/bin/env python3
"""rehearsal_corpus_r3.py -- the R3 (r3-8) rehearsal of the corpus-side instruments, against their COMMITTED blobs.

  rehearsal_corpus_r3.py --scratch <dir> --bench <hven-bench checkout> --out <legs-r3 dir>

Instruments rehearsed: qpcs_compare_r3.py (A), sensq_compare_r3.py (B), qpcs_l3_reader.py (C), l2w_cells_r3.py (D), l5_cells_r3.py (I),
qpcs_l5_report.py (J), preflight_leg.sh (M); r3core.py rides with every reader.  Cases are the r3-8 cases whose applicability-matrix
cell is not `n/a` for these instruments; every cell's expected rc and token below is transcribed from the r3-8 matrix (the frozen text),
and a mismatch is a FAIL of the instrument, never an edit of the expectation.

Inputs: the SYNTHETIC health set of gen_synth_r3.py (+ synth_seed.json), regenerated fresh in <scratch>; every case is a mutation of a
copy.  Writes <out>/rehearsal-<leg>.txt for L1 L2 L2W L3 L5.  rc 0 iff every executed case PASSes and no matrix cell is left uncovered.
Refuses to run unless the instruments' working-tree blobs equal their blobs at HEAD (the evidence is of the committed blob)."""
import argparse
import csv
import datetime
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
LEGS = os.path.dirname(HERE)
DATA = os.path.dirname(LEGS)
sys.path.insert(0, HERE)
sys.path.insert(0, LEGS)
import gen_synth_r3 as G  # noqa: E402
import r3core as R  # noqa: E402

D = "docs/notes/data/2026-11-m8-qpcs"
PATHS = {"A": "qpcs_compare_r3.py", "B": "sensq_compare_r3.py", "C": "qpcs_l3_reader.py", "D": "l2w_cells_r3.py", "I": "l5_cells_r3.py",
         "J": "qpcs_l5_report.py", "M": "preflight_leg.sh", "core": "r3core.py"}
NAMES = {"A": "qpcs_compare_r3.py", "B": "sensq_compare_r3.py", "C": "qpcs_l3_reader.py", "D": "l2w_cells_r3.py", "I": "l5_cells_r3.py",
         "J": "qpcs_l5_report.py", "M": "preflight_leg.sh"}
LEG_INSTR = {"L1": ["A", "B", "M"], "L2": ["A", "B", "M"], "L2W": ["A", "D", "M"], "L3": ["B", "C", "M"], "L5": ["I", "J", "M"]}
TOKENS = {"R-PIN", "R-NAMES", "R-ROOT", "R-PROV", "R-PROTO", "R-SCHEMA", "R-MODE", "R-COUNT", "R-ERR", "R-SELF", "DIFF", "WITNESS-OFF",
          "L3-ID", "NONVAC", "RUNMODE", "BUDGET", "CELL_FAIL", "INSTR-MISSING", "INSTR-BLOB", "EVIDENCE", "OK"}
FF = "ff371b35ebbc1ce22ccab25aff24aa36a84c0756"
# ----------------------------------------------------------------------------------------------------------------- the r3-8 matrix
# MATRIX[case][instrument] = (rc, token); instruments absent from a case's dict are n/a.  Transcribed from the frozen applicability
# matrix, columns A B C D I J M.  Multi-valued cells (22, 26, 27, 28) are given per variant in VARIANTS.
P = lambda tok: (2, tok)
MATRIX = {
    1: dict(A=P("R-PIN"), B=P("R-PIN"), C=P("R-PIN"), D=P("R-PIN"), I=P("R-PIN")),
    2: dict(A=P("R-PIN"), B=P("R-PIN"), C=P("R-PIN"), D=P("R-PIN"), I=P("R-PIN"), J=P("R-PIN")),
    3: dict(A=P("R-NAMES"), B=P("R-NAMES"), C=P("R-NAMES"), D=P("R-NAMES"), I=P("R-NAMES"), J=P("R-NAMES")),
    4: dict(A=P("R-PIN"), B=P("R-PIN"), C=P("R-PIN"), D=P("R-PIN"), I=P("R-PIN"), J=P("R-PIN")),
    5: dict(A=P("R-PIN"), B=P("R-PIN"), C=P("R-PIN"), D=P("R-PIN"), I=P("R-PIN"), J=P("R-PIN")),
    6: dict(A=P("R-PROV"), B=P("R-PROV"), C=P("R-PROV"), D=P("R-PROV"), I=P("R-PROV"), J=P("R-PROV")),
    7: dict(A=P("R-PROTO"), C=P("R-PROTO"), D=P("R-PROTO"), I=P("R-PROTO")),
    8: dict(A=P("R-ROOT"), B=P("R-ROOT"), C=P("R-ROOT"), D=P("R-ROOT"), I=P("R-ROOT"), J=P("R-ROOT")),
    9: dict(A=P("R-SCHEMA"), C=P("R-SCHEMA"), D=P("R-SCHEMA"), I=P("R-SCHEMA")),
    10: dict(A=P("R-SCHEMA"), B=P("R-SCHEMA"), C=P("R-SCHEMA"), D=P("R-SCHEMA")),
    11: dict(A=P("R-MODE"), C=P("R-MODE"), D=P("R-MODE"), I=P("R-MODE"), J=P("R-MODE")),
    12: dict(B=P("R-MODE")),
    13: dict(B=P("R-COUNT")),
    14: dict(A=(1, "DIFF"), B=(1, "DIFF"), C=(1, "DIFF")),
    15: dict(A=(1, "DIFF"), C=(1, "DIFF"), D=(1, "DIFF")),
    16: dict(A=(1, "DIFF"), C=(1, "DIFF")),
    17: dict(A=P("R-COUNT"), B=P("R-COUNT"), C=P("R-COUNT"), D=P("R-COUNT")),
    18: dict(A=P("R-COUNT"), C=P("R-COUNT"), D=P("R-COUNT")),
    19: dict(A=(1, "WITNESS-OFF"), B=(1, "WITNESS-OFF")),
    20: dict(A=(0, "PASS"), B=(0, "PASS"), C=(0, "PASS"), D=(0, "PASS")),
    21: dict(A=(1, "R-ERR"), C=(1, "R-ERR"), D=(1, "R-ERR"), I=(1, "R-ERR"), J=(1, "R-ERR")),
    22: dict(A=(1, "R-ERR"), C=(1, "R-ERR"), D=(1, "R-ERR"), I=(1, "R-ERR"), J=(1, "R-ERR")),   # 22a rc 1; 22b rc 2 (per variant)
    23: dict(A=P("R-ERR"), C=P("R-ERR"), D=P("R-ERR"), I=P("R-ERR"), J=P("R-ERR")),
    24: dict(A=P("R-ERR"), C=P("R-ERR"), D=P("R-ERR"), I=P("R-ERR"), J=P("R-ERR")),
    25: dict(B=(1, "L3-ID"), C=(1, "L3-ID")),
    26: dict(B=(3, "NONVAC"), C=(3, "NONVAC")),
    27: dict(I=P("R-COUNT"), J=P("RUNMODE")),
    28: dict(D=(1, "DIFF")),
    35: dict(A=P("R-SELF"), B=P("R-SELF"), C=P("R-SELF"), D=P("R-SELF"), I=P("R-SELF"), J=P("R-SELF"), M=P("R-SELF")),
}


# ----------------------------------------------------------------------------------------------------------------- file helpers
def load(path):
    lines = open(path, newline="").read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    com = [l for l in lines if l.startswith("#")]
    rest = [l for l in lines if not l.startswith("#")]
    rows = list(csv.reader(rest))
    return com, rows[0], rows[1:]


def save(path, com, cols, rows):
    with open(path, "w", newline="") as h:
        for c in com:
            h.write(c + "\n")
        w = csv.writer(h, lineterminator="\n")
        w.writerow(cols)
        w.writerows(rows)


def set_header(path, key, val):
    """Replace (val str), delete (val None) the `# key:` header line of a store file or .prov file."""
    out = []
    for ln in open(path).read().split("\n"):
        k = ln.lstrip("# ").partition(":")[0].strip()
        if k == key and (ln.startswith("#") or path.endswith(".prov")):
            if val is not None:
                out.append(("# " if ln.startswith("#") else "") + "%s: %s" % (key, val))
            continue
        out.append(ln)
    open(path, "w").write("\n".join(out))


def rows_edit(path, fn):
    com, cols, rows = load(path)
    ix = {c: i for i, c in enumerate(cols)}
    new = fn(cols, ix, rows)
    save(path, com, cols, rows if new is None else new)


def col_edit(path, fn):
    com, cols, rows = load(path)
    cols2, rows2 = fn(cols, rows)
    save(path, com, cols2, rows2)


# ----------------------------------------------------------------------------------------------------------------- work context
class Cx:
    """One work copy and the way one instrument invocation sees it."""

    def __init__(self, w, inst):
        self.w, self.inst = w, inst
        self.tree = os.path.join(w, inst["tree"]) if inst.get("tree") else None
        self.corpus, self.arms = inst.get("corpus"), inst["arms"]
        self.sdir = os.path.join(w, "store", "sensq")

    def files(self, arm, name, tree=None):
        base = os.path.join(tree or self.tree, self.corpus, arm)
        out = []
        for dp, _, fn in sorted(os.walk(base)):
            if name in fn:
                out.append(os.path.join(dp, name))
        return out

    def results(self, arm):
        return self.files(arm, "results.csv")

    def counters(self, arm):
        return self.files(arm, "counters-hven-sqp.csv")

    def corun_results(self, arm):
        return [p for p in self.results(arm) if "run.mode: co-run" in open(p).read()]

    def sens(self, arm, ext=".csv"):
        return os.path.join(self.sdir, arm + ext)

    def each_file(self, arm):
        """Every store file whose header carries pin/provenance for the arm."""
        if self.inst["kind"] == "sensq":
            return [self.sens(arm, ".prov")]
        return self.results(arm) + self.counters(arm)

    def cell_leaf(self, arm, cell_filter=None):
        return os.path.dirname(self.results(arm)[0])


def pick_row(cx, arm, reached=True, which=0):
    """(results path, row index) of a reached cell (has a counters row) of an arm."""
    n = 0
    for p in cx.results(arm):
        com, cols, rows = load(p)
        ix = {c: i for i, c in enumerate(cols)}
        for k, r in enumerate(rows):
            if (r[ix["outcome"]] != "dnf_wall") == reached:
                if n == which:
                    return p, k
                n += 1
    raise RuntimeError("no row")


# ----------------------------------------------------------------------------------------------------------------- mutations
def m_pin_ff(cx, arm):
    for p in cx.each_file(arm):
        set_header(p, "hven.pin.sha", FF)


def m_lane(cx, arm):
    for p in cx.each_file(arm):
        if p.endswith(".prov"):
            set_header(p, "grid.binary.sha256", "0" * 64)
        else:
            set_header(p, "lane.binary.sha256", "hven-sqp=" + "0" * 64)


def m_stray_dir(name, src):
    def f(cx, arm):
        if cx.inst["kind"] == "sensq":
            for ext in (".csv", ".prov", ".log"):
                shutil.copy(os.path.join(cx.sdir, src + ext), os.path.join(cx.sdir, name + ext))
        else:
            shutil.copytree(os.path.join(cx.tree, cx.corpus, src), os.path.join(cx.tree, cx.corpus, name))
    return f


def m_pin_header_deleted(cx, arm):
    p = cx.each_file(arm)[0]
    set_header(p, "hven.pin.sha", None)


def m_bin_line_deleted(cx, arm):
    p = os.path.join(cx.w, "runner", "BINARIES.txt")
    open(p, "w").write("".join(l for l in open(p) if not l.startswith("declare %s " % arm)))


def m_bin_debug(cx, arm):
    p = os.path.join(cx.w, "runner", "BINARIES.txt")
    out = []
    for l in open(p):
        if l.startswith("declare %s " % arm):
            l = l.replace("CMAKE_BUILD_TYPE=Release compiler", "CMAKE_BUILD_TYPE=Debug compiler")
        out.append(l)
    open(p, "w").write("".join(out))


def bin_edit(cx, arm, old, new):
    p = os.path.join(cx.w, "runner", "BINARIES.txt")
    out = []
    for l in open(p):
        if l.startswith("declare %s " % arm):
            assert old in l, (arm, old)
            l = l.replace(old, new)
        out.append(l)
    open(p, "w").write("".join(out))


def m_bin_x8_blob(cx, arm):
    bin_edit(cx, "X8", "census_build_blob=", "census_build_blob=0")


def m_bin_x8_D(cx, arm):
    bin_edit(cx, "X8", "D:HVEN_LTO=OFF", "D:HVEN_LTO=ON")


def m_bin_b8_sha(cx, arm):
    bin_edit(cx, "B8", "hven_sha=f02e11035", "hven_sha=ff371b35ebbc")


def m_harness(cx, arm):
    set_header(cx.each_file(arm)[0], "harness.sha", "0" * 40)


def m_compiler(cx, arm):
    p = cx.each_file(arm)[0]
    set_header(p, "hven.pin.compiler", "gcc version 14.2.1")


def m_host(cx, arm):
    set_header(cx.each_file(arm)[0], "host.name", "some-other-host")


def m_utc_early(cx, arm):
    set_header(cx.each_file(arm)[0], "generated.utc", "2026-01-01T00:00:00Z")


def m_no_cpu(cx, arm):
    set_header(cx.each_file(arm)[0], "host.cpu", None)


def m_mkl2(cx, arm):
    set_header(cx.corun_results(arm)[0], "mkl.num_threads", "2")


def m_width5(cx, arm):
    set_header(cx.corun_results(arm)[0], "run.corun.width", "5")


def m_siblings(cx, arm):
    sib = sorted(R.siblings(0))
    ents = ["pkg%s/core%s=cpu%d" % (R.sysfs(n, "physical_package_id"), R.sysfs(n, "core_id"), n) for n in sib[:2]]
    set_header(cx.corun_results(arm)[0], "run.corun.core_map", ",".join(ents))


def m_symlink_out(cx, arm):
    p = cx.sens(arm) if cx.inst["kind"] == "sensq" else cx.results(arm)[0]
    out = os.path.join(os.path.dirname(cx.w), os.path.basename(cx.w) + "-outside")
    os.makedirs(out, exist_ok=True)
    dst = os.path.join(out, os.path.basename(p))
    shutil.copy(p, dst)
    os.remove(p)
    os.symlink(dst, p)


def m_drop_counter_col(every):
    def f(cx, arm):
        arms = cx.arms if every else [arm]
        for a in arms:
            for p in cx.counters(a)[:1] if not every else cx.counters(a):
                col_edit(p, lambda cols, rows: ([c for i, c in enumerate(cols) if c != "major_iters"],
                                                 [[v for i, v in enumerate(r) if cols[i] != "major_iters"] for r in rows]))
    return f


def target_csv(cx, arm):
    return cx.sens(arm) if cx.inst["kind"] == "sensq" else cx.counters(arm)[0]


def m_drop_witness(cx, arm):
    col_edit(target_csv(cx, arm), lambda cols, rows: ([c for c in cols if c != "witness.witness_clean_passes"],
                                                      [[v for i, v in enumerate(r) if cols[i] != "witness.witness_clean_passes"] for r in rows]))


def m_rename_witness(cx, arm):
    col_edit(target_csv(cx, arm), lambda cols, rows: ([("witness.witness_exit_data_half_refusal" if c == "witness.witness_exit_data_half_refusals" else c)
                                                       for c in cols], rows))


def m_extra_col(cx, arm):
    col_edit(target_csv(cx, arm), lambda cols, rows: (cols + ["witness.witness_unknown_extra"], [r + ["0"] for r in rows]))


def m_witness_in_b8(cx, arm):
    col_edit(target_csv(cx, arm), lambda cols, rows: (cols + ["witness.witness_reads"], [r + ["0"] for r in rows]))


def m_dump(arm_key, line):
    def f(cx, arm):
        d = os.path.join(os.path.dirname(cx.results(arm)[0]), "options")
        p = os.path.join(d, sorted(os.listdir(d))[0])
        txt = open(p).read()
        if line is None:
            open(p, "w").write(txt.rstrip("\n") + "\nqp.stationarity_witness_reading = false\n")
        else:
            open(p, "w").write(txt.replace("qp.stationarity_witness_reading = %s" % arm_key, line))
    return f


def m_label_no_suffix(cx, arm):
    p = cx.results(arm)[0]
    rows_edit(p, lambda cols, ix, rows: [[v.replace(R.SUF, "") if cols[i] == "options_label" else v for i, v in enumerate(r)] if k == 0 else r
                                         for k, r in enumerate(rows)])


def m_digest(cx, arm):
    p = cx.results(arm)[0]
    rows_edit(p, lambda cols, ix, rows: [[("f" * 64 if cols[i] == "options_digest" else v) for i, v in enumerate(r)] if k == 0 else r
                                         for k, r in enumerate(rows)])


def m_digest_other_sv(cx, arm):
    """11f: row 0 carries the digest the table holds for the SAME (arm, label) under ANOTHER set_version -> the reader refuses it."""
    p = cx.results(arm)[0]
    com, cols, rows = load(p)
    ix = {c: i for i, c in enumerate(cols)}
    foreign = "e" * 64
    rows[0][ix["options_digest"]] = foreign
    save(p, com, cols, rows)
    tp = os.path.join(cx.w, "runner", "OPTIONS-DIGESTS.txt")
    open(tp, "a").write("%s %s some-other-set v9 %s\n" % (arm, rows[0][ix["options_label"]], foreign))


def m_sq_mode(bad):
    def f(cx, arm):
        rows_edit(cx.sens(arm), lambda cols, ix, rows: [[(bad if cols[i] == "grid_witness_mode" else v) for i, v in enumerate(r)] if k == 0 else r
                                                        for k, r in enumerate(rows)])
    return f


def m_sq_pinsha(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: [[("0" * 40 if cols[i] == "grid_hven_pin_sha" else v) for i, v in enumerate(r)] if k == 0 else r
                                                    for k, r in enumerate(rows)])


def m_sq_noprov(cx, arm):
    os.remove(cx.sens(arm, ".prov"))


def m_sq_dup(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: rows + [list(rows[0])])


def m_sq_shortrow(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: [r[:-1] if k == 5 else r for k, r in enumerate(rows)])


def m_sq_nonint(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: [[("3.5" if cols[i] == "factorizations" else v) for i, v in enumerate(r)] if k == 5 else r
                                                    for k, r in enumerate(rows)])


def m_sq_133(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: rows[:-1])


def plus1(cols, ix, rows, col, k=0):
    rows = [list(r) for r in rows]
    rows[k][ix[col]] = str(int(rows[k][ix[col]]) + 1)
    return rows


def m_planted(cx, arm):
    if cx.inst["kind"] == "sensq":
        rows_edit(cx.sens(arm), lambda cols, ix, rows: plus1(cols, ix, rows, "factorizations", 7))
    else:
        rows_edit(cx.counters(arm)[0], lambda cols, ix, rows: plus1(cols, ix, rows, "major_iters", 0))


def m_one_arm_wall(cx, arm):
    p, k = pick_row(cx, arm)
    cid = {}

    def f(cols, ix, rows):
        rows = [list(r) for r in rows]
        r = rows[k]
        cid["id"] = R.norm(r[ix["cell_id"]])
        r[ix["outcome"]], r[ix["status"]], r[ix["iterations"]] = "dnf_wall", "timeout", "0"
        return rows
    rows_edit(p, f)
    cp = os.path.join(os.path.dirname(p), "counters-hven-sqp.csv")
    com, cols, rows = load(cp)
    save(cp, com, cols, [r for r in rows if R.norm(r[0]) != cid["id"]])
    cx.cell = cid["id"]


def m_counters_one_side(cx, arm):
    cp = cx.counters(arm)[0]
    com, cols, rows = load(cp)
    save(cp, com, cols, rows[1:])


def m_missing_arm(cx, arm):
    if cx.inst["kind"] == "sensq":
        for ext in (".csv", ".prov", ".log"):
            os.remove(cx.sens(arm, ext))
    else:
        shutil.rmtree(os.path.join(cx.tree, cx.corpus, arm))


def m_empty_arm(cx, arm):
    if cx.inst["kind"] == "sensq":
        open(cx.sens(arm), "w").close()
    else:
        p = os.path.join(cx.tree, cx.corpus, arm)
        shutil.rmtree(p)
        os.makedirs(p)


def m_cell_missing(cx, arm):
    p, k = pick_row(cx, arm)
    com, cols, rows = load(p)
    cid = R.norm(rows[k][0])
    save(p, com, cols, [r for i, r in enumerate(rows) if i != k])
    cp = os.path.join(os.path.dirname(p), "counters-hven-sqp.csv")
    com, cols, rows = load(cp)
    save(cp, com, cols, [r for r in rows if R.norm(r[0]) != cid])


def m_witness_off(cx, arm):
    if cx.inst["kind"] == "sensq":
        rows_edit(cx.sens(arm), lambda cols, ix, rows: [[("1" if cols[i] == "witness.witness_reads" else v) for i, v in enumerate(r)] if k == 3 else r
                                                        for k, r in enumerate(rows)])
    else:
        rows_edit(cx.counters(arm)[0], lambda cols, ix, rows: [[("1" if cols[i] == "witness.witness_reads" else v) for i, v in enumerate(r)] if k == 0 else r
                                                               for k, r in enumerate(rows)])


def m_exception(cx, arm):
    leaf = os.path.dirname(cx.results(arm)[0])
    open(os.path.join(leaf, "solver_exceptions.csv"), "w").write("cell_id,what\ncutest/SYN01/hven-sqp/default,boom\n")


def to_error(cx, arm, which, void, status="solver_error", outcome="error", all_rows=False):
    ps = cx.results(arm)
    n = 0
    for p in ps:
        def f(cols, ix, rows):
            nonlocal n
            rows = [list(r) for r in rows]
            for k, r in enumerate(rows):
                if all_rows or n + k in which:
                    r[ix["outcome"]], r[ix["status"]] = outcome, status
                    if void:
                        r[ix["iterations"]], r[ix["eval_f"]] = "0", "0"
                    else:
                        r[ix["iterations"]], r[ix["eval_f"]] = "7", "8"
            n += len(rows)
            return rows
        rows_edit(p, f)


def m_err_some_void(cx, arm):
    to_error(cx, arm, {0}, True)


def m_err_all_void(cx, arm):
    to_error(cx, arm, set(), True, all_rows=True)


def m_err_all_solve(cx, arm):
    to_error(cx, arm, set(), False, all_rows=True)


def m_err_null_status(cx, arm):
    to_error(cx, arm, {0}, False, status="null")


def m_err_crashed(cx, arm):
    to_error(cx, arm, {0}, False, status="optimal", outcome="crashed")


def m_l3(kind):
    def f(cx, arm):
        def edit(cols, ix, rows):
            rows = [list(r) for r in rows]
            r = rows[7] if cx.inst["kind"] == "sensq" else rows[0]
            if kind == "part":
                r[ix["witness.witness_reads"]] = str(int(r[ix["witness.witness_reads"]]) + 1)
            elif kind == "ce":
                r[ix["witness.witness_contract_errors"]] = "1"
                r[ix["witness.witness_reads"]] = str(int(r[ix["witness.witness_reads"]]) + 1)
            elif kind == "exit":
                r[ix["witness.witness_exit_data_half_refusals"]] = str(int(r[ix["witness.witness_reads"]]) + 1)
            return rows
        rows_edit(cx.sens(arm) if cx.inst["kind"] == "sensq" else cx.counters(arm)[0], edit)
    return f


def m_control_zero(cx, arm):
    def edit(cols, ix, rows):
        rows = [list(r) for r in rows]
        for r in rows:
            if (r[ix["file"]], r[ix["algebra"]]) == (R.CONTROL_FILES[0], "refactorize"):
                for c in R.WCOLS:
                    r[ix[c]] = "0"
        return rows
    rows_edit(cx.sens(arm), edit)


def m_control_deleted(cx, arm):
    rows_edit(cx.sens(arm), lambda cols, ix, rows: [r for r in rows if (r[ix["file"]], r[ix["algebra"]]) != (R.CONTROL_FILES[2], "border")])


def zero_cols(cx, arm, cols_zero):
    for p in cx.counters(arm):
        def edit(cols, ix, rows):
            rows = [list(r) for r in rows]
            for r in rows:
                for c in cols_zero:
                    r[ix[c]] = "0"
            return rows
        rows_edit(p, edit)


def m_all_reads_zero(cx, arm):
    zero_cols(cx, arm, R.WCOLS)


def m_no_factorizations(cx, arm):
    zero_cols(cx, arm, ["witness.witness_factorizations"])


def m_runmode_co(cx, arm):
    for p in cx.results(arm):
        set_header(p, "run.mode", "co-run")


def m_budget3(cx, arm):
    p = os.path.join(cx.w, "store-l2w", "L2W", arm, "default", "leg", "results.csv")
    rows_edit(p, lambda cols, ix, rows: [[("3" if cols[i] == "budget_iters" else v) for i, v in enumerate(r)] if k == 0 else r for k, r in enumerate(rows)])


# ----------------------------------------------------------------------------------------------------------------- variants
# Variant: (case, tag, mutate fn, arm choice, kinds, expectation override or None)
#   arm choice: a fixed arm name, "first" (baseline), "last" (last arm of the invocation), "nonbase" (first non-baseline arm); the
#   variant is applicable to an invocation iff the chosen arm is among the invocation's arms.  kinds: set of "corpus"/"sensq".
V = []


def v(case, tag, fn, arm, kinds=("corpus", "sensq"), exp=None, only=None, argv=None, need_corun=False):
    V.append(dict(case=case, tag=tag, fn=fn, arm=arm, kinds=set(kinds), exp=exp or {}, only=only, argv=argv, need_corun=need_corun))


C_, S_ = ("corpus",), ("sensq",)
v(1, "1a", m_pin_ff, "B8")
v(2, "2a", m_lane, "last")
v(3, "3a-strayB", m_stray_dir("B", "B8"), "B8")
v(3, "3b-strayRDON", m_stray_dir("RDON", "RD8ON"), "RD8ON")
v(3, "3c-argRDA", lambda cx, arm: None, "last", argv={"last": "RDA"})
v(4, "4a", m_pin_header_deleted, "last")
v(5, "5a-line-deleted", m_bin_line_deleted, "last")
v(5, "5b-debug", m_bin_debug, "last")
v(4, "4b-harness-sha", m_harness, "last", C_)
v(4, "4c-compiler", m_compiler, "last")
v(5, "5c-X8-census-blob-differs", m_bin_x8_blob, "first")
v(5, "5d-X8-D-entries-differ", m_bin_x8_D, "first")
v(5, "5e-B8-not-the-r4-base", m_bin_b8_sha, "B8")
v(6, "6c-host-name", m_host, "last")
v(6, "6a-utc-early", m_utc_early, "last")
v(6, "6b-no-host.cpu", m_no_cpu, "last")
v(7, "7a-mkl2", m_mkl2, "last", C_, need_corun=True)
v(7, "7b-width5", m_width5, "last", C_, need_corun=True)
v(7, "7c-smt-siblings", m_siblings, "last", C_, need_corun=True)
v(8, "8a-symlink", m_symlink_out, "last")
v(9, "9a-one-B8-file", m_drop_counter_col(False), "B8", C_)
v(9, "9b-every-arm", m_drop_counter_col(True), "B8", C_)
v(10, "10a-drop-witness", m_drop_witness, "RD8", exp=None)
v(10, "10a-drop-witness", m_drop_witness, "RD8ON")
v(10, "10b-rename-witness", m_rename_witness, "RD8")
v(10, "10b-rename-witness", m_rename_witness, "RD8ON")
v(10, "10c-extra-column", m_extra_col, "last")
v(10, "10d-witness-in-B8", m_witness_in_b8, "B8")
v(11, "11a-RD8ON-dump-false", m_dump("true", "qp.stationarity_witness_reading = false"), "RD8ON", C_)
v(11, "11b-RD8ON-label-no-suffix", m_label_no_suffix, "RD8ON", C_)
v(11, "11c-RD8-dump-true", m_dump("false", "qp.stationarity_witness_reading = true"), "RD8", C_)
v(11, "11d-B8-dump-has-key", m_dump(None, None), "B8", C_)
v(11, "11e-digest-unknown", m_digest, "last", C_)
v(11, "11f-digest-of-another-set-version", m_digest_other_sv, "last", C_)
v(12, "12a-mode-wrong", m_sq_mode("0"), "RD8ON", S_)
v(12, "12a-mode-wrong", m_sq_mode("1"), "RD8", S_)
v(12, "12a-mode-wrong", m_sq_mode("0"), "X8", S_)
v(12, "12b-pin-sha", m_sq_pinsha, "last", S_)
v(12, "12c-no-prov", m_sq_noprov, "last", S_)
v(13, "13a-dup-row", m_sq_dup, "last", S_)
v(13, "13b-short-row", m_sq_shortrow, "last", S_)
v(13, "13c-nonint-counter", m_sq_nonint, "last", S_)
v(13, "13d-133-rows", m_sq_133, "last", S_)
v(14, "14a-planted", m_planted, "nonbase")
v(15, "15a-one-arm-wall", m_one_arm_wall, "nonbase", C_)
v(16, "16a-counters-one-side", m_counters_one_side, "nonbase", C_)
v(17, "17a-missing-arm", m_missing_arm, "last")
v(17, "17b-empty-arm", m_empty_arm, "last")
v(18, "18a-cell-missing", m_cell_missing, "last", C_)
v(19, "19a-witness-nonzero", m_witness_off, "RD8")
v(21, "21a-exception", m_exception, "last", C_)
v(22, "22a-some-void", m_err_some_void, "last", C_, exp={x: (1, "R-ERR") for x in "ACDIJ"})
v(22, "22b-all-void", m_err_all_void, "last", C_, exp={x: (2, "R-ERR") for x in "ACDIJ"})
v(23, "23a-all-error-with-solve", m_err_all_solve, "last", C_)
v(24, "24a-null-status", m_err_null_status, "last", C_)
v(24, "24b-crashed", m_err_crashed, "last", C_)
v(25, "25a-partition", m_l3("part"), "RD8ON", only={"B", "C"})
v(25, "25b-contract-error", m_l3("ce"), "RD8ON", only={"B", "C"})
v(25, "25c-exit-bound", m_l3("exit"), "RD8ON", only={"B", "C"})
v(26, "26a-control-zero", m_control_zero, "RD8ON", S_, exp={"B": (3, "NONVAC")})
v(26, "26b-control-deleted", m_control_deleted, "RD8ON", S_, exp={"B": (2, "R-COUNT")})
v(26, "26c-all-reads-zero", m_all_reads_zero, "RD8ON", C_, exp={"C": (3, "NONVAC")})
v(27, "27a-L3-store-missing", m_missing_arm, "RD8ON", C_, exp={"I": (2, "R-COUNT")}, only={"I"})
v(27, "27b-L3-store-short", m_cell_missing, "RD8ON", C_, exp={"I": (2, "R-COUNT")}, only={"I"})
v(27, "27c-no-factorizations", m_no_factorizations, "RD8ON", C_, exp={"I": (3, "NONVAC")}, only={"I"})
v(27, "27d-runmode-corun", m_runmode_co, "RD8ON", C_, exp={"J": (2, "RUNMODE")}, only={"J"})
v(28, "28a-one-arm-wall", m_one_arm_wall, "nonbase", C_, exp={"D": (1, "DIFF")}, only={"D"})
v(28, "28b-missing-arm", m_missing_arm, "last", C_, exp={"D": (2, "R-COUNT")}, only={"D"})
v(28, "28c-budget3", m_budget3, "X8", C_, exp={"D": (2, "BUDGET")}, only={"D"})

# ----------------------------------------------------------------------------------------------------------------- invocations
INV = []


def inv(name, instr, leg, arms, kind, tree=None, corpus=None, base="NLP-46:46", base_set="syn"):
    INV.append(dict(name=name, instr=instr, leg=leg, arms=arms, kind=kind, tree=tree, corpus=corpus, base_set=base_set))


inv("A.L1", "A", "L1", ["B8", "X8"], "corpus", "store", "NLP-46")
inv("A.L2", "A", "L2", ["B8", "RD8"], "corpus", "store", "NLP-46")
inv("A.L2W", "A", "L2W", ["B8", "X8", "RD8"], "corpus", "store-l2w", "L2W")
inv("B.L1", "B", "L1", ["B8", "X8"], "sensq")
inv("B.L2", "B", "L2", ["B8", "RD8"], "sensq")
inv("B.L3", "B", "L3", ["B8", "RD8ON"], "sensq")
inv("C.L3", "C", "L3", ["B8", "RD8ON"], "corpus", "store", "NLP-46")
inv("D.L2W", "D", "L2W", ["B8", "X8", "RD8"], "corpus", "store", "NLP-46")
inv("I.L5", "I", "L5", ["B8", "RD8ON"], "corpus", "store", "NLP-46")
inv("J.L5", "J", "L5", ["RD8", "RD8ON"], "corpus", "store-l5", "NLP-46")


def argv_of(cx, bench, scratch, instr_file, argvsub):
    i = cx.inst
    w = cx.w
    arms = list(i["arms"])
    for k, newname in (argvsub or {}).items():
        arms[-1 if k == "last" else 0] = newname
    common = ["--leg", i["leg"], "--instruments", instr_file, "--runner-dir", os.path.join(w, "runner"), "--out-dir", os.path.join(w, "out")]
    X = os.path.join(w, "xhash")
    k = i["instr"]
    base, rest = arms[0], arms[1:]
    if k == "A":
        corp = "L2W:2" if i["corpus"] == "L2W" else "NLP-46:46"
        return ["--store", cx.tree, "--bench", bench, "--xhash-dir", X, "--baseline", base, "--corpora", corp] + common + rest
    if k == "B":
        return ["--store", os.path.join(w, "store"), "--baseline", base] + (["--witness"] if "RD8ON" in i["arms"] else []) + common + rest
    if k == "C":
        return ["--store", cx.tree, "--bench", bench, "--xhash-dir", X, "--corpora", "NLP-46:46"] + common + arms
    if k == "D":
        extra = ["--l2w-store", os.path.join(w, "store-l2w")] if os.path.isdir(os.path.join(w, "store-l2w")) else []
        return ["--store", cx.tree, "--corpora", "NLP-46:46"] + extra + common
    if k == "I":
        return ["--store", cx.tree, "--corpora", "NLP-46:46"] + common + arms
    if k == "J":
        return ["--store", cx.tree, "--cells", os.path.join(w, "L5-cells.txt")] + common + arms
    raise RuntimeError(k)


def run_instr(cx, bench, scratch, instr_file, argvsub=None):
    k = cx.inst["instr"]
    script = os.path.join(LEGS, NAMES[k])
    p = subprocess.run([sys.executable, script] + argv_of(cx, bench, scratch, instr_file, argvsub), capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def lead_tokens(out):
    toks = []
    for ln in out.splitlines():
        t = ln.split(" ", 1)[0]
        if t in TOKENS and t not in toks:
            toks.append(t)
    return toks


# ----------------------------------------------------------------------------------------------------------------- driver
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scratch", required=True)
    ap.add_argument("--bench", required=True)
    ap.add_argument("--out", default=LEGS)
    a = ap.parse_args()
    scratch = os.path.abspath(a.scratch)
    root = subprocess.run(["git", "-C", LEGS, "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
    git = lambda *x: subprocess.run(["git", "-C", root] + list(x), capture_output=True, text=True).stdout.strip()
    head = git("rev-parse", "HEAD")
    # the evidence is of the COMMITTED blob
    for p in [os.path.join(LEGS, f) for f in PATHS.values()]:
        rel = os.path.relpath(p, root)
        if git("hash-object", p) != git("rev-parse", "HEAD:" + rel):
            sys.exit("working-tree blob of %s differs from HEAD: commit the instrument before rehearsing it" % rel)
    blobs = {k: git("hash-object", os.path.join(LEGS, f)) for k, f in PATHS.items()}
    shutil.rmtree(scratch, ignore_errors=True)
    os.makedirs(scratch)
    ct = int(git("show", "-s", "--format=%ct", "HEAD"))
    while datetime.datetime.now(datetime.timezone.utc).timestamp() < ct + 2:   # R-PROV is strict: rows must postdate the commit
        time.sleep(0.5)
    utc = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    sets = {}
    for name, nowall in (("syn", False), ("syn0", True)):
        g = os.path.join(scratch, name)
        subprocess.run([sys.executable, os.path.join(HERE, "gen_synth_r3.py"), "--out", g, "--utc", utc] + (["--no-wall"] if nowall else []),
                       check=True, capture_output=True)
        sets[name] = g
    ev_rel = lambda leg: "%s/legs-r3/rehearsal-%s.txt" % (D, leg)

    def write_instruments(path, alter=None, drop=None):
        lines = []
        for leg, ins in LEG_INSTR.items():
            for k in ins + ["core"]:
                blob = blobs[k]
                if alter == (leg, k):
                    blob = blob[:-1] + ("0" if blob[-1] != "0" else "1")
                if drop == (leg, k):
                    continue
                lines.append("%s %s/legs-r3/%s %s %s %s" % (leg, D, PATHS[k], blob, ev_rel(leg), head))
        open(path, "w").write("\n".join(lines) + "\n")
    base_instr = os.path.join(scratch, "INSTRUMENTS.rehearsal.txt")
    write_instruments(base_instr)
    # setup (not a case): the L5 cell list J reads, derived by l5_cells_r3.py on the pristine set
    pw = os.path.join(scratch, "pristine-l5")
    shutil.copytree(sets["syn"], pw, symlinks=True)
    rc, out = run_instr(Cx(pw, dict(tree="store", corpus="NLP-46", arms=["B8", "RD8ON"], kind="corpus", instr="I", leg="L5")), a.bench, scratch, base_instr)
    if rc != 0:
        sys.exit("setup: l5_cells_r3 on the pristine set failed rc=%d\n%s" % (rc, out))
    for s_ in sets.values():
        shutil.copy(os.path.join(pw, "out", "L5-cells.txt"), os.path.join(s_, "L5-cells.txt"))
    shutil.rmtree(pw)

    results = {leg: [] for leg in LEG_INSTR}
    covered, st = {}, dict(fail=0, wid=0)

    def fresh(setname):
        st["wid"] += 1
        w = os.path.join(scratch, "w%04d" % st["wid"])
        shutil.copytree(sets[setname], w, symlinks=True)
        return w

    def record(leg, case, name, tag, exp, rc, out, extra="", extra_ok=True):
        toks = lead_tokens(out)
        want_rc, want_tok = exp
        if want_tok == "PASS":
            ok = rc == want_rc and not toks
            obs_tok = "PASS" if (rc == 0 and not toks) else (toks[0] if toks else "-")
        else:
            ok = rc == want_rc and want_tok in toks
            obs_tok = want_tok if want_tok in toks else (toks[0] if toks else "-")
        ok = ok and extra_ok
        st["fail"] += (not ok)
        results[leg].append("CASE %s %s %s expected=%d/%s observed=%d/%s tokens=%s%s verdict=%s" % (
            case, name, tag, want_rc, want_tok, rc, obs_tok, ",".join(toks) or "-", (" " + extra) if extra else "", "PASS" if ok else "FAIL"))
        return ok

    def na(leg, case, name, tag, why):
        results[leg].append("NA %s %s %s %s" % (case, name, tag, why))

    for iv in INV:
        k, leg, name = iv["instr"], iv["leg"], iv["name"]
        # case 20, the positive control (pristine; D on the set with no NOT-REACHED cell: n = 0 recorded)
        w = fresh("syn0" if k == "D" else "syn")
        cx = Cx(w, iv)
        rc, out = run_instr(cx, a.bench, scratch, base_instr)
        if k in MATRIX[20]:
            ok = record(leg, 20, name, "20a-pristine" + ("-n0" if k == "D" else ""), (0, "PASS"), rc, out)
            covered[(k, 20)] = covered.get((k, 20), 0) + ok
            if k == "D":
                txt = open(os.path.join(w, "out", "L2W-cells.txt")).read()
                good = "n=0" in txt and "no NOT-REACHED cells" in txt
                results[leg].append("CASE 20 %s 20b-n0-recorded expected=n=0 observed=%s verdict=%s" % (name, "n=0" if good else "missing", "PASS" if good else "FAIL"))
                st["fail"] += (not good)
        else:
            record(leg, 0, name, "0-pristine-control", (0, "PASS"), rc, out)
        shutil.rmtree(w)
        for var in V:
            c = var["case"]
            if k not in MATRIX.get(c, {}) or (var["only"] and k not in var["only"]) or iv["kind"] not in var["kinds"]:
                continue
            arms = iv["arms"]
            arm = {"first": arms[0], "last": arms[-1], "nonbase": arms[1] if len(arms) > 1 else None}.get(var["arm"], var["arm"])
            if arm is None or arm not in arms:
                na(leg, c, name, var["tag"], "variant mutates %s, which this invocation does not read" % var["arm"])
                continue
            if var["argv"] and k == "D":
                na(leg, c, name, var["tag"], "this instrument takes no arm argument")
                continue
            exp = var["exp"].get(k) or MATRIX[c][k]
            w = fresh("syn")
            cx = Cx(w, iv)
            if var["need_corun"] and not cx.corun_results(arm):
                na(leg, c, name, var["tag"], "no co-run file for " + arm)
                shutil.rmtree(w)
                continue
            var["fn"](cx, arm)
            rc, out = run_instr(cx, a.bench, scratch, base_instr, var["argv"])
            extra, extra_ok = "", True
            if c in (15, 28) and var["tag"].endswith("one-arm-wall"):
                if k == "D":
                    p = os.path.join(w, "out", "L2W-cells.txt")
                    listed = os.path.exists(p) and cx.cell in open(p).read()
                    extra, extra_ok = "cell-listed-in-L2W=%s" % listed, not listed
                else:
                    named = cx.cell in out
                    extra, extra_ok = "cell-named=%s" % named, named
            ok = record(leg, c, name, var["tag"], exp, rc, out, extra, extra_ok)
            covered[(k, c)] = covered.get((k, c), 0) + ok
            shutil.rmtree(w)
        # case 35 (R-SELF): the instrument's own line, then the core module's line, then a missing INSTRUMENTS file
        for what, alter in (("own", (leg, k)), ("core", (leg, "core"))):
            ifile = os.path.join(scratch, "INSTR-%s-%s.txt" % (name, what))
            write_instruments(ifile, alter=alter)
            w = fresh("syn")
            ok = record(leg, 35, name, "35-%s-blob-altered" % what, MATRIX[35][k], *run_instr(Cx(w, iv), a.bench, scratch, ifile))
            covered[(k, 35)] = covered.get((k, 35), 0) + ok
            shutil.rmtree(w)
        w = fresh("syn")
        record(leg, 35, name, "35x-instruments-missing", (2, "R-SELF"), *run_instr(Cx(w, iv), a.bench, scratch, os.path.join(scratch, "absent.txt")))
        shutil.rmtree(w)

    # ---- preflight_leg.sh (M)
    M = os.path.join(LEGS, "preflight_leg.sh")

    def pf(leg, instr_file):
        p = subprocess.run(["bash", M, leg, instr_file], capture_output=True, text=True)
        return p.returncode, p.stdout + p.stderr
    for leg, ins in LEG_INSTR.items():
        first = [x for x in ins if x != "M"][0]
        for tag, kw, exp, why in (("35a-own-blob-altered", dict(alter=(leg, "M")), (2, "R-SELF"), "R-SELF"),
                                  ("35b-instrument-line-missing", dict(drop=(leg, first)), (1, "INSTR-MISSING"), ""),
                                  ("35c-other-blob-altered", dict(alter=(leg, first)), (1, "INSTR-BLOB"), "")):
            f = os.path.join(scratch, "pf-%s-%s.txt" % (tag, leg))
            write_instruments(f, **kw)
            ok = record(leg, 35, "M.preflight", tag, exp, *pf(leg, f))
            covered[("M", 35)] = covered.get(("M", 35), 0) + (ok and tag.startswith("35a"))
        record(leg, 35, "M.preflight", "35d-unknown-leg", (2, "R-SELF"), *pf("L99", base_instr))
        record(leg, 35, "M.preflight", "35e-instruments-missing", (2, "R-SELF"), *pf(leg, os.path.join(scratch, "absent.txt")))

    # ---- case 11 (reading 17): the expected options digest is keyed by (arm, label, set_version) -- make_columns_r3.py
    def mk_cols(tag, edit):
        w = os.path.join(scratch, "mk-" + tag)
        shutil.copytree(os.path.join(sets["syn"], "store"), w, symlinks=True)
        edit(w)
        outd = os.path.join(scratch, "mk-out-" + tag)
        p = subprocess.run([sys.executable, os.path.join(LEGS, "make_columns_r3.py"), "--health", w, "--out", outd], capture_output=True, text=True)
        return p.returncode, p.stdout + p.stderr, outd

    def twin_leaf(w, new_sv, new_digest, same_key_second_digest=False):
        d0 = os.path.join(w, "NLP-46", "B8")
        src = None
        for dp, _, fn in os.walk(d0):
            if "results.csv" in fn:
                src = dp
                break
        twin = src + "-twin"
        shutil.copytree(src, twin)
        com, cols, rows = load(os.path.join(twin, "results.csv"))
        ix = {c: i for i, c in enumerate(cols)}
        for r in rows:
            r[ix["set_version"]] = new_sv
            r[ix["options_digest"]] = new_digest
        save(os.path.join(twin, "results.csv"), com, cols, rows)
    rc, out, outd = mk_cols("two-sv", lambda w: twin_leaf(w, "synthetic v1", "d" * 64))
    lines = [l.split() for l in open(os.path.join(outd, "OPTIONS-DIGESTS.txt"))] if rc == 0 else []
    two = {tuple(l[:2]) for l in lines if l[0] == "B8"}
    ok2 = rc == 0 and any(l[:4] == ["B8", "default", "synthetic", "v0"] for l in lines) and any(l[:4] == ["B8", "default", "synthetic", "v1"] for l in lines)
    results["L1"].append("CASE 11 M.make_columns 11g-same-label-two-set-versions-two-digests-passes expected=0/PASS observed=%d/%s tokens=- verdict=%s" % (
        rc, "PASS" if ok2 else "-", "PASS" if ok2 else "FAIL"))
    st["fail"] += (not ok2)
    rc, out, _ = mk_cols("one-sv", lambda w: twin_leaf(w, "synthetic v0", "d" * 64))
    record("L1", 11, "M.make_columns", "11h-one-set-version-two-digests-refused", (2, "R-SCHEMA"), rc, out)

    def evidence(leg, final):
        hdr = ["# rehearsal evidence %s -- DECLARATION-QPCS-legs-r3 r3-8 (r4: base B' = f02e11035), corpus-side instruments" % leg,
               "# provenance: python %s, git %s, host %s, utc %s, instrument commit %s" % (
                   sys.version.split()[0], git("--version").split()[-1], G.HOST, utc, head)]
        hdr += ["# instrument: %s/legs-r3/%s blob=%s" % (D, PATHS[k], blobs[k]) for k in LEG_INSTR[leg] + ["core"]]
        hdr.append("# inputs: SYNTHETIC health set (legs-r3/rehearsal/gen_synth_r3.py + synth_seed.json), regenerated fresh; health-check rows only, never leg rows")
        body = results[leg]
        tail = []
        if final:
            n = sum(1 for l in body if l.startswith("CASE"))
            nf = sum(1 for l in body if l.startswith("CASE") and l.endswith("verdict=FAIL"))
            tail = ["SUMMARY %s cases=%d fail=%d na=%d" % (leg, n, nf, sum(1 for l in body if l.startswith("NA")))]
        open(os.path.join(a.out, "rehearsal-%s.txt" % leg), "w").write("\n".join(hdr + body + tail) + "\n")
    for leg in LEG_INSTR:
        evidence(leg, False)
    tmp = os.path.join(HERE, ".tmp-evidence")
    os.makedirs(tmp, exist_ok=True)
    try:
        for leg in LEG_INSTR:
            rc, out = pf(leg, base_instr)
            good = rc == 0 and out.count("\nOK ") >= 3 and "RESULT preflight_leg %s rc=0" % leg in out
            results[leg].append("CASE 35 M.preflight 35p-positive-control expected=0/OK observed=%d/%s tokens=%s verdict=%s" % (
                rc, "OK" if good else "-", ",".join(lead_tokens(out)) or "-", "PASS" if good else "FAIL"))
            st["fail"] += (not good)
            bad = os.path.join(tmp, "bad.txt")
            open(bad, "w").write(open(os.path.join(a.out, "rehearsal-%s.txt" % leg)).read() + "CASE 99 x y expected=0/PASS observed=1/- verdict=FAIL\n")
            for tag, target in (("35f-evidence-holds-FAIL", bad), ("35g-evidence-missing", os.path.join(tmp, "absent.txt"))):
                lines = [l.replace(ev_rel(leg), os.path.relpath(target, root)) if l.split()[0] == leg and "preflight_leg" in l else l
                         for l in open(base_instr).read().splitlines()]
                f = os.path.join(scratch, "pf-%s-%s.txt" % (tag, leg))
                open(f, "w").write("\n".join(lines) + "\n")
                record(leg, 35, "M.preflight", tag, (1, "EVIDENCE"), *pf(leg, f))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    uncovered = [(c, k) for c, row in MATRIX.items() for k in row if k != "M" and not covered.get((k, c), 0)]
    uncovered += [(35, "M")] if not covered.get(("M", 35), 0) else []
    for leg in LEG_INSTR:
        evidence(leg, True)
    ncase = sum(1 for L in results.values() for l in L if l.startswith("CASE"))
    print("SUMMARY cases=%d fail=%d uncovered-matrix-cells=%s" % (ncase, st["fail"], uncovered or "none"))
    return 0 if st["fail"] == 0 and not uncovered else 1


if __name__ == "__main__":
    sys.exit(main())
