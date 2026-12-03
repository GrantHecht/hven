#!/usr/bin/env python3
# Rehearsal of I-19 legs/g1b_read.py (and, through it, the I-3 core legs/qpdcore.py) against DECLARATION-QPD D-13, column M of
# the applicability matrix: cases 1, 3, 4, 5, 7, 8, 9, 11-16, 29, 33-39, 44-46 (2, 6, 10, 17 are `ni` for M), plus the rc-1 bar
# cases (a constant that does not stand; R1b below 0.5%) and an rc-3 non-vacuity case, so every rc class is shown.
# Inputs: the committed generator gen_synth.py (synthetic G1-B run sets from the committed health rows) and the mutations
# below.  EVERY mutation proves it changed what it claims (`need`), so no case can pass because its fault applied to nothing.
# Mirror cases (14, 29, 39 b/c/f/g, 44 a/b/d) copy the round's instrument files into a scratch mirror and mutate there.
#   cases_i19.py --stage2 SHA --work DIR [--only ID,...]     (HVB_DATA set; run with the pinned interpreter)
import argparse, hashlib, json, os, re, shutil, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
LEGS = os.path.dirname(os.path.dirname(HERE))
ROUND = os.path.dirname(LEGS)
sys.path.insert(0, HERE)
import gen_synth as gs  # noqa: E402

PY = sys.executable
INST = os.path.join(LEGS, "g1b_read.py")
STALE = "99712ec324716e6d08ee0545a43d595ca15eec3f"
QB = "f02e11035d117c17a76fcf4528cff4e2acaa4e6a"
T = "MISTAKE__default__H0"          # the task most mutations touch (a member of both g1b and g1bR)


class Vacuous(Exception):
    pass


def need(cond, what):
    if not cond:
        raise Vacuous(what)
    print(f"    PRECONDITION ok: {what}")


