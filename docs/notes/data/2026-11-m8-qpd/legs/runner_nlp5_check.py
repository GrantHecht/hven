#!/usr/bin/env python3
"""QPD round-local instrument `legs/runner_nlp5_check.py` -- the runner check RUNNER-NLP5 as amended by
DECLARATION-QPD-EXEC-ADD1 A-9 (settler rulings C782, C785): one binary (QB's corpus-lane build 3eabb21723212e26) through two
runners, the old runner I-25 (`.row` files) against the kit (rows of a kit leg), on the five NLP5 cells at member x101.
It replaces `hvb read RUNNER-NLP5` as the preflight gate of G6, NUL and STAB (EXEC M-5); round.toml's `[[condition]]
RUNNER-NLP5` stays, unread by `hvb`, and this file reads its params (exclude_columns, min_population) and round.toml's
`[exclude]` through the kit loader.

    runner_nlp5_check.py check --out SOURCE.json                       governed (the only mode preflight accepts)
    runner_nlp5_check.py check --rehearsal --rows <sub-run> --out SOURCE.json     rehearsal profile (never governed)
    runner_nlp5_check.py verify SOURCE.json                            RE-RUN the governed check and match the record (preflight)

Pinned interpreter; HVB_DATA set (the kit's data root: the store is $HVB_DATA/stores/<round id>).

MODES.  The governed parameters are the defaults and cannot be changed on the command line: round.toml of this round
(governed corpora), kit leg H5, arm QB, kit member x101; the I-25 sub-run $HVB_DATA/rows/2026-12-qpd-x/H5R/PROD-R (leg
H5R, run h5r, member x101); exactly 5 cells = the five x101 lines of tools/tasks_nlp5_x.tsv (blob a2508b8b), each at its
problem's census label (readings/stabe-cells.txt blob ec8bc88e, the STAB-E NLP-46 lines).  `--rehearsal` switches to ONE
fixed profile: the ungoverned scratch round legs/add1/round.toml (corpora legs/add1/corpora), kit leg K1, kit member m0,
an I-25 sub-run given by --rows (leg REHEARSAL-QC, run rq-corpus, member H0), exactly 1 cell = legs/rehearsal/i25x/
tasks_rehearsal_qc.tsv (ACOPP30 at `default`).  The mode is printed on the RESULT line (`mode=GOVERNED` or
`mode=REHEARSAL[...; NOT the governed check]`) and recorded in SOURCE.json (values.mode, values.params); `verify` refuses
anything but mode governed with exactly the governed params.

CHECKS (in order; every refusal fail-closed, rc 2 unless stated):
  identity  qpdcore.start: INSTRUMENT, STAMP, R-SELF of this file and of the I-3 core for leg RUNNER-NLP5 (house style,
            INTERPRETATIONS-QPD I-RSELF-LEG), INTERP, KIT.  A failure writes NO SOURCE.json.
  roster    the expected cells from the blob-pinned roster; governed: base label = census label, member keys = x101 (COUNT).
  inputs    the I-25 sub-run's RUN.prov, tasks.tsv and runcells2.log are MANDATORY (a missing one: rc 2 INPUT-MISSING, never
            silently left out of the hash set).
  I-25      RUN.prov (leg, run, binary QB, PROD-R, wall 300 s, MKL/OMP 1, corpus harness hven-bench-qpc @ e80654847,
            lane_build corpus, rerun 0, runcells2_rc 0: R-PROV); build_id 3eabb21723212e26, binary_path inside that build
            directory and re-hashing to binary_sha256 (BINARY); RUN.prov members = the profile's member, tasks.tsv hashing to
            tasks_sha256 and EQUAL to the roster lines, `.row` set = task set, each task's member (name suffix) = the
            profile's (COUNT); an EMPTY value of any key in any `.row` (complete or a wall file, excluded cells included):
            rc 2 STATS-NULL, as the kit's rows-artifact rule (hvb/store/artifact.py:474-541 `_check_rows`, :497-499: every
            null value of every `.row` is STATS-NULL; parse_row_file :224 reads an empty value as null); every complete row's
            hven_pin_sha EQUAL to RUN.prov's (no truthiness guard; a wall file's, where it carries one) (BINARY); I-26
            (holdout_check.py --leg <the sub-run's leg>, corpus harness) on the rows (HOLDOUT); the qpdcore `.row` rules
            R-SCHEMA (COLUMNS-QB-row.txt), PARSE (echo = task).
  kit       the kit leg through the kit's own loader (hvb.store.load.load_leg with hvb.run.context.make_context, exactly as
            `hvb read`'s default loader, hvb/cli.py:430-433), read-only; the leg's MANIFEST.json bytes hash to the loaded
            manifest; planned cells = the expected cells exactly, one each (problem, base label, full label, member, budget
            facts) (COUNT); an EMPTY value in a reached kit row's results or counters: rc 2 STATS-NULL (the kit writes an
            absent value as `null`, never empty: an empty one is a defect, refused as on the `.row` side).
  binary    the I-25 RUN.prov (build_id, binary_sha256, hven_pin_sha, and every `.row`'s hven_pin_sha) equals the kit leg
            manifest's arms.QB (build_id, lane_sha256, hven_sha), and build_id = 3eabb21723212e26 (BINARY: a refusal).
  ROW-MAP   legs/ROW-MAP.txt: its blob = the INSTRUMENTS.txt line covering RUNNER-NLP5 (pin; ROW-MAP); the kit's ROW-MAP
            syntax (hvb.store.artifact.parse_rowmap); keys = COLUMNS-QB-row.txt exactly, none twice; every target a canonical
            column (results column, or counters.<c> of the kit rows) or `none`; no target in the frozen exclude_columns of
            round.toml's RUNNER-NLP5 (read verbatim through the kit loader); `traced` exactly one source key; every compared
            column (canonical minus frozen exclude_columns minus `traced`) exactly one source key (ROW-MAP).
  R-MEASURE the harness gate (qpdcore.measures_agree, imported from the corpus harness at e80654847) on the measure keys of
            legs/MEASURE-COLUMNS.txt; their ROW-MAP targets on the compared surface must equal the kit's measure columns
            there (schema klass measure; counters in MEASURE_COLUMNS) (R-MEASURE).
  join      (problem, base label, member) one-to-one between the `.row` files and the kit cells, exactly the expected cells;
            the I-25 echo's full label = the kit cell's planned full label (COUNT).
  exclude   the round's `[exclude]` cells (round.toml, read through the kit loader, never hard-coded) are removed as the kit's
            row_identity removes them (hvb/stats/row_identity.py:166-169, :231-232): a kit cell whose cell key
            (PlannedCell.pair_key without its member part) is listed, and the `.row` that joins it, are listed on one
            `EXCLUDED` line each and NOT compared.  They are still read and structurally checked -- roster, join, label echo,
            member, budget facts, R-SCHEMA, PARSE, STATS-NULL, the pin, I-26 and the kit loader -- because the kit reads and
            structurally checks every `.row` of an artifact too (artifact.check_structure, row_identity.py:126, before the
            exclusion) and its join counts duplicates over every row (:224-230); R-ERR, R-WALL, the traced control and the
            comparison are not applied to them, as the kit applies its walls and comparison only to the cells it keeps
            (:243-278).  A cell that is never compared cannot hide a difference.
  R-ERR     (the kept cells) a HARNESS failure is refused, a SOLVER failure is compared like any other row (C785 R3).
            I-25: qpdcore.r_err unchanged (wall first; threw=1, status `error`, a void row (iterations 0 and eval_f 0), a crash
            (no CELL_END, no timeout record): rc 1; outcome outside the closed set: rc 2; every kept row an error row: rc 2)
            and REL-CNT.  The lane never writes status `error` for a solve: a solver failure is status stalled / diverging /
            numerical_error / interrupted with outcome `error` (hven-bench lanes/hven/hven_bench_cell.cpp:166-184, :2217; hven
            src/core/enum_names.cpp to_string(SolveStatus) at f02e11035), which qpdcore.r_err classifies `reached`.
            kit: a harness failure is a cell in the manifest's error_cells or exception_cells (hvb/store/journal.py:136-139:
            a final attempt with verdict error, or threw=1) or a row the kit's own row_class (hvb/store/reading.py:67-82)
            classes EXCEPTION, HARNESS_ERROR (status null) or VOID: rc 1; INVALID: rc 2; every kept reached row a harness
            failure: rc 2.  outcome `error` with a REACHED class (hvb/run/cell.py:79-82, :103: the lane's own outcome on a
            clean exit) is a solver failure and is compared.
  R-WALL    per kept cell: both reached -> compared; both walled -> NOT-REACHED, listed, never compared (an unconfirmed kit
            wall disclosed on the line), as the kit's row_identity (row_identity.py:249-252); one side walled -> ONE-WALL, rc 1
            (row_identity.py:257-259), except a kit wall that is not solo-confirmed while the `.row` reached: rc 2
            WALL-UNCONFIRMED (row_identity.py:253-256).
  compare   every compared column of every both-reached cell, through ROW-MAP: exact text equality (statuses and counters
            exact), measure columns by R-MEASURE; an absent or empty source value is rc 2 STATS-NULL (never 0).  rc 1 DIFF.
  traced    control: `traced` is exactly 1 on every reached kept I-25 row (a wall file that carries it: 1 too) and exactly 0
            on every reached kept kit row; else rc 1 TRACED.  It is the only column excluded beyond the frozen list, and only
            for the known by-construction difference (tools/runcells2.py:29 always passes --trace; hvb/run/cell.py:47 never).
  count     rc 0 iff no difference, no one-sided wall, no TRACED line and compared_cells >= min_population (round.toml's
            RUNNER-NLP5 params through hvb.stats.rules.min_population, frozen default 1: hvb/stats/rules.py:79-80,
            row_identity.py:139, :289-292); fewer compared cells with nothing found: rc 3 NONVAC.
  inputs    every input file's sha256 is taken before the read and again after it; any change: rc 2 STALE.
SOURCE.json (format qpd-runner-nlp5/2, written once identity passed; an existing --out is refused): rc, counts, lines (the
finding lines), values (mode, params, instrument / core / ROW-MAP blobs, the round's config_sha256, kit tree, exclude_columns,
excluded cells, min_population, token, utc), inputs (the kit leg's MANIFEST.json path + sha256 + every manifest-listed file's
sha256; the I-25 sub-run path + the sha256 of RUN.prov, tasks.tsv, runcells2.log and every .row).
VERIFY (preflight; settler ruling C785 R1).  `verify` does not trust the record: it checks the record's mode/params, rc, blobs,
config, kit tree, input locations and input hashes against the live tree (early, named refusals), then RE-RUNS the governed
check itself on the live declared inputs (the governed entry point: no hook, no override; H5 through the kit's own loader),
requires the re-run's rc 0, and requires the committed record to EQUAL the document the re-run produces, field for field,
except the listed non-semantic fields (NONSEMANTIC: values.utc).  Any failure: rc 2.  Exit code = rc.
"""
from __future__ import annotations

