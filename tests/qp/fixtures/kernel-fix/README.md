# kernel-fix fixtures

D4QP dumps (`docs/qp-dump-format.md`) copied verbatim for `tests/qp/test_walk_kernel_fix.cpp`: the
v0.2.1 repairs of the walk found by the audit of every SQP subproblem on the TRAIN problems
(every walk QP of the 119 TRAIN cells dumped in both modes, keys off, at 89ff459d7).

| fixture | source | what it is |
|---|---|---|
| `Kq_MSS1_m16_main.txt` | MSS1, label `sqp-qn`, major 16, main QP | convex (H = 90 I, a reset L-BFGS), 90 variables, 73 equality rows of numerical rank 56 (singular values 4.8e-5, then 3.7e-13 and below; rows of norm down to 1e-35), trust region 0.1 inactive. Optimum q = -0.14149 (rank-56 projection). At 89ff459d7 the walk returned kOptimal at q = 1.3322, best-multiplier stationarity 6.7 (0.96 of the data scale 7.0), multipliers 4.9e70. |
| `Kq_MSS1_m30_main.txt` | MSS1, label `sqp-qn`, major 30, main QP | the same structure; at 89ff459d7 kOptimal through the terminal mu-free rescue, best-multiplier stationarity 0.56 of the data scale. |
| `Kd_HS92_m105_main.txt` | HS92, label `default` + `experimental.sqp.trust_region_shrink_to_step=true`, major 105, main QP (H1 rerun, h1/d92) | nonconvex (H eigenvalues -0.091 twice), 6 variables, one inequality row of norm 2.2e-3, trust region 0.046. The default walk prices a release at a point that misses the working row by mu*lambda = 3e-6 and ends kNumericalError (re-entry at alpha = 0); under `qp.restore_face_before_pricing` it ends kOptimal at q = -1.5196e-5, a KKT point of the original data (primal 1e-15, best-multiplier stationarity 1e-15; the global minimum by face enumeration is -1.6226e-5). |
