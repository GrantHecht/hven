# kernel-fix fixtures

D4QP dumps (`docs/qp-dump-format.md`) copied verbatim for `tests/qp/test_walk_kernel_fix.cpp`: the
v0.2.1 repairs of the walk found by the audit of every SQP subproblem on the TRAIN problems
(every walk QP of the 119 TRAIN cells dumped in both modes, keys off, at 89ff459d7).

| fixture | source | what it is |
|---|---|---|
| `Kq_MSS1_m16_main.txt` | MSS1, label `sqp-qn`, major 16, main QP | convex (H = 90 I, a reset L-BFGS), 90 variables, 73 equality rows of numerical rank 56 (singular values 4.8e-5, then 3.7e-13 and below; rows of norm down to 1e-35), trust region 0.1 inactive. Optimum q = -0.14149 (rank-56 projection). At 89ff459d7 the walk returned kOptimal at q = 1.3322, best-multiplier stationarity 6.7 (0.96 of the data scale 7.0), multipliers 4.9e70. |
| `Kq_MSS1_m30_main.txt` | MSS1, label `sqp-qn`, major 30, main QP | the same structure; at 89ff459d7 kOptimal through the terminal mu-free rescue, best-multiplier stationarity 0.56 of the data scale. |
