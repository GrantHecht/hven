// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The kernel adapter on a low-rank quasi-Newton Hessian. Random data comes from a fixed seed; n
// is up to 12 and p and q range from 0 to 4.

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <span>
#include <tuple>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/qp/low_rank_hessian.h>
#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>
#include <hven/detail/sqp/quasi_newton/mixed_lift.h>

namespace {

using namespace hven;
using namespace hven::detail;

constexpr double kInf = std::numeric_limits<double>::infinity();

double random_normal(std::mt19937 &g) {
    std::normal_distribution<double> nd;
    return nd(g);
}

double random_unit(std::mt19937 &g) {
    std::uniform_real_distribution<double> ud(0.0, 1.0);
    return ud(g);
}

SpMatRM dense_sparse(const Eigen::MatrixXd &m) {
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < m.rows(); ++i) {
        for (Index j = 0; j < m.cols(); ++j) {
            if (m(i, j) != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j), m(i, j));
            }
        }
    }
    SpMatRM out(m.rows(), m.cols());
    out.setFromTriplets(t.begin(), t.end());
    out.makeCompressed();
    return out;
}

Eigen::MatrixXd B_from(const MixedLiftData &d, Index nb) {
    Eigen::MatrixXd b = Eigen::MatrixXd::Zero(nb, nb);
    if (d.diag.size() == 0) {
        b.diagonal().setConstant(d.sigma);
    } else {
        b.diagonal() = d.diag;
        for (Index r = 0; r < d.base.outerSize(); ++r) {
            for (SpMatRM::InnerIterator e(d.base, r); e; ++e) {
                b(e.row(), e.col()) += e.value();
                if (e.row() != e.col()) {
                    b(e.col(), e.row()) += e.value();
                }
            }
        }
    }
    if (d.u_plus.cols() > 0) {
        b += d.u_plus * d.theta_plus.asDiagonal() * d.u_plus.transpose();
    }
    if (d.v.cols() > 0) {
        b -= d.v * d.v.transpose();
    }
    return b;
}

Eigen::MatrixXd S_from(const MixedLiftData &d, Index nb) {
    Eigen::MatrixXd s = Eigen::MatrixXd::Zero(nb, nb);
    if (d.diag.size() == 0) {
        s.diagonal().setConstant(d.sigma);
    } else {
        s.diagonal() = d.diag;
        for (Index r = 0; r < d.base.outerSize(); ++r) {
            for (SpMatRM::InnerIterator e(d.base, r); e; ++e) {
                s(e.row(), e.col()) += e.value();
                if (e.row() != e.col()) {
                    s(e.col(), e.row()) += e.value();
                }
            }
        }
    }
    return s;
}

LowRankHessian low_rank_of(const MixedLiftData &d, Index nb) {
    return LowRankHessian{nb, d.u_plus, d.theta_plus, d.v};
}

void set_hessian(QpProblem &qp, const Eigen::MatrixXd &b, Index nb) {
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < nb; ++i) {
        for (Index j = i; j < nb; ++j) {
            if (b(i, j) != 0.0) {
                t.emplace_back(static_cast<int>(i), static_cast<int>(j), b(i, j));
            }
        }
    }
    qp.H = SpMatRM(qp.n(), qp.n());
    qp.H.setFromTriplets(t.begin(), t.end());
    qp.H.makeCompressed();
}

