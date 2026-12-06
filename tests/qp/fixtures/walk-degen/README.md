# walk-degen fixtures

D4QP dumps (`docs/qp-dump-format.md`) copied verbatim from the QP oracle harness's corpora
(`$HVB_DATA/qp-corpus/`, `tests/qp/oracle_harness/README.md`) for `tests/qp/seam/test_qp_walk_degen.cpp`.
The truth is the harness oracle's record for the same corpus id (`$HVB_DATA/qp-corpus/oracle/<id>.json`).

| fixture | corpus id | truth (oracle) |
|---|---|---|
| `Aq_HS91_m11_main.txt` | `A/sqp-qn/HS91/qp_p2368801_s1_00011_d0_m11_main.txt` | infeasible (LPs: HiGHS + Clarabel); convex |
| `Ad_FLETCHER_m1_main.txt` | `A/default/FLETCHER/qp_p2367716_s1_00001_d0_m1_main.txt` | infeasible (LPs: HiGHS + Clarabel); n = 4 |
| `Aq_CRESC100_m12_soc.txt` | `A/sqp-qn/CRESC100/qp_p2368669_s1_00044_d0_m12_soc.txt` | infeasible (LPs: HiGHS + Clarabel); convex |
| `Ad_MESH_m10_main.txt` | `A/default/MESH/qp_p2367844_s1_00066_d0_m10_main.txt` | local optimum -0.012799999981061145 (IPOPT, KKT-verified); nonconvex |
| `Ad_BRITGAS_d1_m7_main.txt` | `A/default/BRITGAS/qp_p2367022_s1_00013_d1_m7_main.txt` | unknown (no oracle answer); nonconvex; m8's answer -16.334712674496927 judged a KKT point |
| `Ad_BRITGAS_m4_main.txt` | `A/default/BRITGAS/qp_p2367022_s1_00041_d0_m4_main.txt` | unknown (no oracle answer); nonconvex; m8's answer -1.394354726514926 judged a KKT point |
| `MM_QFFFFF80.txt` | `B/mm/QFFFFF80.txt` (Maros-Meszaros) | optimal 873147.4605185632 (Clarabel + IPOPT; HiGHS dissents); convex |
| `MM_QSCFXM2.txt` | `B/mm/QSCFXM2.txt` (Maros-Meszaros) | optimal 27776161.578610715 (Clarabel + HiGHS + IPOPT); convex |
| `Tj_BRITGAS_m47_main.txt` | `runs/walk-degen-r2-train-j/default/BRITGAS/qp_p2879378_s1_00107_d0_m47_main.txt` | feasible; local optimum -9.43597483371397e-05 (IPOPT, KKT); nonconvex |
| `Tj_BRITGAS_m47_rung0.txt` | `runs/walk-degen-r2-train-j/default/BRITGAS/qp_p2879378_s1_00108_d0_m47_rung0.txt` | feasible; local optimum -9.43597483371397e-05 (IPOPT, KKT); nonconvex |
| `Ad_LEWISPOL_m0_rung3.txt` | `A/default/LEWISPOL/qp_p2367836_s1_00004_d0_m0_rung3.txt` | optimal 7.618682952675449 (Clarabel + HiGHS + IPOPT); convex; m8's answer is a FALSE optimum (primal 7.7e-6) |
