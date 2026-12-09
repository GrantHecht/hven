// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).
//
// THE FIXED-PATTERN PROTOTYPE (detail/kkt/kkt_factor.h, factorize_checked_padded). A
// bound-eliminated K is factored inside the full-variable pattern K_full, every
// non-kept row a decoupled pivot. These tests pin:
//   - EQUIVALENCE: solve_vec / solve_mat through the padded factor answer K's system to
//     rounding, and kkt_inertia() reports K's inertia exactly -- on a regularized K and on
//     a saddle point (zero (2,2) block);
//   - THE POINT: a sequence of different pinned sets over one K_full pays ONE backend
//     analysis, where the eliminated factorization pays one per pattern;
//   - THE FALLBACKS: a K the dense arm would take, and a non-finite K, are factored
//     unpadded (no pad map left on the factor);
//   - THE CLEARING: an ordinary factorize_checked() afterwards leaves no pad map.

#include <cstdint>
#include <limits>
#include <set>
#include <vector>

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <hven/detail/kkt/kkt_factor.h>
#include <hven/linear/symmetric_factor.h>

using namespace hven;
using namespace hven::detail;
using hven::linear::DensePolicy;
using hven::linear::FactorizeOutcome;

namespace {

struct Lcg {
    std::uint64_t s;
    explicit Lcg(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ULL + 1) {}
    double next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(s >> 11) * 0x1p-53;
    }
};

// K_full = [[H + delta I, J^T], [J, -mu I]], upper triangle, every diagonal present.
SpMatRM make_full(Index n, Index m, std::uint64_t seed, double mu) {
    Lcg r(seed);
    std::vector<Eigen::Triplet<double>> t;
    for (Index i = 0; i < n; ++i) {
        t.emplace_back(i, i, 0.5 + r.next());
        for (Index d = 1; d <= 3; ++d) {
            if (i + d < n && r.next() < 0.35) {
                t.emplace_back(i, i + d, r.next() - 0.5);
            }
        }
    }
    for (Index j = 0; j < m; ++j) {
        std::set<Index> cols;
        while (cols.size() < 4) {
            cols.insert(static_cast<Index>(r.next() * static_cast<double>(n)) % n);
        }
        for (const Index c : cols) {
            t.emplace_back(c, n + j, r.next() + 0.25);
        }
        t.emplace_back(n + j, n + j, -mu);
    }
    SpMatRM K(n + m, n + m);
    K.setFromTriplets(t.begin(), t.end());
    K.makeCompressed();
    return K;
}

// The principal submatrix of K_full on `kept` (strictly increasing): what
// assemble_kkt's elimination produces for the variables NOT in `kept`.
SpMatRM principal(const SpMatRM &full, const std::vector<Index> &kept) {
    std::vector<Index> pos(static_cast<std::size_t>(full.rows()), -1);
    for (std::size_t i = 0; i < kept.size(); ++i) {
        pos[static_cast<std::size_t>(kept[i])] = static_cast<Index>(i);
    }
    std::vector<Eigen::Triplet<double>> t;
    for (Index r = 0; r < full.rows(); ++r) {
        const Index pr = pos[static_cast<std::size_t>(r)];
        if (pr < 0) {
            continue;
        }
        for (SpMatRM::InnerIterator it(full, r); it; ++it) {
            const Index pc = pos[static_cast<std::size_t>(it.col())];
            if (pc >= 0) {
                t.emplace_back(pr, pc, it.value());
            }
        }
    }
    const auto d = static_cast<Index>(kept.size());
    SpMatRM K(d, d);
    K.setFromTriplets(t.begin(), t.end());
    K.makeCompressed();
    return K;
}

// Variables pinned by `round`: a deterministic, round-dependent subset; every
// constraint row kept.
std::vector<Index> kept_for(Index n, Index m, int round) {
    std::vector<Index> kept;
    for (Index i = 0; i < n; ++i) {
        if ((i * 7 + round * 3) % 5 != 0) {
            kept.push_back(i);
        }
    }
    for (Index j = 0; j < m; ++j) {
        kept.push_back(n + j);
    }
    return kept;
}

Vec rhs_of(Index dim) {
    Vec b(dim);
    for (Index i = 0; i < dim; ++i) {
        b(i) = 1.0 + static_cast<double>(i % 7) / 7.0 - 0.3 * static_cast<double>(i % 3);
    }
    return b;
}

struct Case {
    const char *name;
    double mu;
};

class FixedPatternEquivalence : public ::testing::TestWithParam<Case> {};