MixedLiftData make_lift(std::mt19937 &g, Index nb, Index p, Index q, bool pd) {
    MixedLiftData d;
    d.sigma = pd ? 4.0 : 0.5 + 2.0 * random_unit(g);
    d.u_plus.resize(nb, p);
    for (Index i = 0; i < nb; ++i) {
        for (Index k = 0; k < p; ++k) {
            d.u_plus(i, k) = random_normal(g);
        }
    }
    d.theta_plus.resize(p);
    for (Index k = 0; k < p; ++k) {
        d.theta_plus(k) = 0.2 + 2.0 * random_unit(g);
    }
    d.v.resize(nb, q);
    const double vscale = pd ? 0.05 : 0.5;
    for (Index i = 0; i < nb; ++i) {
        for (Index j = 0; j < q; ++j) {
            d.v(i, j) = vscale * random_normal(g);
        }
    }
    d.kappa_plus.resize(p);
    for (Index k = 0; k < p; ++k) {
        d.kappa_plus(k) = std::max(1e-12, 2.0 * d.u_plus.col(k).lpNorm<1>());
    }
    d.kappa_v.resize(q);
    for (Index j = 0; j < q; ++j) {
        d.kappa_v(j) = std::max(1e-12, 2.0 * d.v.col(j).lpNorm<1>());
    }
    if (!pd && (g() % 2 == 0)) {
        d.diag = Eigen::VectorXd::Zero(nb);
        for (Index i = 0; i < nb; ++i) {
            if (g() % 2 == 0) {
                d.diag(i) = 0.1 + random_unit(g);
            }
        }
        std::vector<Eigen::Triplet<double>> t;
        for (Index i = 0; i < nb; ++i) {
            for (Index j = i; j < nb; ++j) {
                if (g() % 5 == 0) {
                    t.emplace_back(static_cast<int>(i), static_cast<int>(j),
                                   0.2 * random_normal(g));
                }
            }
        }
        d.base.resize(nb, nb);
        d.base.setFromTriplets(t.begin(), t.end());
        d.base.makeCompressed();
    }
    return d;
}

struct Case {
    QpProblem qp;
    MixedLiftData d;
    Index nb = 0;
};

void fill_rows(std::mt19937 &g, QpProblem &qp, Index me, Index mi) {
    const Index n = qp.n();
    Eigen::MatrixXd ae = Eigen::MatrixXd::Zero(me, n);
    Eigen::MatrixXd ai = Eigen::MatrixXd::Zero(mi, n);
    for (Index i = 0; i < me; ++i) {
        for (Index j = 0; j < n; ++j) {
            ae(i, j) = random_normal(g);
        }
    }
    for (Index i = 0; i < mi; ++i) {
        for (Index j = 0; j < n; ++j) {
            ai(i, j) = random_normal(g);
        }
    }
    const Vec pref = qp.lower.cwiseMax(Vec::Zero(n)).cwiseMin(qp.upper);
    qp.Ae = dense_sparse(ae);
    qp.Ai = dense_sparse(ai);
    qp.be = ae * pref;
    qp.bi = ai * pref;
    for (Index i = 0; i < mi; ++i) {
        qp.bi(i) += 0.1 + 0.4 * random_unit(g);
    }
}

Case make_case(std::mt19937 &g, Index n, Index me, Index mi, Index p, Index q, bool pd) {
    Case c;
    c.nb = n;
    c.qp.g.resize(n);
    for (Index j = 0; j < n; ++j) {
        c.qp.g(j) = 2.0 * random_normal(g);
    }
    c.qp.lower = Vec::Constant(n, -kInf);
    c.qp.upper = Vec::Constant(n, kInf);
    for (Index j = 0; j < n; ++j) {
        if (random_unit(g) < 0.2) {
            continue;
        }
        c.qp.lower(j) = -(0.5 + 1.5 * random_unit(g));
        c.qp.upper(j) = 0.5 + 1.5 * random_unit(g);
    }
    c.d = make_lift(g, n, p, q, pd);
    set_hessian(c.qp, S_from(c.d, n), n);
    fill_rows(g, c.qp, me, mi);
    return c;
}

KernelQpAnswer solve_adapter(const QpProblem &qp, const LowRankHessian *low_rank, double radius) {
    KernelQpAdapter adapter{QpOptions{}};
    KernelQpRequest request{.qp = qp, .radius = radius, .low_rank = low_rank};
    return adapter.solve(request);
}

double max_abs_diff(const Vec &a, const Vec &b) {
    if (a.size() == 0 && b.size() == 0) {
        return 0.0;
    }
    if (a.size() != b.size()) {
        return std::numeric_limits<double>::infinity();
    }
    return (a - b).cwiseAbs().maxCoeff();
}