import argparse
import dataclasses
import glob
import hashlib
import json
import os
import subprocess
import sys
import types
from pathlib import Path

LEGS = Path(__file__).resolve().parent
ROUND = LEGS.parent
sys.path.insert(0, str(LEGS))
import qpdcore as qc                                  # noqa: E402

SELF_REL = "legs/runner_nlp5_check.py"
SELF_PATH = os.path.abspath(__file__)
LEG = "RUNNER-NLP5"
INSTR = qc.INSTR
ROWMAP = LEGS / "ROW-MAP.txt"
ROWMAP_REL = "legs/ROW-MAP.txt"
ROUND_TOML = ROUND / "round.toml"
CONDITION = "RUNNER-NLP5"
EXTRA_EXCLUDE = "traced"
BUILD = "3eabb21723212e26"
HARNESS_COR = "/home/ghecht/Projects/hven-bench-qpc"
HARNESS_COR_SHA = "e80654847013a53f5d5676b03a495811e2cc2907"
CENSUS = ROUND / "readings" / "stabe-cells.txt"
CENSUS_BLOB = "ec8bc88eae015e4de7c1fde27d6ddf9118a8a877"
ROWS_DECLARED = ("rows", "2026-12-qpd-x", "H5R", "PROD-R")          # under $HVB_DATA: H5R's I-25 sub-run (A-9)
FORMAT = "qpd-runner-nlp5/2"
NONSEMANTIC = ("values.utc",)                 # the only record fields verify does not require equal (C785 R1)
WALL = "300"
I25_FILES = ("RUN.prov", "tasks.tsv", "runcells2.log")


@dataclasses.dataclass(frozen=True)
class Profile:
    mode: str
    round: str
    corpora_dir: str | None
    kit_leg: str
    arm: str
    kit_member: str
    i25_member: str
    i25_leg: str
    i25_run: str
    cells: int
    roster: str
    roster_blob: str
    labels: str                      # "census" or "problem=label,..."

    def params(self) -> dict:
        return {k: v for k, v in dataclasses.asdict(self).items()}


GOVERNED = Profile("governed", "round.toml", None, "H5", "QB", "x101", "x101", "H5R", "h5r", 5, "tools/tasks_nlp5_x.tsv",
                   "a2508b8b33e49794fd80dc313c1f8006665776a3", "census")
REHEARSAL = Profile("rehearsal", "legs/add1/round.toml", "legs/add1/corpora", "K1", "QB", "m0", "H0", "REHEARSAL-QC",
                    "rq-corpus", 1, "legs/rehearsal/i25x/tasks_rehearsal_qc.tsv", "ed74b6b0183ca537f1f452fa416cbf7139546e96",
                    "ACOPP30=default")


def mode_tag(p: Profile) -> str:
    if p.mode == "governed":
        return "mode=GOVERNED"
    return (f"mode=REHEARSAL[cells={p.cells} member={p.kit_member}/{p.i25_member} kit_leg={p.kit_leg} i25_leg={p.i25_leg}; "
            f"NOT the governed check]")


def sha(p) -> str:
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


def kit_code(i25_member: str) -> str:
    """I-25's member name -> the kit's member code: H0 -> m0 (no ensemble keys), x<n> -> x<n>."""
    return "m0" if i25_member == "H0" else i25_member


# ------------------------------------------------------------------------------------------------ expected cells
@dataclasses.dataclass(frozen=True)
class Cell:
    task: str
    problem: str
    label: str
    base: str
    facts: str
    line: str


def census_labels() -> dict[str, str]:
    if qc.git_blob(str(CENSUS)) != CENSUS_BLOB:
        raise qc.Stop("COUNT", f"readings/stabe-cells.txt is not blob {CENSUS_BLOB}")
    lab: dict[str, str] = {}
    for line in open(CENSUS):
        f = line.split()
        if len(f) >= 5 and f[0] == "STAB-E" and f[1] == "NLP-46":
            if f[3] in lab:
                raise qc.Stop("COUNT", f"census names {f[3]} twice among the STAB-E NLP-46 lines")
            lab[f[3]] = f[4]
    return lab


