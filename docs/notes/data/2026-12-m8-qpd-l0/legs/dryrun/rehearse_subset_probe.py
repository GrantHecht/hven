# SCRATCH feasibility probe only (never evidence): the kit's rehearse with the instrument list restricted to readers whose
# population kind this round has (no artifact / rowmap legs).  Calls hvb.rehearse.command.run with matrix.instruments_of patched.
import sys
from pathlib import Path
from hvb.rehearse import matrix, command
from hvb.stats import REGISTRY
from hvb.config.load import kit_root
from hvb.guard.self import kit_identity
full = matrix.instruments_of()
keep = tuple(i for i in full if matrix.population_kind(i) not in ("artifact", "rowmap"))
print("INSTRUMENTS kept", len(keep), "of", len(full), "dropped", sorted(set(full) - set(keep)))
matrix.instruments_of = lambda: keep
kit = kit_identity(kit_root())
rc, doc, lines = command.run(Path(sys.argv[1]), Path(sys.argv[2]), kit={"version": kit.version, "tree": kit.tree, "dirty": bool(kit.dirty)},
                             problems_per_set=int(sys.argv[3]), seed=0, keep=None, corpora_dir=None)
for l in lines:
    print(l)
print("RESULT rehearse-subset rc=%d" % rc)
sys.exit(rc)