void expect_sizes(const QpSolution &s, const QpProblem &qp) {
    EXPECT_EQ(s.x.size(), qp.n());
    EXPECT_EQ(s.z.size(), qp.n());
    EXPECT_EQ(s.bound_state.size(), static_cast<std::size_t>(qp.n()));
    EXPECT_EQ(s.tr_active.size(), static_cast<std::size_t>(qp.n()));
    EXPECT_EQ(s.lambda_e.size(), qp.me());
    EXPECT_EQ(s.lambda_i.size(), qp.mi());
    EXPECT_EQ(s.ineq_active.size(), static_cast<std::size_t>(qp.mi()));
}

// ---- 1. KernelQpAdapter with and without the low-rank part -------------------------------

TEST(KernelLowRank, AdapterAgreesWithTheDirectMatrix) {
    std::mt19937 g(20261230);
    for (int tc = 0; tc < 12; ++tc) {
        const Index n = 2 + static_cast<Index>(g() % 7);
        const Index p = static_cast<Index>(g() % 5);
        const Index q = static_cast<Index>(g() % 5);
        const Index me = static_cast<Index>(g() % 3);
        const Index mi = static_cast<Index>(g() % 3);
        Case c = make_case(g, n, me, mi, p, q, true);
        const double radius = 0.5 + 1.5 * random_unit(g);
        QpProblem qp_plain = c.qp;
        set_hessian(qp_plain, B_from(c.d, n), n);
        const LowRankHessian lr = low_rank_of(c.d, n);
        KernelQpAnswer plain = solve_adapter(qp_plain, nullptr, radius);
        KernelQpAnswer split = solve_adapter(c.qp, &lr, radius);
        ASSERT_TRUE(plain.usable()) << to_string(plain.refusal);
        ASSERT_TRUE(split.usable()) << to_string(split.refusal);
        EXPECT_EQ(plain.solution.status, split.solution.status);
        EXPECT_EQ(plain.solution.status, QpStatus::kOptimal);
        EXPECT_LE(max_abs_diff(plain.solution.x, split.solution.x), 1e-8);
        EXPECT_LE(max_abs_diff(plain.solution.lambda_e, split.solution.lambda_e), 1e-6);
        EXPECT_LE(max_abs_diff(plain.solution.lambda_i, split.solution.lambda_i), 1e-6);
        EXPECT_LE(max_abs_diff(plain.solution.z, split.solution.z), 1e-6);
        expect_sizes(plain.solution, c.qp);
        expect_sizes(split.solution, c.qp);
        EXPECT_LE(split.solution.tr_active.size(), static_cast<std::size_t>(n));
        if (split.left_end) {
            expect_sizes(*split.left_end, c.qp);
        }
    }
}

// ---- 2. An infeasible QP ----------------------------------------------------------------

TEST(KernelLowRank, AnInfeasibleQpHasItsProofAcceptedWithTheLowRankPart) {
    std::mt19937 g(20261231);
    const Index n = 3;
    const Index p = 2;
    const Index q = 1;
    MixedLiftData d = make_lift(g, n, p, q, true);
    QpProblem qp;
    qp.g.resize(n);
    for (Index j = 0; j < n; ++j) {
        qp.g(j) = random_normal(g);
    }
    qp.lower = Vec::Constant(n, -kInf);
    qp.upper = Vec::Constant(n, kInf);
    set_hessian(qp, S_from(d, n), n);
    Eigen::MatrixXd ai = Eigen::MatrixXd::Zero(2, n);
    ai(0, 0) = 1.0;
    ai(1, 0) = -1.0;
    qp.Ai = dense_sparse(ai);
    qp.bi.resize(2);
    qp.bi(0) = 0.0;
    qp.bi(1) = -1.0;
    qp.Ae = SpMatRM(0, n);
    qp.be.resize(0);
    QpProblem qp_plain = qp;
    set_hessian(qp_plain, B_from(d, n), n);
    const LowRankHessian lr = low_rank_of(d, n);
    KernelQpAnswer plain = solve_adapter(qp_plain, nullptr, kInf);
    KernelQpAnswer split = solve_adapter(qp, &lr, kInf);
    ASSERT_TRUE(plain.usable()) << to_string(plain.refusal);
    ASSERT_TRUE(split.usable()) << to_string(split.refusal);
    EXPECT_EQ(plain.solution.status, QpStatus::kInfeasible);
    EXPECT_EQ(split.solution.status, QpStatus::kInfeasible);
    EXPECT_EQ(plain.proof_i.size(), qp.mi());
    EXPECT_EQ(split.proof_i.size(), qp.mi());
    EXPECT_TRUE(plain.proof_i.allFinite());
    EXPECT_TRUE(split.proof_i.allFinite());
}