def expected_cells(p: Profile) -> dict[str, Cell]:
    path = ROUND / p.roster
    try:
        blob = qc.git_blob(str(path))
    except OSError as exc:
        raise qc.Stop("COUNT", f"roster {p.roster}: {exc}")
    if blob != p.roster_blob:
        raise qc.Stop("COUNT", f"roster {p.roster} is blob {blob}, not {p.roster_blob}")
    suffix = "__" + p.i25_member
    out: dict[str, Cell] = {}
    for line in open(path):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if not f[0].endswith(suffix):
            continue
        if len(f) < 5 or f[1] in out:
            raise qc.Stop("COUNT", f"roster {p.roster}: line {f[0]} is malformed or names {f[1] if len(f) > 1 else '?'} twice")
        out[f[1]] = Cell(f[0], f[1], f[2], f[2].split("+", 1)[0], f[3], "\t".join(f[:5]))
    if len(out) != p.cells:
        raise qc.Stop("COUNT", f"roster {p.roster}: {len(out)} cells at member {p.i25_member}, the profile needs {p.cells}")
    labels = census_labels() if p.labels == "census" else dict(x.split("=", 1) for x in p.labels.split(","))
    if sorted(labels) != sorted(out):
        raise qc.Stop("COUNT", f"label table problems {sorted(labels)} != the roster's {sorted(out)}")
    for c in out.values():
        if c.base != labels[c.problem]:
            raise qc.Stop("COUNT", f"roster {c.task}: base label {c.base!r} != the census label {labels[c.problem]!r} of {c.problem}")
        keys = c.label.split("+")[1:]
        if p.i25_member == "H0":
            if keys:
                raise qc.Stop("COUNT", f"roster {c.task}: an H0 cell whose label carries keys {keys}")
        else:
            n = p.i25_member[1:]
            if f"ens_member={p.i25_member}" not in keys or f"x0_perturb_seed={n}" not in keys:
                raise qc.Stop("COUNT", f"roster {c.task}: label {c.label!r} does not carry member {p.i25_member}'s keys")
    return out


# ------------------------------------------------------------------------------------------------ the I-25 side
@dataclasses.dataclass
class I25:
    sub: object
    cls: dict | None = None


def i25_files(d: str) -> dict[str, str]:
    """sha256 of the sub-run's three mandatory files and every `.row`.  A missing mandatory file is a refusal (C785 R1), never
    a file silently left out of the hash set."""
    miss = [n for n in I25_FILES if not os.path.isfile(os.path.join(d, n))]
    if miss:
        raise qc.Stop("INPUT-MISSING", f"I-25 sub-run {d}: mandatory file(s) {miss} missing")
    names = list(I25_FILES) + sorted(os.path.basename(x) for x in glob.glob(os.path.join(d, "*.row")))
    return {n: sha(os.path.join(d, n)) for n in names}


def i25_load(p: Profile, rows_dir: str, kit_root: str, hvb_data: str) -> I25:
    if not os.path.isdir(rows_dir):
        raise qc.Stop("R-PROV", f"I-25 sub-run {rows_dir} does not exist")
    sub = qc.SubRun(rows_dir)
    qc.parse_rows(sub, kit_root)
    pv = sub.prov
    want = {"leg": p.i25_leg, "run": p.i25_run, "binary_id": "QB", "env_profile": "PROD-R", "timeout_s": WALL,
            "mkl_num_threads": "1", "omp_num_threads": "1", "harness": HARNESS_COR, "harness_sha": HARNESS_COR_SHA,
            "lane_build": "corpus", "rerun": "0", "runcells2_rc": "0"}
    for k, v in want.items():
        if pv.get(k) != v:
            raise qc.Stop("R-PROV", f"{rows_dir}: RUN.prov {k}={pv.get(k)!r}, expected {v!r}")
    if pv.get("build_id") != BUILD:
        raise qc.Stop("BINARY", f"{rows_dir}: RUN.prov build_id={pv.get('build_id')!r}, not QB's corpus-lane build {BUILD}")
    if not pv.get("hven_pin_sha", "").strip():
        raise qc.Stop("R-PROV", f"{rows_dir}: RUN.prov has no hven_pin_sha")
    bdir = os.path.realpath(os.path.join(hvb_data, "builds", BUILD))
    bp = os.path.realpath(pv.get("binary_path", "") or "/nonexistent")
    if not bp.startswith(bdir + os.sep) or not os.path.isfile(bp):
        raise qc.Stop("BINARY", f"{rows_dir}: binary_path {pv.get('binary_path')} is not inside build {BUILD}")
    if sha(bp) != pv.get("binary_sha256"):
        raise qc.Stop("BINARY", f"{rows_dir}: {bp} does not hash to RUN.prov binary_sha256")
    if sha(os.path.join(rows_dir, "tasks.tsv")) != pv.get("tasks_sha256"):
        raise qc.Stop("COUNT", f"{rows_dir}: tasks.tsv does not hash to RUN.prov tasks_sha256")
    return I25(sub)


def i25_count(p: Profile, side: I25, exp: dict[str, Cell]) -> None:
    """The I-25 task set is exactly the roster's expected lines, the `.row` set exactly the task set, each task at the profile's
    member, and every row stamped with the RUN.prov pin (COUNT / BINARY)."""
    sub = side.sub
    lines = ["\t".join(f[:5]) for _n, f in sub.tasks]
    names = [n for n, _f in sub.tasks]
    if sub.prov.get("members") != p.i25_member:
        raise qc.Stop("COUNT", f"{sub.path}: RUN.prov members={sub.prov.get('members')!r}, not {p.i25_member}")
    if len(set(names)) != len(names):
        raise qc.Stop("COUNT", f"{sub.path}: a task listed twice in tasks.tsv")
    if sorted(lines) != sorted(c.line for c in exp.values()):
        raise qc.Stop("COUNT", f"{sub.path}: tasks.tsv {sorted(names)} is not exactly the {len(exp)} roster lines of {p.roster} "
                               f"at {p.i25_member} (labels at their census labels)")
    for n in names:
        if sub.member(n) != p.i25_member:
            raise qc.Stop("COUNT", f"{sub.path}: task {n} is member {sub.member(n)}, not {p.i25_member}")
    have = {os.path.basename(x)[:-4] for x in sub.row_files}
    if have != set(names):
        raise qc.Stop("COUNT", f"{sub.path}: .row set != task set (missing {sorted(set(names) - have)}, extra "
                               f"{sorted(have - set(names))})")
    for n, (complete, kv, _o) in sorted(sub.rows.items()):
        if (complete or "hven_pin_sha" in kv) and kv.get("hven_pin_sha") != sub.prov.get("hven_pin_sha"):
            raise qc.Stop("BINARY", f"{n}.row: hven_pin_sha {kv.get('hven_pin_sha')!r} != RUN.prov {sub.prov.get('hven_pin_sha')!r}")


def i25_nulls(side: I25) -> None:
    """Every key of every `.row` (complete or a wall file, excluded cells included) carries a value: an empty one is rc 2
    STATS-NULL, as the kit's rows-artifact rule (hvb/store/artifact.py `_check_rows` :497-499; parse_row_file :224 reads an
    empty value as null).  qpdcore.parse_rows keeps a null as the empty string."""
    for n, (_c, kv, order) in sorted(side.sub.rows.items()):
        empty = [k for k in order if kv.get(k, "") == ""]
        if empty:
            raise qc.Stop("STATS-NULL", f"{n}.row: key(s) {empty[:5]} carry an empty value (a null; every field of a `.row` is "
                                        f"required, artifact.py:497-499)")


def i25_holdout(p: Profile, side: I25) -> None:
    sub = side.sub
    hc = subprocess.run([sys.executable, str(LEGS / "holdout_check.py"), "--leg", p.i25_leg, "--harness", HARNESS_COR,
                         "--harness-sha", HARNESS_COR_SHA, "--rows", sub.path, "--task-file", os.path.join(sub.path, "tasks.tsv")],
                        capture_output=True, text=True, cwd=str(ROUND))
    if hc.returncode != 0:
        raise qc.Stop("HOLDOUT", f"{sub.path}: I-26 rc {hc.returncode}: {hc.stdout.strip()[-200:]}")
    print("I-26 " + " | ".join(l for l in hc.stdout.splitlines() if l.startswith(("HARNESS ", "RESULT holdout_check"))), flush=True)


