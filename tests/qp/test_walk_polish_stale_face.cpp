// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE TERMINAL POLISH ON A FACE THAT MOVED AFTER ITS EQP. Three small QPs, kept verbatim (exact
// hex) from the QPD seeded random-QP search, on which the walk's certified exit reached the polish
// with the pass's EQP answer solved on a SMALLER working set than the one it was about to be priced
// on: the pass stood still (zero motion), snapped onto that answer, and the shift homotopy then
// added the rows the snapped point violated -- so stage 1 indexed the answer's working-row
// multipliers past their end (a Debug abort on Eigen's index assert; a wild read in Release). The
// fixtures assert only what is backend-independent: the solve returns a finite point of the right
// shape on both working-set algebras. +-0x1.93e5939a08ceap+99 is the search's +-1e30 (no bound).

#include <initializer_list>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/walk_engine.h>

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;

namespace {

Eigen::MatrixXd rows_of(Index rows, Index cols, std::initializer_list<double> v) {
    Eigen::MatrixXd m(rows, cols);
    auto it = v.begin();
    for (Index r = 0; r < rows; ++r) {
        for (Index c = 0; c < cols; ++c) {
            m(r, c) = *it++;
        }
    }
    return m;
}

Vec vec_of(std::initializer_list<double> v) {
    Vec out(static_cast<Index>(v.size()));
    Index k = 0;
    for (const double d : v) {
        out(k++) = d;
    }
    return out;
}

// The search's own construction: dense blocks through sparseView(), so the sparsity pattern (exact
// zeros dropped) is the one the search solved.
QpProblem dense_qp(Index n, Index me, Index mi, std::initializer_list<double> h_upper,
                   std::initializer_list<double> g, std::initializer_list<double> ae,
                   std::initializer_list<double> be, std::initializer_list<double> ai,
                   std::initializer_list<double> bi, std::initializer_list<double> lower,
                   std::initializer_list<double> upper) {
    QpProblem qp;
    qp.H = rows_of(n, n, h_upper).sparseView();
    qp.g = vec_of(g);
    qp.Ae = rows_of(me, n, ae).sparseView();
    qp.be = vec_of(be);
    qp.Ai = rows_of(mi, n, ai).sparseView();
    qp.bi = vec_of(bi);
    qp.lower = vec_of(lower);
    qp.upper = vec_of(upper);
    return qp;
}

// clang-format off
// S-1 seed 1002099: n = 5, me = 2, mi = 6.
QpProblem s1_seed_1002099() {
    return dense_qp(5, 2, 6,
        /* H, upper */ {
         0x1.999aa60913a5p-4, 0x1.999999999999ap-4, -0x1.999999999999ap-4, 0x1.999999999999ap-4, 0x1.999999999999ap-4,
         0x0p+0, 0x1.9a027525460abp-4, -0x1.999999999999ap-4, 0x1.999999999999ap-4, 0x1.999999999999ap-4,
         0x0p+0, 0x0p+0, 0x1.c28f5c28f5c29p-4, -0x1.999999999999ap-4, -0x1.999999999999ap-4,
         0x0p+0, 0x0p+0, 0x0p+0, 0x1.999aa60913a5p-4, 0x1.999999999999ap-4,
         0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x1.c28f5c28f5c29p-4},
        /* g */ {0x1.b22fd4cef4188p-2, 0x1.fb29b888a3377p-2, -0x1.1a3fdb354030cp-2, 0x1.d1f50bfce49cbp-2, 0x1.16f91491d5aeep-1},
        /* Ae */ {
         0x0p+0, 0x0p+0, 0x0p+0, -0x1p+0, 0x1p+1,
         0x0p+0, 0x1p+0, 0x0p+0, 0x0p+0, -0x1p+1},
        /* be */ {-0x1.8p+1, 0x1p+2},
        /* Ai */ {
         0x1p+0, 0x0p+0, 0x1p+0, -0x1p+0, 0x0p+0,
         0x0p+0, 0x1p+0, 0x0p+0, 0x0p+0, 0x1p+1,
         0x1p+1, 0x1p+0, 0x0p+0, 0x1p+1, 0x1p+1,
         0x1.8p+1, 0x0p+0, 0x1.8p+1, -0x1.8p+1, 0x0p+0,
         0x1p+0, 0x1p+0, 0x1p+0, -0x1.ffff9b56323bcp-1, -0x1p+1,
         0x0p+0, 0x1p+0, -0x1.a36e2eb1c432dp-14, -0x1p+0, 0x1p+2},
        /* bi */ {-0x1p+1, -0x1p+2, -0x1.ffffffffff6c4p+2, -0x1.7fffffffff42p+2, 0x1.ffffcdab191dep+0, -0x1.bffcb923a21ddp+2},
        /* lower */ {-0x1p+1, -0x1p+0, -0x1.93e5939a08ceap+99, -0x1p+0, -0x1p+1},
        /* upper */ {-0x1p+0, 0x1p+1, -0x1p+0, 0x1p+1, 0x1p+0});
}

// S-1 seed 136513: n = 6, me = 0, mi = 10.
QpProblem s1_seed_136513() {
    return dense_qp(6, 0, 10,
        /* H, upper */ {
         0x1p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x1.999aa60913a5p-4, 0x1.999999999999ap-4, -0x1.999999999999ap-4, -0x1.999999999999ap-4, 0x0p+0,
         0x0p+0, 0x0p+0, 0x1.999aa60913a5p-4, -0x1.999999999999ap-4, -0x1.999999999999ap-4, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, 0x1.c28f5c28f5c29p-4, 0x1.999999999999ap-4, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x1.c28f5c28f5c29p-4, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x1.47ae147ae147bp-7},
        /* g */ {-0x1.5a7fcfffd1242p+1, -0x1.ed88b8911df16p+0, -0x1.e796c60eb305fp+0, 0x1.09c849e79556bp+1, 0x1.119e5e76ca68p+1, -0x1.20896e88ce1e2p-3},
        /* Ae */ {},
        /* be */ {},
        /* Ai */ {
         0x0p+0, 0x0p+0, 0x0p+0, -0x1p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x0p+0, -0x1p+1, -0x1p+0, 0x0p+0, -0x1p+1,
         0x0p+0, 0x0p+0, -0x1.8p+2, -0x1.8p+1, 0x0p+0, -0x1.8p+2,
         0x0p+0, 0x0p+0, -0x1p+1, -0x1p+1, 0x1.a36e2eb1c432dp-14, -0x1p+1,
         0x0p+0, -0x1.92a737110e454p-19, -0x1p+1, -0x1p+1, 0x0p+0, -0x1p+1,
         0x0p+0, 0x0p+0, 0x0p+0, -0x1.0624dd2f1a9fcp-10, 0x0p+0, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, -0x1p+1, 0x0p+0, 0x0p+0,
         0x0p+0, 0x0p+0, -0x1.000002843ebe8p+1, -0x1p+1, 0x0p+0, -0x1p+1,
         0x0p+0, 0x0p+0, 0x0p+0, -0x1p+0, 0x0p+0, 0x0p+0,
         0x1p+1, -0x1p+0, -0x1p+1, -0x1p+1, 0x1p+1, -0x1p+1},
        /* bi */ {-0x1.ffffffffffc7bp-1, -0x1.3fffffffffb9ap+2, -0x1.ep+3, -0x1.7ffcb923a2724p+2, -0x1.7ffff36ac4a15p+2, -0x1.0624dd2f1a9fcp-10, -0x1p+1, -0x1.800002843e3fdp+2, -0x1.fffffffffdcd1p-1, 0x1.8p+1},
        /* lower */ {0x0p+0, -0x1.93e5939a08ceap+99, -0x1p+0, 0x1p+0, 0x1p+1, -0x1.93e5939a08ceap+99},
        /* upper */ {0x1.8p+1, 0x1.93e5939a08ceap+99, 0x1p+2, 0x1.93e5939a08ceap+99, 0x1.93e5939a08ceap+99, 0x1p+0});
}

// S-1 seed 254806: n = 5, me = 1, mi = 6.
QpProblem s1_seed_254806() {
    return dense_qp(5, 1, 6,
        /* H, upper */ {
         0x1.a36e2eb1c432dp-14, 0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x1.a36e2eb1c432dp-14, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x0p+0, 0x1.a36e2eb1c432dp-14, 0x0p+0, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, 0x1.47ae147ae147bp-7, 0x0p+0,
         0x0p+0, 0x0p+0, 0x0p+0, 0x0p+0, 0x1p+0},
        /* g */ {0x1.64f49ea04af8bp-6, -0x1.201b16efe6866p-7, -0x1.61b20c268e5ep-16, -0x1.7e346305a6c29p-4, -0x1.9f82e11987bc9p+3},
        /* Ae */ {
         0x0p+0, -0x1p+0, 0x0p+0, 0x0p+0, 0x0p+0},
        /* be */ {0x0p+0},
        /* Ai */ {
         0x0p+0, 0x1p+0, 0x0p+0, 0x0p+0, 0x1p+0,
         0x0p+0, -0x1.8p+1, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x1.0624dd2f1a9fcp-10, 0x0p+0, 0x0p+0, 0x1.0624dd2f1a9fcp-10,
         0x1.4f8b588e368f1p-17, -0x1p+1, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, -0x1.0624dd2f1a9fcp-10, 0x0p+0, 0x0p+0, 0x0p+0,
         0x0p+0, 0x1p+1, -0x1.92a737110e454p-19, 0x0p+0, 0x1p+1},
        /* bi */ {0x0p+0, 0x1.51c51ce3718e2p-42, 0x0p+0, -0x1.4f8b588e368f1p-16, 0x0p+0, -0x1.92a7338c55cbfp-19},
        /* lower */ {-0x1p+1, -0x1p+1, -0x1p+1, -0x1p+0, 0x0p+0},
        /* upper */ {0x1.93e5939a08ceap+99, 0x1.93e5939a08ceap+99, 0x1.93e5939a08ceap+99, -0x1p+0, 0x0p+0});
}
// clang-format on

QpOptions with_algebra(QpWorkingSetAlgebra a) {
    QpOptions o;
    o.working_set_algebra = a;
    return o;
}

// `polish_solves[a]` is the number of terminal-polish stage-2 re-solves the solve must have made on
// algebra `a` (index 0 = kSchurBorder, 1 = kRefactorize, the order the loop runs them); -1 = not
// asserted. That counter is the witness of the stale-face fallback: stage 1 prices the pass's EQP
// answer only on the face it was solved on, so on these QPs (where the face grew after the answer)
// it is REFUSED and the polish falls to stage 2, which re-solves the face the walk stands on and is
// counted in terminal_polish_solves. A build that skipped the terminal polish, or dropped stage 2,
// would read 0 here. Every counted stage-2 solve is also decided (adopted or rejected), which is
// asserted too. WHAT IS NOT ASSERTED: adopted vs rejected (the verdict on the re-solved point is a
// numerical judgement that moves with the factorization backend), and the count on a cell whose
// observed run ends before the polish (seed 254806 on kSchurBorder ends status 3 with no polish on
// Linux/MKL). The counts below were observed on Linux/MKL (Debug and Release); they are NOT
// asserted on Apple (Accelerate walks its own path and no value has been observed there:
// UNOBSERVED, never assumed).
void expect_returns_finite(const QpProblem &qp, const Index (&polish_solves)[2]) {
    int slot = 0;
    for (const QpWorkingSetAlgebra a :
         {QpWorkingSetAlgebra::kSchurBorder, QpWorkingSetAlgebra::kRefactorize}) {
        SCOPED_TRACE(a == QpWorkingSetAlgebra::kSchurBorder ? "schur-border" : "refactorize");
        const QpSolution s = QpEngine(with_algebra(a), 0, hven::linear::DensePolicy::kNever,
                                      hven::detail::QpExperimental{})
                                 .solve(qp);
        ASSERT_EQ(s.x.size(), qp.n());
        EXPECT_TRUE(s.x.allFinite());
        EXPECT_EQ(s.lambda_i.size(), qp.mi());
        EXPECT_EQ(s.lambda_e.size(), qp.me());
        EXPECT_EQ(s.z.size(), qp.n());
#ifndef __APPLE__
        if (polish_solves[slot] >= 0) {
            EXPECT_EQ(s.counters.diagnostics.terminal_polish_solves, polish_solves[slot]);
            EXPECT_EQ(s.counters.diagnostics.terminal_polish_adopted +
                          s.counters.diagnostics.terminal_polish_rejected,
                      s.counters.diagnostics.terminal_polish_solves);
        }
#else
        (void)polish_solves;
#endif
        ++slot;
    }
}

} // namespace

TEST(WalkPolishStaleFace, Seed1002099EmptyFaceGainsOneRow) {
    expect_returns_finite(s1_seed_1002099(), {2, 2});
}

TEST(WalkPolishStaleFace, Seed136513FaceOfTwoGainsOneRow) {
    expect_returns_finite(s1_seed_136513(), {1, 1});
}

TEST(WalkPolishStaleFace, Seed254806EmptyFaceGainsThreeRows) {
    expect_returns_finite(s1_seed_254806(), {-1, 1});
}