// ---- 3. Two solves in a row through one adapter -----------------------------------------

TEST(KernelLowRank, ChangingTheLowRankPartKeepsTheAnswer) {
    std::mt19937 g(20261232);
    const Index n = 5;
    Case c1 = make_case(g, n, 1, 2, 1, 1, true);
    Case c2 = make_case(g, n, 1, 2, 3, 2, true);
    // The same caller's problem, with each model's matrix.
    c2.qp.g = c1.qp.g;
    c2.qp.lower = c1.qp.lower;
    c2.qp.upper = c1.qp.upper;
    c2.qp.Ae = c1.qp.Ae;
    c2.qp.Ai = c1.qp.Ai;
    c2.qp.be = c1.qp.be;
    c2.qp.bi = c1.qp.bi;
    set_hessian(c1.qp, S_from(c1.d, n), n);
    set_hessian(c2.qp, S_from(c2.d, n), n);
    const LowRankHessian lr1 = low_rank_of(c1.d, n);
    const LowRankHessian lr2 = low_rank_of(c2.d, n);
    const double radius = 1.5;
    KernelQpAdapter shared{QpOptions{}};
    KernelQpAnswer first =
        shared.solve(KernelQpRequest{.qp = c1.qp, .radius = radius, .low_rank = &lr1});
    ASSERT_TRUE(first.usable()) << to_string(first.refusal);
    KernelQpAnswer second =
        shared.solve(KernelQpRequest{.qp = c2.qp, .radius = radius, .low_rank = &lr2});
    KernelQpAnswer fresh = solve_adapter(c2.qp, &lr2, radius);
    ASSERT_TRUE(second.usable()) << to_string(second.refusal);
    ASSERT_TRUE(fresh.usable()) << to_string(fresh.refusal);
    EXPECT_EQ(second.solution.status, fresh.solution.status);
    EXPECT_LE(max_abs_diff(second.solution.x, fresh.solution.x), 1e-8);
    EXPECT_LE(max_abs_diff(second.solution.lambda_e, fresh.solution.lambda_e), 1e-6);
    EXPECT_LE(max_abs_diff(second.solution.lambda_i, fresh.solution.lambda_i), 1e-6);
    EXPECT_LE(max_abs_diff(second.solution.z, fresh.solution.z), 1e-6);
}