def i25_rows(side: I25) -> None:
    qc.schema(side.sub)
    qc.parse_check(side.sub)


# ------------------------------------------------------------------------------------------------ the kit side
@dataclasses.dataclass
class KitCell:
    problem_set: str
    problem: str
    base_label: str
    label: str
    member: str
    arm: str
    uid: str
    cell_id: str
    budget_facts: object
    pair_key: str
    wall: bool
    confirmed: bool
    results: dict
    counters: dict


@dataclasses.dataclass
class Kit:
    leg_id: str
    leg_dir: str
    manifest: dict
    manifest_sha256: str
    cells: list
    exception_cell_ids: frozenset
    relaxations: frozenset
    harness_error_uids: frozenset = frozenset()


def kit_load(p: Profile) -> Kit:
    """The kit leg through the kit's own loader, as `hvb read` builds it (hvb/cli.py:430-433).  cli.py's private helpers are
    replaced by the public calls they wrap: _kit (:62-65) = kit_identity(kit_root()), _governed (:77-78) =
    lr.corpora_governed, _store_root (:81-83) = hvb.data.paths.store_root."""
    from hvb.config.load import kit_root, load_round
    from hvb.data.paths import store_root
    from hvb.errors import HvbError
    from hvb.guard.self import kit_identity
    from hvb.run.context import make_context
    from hvb.run.lane import default_lane_config
    from hvb.run.plan import find_leg
    from hvb.schema import columns as schema
    from hvb.store import layout
    from hvb.store.load import Loaded, load_leg
    from hvb.store.reading import ReachedRow, WalledRow
    try:
        lr = load_round(ROUND / p.round, corpora_dir=(ROUND / p.corpora_dir) if p.corpora_dir else None)
        if (p.mode == "governed") != bool(lr.corpora_governed):
            raise qc.Stop("KIT-LOAD", f"{p.round}: corpora_governed={lr.corpora_governed} in mode {p.mode}")
        if find_leg(lr, p.kit_leg).kind not in ("identity", "ensemble"):
            raise qc.Stop("KIT-LOAD", f"leg {p.kit_leg} is not an identity or ensemble leg")
        store = store_root(lr.round.round.id)
        ctx = make_context(lr, p.kit_leg, cfg=default_lane_config(), kit=kit_identity(kit_root()),
                           governed=bool(lr.corpora_governed), store_root=store, sets_dir=None)
        leg_dir = layout.leg_dir(store, p.kit_leg)
        res = load_leg(leg_dir, ctx)
    except HvbError as exc:
        raise qc.Stop("KIT-LOAD", f"leg {p.kit_leg}: {exc.token} {exc.message}")
    if not isinstance(res, Loaded):
        raise qc.Stop("KIT-LOAD", f"leg {p.kit_leg}: the kit loader refused it (rc {getattr(res, 'rc', '?')})")
    leg = res.leg
    if "legacy-wall-qpc-r4" in leg.relaxations:
        raise qc.Stop("KIT-LOAD", f"leg {p.kit_leg} carries legacy-wall-qpc-r4 (row_identity.py:89-91 refuses it too)")
    mpath = Path(leg_dir) / "MANIFEST.json"
    try:
        mbytes = mpath.read_bytes()
        manifest = json.loads(mbytes)
    except (OSError, ValueError) as exc:
        raise qc.Stop("KIT-LOAD", f"{mpath}: {exc}")
    if hashlib.sha256(mbytes).hexdigest() != leg.manifest_sha256:
        raise qc.Stop("KIT-LOAD", f"{mpath} does not hash to the manifest the loader read")
    cells = []
    for c in leg.plan.cells:
        row = leg.rows(c.member_arm, c.corpus)[c.uid]
        if isinstance(row, ReachedRow):
            try:
                results = {n: row.raw(n) for n in schema.NAMES}
            except KeyError as exc:
                raise qc.Stop("KIT-LOAD", f"{c.uid}: the kit row has no results column {exc}")
            counters = {n: row.counters().raw(n) for n in row.counters().columns()}
            wall, conf = False, True
        elif isinstance(row, WalledRow):
            results, counters, wall, conf = {}, {}, True, bool(row.confirmed)
        else:
            raise qc.Stop("KIT-LOAD", f"{c.uid}: unknown kit row type {type(row).__name__}")
        cells.append(KitCell(c.problem_set, c.problem, c.base_label, c.label, c.member.code(), c.arm, c.uid, c.cell_id,
                             c.budget_facts, c.pair_key, wall, conf, results, counters))
    exc_uids = set(manifest.get("exception_cells", []))
    exc_ids = frozenset(c.cell_id for c in cells if c.uid in exc_uids)
    err_uids = frozenset(manifest.get("error_cells", [])) | frozenset(exc_uids)
    print(f"KIT leg={p.kit_leg} store={store} manifest_sha256={leg.manifest_sha256} cells={len(cells)} "
          f"reached={sum(not c.wall for c in cells)} governed={int(bool(lr.corpora_governed))}", flush=True)
    return Kit(p.kit_leg, str(leg_dir), manifest, leg.manifest_sha256, cells, exc_ids, frozenset(leg.relaxations), err_uids)


def kit_nulls(kit: Kit) -> None:
    """An empty value in a reached kit row's results or counters is rc 2 STATS-NULL (the kit writes an absent value as
    `null`; an empty one is never a value)."""
    for c in kit.cells:
        if c.wall:
            continue
        empty = [k for k, v in c.results.items() if v == ""] + [f"counters.{k}" for k, v in c.counters.items() if v == ""]
        if empty:
            raise qc.Stop("STATS-NULL", f"kit {c.uid}: column(s) {empty[:5]} carry an empty value")


def kit_count(p: Profile, kit: Kit, exp: dict[str, Cell]) -> None:
    """The kit leg plans exactly the expected cells, one each: arm, problem, base label, full label, member, budget facts."""
    seen: dict[str, KitCell] = {}
    for c in kit.cells:
        e = exp.get(c.problem)
        if c.arm != p.arm or e is None or c.problem in seen:
            raise qc.Stop("COUNT", f"kit leg {kit.leg_id}: planned cell {c.uid} is not one of the {len(exp)} expected cells "
                                   f"(arm {c.arm}, problem {c.problem}{', a second cell' if c.problem in seen else ''})")
        facts = "-1" if c.budget_facts is None else str(c.budget_facts)
        if (c.base_label, c.label, c.member, facts) != (e.base, e.label, p.kit_member, e.facts):
            raise qc.Stop("COUNT", f"kit leg {kit.leg_id}: {c.uid}: (base, label, member, facts) = "
                                   f"{(c.base_label, c.label, c.member, facts)} != expected {(e.base, e.label, p.kit_member, e.facts)}")
        seen[c.problem] = c
    if sorted(seen) != sorted(exp):
        raise qc.Stop("COUNT", f"kit leg {kit.leg_id}: plans {sorted(seen)}, expected {sorted(exp)}")


