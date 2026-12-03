#!/usr/bin/env python3
# QPD I-19 g1b_read.py (DECLARATION-QPD D-6.2 I-19; PREFREEZE-GATES-r4 r4-2 items 2-5; D-6.1 through legs/qpdcore.py; D-8 with
# I-21's mapping; C739 rulings 2, 6).  Reads the G1-B runs on the diagnostic binary QB+pdiv6 pinned per D-2.4:
#   g1b  = QB+pdiv6, tools/tasks_pdiv26.tsv, profiles PDIV-DIAG (H0, P), PDIV-DIAG-SEED-1 (X1), PDIV-DIAG-SEED-2 (X2)
#   g1bR = QB lane=i19, legs/g1b/tasks_g1bR.tsv (H0, P), profile PROD-R
#   g1bS = QB+pdiv6, legs/g1b/tasks_g1bS.tsv (X1, X2), profiles PDIV-SEEDONLY-1, PDIV-SEEDONLY-2
#   g1b_read.py --root <runs root of leg G1-B> [--rerun-root RR] --stage2 SHA --out JSON --work DIR [--leg G1-B]
# ROOT holds exactly the six I-25 sub-runs <profile>/.  Order (D-6.1): steps 1-6 per qpdcore on every sub-run (each step over
# all six before the next), the leg's COUNT (the roster halves), step 8 R-WALL with I-21's mapping applied (replacing solo rows
# substituted and journalled), step 9 the reproduction control (G1.2 form + r3 exclusion: every key=value line except
# hven_pin_sha and the three closed diag_columns, over BOTH-REACHED pairs; tools/g1_control.py run on a view and cross-checked;
# C741 ruling 1: the measure keys of legs/MEASURE-COLUMNS.txt compare by the D-6.1 R-MEASURE gate, every other key exactly),
# step 10 the bars: tools/band.py and tools/calib_extra.py on the ruling-6 filtered *__H0.diag view, the G1.4 stand rule for
# kappa_H 3.16e-4, eta 1.78e-6 (re-read at the standing kappa_H when band.py's own pick differs), delta_m 3.16e-4*otol; eta_d
# 1.78e-6 and tau_d 1e-20 equal to the calib_extra picks or one grid step away; R1b's G1.5 share >= 0.5% of drops.
# Measure keys (C741 ruling 1): a measure (residual-class) key whose every differing pair the R-MEASURE gate accepts is not a
# control failure (reported CONTROL-DIFF ... gate agrees); counters, statuses and every non-measure key compare exactly.
# rc 0 PASS (every constant stands, R1b >= 0.5%); rc 1 a constant does not stand, R1b < 0.5%, a one-arm wall (DIFF -> D-8) or a
# void/crashed row; rc 2 a VOID control, a D-2.4/D-6.1 refusal; rc 3 non-vacuity.  Marking: PATH-DEPENDENT.
import hashlib, json, math, os, re, subprocess, sys

LEGS = os.path.dirname(os.path.abspath(__file__))
ROUND = os.path.dirname(LEGS)
sys.path.insert(0, LEGS)
import qpdcore as qc  # noqa: E402

SELF_REL = "legs/g1b_read.py"
TOOLS = {"tools/band.py": "d2e9492b0c1c68a55b910e43532495e24c1a63c2", "tools/calib_extra.py": "feb68091be39d5c3e0459fa50b6d8cea3236b463",
         "tools/g1_control.py": "479f62a758445a9c4154c2690ed9ab23af3f83cd", "tools/diaglines.py": "97fbefdd75123de0302c0e100a3ab883db01d0c7"}
SUBRUNS = (("PDIV-DIAG", "g1b", "diagnostic"), ("PDIV-DIAG-SEED-1", "g1b", "diagnostic"), ("PDIV-DIAG-SEED-2", "g1b", "diagnostic"),
           ("PROD-R", "g1bR", "production"), ("PDIV-SEEDONLY-1", "g1bS", "diagnostic"), ("PDIV-SEEDONLY-2", "g1bS", "diagnostic"))