TEST(KernelLowRank, CheckMixedLiftDataRefusesEachViolation) {
    const auto make = []() {
        MixedLiftData d;
        d.sigma = 2.0;
        d.u_plus = Eigen::MatrixXd::Zero(3, 1);
        d.u_plus(0, 0) = 1.0;
        d.theta_plus = Eigen::VectorXd::Ones(1);
        d.v = Eigen::MatrixXd::Zero(3, 1);
        d.v(1, 0) = 0.5;
        d.kappa_plus = Eigen::VectorXd::Constant(1, 4.0);
        d.kappa_v = Eigen::VectorXd::Constant(1, 4.0);
        return d;
    };
    EXPECT_EQ(check_mixed_lift_data(make(), 3), (std::vector<Index>{0, 1, 2}));
    {
        MixedLiftData d = make();
        d.support = {0, 2};
        d.u_plus.row(1).setZero();
        d.v.row(1).setZero();
        EXPECT_EQ(check_mixed_lift_data(d, 3), (std::vector<Index>{0, 2}));
    }

    struct Case {
        const char *what;
        Index n_struct;
        void (*mutate)(MixedLiftData &);
    };
    const Case cases[] = {
        {"sigma zero", 3, [](MixedLiftData &d) { d.sigma = 0.0; }},
        {"sigma not finite", 3, [](MixedLiftData &d) { d.sigma = kInf; }},
        {"theta_plus size", 3, [](MixedLiftData &d) { d.theta_plus.resize(2); }},
        {"theta_plus not positive", 3, [](MixedLiftData &d) { d.theta_plus(0) = 0.0; }},
        {"theta_plus not finite", 3, [](MixedLiftData &d) { d.theta_plus(0) = kInf; }},
        {"u_plus rows", 3, [](MixedLiftData &d) { d.u_plus.conservativeResize(2, 1); }},
        {"v rows", 3, [](MixedLiftData &d) { d.v.conservativeResize(2, 1); }},
        {"aux with n_struct zero", 0,
         [](MixedLiftData &d) {
             d.u_plus.conservativeResize(0, 1);
             d.v.conservativeResize(0, 1);
         }},
        {"u_plus not finite", 3, [](MixedLiftData &d) { d.u_plus(0, 0) = kInf; }},
        {"v not finite", 3,
         [](MixedLiftData &d) { d.v(1, 0) = std::numeric_limits<double>::quiet_NaN(); }},
        {"diag size", 3, [](MixedLiftData &d) { d.diag = Eigen::VectorXd::Ones(2); }},
        {"diag negative", 3,
         [](MixedLiftData &d) {
             d.diag = Eigen::VectorXd::Ones(3);
             d.diag(1) = -1.0;
         }},
        {"diag not finite", 3,
         [](MixedLiftData &d) {
             d.diag = Eigen::VectorXd::Ones(3);
             d.diag(1) = kInf;
         }},
        {"base without diag", 3,
         [](MixedLiftData &d) {
             std::vector<Eigen::Triplet<double>> t;
             t.emplace_back(0, 0, 1.0);
             d.base.resize(3, 3);
             d.base.setFromTriplets(t.begin(), t.end());
         }},
        {"base size", 3,
         [](MixedLiftData &d) {
             d.diag = Eigen::VectorXd::Ones(3);
             d.base.resize(2, 2);
         }},
        {"base below diagonal", 3,
         [](MixedLiftData &d) {
             d.diag = Eigen::VectorXd::Ones(3);
             std::vector<Eigen::Triplet<double>> t;
             t.emplace_back(1, 0, 1.0);
             d.base.resize(3, 3);
             d.base.setFromTriplets(t.begin(), t.end());
         }},
        {"base not finite", 3,
         [](MixedLiftData &d) {
             d.diag = Eigen::VectorXd::Ones(3);
             std::vector<Eigen::Triplet<double>> t;
             t.emplace_back(0, 0, kInf);
             d.base.resize(3, 3);
             d.base.setFromTriplets(t.begin(), t.end());
         }},
        {"support out of range", 3, [](MixedLiftData &d) { d.support = {3}; }},
        {"support not ascending", 3, [](MixedLiftData &d) { d.support = {2, 1}; }},
        {"support row nonzero in u_plus", 3, [](MixedLiftData &d) { d.support = {1, 2}; }},
        {"support row nonzero in v", 3, [](MixedLiftData &d) { d.support = {0, 2}; }},
    };
    for (const Case &c : cases) {
        MixedLiftData d = make();
        c.mutate(d);
        EXPECT_THROW(check_mixed_lift_data(d, c.n_struct), std::invalid_argument) << c.what;
    }
}

MixedLiftData exact_lift_data() {
    const Index n = 3;
    MixedLiftData d;
    d.sigma = 1.0;
    d.u_plus.resize(n, 2);
    d.u_plus << 0.5, -0.25, 0.25, 0.5, -0.5, 0.25;
    d.theta_plus.resize(2);
    d.theta_plus << 0.5, 0.25;
    d.v.resize(n, 1);
    d.v << 0.25, -0.5, 0.25;
    return d;
}

