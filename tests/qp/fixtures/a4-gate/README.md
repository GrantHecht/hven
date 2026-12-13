# A4 gate CSVs

Read by `IpqpAcceptanceA4` (`tests/qp/test_ipqp_acceptance.cpp`) through `HVEN_A4_GATE_CSV` and
`HVEN_A4_GATE_MU1E2_CSV` (`tests/qp/CMakeLists.txt`). Both files are frozen artifacts: their bytes
are the pin (CLAUDE.md §7), headers included, and they are never edited.

| File | sha256 | Original path (moved byte for byte from `m8` at `359a7d744`) |
|---|---|---|
| `a4-gate-shipped-defaults.csv` | `e2172f2adba00fb26802c70db14fa10664d724b17aa3a5aed0811fcd6ced696f` | `docs/notes/data/2026-08-m6-w1-acceptance/a4-gate-shipped-defaults.csv` |
| `a4-gate-mu1e-2.csv` | `53132322af6762fe03861cb45be1b2bd3c98064519e14414847e3728042e3db7` | `docs/notes/data/2026-08-m6-w1-acceptance/a4-gate-mu1e-2.csv` |

Both were produced by `hven_sqp_ipqp_e1_arm` and committed in `0339749fd` (M6). The rest of their
directory is manifest row `docs/notes/data/2026-08-m6-w1-acceptance` (`docs/evidence/MANIFEST.tsv`).
Their `active_true` and `x_err_inf` columns are scored against the PIQP oracle CSVs of manifest
row `docs/notes/data/2026-08-m6-e1-acquisition` (PIQP was never run, linked or read here).
