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
| `Ad_ACOPR118_m1_main.txt` | `A/default/ACOPR118/qp_p2367015_s1_00002_d0_m1_main.txt` | optimal -2399.0337850901583 (Clarabel + HiGHS + IPOPT); convex | kOptimal after 3008 minors; D1 before the review fix: a false cycle stop at 407 (the slow feasibility phase read as no progress) |
| `Ad_NET3_m11_main.txt` | `A/default/NET3/qp_p2367081_s1_00094_d0_m11_main.txt` | local optimum 0.10988912084079655 (IPOPT, KKT); nonconvex | kNumericalError after 62 minors; D1: a cycle stop after QPD-P activations (the exit re-price) |
| `Ad_SPANHYD_m43_main.txt` | `A/default/SPANHYD/qp_p2367870_s1_00075_d0_m43_main.txt` | local optimum -29618597.00575372 (IPOPT, KKT); nonconvex | kOptimal after 99 minors; under exact face steps the one-step fallback's verdict was adopted, with point-memory holds on both walks (fallback removed by qp-fallback-removal; now the one-walk cap fixture: the exact walk alone, capped) |
| `Ad_CRESC50_m207_soc.txt` | `A/default/CRESC50/qp_p2367701_s1_00399_d0_m207_soc.txt` (SOC) | local optimum -15.095294760414323 (IPOPT, KKT); nonconvex | kOptimal after 3 minors; under exact face steps the one-step fallback ran and the primary kInexact answer was kept, with point-memory holds on both walks (fallback removed by qp-fallback-removal; now the one-walk cap fixture) |
| `Ad_NET3_m42_main.txt` | not in corpus A: dumped from NET3 default major 42's main QP on the review head (e117ecbca, lane dump patch), `$HVB_DATA/tmp/qp-degen/d4/dump-net3/qp_p817159_s1_00118_d0_m42_main.txt` | no oracle record; the d3f walk returns kInfeasible with an exact Farkas certificate (94 minors) | the e117ecbca walk (history tolerance at the footprint cap): a false cycle event, kNumericalError after 98 minors (the dump's `result` line) |
| `Ad_SPANHYD_m12_main.txt` | `A/default/SPANHYD/qp_p2367870_s1_00020_d0_m12_main.txt` | local optimum -286148618.4409103 (IPOPT, KKT); nonconvex | the dump's `result` line: status 3 after 123 minors; qp-indep design rev 2's G1 representative (the degenerate-vertex lockout under the metric-free test) |
| `Ad_NET3_d1_m16_soc.txt` | `A/default/NET3/qp_p2367081_s1_00030_d1_m16_soc.txt` (restoration, SOC) | optimal -22828.571374238178 (Clarabel + IPOPT); convex | the dump's `result` line: status 0 after 239 minors; design rev 2's G2 representative (a forced exchange refused at the floor) |
| `Ad_ACOPP118_m7_main.txt` | `A/default/ACOPP118/qp_p2367010_s1_00007_d0_m7_main.txt` | local optimum 0.014612647989868695 (IPOPT, KKT); nonconvex | the dump's `result` line: status 1 at the 4710-minor cap; design rev 2's knife edge (a marginal release) |
| `Ad_BRITGAS_m39_main.txt` | `A/default/BRITGAS/qp_p2367022_s1_00083_d0_m39_main.txt` | local optimum 2.1821812396126825e-10 (IPOPT, KKT); nonconvex | the dump's `result` line: status 0 after 194 minors; design rev 2's dead zone (UNDECIDED verdicts with sigma_lo in [tau, sqrt(2) tau)) |

sha256: `cc101af2...` (ACOPP118 m10), `ac280449...` (ACOPP118 m9), `82c66cff...` (NET3), `816d04ab...`
(STEENBRB m5), `1984dfcf...` (ACOPR118 m1), `ce0f1c9a...` (NET3 m11), `1c68397a...` (SPANHYD m43),
`06795f10...` (CRESC50 m207), identical to the corpus files; `9b010d16...` (NET3 m42), identical to its dump. The last four were added by the
review fix round (`docs/notes/2026-12-qp-phase2-degeneracy.md`, section 9.5). The four design-rev-2 fixtures (qp-indep step 0): `a2072b0e...` (SPANHYD m12), `a969c3e7...` (NET3 d1 m16), `aa7b4666...` (ACOPP118 m7), `7e7ee14b...` (BRITGAS m39), identical to the corpus files.