QpProblem exact_scalar_qp(const MixedLiftData &d) {
    const Index n = 3;
    QpProblem qp;
    qp.g = (Vec(3) << 0.25, -0.5, 0.125).finished();
    qp.lower = Vec::Constant(n, -1.0);
    qp.upper = Vec::Constant(n, 1.0);
    qp.Ae = SpMatRM(0, n);
    qp.be.resize(0);
    qp.Ai = SpMatRM(0, n);
    qp.bi.resize(0);
    set_hessian(qp, S_from(d, n), n);
    return qp;
}

// The exact factor readings agree with the assembled B when the entries are small multiples of
// 1/4, and the upper bound lies over the exact value within four units in the last place.
TEST(KernelLowRank, FactorReadingsMatchTheAssembledMatrixExactly) {
    const Index n = 3;
    MixedLiftData d = exact_lift_data();
    const LowRankHessian lr = low_rank_of(d, n);
    QpProblem qp_s = exact_scalar_qp(d);
    QpProblem qp_b = qp_s;
    set_hessian(qp_b, B_from(d, n), n);
    QpSolution answer;
    answer.x = (Vec(3) << 0.5, -0.25, 0.75).finished();
    answer.lambda_e.resize(0);
    answer.lambda_i.resize(0);
    const ZeroStepReading rz_b = read_against_zero(qp_b, answer, 1e-6);
    const ZeroStepReading rz_s = read_against_zero(qp_s, answer, 1e-6, &lr);
    EXPECT_EQ(rz_b.read, rz_s.read);
    EXPECT_EQ(rz_b.holds(), rz_s.holds());

    ExactAccumulator twice;
    const auto add_twice = [&](ExactAccumulator &acc, bool negate) {
        for (Index i = 0; i < n; ++i) {
            for (SpMatRM::InnerIterator it(qp_b.H, i); it; ++it) {
                const double both = 2.0 * it.value();
                if (it.col() != i && std::isfinite(both)) {
                    acc.add_product({answer.x(i), both, answer.x(it.col())}, negate);
                    continue;
                }
                acc.add_product({answer.x(i), it.value(), answer.x(it.col())}, negate);
                if (it.col() != i) {
                    acc.add_product({answer.x(i), it.value(), answer.x(it.col())}, negate);
                }
            }
            acc.add_product({2.0, qp_b.g(i), answer.x(i)}, negate);
        }
    };
    add_twice(twice, false);
    const double exact_q = 0.5 * twice.value();
    ExactAccumulator diff;
    diff.add_product({2.0, rz_s.value_hi});
    add_twice(diff, true);
    const ExactSign rest = diff.sign();
    EXPECT_TRUE(rest == ExactSign::kZero || rest == ExactSign::kPositive);
    const double ulp = std::nextafter(exact_q, kInf) - exact_q;
    EXPECT_LE(rz_s.value_hi - exact_q, 4.0 * ulp);

    QpOptions opts;
    WorkingSet ws(n, 0);
    const Vec le = Vec::Zero(0);
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(n);
    const TerminalCertificate cb =
        terminal_certificate(qp_b, ws, answer.x, le, li, z, opts, kInf, -1, true);
    const TerminalCertificate cs =
        terminal_certificate(qp_s, ws, answer.x, le, li, z, opts, kInf, -1, true, nullptr, &lr);
    EXPECT_EQ(cb.holds, cs.holds);
    EXPECT_EQ(cb.reason, cs.reason);
    EXPECT_EQ(cb.failed, cs.failed);
    const auto near = [](double a, double b) {
        EXPECT_LE(std::abs(a - b), 1e-13) << a << " vs " << b;
    };
    near(cb.curvature, cs.curvature);
    near(cb.row, cs.row);
    near(cb.bound, cs.bound);
    near(cb.stationarity, cs.stationarity);
    near(cb.complementarity, cs.complementarity);
    near(cb.sign, cs.sign);
}

