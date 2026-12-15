#!/usr/bin/env python3
# Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
# (see LICENSE).
"""header_docs_no_loss.py BASE [--json DOCS_JSON] [--reference FILE] -- the proof that moving the
option structs' member comments into the option tables lost nothing.

Run once, in the commit that migrates a table's header text into its rows (the output goes in the
commit message). It reads, at git revision BASE (the commit before the migration):
  - every option table `#define HVEN_*_FIELDS(X...)` in include/hven/detail/**/*_fields.h, its
    `X(member, ...)` rows and their doc literals (the old one-line summaries), and the struct each
    table lists (the `owner = "..."` of the walker that expands it);
  - each struct's definition, found by `^struct <Name> {` in include/hven/**/*.h, and for every
    row's member the contiguous `///` block directly above its declaration.
Then, for every member, after normalizing whitespace, BOTH the old comment and the old summary
must be contained in:
  - the member's doc text in the working tree's table (its row's literals, concatenated);
  - the member's `///` block in the working tree's header (the generated comment);
  - with --json, the member's entry in `hven_options_reference --header-docs` output;
  - with --reference, at least one row of the generated options reference whose option name is
    the member or ends in `.member` (`<br><br>` and `\\|` read back as a space and `|`); a member
    with no row (the `experimental` container) is looked for on the whole page.
This script shares no code with the migration or with scripts/sync_header_docs.py. Exit 0 when
nothing was lost, 1 otherwise (each loss listed), 2 on an input it cannot read.

header_docs_no_loss.py BASE --counters [--json DOCS_JSON] [--reference FILE] -- the same proof for
the counter structs of include/hven/core/solver_counters.h (design section 8.1, step 8). At BASE it
reads every data member of every counter struct that is not itself a counter group, the member's
own `///` block (a member declared on the line directly after another, with no comment of its own,
shares that member's block), its trailing `//` comment, and every `//` group comment that covers
it. A group comment covers the members after it up to the next `//` block, a member function, the
struct's end, or the first blank line after a declaration -- except the blocks in GROUP_EXTENT,
whose own text states which members they cover. Lines made only of `-`/`=` are decoration and are
not text. The old text is normalized by the declared renames and rewordings (NAME_MAP, REWORDED,
the diagnostics-path rule in `normalize`) and must then be contained, member by member, in the
working tree's table row, its generated `///` block, the --json entry and the member's entry in
the --reference page (found by its anchor).
"""

import glob
import json
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def git_show(rev, path):
    return subprocess.run(
        ["git", "-C", REPO, "show", f"{rev}:{path}"], check=True, capture_output=True, text=True
    ).stdout


