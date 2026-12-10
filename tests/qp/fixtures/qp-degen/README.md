# qp-degen fixtures

D4QP dumps (`docs/qp-dump-format.md`) copied verbatim from the QP oracle harness's corpus A
(`$HVB_DATA/qp-corpus/`, `tests/qp/oracle_harness/README.md`) for
`tests/qp/seam/test_qp_cycle_proof.cpp` (the walk's cycle-proof memory,
`docs/notes/2026-12-qp-phase2-degeneracy.md`, D1). The truth is the harness oracle's record for the
same corpus id (`$HVB_DATA/qp-corpus/oracle/<id>.json`). The m8 outcome is the dump's own `result`
line (the in-cell solve) and the harness base arm's replay.

| fixture | corpus id | truth (oracle) | m8 walk |
|---|---|---|---|
| `Ad_ACOPP118_m10_main.txt` | `A/default/ACOPP118/qp_p2367010_s1_00010_d0_m10_main.txt` | local optimum 0.4753696761825371 (IPOPT, KKT); nonconvex | kIterationLimit at the 4710-minor cap: a period-9 cycle through dependent working sets |
| `Ad_ACOPP118_m9_main.txt` | `A/default/ACOPP118/qp_p2367010_s1_00009_d0_m9_main.txt` | local optimum 0.2894503089305859 (IPOPT, KKT); nonconvex | kIterationLimit at the 4710-minor cap: a period-46 cycle |
| `Ad_NET3_d1_m0_main.txt` | `A/default/NET3/qp_p2367081_s1_00002_d1_m0_main.txt` (restoration, major 0) | optimal -302.56103363535465 (Clarabel + HiGHS + IPOPT); convex | kIterationLimit at the 13325-minor cap: a period-4 certification loop at the optimal objective |
| `Ad_STEENBRB_m5_main.txt` | `A/default/STEENBRB/qp_p2367132_s1_00037_d0_m5_main.txt` | optimal -6048233777.819245 (Clarabel + IPOPT); convex | kNumericalError (zero_motion_exhausted) after 919 minors: a monotone march through tied vertices, no cycle |

sha256: `cc101af2...` (ACOPP118 m10), `ac280449...` (ACOPP118 m9), `82c66cff...` (NET3), `816d04ab...`
(STEENBRB m5), identical to the corpus files.