HALVES = {"g1b": ("H0", "P", "X1", "X2"), "g1bR": ("H0", "P"), "g1bS": ("X1", "X2")}
SPIKE = ("CRESC100__default", "CRESC50__sqp-qn", "DEMBO7__sqp-qn_caller_step_limit0.1", "BRITGAS__default", "STEENBRE__default")  # D-4 / C638
# G1.3 grids (band.py / calib_extra.py, verbatim) and the frozen provisional points (r4-2 item 3; G1.4)
G_KAPPA = [10 ** (e / 4) for e in range(-20, 9)];  P_KAPPA = -14 + 20      # 3.16e-4
G_ETA = [10 ** (x / 4) for x in range(-32, -3)];   P_ETA = -23 + 32        # 1.78e-6
G_DELTA = [10 ** (x / 4) for x in range(-24, 9)];  P_DELTA = -14 + 24      # 3.16e-4 * otol
G_ETAD = [10 ** (x / 4) for x in range(-32, -3)];  P_ETAD = -23 + 32       # 1.78e-6
G_TAUD = [10 ** (x / 2) for x in range(-40, -7)];  P_TAUD = 0              # 1e-20
SQ = math.sqrt(10.0)


def out(msg):
    print(msg, flush=True)


def tool_check():
    itext = open(qc.INSTR).read()
    for rel, blob in TOOLS.items():
        p = os.path.join(ROUND, rel)
        if not os.path.isfile(p) or qc.git_blob(p) != blob:
            raise qc.Stop("R-SELF", f"{rel} blob {qc.git_blob(p) if os.path.isfile(p) else 'missing'} != the qpd 846377366 blob {blob}")
        if not re.search(r"\b" + blob + r" " + re.escape(rel) + r"\b", itext):
            raise qc.Stop("R-SELF", f"{rel} ({blob}) has no INSTRUMENTS.txt line (I-19's closure)")
    out("TOOLS " + " ".join(f"{r}={b[:12]}" for r, b in TOOLS.items()) + " ok")


def run_tool(args, cwd, log):
    r = subprocess.run([sys.executable] + args, cwd=cwd, capture_output=True, text=True)
    open(log, "w").write(r.stdout + (("\n--- stderr\n" + r.stderr) if r.stderr else ""))
    if r.returncode != 0:
        raise qc.Stop("TOOL", f"{' '.join(args[:2])} rc {r.returncode}: {r.stderr.strip()[-300:]}")
    return r.stdout


def grid_masses(text, label, grid, mfmt):
    """The printed mass lines of one grid, in grid order; each printed grid value must equal f'{g:.3g}'."""
    rx = re.compile(r"^\s+" + re.escape(label) + r"=(\S+): " + mfmt + r"$")
    rows = [m.groups() for m in (rx.match(l) for l in text.splitlines()) if m]
    if len(rows) != len(grid) or any(r[0] != f"{g:.3g}" for r, g in zip(rows, grid)):
        raise qc.Stop("TOOL", f"cannot read the {label} grid from the tool output ({len(rows)} lines, grid {len(grid)})")
    return rows


def pick_index(text, rx, grid, what):
    m = re.search(rx, text, re.M)
    if not m:
        raise qc.Stop("TOOL", f"no RULE PICK line for {what}")
    s = m.group(1)
    idx = [i for i, g in enumerate(grid) if f"{g:.3g}" == s]
    if len(idx) != 1:
        raise qc.Stop("TOOL", f"{what} pick {s} is not a grid point")
    return idx[0]


def stand(masses, p_idx, pick, what):
    """G1.4: the provisional value stands iff the new pick is the provisional grid point or a neighbour, and the provisional
    value's mass is <= 1.5 x the grid minimum of that mass."""
    lo = min(masses)
    ok_pick = abs(pick - p_idx) <= 1
    ok_mass = masses[p_idx] <= 1.5 * lo
    out(f"STAND {what}: pick index {pick} (provisional {p_idx}) {'within one step' if ok_pick else 'NOT within one step'}; "
        f"mass at provisional {masses[p_idx]} vs 1.5 x grid min {lo} -> {'ok' if ok_mass else 'EXCEEDS'} => {'STANDS' if ok_pick and ok_mass else 'DOES NOT STAND'}")
    return ok_pick and ok_mass


