#!/usr/bin/env python3
"""Rehearsal / mutation cases of legs/mode_ea_check.py (DECLARATION-QPD-EXEC M-6, M-14).

    rehearse_mode_ea.py <round.toml> <store> <scratch-dir>

Copies <store>/MODE into fresh fixture stores under <scratch-dir>, removes one guarded property per case, and re-seals the
fixture (entry digest in MODE.json, MANIFEST.json) so that the kit's own manifest check passes and ONLY mode_ea_check's own
check can catch the mutation.  Case m0 is the unmutated copy (rc 0).  Every other case must exit rc 2 with its token.
Prints one CASE line per case and RESULT rehearse_mode_ea rc=0 iff every case behaves as expected.  Never touches <store>.
"""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
CHECK = HERE.parent.parent / "mode_ea_check.py"


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def canon(obj) -> bytes:
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode()


def fixture(src: Path, dst: Path) -> Path:
    if dst.exists():
        shutil.rmtree(dst)
    (dst / "MODE").parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(src / "MODE", dst / "MODE")
    for p in (dst / "MODE").rglob("*"):
        os.chmod(p, 0o755 if p.is_dir() else 0o644)
    return dst


def reseal(st: Path, mj: dict | None = None) -> None:
    """Rewrite MODE.json (if given, canonical bytes as the kit writes it) and MANIFEST.json over the files present."""
    mode = st / "MODE"
    if mj is not None:
        (mode / "MODE.json").write_bytes(canon(mj))
    files = {str(p.relative_to(st)): sha(p.read_bytes()) for p in sorted(mode.rglob("*"))
             if p.is_file() and p.name != "MANIFEST.json"}
    man = {"format": "hvb-mode-manifest/1", "status": "COMPLETE", "files": files}
    (mode / "MANIFEST.json").write_bytes((json.dumps(man, sort_keys=True, indent=2) + "\n").encode())


def edit_dump(st: Path, mj: dict, entry: dict, fn) -> None:
    p = st / entry["text_path"]
    new = fn(p.read_bytes().decode())
    assert new != p.read_bytes().decode(), "mutation did not change the dump"
    p.write_bytes(new.encode())
    entry["digest"] = sha(new.encode())
    reseal(st, mj)


def first(mj, arm):
    return next(e for e in mj["entries"] if e["arm"] == arm)


def run(round_path: Path, st: Path) -> tuple[int, str]:
    done = subprocess.run([sys.executable, str(CHECK), str(round_path), str(st)], capture_output=True, text=True)
    last = [ln for ln in done.stdout.splitlines() if ln.startswith("RESULT")]
    return done.returncode, (last[-1] if last else done.stderr.strip()[-200:])