def binary_identity(p: Profile, side: I25, kit: Kit) -> dict:
    pv = side.sub.prov
    arm = (kit.manifest.get("arms") or {}).get(p.arm) or {}
    got = {"build_id": (pv.get("build_id"), arm.get("build_id")), "lane_sha256": (pv.get("binary_sha256"), arm.get("lane_sha256")),
           "hven_sha": (pv.get("hven_pin_sha"), arm.get("hven_sha"))}
    bad = {k: v for k, v in got.items() if not v[0] or v[0] != v[1]}
    if bad or pv.get("build_id") != BUILD:
        raise qc.Stop("BINARY", f"not the same binary: I-25 RUN.prov vs kit leg {kit.leg_id} MANIFEST arms.{p.arm}: "
                                + "; ".join(f"{k} {a!r} != {b!r}" for k, (a, b) in bad.items())
                                + ("" if pv.get("build_id") == BUILD else f"; build_id {pv.get('build_id')} != {BUILD}"))
    print(f"BINARY same build {BUILD}: lane_sha256 {pv.get('binary_sha256')} hven_sha {pv.get('hven_pin_sha')} (I-25 RUN.prov = "
          f"kit leg {kit.leg_id} manifest arms.{p.arm})", flush=True)
    return {k: v[0] for k, v in got.items()}


# ------------------------------------------------------------------------------------------------ ROW-MAP, exclusions, measures
def frozen_condition() -> tuple[list[str], int, frozenset]:
    """round.toml through the kit loader: RUNNER-NLP5's exclude_columns verbatim and min_population (the kit's own
    hvb.stats.rules.min_population: the declared value, else the frozen default 1), and the round's `[exclude]` cells
    (row_identity.py:92-93 builds its exclusion set the same way).  Nothing here is hard-coded."""
    from hvb.config.load import load_round
    from hvb.errors import HvbError, Refusal
    from hvb.stats import rules
    try:
        lr = load_round(ROUND_TOML)
    except HvbError as exc:
        raise qc.Stop("STATS-PARAM", f"{ROUND_TOML}: {exc.message}")
    conds = [c for c in lr.round.condition if c.id == CONDITION]
    if len(conds) != 1 or conds[0].test != "row_identity":
        raise qc.Stop("STATS-PARAM", f"round.toml: need exactly one row_identity condition {CONDITION}")
    params = conds[0].params
    ex = list(params.get("exclude_columns", []))
    if len(set(ex)) != len(ex) or EXTRA_EXCLUDE in ex:
        raise qc.Stop("STATS-PARAM", f"{CONDITION} exclude_columns {ex}: duplicates, or `{EXTRA_EXCLUDE}` already in it")
    try:
        minimum = rules.min_population(params)
    except Refusal as exc:
        raise qc.Stop("STATS-PARAM", f"{CONDITION}: {exc.message}")
    excl = frozenset(lr.round.exclude.cells) if lr.round.exclude is not None else frozenset()
    return ex, minimum, excl


def cell_key(kc: "KitCell") -> str:
    """The kit's cell key of a planned cell: its pair key without the member part (row_identity.py:166-167)."""
    return kc.pair_key.rsplit("/", 1)[0]


def split_excluded(pairs, excl: frozenset):
    """(kept pairs, excluded pairs): a pair whose kit cell's cell key is in the round's `[exclude]` (row_identity.py:168-169,
    :231-232: the kit cell and the `.row` that joins it)."""
    kept = [x for x in pairs if cell_key(x[2]) not in excl]
    gone = [x for x in pairs if cell_key(x[2]) in excl]
    return kept, gone


def rowmap_pin() -> str:
    try:
        return qc.self_check(ROWMAP_REL, str(ROWMAP), LEG, instr=INSTR)
    except qc.Stop as s:
        raise qc.Stop("ROW-MAP", f"pin: {s.msg}")


def canonical(kit: Kit) -> tuple[set, bool]:
    from hvb.schema import columns as schema
    reached = [c for c in kit.cells if not c.wall]
    union: list[str] = []
    for c in reached:
        for n in c.counters:
            if n not in union:
                union.append(n)
    bad = [c.uid for c in reached if set(c.counters) != set(union)]
    if bad:
        raise qc.Stop("SCHEMA-COUNTERS", f"kit rows do not carry one counters column set: {bad[:3]}")
    return set(schema.NAMES) | {f"counters.{n}" for n in union}, bool(reached)


def read_rowmap() -> list[tuple[str, str]]:
    from hvb.errors import HvbError
    from hvb.store.artifact import parse_rowmap
    try:
        return list(parse_rowmap(ROWMAP.read_bytes(), str(ROWMAP)))
    except (OSError, HvbError) as exc:
        raise qc.Stop("ROW-MAP", f"{ROWMAP}: {getattr(exc, 'message', exc)}")


def rowmap_rules(rowmap, canon: set, counters_known: bool, frozen: list[str]) -> None:
    """ROW-MAP is a bijection on the compared surface (canonical - frozen exclude_columns - traced); `traced` has exactly one
    source (the control's); no target is a frozen exclude column; keys = COLUMNS-QB-row.txt exactly."""
    from hvb.store.artifact import ROW_NONE
    def is_canon(col):
        return col in canon or (not counters_known and col.startswith("counters."))
    msgs = []
    keys = [k for k, _t in rowmap]
    cols = [l.strip() for l in open(qc.COLUMNS) if l.strip()]
    if len(set(keys)) != len(keys):
        msgs.append(f"a key listed twice ({sorted({k for k in keys if keys.count(k) > 1})[:3]})")
    if set(keys) != set(cols):
        msgs.append(f"keys != COLUMNS-QB-row.txt (missing {sorted(set(cols) - set(keys))[:3]}, extra {sorted(set(keys) - set(cols))[:3]})")
    for e in frozen:
        if not is_canon(e):
            msgs.append(f"exclude_columns names {e!r}, no canonical column")
    sources: dict[str, list[str]] = {}
    for k, t in rowmap:
        if t == ROW_NONE:
            continue
        if t in frozen:
            msgs.append(f"key {k} -> {t}, a frozen exclude column (must be none)")
        elif not is_canon(t):
            msgs.append(f"key {k} -> {t!r}, neither a canonical column nor none")
        else:
            sources.setdefault(t, []).append(k)
    if counters_known:
        if len(sources.get(EXTRA_EXCLUDE, [])) != 1:
            msgs.append(f"`{EXTRA_EXCLUDE}` has {len(sources.get(EXTRA_EXCLUDE, []))} source keys (the control needs exactly 1)")
        for col in sorted(canon - set(frozen) - {EXTRA_EXCLUDE}):
            n = len(sources.get(col, []))
            if n != 1:
                msgs.append(f"compared column {col} has {n} source keys")
    if msgs:
        raise qc.Stop("ROW-MAP", f"{ROWMAP_REL}: " + "; ".join(msgs[:8]) + (f"; ... ({len(msgs)} problems)" if len(msgs) > 8 else ""))


def measure_gate():
    """qpdcore's R-MEASURE (unchanged) pointed at the corpus harness (the I-25 sub-run's harness), as nlp5_lane_check does."""
    saved = (qc.HARNESS, qc.HARNESS_SHA)
    qc.HARNESS, qc.HARNESS_SHA = HARNESS_COR, HARNESS_COR_SHA
    try:
        agree, mkeys = qc.measures_agree()
    finally:
        qc.HARNESS, qc.HARNESS_SHA = saved
    print(f"R-MEASURE harness={HARNESS_COR} sha={HARNESS_COR_SHA}", flush=True)
    return agree, mkeys


def measure_set_check(rowmap, mkeys, compared: set) -> set:
    from hvb.schema import columns as schema
    from hvb.schema.side_columns import MEASURE_COLUMNS
    tmap = dict(rowmap)
    ours = {tmap.get(k) for k in mkeys} & compared
    kits = {c for c in compared if (c in schema.NAMES and schema.KLASS_OF[c] == "measure")
            or (c.startswith("counters.") and c[9:] in MEASURE_COLUMNS)}
    if ours != kits:
        raise qc.Stop("R-MEASURE", f"the harness measure keys map to {sorted(ours)} on the compared surface, the kit's measure "
                                   f"columns there are {sorted(kits)}")
    return kits


