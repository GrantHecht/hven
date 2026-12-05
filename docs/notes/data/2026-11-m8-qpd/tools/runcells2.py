#!/usr/bin/env python3
"""Co-run (problem, label) cells, one process per pinned physical core of the box lane (BOX_LANE_PHYS), MKL_NUM_THREADS=1.
usage: runcells2.py <binary> <bench_dir> <tasks.tsv> <outdir> [extra ENV=VAL ...]
tasks.tsv: name<TAB>problem<TAB>label<TAB>budget_facts(-1 none)<TAB>x0seed(- none)[<TAB>ENV=VAL;ENV=VAL]
Env RUNCELLS_TIMEOUT (default 3600 s) caps each cell. Writes <name>.row/.err/.jsonl/.diag/.vec; {OUT} in an env value is replaced by outdir."""
import os, subprocess, sys, time
binary, bench, tasks, out = sys.argv[1:5]; out = os.path.abspath(out)
extra = dict(kv.split("=", 1) for kv in sys.argv[5:])
os.makedirs(out, exist_ok=True)
cpus = os.environ.get("BOX_LANE_PHYS", "0").split()
todo = []
for line in open(tasks):
    if not line.strip() or line.startswith("#"): continue
    f = line.rstrip("\n").split("\t")
    name, prob, label, bf, seed = f[:5]; envs = f[5] if len(f) > 5 else ""
    if os.path.exists(f"{out}/{name}.row") and "CELL_END" in open(f"{out}/{name}.row").read(): continue
    todo.append((name, prob, label, bf, seed, envs))
free = list(cpus); running = {}
def launch(t, cpu):
    name, prob, label, bf, seed, envs = t
    env = dict(os.environ, MKL_NUM_THREADS="1", OMP_NUM_THREADS="1", HVEN_PDIV_LOG=f"{out}/{name}.diag",
               HVEN_PDIV_VEC=f"{out}/{name}.vec")
    env.pop("HVEN_PDIV_X0_SEED", None)
    if seed != "-": env["HVEN_PDIV_X0_SEED"] = seed
    env.update(extra)
    for kv in filter(None, envs.split(";")):
        k, v = kv.split("=", 1); env[k] = v.replace("{OUT}", out)
    argv = ["timeout", os.environ.get("RUNCELLS_TIMEOUT", "3600"), "taskset", "-c", cpu, binary, "--lane", "hven-sqp", "--problem", prob,
            "--options", label, "--budget-iters", "0", "--trace", f"{out}/{name}.jsonl"]
    if bf != "-1": argv += ["--budget-facts", bf]
    return subprocess.Popen(argv, env=env, cwd=bench, stdout=open(f"{out}/{name}.row", "w"), stderr=open(f"{out}/{name}.err", "w"))
t0 = time.time()
while todo or running:
    while todo and free:
        cpu = free.pop(0); t = todo.pop(0); running[launch(t, cpu)] = (t, cpu)
    time.sleep(0.2)
    for p in list(running):
        if p.poll() is not None:
            t, cpu = running.pop(p); free.append(cpu)
            print(f"{time.time()-t0:8.1f}s done {t[0]} rc={p.returncode}", flush=True)