def main() -> int:
    round_path, store, scratch = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    scratch.mkdir(parents=True, exist_ok=True)
    cases = []

    def case(cid, want_rc, want_tok, what, mutate):
        st = fixture(store, scratch / cid)
        mj = json.loads((st / "MODE" / "MODE.json").read_bytes())
        mutate(st, mj)
        rc, line = run(round_path, st)
        ok = rc == want_rc and (want_tok is None or line.endswith(" " + want_tok))
        cases.append(ok)
        print(f"CASE {cid} expect rc={want_rc}{' ' + want_tok if want_tok else ''} got rc={rc} [{line}] "
              f"{'PASS' if ok else 'FAIL'} -- {what}")
        shutil.rmtree(st)

    def swap_two(t):                     # order of the inserted lines
        ls = t.split("\n")
        i = next(k for k, x in enumerate(ls) if ".degeneracy_repair_key = " in x)
        ls[i], ls[i + 1] = ls[i + 1], ls[i]
        return "\n".join(ls)

    def flip(key):
        def f(t):
            ls = t.split("\n")
            i = next(k for k, x in enumerate(ls) if f".{key} = " in x)
            k, v = ls[i].split(" = ", 1)
            ls[i] = f"{k} = {'false' if v == 'true' else 'true'}"
            return "\n".join(ls)
        return f

    def change_other(t):                 # a non-QPD line differs from QB's
        ls = t.split("\n")
        i = next(k for k, x in enumerate(ls) if " = " in x and "degeneracy" not in x and "hessian_known_convex" not in x)
        ls[i] = ls[i] + "0"
        return "\n".join(ls)

    def add_deg(t):
        ls = t.split("\n")
        i = next(k for k, x in enumerate(ls) if ".hessian_known_convex = " in x)
        ls.insert(i + 1, ls[i].split(".hessian_known_convex")[0] + ".degeneracy_repair_key = false")
        return "\n".join(ls)

    def dup_anchor(t):
        ls = t.split("\n")
        i = next(k for k, x in enumerate(ls) if ".hessian_known_convex = " in x)
        ls.insert(i, ls[i])
        return "\n".join(ls)

    def cols(arm, fn):
        def m(st, mj):
            c = mj["columns"]["hven-sqp"][arm]
            mj["columns"]["hven-sqp"][arm] = fn(list(c))
            (st / "MODE" / "COLUMNS" / "hven-sqp" / f"{arm}.txt").write_bytes(
                "".join(x + "\n" for x in mj["columns"]["hven-sqp"][arm]).encode())
            reseal(st, mj)
        return m

    def drop_qb_entry(st, mj):
        qp = first(mj, "QP")
        qb = next(e for e in mj["entries"] if e["arm"] == "QB" and (e["lane"], e["label"], e["budget_facts"]) ==
                  (qp["lane"], qp["label"], qp["budget_facts"]))
        mj["entries"].remove(qb)
        os.remove(st / qb["text_path"])
        reseal(st, mj)

    def cfg(st, mj):
        mj["config_sha256"] = "0" * 64
        reseal(st, mj)

    case("m0", 0, None, "unmutated copy of the store's MODE/", lambda st, mj: reseal(st, mj))
    case("m1", 2, "MODE", "QP dump: two inserted degeneracy lines swapped (order of DECL:603-606)",
         lambda st, mj: edit_dump(st, mj, first(mj, "QP"), swap_two))
    case("m2", 2, "MODE", "QP dump: ratio_band flipped (arm's declared values)",
         lambda st, mj: edit_dump(st, mj, first(mj, "QP"), flip("degeneracy_ratio_band")))
    case("m3", 2, "MODE", "Q0 dump: perturbation flipped to true (E_Q0 all false)",
         lambda st, mj: edit_dump(st, mj, first(mj, "Q0"), flip("degeneracy_perturbation")))
    case("m4", 2, "MODE", "QmA dump: a non-QPD line differs from QB's (E_A copies every other line)",
         lambda st, mj: edit_dump(st, mj, first(mj, "QmA"), change_other))
    case("m5", 2, "MODE", "QB dump carries a qp.degeneracy_* line",
         lambda st, mj: edit_dump(st, mj, first(mj, "QB"), add_deg))
    case("m6", 2, "MODE", "QBN dump carries a qp.degeneracy_* line",
         lambda st, mj: edit_dump(st, mj, first(mj, "QBN"), add_deg))
    case("m7", 2, "MODE", "QB dump with the hessian_known_convex line twice",
         lambda st, mj: edit_dump(st, mj, first(mj, "QB"), dup_anchor))
    case("m8", 2, "MODE-COLUMNS", "P4: QP columns lose one qpd.<f>",
         cols("QP", lambda c: [x for x in c if x != "qpd.perturb_resumes"]))
    case("m9", 2, "MODE-COLUMNS", "P4: Q0 columns gain a non-qpd column",
         cols("Q0", lambda c: c + ["side.extra_column"]))
    case("m10", 2, "MODE-COLUMNS", "P4: QmD columns reorder two of QB's columns",
         cols("QmD", lambda c: [c[1], c[0]] + c[2:]))
    case("m11", 2, "MODE-KEY", "a QPD entry with no QB entry of the same (lane, label, budget_facts)", drop_qb_entry)
    case("m12", 2, "MODE-TABLE", "MODE.json bound to another config_sha256", cfg)
    case("m13", 2, "MODE-TABLE", "MANIFEST not resealed after a dump edit (kit load_mode_table refusal)",
         lambda st, mj: (st / first(mj, "QP")["text_path"]).write_bytes(b"x = y\n"))
    n_ok = sum(cases)
    rc = 0 if n_ok == len(cases) else 1
    print(f"RESULT rehearse_mode_ea rc={rc} cases={len(cases)} pass={n_ok}")
    return rc


if __name__ == "__main__":
    sys.exit(main())
