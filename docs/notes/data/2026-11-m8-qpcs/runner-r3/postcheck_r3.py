#!/usr/bin/env python3
"""postcheck_r3.py <store root> <arm> [corpus ...] -- after an arm run: counts the arm's result rows per corpus by outcome.  rc 2 when a
corpus has no rows or EVERY row is outcome=error (the C617 class: the harness exits 0 at 100% cell errors); rc 1 when some rows are error;
rc 0 otherwise.  Reads results.csv under <root>/<corpus>/<arm>/ only; writes nothing."""
import csv
import os
import sys

root, arm, corpora = sys.argv[1], sys.argv[2], sys.argv[3:] or ["TRAIN-238", "CAP-238-1", "CAP-238-01", "NLP-46"]
rc = 0
for c in corpora:
    n = e = 0
    for dp, _, fn in os.walk(os.path.join(root, c, arm)):
        if "results.csv" in fn:
            lines = [l for l in open(os.path.join(dp, "results.csv"), newline="") if not l.startswith("#")]
            for r in csv.DictReader(lines):
                n += 1
                e += r.get("outcome") == "error"
    print("POSTCHECK %s %s rows=%d error=%d" % (c, arm, n, e))
    if n == 0 or e == n:
        print("R-ERR %s %s: %s" % (c, arm, "no rows" if n == 0 else "every row is outcome=error (100%% error store)"))
        rc = 2
    elif e:
        print("R-ERR %s %s: %d error rows" % (c, arm, e))
        rc = max(rc, 1)
sys.exit(rc)
