# Round 2026-12-qpd-x

tier T2; kit 1.0.0; config_sha256 `b95e1df754568e36ed78a0925ae6f64d74b062f215d8c6ec99fe27904b1ed3ed`; raw_sha256 `4d0f6adbb0fc06f29d0369278dcff28b70c849415cef473ce4b455bc47a314b3`; baseline QB; wall rule solo-confirm; co-run width 4

## Arms

| arm | hven_sha | options_via | options | extra counters | descends from | seed offset | role |
|---|---|---|---|---|---|---|---|
| QB | `f02e11035d117c17a76fcf4528cff4e2acaa4e6a` | label |  |  |  |  | base (D-2.1) |
| QBN | `f02e11035d117c17a76fcf4528cff4e2acaa4e6a` | label |  |  |  | +100 | QB' (the null arm: QB's binary at x201..x200+K, D-4) |
| Q0 | `6399124ff35fb456c0e72d5f6e9cc7177d100bab` | build | {"qp.degeneracy_drop_band":"false","qp.degeneracy_exchange_band":"false","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"false","qp.degeneracy_repair_key":"false"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | H as-is: the N4 mover class in isolation |
| QP | `8eb8bb2c0efccb347df47026d3d1eab7fbeb31e8` | build | {"qp.degeneracy_drop_band":"true","qp.degeneracy_exchange_band":"true","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"true","qp.degeneracy_repair_key":"true"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | PRIMARY (C): rk db rb eb |
| QmA | `0eca6700300fc112e4285a91feeb921730096602` | build | {"qp.degeneracy_drop_band":"true","qp.degeneracy_exchange_band":"true","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"false","qp.degeneracy_repair_key":"true"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | C - R1a: rk db eb |
| QmB | `a67c6d2bad84ead74341d9cbf86854e3894f0999` | build | {"qp.degeneracy_drop_band":"false","qp.degeneracy_exchange_band":"true","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"true","qp.degeneracy_repair_key":"true"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | C - R1b: rk rb eb |
| QmC | `bc7c77ca11c4958074bb3ce3a0754fe1cbb05f94` | build | {"qp.degeneracy_drop_band":"true","qp.degeneracy_exchange_band":"false","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"true","qp.degeneracy_repair_key":"true"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | C - R1c: rk db rb |
| QmD | `b0694e3b49a1ae96a0677662c1bcd9f7c2f38025` | build | {"qp.degeneracy_drop_band":"true","qp.degeneracy_exchange_band":"true","qp.degeneracy_perturbation":"false","qp.degeneracy_ratio_band":"true","qp.degeneracy_repair_key":"false"} | ["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"] |  |  | C - R1d: db rb eb |

## Corpora

| corpus | display | lane | members | sets | base labels | cells per member | wall cap s | own ensemble |
|---|---|---|---|---|---|---|---|---|
| train-238@1 | TRAIN-238 | hven-sqp | x0 m0, x1..x5 | hs (hs, 22 problems); sd (cutest, 97 problems) | default, sqp-qn | 238 | 300 | no |
| cap-238-1@1 | CAP-238-1 | hven-sqp | x0 m0, x1..x5 | hs (hs, 22 problems); sd (cutest, 97 problems) | default, sqp-qn | 238 | 300 | no |
| cap-238-01@1 | CAP-238-01 | hven-sqp | x0 m0, x1..x5 | hs (hs, 22 problems); sd (cutest, 97 problems) | default, sqp-qn | 238 | 300 | no |
| nlp-46@1 | NLP-46 | hven-sqp | x0 m0, x1..x2 | nlp (cutest, 23 problems) | default, sqp-qn | 46 | 300 | yes |
| pilot-62@1 | PILOT-62 | hven-sqp | x0 m0, x1..x5 | cell list: nlp (cutest cutest-nlp-35 v2, 8 problems) | default, sqp-qn | 62 | 900 | no |
| qpd-stabe-train@1 | QPD-STABE-TRAIN (cells of TRAIN-238) | hven-sqp | x0 x101..x100+K | subset of train-238@1: hs 5 cells; sd 59 cells | default, sqp-qn | 64 | 300 | no |
| qpd-stabe-cap1@1 | QPD-STABE-CAP1 (cells of CAP-238-1) | hven-sqp | x0 x101..x100+K | subset of cap-238-1@1: hs 5 cells; sd 58 cells | default, sqp-qn | 63 | 300 | no |
| qpd-stabe-cap01@1 | QPD-STABE-CAP01 (cells of CAP-238-01) | hven-sqp | x0 x101..x100+K | subset of cap-238-01@1: hs 5 cells; sd 49 cells | default, sqp-qn | 54 | 300 | no |
| qpd-stabe-nlp@1 | QPD-STABE-NLP (cells of NLP-46) | hven-sqp | x0 x101..x100+K | subset of nlp-46@1: nlp 5 cells | default, sqp-qn | 5 | 300 | no |
| qpd-comp-train@1 | QPD-COMP-TRAIN (cells of TRAIN-238) | hven-sqp | x0 x101..x100+K | subset of train-238@1: hs 39 cells; sd 135 cells | default, sqp-qn | 174 | 300 | no |
| qpd-comp-cap1@1 | QPD-COMP-CAP1 (cells of CAP-238-1) | hven-sqp | x0 x101..x100+K | subset of cap-238-1@1: hs 39 cells; sd 136 cells | default, sqp-qn | 175 | 300 | no |
| qpd-comp-cap01@1 | QPD-COMP-CAP01 (cells of CAP-238-01) | hven-sqp | x0 x101..x100+K | subset of cap-238-01@1: hs 39 cells; sd 145 cells | default, sqp-qn | 184 | 300 | no |

Harness notes:
- qpd-stabe-nlp@1: the 5 NLP-46 STAB-E cells carry the `pdiv` tag: in DECLARATION-QPD they (and G6's NLP5 cells) were produced by a different harness (runcells2 on the i19 lane); the kit plans them on NLP-46's own lane and terms (no runcells2 lane is built), a fact to be dispositioned by the settler

Excluded from every population (spike-touched cells (C638): run and reported on a SPIKE line, absent from every population a bar reads (D-4)): `TRAIN-238/cutest/CRESC100/hven-sqp/default`, `TRAIN-238/cutest/CRESC50/hven-sqp/sqp-qn`, `CAP-238-01/cutest/DEMBO7/hven-sqp/sqp-qn`, `NLP-46/cutest/BRITGAS/hven-sqp/default`, `NLP-46/cutest/STEENBRE/hven-sqp/default`

## Legs

| leg | kind | arms | corpora | members | planned cells | post-selection | role |
|---|---|---|---|---|---|---|---|
| ER | ensemble | QB | train-238@1, cap-238-1@1, cap-238-01@1 | train-238@1: x0 m0, x1..x5; cap-238-1@1: x0 m0, x1..x5; cap-238-01@1: x0 m0, x1..x5 | 4284 (co-run 4284, exclusive 0) |  | E-R TRAIN/CAP: QB alone, 4,284 cells (M-10) |
| ERN | ensemble | QB | nlp-46@1 | nlp-46@1: x0 m0, x1..x2 | 138 (co-run 78, exclusive 60) |  | E-R NLP-46: QB alone, 138 cells (M-10) |
| ERT | ensemble | QB | train-238@1 | train-238@1: tr t1..t5 | 1190 (co-run 1190, exclusive 0) |  | E-R @t: QB alone, t1..t5 (M-10; REPORTED) |
| ERP | ensemble | QB | pilot-62@1 | pilot-62@1: x0 m0, x1..x5 | 372 (co-run 0, exclusive 372) |  | E-R PILOT-62: QB alone (M-10; V2 only) |
| CERT-QB | certificates | QB | of ER, ERN, ERT, ERP |  | at run time |  |  |
| EA | ensemble | QB, Q0, QP, QmA, QmB, QmC, QmD | train-238@1, cap-238-1@1, cap-238-01@1 | train-238@1: x0 m0, x1..x5; cap-238-1@1: x0 m0, x1..x5; cap-238-01@1: x0 m0, x1..x5 | 29988 (co-run 29988, exclusive 0) |  | E-R / E-A TRAIN/CAP: 4,284 cells per arm |
| EAN | ensemble | QB, Q0, QP, QmA, QmB, QmC, QmD | nlp-46@1 | nlp-46@1: x0 m0, x1..x2 | 966 (co-run 546, exclusive 420) |  | E-R / E-A NLP-46, its own ensemble: 138 cells per arm (EA + EAN = 4,422) |
| EAT | ensemble | QB, Q0, QP, QmA, QmB, QmC, QmD | train-238@1 | train-238@1: tr t1..t5 | 8330 (co-run 8330, exclusive 0) |  | E-A @t: trust_region_initial t1..t5 (REPORTED) |
| PILOT | ensemble | QB, Q0, QP, QmA, QmB, QmC, QmD | pilot-62@1 | pilot-62@1: x0 m0, x1..x5 | 2604 (co-run 0, exclusive 2604) |  | PILOT-62 (V2 only) |
| CERT | certificates | Q0, QP, QmA, QmB, QmC, QmD | of EA, EAN, EAT, PILOT |  | at run time |  |  |
| G6 | ensemble | QB | train-238@1, cap-238-1@1, cap-238-01@1 | train-238@1: x0 x101..x141; cap-238-1@1: x0 x101..x141; cap-238-01@1: x0 x101..x141 | 29274 (co-run 29274, exclusive 0) |  | G6: QB x101..x141 on TRAIN/CAP (29,274 kit cells); the 5 NLP5 cells x 41 (205 .row files) run through I-25 on QB's corpus-lane build 3eabb217 and reach power.py as .row files (M-5) |
| NUL | ensemble | QB, QBN | qpd-stabe-train@1, qpd-stabe-cap1@1, qpd-stabe-cap01@1, qpd-stabe-nlp@1 | qpd-stabe-train@1: x0 x101..x100+K; qpd-stabe-cap1@1: x0 x101..x100+K; qpd-stabe-cap01@1: x0 x101..x100+K; qpd-stabe-nlp@1: x0 x101..x100+K; QBN runs x0 x201..x200+K | 15252 (co-run 15088, exclusive 164) at K=41 (bound later) |  | NULL: QB x101..x100+K vs QB' x201..x200+K |
| STAB | ensemble | QB, QP, QmA, QmB, QmC, QmD | qpd-stabe-train@1, qpd-stabe-cap1@1, qpd-stabe-cap01@1, qpd-stabe-nlp@1 | qpd-stabe-train@1: x0 x101..x100+K; qpd-stabe-cap1@1: x0 x101..x100+K; qpd-stabe-cap01@1: x0 x101..x100+K; qpd-stabe-nlp@1: x0 x101..x100+K | 45756 (co-run 45264, exclusive 492) at K=41 (bound later) |  | STAB-E at K |
| COMP-QP | ensemble | QB, QP | qpd-comp-train@1, qpd-comp-cap1@1, qpd-comp-cap01@1 | qpd-comp-train@1: x0 x101..x100+K; qpd-comp-cap1@1: x0 x101..x100+K; qpd-comp-cap01@1: x0 x101..x100+K | 43706 (co-run 43706, exclusive 0) at K=41 (bound later) |  | complement at K (QP first; runs before decide) |
| COMP-A | ensemble | QB, QmA | qpd-comp-train@1, qpd-comp-cap1@1, qpd-comp-cap01@1 | qpd-comp-train@1: x0 x101..x100+K; qpd-comp-cap1@1: x0 x101..x100+K; qpd-comp-cap01@1: x0 x101..x100+K | 43706 (co-run 43706, exclusive 0) at K=41 (bound later) |  | complement at K (only after RUN-COMP names it) |
| COMP-B | ensemble | QB, QmB | qpd-comp-train@1, qpd-comp-cap1@1, qpd-comp-cap01@1 | qpd-comp-train@1: x0 x101..x100+K; qpd-comp-cap1@1: x0 x101..x100+K; qpd-comp-cap01@1: x0 x101..x100+K | 43706 (co-run 43706, exclusive 0) at K=41 (bound later) |  | complement at K (only after RUN-COMP names it) |
| COMP-C | ensemble | QB, QmC | qpd-comp-train@1, qpd-comp-cap1@1, qpd-comp-cap01@1 | qpd-comp-train@1: x0 x101..x100+K; qpd-comp-cap1@1: x0 x101..x100+K; qpd-comp-cap01@1: x0 x101..x100+K | 43706 (co-run 43706, exclusive 0) at K=41 (bound later) |  | complement at K (only after RUN-COMP names it) |
| COMP-D | ensemble | QB, QmD | qpd-comp-train@1, qpd-comp-cap1@1, qpd-comp-cap01@1 | qpd-comp-train@1: x0 x101..x100+K; qpd-comp-cap1@1: x0 x101..x100+K; qpd-comp-cap01@1: x0 x101..x100+K | 43706 (co-run 43706, exclusive 0) at K=41 (bound later) |  | complement at K (only after RUN-COMP names it) |
| N0-QP | identity | Q0 vs QP | train-238@1, cap-238-1@1, cap-238-01@1, nlp-46@1 | seeds [0] | 1520 (co-run 1480, exclusive 40) |  |  |
| N0-A | identity | Q0 vs QmA | train-238@1, cap-238-1@1, cap-238-01@1, nlp-46@1 | seeds [0] | 1520 (co-run 1480, exclusive 40) |  |  |
| N0-B | identity | Q0 vs QmB | train-238@1, cap-238-1@1, cap-238-01@1, nlp-46@1 | seeds [0] | 1520 (co-run 1480, exclusive 40) |  |  |
| N0-C | identity | Q0 vs QmC | train-238@1, cap-238-1@1, cap-238-01@1, nlp-46@1 | seeds [0] | 1520 (co-run 1480, exclusive 40) |  |  |
| N0-D | identity | Q0 vs QmD | train-238@1, cap-238-1@1, cap-238-01@1, nlp-46@1 | seeds [0] | 1520 (co-run 1480, exclusive 40) |  |  |
| NR | artifact | QP | artifact reach from legs/reach_read.py |  | none (ingested; grade LEGACY-RELAXED, ungoverned-kit) |  |  |
| EP | artifact | QB, QP, QmA, QmB, QmC, QmD | artifact endpoint from legs/endpoint.py |  | none (ingested; grade LEGACY-RELAXED, ungoverned-kit) |  |  |
| Q | artifact | QB, Q0, QP, QmA, QmB, QmC, QmD | artifact sensq from legs/vqp_qpd.py |  | none (ingested; grade LEGACY-RELAXED, ungoverned-kit) |  |  |
| H5 | ensemble | QB | qpd-stabe-nlp@1 | qpd-stabe-nlp@1: x0 x101..x101 | 5 (co-run 3, exclusive 2) |  | QB health cells on the 5 pdiv NLP5 cells, corpus lane, member x101: the kit side of the runner check RUNNER-NLP5 (M-5; a preflight gate, not a decision input) |
| H5R | artifact | QB | artifact rows from legs/runcells_qpd.sh |  | none (ingested; grade LEGACY-RELAXED, ungoverned-kit) |  |  |

## Cells per leg and arm

| leg | QB | QBN | Q0 | QP | QmA | QmB | QmC | QmD | total |
|---|---|---|---|---|---|---|---|---|---|
| ER | 4,284 |  |  |  |  |  |  |  | 4,284 |
| ERN | 138 |  |  |  |  |  |  |  | 138 |
| ERT | 1,190 |  |  |  |  |  |  |  | 1,190 |
| ERP | 372 |  |  |  |  |  |  |  | 372 |
| EA | 4,284 |  | 4,284 | 4,284 | 4,284 | 4,284 | 4,284 | 4,284 | 29,988 |
| EAN | 138 |  | 138 | 138 | 138 | 138 | 138 | 138 | 966 |
| EAT | 1,190 |  | 1,190 | 1,190 | 1,190 | 1,190 | 1,190 | 1,190 | 8,330 |
| PILOT | 372 |  | 372 | 372 | 372 | 372 | 372 | 372 | 2,604 |
| G6 | 29,274 |  |  |  |  |  |  |  | 29,274 |
| NUL | 186·K | 186·K |  |  |  |  |  |  | 372·K |
| STAB | 186·K |  |  | 186·K | 186·K | 186·K | 186·K | 186·K | 1,116·K |
| COMP-QP | 533·K |  |  | 533·K |  |  |  |  | 1,066·K |
| COMP-A | 533·K |  |  |  | 533·K |  |  |  | 1,066·K |
| COMP-B | 533·K |  |  |  |  | 533·K |  |  | 1,066·K |
| COMP-C | 533·K |  |  |  |  |  | 533·K |  | 1,066·K |
| COMP-D | 533·K |  |  |  |  |  |  | 533·K | 1,066·K |
| N0-QP |  |  | 760 | 760 |  |  |  |  | 1,520 |
| N0-A |  |  | 760 |  | 760 |  |  |  | 1,520 |
| N0-B |  |  | 760 |  |  | 760 |  |  | 1,520 |
| N0-C |  |  | 760 |  |  |  | 760 |  | 1,520 |
| N0-D |  |  | 760 |  |  |  |  | 760 | 1,520 |
| H5 | 5 |  |  |  |  |  |  |  | 5 |
| total | 41,247 + 3,037·K | 186·K | 9,784 | 6,744 + 719·K | 6,744 + 719·K | 6,744 + 719·K | 6,744 + 719·K | 6,744 + 719·K | 84,751 + 6,818·K |

Bound later: K from precondition G6, grid [11, 16, 21, 26, 31, 36, 41]

## Conditions

| condition | test | legs | claim | alpha | hypothesis | min population | params |
|---|---|---|---|---|---|---|---|
| NULL | signed_rank | NUL | guard |  |  | 1 | {"alpha":0.05,"alternative":"two_sided","arm":"QBN","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| V2-QB | certificates | CERT-QB |  |  |  | 1 | {"arms":["QB"]} |
| S1rlTC-QP | robust_loss | EA |  |  |  | 1 | {"arm":"QP","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-QP | sum_p | EA |  |  |  | 1 | {"arm":"QP","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-QP | geomean_ratio | EA |  |  |  | 1 | {"arm":"QP","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-QP | family_sign | EA |  |  |  | 1 | {"arm":"QP","baseline":"QB"} |
| R1TC-QP | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"QP","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-QP | robust_loss | EAN |  |  |  | 1 | {"arm":"QP","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-QP | sum_p | EAN |  |  |  | 1 | {"arm":"QP","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-QP | geomean_ratio | EAN |  |  |  | 1 | {"arm":"QP","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-QP | family_sign | EAN |  |  |  | 1 | {"arm":"QP","baseline":"QB"} |
| R1NLP-QP | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"QP","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-QP | qp_certificates | Q |  |  |  | 1 | {"arms":["QP"],"expected_rows":134,"report_only":[]} |
| V2-QP | certificates | CERT |  |  |  | 1 | {"arms":["QP"]} |
| ONETRAIN-QP | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-QP | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-QP | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-QP | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| I-QP | signed_rank | STAB | improvement | 0.05 | H0-QP | 20 | {"alpha":0.05,"alternative":"arm_lower","arm":"QP","baseline":"QB","endpoint":"stability_D","unit":"problem"} |
| H-QP | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","endpoint":"stability_D","exclude_names":["ACOPP118","ACOPP30","BRITGAS","BT7","CRESC100","CRESC50","DEMBO7","HS101","HS117","HS56","LAKES","MESH","MISTAKE","MSS1","NET1","OPTPRLOC","SAWPATH","STEENBRD","STEENBRE","WATER"],"expect":"no_reject","median_d_min":"0","unit":"problem"} |
| C-QP | signed_rank | COMP-QP | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| CN-QP | signed_rank | STAB, COMP-QP | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QB","corpora":["TRAIN-238","CAP-238-1","CAP-238-01"],"endpoint":"stability_D","expect":"any","net_sum_max":"0","unit":"problem"} |
| REACH-QP | reach | NR |  |  |  | 1 | {"sites":[1,2,3,4]} |
| S1rlTC-QmA | robust_loss | EA |  |  |  | 1 | {"arm":"QmA","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-QmA | sum_p | EA |  |  |  | 1 | {"arm":"QmA","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-QmA | geomean_ratio | EA |  |  |  | 1 | {"arm":"QmA","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-QmA | family_sign | EA |  |  |  | 1 | {"arm":"QmA","baseline":"QB"} |
| R1TC-QmA | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"QmA","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-QmA | robust_loss | EAN |  |  |  | 1 | {"arm":"QmA","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-QmA | sum_p | EAN |  |  |  | 1 | {"arm":"QmA","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-QmA | geomean_ratio | EAN |  |  |  | 1 | {"arm":"QmA","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-QmA | family_sign | EAN |  |  |  | 1 | {"arm":"QmA","baseline":"QB"} |
| R1NLP-QmA | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"QmA","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-QmA | qp_certificates | Q |  |  |  | 1 | {"arms":["QmA"],"expected_rows":134,"report_only":[]} |
| V2-QmA | certificates | CERT |  |  |  | 1 | {"arms":["QmA"]} |
| ONETRAIN-QmA | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-QmA | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-QmA | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-QmA | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| I-QmA | signed_rank | STAB | improvement | 0.0125 | H0-QmA | 20 | {"alpha":0.0125,"alternative":"arm_lower","arm":"QmA","baseline":"QB","endpoint":"stability_D","unit":"problem"} |
| H-QmA | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","endpoint":"stability_D","exclude_names":["ACOPP118","ACOPP30","BRITGAS","BT7","CRESC100","CRESC50","DEMBO7","HS101","HS117","HS56","LAKES","MESH","MISTAKE","MSS1","NET1","OPTPRLOC","SAWPATH","STEENBRD","STEENBRE","WATER"],"expect":"no_reject","median_d_min":"0","unit":"problem"} |
| C-QmA | signed_rank | COMP-A | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| CN-QmA | signed_rank | STAB, COMP-A | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmA","baseline":"QB","corpora":["TRAIN-238","CAP-238-1","CAP-238-01"],"endpoint":"stability_D","expect":"any","net_sum_max":"0","unit":"problem"} |
| REACH-QmA | reach | NR |  |  |  | 1 | {"sites":[4]} |
| S1rlTC-QmB | robust_loss | EA |  |  |  | 1 | {"arm":"QmB","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-QmB | sum_p | EA |  |  |  | 1 | {"arm":"QmB","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-QmB | geomean_ratio | EA |  |  |  | 1 | {"arm":"QmB","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-QmB | family_sign | EA |  |  |  | 1 | {"arm":"QmB","baseline":"QB"} |
| R1TC-QmB | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"QmB","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-QmB | robust_loss | EAN |  |  |  | 1 | {"arm":"QmB","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-QmB | sum_p | EAN |  |  |  | 1 | {"arm":"QmB","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-QmB | geomean_ratio | EAN |  |  |  | 1 | {"arm":"QmB","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-QmB | family_sign | EAN |  |  |  | 1 | {"arm":"QmB","baseline":"QB"} |
| R1NLP-QmB | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"QmB","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-QmB | qp_certificates | Q |  |  |  | 1 | {"arms":["QmB"],"expected_rows":134,"report_only":[]} |
| V2-QmB | certificates | CERT |  |  |  | 1 | {"arms":["QmB"]} |
| ONETRAIN-QmB | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-QmB | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-QmB | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-QmB | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| I-QmB | signed_rank | STAB | improvement | 0.0125 | H0-QmB | 20 | {"alpha":0.0125,"alternative":"arm_lower","arm":"QmB","baseline":"QB","endpoint":"stability_D","unit":"problem"} |
| H-QmB | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","endpoint":"stability_D","exclude_names":["ACOPP118","ACOPP30","BRITGAS","BT7","CRESC100","CRESC50","DEMBO7","HS101","HS117","HS56","LAKES","MESH","MISTAKE","MSS1","NET1","OPTPRLOC","SAWPATH","STEENBRD","STEENBRE","WATER"],"expect":"no_reject","median_d_min":"0","unit":"problem"} |
| C-QmB | signed_rank | COMP-B | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| CN-QmB | signed_rank | STAB, COMP-B | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmB","baseline":"QB","corpora":["TRAIN-238","CAP-238-1","CAP-238-01"],"endpoint":"stability_D","expect":"any","net_sum_max":"0","unit":"problem"} |
| REACH-QmB | reach | NR |  |  |  | 1 | {"sites":[1,2,3,4]} |
| S1rlTC-QmC | robust_loss | EA |  |  |  | 1 | {"arm":"QmC","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-QmC | sum_p | EA |  |  |  | 1 | {"arm":"QmC","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-QmC | geomean_ratio | EA |  |  |  | 1 | {"arm":"QmC","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-QmC | family_sign | EA |  |  |  | 1 | {"arm":"QmC","baseline":"QB"} |
| R1TC-QmC | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"QmC","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-QmC | robust_loss | EAN |  |  |  | 1 | {"arm":"QmC","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-QmC | sum_p | EAN |  |  |  | 1 | {"arm":"QmC","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-QmC | geomean_ratio | EAN |  |  |  | 1 | {"arm":"QmC","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-QmC | family_sign | EAN |  |  |  | 1 | {"arm":"QmC","baseline":"QB"} |
| R1NLP-QmC | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"QmC","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-QmC | qp_certificates | Q |  |  |  | 1 | {"arms":["QmC"],"expected_rows":134,"report_only":[]} |
| V2-QmC | certificates | CERT |  |  |  | 1 | {"arms":["QmC"]} |
| ONETRAIN-QmC | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-QmC | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-QmC | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-QmC | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| I-QmC | signed_rank | STAB | improvement | 0.0125 | H0-QmC | 20 | {"alpha":0.0125,"alternative":"arm_lower","arm":"QmC","baseline":"QB","endpoint":"stability_D","unit":"problem"} |
| H-QmC | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","endpoint":"stability_D","exclude_names":["ACOPP118","ACOPP30","BRITGAS","BT7","CRESC100","CRESC50","DEMBO7","HS101","HS117","HS56","LAKES","MESH","MISTAKE","MSS1","NET1","OPTPRLOC","SAWPATH","STEENBRD","STEENBRE","WATER"],"expect":"no_reject","median_d_min":"0","unit":"problem"} |
| C-QmC | signed_rank | COMP-C | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| CN-QmC | signed_rank | STAB, COMP-C | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmC","baseline":"QB","corpora":["TRAIN-238","CAP-238-1","CAP-238-01"],"endpoint":"stability_D","expect":"any","net_sum_max":"0","unit":"problem"} |
| REACH-QmC | reach | NR |  |  |  | 1 | {"sites":[1,2,3]} |
| S1rlTC-QmD | robust_loss | EA |  |  |  | 1 | {"arm":"QmD","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-QmD | sum_p | EA |  |  |  | 1 | {"arm":"QmD","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-QmD | geomean_ratio | EA |  |  |  | 1 | {"arm":"QmD","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-QmD | family_sign | EA |  |  |  | 1 | {"arm":"QmD","baseline":"QB"} |
| R1TC-QmD | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"QmD","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-QmD | robust_loss | EAN |  |  |  | 1 | {"arm":"QmD","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-QmD | sum_p | EAN |  |  |  | 1 | {"arm":"QmD","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-QmD | geomean_ratio | EAN |  |  |  | 1 | {"arm":"QmD","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-QmD | family_sign | EAN |  |  |  | 1 | {"arm":"QmD","baseline":"QB"} |
| R1NLP-QmD | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"QmD","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-QmD | qp_certificates | Q |  |  |  | 1 | {"arms":["QmD"],"expected_rows":134,"report_only":[]} |
| V2-QmD | certificates | CERT |  |  |  | 1 | {"arms":["QmD"]} |
| ONETRAIN-QmD | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-QmD | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-QmD | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-QmD | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| I-QmD | signed_rank | STAB | improvement | 0.0125 | H0-QmD | 20 | {"alpha":0.0125,"alternative":"arm_lower","arm":"QmD","baseline":"QB","endpoint":"stability_D","unit":"problem"} |
| H-QmD | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","endpoint":"stability_D","exclude_names":["ACOPP118","ACOPP30","BRITGAS","BT7","CRESC100","CRESC50","DEMBO7","HS101","HS117","HS56","LAKES","MESH","MISTAKE","MSS1","NET1","OPTPRLOC","SAWPATH","STEENBRD","STEENBRE","WATER"],"expect":"no_reject","median_d_min":"0","unit":"problem"} |
| C-QmD | signed_rank | COMP-D | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| CN-QmD | signed_rank | STAB, COMP-D | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QmD","baseline":"QB","corpora":["TRAIN-238","CAP-238-1","CAP-238-01"],"endpoint":"stability_D","expect":"any","net_sum_max":"0","unit":"problem"} |
| REACH-QmD | reach | NR |  |  |  | 1 | {"sites":[1,2,3,4]} |
| S1rlTC-Q0 | robust_loss | EA |  |  |  | 1 | {"arm":"Q0","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spTC-Q0 | sum_p | EA |  |  |  | 1 | {"arm":"Q0","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2TC-Q0 | geomean_ratio | EA |  |  |  | 1 | {"arm":"Q0","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FTC-Q0 | family_sign | EA |  |  |  | 1 | {"arm":"Q0","baseline":"QB"} |
| R1TC-Q0 | tail_guard | EA |  |  |  | 1 | {"add":20,"arm":"Q0","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| S1rlNLP-Q0 | robust_loss | EAN |  |  |  | 1 | {"arm":"Q0","arm_max":"3/6","base_min":"5/6","baseline":"QB","readings":["strict","acceptable"]} |
| S1spNLP-Q0 | sum_p | EAN |  |  |  | 1 | {"arm":"Q0","baseline":"QB","readings":["strict","acceptable"],"slack":0.5} |
| S2NLP-Q0 | geomean_ratio | EAN |  |  |  | 1 | {"arm":"Q0","baseline":"QB","currencies":["LA","EV"],"max":1.05,"same_solution":1e-06} |
| S2FNLP-Q0 | family_sign | EAN |  |  |  | 1 | {"arm":"Q0","baseline":"QB"} |
| R1NLP-Q0 | tail_guard | EAN |  |  |  | 1 | {"add":20,"arm":"Q0","base_min":"5/6","baseline":"QB","counters":["majors","EV","rejected_steps","reject_funnel_ceiling"],"mult":3} |
| VQP-Q0 | qp_certificates | Q |  |  |  | 1 | {"arms":["Q0"],"expected_rows":134,"report_only":[]} |
| V2-Q0 | certificates | CERT |  |  |  | 1 | {"arms":["Q0"]} |
| ONETRAIN-Q0 | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"Q0","baseline":"QB","corpora":["TRAIN-238"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP1-Q0 | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"Q0","baseline":"QB","corpora":["CAP-238-1"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONECAP01-Q0 | signed_rank | EA | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"Q0","baseline":"QB","corpora":["CAP-238-01"],"endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| ONENLP46-Q0 | signed_rank | EAN | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"Q0","baseline":"QB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| N0-QP | identity | N0-QP |  |  |  | 1 |  |
| N0-QmA | identity | N0-A |  |  |  | 1 |  |
| N0-QmB | identity | N0-B |  |  |  | 1 |  |
| N0-QmC | identity | N0-C |  |  |  | 1 |  |
| N0-QmD | identity | N0-D |  |  |  | 1 |  |
| J1-A | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QmA","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| J2-A | endpoint_classes | EP |  |  |  | 1 | {"c_arm":"QP","component":"R1a","cx_arm":"QmA"} |
| J1-B | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QmB","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| J2-B | endpoint_classes | EP |  |  |  | 1 | {"c_arm":"QP","component":"R1b","cx_arm":"QmB"} |
| J1-C | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QmC","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| J2-C | endpoint_classes | EP |  |  |  | 1 | {"c_arm":"QP","component":"R1c","cx_arm":"QmC"} |
| J1-D | signed_rank | STAB | guard |  |  | 1 | {"alpha":0.1,"alternative":"arm_higher","arm":"QP","baseline":"QmD","endpoint":"stability_D","expect":"no_reject","unit":"problem"} |
| J2-D | endpoint_classes | EP |  |  |  | 1 | {"c_arm":"QP","component":"R1d","cx_arm":"QmD"} |
| NCAPc | zero_counters | N0-QP |  |  |  | 1 | {"arm":"Q0","columns":["qpd.repair_order_snaps","qpd.drop_band_repicks","qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"NCAP-NONZERO"} |
| N1-QP | zero_counters | N0-QP |  |  |  | 1 | {"arm":"QP","columns":["qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"ATTRIB"} |
| N1-QmA | zero_counters | N0-A |  |  |  | 1 | {"arm":"QmA","columns":["qpd.ratio_band_ties","qpd.ratio_band_repicks","qpd.band_closing_repicks","qpd.band_pin_shift_admits","qpd.band_flag_extra_passes","qpd.band_closing_passes","qpd.band_budget_exhausted","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"ATTRIB"} |
| N1-QmB | zero_counters | N0-B |  |  |  | 1 | {"arm":"QmB","columns":["qpd.drop_band_repicks","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"ATTRIB"} |
| N1-QmC | zero_counters | N0-C |  |  |  | 1 | {"arm":"QmC","columns":["qpd.exchange_band_repicks","qpd.exchange_leaver_residual_drops","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"ATTRIB"} |
| N1-QmD | zero_counters | N0-D |  |  |  | 1 | {"arm":"QmD","columns":["qpd.repair_order_snaps","qpd.perturb_activations","qpd.perturb_resets","qpd.perturb_resumes"],"token":"ATTRIB"} |
| RUNNER-NLP5 | row_identity | H5R, H5 |  |  |  | 1 | {"arm":"QB","exclude_columns":["wall_s","options_label","options_digest","cell_id","set_digest","split","budget_wall_s","counters.cell_id"],"member":"x101"} |

## Preconditions

| precondition | kind | instrument | non-vacuity counts |
|---|---|---|---|
| L-F1 | pass-set | legs/ctest_passset_qpd.py |  |
| L-F3 | pass-set | legs/ctest_passset_qpd.py |  |
| L-MUT | mutations | legs/mut_verdict.py |  |
| L-LEAN | lean | legs/lean_check.sh | theorems |
| L-SEAM | object-identity | legs/seam_identity.sh |  |
| G1-B | external | legs/g1b_read.py | constants_checked |
| N-CAP | external | legs/n_cap.py | compared_cells |
| G6 | gate | legs/g6_run.sh | members |
| LANE-NLP5 | external | legs/nlp5_lane_check.py | compared_cells |

## Decision inputs

| input | kind | true iff |
|---|---|---|
| PRE | composite | L-F1, L-F3, L-MUT, L-LEAN, L-SEAM, G1-B, N-CAP, NCAPc, NULL, V2-QB, REACH-QP, N0-QP, N0-QmA, N0-QmB, N0-QmC, N0-QmD, N1-QP, N1-QmA, N1-QmB, N1-QmC, N1-QmD, LANE-NLP5 |
| G6 | precondition | G6 |
| I-QP | condition | I-QP |
| G | composite | S1rlTC-QP, S1rlNLP-QP, S1spTC-QP, S1spNLP-QP, S2TC-QP, S2NLP-QP, S2FTC-QP, S2FNLP-QP, R1TC-QP, R1NLP-QP, VQP-QP, V2-QP, I-QP, H-QP, C-QP, CN-QP, ONETRAIN-QP, ONECAP1-QP, ONECAP01-QP, ONENLP46-QP, REACH-QP |
| JA | composite | J1-A, J2-A |
| JB | composite | J1-B, J2-B |
| JC | composite | J1-C, J2-C |
| JD | composite | J1-D, J2-D |
| GmA | composite | S1rlTC-QmA, S1rlNLP-QmA, S1spTC-QmA, S1spNLP-QmA, S2TC-QmA, S2NLP-QmA, S2FTC-QmA, S2FNLP-QmA, R1TC-QmA, R1NLP-QmA, VQP-QmA, V2-QmA, I-QmA, H-QmA, ONETRAIN-QmA, ONECAP1-QmA, ONECAP01-QmA, ONENLP46-QmA, REACH-QmA |
| GmB | composite | S1rlTC-QmB, S1rlNLP-QmB, S1spTC-QmB, S1spNLP-QmB, S2TC-QmB, S2NLP-QmB, S2FTC-QmB, S2FNLP-QmB, R1TC-QmB, R1NLP-QmB, VQP-QmB, V2-QmB, I-QmB, H-QmB, ONETRAIN-QmB, ONECAP1-QmB, ONECAP01-QmB, ONENLP46-QmB, REACH-QmB |
| GmC | composite | S1rlTC-QmC, S1rlNLP-QmC, S1spTC-QmC, S1spNLP-QmC, S2TC-QmC, S2NLP-QmC, S2FTC-QmC, S2FNLP-QmC, R1TC-QmC, R1NLP-QmC, VQP-QmC, V2-QmC, I-QmC, H-QmC, ONETRAIN-QmC, ONECAP1-QmC, ONECAP01-QmC, ONENLP46-QmC, REACH-QmC |
| GmD | composite | S1rlTC-QmD, S1rlNLP-QmD, S1spTC-QmD, S1spNLP-QmD, S2TC-QmD, S2NLP-QmD, S2FTC-QmD, S2FNLP-QmD, R1TC-QmD, R1NLP-QmD, VQP-QmD, V2-QmD, I-QmD, H-QmD, ONETRAIN-QmD, ONECAP1-QmD, ONECAP01-QmD, ONENLP46-QmD, REACH-QmD |
| cA | presence | verdict file(s) for C-QmA, CN-QmA given |
| cB | presence | verdict file(s) for C-QmB, CN-QmB given |
| cC | presence | verdict file(s) for C-QmC, CN-QmC given |
| cD | presence | verdict file(s) for C-QmD, CN-QmD given |
| GCA | composite | C-QmA, CN-QmA |
| GCB | composite | C-QmB, CN-QmB |
| GCC | composite | C-QmC, CN-QmC |
| GCD | composite | C-QmD, CN-QmD |
| N | composite | S1rlTC-Q0, S1rlNLP-Q0, S1spTC-Q0, S1spNLP-Q0, S2TC-Q0, S2NLP-Q0, S2FTC-Q0, S2FNLP-Q0, R1TC-Q0, R1NLP-Q0, VQP-Q0, V2-Q0, ONETRAIN-Q0, ONECAP1-Q0, ONECAP01-Q0, ONENLP46-Q0 |

| define | expression |
|---|---|
| EXPL | `not G6` |
| Jall | `all(J)` |
| CandA | `JB and JC and JD and GmA` |
| CandB | `JA and JC and JD and GmB` |
| CandC | `JA and JB and JD and GmC` |
| CandD | `JA and JB and JC and GmD` |
| NeedA | `CandA and not cA` |
| NeedB | `CandB and not cB` |
| NeedC | `CandC and not cC` |
| NeedD | `CandD and not cD` |
| QualA | `CandA and cA and GCA` |
| QualB | `CandB and cB and GCB` |
| QualC | `CandC and cC and GCC` |
| QualD | `CandD and cD and GCD` |
| B | `PRE and not EXPL and I-QP and not (G and Jall)` |

| family | members | labels |
|---|---|---|
| J | JA, JB, JC, JD |  |
| Need | NeedA, NeedB, NeedC, NeedD | QmA, QmB, QmC, QmD |
| Qual | QualA, QualB, QualC, QualD | QmA, QmB, QmC, QmD |

Implications: G implies I-QP (derived); GCA implies cA (derived); GCB implies cB (derived); GCC implies cC (derived); GCD implies cD (derived)

## Truth table

| row | when | outcome | argument | valid assignments |
|---|---|---|---|---|
| T1 | `not PRE` | STOP | first_false of PRE | 248832 |
| T2 | `PRE and EXPL and N` | SHIP-CAP |  | 62208 |
| T3 | `PRE and EXPL and not N` | NOTHING |  | 62208 |
| T4 | `PRE and not EXPL and G and Jall` | SHIP-QP |  | 2592 |
| T5 | `PRE and not EXPL and not I-QP and N` | SHIP-CAP |  | 20736 |
| T6 | `PRE and not EXPL and not I-QP and not N` | NOTHING |  | 20736 |
| T7 | `B and any(Need)` | RUN-COMP | all_true of Need | 4798 |
| T8 | `B and not any(Need) and count(Qual) == 1` | SHIP | the_true of Qual, suffix | 3968 |
| T9 | `B and not any(Need) and count(Qual) >= 2` | SETTLER | all_true of Qual, lead interaction | 226 |
| T10 | `B and not any(Need) and count(Qual) == 0 and N` | SHIP-CAP |  | 35680 |
| T11 | `B and not any(Need) and count(Qual) == 0 and not N` | NOTHING |  | 35680 |

21 inputs; 497664 of 2097152 assignments satisfy the implications; every one fires exactly one row (C-14: total and exclusive).

## Familywise error

Procedure serial-gatekeeping, family alpha 0.05; gate I-QP.

| ship | row | needs claims |
|---|---|---|
| SHIP-CAP | T2 | none |
| SHIP-QP | T4 | I-QP |
| SHIP-CAP | T5 | none |
| SHIP-QmA | T8 | I-QP, I-QmA |
| SHIP-QmB | T8 | I-QP, I-QmB |
| SHIP-QmC | T8 | I-QP, I-QmC |
| SHIP-QmD | T8 | I-QP, I-QmD |
| SHIP-CAP | T10 | I-QP |

- FWER: union bound over every ship path = 0.05 (1/20), attained when the true nulls are {H0-QP} and covered by {I-QP}; family alpha 0.05
- FWER: serial-gatekeeping: gate {I-QP} at 0.05; second stage H0-QmA at 0.0125, H0-QmB at 0.0125, H0-QmC at 0.0125, H0-QmD at 0.0125 (Bonferroni, 0.05); bound max = 0.05

## Cost estimate

| leg | kind | cells | co-run | exclusive | co-run lane-h at cap | exclusive h at cap | by tier/arm |
|---|---|---|---|---|---|---|---|
| ER | ensemble | 4284 | 4284 | 0 | 89.25 | 0.00 | corun/QB=4284 |
| ERN | ensemble | 138 | 78 | 60 | 1.62 | 5.00 | corun/QB=78 exclusive/QB=60 |
| ERT | ensemble | 1190 | 1190 | 0 | 24.79 | 0.00 | corun/QB=1190 |
| ERP | ensemble | 372 | 0 | 372 | 0.00 | 93.00 | exclusive/QB=372 |
| CERT-QB | certificates |  |  |  |  |  | planned at run time from ER, ERN, ERT, ERP |
| EA | ensemble | 29988 | 29988 | 0 | 624.75 | 0.00 | corun/Q0=4284 corun/QB=4284 corun/QP=4284 corun/QmA=4284 corun/QmB=4284 corun/QmC=4284 corun/QmD=4284 |
| EAN | ensemble | 966 | 546 | 420 | 11.38 | 35.00 | corun/Q0=78 corun/QB=78 corun/QP=78 corun/QmA=78 corun/QmB=78 corun/QmC=78 corun/QmD=78 exclusive/Q0=60 exclusive/QB=60 exclusive/QP=60 exclusive/QmA=60 exclusive/QmB=60 exclusive/QmC=60 exclusive/QmD=60 |
| EAT | ensemble | 8330 | 8330 | 0 | 173.54 | 0.00 | corun/Q0=1190 corun/QB=1190 corun/QP=1190 corun/QmA=1190 corun/QmB=1190 corun/QmC=1190 corun/QmD=1190 |
| PILOT | ensemble | 2604 | 0 | 2604 | 0.00 | 651.00 | exclusive/Q0=372 exclusive/QB=372 exclusive/QP=372 exclusive/QmA=372 exclusive/QmB=372 exclusive/QmC=372 exclusive/QmD=372 |
| CERT | certificates |  |  |  |  |  | planned at run time from EA, EAN, EAT, PILOT |
| G6 | ensemble | 29274 | 29274 | 0 | 609.88 | 0.00 | corun/QB=29274 |
| NUL | ensemble | 15252 | 15088 | 164 | 314.33 | 13.67 | corun/QB=7544 corun/QBN=7544 exclusive/QB=82 exclusive/QBN=82 (bound later: costed at K=max(grid)=41) |
| STAB | ensemble | 45756 | 45264 | 492 | 943.00 | 41.00 | corun/QB=7544 corun/QP=7544 corun/QmA=7544 corun/QmB=7544 corun/QmC=7544 corun/QmD=7544 exclusive/QB=82 exclusive/QP=82 exclusive/QmA=82 exclusive/QmB=82 exclusive/QmC=82 exclusive/QmD=82 (bound later: costed at K=max(grid)=41) |
| COMP-QP | ensemble | 43706 | 43706 | 0 | 910.54 | 0.00 | corun/QB=21853 corun/QP=21853 (bound later: costed at K=max(grid)=41) |
| COMP-A | ensemble | 43706 | 43706 | 0 | 910.54 | 0.00 | corun/QB=21853 corun/QmA=21853 (bound later: costed at K=max(grid)=41) |
| COMP-B | ensemble | 43706 | 43706 | 0 | 910.54 | 0.00 | corun/QB=21853 corun/QmB=21853 (bound later: costed at K=max(grid)=41) |
| COMP-C | ensemble | 43706 | 43706 | 0 | 910.54 | 0.00 | corun/QB=21853 corun/QmC=21853 (bound later: costed at K=max(grid)=41) |
| COMP-D | ensemble | 43706 | 43706 | 0 | 910.54 | 0.00 | corun/QB=21853 corun/QmD=21853 (bound later: costed at K=max(grid)=41) |
| N0-QP | identity | 1520 | 1480 | 40 | 30.83 | 3.33 | corun/Q0=740 corun/QP=740 exclusive/Q0=20 exclusive/QP=20 |
| N0-A | identity | 1520 | 1480 | 40 | 30.83 | 3.33 | corun/Q0=740 corun/QmA=740 exclusive/Q0=20 exclusive/QmA=20 |
| N0-B | identity | 1520 | 1480 | 40 | 30.83 | 3.33 | corun/Q0=740 corun/QmB=740 exclusive/Q0=20 exclusive/QmB=20 |
| N0-C | identity | 1520 | 1480 | 40 | 30.83 | 3.33 | corun/Q0=740 corun/QmC=740 exclusive/Q0=20 exclusive/QmC=20 |
| N0-D | identity | 1520 | 1480 | 40 | 30.83 | 3.33 | corun/Q0=740 corun/QmD=740 exclusive/Q0=20 exclusive/QmD=20 |
| NR | artifact |  |  |  |  |  | artifact (reach), ingested from legs/reach_read.py: no kit cells |
| EP | artifact |  |  |  |  |  | artifact (endpoint), ingested from legs/endpoint.py: no kit cells |
| Q | artifact |  |  |  |  |  | artifact (sensq), ingested from legs/vqp_qpd.py: no kit cells |
| H5 | ensemble | 5 | 3 | 2 | 0.06 | 0.17 | corun/QB=3 exclusive/QB=2 |
| H5R | artifact |  |  |  |  |  | artifact (rows), ingested from legs/runcells_qpd.sh: no kit cells |

Wall estimates: unknown (no store given); every cell is counted at its wall cap, so the hours are upper bounds. No tier ceiling is configured, so the cost cannot refuse (C-17).

## Check (C-13 .. C-17)

No findings.