# ------------------------------------------------------------------------------------------------ join, R-ERR, R-WALL, compare
def join(side: I25, kit: Kit) -> list[tuple[tuple, str, KitCell]]:
    """(problem, base label, member) one-to-one; the echo's full label = the kit cell's planned label (COUNT)."""
    sub = side.sub
    rk: dict[tuple, str] = {}
    for n in sorted(sub.rows):
        kv = sub.rows[n][1]
        k = (kv.get("problem"), (kv.get("options_label") or "").split("+", 1)[0], kit_code(sub.member(n)))
        if k in rk:
            raise qc.Stop("COUNT", f"two .row files join {k}: {rk[k]} and {n}")
        rk[k] = n
    kk: dict[tuple, KitCell] = {}
    for c in kit.cells:
        k = (c.problem, c.base_label, c.member)
        if k in kk:
            raise qc.Stop("COUNT", f"two kit cells join {k}")
        kk[k] = c
    if set(rk) != set(kk):
        raise qc.Stop("COUNT", f"the join is not one-to-one: .row only {sorted(set(rk) - set(kk))}, kit only {sorted(set(kk) - set(rk))}")
    out = []
    for k in sorted(rk):
        lab = sub.rows[rk[k]][1].get("options_label")
        if lab != kk[k].label:
            raise qc.Stop("COUNT", f"{rk[k]}.row: echo label {lab!r} != the kit cell's planned label {kk[k].label!r}")
        out.append((k, rk[k], kk[k]))
    return out


def kit_r_err(kit: Kit, cells) -> None:
    """R-ERR on the kept kit cells: a HARNESS failure is refused, a SOLVER failure compared (C785 R3).  A harness failure is a
    cell in the manifest's error_cells / exception_cells (journal.py:136-139) or a row the kit's row_class (reading.py:67-82)
    classes EXCEPTION, HARNESS_ERROR or VOID (rc 1); INVALID is rc 2.  outcome `error` on a REACHED row is the lane's own
    outcome of a solve that ended in a solver failure (hven_bench_cell.cpp:166-184): compared like any other row."""
    from hvb.store.reading import row_class
    errs, bad, solver = [], [], 0
    for c in cells:
        if c.wall:
            continue
        cls = row_class(c.results, kit.exception_cell_ids)
        if cls == "INVALID":
            bad.append(f"{c.uid}: INVALID (outcome {c.results.get('outcome')!r}, status {c.results.get('status')!r})")
        elif cls in ("EXCEPTION", "HARNESS_ERROR", "VOID", "WALLED") or c.uid in kit.harness_error_uids:
            errs.append(f"{c.uid}: {cls if cls != 'REACHED' else 'ERROR-CELL'} (outcome {c.results.get('outcome')}, "
                        f"status {c.results.get('status')})")
        elif c.results.get("outcome") == "error":
            solver += 1
    reached = sum(not c.wall for c in cells)
    print(f"R-ERR kit leg {kit.leg_id}: kept rows {len(cells)} reached {reached} walls {sum(c.wall for c in cells)} "
          f"harness errors {len(errs) + len(bad)} solver failures (compared) {solver}", flush=True)
    if bad:
        raise qc.Stop("R-ERR", "kit: " + "; ".join(bad[:3]))
    if errs and len(errs) == reached:                  # as qpdcore.r_err: 100% error rows is rc 2
        raise qc.Stop("R-ERR", f"kit: 100% of reached rows are error rows ({len(errs)}): " + "; ".join(errs[:3]))
    if errs:
        raise qc.Stop("R-ERR", "kit: " + "; ".join(errs[:3]), rc=1)


def kstr(k) -> str:
    return "/".join(k)


def walls(pairs, cls) -> tuple[list, list, list]:
    both, nr, one = [], [], []
    for k, name, kc in pairs:
        rw, kw = cls[name] == "wall", kc.wall
        if not rw and not kw:
            both.append((k, name, kc))
        elif rw and kw:
            nr.append(f"NOT-REACHED {kstr(k)}{'' if kc.confirmed else ' unconfirmed=kit'}")
        elif kw:
            if not kc.confirmed:
                raise qc.Stop("WALL-UNCONFIRMED", f"{kstr(k)}: the kit's wall is not confirmed by a solo re-run while the .row "
                                                  f"reached (row_identity.py:253-256)")
            one.append(f"ONE-WALL {kstr(k)} walled=kit")
        else:
            one.append(f"ONE-WALL {kstr(k)} walled=rows")
    return both, nr, one


def kit_value(kc: KitCell, col: str) -> str:
    return kc.counters[col[9:]] if col.startswith("counters.") else kc.results[col]


def compare(both, side: I25, rowmap, compared: set, measures: set, agree) -> list[str]:
    pairs = [(t, k) for k, t in rowmap if t in compared]
    diffs = []
    for k, name, kc in both:
        kv = side.sub.rows[name][1]
        for col, key in sorted(pairs):
            if key not in kv or kv[key] == "":
                raise qc.Stop("STATS-NULL", f"{name}.row carries no value for {key} (source of {col}): absent is never 0")
            rv, xv = kv[key], kit_value(kc, col)
            if not (agree(rv, xv) if col in measures else rv == xv):
                diffs.append(f"DIFF {kstr(k)} {col} {rv} != {xv}")
    return diffs


def traced_control(kept, side: I25, rowmap) -> list[str]:
    """The control of the one extra exclusion, on the kept cells (the only cells whose columns are compared)."""
    srcs = [k for k, t in rowmap if t == EXTRA_EXCLUDE]
    out = []
    for _k, n, _kc in sorted(kept, key=lambda x: x[1]):
        kv = side.sub.rows[n][1]
        if side.cls.get(n) == "reached" or any(s in kv for s in srcs):
            for s in srcs:
                if kv.get(s) != "1":
                    out.append(f"TRACED {n}.row {s}={kv.get(s)!r} (I-25 always traces: must be 1)")
    for _k, _n, c in kept:
        if not c.wall and c.results.get(EXTRA_EXCLUDE) != "0":
            out.append(f"TRACED kit {c.uid} traced={c.results.get(EXTRA_EXCLUDE)!r} (the kit never traces: must be 0)")
    return out


# ------------------------------------------------------------------------------------------------ bindings
def bindings(kit_leg_dir: str, kit_leg: str, rows_dir: str) -> dict:
    mpath = os.path.join(kit_leg_dir, "MANIFEST.json")
    try:
        m = json.loads(Path(mpath).read_bytes())
        files = {rel: sha(os.path.join(kit_leg_dir, rel)) for rel in sorted(m.get("files", {}))}
        i25 = i25_files(rows_dir)
    except (OSError, ValueError) as exc:
        raise qc.Stop("STALE", f"an input cannot be read: {exc}")
    return {"kit": {"leg": kit_leg, "manifest": os.path.abspath(mpath), "manifest_sha256": sha(mpath), "files": files},
            "i25": {"path": os.path.abspath(rows_dir), "files": i25}}


def declared_rows(hvb_data: str) -> str:
    return os.path.join(hvb_data, *ROWS_DECLARED)


# ------------------------------------------------------------------------------------------------ the check
def run(p: Profile, rows_dir: str, hvb_data: str, kit_root: str, *, holdout: bool = True):
    """The check as every governed entry point calls it (check, verify): no hook can be passed (C785 R5)."""
    return _run(p, rows_dir, hvb_data, kit_root, holdout=holdout, kit_hook=None)