TEST_P(FixedPatternEquivalence, PaddedSolvesAndInertiaAreTheEliminatedOnes) {
    const Index n = 220;
    const Index m = 90;
    const SpMatRM full = make_full(n, m, 5, GetParam().mu);
    KktFactor padded(0, DensePolicy::kNever);
    Index padded_analyses = 0;
    Index eliminated_analyses = 0;
    for (int round = 0; round < 4; ++round) {
        SCOPED_TRACE(::testing::Message() << "round " << round);
        const std::vector<Index> kept = kept_for(n, m, round);
        const SpMatRM K = principal(full, kept);
        const auto nf = static_cast<Index>(kept.size()) - m;

        KktFactor plain(0, DensePolicy::kNever);
        {
            const hven::linear::AnalysisTally a;
            ASSERT_EQ(factorize_checked(plain, K, DenseShiftSite{nf}).status,
                      FactorizeOutcome::Status::kOk);
            eliminated_analyses += a.analyses();
        }
        {
            const hven::linear::AnalysisTally a;
            ASSERT_EQ(factorize_checked_padded(padded, K, full, kept, DenseShiftSite{nf}).status,
                      FactorizeOutcome::Status::kOk);
            padded_analyses += a.analyses();
        }
        ASSERT_EQ(padded.pad_dim, full.rows());
        ASSERT_EQ(padded.pad_kept, kept);

        const auto ip = kkt_inertia(padded);
        const auto ie = kkt_inertia(plain);
        ASSERT_EQ(ie.state, hven::linear::InertiaEvidence::State::kObserved);
        EXPECT_EQ(ip.state, ie.state);
        EXPECT_EQ(ip.positive, ie.positive);
        EXPECT_EQ(ip.negative, ie.negative);
        EXPECT_EQ(ip.zero, ie.zero);
        EXPECT_EQ(ip.positive, nf);
        EXPECT_EQ(ip.negative, m);

        const Vec b = rhs_of(K.rows());
        const Vec xp = solve_vec(padded, b);
        const Vec xe = solve_vec(plain, b);
        ASSERT_EQ(xp.size(), K.rows());
        const double scale = std::max(1.0, xe.cwiseAbs().maxCoeff());
        EXPECT_LE((xp - xe).cwiseAbs().maxCoeff(), 1e-10 * scale);
        // Against K itself, not only against the other factorization.
        const Vec r = b - K.selfadjointView<Eigen::Upper>() * xp;
        EXPECT_LE(r.cwiseAbs().maxCoeff(), 1e-10 * (1.0 + b.cwiseAbs().maxCoeff()));

        Mat B(K.rows(), 2);
        B.col(0) = b;
        B.col(1) = b.reverse();
        Mat Xp;
        Mat Xe;
        solve_mat(padded, B, Xp);
        solve_mat(plain, B, Xe);
        ASSERT_EQ(Xp.rows(), K.rows());
        EXPECT_LE((Xp - Xe).cwiseAbs().maxCoeff(), 1e-10 * std::max(1.0, Xe.cwiseAbs().maxCoeff()));
    }
    // THE POINT: one analysis for four pinned sets on the padded factor; the eliminated
    // factorization analyzed each of its four patterns.
    EXPECT_EQ(padded_analyses, 1);
    EXPECT_EQ(eliminated_analyses, 4);
}

INSTANTIATE_TEST_SUITE_P(QpLaCost, FixedPatternEquivalence,
                         ::testing::Values(Case{"regularized", 1e-8}, Case{"saddle", 0.0}),
                         [](const ::testing::TestParamInfo<Case> &info) {
                             return std::string(info.param.name);
                         });

TEST(FixedPatternFallbacks, ADenseSizedKIsFactoredUnpadded) {
    const Index n = 50;
    const Index m = 20;
    const SpMatRM full = make_full(n, m, 9, 1e-8);
    const std::vector<Index> kept = kept_for(n, m, 0);
    const SpMatRM K = principal(full, kept);
    KktFactor k(0, DensePolicy::kAuto); // K is under the SQP's dense threshold
    const FactorizeOutcome o = factorize_checked_padded(k, K, full, kept, DenseShiftSite{n});
    EXPECT_EQ(o.arm, hven::linear::FactorArm::kDense);
    EXPECT_EQ(k.pad_dim, 0);
    EXPECT_TRUE(k.pad_kept.empty());
}

TEST(FixedPatternFallbacks, ANonFiniteKIsFactoredUnpadded) {
    const Index n = 120;
    const Index m = 40;
    const SpMatRM full = make_full(n, m, 13, 1e-8);
    const std::vector<Index> kept = kept_for(n, m, 1);
    SpMatRM K = principal(full, kept);
    K.valuePtr()[0] = std::numeric_limits<double>::quiet_NaN();
    KktFactor k(0, DensePolicy::kNever);
    try {
        (void)factorize_checked_padded(k, K, full, kept, DenseShiftSite{n});
    } catch (const std::exception &) {
        // The backend's own response to a NaN; what matters is the map.
    }
    EXPECT_EQ(k.pad_dim, 0);
}

TEST(FixedPatternFallbacks, AnOrdinaryFactorizationClearsThePadMap) {
    const Index n = 150;
    const Index m = 50;
    const SpMatRM full = make_full(n, m, 17, 1e-8);
    const std::vector<Index> kept = kept_for(n, m, 2);
    const SpMatRM K = principal(full, kept);
    KktFactor k(0, DensePolicy::kNever);
    ASSERT_EQ(factorize_checked_padded(k, K, full, kept, DenseShiftSite{n}).status,
              FactorizeOutcome::Status::kOk);
    ASSERT_GT(k.pad_dim, 0);
    ASSERT_EQ(factorize_checked(k, K).status, FactorizeOutcome::Status::kOk);
    EXPECT_EQ(k.pad_dim, 0);
    EXPECT_TRUE(k.pad_kept.empty());
    EXPECT_EQ(solve_vec(k, rhs_of(K.rows())).size(), K.rows());
}

TEST(FixedPatternFallbacks, AKFullMissingAnEntryIsRefused) {
    const Index n = 130;
    const Index m = 30;
    const SpMatRM full = make_full(n, m, 21, 1e-8);
    std::vector<Index> kept = kept_for(n, m, 0);
    const SpMatRM K = principal(full, kept);
    // A K_full of the right order whose pattern is only the diagonal.
    SpMatRM diag(full.rows(), full.rows());
    diag.setIdentity();
    diag.makeCompressed();
    KktFactor k(0, DensePolicy::kNever);
    EXPECT_THROW((void)factorize_checked_padded(k, K, diag, kept, DenseShiftSite{n}),
                 std::invalid_argument);
    kept[1] = kept[0];
    EXPECT_THROW((void)factorize_checked_padded(k, K, full, kept, DenseShiftSite{n}),
                 std::invalid_argument);
}

} // namespace