// The same when large multipliers make the columns read exactly: the stationarity is the same
// double in both.
TEST(KernelLowRank, FactorReadingsMatchTheAssembledMatrixInExactColumns) {
    const Index n = 3;
    MixedLiftData d = exact_lift_data();
    const LowRankHessian lr = low_rank_of(d, n);
    QpProblem qp_s = exact_scalar_qp(d);
    qp_s.Ae = SpMatRM(1, n);
    qp_s.Ae.insert(0, 0) = 1.0;
    qp_s.Ae.insert(0, 1) = 0.5;
    qp_s.Ae.insert(0, 2) = 0.25;
    qp_s.Ae.makeCompressed();
    qp_s.be = Vec::Zero(1);
    QpProblem qp_b = qp_s;
    set_hessian(qp_b, B_from(d, n), n);

    const Vec x = (Vec(3) << 0.5, -0.25, 0.75).finished();
    const Vec le = (Vec(1) << 1e9).finished();
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(n);
    WorkingSet ws(n, 0);
    const TerminalCertificate cb =
        terminal_certificate(qp_b, ws, x, le, li, z, QpOptions{}, kInf, -1, true);
    const TerminalCertificate cs =
        terminal_certificate(qp_s, ws, x, le, li, z, QpOptions{}, kInf, -1, true, nullptr, &lr);
    EXPECT_GT(cb.exact_columns, 0);
    EXPECT_GT(cs.exact_columns, 0);
    EXPECT_EQ(cb.stationarity, cs.stationarity);
}

// The exact column reading agrees with the exact sum on a large low-rank problem.
TEST(KernelLowRank, LowRankExactColumnsAtFiveThousandMatchTheExactSum) {
    constexpr Index n = 5000;
    constexpr double kUnit = 0.5 * std::numeric_limits<double>::epsilon();
    Mat u = Mat::Constant(n, 1, 0.5);
    Vec theta = Vec::Constant(1, 2.0);
    Mat v = Mat::Constant(n, 1, 0.25);
    const LowRankHessian lr{n, u, theta, v};
    QpProblem qp;
    qp.H = SpMatRM(n, n);
    std::vector<Eigen::Triplet<double>> h;
    h.reserve(static_cast<std::size_t>(n));
    for (Index i = 0; i < n; ++i) {
        h.emplace_back(static_cast<int>(i), static_cast<int>(i), 1.0);
    }
    qp.H.setFromTriplets(h.begin(), h.end());
    qp.H.makeCompressed();
    qp.g = Vec::Zero(n);
    qp.Ae = SpMatRM(2, n);
    std::vector<Eigen::Triplet<double>> ae;
    ae.reserve(static_cast<std::size_t>(2 * n));
    for (Index i = 0; i < n; ++i) {
        ae.emplace_back(0, static_cast<int>(i), 1.0);
        ae.emplace_back(1, static_cast<int>(i), 1.0);
    }
    qp.Ae.setFromTriplets(ae.begin(), ae.end());
    qp.Ae.makeCompressed();
    qp.be = Vec::Zero(2);
    qp.Ai = SpMatRM(0, n);
    qp.bi.resize(0);
    qp.lower = Vec::Constant(n, -10.0);
    qp.upper = Vec::Constant(n, 10.0);
    const Vec x = Vec::Constant(n, 0.5);
    const Vec le = (Vec(2) << 1e9, -1e9).finished();
    const Vec li = Vec::Zero(0);
    const Vec z = Vec::Zero(n);
    const WorkingSet ws(n, 0);
    const TerminalCertificate c =
        terminal_certificate(qp, ws, x, le, li, z, QpOptions{}, kInf, -1, true, nullptr, &lr);
    EXPECT_GT(c.exact_columns, 0);
    ExactAccumulator exact;
    exact.add_product({1.0, x(0)});
    exact.add_product({qp.g(0)});
    for (Index row = 0; row < 2; ++row) {
        exact.add_product({1.0, le(row)});
    }
    for (Index i = 0; i < n; ++i) {
        exact.add_product({u(0, 0) * theta(0), u(i, 0), x(i)});
        exact.add_product({v(0, 0), v(i, 0), x(i)}, /*negate=*/true);
    }
    const double exact_residual = exact.value();
    const double s_data = std::max(1.0, std::abs(exact_residual));
    const double tol_level = 10.0 * QpOptions{}.optimality_tol * s_data;
    const double expected =
        std::max(0.0, std::abs(exact_residual) * (1.0 + 3.0 * kUnit) - tol_level) / s_data;
    EXPECT_NEAR(c.stationarity, expected, 1e-12);
}

