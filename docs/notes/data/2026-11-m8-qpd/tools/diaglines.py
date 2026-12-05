"""Line classifier for the pdiv diag log: the SQP history triplet (X / M-with-'|' / A) vs the walk's QPD lines,
which reuse the letters X (exchange) and M (per-minor). An 'X' line is the SQP iterate iff the next line is the SQP
multiplier line ('M' containing '|')."""
def lines(path):
    with open(path) as f:
        prev = f.readline()
        while prev:
            cur = f.readline()
            k = prev[:2]
            if k == "X ":
                yield ("SX" if (cur.startswith("M") and "|" in cur) else "X"), prev
            elif prev.startswith("M") and "|" in prev:
                yield "SM", prev
            elif k == "A ":
                yield "SA", prev
            else:
                yield prev.split(" ", 1)[0].rstrip("\n"), prev
            prev = cur