def sha(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def edit(path, fn):
    before = open(path).read()
    after = fn(before)
    need(after != before, f"{os.path.relpath(path)} changed")
    open(path, "w").write(after)


def setkey(text, key, val):
    lines = text.splitlines()
    hit = [i for i, l in enumerate(lines) if l.split("=", 1)[0] == key]
    need(len(hit) == 1, f"key {key} present once")
    lines[hit[0]] = f"{key}={val}"
    return "\n".join(lines) + "\n"


def delkey(text, key):
    need(any(l.split("=", 1)[0] == key for l in text.splitlines()), f"key {key} present")
    return "\n".join(l for l in text.splitlines() if l.split("=", 1)[0] != key) + "\n"


def addkey(text, kv):
    need(kv.split("=", 1)[0] not in {l.split("=", 1)[0] for l in text.splitlines()}, f"key {kv.split('=')[0]} absent before")
    return text.replace("CELL_END\n", kv + "\nCELL_END\n")


def prov_set(sub, key, val):
    edit(os.path.join(sub, "RUN.prov"), lambda t: setkey(t, key, val))


def prov_del(sub, key):
    edit(os.path.join(sub, "RUN.prov"), lambda t: delkey(t, key))


def wall(sub, task):
    """Turn the co-run cell into a zero-work wall: echo lines only, and runcells2's timeout record."""
    rf = os.path.join(sub, task + ".row")
    need("CELL_END" in open(rf).read(), f"{task} reached a status before")
    tl = [l.rstrip("\n").split("\t") for l in open(os.path.join(sub, "tasks.tsv")) if l.startswith(task + "\t")][0]
    open(rf, "w").write(f"CELL_BEGIN\nproblem={tl[1]}\nproblem_set=cutest\noptions_label={tl[2]}\n")
    edit(os.path.join(sub, "runcells2.log"), lambda t: re.sub(rf"done {re.escape(task)} rc=0", f"done {task} rc=124", t))
    d = os.path.join(sub, task + ".diag")
    if os.path.exists(d):
        open(d, "w").write("B partial\n")       # a walled cell's partial diag (ruling 6: excluded from band.py's input)


def retask(sub, fn):
    tf = os.path.join(sub, "tasks.tsv")
    edit(tf, fn)
    prov_set(sub, "tasks_sha256", sha(tf))


def mirror(work):
    m = os.path.join(work, "mirror")
    for rel in ("INSTRUMENTS.txt", "tools", "legs/qpdcore.py", "legs/g1b_read.py", "legs/holdout_check.py", "legs/COLUMNS-QB-row.txt",
                "legs/TOPOLOGY.txt", "legs/interp", "legs/lbuild/BINARIES-extra.txt", "legs/diag", "legs/g1b"):
        src, dst = os.path.join(ROUND, rel), os.path.join(m, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        (shutil.copytree if os.path.isdir(src) else shutil.copy2)(src, dst)
    return m


def extra_edit(m, kind, fn):
    p = os.path.join(m, "legs", "lbuild", "BINARIES-extra.txt")
    lines = open(p).read().splitlines()
    idx = [i for i, l in enumerate(lines) if l.startswith(kind + "\t")]
    need(len(idx) == 1, f"one {kind} line in the mirror's BINARIES-extra.txt")
    new = fn(lines[idx[0]])
    need(new != lines[idx[0]], f"the {kind} line changed")
    if new is None:
        del lines[idx[0]]
    else:
        lines[idx[0]] = new
    open(p, "w").write("\n".join(lines) + "\n")


def field_sub(line, key, fn):
    parts = line.split("\t")
    hit = [i for i, p in enumerate(parts) if p.startswith(key + "=")]
    need(len(hit) == 1, f"field {key} present once")
    parts[hit[0]] = key + "=" + fn(parts[hit[0]].split("=", 1)[1])
    return "\t".join(parts)


def diag_block_fault(kind):
    b = gs.diag_block()
    if kind == "kappa":          # runner-up kappa values inside the provisional window: mass at 3.16e-4 > 1.5 x the grid minimum
        extra = "".join(f"B 1 0 0 0.5 1 0 1 1 1 0 0 0:0:0:1 1:1:{v!r}:0.5\n" for v in [2e-4, 3e-4, 5e-4, 7e-4])
        return b + extra
    if kind == "r1b":            # no window-edge near-tie: the primary share falls to 0
        return b.replace(" 1 1 0.999999999999 -1 -1", " 1 1 0.5 -1 -1")
    if kind == "empty":
        return ""
    raise ValueError(kind)


# ------------------------------------------------------------------------------------------------ the cases
# (id, expected rc, expected token or None, required regex, mutation(root, rr, box, work) -> extra argv or mirror dir)
def C(cid, rc, tok, rx, mut, note="", alt=None):
    return dict(id=cid, rc=rc, tok=tok, rx=rx, mut=mut, note=note, alt=alt)


D, R, S1, SO1 = "PDIV-DIAG", "PROD-R", "PDIV-DIAG-SEED-1", "PDIV-SEEDONLY-1"


def p(root, prof):
    return os.path.join(root, prof)


def row(root, prof, task=T):
    return os.path.join(root, prof, task + ".row")


def m_noop(root, rr, box, work):
    return None


def m_stale(root, rr, box, work):
    for f in sorted(os.listdir(p(root, R))):
        if f.endswith(".row"):
            edit(os.path.join(p(root, R), f), lambda t: setkey(t, "hven_pin_sha", STALE))


def m_pair_measure(a, b, key="objective"):
    def m(root, rr, box, work):
        edit(row(root, D), lambda t: setkey(t, key, a))
        edit(row(root, R), lambda t: setkey(t, key, b))
    return m


def m_rerun(state, both=False):
    def m(root, rr, box, work):
        wall(p(root, R), T)
        gs.make_rerun(rr, box, p(root, R), T, state, 1)
    return m


def m_mirror(fn):
    def m(root, rr, box, work):
        mm = mirror(work)
        fn(mm, root)
        return mm
    return m


def m_diagfile(kind):
    def m(root, rr, box, work):
        n = 0
        for f in sorted(os.listdir(p(root, D))):
            if f.endswith("__H0.diag"):
                edit(os.path.join(p(root, D), f), lambda t: diag_block_fault(kind)); n += 1
        need(n == 26, "26 H0 diag files rewritten")
    return m


CASES = [
    C("16", 0, None, r"^VERDICT constants standing 5/5 .*; R1b IN$", m_noop, "positive control: the clean synthetic set"),
    C("44e", 0, None, r"^CONTROL excluded diag_columns key differs \(allowed, D-2\.4\.1\): side\.backend_solves_detector$", m_noop,
      "a pdiv6 row differing in the detector keys only: the control passes"),
    C("1", 2, "R-PIN", r"a stale pin", m_stale, "QB (g1bR) rows stamped 99712ec32"),
    C("3", 2, "R-NAMES", r"binary id 'R' is not a D-2\.2 arm", lambda r, rr, b, w: prov_set(p(r, R), "binary_id", "R")),
    C("4a", 2, "R-SCHEMA", r"missing \['side\.factorizations'\]", lambda r, rr, b, w: edit(row(r, D), lambda t: delkey(t, "side.factorizations"))),
    C("4c", 2, "R-SCHEMA", r"extra \['qpd\.drop_band_repicks'\]", lambda r, rr, b, w: edit(row(r, R), lambda t: addkey(t, "qpd.drop_band_repicks=0"))),
    C("4d", 2, "R-SCHEMA", r"missing \['status'\]", lambda r, rr, b, w: edit(row(r, R), lambda t: delkey(t, "status"))),
    C("5", 2, "R-SCHEMA", r"extra \['side\.unknown_key'\]", lambda r, rr, b, w: edit(row(r, R), lambda t: addkey(t, "side.unknown_key=1"))),
    C("7c", 2, "R-ERR", r"100% of rows are error rows", lambda r, rr, b, w: [edit(os.path.join(dp, f), lambda t: setkey(t, "threw", "1"))
                                                                           for dp in [p(r, x) for x in os.listdir(r)] for f in sorted(os.listdir(dp)) if f.endswith(".row")]),
    C("8", 1, "R-ERR", r"THREW " + T, lambda r, rr, b, w: edit(row(r, R), lambda t: setkey(t, "threw", "1"))),
    C("9", 1, "R-WALL", r"^R-WALL DIFF one-arm wall\(s\) with no re-run record -> D-8 \(I-21\): " + T, lambda r, rr, b, w: wall(p(r, R), T)),
    C("11a", 2, "COUNT", r"\.row set != task set \(missing \['" + T, lambda r, rr, b, w: [need(os.path.exists(row(r, R)), "row exists"), os.unlink(row(r, R))]),
    C("11b", 2, "COUNT", r"a task listed twice in tasks\.tsv", lambda r, rr, b, w: retask(p(r, R), lambda t: t + [l for l in t.splitlines(True) if l.startswith(T)][0])),
    C("12", 2, "R-PROV", r"is not later than the leg's stage-2 commit", lambda r, rr, b, w: prov_set(p(r, R), "utc", "2026-11-01T00:00:00Z")),
    C("13", 2, "R-ROOT", r"outside the root", lambda r, rr, b, w: [shutil.copy2(row(r, R), os.path.join(w, "outside.row")), os.unlink(row(r, R)),
                                                                   os.symlink(os.path.join(w, "outside.row"), row(r, R)), need(os.path.islink(row(r, R)), "row is a symlink out of the root")]),
    C("14i", 2, "R-SELF", r"legs/g1b_read\.py blob [0-9a-f]{40} != INSTRUMENTS\.txt", m_mirror(lambda m, r: open(os.path.join(m, "legs/g1b_read.py"), "a").write("# case 14\n"))),
    C("14ii", 2, "R-SELF", r"INSTRUMENTS\.txt has 0 blob lines for legs/g1b_read\.py", m_mirror(lambda m, r: edit(os.path.join(m, "INSTRUMENTS.txt"),
                                                                                                                     lambda t: "".join(l for l in t.splitlines(True) if " legs/g1b_read.py " not in l)))),
    C("14iii", 2, "R-SELF", r"legs/qpdcore\.py blob [0-9a-f]{40} != INSTRUMENTS\.txt", m_mirror(lambda m, r: open(os.path.join(m, "legs/qpdcore.py"), "a").write("# case 14\n"))),
    C("15", 2, "VOID", r"fails outside the three diag_columns keys: \['factorizations'\]", lambda r, rr, b, w: edit(row(r, D), lambda t: setkey(t, "factorizations", str(int(re.search(r"^factorizations=(\d+)$", t, re.M).group(1)) + 1)))),
    C("29", 2, "R-PIN", r"no diag line for QB\+pdiv6", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: None))),
    C("33b", 2, "PROTO", r"mkl_num_threads=4", lambda r, rr, b, w: prov_set(p(r, R), "mkl_num_threads", "4")),
    C("34a", 2, "PROTO", r"width=3 exclusive=0", lambda r, rr, b, w: prov_set(p(r, R), "width", "3")),
    C("34b", 2, "PROTO", r"two processes on one physical core", lambda r, rr, b, w: prov_set(p(r, R), "core_map", "4,12,5,6")),
    C("35b", 2, "PROTO", r"no HOLD line lane=1", lambda r, rr, b, w: [open(os.path.join(w, "nohold.log"), "w").write("".join(l for l in open(b) if not l.startswith("HOLD"))),
                                                                    prov_set(p(r, R), "box_lane_log", os.path.join(w, "nohold.log"))]),
    C("35c", 2, "PROTO", r"RUN\.prov has no box_lane_log", lambda r, rr, b, w: prov_del(p(r, R), "box_lane_log")),
    C("36a", 2, "HOLDOUT", r"I-26 rc 2", lambda r, rr, b, w: retask(p(r, R), lambda t: t + "hs001__default__H0\ths001\tdefault\t-1\t-\n")),
    C("36b", 2, "HOLDOUT", r"I-26 rc 2", lambda r, rr, b, w: edit(row(r, R), lambda t: setkey(t, "problem", "READING7"))),
    C("37b", 0, None, r"^REPLACE g1bR/" + T + " corun=", m_rerun("reached"), "one-arm wall + a replacing solo record: as the store with the solo row in place"),
    C("37c", 0, None, r"^DEVIATION " + T + ": g1b reached, g1bR reproduced", m_rerun("wall"), "one-arm wall + a reproduced-wall record"),
    C("38a", 2, "REL-CNT-EXTRA", r"a complete row with a timeout record", lambda r, rr, b, w: edit(os.path.join(p(r, R), "runcells2.log"), lambda t: t.replace(f"done {T} rc=0", f"done {T} rc=124"))),
    C("38b", 2, "R-SCHEMA", r"key set != COLUMNS-QB-row\.txt", lambda r, rr, b, w: edit(row(r, R), lambda t: "\n".join(l for l in t.splitlines() if not l.startswith("side.")) + "\n")),
    C("38c", 1, "R-WALL", r"DIFF one-arm wall", lambda r, rr, b, w: wall(p(r, R), T), "= case 9: the other arm carries a counters row; rc 1, not rc 2"),
    C("38d", 2, "COUNT", r"missing \['" + T, lambda r, rr, b, w: [need(os.path.exists(row(r, R)), "row exists"), os.unlink(row(r, R))]),
    C("38e1", 0, None, r"^CONTROL-DIFF objective on 1 pair\(s\), e\.g\. MISTAKE__default__H0: '1\.0' vs '1\.00001' \(measure key, R-MEASURE gate agrees on every pair\)$", m_pair_measure("1.0", "1.00001"), "(1.0, 1.00001): agree, rc 0 (C741 ruling 1)"),
    C("38e2", 2, "VOID", r"\['objective'\]", m_pair_measure("1.0", "1.0000200001")),
    C("38e3", 0, None, r"^CONTROL-DIFF objective on 1 pair\(s\), e\.g\. MISTAKE__default__H0: '1e-14' vs '9e-14' \(measure key, R-MEASURE gate agrees on every pair\)$", m_pair_measure("1e-14", "9e-14"), "(1e-14, 9e-14): agree (floor), rc 0 (C741 ruling 1)"),
    C("38e4", 2, "VOID", r"\['objective'\]", m_pair_measure("0", "1.1e-13")),
    C("38e5", 0, None, r"^VERDICT constants standing 5/5", m_pair_measure("inf", "inf")),
    C("38e6", 2, "VOID", r"\['objective'\]", m_pair_measure("inf", "1e308")),
    C("38e7", 0, None, r"^VERDICT constants standing 5/5", m_pair_measure("nan", "nan"), "also 38(f): a non-finite objective on both sides"),
    C("38e8", 2, "VOID", r"\['objective'\]", m_pair_measure("nan", "1.0")),
    C("38e9", 2, "VOID", r"\['objective'\]", m_pair_measure("null", "0")),
    C("38e10", 2, "VOID", r"\['side\.qp_minor_iters'\]", m_pair_measure("1", "2", "side.qp_minor_iters"), "a counter differing by 1 differs (no gate)"),
    C("38e11", 2, "VOID", r"\['side\.restoration_h_in'\]", m_pair_measure("0.30000000000000004", "0.3", "side.restoration_h_in"), "a float key outside the measure list, last digit"),
    C("38e12", 0, None, r"^CONTROL-DIFF side\.sqp_stationarity on 1 pair\(s\).*\(measure key, R-MEASURE gate agrees on every pair\)$", m_pair_measure("1.0", "1.000001", "side.sqp_stationarity"),
      "C741 ruling 1 (added): a side measure key of legs/MEASURE-COLUMNS.txt within the gate: rc 0"),
    C("38e13", 2, "VOID", r"fails outside the three diag_columns keys: \['side\.qp_minor_iters'\] ", lambda r, rr, b, w: [m_pair_measure("1.0", "1.00001")(r, rr, b, w), m_pair_measure("1", "2", "side.qp_minor_iters")(r, rr, b, w)],
      "C741 ruling 1 (added): a gated measure pair plus a counter differing by 1: VOID naming the counter only"),
    C("39a", 2, "DIAG-STAMP", r"stamped", lambda r, rr, b, w: [edit(os.path.join(p(r, D), f), lambda t: setkey(t, "hven_pin_sha", QB)) for f in sorted(os.listdir(p(r, D))) if f.endswith(".row")]),
    C("39b", 2, "R-PIN", r"D-2\.4's order needs legs/diag/pdiv-1-a70c79e34\.patch", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: field_sub(l, "patches", lambda v: ",".join([v.split(",")[1], v.split(",")[0]] + v.split(",")[2:]))))),
    C("39c", 2, "R-PIN", r"pdiv-3-c3b4b8f1d\.patch does not match its recorded blob", m_mirror(lambda m, r: open(os.path.join(m, "legs/diag/pdiv-3-c3b4b8f1d.patch"), "a").write("\n"))),
    C("39d", 2, "R-SCHEMA", r"extra \['side\.extra_diag'\]", lambda r, rr, b, w: edit(row(r, D), lambda t: addkey(t, "side.extra_diag=1"))),
    C("39f", 2, "R-PIN", r"flags differ from the base arm's", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: field_sub(l, "D:HVEN_LINK_TIME_OPT", lambda v: "ON")))),
    C("39g", 2, "R-PIN", r"base QB " + STALE + r" != QB's declare sha", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: field_sub(l, "base_sha", lambda v: STALE)))),
    C("44a", 2, "DIAG-SCHEMA", r"diag_columns \[.*'status'\] != the D-2\.4\.1 closed list", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: field_sub(l, "diag_columns", lambda v: v + ",status")))),
    C("44b", 2, "DIAG-SCHEMA", r"'side\.backend_solves'\] != the D-2\.4\.1 closed list", m_mirror(lambda m, r: extra_edit(m, "diag", lambda l: field_sub(l, "diag_columns", lambda v: v + ",side.backend_solves")))),
    C("44d1", 2, "VOID", r"\['factorizations'\]", lambda r, rr, b, w: edit(row(r, D), lambda t: setkey(t, "factorizations", "15"))),
    C("44d2", 2, "DIAG-SCHEMA", r"'factorizations'\] != the D-2\.4\.1 closed list", m_mirror(lambda m, r: [edit(row(r, D), lambda t: setkey(t, "factorizations", "15")),
                                                                                                         extra_edit(m, "diag", lambda l: field_sub(l, "diag_columns", lambda v: v + ",factorizations"))])),
    C("45e1", 2, "ENV-PROFILE", r"lacks env_profile", lambda r, rr, b, w: prov_del(p(r, R), "env_profile")),
    C("45e2", 2, "ENV-PROFILE", r"profile PDIV-SEEDONLY-1 is not allowed for \(G1-B, g1b, QB\+pdiv6, H0\)", lambda r, rr, b, w: prov_set(p(r, D), "env_profile", "PDIV-SEEDONLY-1")),
    C("45e3", 2, "ENV-PROFILE", r"env_profile REACH-ON is not an allowed profile", lambda r, rr, b, w: prov_set(p(r, D), "env_profile", "REACH-ON")),
    C("45e4", 2, "ENV-PROFILE", r"is not the expansion of PDIV-DIAG", lambda r, rr, b, w: edit(os.path.join(p(r, D), "RUN.prov"), lambda t: t.replace("HVEN_PDIV_VEC=", "HVEN_PDIV_QPDUMP=1,HVEN_PDIV_VEC=", 1))),
    C("46a", 1, "R-WALL", r"DIFF one-arm wall", lambda r, rr, b, w: wall(p(r, R), T), "a zero-work wall is a wall first: the R-WALL DIFF line, not VOID"),
    C("46b", 0, None, r"^REPLACE g1bR/" + T, m_rerun("reached")),
    C("46c", 0, None, r"^DEVIATION " + T, m_rerun("wall")),
    C("46d", 0, None, r"^R-WALL BOTH-REACHED 103  NOT-REACHED 1: " + T + "$", lambda r, rr, b, w: [wall(p(r, D), T), wall(p(r, R), T)], "walled on both arms: NOT-REACHED, listed, its diag excluded"),
    C("46e", 1, "VOID", r"VOID " + T + ": 0 iterations and 0 f-evaluations, outcome error", lambda r, rr, b, w: edit(row(r, R), lambda t: setkey(setkey(setkey(t, "iterations", "0"), "eval_f", "0"), "outcome", "error"))),
    C("46f", 1, "VOID", r"VOID " + T + ": 0 iterations", m_rerun("void"), "a replacing solo row that is itself void"),
    C("bar-kappa", 1, None, r"^STAND kappa_H .*=> DOES NOT STAND$", m_diagfile("kappa"), "rc 1: a constant that does not stand (STOP 4)"),
    C("bar-r1b", 1, None, r"R1b share 0/26000 = 0\.000% of drops -> BELOW 0\.5%", m_diagfile("r1b"), "rc 1: R1b below 0.5% (STOP 4)"),
    C("nonvac", 3, "NONVAC", r"empty input set\(s\) for the constants: decision ratio tests", m_diagfile("empty"), "rc 3: the H0 diag files carry no line"),
    C("mapping", 2, "MAPPING", r"mapping re-runs " + T + ", which is not a wall", lambda r, rr, b, w: [gs.make_rerun(rr, b, p(r, R), T, "reached", 1)], "a re-run record for a cell that reached a status"),
]


