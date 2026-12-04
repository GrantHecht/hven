#!/usr/bin/env python3
"""QPD owed instrument `legs/g6_input_check.py` (DECLARATION-QPD-EXEC M-4; DECLARATION-QPD I-18; PREFREEZE-GATES-r4 r4-3 items
3, 4; D-13 column G).  Runs before power.py; any rc other than 0 is a STOP.

    g6_input_check.py --store <round store> --view <view> --nlp5 <I-25 G6 nlp5 co-run sub-run> --rerun-root <I-21 G6 root>

Checks, in order (each refusal prints its token line):
  R-SELF   this file and the I-3 core against their one INSTRUMENTS.txt line covering G6 (house style, I-RSELF-LEG).
  (i)      KIT-LOAD: the kit loader reads leg G6 rc 0 (`hvb verify <round.toml> --leg G6`, the pinned export and interpreter).
  (ii)     VIEW: every file of the view is in its VIEW-MANIFEST.tsv (written by legs/g6_run.sh) and re-hashes to it; then a
           ROW-FOR-ROW cross-check of the TRAIN/CAP part: every final kit row of leg G6 (results.csv and counters-hven-sqp.csv
           data lines of <store>/legs/G6/parts/<corpus>/QB@x<s>/<slot>/<set>/) maps to exactly one view row
           (<view>/<corpus>/R@x<s>/<slot>/<set>/) and back, byte for byte, with the same column-header line (rc 2 VIEW on a
           missing, extra or differing row).
           COUNT: for each member x101..x141 the view's (corpus, set, problem, base) set equals the 714 TRAIN/CAP lines of
           readings/stabe-cells.txt (the five spike cells included: r4-3 item 2 requires their rows), and every label
           carries `ens_member=x<s>+` of its member directory.
           Relational (D-6.1): a reached row without its counters line rc 2 REL-CNT-MISSING; a dnf_wall row with one rc 2
           REL-CNT-EXTRA.
           R-ERR (D-6.1, DECLARATION-QPD:647-661; wall first, so a dnf_wall row is never an error or void row): a HARNESS
           failure -- a cell in solver_exceptions.csv (DECL:655) or status `error` (which the lane never writes) -- rc 1 VOID;
           a non-wall row with a null or empty status rc 2 R-ERR (DECL:657); a VOID row, i.e. iterations 0 AND eval_f 0 with
           outcome not dnf_wall (DECL:654, the columns and test of qpdcore.r_err), rc 1 VOID (D-13 46(e)).  A SOLVER failure
           (outcome `error` with status stalled / diverging / numerical_error / interrupted, work done) is a legitimate row:
           class F (PREFREEZE-GATES.md:231 "everything else -> F"; power.py klass, lines 16-18) (settler ruling C786).  Per
           corpus, every non-wall row an error row of any kind (outcome `error`, harness failure or void) is rc 2 R-ERR
           (DECL:658; D-13 case 7, column G = 2), tested before the rc-1 row refusals.
           Walls (r4-3 item 3; D-13 9, 37, 46): a dnf_wall view row needs the kit's solo re-run record: its part's tiers.csv
           line for the cell with final_phase `exclusive` (a co-run cell whose pool wall the kit re-ran alone,
           store/journal.py:149) -- else rc 2 WALL-NORERUN.  A dnf_wall row WITH that record is a reproduced wall: class F
           (power.py reads it as `ended` false), listed on a DEVIATION line.
  (iii)    the 205 NLP5 `.row` files (r4-3 item 4; EXEC M-5): <view>/nlp5 holds exactly the task names of
           tools/tasks_nlp5_x.tsv (blob a2508b8b), else rc 2 COUNT.  Each view file is RE-DERIVED from the sources and must be
           byte-equal to it (rc 2 VIEW): the co-run sub-run's row, or, where I-21's MAPPING.txt (leg G6) names the task with
           outcome REPLACING, that re-run row.  A co-run timeout (`done <task> rc=124` in runcells2.log, no CELL_END) without a
           mapping line is rc 2 WALL-NORERUN; a mapping line on a task that did not time out is rc 2 MAPPING.  Then every view
           file: CELL_END, threw=0, status not `error`, not void, hven_pin_sha = QB's pin f02e11035 -- except a REPRODUCED-WALL
           mapping, which is class F (D-13 37(c)/46(c), column G: rc 0, class F).  threw=1 or status error: rc 1 VOID; no
           CELL_END on a row that is not a reproduced wall: rc 1 VOID (a crash); iterations 0 AND eval_f 0 with outcome not
           dnf_wall: rc 1 VOID (DECL:654, qpdcore.r_err); a wrong pin: rc 2 R-PIN.  A solver failure (outcome `error`, work done)
           is class F, as on the kit side.  Every non-wall row an error row of any kind: rc 2 R-ERR (DECL:658, :661; D-13 7(c)),
           tested before the rc-1 row refusals.
  (iv)     readings/stabe-cells-r4.txt: exactly 714 lines, equal to readings/stabe-cells.txt (blob ec8bc88, else rc 2
           STABE-SRC) minus exactly the five r4-3 item-2 lines, sha256 = the one committed with stabe_r4.py's rehearsal
           (f982fc03...), else rc 2 STABE.
Prints CLASS counts and a SUMMARY sha256 over (key, class) of every row (so a store with a replacing solo row in place reads
the same as one where the row was reached co-run).  rc 0 iff every check holds.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

LEGS = Path(__file__).resolve().parent
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                  # noqa: E402

SELF_REL = "legs/g6_input_check.py"
LEG = "G6"
SELF_PATH = os.path.abspath(__file__)
INSTR = qc.INSTR
ROUND_TOML = LEGS.parent / "round.toml"
CORPORA = ("TRAIN-238", "CAP-238-1", "CAP-238-01")
SEEDS = tuple(range(101, 142))
COUNTERS = "counters-hven-sqp.csv"
STABE = LEGS.parent / "readings" / "stabe-cells.txt"
STABE_BLOB = "ec8bc88eae015e4de7c1fde27d6ddf9118a8a877"
STABE_R4 = LEGS.parent / "readings" / "stabe-cells-r4.txt"
STABE_R4_SHA256 = "f982fc030b0faea09dacdb9ee99a736a43f89463ce28651015bdc1fe5b54ac67"
SPIKE = (("TRAIN-238", "CRESC100", "default"), ("TRAIN-238", "CRESC50", "sqp-qn"), ("CAP-238-01", "DEMBO7", "sqp-qn"),
         ("NLP-46", "BRITGAS", "default"), ("NLP-46", "STEENBRE", "default"))
TASKS_NLP5 = LEGS.parent / "tools" / "tasks_nlp5_x.tsv"
TASKS_NLP5_BLOB = "a2508b8b"
QB_PIN = "f02e11035d117c17a76fcf4528cff4e2acaa4e6a"
SET_PS = {"hs": "hs", "sd": "cutest"}


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def stabe_lines() -> list[list[str]]:
    if qc.git_blob(str(STABE)) != STABE_BLOB:
        raise qc.Stop("STABE-SRC", f"readings/stabe-cells.txt is blob {qc.git_blob(str(STABE))}, not {STABE_BLOB}")
    return [l.split() for l in STABE.read_text().splitlines() if l.strip()]


# ------------------------------------------------------------------------------------------------ (i)
def kit_load(hvb_data: str) -> None:
    kit = os.path.join(hvb_data, "kits", "kit-p6b-qpd-1a1a0c1")
    tmp = os.path.join(hvb_data, "tmp", "G6")
    os.makedirs(tmp, exist_ok=True)
    env = dict(os.environ, PYTHONPATH=kit, TMPDIR=tmp)
    r = subprocess.run([sys.executable, "-m", "hvb", "verify", str(ROUND_TOML), "--leg", LEG], capture_output=True, text=True,
                       env=env)
    tail = (r.stdout + r.stderr).strip().splitlines()[-3:]
    if r.returncode != 0:
        raise qc.Stop("KIT-LOAD", f"hvb verify --leg G6 rc {r.returncode}: {' | '.join(tail)}")
    print(f"KIT-LOAD hvb verify --leg G6 rc 0: {' | '.join(tail)}", flush=True)


# ------------------------------------------------------------------------------------------------ R-ERR (D-6.1)
def r_err_row(k, outcome, status, iterations, eval_f, thrown, crash=False):
    """R-ERR on one NON-WALL row (DECLARATION-QPD:647-661; settler ruling C786): None for a legitimate row, else the refusal
    (token, message, rc).  A harness failure (thrown / threw=1, status `error`, a crash) rc 1; a null status rc 2 (DECL:657); a
    void row -- iterations 0 AND eval_f 0, outcome not dnf_wall, the columns and test of qpdcore.r_err -- rc 1 (DECL:654).
    outcome `error` with a solver status and work done is a solver failure: None (a legitimate row, class F)."""
    if thrown or status == "error":
        return ("VOID", f"{k}: a harness error row (thrown {thrown}, status {status!r}, outcome {outcome!r})", 1)
    if crash:
        return ("VOID", f"{k}: no CELL_END and not a reproduced wall (a crash)", 1)
    if status in (None, "", "null"):
        return ("R-ERR", f"{k}: a non-wall row with a null status (outcome {outcome!r}; DECL:657)", 2)
    if outcome != "dnf_wall" and iterations == "0" and eval_f == "0":
        return ("VOID", f"{k}: a void row: 0 iterations and 0 f-evaluations, outcome {outcome!r} (DECL:654)", 1)
    return None


def raise_r_err(tally: dict, first_err, lines_out: list) -> None:
    """DECL:658 (D-13 case 7): per corpus, every non-wall row an error row of any kind is rc 2 -- before the rc-1 row refusals."""
    for c, (n, bad) in sorted(tally.items()):
        lines_out.append(f"ERRCOUNT {c} non-wall rows {n} error rows (any kind) {bad}")
        if n and bad == n:
            raise qc.Stop("R-ERR", f"{c}: every non-wall row ({n}) is an error row of any kind (DECL:658)")
    if first_err is not None:
        raise qc.Stop(first_err[0], first_err[1], rc=first_err[2])


# ------------------------------------------------------------------------------------------------ (ii)
def read_part_file(path: Path) -> tuple[str | None, dict[str, bytes], dict[str, dict]]:
    """(column-header line, {cell_id: raw data line}, {cell_id: parsed row}) of a kit-format CSV ('#' header block)."""
    if not path.is_file():
        return None, {}, {}
    raw = path.read_bytes().split(b"\n")
    data = [l for l in raw if l and not l.startswith(b"#")]
    if not data:
        return None, {}, {}
    head = data[0].decode()
    cols = next(csv.reader([head]))
    lines, rows = {}, {}
    for l in data[1:]:
        f = next(csv.reader([l.decode()]))
        if len(f) != len(cols):
            raise qc.Stop("VIEW", f"{path}: a data line has {len(f)} fields, the header {len(cols)}")
        if f[0] in lines:
            raise qc.Stop("COUNT", f"{path}: cell {f[0]} twice")
        lines[f[0]] = l
        rows[f[0]] = dict(zip(cols, f))
    return head, lines, rows


def manifest_check(view: Path) -> int:
    mf = view / "VIEW-MANIFEST.tsv"
    if not mf.is_file():
        raise qc.Stop("VIEW", f"no {mf}")
    listed = {}
    for n, l in enumerate(mf.read_text().splitlines(), 1):
        if not l or l.startswith("#"):
            continue
        f = l.split("\t")
        if len(f) < 2 or f[0] in listed:
            raise qc.Stop("VIEW", f"{mf}:{n}: malformed or duplicate line")
        listed[f[0]] = f[1]
    live = {str(p.relative_to(view)) for p in view.rglob("*") if p.is_file()} - {"VIEW-MANIFEST.tsv", "VIEW.prov"}
    if live != set(listed):
        raise qc.Stop("VIEW", f"view files != VIEW-MANIFEST.tsv: extra {sorted(live - set(listed))[:3]}, missing "
                              f"{sorted(set(listed) - live)[:3]}")
    for rel, h in listed.items():
        if sha((view / rel).read_bytes()) != h:
            raise qc.Stop("VIEW", f"{rel} does not re-hash to VIEW-MANIFEST.tsv")
    return len(listed)


def kit_parts(store: Path) -> dict[tuple, Path]:
    root = store / "legs" / LEG / "parts"
    if not root.is_dir():
        raise qc.Stop("VIEW", f"no kit parts directory {root}")
    out = {}
    for d in sorted(p.parent for p in root.rglob("results.csv")):
        rel = d.relative_to(root).parts
        m = re.fullmatch(r"QB@x(\d+)", rel[1]) if len(rel) == 4 else None
        if not m or rel[0] not in CORPORA or int(m.group(1)) not in SEEDS:
            raise qc.Stop("VIEW", f"kit part {d} is not <corpus>/QB@x101..x141/<slot>/<set>")
        out[(rel[0], int(m.group(1)), rel[2], rel[3])] = d
    return out


def view_parts(view: Path) -> dict[tuple, Path]:
    out = {}
    for c in CORPORA:
        for d in sorted(p.parent for p in (view / c).rglob("results.csv")) if (view / c).is_dir() else []:
            rel = d.relative_to(view).parts
            m = re.fullmatch(r"R@x(\d+)", rel[1]) if len(rel) == 4 else None
            if not m or int(m.group(1)) not in SEEDS:
                raise qc.Stop("VIEW", f"view part {d} is not <corpus>/R@x101..x141/<slot>/<set>")
            out[(rel[0], int(m.group(1)), rel[2], rel[3])] = d
    return out


def check_trains(store: Path, view: Path, classes: dict, lines_out: list) -> int:
    kp, vp = kit_parts(store), view_parts(view)
    if set(kp) != set(vp):
        raise qc.Stop("VIEW", f"parts differ: kit only {sorted(set(kp) - set(vp))[:3]}, view only {sorted(set(vp) - set(kp))[:3]}")
    want_cells = {(t[1], t[2], t[3], t[4]) for t in stabe_lines() if t[1] in CORPORA}
    if len(want_cells) != 714:
        raise qc.Stop("COUNT", f"readings/stabe-cells.txt names {len(want_cells)} TRAIN/CAP cells, not 714")
    seen = {s: set() for s in SEEDS}
    nrows = 0
    nonwall = {c: 0 for c in CORPORA}
    errrows = {c: 0 for c in CORPORA}
    first_err = None
    for key in sorted(kp):
        corpus, s, slot, setid = key
        tiers = read_part_file(kp[key] / "tiers.csv")[2]
        thrown = set(read_part_file(kp[key] / "solver_exceptions.csv")[1])
        rows_of = {}
        for fname in ("results.csv", COUNTERS):
            kh, kl, kr = read_part_file(kp[key] / fname)
            vh, vl, _ = read_part_file(vp[key] / fname)
            if kh != vh:
                raise qc.Stop("VIEW", f"{corpus}/x{s}/{slot}/{setid}/{fname}: column header differs (or the file is missing on one side)")
            for cid in sorted(set(kl) | set(vl)):
                if cid not in vl:
                    raise qc.Stop("VIEW", f"kit row {corpus}/QB@x{s}/{cid} ({fname}) has no view row")
                if cid not in kl:
                    raise qc.Stop("VIEW", f"view row {corpus}/R@x{s}/{cid} ({fname}) is not a final kit row of G6")
                if kl[cid] != vl[cid]:
                    raise qc.Stop("VIEW", f"view row {corpus}/R@x{s}/{cid} ({fname}) differs from the kit row")
            rows_of[fname] = kr
        res, cnt = rows_of["results.csv"], rows_of[COUNTERS]
        for cid, r in sorted(res.items()):
            nrows += 1
            cell = (corpus, setid, r.get("problem"), slot)
            if SET_PS.get(setid) != r.get("problem_set") or cell in seen[s]:
                raise qc.Stop("COUNT", f"{corpus}/x{s}/{cid}: set {setid} / problem_set {r.get('problem_set')} or a duplicate cell")
            seen[s].add(cell)
            if f"ens_member=x{s}+" not in r.get("options_label", "") + "+":
                raise qc.Stop("COUNT", f"{corpus}/x{s}/{cid}: label {r.get('options_label')!r} is not member x{s}")
            k = f"{corpus}/x{s}/{cid}"
            if r.get("outcome") == "dnf_wall":
                if cid in cnt:
                    raise qc.Stop("REL-CNT-EXTRA", f"{k}: a dnf_wall row with a counters line")
                t = tiers.get(cid)
                if t is None or t.get("final_phase") != "exclusive":
                    raise qc.Stop("WALL-NORERUN", f"{k}: a dnf_wall row without the kit's solo re-run record (tiers.csv "
                                                  f"final_phase {None if t is None else t.get('final_phase')!r})")
                classes[k] = "F"
                lines_out.append(f"DEVIATION {k} reproduced wall (kit exclusive re-run walled; tiers {t.get('planned_tier')}/"
                                 f"{t.get('final_phase')}/{t.get('flags')}): class F")
            else:
                err = r_err_row(k, r.get("outcome"), r.get("status"), r.get("iterations"), r.get("eval_f"), cid in thrown)
                nonwall[corpus] += 1
                errrows[corpus] += err is not None or r.get("outcome") == "error"
                if err is not None:
                    first_err = first_err or err
                    continue
                if cid not in cnt:
                    raise qc.Stop("REL-CNT-MISSING", f"{k}: a reached row without its counters line")
                classes[k] = "O" if r.get("status") == "optimal" else "A" if r.get("status") == "acceptable" else "F"
        extra = set(cnt) - set(res)
        if extra:
            raise qc.Stop("REL-CNT-EXTRA", f"{corpus}/x{s}: counters lines without a results row: {sorted(extra)[:3]}")
    raise_r_err({c: (nonwall[c], errrows[c]) for c in CORPORA}, first_err, lines_out)
    for s in SEEDS:
        if seen[s] != want_cells:
            raise qc.Stop("COUNT", f"member x{s}: {len(seen[s])} TRAIN/CAP cells; missing {sorted(want_cells - seen[s])[:3]}, "
                                   f"extra {sorted(seen[s] - want_cells)[:3]}")
    print(f"VIEW TRAIN/CAP {nrows} rows = the final kit rows of G6, row for row; COUNT 714 cells x 41 members", flush=True)
    return nrows


# ------------------------------------------------------------------------------------------------ (iii)
def kv_of(b: bytes) -> dict:
    return dict(l.split("=", 1) for l in b.decode(errors="replace").splitlines() if "=" in l)


def check_nlp5(view: Path, corun: Path, rerun_root: Path, classes: dict, lines_out: list) -> int:
    if not qc.git_blob(str(TASKS_NLP5)).startswith(TASKS_NLP5_BLOB):
        raise qc.Stop("COUNT", f"tools/tasks_nlp5_x.tsv is not blob {TASKS_NLP5_BLOB}")
    tasks = [l.split("\t")[0] for l in TASKS_NLP5.read_text().splitlines() if l.strip() and not l.startswith("#")]
    if len(tasks) != 205 or len(set(tasks)) != 205:
        raise qc.Stop("COUNT", f"tools/tasks_nlp5_x.tsv names {len(set(tasks))} tasks, not 205")
    vdir = view / "nlp5"
    have = {p.name[:-4] for p in vdir.glob("*.row")} if vdir.is_dir() else set()
    if have != set(tasks):
        raise qc.Stop("COUNT", f"view nlp5: missing {sorted(set(tasks) - have)[:3]}, extra {sorted(have - set(tasks))[:3]}")
    prov = dict(l.split("=", 1) for l in (corun / "RUN.prov").read_text().splitlines() if "=" in l) \
        if (corun / "RUN.prov").is_file() else {}
    if (prov.get("leg"), prov.get("run"), prov.get("binary_id"), prov.get("rerun")) != ("G6", "nlp5", "QB", "0"):
        raise qc.Stop("VIEW", f"{corun} is not I-25's G6 nlp5 co-run sub-run (RUN.prov leg/run/binary/rerun "
                              f"{prov.get('leg')}/{prov.get('run')}/{prov.get('binary_id')}/{prov.get('rerun')})")
    log = (corun / "runcells2.log").read_text() if (corun / "runcells2.log").is_file() else ""
    touts = set(re.findall(r"^ *[0-9.]+s done (\S+) rc=124$", log, re.M))
    maps = {}
    for m in qc.load_mapping(str(rerun_root), "G6"):
        if m["task"] in maps:
            raise qc.Stop("MAPPING", f"two mapping lines for {m['task']}")
        maps[m["task"]] = m
    for t in sorted(maps):
        if t not in touts or t not in tasks:
            raise qc.Stop("MAPPING", f"mapping names {t}, which is not a timed-out task of {corun}")
    nonwall = errrows = 0
    first_err = None
    for t in tasks:
        crow = corun / f"{t}.row"
        cb = crow.read_bytes() if crow.is_file() else b""
        cwall = t in touts and b"\nCELL_END" not in b"\n" + cb
        m = maps.get(t)
        if cwall and m is None:
            raise qc.Stop("WALL-NORERUN", f"NLP5 {t}: a co-run wall with no I-21 re-run record (MAPPING.txt, leg G6)")
        src = Path(m["rerun_row"]) if m is not None and m["outcome"] == "REPLACING" else crow
        if m is not None and m["outcome"] == "REPLACING" and not qc._rel_ok(str(src), str(rerun_root)):
            raise qc.Stop("R-ROOT", f"NLP5 {t}: re-run row {src} outside the re-run root")
        want = src.read_bytes() if src.is_file() else None
        got = (vdir / f"{t}.row").read_bytes()
        if want != got:
            raise qc.Stop("VIEW", f"NLP5 {t}: the view row is not the {'re-run' if src != crow else 'co-run'} row {src}")
        kv = kv_of(got)
        k = f"NLP-46/{t}"
        if m is not None and m["outcome"] == "REPRODUCED-WALL":
            if b"\nCELL_END" in b"\n" + got:
                raise qc.Stop("MAPPING", f"NLP5 {t}: REPRODUCED-WALL mapping but the row reached")
            classes[k] = "F"
            lines_out.append(f"DEVIATION {k} reproduced wall (I-21 re-run {m['rerun_row']} walled again): class F")
            continue
        nonwall += 1
        if m is not None and m["outcome"] not in ("REPLACING", "REPRODUCED-WALL"):
            err = ("VOID", f"NLP5 {t}: re-run outcome {m['outcome']}", 1)
        elif kv.get("threw") != "0" or kv.get("status") in (None, "", "error"):
            err = ("VOID", f"NLP5 {t}: threw {kv.get('threw')!r} status {kv.get('status')!r}", 1)
        else:
            err = r_err_row(f"NLP5 {t}", kv.get("outcome"), kv.get("status"), kv.get("iterations"), kv.get("eval_f"), False,
                            crash=b"\nCELL_END" not in b"\n" + got)
        errrows += err is not None or kv.get("outcome") == "error"
        if err is not None:
            first_err = first_err or err
            continue
        if kv.get("hven_pin_sha") != QB_PIN:
            raise qc.Stop("R-PIN", f"NLP5 {t}: hven_pin_sha {kv.get('hven_pin_sha')!r} != QB {QB_PIN}")
        classes[k] = "O" if kv.get("status") == "optimal" else "A" if kv.get("status") == "acceptable" else "F"
    raise_r_err({"NLP-46 (NLP5 .row)": (nonwall, errrows)}, first_err, lines_out)
    print(f"NLP5 205 .row files re-derived from {corun} and {rerun_root} (replaced: "
          f"{sum(1 for m in maps.values() if m['outcome'] == 'REPLACING')}, reproduced walls: "
          f"{sum(1 for m in maps.values() if m['outcome'] == 'REPRODUCED-WALL')})", flush=True)
    return len(tasks)


# ------------------------------------------------------------------------------------------------ (iv)
def check_stabe_r4() -> None:
    stabe_lines()                                   # the blob check
    src = STABE.read_text().splitlines()
    if len(src) != 719:
        raise qc.Stop("STABE-SRC", f"readings/stabe-cells.txt has {len(src)} lines, not 719")
    got = STABE_R4.read_bytes() if STABE_R4.is_file() else b""
    lines = got.decode(errors="replace").splitlines()
    want = [l for l in src if not (len(l.split()) >= 5 and l.split()[0] == "STAB-E" and tuple(l.split()[i] for i in (1, 3, 4)) in SPIKE)]
    if len(want) != 714 or len(src) - len(want) != 5:
        raise qc.Stop("STABE-SRC", f"the five spike lines are not each present once in readings/stabe-cells.txt")
    if len(lines) != 714 or lines != want or sha(got) != STABE_R4_SHA256:
        raise qc.Stop("STABE", f"readings/stabe-cells-r4.txt ({len(lines)} lines, sha256 {sha(got)}) != stabe-cells.txt minus "
                               f"exactly the five spike lines (714 lines, sha256 {STABE_R4_SHA256})")
    print(f"STABE readings/stabe-cells-r4.txt 714 lines, sha256 {STABE_R4_SHA256} (stabe_r4.py's rehearsed output)", flush=True)


def run(store, view, nlp5, rerun_root, hvb_data, *, kit_verify=True):
    classes, lines = {}, []
    if kit_verify:
        kit_load(hvb_data)
    view = Path(view)
    nfiles = manifest_check(view)
    n1 = check_trains(Path(store), view, classes, lines)
    n2 = check_nlp5(view, Path(nlp5), Path(rerun_root), classes, lines)
    check_stabe_r4()
    tally = {c: sum(1 for v in classes.values() if v == c) for c in "OAF"}
    summ = sha("\n".join(f"{k}\t{v}" for k, v in sorted(classes.items())).encode())
    lines.append(f"CLASS O={tally['O']} A={tally['A']} F={tally['F']} rows={n1 + n2} (TRAIN/CAP {n1}, NLP5 {n2}) view_files={nfiles}")
    lines.append(f"SUMMARY {summ}")
    return 0, lines, summ


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    for a in ("--store", "--view", "--nlp5", "--rerun-root"):
        ap.add_argument(a, required=True)
    print(f"INSTRUMENT {SELF_REL} blob {qc.git_blob(SELF_PATH)}", flush=True)
    try:
        blob = qc.self_check(SELF_REL, SELF_PATH, LEG, instr=INSTR)
        core = qc.self_check(qc.SELF_REL, os.path.abspath(qc.__file__), LEG, instr=INSTR)
        print(f"R-SELF {SELF_REL} {blob} ok for leg {LEG}; {qc.SELF_REL} {core} ok for leg {LEG}", flush=True)
        a = ap.parse_args(argv[1:])
        rc, lines, _ = run(a.store, a.view, a.nlp5, a.rerun_root, os.environ["HVB_DATA"])
    except qc.Stop as s:
        print(f"{s.token} {s.msg}")
        print(f"RESULT g6_input_check rc={s.rc} {s.token}")
        return s.rc
    for l in lines:
        print(l)
    print(f"RESULT g6_input_check rc={rc}")
    return rc


if __name__ == "__main__":
    sys.exit(main(sys.argv))