// S = I with one v of norm 2 makes B indefinite: without a declaration the adapter calls nothing
// convex and has no structural ground.
TEST(KernelLowRank, IndefiniteLowRankIsNotCalledConvex) {
    Mat u = Mat::Zero(1, 0);
    Vec theta(0);
    Mat v(1, 1);
    v(0, 0) = 2.0;
    const LowRankHessian lr{1, u, theta, v};
    QpProblem qp;
    qp.H = SpMatRM(1, 1);
    qp.H.insert(0, 0) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Constant(1, 1.0);
    qp.lower = Vec::Constant(1, -1.0);
    qp.upper = Vec::Constant(1, 1.0);
    qp.Ae = SpMatRM(0, 1);
    qp.be.resize(0);
    qp.Ai = SpMatRM(0, 1);
    qp.bi.resize(0);
    KernelQpAdapter adapter{QpOptions{}};
    const KernelQpAnswer a = adapter.solve({.qp = qp, .low_rank = &lr});
    ASSERT_TRUE(a.usable()) << to_string(a.refusal);
    EXPECT_TRUE(a.solution.certificate.read);
    EXPECT_TRUE(a.solution.certificate.nonconvex);
    EXPECT_EQ(a.solution.second_order.value, QpSecondOrder::kUnverified);
    EXPECT_FALSE(a.solution.second_order.diagnostics.convexity_basis.has_value());
    EXPECT_FALSE(a.solution.second_order.diagnostics.hessian_declared_convex);
}

TEST(KernelLowRank, LowRankRequestsRefuseInconsistentData) {
    QpProblem qp;
    qp.H = SpMatRM(3, 3);
    qp.H.insert(0, 0) = 1.0;
    qp.H.insert(1, 1) = 1.0;
    qp.H.insert(2, 2) = 1.0;
    qp.H.makeCompressed();
    qp.g = Vec::Zero(3);
    qp.lower = Vec::Constant(3, -1.0);
    qp.upper = Vec::Constant(3, 1.0);
    qp.Ae = SpMatRM(0, 3);
    qp.be.resize(0);
    qp.Ai = SpMatRM(0, 3);
    qp.bi.resize(0);
    KernelQpAdapter adapter{QpOptions{}};
    const auto refuses = [&](const LowRankHessian &lr) {
        EXPECT_THROW((void)adapter.solve(KernelQpRequest{.qp = qp, .low_rank = &lr}),
                     std::invalid_argument);
    };
    {
        Mat u = Mat::Zero(2, 1);
        Vec theta = Vec::Ones(1);
        Mat v = Mat::Zero(3, 1);
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(3, 1);
        Vec theta = Vec::Ones(2);
        Mat v = Mat::Zero(3, 1);
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(3, 1);
        Vec theta = Vec::Zero(1);
        Mat v = Mat::Zero(3, 1);
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(3, 1);
        Vec theta = Vec::Constant(1, -1.0);
        Mat v = Mat::Zero(3, 1);
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(3, 1);
        Vec theta = Vec::Ones(1);
        Mat v = Mat::Zero(2, 1);
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(3, 1);
        Vec theta = Vec::Ones(1);
        Mat v = Mat::Zero(3, 1);
        v(1, 0) = std::numeric_limits<double>::quiet_NaN();
        refuses(LowRankHessian{3, u, theta, v});
    }
    {
        Mat u = Mat::Zero(4, 1);
        Vec theta = Vec::Ones(1);
        Mat v = Mat::Zero(4, 1);
        refuses(LowRankHessian{4, u, theta, v});
    }
}

} // namespace