def run_rehearsal(p: Profile, rows_dir: str, hvb_data: str, kit_root: str, *, holdout: bool = True, kit_hook=None):
    """The rehearsal seam: `kit_hook`, a function applied to the loaded Kit before any rule reads it, is accepted ONLY in the
    rehearsal profile (C785 R5); the governed profile is refused rc 2 HOOK."""
    if p.mode != "rehearsal":
        raise qc.Stop("HOOK", f"a kit hook is refused in mode {p.mode}: only the rehearsal profile takes one")
    return _run(p, rows_dir, hvb_data, kit_root, holdout=holdout, kit_hook=kit_hook)


def _run(p: Profile, rows_dir: str, hvb_data: str, kit_root: str, *, holdout: bool, kit_hook):
    """(rc, counts, lines, token, values, inputs)."""
    if kit_hook is not None and p.mode != "rehearsal":
        raise qc.Stop("HOOK", f"a kit hook is refused in mode {p.mode}: only the rehearsal profile takes one")
    counts = {"cells": p.cells, "excluded_cells": 0, "compared_cells": 0, "differing_cells": 0, "differences": 0,
              "one_side_walls": 0, "both_walls": 0, "traced_violations": 0}
    values: dict = {}
    if not os.path.isdir(rows_dir):
        raise qc.Stop("R-PROV", f"I-25 sub-run {rows_dir} does not exist")
    try:
        before_i25 = i25_files(rows_dir)
    except OSError as exc:
        raise qc.Stop("STALE", f"an input cannot be read: {exc}")
    exp = expected_cells(p)
    side = i25_load(p, rows_dir, kit_root, hvb_data)
    i25_nulls(side)
    i25_count(p, side, exp)
    if holdout:
        i25_holdout(p, side)
    i25_rows(side)
    kit = kit_load(p)
    if kit_hook:
        kit = kit_hook(kit)
    before = bindings(kit.leg_dir, kit.leg_id, rows_dir)
    if before["kit"]["manifest_sha256"] != kit.manifest_sha256 or before["i25"]["files"] != before_i25:
        raise qc.Stop("STALE", "an input changed while it was read (the kit leg's MANIFEST.json, or the I-25 sub-run)")
    kit_count(p, kit, exp)
    kit_nulls(kit)
    values["binary"] = binary_identity(p, side, kit)
    values["rowmap_blob"] = rowmap_pin()
    values["rowmap_sha256"] = sha(ROWMAP)
    frozen, minimum, excl = frozen_condition()
    values["exclude_columns"] = frozen + [EXTRA_EXCLUDE]
    values["min_population"] = minimum
    canon, known = canonical(kit)
    rowmap = read_rowmap()
    rowmap_rules(rowmap, canon, known, frozen)
    compared = canon - set(frozen) - {EXTRA_EXCLUDE}
    agree, mkeys = measure_gate()
    measures = measure_set_check(rowmap, mkeys, compared)
    print(f"SURFACE canonical={len(canon)} compared={len(compared)} excluded={len(frozen)}+{EXTRA_EXCLUDE} measures={len(measures)}",
          flush=True)
    pairs = join(side, kit)
    kept, gone = split_excluded(pairs, excl)
    values["excluded_cells"] = sorted(cell_key(kc) for _k, _n, kc in gone)
    ex_lines = [f"EXCLUDED {kstr(k)} ({name}.row; round.toml [exclude] {cell_key(kc)}): read and structurally checked, "
                f"not compared" for k, name, kc in gone]
    kept_names = {n for _k, n, _kc in kept}
    view = types.SimpleNamespace(path=side.sub.path, timeouts=side.sub.timeouts,
                                 rows={n: v for n, v in side.sub.rows.items() if n in kept_names})
    side.cls = qc.r_err(view)
    qc.rel_cnt(view, side.cls)
    kit_r_err(kit, [kc for _k, _n, kc in kept])
    both, nr, one = walls(kept, side.cls)
    diffs = compare(both, side, rowmap, compared, measures, agree)
    tr = traced_control(kept, side, rowmap)
    after = bindings(kit.leg_dir, kit.leg_id, rows_dir)
    if after != before:
        raise qc.Stop("STALE", "an input changed during the check")
    counts.update(excluded_cells=len(gone), compared_cells=len(both), differing_cells=len({d.split()[1] for d in diffs}),
                  differences=len(diffs), one_side_walls=len(one), both_walls=len(nr), traced_violations=len(tr))
    lines = ex_lines + nr + one + diffs + tr
    found = bool(diffs or one or tr)
    if not found and len(both) < minimum:
        lines.append(f"NONVAC compared_cells={len(both)} < min_population={minimum}")
    rc = 1 if found else (3 if len(both) < minimum else 0)
    if rc == 0:
        lines.append(f"SAME {len(both)} cells x {len(compared)} columns (min_population {minimum}; {len(gone)} excluded, "
                     f"{len(nr)} not reached); traced 1 (I-25) / 0 (kit) on every reached kept row")
    return rc, counts, lines, "", values, after


def write_source(out: Path, doc: dict) -> str:
    out.write_text(json.dumps(doc, sort_keys=True, indent=1) + "\n")
    return sha(out)


def evaluate(p: Profile, rows_dir: str, hvb_data: str, kit_root: str):
    """The check, fail-closed, as check and verify both run it: (rc, counts, lines, token, values, inputs, config_sha256)."""
    values: dict = {}
    inputs: dict = {}
    try:
        rc, counts, lines, tok, values, inputs = run(p, rows_dir, hvb_data, kit_root)
    except qc.Stop as s:
        rc, counts, lines, tok = (s.rc or 2), {"cells": p.cells, "compared_cells": 0}, [f"{s.token} {s.msg}"], s.token
    except Exception as exc:                          # fail-closed: anything unforeseen is a refusal, never a pass
        rc, counts, lines, tok = 2, {"cells": p.cells, "compared_cells": 0}, [f"ERROR {type(exc).__name__}: {exc}"], "ERROR"
    from hvb.config.load import load_round
    try:
        cfg = load_round(ROUND_TOML).config_sha256
    except Exception as exc:
        cfg = ""
        lines = lines + [f"CONFIG cannot load {ROUND_TOML}: {exc}"]
        if rc == 0:
            rc, tok = 2, "CONFIG"
    return int(rc), counts, lines, tok, values, inputs, cfg


def make_doc(p: Profile, info: dict, rc: int, counts: dict, lines: list, tok: str, values: dict, inputs: dict, cfg: str,
             utc: str) -> dict:
    """The canonical result document (SOURCE.json); verify rebuilds it from its own re-run and requires equality except
    NONSEMANTIC."""
    doc = {"format": FORMAT, "rc": int(rc), "counts": {k: int(v) for k, v in counts.items()}, "lines": list(lines),
           "values": {"instrument": SELF_REL, "instrument_blob": info["blob"], "core_blob": info["core_blob"],
                      "kit_tree": info["kit_tree"], "config_sha256": cfg, "mode": p.mode,
                      "params": p.params(), "token": tok or "", "build": BUILD, "utc": utc, **values},
           "inputs": inputs}
    return json.loads(json.dumps(doc, sort_keys=True))


