import json, collections, sys
S = "/home/ghecht/hvb-data/stores/2026-12-qpd-l0/legs/EAN/cells.jsonl"    # EAN cells.jsonl sha256 f4d1a676... (SHA256-store.txt)
rows = [json.loads(l) for l in open(S)]
c = collections.Counter((r["slice"], r["phase"], r["verdict"]) for r in rows if r["type"] == "attempt")
for k in sorted(c):
    print(*k, c[k])