def git_ls(rev, pattern):
    out = subprocess.run(
        ["git", "-C", REPO, "ls-tree", "-r", "--name-only", rev, "include/hven"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.split()
    return [p for p in out if re.fullmatch(pattern, p)]


def norm(s):
    return " ".join(s.split())


def literals(text):
    """Concatenated C string literals of text, unescaped."""
    out = []
    for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', text):
        i = 0
        while i < len(lit):
            if lit[i] == "\\":
                out.append({"n": "\n", "t": "\t", "\\": "\\", '"': '"'}[lit[i + 1]])
                i += 2
            else:
                out.append(lit[i])
                i += 1
    return "".join(out)


def tables(fields_text):
    """{struct: {member: summary-or-doc}} from one fields header's text."""
    flat = re.sub(r"\\\n", "\n", fields_text)
    bodies = {}
    for m in re.finditer(r"^#define (HVEN_\w+_FIELDS)\(X(?:, G)?\)\s*\n(.*?)(?=\n\s*\n|\n#|\n//)",
                         flat, re.M | re.S):
        rows = {}
        parts = re.split(r"^\s*(?=[XG]\()", m.group(2), flags=re.M)
        for part in parts:
            part = part.strip()
            if not part.startswith("X("):
                continue
            member = re.match(r"X\((\w+)", part).group(1)
            # The doc is the last argument: the literals after the range argument. The range's own
            # literal (r_text("...")) sits inside parentheses before the second top-level comma.
            depth, commas, k = 0, 0, 2
            while k < len(part):
                c = part[k]
                if c == '"':
                    k += 1
                    while part[k] != '"':
                        k += 2 if part[k] == "\\" else 1
                elif c in "([":
                    depth += 1
                elif c in ")]":
                    depth -= 1
                elif c == "," and depth == 0:
                    commas += 1
                    if commas == 2:
                        break
                k += 1
            rows[member] = literals(part[k + 1 :])
        bodies[m.group(1)] = rows
    owners = {}
    for m in re.finditer(r'owner = "(\w+)";(.*?)\n}', flat, re.S):
        used = re.search(r"(HVEN_\w+_FIELDS)\(X", m.group(2))
        if used:
            owners[m.group(1)] = bodies[used.group(1)]
    return owners


def struct_comments(header_text, struct, members):
    """{member: comment text} for the struct's members (the `///` block above each declaration)."""
    lines = header_text.split("\n")
    starts = [i for i, ln in enumerate(lines) if re.match(r"^struct " + struct + r"\s*\{", ln)]
    if len(starts) != 1:
        return None
    s = starts[0]
    e = next(i for i in range(s, len(lines)) if lines[i].startswith("};"))
    out = {}
    for member in members:
        decl = [
            i
            for i in range(s + 1, e)
            if not lines[i].lstrip().startswith("//")
            and re.search(r"\b" + member + r"\s*(=|\{|;)", lines[i].split("//")[0])
        ]
        if not decl:
            out[member] = None
            continue
        k = decl[0] - 1
        block = []
        while k > s and lines[k].lstrip().startswith("///"):
            block.insert(0, re.sub(r"^\s*/// ?", "", lines[k]))
            k -= 1
        out[member] = "\n".join(block)
    return out


def struct_headers(rev_or_none, names):
    found = {}
    paths = (
        git_ls(rev_or_none, r"include/hven/.*\.h")
        if rev_or_none
        else [os.path.relpath(p, REPO) for p in glob.glob(f"{REPO}/include/hven/**/*.h", recursive=True)]
    )
    for p in paths:
        text = git_show(rev_or_none, p) if rev_or_none else open(f"{REPO}/{p}").read()
        for n in names:
            if re.search(r"^struct " + n + r"\s*\{", text, re.M):
                found.setdefault(n, []).append((p, text))
    return found


def reference_rows(path):
    """(rows: [(option name, normalized row)], the whole page normalized)."""
    rows = []
    text = open(path, encoding="utf-8").read()
    for ln in text.split("\n"):
        m = re.match(r"^\| `([^`]+)` \|", ln)
        if m:
            rows.append((m.group(1), norm(ln.replace("<br><br>", " ").replace("\\|", "|"))))
    return rows, norm(text.replace("<br><br>", " ").replace("\\|", "|"))


# ---- counters (step 8) --------------------------------------------------------------------------

COUNTERS_HEADER = "include/hven/core/solver_counters.h"

# The working tree's counter tables: macro -> (struct, reference anchor of its entries).
NEW_TABLES = {
    "HVEN_IPM_COUNTERS_FIELDS": ("IpmCounters", "ipm-"),
    "HVEN_SQP_COUNTERS_FIELDS": ("SqpCounters", "sqp-"),
    "HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS": ("SqpDiagnosticCounters", "sqp-diagnostics."),
    "HVEN_SSN_COUNTERS_FIELDS": ("SsnCounters", "sqp-diagnostics.ssn."),
    "HVEN_IPQP_COUNTERS_FIELDS": ("IpqpCounters", "sqp-diagnostics.ipqp."),
    "HVEN_QPD_COUNTERS_FIELDS": ("QpdCounters", "sqp-diagnostics.qpd."),
    "HVEN_QP_COUNTERS_FIELDS": ("QpCounters", "qp-"),
    "HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS": ("QpDiagnosticCounters", "qp-diagnostics."),
    "HVEN_WITNESS_COUNTERS_FIELDS": ("StationarityWitnessCounters", "sqp-qp-diagnostics.witness."),
    "HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS": (
        "TerminalCertificateCounters", "sqp-qp-diagnostics.terminal_certificate."),
}

# The group comments whose own text states their extent (a count, a named partition, a group named
# for one option): first words of the block -> the members it covers. A (struct, member) entry is
# a member of another struct (the core/diagnostics split moved it). Every other block follows the
# blank-line rule in the docstring.
GROUP_EXTENT = {
    "The working-set walk counters (eleven": ["ws_adds", "ws_drops", "shift_adds",
        "degenerate_steps", "degenerate_run_max", "ws_adds_bound", "ws_drops_bound",
        "distinct_ineq_added", "distinct_bound_added", "drop_ties", "ratio_ties"],
    "The six fields that make the above traceable": ["ws_adds_bound", "ws_drops_bound",
        "distinct_ineq_added", "distinct_bound_added", "drop_ties", "ratio_ties"],
    "(walk_engine.h, refine_terminal_mu_free)": ["terminal_mu_refines",
        "terminal_mu_refine_rescues", "terminal_polish_solves", "terminal_polish_rejected",
        "terminal_polish_adopted"],
    "The tier-3 STABLE-FACE refinement": ["ssn_refinements", "ssn_refine_refused"],
    "INSTRUMENT ONLY, both driver-scale": ["ssn_refine_factorizations", "ssn_refine_neg_duals"],
    "The sign sweep repairs rather than instruments": ["ssn_sign_swept", "ssn_sign_sweep_max"],
    "The five-way escape census": ["ipqp_escape_budget", "ipqp_escape_stall",
        "ipqp_escape_indefinite", "ipqp_escape_numerical", "ipqp_escape_infeasible_suspect"],
    "The fire counters of `IpqpOptions::barrier_initial_rule`": ["ipqp_mu0_derived",
        "ipqp_mu0_fallbacks", "ipqp_mu_floor_binds"],
    "The certified fallback'S PARTITION": ["elastic_from_ipqp_escape", "ipqp_suspicion_disproved",
        "ipqp_fallback_rung_b", "elastic_rho0_ceiling_hits", "elastic_floor_retries"],
    "THE SUBPROBLEM-EXIT GROUP": ["qp_maxiter_exits", "qp_numerical_exits", "qp_failures_routed",
        "qp_failures_in_a_row_peak", "qp_cap_retries"],
    "THE FAILED-SUBPROBLEM STEP GROUP": ["qp_failure_steps_judged", "qp_failure_steps_accepted"],
    "QPD (include/hven/detail/qp/walk/degeneracy_band.h)": ["repair_order_snaps",
        "drop_band_repicks", "ratio_band_ties", "ratio_band_repicks", "band_closing_repicks",
        "band_pin_shift_admits", "band_flag_extra_passes", "band_closing_passes",
        "band_budget_exhausted", "exchange_band_repicks", "exchange_leaver_residual_drops",
        "perturb_activations", "perturb_resets", "perturb_resumes", "dead_end_farkas_certificates",
        "dead_end_uncertified_violations", "probe_unverified_restores", "ascent_saddle_rides",
        "ascent_refusals", "farkas_rounding_refusals", "row_accuracy_polish_opens"],
    "EVAL ECONOMICS.": ["evals_full", "evals_values"],
}

# `///` blocks written for their own member alone ("This field is ...", "The same accounting
# contract ..."): the members declared after them do not share them.
OWN_ONLY = {("QpCounters", "factorizations"), ("SqpCounters", "factorizations")}

# Step 8b's declared whole-identifier renames (its commit message), longest first.
NAME_MAP = [
    ("HVEN_TERMINAL_CERT_COUNTERS_FIELDS", "HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS"),
    ("kTerminalCertCountersFieldCount", "kTerminalCertificateCountersFieldCount"),
    ("kOffsetsTerminalCertCounters", "kOffsetsTerminalCertificateCounters"),
    ("accumulate_terminal_cert_counters", "accumulate_terminal_certificate_counters"),
    ("fold_terminal_cert_counters", "fold_terminal_certificate_counters"),
    ("TerminalCertCounters", "TerminalCertificateCounters"),
    ("terminal_cert_row_gray", "row_feasibility"),
    ("dep_grey_rereads", "dep_gray_rereads"),
    ("dep_grey_reread_dependent", "dep_gray_reread_dependent"),
    ("terminal_cert", "terminal_certificate"),  # SqpCounters::terminal_cert, the field and its key
]

# Comments reworded by hand in steps 8b/8c (declared in their commit messages) and in this step:
# (old text, new text), applied to the normalized old text.
REWORDED = []


def counter_struct_names(text):
    return re.findall(r"^struct (\w+Counters) \{", text, re.M)


def struct_body(lines, name):
    s = [i for i, ln in enumerate(lines) if re.match(r"^struct " + name + r" \{\s*$", ln)]
    if len(s) != 1:
        raise ValueError(f"struct {name}: {len(s)} definitions")
    e = next(i for i in range(s[0], len(lines)) if lines[i].startswith("};"))
    return s[0], e


def comment_text(line, slashes):
    t = line.strip()[slashes:]
    return t[1:] if t.startswith(" ") else t


def is_decoration(t):
    return re.fullmatch(r"[\s\-=]*", t) is not None


def old_members(text):
    """{(struct, member): {"own": str, "trailing": str, "groups": [str]}} for every counter data
    member of every counter struct of the header text (members of a counter-group type skipped)."""
    lines = text.split("\n")
    out = {}
    extents = []  # (block text, members) for GROUP_EXTENT blocks, applied across structs
    for st in counter_struct_names(text):
        s, e = struct_body(lines, st)
        block, block_open, saw_decl = None, False, False
        own, prev = None, None
        i = s + 1
        while i < e:
            t = lines[i].strip()
            if not t:
                if saw_decl:
                    block_open = False
                prev = None
                i += 1
                continue
            if t.startswith("///"):
                own = []
                while lines[i].strip().startswith("///"):
                    own.append(comment_text(lines[i], 3))
                    i += 1
                prev = None
                continue
            if t.startswith("//"):
                txt = []
                while lines[i].strip().startswith("//") and not lines[i].strip().startswith("///"):
                    c = comment_text(lines[i], 2)
                    if not is_decoration(c):
                        txt.append(c)
                    i += 1
                block = "\n".join(txt)
                key = next((k for k in GROUP_EXTENT if block.startswith(k)), None)
                if key is not None:
                    extents.append((st, block, GROUP_EXTENT[key]))
                    block_open = False
                else:
                    block_open, saw_decl = True, False
                prev = None
                continue
            code = lines[i].split("//")[0]
            trailing = lines[i][len(code):] if "//" in lines[i] else ""
            while ";" not in code:
                i += 1
                code += " " + lines[i].split("//")[0]
                trailing = lines[i][len(lines[i].split("//")[0]):] if "//" in lines[i] else ""
            head = re.split(r"(?<![=!<>])=(?!=)", code)[0]
            if "(" in head or "operator" in code:
                block_open, own, prev = False, None, None
                i += 1
                continue
            m = re.match(r"^\s*([\w:<>, ]+?)\s+(\w+)\s*(=[^;]*|\{[^;]*\})?;\s*$", code)
            if m is None:
                raise ValueError(f"{st}: cannot read the declaration at line {i + 1}")
            ty, name = m.group(1), m.group(2)
            if re.search(r"Counters$", ty):
                own, prev, block_open = None, None, False
                i += 1
                continue
            if own is not None:
                mine = "\n".join(own)
            elif prev is not None and (st, out[(st, prev)]["owner"]) not in OWN_ONLY:
                mine = out[(st, prev)]["own"]
            else:
                mine = ""
            owner = name if own is not None else (out[(st, prev)]["owner"] if mine else None)
            out[(st, name)] = {"own": mine, "owner": owner, "groups": [block] if block_open else [],
                               "trailing": comment_text(trailing, 2) if trailing else ""}
            saw_decl = True
            own, prev = None, name
            i += 1
    for st, block, names in extents:
        hits = [k for k in out if k[0] == st and k[1] in names]
        if {k[1] for k in hits} != set(names):
            raise ValueError(f"group {block[:40]!r}: members {set(names) - {k[1] for k in hits}} "
                             "not found")
        for k in hits:
            out[k]["groups"].append(block)
    return out


def new_rows(text):
    """{(struct, member): doc} from the working tree's counter tables."""
    flat = text.replace("\\\n", "\n")
    out = {}
    for macro, (st, _) in NEW_TABLES.items():
        m = re.search(r"^#define " + macro + r"\(X\)\s*\n(.*?)(?=\n\s*\n|\n#|\n//|\n/\*)",
                      flat, re.M | re.S)
        if m is None:
            raise ValueError(f"{macro}: table not found")
        for part in re.split(r"^\s*(?=X\()", m.group(1), flags=re.M):
            part = part.strip()
            if part.startswith("X("):
                name = re.match(r"X\((\w+)", part).group(1)
                out[(st, name)] = literals(part)
    return out


def header_blocks(text, keys):
    """{(struct, member): its `///` block in the working-tree header}."""
    lines = text.split("\n")
    out = {}
    for st in {k[0] for k in keys}:
        s, e = struct_body(lines, st)
        for i in range(s + 1, e):
            m = re.match(r"^\s*[\w:<>, ]+?\s(\w+)\s*(=[^;]*|\{[^;]*\})?;", lines[i].split("//")[0])
            if m and (st, m.group(1)) in keys and not lines[i].lstrip().startswith("//"):
                k = i - 1
                block = []
                while lines[k].strip().startswith("///"):
                    block.insert(0, comment_text(lines[k], 3))
                    k -= 1
                out[(st, m.group(1))] = "\n".join(block)
    return out


def reference_entries(path, keys):
    text = open(path, encoding="utf-8").read()
    out = {}
    anchors = {st: a for st, a in NEW_TABLES.values()}
    for st, mem in keys:
        tag = f'<a id="{anchors[st]}{mem}"></a>'
        k = text.find(tag)
        if k < 0:
            continue
        end = min(x for x in (text.find("\n### ", k), text.find("\n## ", k), len(text)) if x >= 0)
        out[(st, mem)] = text[k:end]
    return out


def new_key(st, mem, core):
    """The working-tree (struct, member) of a BASE counter member."""
    if st == "TerminalCertCounters" or (st == "QpCounters" and mem.startswith("terminal_cert_")):
        mem = "row_feasibility" if mem == "terminal_cert_row_gray" else mem[len("terminal_cert_"):]
        return "TerminalCertificateCounters", mem
    for old, new in NAME_MAP:
        mem = re.sub(r"\b" + old + r"\b", new, mem)
    if st == "SqpCounters" and (st, mem) not in core:
        return "SqpDiagnosticCounters", mem
    if st == "QpCounters" and (st, mem) not in core:
        return "QpDiagnosticCounters", mem
    return st, mem


def normalize(text, diag_fields):
    """The old text with the declared renames and rewordings applied, whitespace normalized."""
    for old, new in NAME_MAP:
        text = re.sub(r"\b" + old + r"\b", new, text)
    text = re.sub(r"\bterminal_cert_(\w+)", r"\1", text)
    # Step 8d's sweep: a diagnostics-block field named through its old struct path.
    text = re.sub(r"\b(Sqp|Qp)Counters::(\w+)",
                  lambda m: f"{m.group(1)}Counters::diagnostics.{m.group(2)}"
                  if m.group(2) in diag_fields[m.group(1)] else m.group(0), text)
    text = norm(text)
    for old, new in REWORDED:
        text = text.replace(norm(old), norm(new))
    return text


def counters_main(base, opts):
    old_text = git_show(base, COUNTERS_HEADER)
    new_text = open(f"{REPO}/{COUNTERS_HEADER}", encoding="utf-8").read()
    old = old_members(old_text)
    rows = new_rows(new_text)
    core = {k for k in rows if k[0] in ("SqpCounters", "QpCounters")}
    diag_fields = {
        "Sqp": {m for s_, m in rows if s_ == "SqpDiagnosticCounters"}
        | {"ssn", "ipqp", "qpd", "witness", "terminal_certificate", "experimental", "backend_solves_"},
        "Qp": {m for s_, m in rows if s_ == "QpDiagnosticCounters"}
        | {"witness", "terminal_certificate", "experimental", "distinct_"},
    }
    hdr = header_blocks(new_text, set(rows))
    js = {}
    if "--json" in opts:
        for structs in json.load(open(opts["--json"])).values():
            for st, entry in structs.items():
                for mem, doc in entry["members"].items():
                    js[(st, mem)] = doc
    ref = reference_entries(opts["--reference"], set(rows)) if "--reference" in opts else None
    losses, contained, no_comment, mapped = [], 0, [], set()
    for (st, mem), c in sorted(old.items()):
        key = new_key(st, mem, core)
        mapped.add(key)
        needles = [("comment", c["own"]), ("trailing comment", c["trailing"])] + [
            ("group comment", g) for g in c["groups"]]
        needles = [(n, normalize(t, diag_fields)) for n, t in needles if t.strip()]
        if not needles:
            no_comment.append(f"{st}::{mem}")
        targets = [("table", rows.get(key)), ("header", hdr.get(key))]
        if "--json" in opts:
            targets.append(("json", js.get(key)))
        if ref is not None:
            targets.append(("reference", ref.get(key)))
        ok = True
        for tname, ttext in targets:
            for nname, needle in needles:
                if ttext is None or needle not in norm(ttext):
                    ok = False
                    losses.append(f"{st}::{mem} -> {key[0]}::{key[1]}: old {nname} not in the new "
                                  f"{tname}" + (" (no entry)" if ttext is None else ""))
        contained += ok
    unmapped = sorted(f"{s_}::{m}" for s_, m in set(rows) - mapped)
    print(f"no-loss check (counters) against {base}:")
    print(f"  counter members found at {base}: {len(old)}")
    print(f"  rows in the working tree's tables: {len(rows)}; base members mapped onto them: "
          f"{len(mapped & set(rows))}")
    checked = "table, header" + (", json" if "--json" in opts else "") + (
        ", reference" if ref is not None else "")
    print(f"  members whose normalized old text (own, trailing and group comments) is contained in "
          f"every target ({checked}): {contained}")
    print(f"  members with no comment at all at {base}: {len(no_comment)}"
          + (f" ({', '.join(no_comment)})" if no_comment else ""))
    print(f"  rows with no base member: {len(unmapped)}" + (f" ({', '.join(unmapped)})" if unmapped
                                                            else ""))
    for l in losses:
        print("  LOSS: " + l)
    return 0 if not losses and contained == len(old) and not unmapped else 1


def main(argv):
    if len(argv) >= 3 and "--counters" in argv[2:]:
        rest = [a for a in argv[2:] if a != "--counters"]
        try:
            return counters_main(argv[1], dict(zip(rest[::2], rest[1::2])))
        except (OSError, ValueError, subprocess.CalledProcessError) as e:
            print(f"header_docs_no_loss: {e}", file=sys.stderr)
            return 2
    if len(argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    base = argv[1]
    opts = dict(zip(argv[2::2], argv[3::2]))
    fields_paths = git_ls(base, r"include/hven/detail/.*_fields\.h")
    old_tables, new_tables = {}, {}
    for p in fields_paths:
        old_tables.update(tables(git_show(base, p)))
        new_tables.update(tables(open(f"{REPO}/{p}", encoding="utf-8").read()))
    old_hdr = struct_headers(base, old_tables)
    new_hdr = struct_headers(None, old_tables)
    js = json.load(open(opts["--json"])) if "--json" in opts else None
    ref = reference_rows(opts["--reference"]) if "--reference" in opts else None
    json_docs = {}
    if js:
        for structs in js.values():
            for st, entry in structs.items():
                for mem, doc in entry["members"].items():
                    json_docs[(st, mem)] = doc

    found = migrated = contained = 0
    losses = []
    no_comment = []
    no_row = set()
    for struct, rows in old_tables.items():
        if len(old_hdr.get(struct, [])) != 1 or len(new_hdr.get(struct, [])) != 1:
            print(f"cannot place struct {struct} in exactly one header", file=sys.stderr)
            return 2
        old_c = struct_comments(old_hdr[struct][0][1], struct, rows)
        new_c = struct_comments(new_hdr[struct][0][1], struct, rows)
        for member, summary in rows.items():
            if old_c[member] is None:
                print(f"{struct}::{member}: declaration not found at {base}", file=sys.stderr)
                return 2
            found += 1
            if member in new_tables.get(struct, {}):
                migrated += 1
            if not old_c[member].strip():
                no_comment.append(f"{struct}::{member}")
            needles = [("comment", norm(old_c[member])), ("summary", norm(summary))]
            targets = [("table", new_tables.get(struct, {}).get(member)), ("header", new_c[member])]
            if js is not None:
                targets.append(("json", json_docs.get((struct, member))))
            ok = True
            for tname, ttext in targets:
                for nname, needle in needles:
                    if ttext is None or needle not in norm(ttext):
                        ok = False
                        losses.append(f"{struct}::{member}: old {nname} not in the new {tname}")
            if ref is not None:
                cands = [t for n, t in ref[0] if n == member or n.endswith("." + member)]
                if not cands:
                    # A member with no row of its own (the `experimental` container): its text
                    # must be on the page.
                    no_row.add(f"{struct}::{member}")
                    cands = [ref[1]]
                for nname, needle in needles:
                    if not any(needle in t for t in cands):
                        ok = False
                        losses.append(f"{struct}::{member}: old {nname} not in the reference")
            contained += ok
    print(f"no-loss check against {base}:")
    print(f"  option members found in the headers at {base}: {found}")
    print(f"  rows migrated (present in the working tree's tables): {migrated}")
    checked = "table, header" + (", json" if js is not None else "") + (
        ", reference" if ref is not None else "")
    print(f"  members whose old comment AND old summary are contained in every target "
          f"({checked}): {contained}")
    print(f"  members with no comment of their own at {base}: {len(no_comment)}"
          + (f" ({', '.join(no_comment)})" if no_comment else ""))
    if ref is not None:
        print(f"  members with no reference row, checked against the whole page: {len(no_row)}"
              + (f" ({', '.join(sorted(no_row))})" if no_row else ""))
    for l in losses:
        print("  LOSS: " + l)
    return 0 if not losses and contained == found == migrated else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