def cmd_check(a, argv) -> int:
    p = REHEARSAL if a.rehearsal else GOVERNED
    hvb_data = os.environ.get("HVB_DATA", "")
    out = Path(a.out)
    if out.exists():
        print(f"RESULT runner_nlp5_check rc=2 EXISTS {out} {mode_tag(p)}")
        return 2
    try:
        if a.rehearsal != bool(a.rows):
            raise qc.Stop("ARGS", "--rows is required with --rehearsal and refused without it (the governed sub-run is declared)")
        info = qc.start(SELF_REL, SELF_PATH, argv, leg=LEG)
    except qc.Stop as s:
        print(f"{s.token} {s.msg}")
        print(f"RESULT runner_nlp5_check rc=2 {s.token} {mode_tag(p)} (no SOURCE.json written)")
        return 2
    rows_dir = a.rows if a.rehearsal else declared_rows(hvb_data)
    print(f"MODE {mode_tag(p)} params={json.dumps(p.params(), sort_keys=True)} rows={os.path.abspath(rows_dir)}", flush=True)
    rc, counts, lines, tok, values, inputs, cfg = evaluate(p, rows_dir, hvb_data, info["kit_root"])
    for ln in lines:
        print(ln)
    doc = make_doc(p, info, rc, counts, lines, tok, values, inputs, cfg, qc.utcnow())
    s256 = write_source(out, doc)
    print(f"RUNNER-NLP5 rc={rc} counts={doc['counts']} out={out} sha256={s256}")
    print(f"RESULT runner_nlp5_check rc={rc}{' ' + tok if tok else ''} {mode_tag(p)} compared_cells={counts.get('compared_cells', 0)} "
          f"excluded={counts.get('excluded_cells', 0)} of {p.cells}")
    return int(rc)


def _flat(x, pre=""):
    if isinstance(x, dict):
        out = {}
        for k in x:
            out.update(_flat(x[k], f"{pre}.{k}" if pre else str(k)))
        return out
    return {pre: json.dumps(x, sort_keys=True)}


def record_diff(rec: dict, doc: dict) -> list[str]:
    """The paths at which the committed record and the re-run's document differ, NONSEMANTIC excepted."""
    a, b = _flat(rec), _flat(doc)
    return sorted(k for k in set(a) | set(b) if k not in NONSEMANTIC and a.get(k) != b.get(k))


def verify(path: str, hvb_data: str, info: dict) -> list[str]:
    """Returns the problems of a recorded result (empty = verified).  Early, named checks of the record against the live tree,
    then the governed check RE-RUN on the live declared inputs (C785 R1): rc 0 required, and the record must equal the
    re-run's canonical document except NONSEMANTIC."""
    from hvb.config.load import kit_root, load_round
    from hvb.data.paths import store_root
    from hvb.guard.self import kit_identity
    try:
        d = json.loads(Path(path).read_bytes())
        v, c, inp = d["values"], d["counts"], d["inputs"]
    except (OSError, ValueError, KeyError, TypeError) as exc:
        return [f"VERIFY-READ {path}: {type(exc).__name__}: {exc}"]
    bad = []
    if d.get("format") != FORMAT:
        bad.append(f"FORMAT {d.get('format')!r}")
    if v.get("mode") != "governed" or v.get("params") != GOVERNED.params():
        bad.append(f"MODE the result is mode {v.get('mode')!r} with params {v.get('params')}: not the governed check")
    if d.get("rc") != 0 or c.get("cells") != GOVERNED.cells:
        bad.append(f"RC rc={d.get('rc')} cells={c.get('cells')} (need rc 0 over the {GOVERNED.cells} governed cells)")
    if v.get("instrument_blob") != qc.git_blob(SELF_PATH) or v.get("core_blob") != qc.git_blob(qc.__file__):
        bad.append("BLOB the recorded instrument / core blob is not the live one")
    try:
        rb = rowmap_pin()
        if v.get("rowmap_blob") != rb:
            bad.append(f"BLOB recorded ROW-MAP blob {v.get('rowmap_blob')} != live {rb}")
    except qc.Stop as s:
        bad.append(f"ROW-MAP {s.msg}")
    lr = load_round(ROUND_TOML)
    if v.get("config_sha256") != lr.config_sha256:
        bad.append(f"CONFIG recorded {v.get('config_sha256')} != live {lr.config_sha256}")
    if v.get("kit_tree") != kit_identity(kit_root()).tree:
        bad.append("KIT recorded kit tree is not the live one")
    leg_dir = os.path.join(str(store_root(lr.round.round.id)), "legs", GOVERNED.kit_leg)
    rows = declared_rows(hvb_data)
    if (inp.get("kit") or {}).get("manifest") != os.path.abspath(os.path.join(leg_dir, "MANIFEST.json")) or \
       (inp.get("i25") or {}).get("path") != os.path.abspath(rows):
        bad.append(f"LOCATION recorded inputs {(inp.get('kit') or {}).get('manifest')} / {(inp.get('i25') or {}).get('path')} are "
                   f"not the declared {leg_dir}/MANIFEST.json / {rows}")
    try:
        live = bindings(leg_dir, GOVERNED.kit_leg, rows)
        if live != inp:
            diff = [k for k in ("kit", "i25") if live.get(k) != inp.get(k)]
            bad.append(f"STALE the inputs on disk differ from the recorded hashes ({', '.join(diff)})")
    except qc.Stop as s:
        bad.append(f"STALE {s.msg}")
    # ---- the re-run (the comparison itself, never trusted from the record)
    print(f"RERUN the governed check on the live declared inputs {rows} and {leg_dir}", flush=True)
    rc2, counts2, lines2, tok2, values2, inputs2, cfg2 = evaluate(GOVERNED, rows, hvb_data, info["kit_root"])
    for ln in lines2:
        print(f"RERUN | {ln}")
    if rc2 != 0:
        bad.append(f"RERUN the governed check re-run on the live declared inputs gives rc {rc2}{' ' + tok2 if tok2 else ''}: "
                   f"{(lines2 or [''])[0][:160]}")
    doc2 = make_doc(GOVERNED, info, rc2, counts2, lines2, tok2, values2, inputs2, cfg2, v.get("utc", ""))
    dif = record_diff(d, doc2)
    if dif:
        bad.append(f"RECORD the committed record differs from the re-run's document at {len(dif)} field(s): {dif[:8]}")
    else:
        print(f"RERUN record equal to the re-run's document (non-semantic fields excepted: {list(NONSEMANTIC)}); "
              f"compared_cells={counts2.get('compared_cells')} excluded={counts2.get('excluded_cells')}", flush=True)
    return bad


def cmd_verify(a, argv) -> int:
    hvb_data = os.environ.get("HVB_DATA", "")
    try:
        info = qc.start(SELF_REL, SELF_PATH, argv, leg=LEG)
    except qc.Stop as s:
        print(f"{s.token} {s.msg}")
        print(f"RESULT runner_nlp5_check verify rc=2 {s.token}")
        return 2
    try:
        bad = verify(a.source, hvb_data, info)
    except Exception as exc:                          # fail-closed
        bad = [f"ERROR {type(exc).__name__}: {exc}"]
    for b in bad:
        print(f"VERIFY-FAIL {b}")
    if bad:
        print(f"RESULT runner_nlp5_check verify rc=2 {bad[0].split()[0]}")
        return 2
    print(f"RUNNER-VERIFY ok {a.source} sha256={sha(a.source)}: governed, rc 0, re-run rc 0 on the live inputs, record = "
          f"re-run except {','.join(NONSEMANTIC)}")
    print("RESULT runner_nlp5_check verify rc=0")
    return 0


def main(argv) -> int:
    ap = argparse.ArgumentParser(prog="runner_nlp5_check.py")
    sp = ap.add_subparsers(dest="cmd")
    c = sp.add_parser("check")
    c.add_argument("--out", required=True)
    c.add_argument("--rehearsal", action="store_true")
    c.add_argument("--rows")
    v = sp.add_parser("verify")
    v.add_argument("source")
    try:
        a = ap.parse_args(argv[1:])
    except SystemExit:
        print("RESULT runner_nlp5_check rc=2 ARGS")
        return 2
    if a.cmd == "check":
        return cmd_check(a, argv[1:])
    if a.cmd == "verify":
        return cmd_verify(a, argv[1:])
    print("RESULT runner_nlp5_check rc=2 ARGS (check | verify)")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
