# row-accuracy fixtures

D4QP dumps (`docs/qp-dump-format.md`) copied verbatim for `tests/qp/seam/test_qp_row_accuracy.cpp`
(docs/notes/2026-12-row-accuracy.md). The truth is the harness oracle's record for the same id.

| fixture | source id | truth (oracle) |
|---|---|---|
| `Td_ALLINITC_m20_main.txt` | `runs/walk-degen-r2-train-m8/default/ALLINITC/qp_p2846180_s1_00020_d0_m20_main.txt` (m8, options off; majors 0-19 of the option-on run are bit-identical, so it is that run's major-20 QP too) | convex, feasible (HiGHS + Clarabel LPs); optimal 1.474953060794213e-05 (Clarabel, KKT-verified: primal 7.8e-20); the exact face point x0 = be/a0 = 4.5303e-7, x1 = 0. HiGHS (-1.8e-24) and IPOPT (1.997e-5) pass the KKT reading only inside their own row tolerance (HiGHS leaves the row violated by 8.2e-13 = h_k). h_k = \|be\| = 8.2100992671030326e-13 (one equality row, no inequality rows). |

The m8 dump predates the cap field: it loads with no cap (the old-format load the test pins).
