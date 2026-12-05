"""Input-hash dedupe of the p7 corpus: hash every line except `why` and `meta` (the reading's inputs:
dims, infinite_bound, opts, every matrix and vector block, bound_state, active set)."""
import collections, glob, hashlib, os, sys
P7 = sys.argv[1]
groups, full = collections.defaultdict(list), set()
for c in ("train", "sensq"):
    for p in sorted(glob.glob(os.path.join(P7, "dumps-" + c, "qpcs_*.txt"))):
        b = open(p, "rb").read()
        full.add(hashlib.sha256(b).hexdigest())
        body = b"\n".join(l for l in b.split(b"\n") if not (l.startswith(b"why ") or l.startswith(b"meta ")))
        groups[hashlib.sha256(body).hexdigest()].append(c + "/" + os.path.basename(p))
n = sum(len(v) for v in groups.values())
print("dumps %d; distinct full files %d; distinct inputs (why/meta excluded) %d" % (n, len(full), len(groups)))
dup = [v for v in groups.values() if len(v) > 1]
print("input groups with >1 dump: %d covering %d dumps" % (len(dup), sum(len(v) for v in dup)))
for v in sorted(dup, key=lambda v: -len(v)):
    print("  %d: %s" % (len(v), " ".join(v[:8]) + (" ..." if len(v) > 8 else "")))