def eta_reread(view, kH):
    """eta at a given kappa_H: band.py's own B-line parse and eta block, verbatim in arithmetic (G1.4's re-read).  Used only
    when kappa_H stands at a grid point other than band.py's pick; its fidelity is proven first by reproducing band.py's
    printed eta masses at band.py's own pick (A/A)."""
    sys.path.insert(0, os.path.join(ROUND, "tools"))
    from diaglines import lines   # tools/diaglines.py, the blob band.py imports
    import glob as _g
    Tsets = []
    for f in sorted(_g.glob(os.path.join(view, "*__H0.diag"))):
        for kk, l in lines(f):
            if kk != "B":
                continue
            t = l.split()
            site = int(t[1]); ft = float(t[5])
            if site not in (1, 3):
                continue
            ents = []
            for e in t[12:]:
                k, j, r, pi = e.split(":")
                ents.append((int(k), int(j), float(r) / ft, float(pi)))
            setter = (int(t[2]), int(t[3]))
            Tsets.append([(max(e[2], 0.0), e[3], (e[0], e[1]) == setter) for e in ents])
    us = []
    for T in Tsets:
        mem = [e for e in T if e[0] <= kH or e[2]]
        if len(mem) < 2:
            continue
        pm = max(e[1] for e in mem)
        if pm <= 0:
            continue
        for e in mem:
            u = 1 - e[1] / pm
            if u > 0:
                us.append(u)
    masses = [sum(1 for v in us if g / SQ <= v <= g * SQ) for g in G_ETA]
    best = None
    for i, g in enumerate(G_ETA):
        key = (masses[i], abs(math.log10(g) + 3))
        if best is None or key < best[0]:
            best = (key, i)
    return masses, best[1]


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(prog="g1b_read.py")
    ap.add_argument("--root", required=True); ap.add_argument("--rerun-root", default="")
    ap.add_argument("--stage2", required=True); ap.add_argument("--out", required=True); ap.add_argument("--work", required=True)
    ap.add_argument("--leg", default="G1-B", choices=("G1-B", "REHEARSAL"))
    a = ap.parse_args(argv)
    k = qc.start(SELF_REL, os.path.abspath(__file__), argv)
    tool_check()
    leg, root = a.leg, os.path.abspath(a.root)
    rr = os.path.abspath(a.rerun_root) if a.rerun_root else ""
    os.makedirs(a.work, exist_ok=True)
    recs = qc.load_records()
    # ---- the six sub-runs, nothing else
    have = sorted(d for d in os.listdir(root) if not d.startswith("."))
    want = sorted(s for s, _, _ in SUBRUNS)
    if have != want:
        raise qc.Stop("COUNT", f"{root} holds {have}, need exactly the six G1-B sub-runs {want}")
    subs = []
    for prof, run, mode in SUBRUNS:
        s = qc.SubRun(os.path.join(root, prof)); s.run, s.mode = run, mode
        qc.parse_rows(s, k["kit_root"]); subs.append(s)
    for s in subs:                                   # step 1, every sub-run
        s.pin, s.rec = qc.file_level(s, leg=leg, run=s.run, root=root, stage2=a.stage2, records=recs, hvb_data=k["hvb_data"],
                                     mode=s.mode, kit_root=k["kit_root"])
        if s.prov.get("env_profile") != os.path.basename(s.path):
            raise qc.Stop("ENV-PROFILE", f"{s.path}: directory {os.path.basename(s.path)} holds profile {s.prov.get('env_profile')}")
    for s in subs: qc.schema(s)                      # step 2
    for s in subs: qc.parse_check(s)                 # step 3
    for s in subs: qc.rel_res(s)                     # step 4
    qc.step("COUNT", "the G1-B roster halves (r4-2; D-14 budget: 104 + 52 + 52)")
    roster = [l.split("\t")[0] for l in open(qc.ROSTER) if l.strip()]
    for run, mems in HALVES.items():
        names = sorted(n for s in subs if s.run == run for n, _ in s.tasks)
        exp = sorted(n for n in roster if n.rsplit("__", 1)[-1] in mems)
        if names != exp:
            raise qc.Stop("COUNT", f"run {run}: {len(names)} tasks, the roster half has {len(exp)} (missing {sorted(set(exp) - set(names))[:4]}, extra {sorted(set(names) - set(exp))[:4]})")
    out("COUNT g1b=104 g1bR=52 g1bS=52 ok")
    cls = {}
    for s in subs: cls[s.path] = qc.r_err(s)         # step 5
    for s in subs: qc.rel_cnt(s, cls[s.path])       # step 6
    out("STEP R-MODE no claim: the runcells2 .row carries no options digest (COLUMNS-QB-row.txt; D-6.1 R-MODE, last item)")
    # ---- step 8: R-WALL with the I-21 mapping
    qc.step("R-WALL")
    mapping = qc.load_mapping(rr, leg)
    states = {}
    for s in subs:
        st = qc.substitute(s, cls[s.path], mapping, leg=leg, run=s.run, root=root, rerun_root=rr or root, stage2=a.stage2, records=recs,
                           hvb_data=k["hvb_data"], mode=s.mode, kit_root=k["kit_root"])
        for n, v in st.items():
            states[(s.run, n)] = v
    journal = [v[3] for v in states.values() if v[3]]
    if len(journal) != len(mapping):
        raise qc.Stop("MAPPING", f"{len(mapping)} mapping line(s) in {rr}/MAPPING.txt but {len(journal)} applied to a co-run wall of {root} "
                                 "(a re-run of another root, wall or profile is never silently ignored)")
    pairs = {}
    for n in roster:
        mem = n.rsplit("__", 1)[-1]
        other = "g1bR" if mem in ("H0", "P") else "g1bS"
        pairs[n] = (other, qc.classify(states[("g1b", n)][0], states[(other, n)][0]))
    lists = {c: sorted(n for n, (_, x) in pairs.items() if x == c) for c in ("BOTH-REACHED", "NOT-REACHED", "DEVIATION", "ONE-WALL")}
    out(f"R-WALL BOTH-REACHED {len(lists['BOTH-REACHED'])}  NOT-REACHED {len(lists['NOT-REACHED'])}: {' '.join(lists['NOT-REACHED']) or '-'}")
    for n in lists["DEVIATION"]:
        g, o = states[("g1b", n)][0], states[(pairs[n][0], n)][0]
        out(f"DEVIATION {n}: g1b {g}, {pairs[n][0]} {o} (reproduced alone; excluded from the control comparison)")
    out(f"SPIKE (D-4; reported, kept in the G1-B population: D-4's bar list is S1, S2, R1, G-STAB-*, J1, J2, the endpoint): {' '.join(SPIKE)}")
    if lists["ONE-WALL"]:
        raise qc.Stop("R-WALL", f"DIFF one-arm wall(s) with no re-run record -> D-8 (I-21): {' '.join(lists['ONE-WALL'])}", rc=1)
    # ---- step 9: the reproduction control (G1.2 form, r3 three-key exclusion = the closed diag_columns of D-2.4.1)
    qc.step("CONTROL", "C-1 g1b H0/P vs g1bR (PROD-R); C-2 g1b X1/X2 vs g1bS (seed only)")
    excl = set(qc.DIAG_COLUMNS_PDIV6) | {"hven_pin_sha"}
    agree, measure_keys = qc.measures_agree()
    diffs, cmp_n = {}, {"C-1": 0, "C-2": 0}
    vroot = os.path.join(a.work, "control-view")
    for d in ("r6", "r6R", "r6S"):
        os.makedirs(os.path.join(vroot, d), exist_ok=True)
        for f in os.listdir(os.path.join(vroot, d)):
            os.unlink(os.path.join(vroot, d, f))
    for n in lists["BOTH-REACHED"]:
        other = pairs[n][0]
        ra, rb = states[("g1b", n)][1], states[(other, n)][1]
        A = dict(l.rstrip("\n").split("=", 1) for l in open(ra) if "=" in l)
        B = dict(l.rstrip("\n").split("=", 1) for l in open(rb) if "=" in l)
        cmp_n["C-1" if other == "g1bR" else "C-2"] += 1
        for key in sorted(set(A) | set(B)):
            if key in excl or A.get(key) == B.get(key):
                continue
            diffs.setdefault(key, []).append((n, A.get(key), B.get(key)))
        os.symlink(ra, os.path.join(vroot, "r6", os.path.basename(ra)))
        os.symlink(rb, os.path.join(vroot, "r6R" if other == "g1bR" else "r6S", os.path.basename(rb)))
    gc = run_tool([os.path.join(ROUND, "tools", "g1_control.py")], vroot, os.path.join(a.work, "g1_control.txt"))
    gl = gc.strip().splitlines()
    tool_keys = {l.split(" ", 1)[1] for l in gl[1:] if l.strip()}
    tool_rows = gl[0].split() if gl else ["0", "0"]
    out(f"g1_control.py: rows compared {tool_rows[0]}, exactly equal {tool_rows[1]}; differing keys {sorted(tool_keys)}")
    if int(tool_rows[0]) != len(lists["BOTH-REACHED"]) or (tool_keys - excl) != set(diffs):
        raise qc.Stop("CONTROL-TOOL", f"g1_control.py ({tool_rows[0]} rows; keys {sorted(tool_keys - excl)}) disagrees with the reader's comparison "
                                      f"({len(lists['BOTH-REACHED'])} rows; keys {sorted(diffs)})")
    for key in sorted(tool_keys & excl - {"hven_pin_sha"}):
        out(f"CONTROL excluded diag_columns key differs (allowed, D-2.4.1): {key}")
    if cmp_n["C-1"] == 0 or cmp_n["C-2"] == 0:
        raise qc.Stop("NONVAC", f"control pairs C-1 {cmp_n['C-1']}, C-2 {cmp_n['C-2']}: a half has no BOTH-REACHED pair", rc=3)
    gated, failing = {}, {}
    for key, v in sorted(diffs.items()):
        ok = qc.is_measure_key(key, measure_keys) and all(agree(x, y) for _, x, y in v)
        (gated if ok else failing)[key] = v
        out(f"CONTROL-DIFF {key} on {len(v)} pair(s), e.g. {v[0][0]}: {v[0][1]!r} vs {v[0][2]!r}"
            f" ({'measure key, R-MEASURE gate agrees on every pair' if ok else ('measure key, R-MEASURE gate refuses' if qc.is_measure_key(key, measure_keys) else 'exact compare fails')})")
    if failing:
        raise qc.Stop("VOID", f"the reproduction control fails outside the three diag_columns keys: {sorted(failing)[:6]} (r4-2 item 2: VOID, a STOP)")
    out(f"CONTROL PASS C-1 {cmp_n['C-1']} pairs, C-2 {cmp_n['C-2']} pairs: identical outside hven_pin_sha and the three diag_columns keys"
        + (f", measure keys within the R-MEASURE gate: {' '.join(f'{k}({len(v)})' for k, v in gated.items())}" if gated else ", no measure-key difference"))
    # ---- step 10: the bars, on the ruling-6 filtered view
    g1b_states = {n: v for (run, n), v in states.items() if run == "g1b"}
    view, vsha, vman = qc.filtered_view(g1b_states, a.work, "H0", "diag")
    bt = run_tool([os.path.join(ROUND, "tools", "band.py"), view], ROUND, os.path.join(a.work, "band.txt"))
    ct = run_tool([os.path.join(ROUND, "tools", "calib_extra.py"), view], ROUND, os.path.join(a.work, "calib_extra.txt"))
    m = re.search(r"^files (\d+)\s+decision ratio tests \(site 1/3, blocking\) (\d+)\s+R lines (\d+)\s+X (\d+)\s+W\(drops\) (\d+)$", bt, re.M)
    mc = re.search(r"^drops (\d+); in-window angle gaps (\d+) \(zero gaps (\d+)\); HR lines (\d+), ratios (\d+) nonzero \+ (\d+) zero$", ct, re.M)
    if not m or not mc:
        raise qc.Stop("TOOL", "cannot read the band.py / calib_extra.py header lines")
    nfiles, ndec, nR, nX, ndrop = map(int, m.groups())
    cdrops, ngaps, nzg, nhr, nrat, nratz = map(int, mc.groups())
    out(f"BAND files {nfiles} decision tests {ndec} R {nR} X {nX} drops {ndrop}; CALIB drops {cdrops} in-window gaps {ngaps} HR ratios {nrat}+{nratz}")
    empty = [w for w, v in (("H0 diag files", nfiles), ("decision ratio tests", ndec), ("exchange decisions", nX), ("drops", ndrop),
                            ("in-window angle gaps (eta_d)", ngaps), ("HR ratios (tau_d)", nrat + nratz)) if v == 0]
    if empty:
        raise qc.Stop("NONVAC", f"empty input set(s) for the constants: {', '.join(empty)} (a pick over an empty set is a tie-break, not a reading)", rc=3)
    kap = grid_masses(bt, "kappa_H", G_KAPPA, r"runner-up (\d+)  candidates (\d+)")
    k_m1 = [int(r[1]) for r in kap]
    k_pick = pick_index(bt, r"^  RULE PICK kappa_H = (\S+) ", G_KAPPA, "kappa_H")
    verdict = {}
    verdict["kappa_H"] = stand(k_m1, P_KAPPA, k_pick, "kappa_H (runner-up mass)")
    eta_rows = grid_masses(bt, "eta", G_ETA, r"mass (\d+)")
    e_m = [int(r[1]) for r in eta_rows]
    e_pick = pick_index(bt, r"^  RULE PICK eta = (\S+)$", G_ETA, "eta")
    am, ap_ = eta_reread(view, G_KAPPA[k_pick])          # A/A: the re-read at band.py's own pick reproduces band.py
    if am != e_m or ap_ != e_pick:
        raise qc.Stop("ETA-REREAD", "the eta re-read does not reproduce band.py's eta masses at band.py's own kappa_H pick (A/A)")
    out(f"ETA-REREAD A/A ok at band.py's kappa_H pick {G_KAPPA[k_pick]:.3g}")
    if verdict["kappa_H"] and k_pick != P_KAPPA:
        e_m, e_pick = eta_reread(view, G_KAPPA[P_KAPPA])
        out(f"ETA re-read at the standing kappa_H {G_KAPPA[P_KAPPA]:.3g} (band.py picked {G_KAPPA[k_pick]:.3g}): pick {G_ETA[e_pick]:.3g}")
    elif not verdict["kappa_H"]:
        out("ETA read at band.py's kappa_H pick (kappa_H does not stand: the round STOPs on kappa_H; eta reported)")
    verdict["eta"] = stand(e_m, P_ETA, e_pick, "eta (mass)")
    d_rows = grid_masses(bt, "delta_m/opt_tol", G_DELTA, r"mass (\d+)")
    d_m = [int(r[1]) for r in d_rows]
    d_pick = pick_index(bt, r"^  RULE PICK delta_m = (\S+) \* opt_tol$", G_DELTA, "delta_m")
    verdict["delta_m"] = stand(d_m, P_DELTA, d_pick, "delta_m (mass)")
    ed_pick = pick_index(ct, r"^RULE PICK eta_d = (\S+) ", G_ETAD, "eta_d")
    td_pick = pick_index(ct, r"^RULE PICK tau_d = (\S+) ", G_TAUD, "tau_d")
    verdict["eta_d"] = abs(ed_pick - P_ETAD) <= 1
    verdict["tau_d"] = abs(td_pick - P_TAUD) <= 1
    out(f"STAND eta_d: frozen 1.78e-6 vs pick {G_ETAD[ed_pick]:.3g} -> {'STANDS' if verdict['eta_d'] else 'DOES NOT STAND'} (equal or one grid step)")
    out(f"STAND tau_d: frozen 1e-20 vs pick {G_TAUD[td_pick]:.3g} -> {'STANDS' if verdict['tau_d'] else 'DOES NOT STAND'} (equal or one grid step)")
    mr = re.search(r"PRIMARY near-tie count \(window edge OR angle <=1e-12\) = (\d+) = \S+% of drops -> R1b (IN|OUT)", bt)
    if not mr:
        raise qc.Stop("TOOL", "no R1b PRIMARY line in band.py's output")
    prim = int(mr.group(1)); r1b_in = prim >= 0.005 * ndrop
    if r1b_in != (mr.group(2) == "IN"):
        raise qc.Stop("TOOL", "band.py's R1b IN/OUT disagrees with its own counts")
    out(f"R1b share {prim}/{ndrop} = {100.0 * prim / ndrop:.3f}% of drops -> {'>= 0.5%' if r1b_in else 'BELOW 0.5% (STOP for a settler ruling on R1b)'}")
    standing = sum(verdict.values())
    rc = 0 if standing == 5 and r1b_in else 1
    res = {"format": "hvb-external/1", "rc": rc,
           "counts": {"constants_checked": 5, "constants_standing": standing, "control_pairs_c1": cmp_n["C-1"], "control_pairs_c2": cmp_n["C-2"], "control_gated_pairs": sum(len(v) for v in gated.values()),
                      "both_reached": len(lists["BOTH-REACHED"]), "not_reached": len(lists["NOT-REACHED"]), "deviations": len(lists["DEVIATION"]),
                      "replaced": sum(1 for v in states.values() if v[3].startswith("REPLACE")), "band_files": nfiles, "decision_tests": ndec,
                      "drops": ndrop, "r1b_primary": prim, "exchange_decisions": nX, "eta_d_gaps": ngaps, "tau_d_ratios": nrat + nratz},
           "values": {"instrument": SELF_REL, "instrument_blob": k["blob"], "core_blob": k["core_blob"], "kit_tree": k["kit_tree"],
                      "stage2": a.stage2, "leg": leg, "marking": "PATH-DEPENDENT", "view_diag_sha256": vsha,
                      "kappa_H_pick": f"{G_KAPPA[k_pick]:.3g}", "eta_pick": f"{G_ETA[e_pick]:.3g}", "delta_m_pick": f"{G_DELTA[d_pick]:.3g}",
                      "eta_d_pick": f"{G_ETAD[ed_pick]:.3g}", "tau_d_pick": f"{G_TAUD[td_pick]:.3g}",
                      **{f"stands_{c}": bool(v) for c, v in verdict.items()}, "r1b_share_pct": round(100.0 * prim / ndrop, 6),
                      "control_gated_keys": " ".join(sorted(gated)), "not_reached": " ".join(lists["NOT-REACHED"]), "deviation": " ".join(lists["DEVIATION"]), "spike": " ".join(SPIKE),
                      "utc": qc.utcnow()},
           "inputs": sorted([{"path": p, "sha256": qc.sha256f(p)} for p in
                             [os.path.join(s.path, "RUN.prov") for s in subs] + [os.path.join(a.work, f) for f in ("band.txt", "calib_extra.txt", "g1_control.txt", "VIEW-diag.json")]
                             + ([os.path.join(rr, "MAPPING.txt")] if rr and os.path.isfile(os.path.join(rr, "MAPPING.txt")) else [])], key=lambda d: d["path"])}
    open(a.out, "w").write(json.dumps(res, sort_keys=True, separators=(",", ":")) + "\n")
    out(f"OUT {a.out} sha256={qc.sha256f(a.out)}")
    out(f"VERDICT constants standing {standing}/5 ({', '.join(c + ('' if v else ' NOT') + ' standing' for c, v in verdict.items())}); R1b {'IN' if r1b_in else 'BELOW 0.5%'}")
    return rc


if __name__ == "__main__":
    try:
        rc = main(sys.argv[1:])
        tok = ""
    except qc.Stop as e:
        print(f"{e.token} {e.msg}")
        rc, tok = e.rc, e.token
    print(f"RESULT g1b_read rc={rc}{(' ' + tok) if tok else ''}")
    sys.exit(rc)
