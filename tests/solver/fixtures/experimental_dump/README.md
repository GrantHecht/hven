# Experimental options dump fixtures

`OptionsDump.ExperimentalPerturbed` (`tests/solver/test_options_dump.cpp`) dumps
`hven::test::sqp_experimental_perturbed()` (`tests/solver/support/options_perturbed.h`): an
`SqpOptions` with every live SQP-scope experimental key set to a value other than its default. It
compares the dump's `experimental.` lines with `sqp_experimental_perturbed.txt` here, and fails
when a live key has no line in the helper or in the file.

- **No file yet.** hven 0.2.0's registry has no live SQP-scope key at this point, so the helper sets
  nothing, the dump prints no `experimental.` line, and the test reads a missing file as empty. The
  file is created with the first key.
- **Adding a key** (any release, a patch included; `docs/stability.md`): set it in the helper, and
  add its line, `experimental.<name> = <value>` in the options dump's spelling, in id order. This
  directory sits outside `options_dump/` on purpose: the stable fixtures there never change in a
  patch (`scripts/check_patch_surface.sh` fails a patch range that touches them), and these do.
- **Removing or retyping a key** deletes or replaces its line.
- An IPM twin, `ipm_experimental_perturbed.txt`, appears with the first IPM-scope key.