def run_case(c, stage2, work):
    cw = os.path.join(work, c["id"]); shutil.rmtree(cw, ignore_errors=True); os.makedirs(cw)
    root, rr, box = os.path.join(cw, "root"), os.path.join(cw, "rerun"), os.path.join(cw, "box-lane.log")
    os.makedirs(rr)
    gs.make(root, box)
    print(f"----- case {c['id']}: {c['note']}")
    try:
        mm = c["mut"](root, rr, box, cw)
    except Vacuous as e:
        print(f"    PRECONDITION-FAIL (vacuous input): {e}")
        return False, None, ""
    inst = os.path.join(mm, "legs", "g1b_read.py") if isinstance(mm, str) else INST
    argv = [PY, inst, "--root", root, "--rerun-root", rr, "--stage2", stage2, "--out", os.path.join(cw, "out.json"), "--work", os.path.join(cw, "work")]
    r = subprocess.run(argv, capture_output=True, text=True, env=dict(os.environ, TMPDIR=os.path.join(cw)))
    out = r.stdout + r.stderr
    keep = [l for l in out.splitlines() if not l.startswith(("STEP ", "  I-26 TRAIN", "FILE-LEVEL ok", "    kappa", "    eta", "    delta"))]
    print("\n".join("    " + l for l in keep[-14:]))
    res = [l for l in out.splitlines() if l.startswith("RESULT g1b_read")]
    res = res[-1] if res else ""
    ok = r.returncode == c["rc"] and (c["tok"] is None or re.search(r"\b" + re.escape(c["tok"]) + r"$", res)) and re.search(c["rx"], out, re.M)
    if not ok and c["alt"] and r.returncode == c["alt"][0] and re.search(r"\b" + re.escape(c["alt"][1]) + r"$", res):
        ok = "OPEN"
    js = json.load(open(os.path.join(cw, "out.json"))) if os.path.exists(os.path.join(cw, "out.json")) else None
    return ok if ok == "OPEN" else bool(ok), js, out


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--stage2", required=True); ap.add_argument("--work", required=True); ap.add_argument("--only", default="")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    blob = subprocess.run(["git", "hash-object", INST], capture_output=True, text=True).stdout.strip()
    core = subprocess.run(["git", "hash-object", os.path.join(LEGS, "qpdcore.py")], capture_output=True, text=True).stdout.strip()
    head = subprocess.run(["git", "-C", ROUND, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    print(f"REHEARSAL I-19 legs/g1b_read.py blob {blob} + legs/qpdcore.py blob {core}; commit {head}; stage2 {a.stage2}; "
          f"utc {time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())} host {os.uname().nodename} python {sys.version.split()[0]}")
    only = set(x for x in a.only.split(",") if x)
    table, outs = [], {}
    for c in CASES:
        if only and c["id"] not in only:
            continue
        ok, js, out = run_case(c, a.stage2, a.work)
        outs[c["id"]] = js
        res = [l for l in out.splitlines() if l.startswith("RESULT g1b_read")]
        table.append((c["id"], c["rc"], c["tok"] or "-", ok, res[-1] if res else "(no RESULT)"))
        st = "OPEN" if ok == "OPEN" else ("PASS" if ok else "FAIL")
        print(f"CASE {c['id']} {st} want rc={c['rc']} token={c['tok'] or '-'} got: {res[-1] if res else '(none)'}"
              + (" -- OPEN: an alternate outcome, pending a settler ruling" if st == "OPEN" else ""))
    # equivalence checks: 37b/46b (solo row in place) and 46d (pair excluded) against the clean set
    def core_of(js):
        if not js:
            return None
        v = {k: js["values"][k] for k in js["values"] if k.startswith(("stands_", "kappa", "eta", "delta", "tau", "r1b"))}
        return v
    eq = []
    if "16" in outs:
        for cid in ("37b", "46b"):
            if cid in outs:
                same = core_of(outs[cid]) == core_of(outs["16"]) and {k: v for k, v in outs[cid]["counts"].items() if k != "replaced"} == {k: v for k, v in outs["16"]["counts"].items() if k != "replaced"}
                eq.append((cid, same, "verdict fields and counts (except `replaced`) equal the clean set's: the store with the solo row in place"))
        if "46d" in outs:
            a16, a46 = outs["16"]["counts"], outs["46d"]["counts"]
            same = core_of(outs["46d"]) == core_of(outs["16"]) and a46["band_files"] == a16["band_files"] - 1 and a46["both_reached"] == a16["both_reached"] - 1 and a46["not_reached"] == 1
            eq.append(("46d", same, "verdict fields equal the clean set's; the pair is absent from both sides (band files and BOTH-REACHED one fewer, never zero-filled)"))
    for cid, same, what in eq:
        print(f"EQUIV {cid} {'PASS' if same else 'FAIL'}: {what}")
    print("\n| case | want rc | want token | result | got |")
    print("|---|---|---|---|---|")
    for cid, rc, tok, ok, got in table:
        print(f"| {cid} | {rc} | {tok} | {'OPEN' if ok == 'OPEN' else ('PASS' if ok else 'FAIL')} | {got} |")
    fails = [t[0] for t in table if t[3] is False] + [e[0] + "-equiv" for e in eq if not e[1]]
    opens = [t[0] for t in table if t[3] == "OPEN"]
    print(f"REHEARSAL I-19 cases={len(table)} equiv={len(eq)} pass={len(table) - len(fails) - len(opens)} fails={len(fails)} {' '.join(fails)} open={len(opens)} {' '.join(opens)}")
    return 0 if not fails and not opens else (1 if fails else 4)


if __name__ == "__main__":
    sys.exit(main())
