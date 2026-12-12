// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The stationarity-witness reading (M8 QPC-S), fixtures F1-F22 as amended by settler C601.
//
// Two levels. The READING-LEVEL fixtures hand a hand-built exported point to
// detail::stationarity_witness_reading and read the tier it lands in; the ENGINE-LEVEL fixtures
// run QpEngine with the experimental key qp.stationarity_witness_reading on (QpExperimental) and
// read the qp.witness_* experimental counters (qp/support/witness_view.h). The reading is
// non-enforcing: no fixture here moves a status, and the neutrality ones (F18) pin that.
//
// Every expected outcome below was derived by hand from the design (v3 delta section 1, as
// amended); the derivation sits above the fixture. A fixture marked MUTATION KILLER names the
// mutation of src/qp/walk/stationarity_witness.cpp it exists to kill: tests/qp/witness_mutations
// applies each and requires its named test to fail.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/walk/stationarity_witness.h>
#include <hven/detail/qp/walk/walk_engine.h>

#ifndef HVEN_USE_ACCELERATE_LAPACK
#include <mkl_service.h>
#define HVEN_WITNESS_TEST_HAS_MKL 1
#endif

#include "qp/support/witness_view.h"
#include "support/mkl_threading.h"

using namespace hven;
using namespace hven::detail;
using hven::Index;
using hven::Vec;

namespace {

constexpr double kU = 0.5 * std::numeric_limits<double>::epsilon();
constexpr double kInfty = std::numeric_limits<double>::infinity();

using Trip = Eigen::Triplet<double>;

SpMatRM sparse_rm(Index rows, Index cols, const std::vector<Trip> &t) {
    SpMatRM m(rows, cols);
    m.setFromTriplets(t.begin(), t.end());
    return m;
}

// A QpProblem from triplets. `h` lists the UPPER triangle of H. Rows are `Ae x = 0`, `Ai x <= 0`
// unless a fixture overwrites be / bi; the box is the whole line unless it overwrites it.
QpProblem make_qp(Index n, const std::vector<Trip> &h, const Vec &g, Index me,
                  const std::vector<Trip> &ae, Index mi, const std::vector<Trip> &ai) {
    QpProblem qp;
    qp.H = sparse_rm(n, n, h);
    qp.g = g;
    qp.Ae = sparse_rm(me, n, ae);
    qp.be = Vec::Zero(me);
    qp.Ai = sparse_rm(mi, n, ai);
    qp.bi = Vec::Zero(mi);
    qp.lower = Vec::Constant(n, -kInfty);
    qp.upper = Vec::Constant(n, kInfty);
    return qp;
}

struct Pt {
    Vec x, le, li, z;
    std::vector<BoundState> bs;
    std::vector<Index> working;
};

Pt point(const QpProblem &qp) {
    Pt p;
    p.x = Vec::Zero(qp.n());
    p.le = Vec::Zero(qp.me());
    p.li = Vec::Zero(qp.mi());
    p.z = Vec::Zero(qp.n());
    p.bs.assign(static_cast<std::size_t>(qp.n()), BoundState::kFree);
    return p;
}

bool is_pass(WitnessTier t) {
    return t == WitnessTier::kColumnLocal || t == WitnessTier::kExact || t == WitnessTier::kFloor;
}

// THE PASS CONDITION, RE-DERIVED TEST-SIDE (review rider M4). For a pass tier, R(lambda*) is
// recomputed here from the reading's exported lambda_e / lambda_i (the exported multipliers for
// column_local) with the header's per-column formulas, independently of the library's evaluate():
// every FREE column must have max(0, |r| - c u m [- kappa_w u mA for floor]) <= tau t in the
// library's ratio form (0/0 = 0, e > 0 over t = 0 fails). Over free columns, not over C: a free
// column outside C touches no row of U and keeps its lambda^ terms, where it passed column-locally.
// Applied by read() to every reading-level fixture that passes, so a mutant whose candidate the
// library calls a pass but which does not meet the claim fails every passing fixture it touches.
void expect_pass_condition(const QpProblem &qp, const Pt &p, const StationarityWitnessReading &r,
                           const QpOptions &opts) {
    if (!is_pass(r.tier)) {
        return;
    }
    const Index n = qp.n();
    ASSERT_EQ(r.lambda_e.size(), qp.me());
    ASSERT_EQ(r.lambda_i.size(), qp.mi());
    const double tau = kCertificateGateStationarityFactor * opts.optimality_tol;
    const bool floor_tier = r.tier == WitnessTier::kFloor;
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * p.x;
    const SpMatRM h_abs = qp.H.cwiseAbs();
    const Vec mhg = h_abs.selfadjointView<Eigen::Upper>() * p.x.cwiseAbs() + qp.g.cwiseAbs();
    const Vec c = SpMatRM(h_abs.cwiseSign()).selfadjointView<Eigen::Upper>() * Vec::Ones(n) +
                  Vec::Constant(n, 1.0);
    for (Index i = 0; i < n; ++i) {
        if (p.bs[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        double atl = 0.0, mA = 0.0, ci = c(i);
        const auto add_rows = [&](const SpMatRM &A, const Vec &lam) {
            for (Index j = 0; j < A.rows(); ++j) {
                const double a = A.coeff(j, i);
                if (a != 0.0) {
                    atl += a * lam(j);
                    mA += std::abs(a) * std::abs(lam(j));
                    ci += 1.0;
                }
            }
        };
        add_rows(qp.Ae, r.lambda_e);
        add_rows(qp.Ai, r.lambda_i);
        const double res = hx(i) + qp.g(i) + atl;
        const double m = mhg(i) + mA;
        const double t = std::max({std::abs(qp.g(i)), std::abs(hx(i)), std::abs(atl)});
        const double allowance = ci * kU * m + (floor_tier ? kWitnessFloorFactor * kU * mA : 0.0);
        const double e = std::max(0.0, std::abs(res) - allowance);
        const double ratio = e == 0.0 ? 0.0 : (t > 0.0 ? e / (tau * t) : kInfty);
        EXPECT_LE(ratio, 1.0) << "pass condition fails at free column " << i
                              << ": |r| = " << std::abs(res) << ", allowance = " << allowance
                              << ", tau t = " << tau * t;
    }
}

StationarityWitnessReading read(const QpProblem &qp, const Pt &p,
                                const QpOptions &opts = QpOptions{}) {
    WorkingSet ws(qp.n(), qp.mi());
    ws.bound_state() = p.bs;
    for (Index r : p.working) {
        ws.add_ineq(r);
    }
    StationarityWitnessReading out =
        stationarity_witness_reading(qp, ws, p.x, p.le, p.li, p.z, opts);
    expect_pass_condition(qp, p, out, opts);
    return out;
}

Vec vec(std::initializer_list<double> v) {
    Vec out(static_cast<Index>(v.size()));
    Index i = 0;
    for (double d : v) {
        out(i++) = d;
    }
    return out;
}

Trip trip(Index r, Index c, double v) { return Trip(static_cast<int>(r), static_cast<int>(c), v); }

QpOptions on() { return QpOptions{}; }

// ---- the problems of the design's probes ----------------------------------------------------

// Probe W (F1): H = I, g = (-c, -c, big, big), rows e0: x0 - x1 + eps x2 = 0, e1: x2 + x3 = 0,
// the inequality x0 + x1 <= 0 NOT working. The exported point is x = 0, lambda_e = (le0, -big).
// By hand: r(lambda^) = (-c + le0, -c - le0, 0, 0) for le0 in {0, ...}: columns 0 and 1 want
// le0 = +c and le0 = -c: the least-squares residual is c. F = {0, 1}, C = {0,1,2,3} (eps != 0
// joins column 2, and e1 joins column 3), U = {e0, e1}.
QpProblem probe_w(double eps) {
    return make_qp(4, {trip(0, 0, 1), trip(1, 1, 1), trip(2, 2, 1), trip(3, 3, 1)},
                   vec({-0.1, -0.1, 1e13, 1e13}), 2,
                   {trip(0, 0, 1), trip(0, 1, -1), trip(0, 2, eps), trip(1, 2, 1), trip(1, 3, 1)},
                   1, {trip(0, 0, 1), trip(0, 1, 1)});
}

Pt probe_w_point(const QpProblem &qp, double le0) {
    Pt p = point(qp);
    p.le = vec({le0, -1e13});
    return p;
}

// ---- engine-level helpers --------------------------------------------------------------------

struct EngineOpts {
    QpOptions o;
    bool witness = false; // the experimental key qp.stationarity_witness_reading
};

EngineOpts engine_opts(bool witness, QpWorkingSetAlgebra alg) {
    EngineOpts e;
    e.o.working_set_algebra = alg;
    e.witness = witness;
    return e;
}

constexpr QpWorkingSetAlgebra kAlgebras[] = {QpWorkingSetAlgebra::kRefactorize,
                                             QpWorkingSetAlgebra::kSchurBorder};

QpSolution solve_with(const QpProblem &qp, const EngineOpts &e) {
    hven::detail::QpExperimental x;
    x.stationarity_witness_reading = e.witness;
    QpEngine engine{e.o, 0, hven::linear::DensePolicy::kNever, x};
    return engine.solve(qp);
}

QpSolution solve_with(const QpProblem &qp, const QpOptions &o) {
    return solve_with(qp, EngineOpts{o, false});
}

/// ineq_line_qp(c) plus x2 in [0, 10] with g2 = big (the pinned decoupled column): the
/// certificate tests' decoupled_ineq_qp.
QpProblem decoupled_ineq_qp(double c, double big) {
    QpProblem qp;
    const Index n = 3;
    qp.H = Eigen::MatrixXd::Identity(n, n).sparseView();
    qp.g = vec({-c, -c, big});
    Eigen::MatrixXd A(1, n);
    A << 1.0, 1.0, 0.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.lower = vec({-10.0, -10.0, 0.0});
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}

Index tier_sum(const hven::test::WitnessView &w) {
    return w.witness_column_local_passes + w.witness_exact_passes + w.witness_floor_passes +
           w.witness_component_only_k4 + w.witness_component_only_k8 +
           w.witness_component_only_k16 + w.witness_component_only_kinf +
           w.witness_rowless_refusals + w.witness_refusals + w.witness_size_skips +
           w.witness_numerical_skips;
}

} // namespace

// =============================================================================================
// F1 -- probe W (MUTATION KILLERS M1, M11). H's known false certificate stays a documented
// behaviour; the reading must NOT turn it into a pass. By hand (above probe_w): the
// least-squares residual is c = 0.1 on columns 0/1, the local floor (100 u mA with mA = |le0|
// small) is 0, the component floor 100 u (sum_U |a|) max_U |lambda| = 100 u 2e13 ~ 0.2 > 0.1.
// A8: the hard requirement is "no pass tier"; the bucket is recorded with the exported
// multipliers. With lambda_e0 = 0 the best candidates are indistinguishable at ulp level and the
// tier is component-only with an unbounded (kinf) requirement.
// =============================================================================================
TEST(StationarityWitness, F1_ProbeW_NoPassTier) {
    for (double eps : {1.0, 1e-200}) {
        SCOPED_TRACE(eps);
        const QpProblem qp = probe_w(eps);
        const Pt p = probe_w_point(qp, 0.0);
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_FALSE(is_pass(r.tier));
        EXPECT_EQ(r.failing_columns, 2);
        EXPECT_EQ(r.component_columns, 4);
        EXPECT_EQ(r.component_rows, 2);
        // The documented outcome at lambda_e0 = 0; the bucket is kinf (kappa_req unbounded:
        // the failing columns carry no multiplier magnitude of their own).
        EXPECT_EQ(r.tier, WitnessTier::kComponentOnly);
        EXPECT_EQ(r.bucket, 3);
        // And with a noisy exported multiplier the tier is still not a pass.
        const StationarityWitnessReading noisy = read(qp, probe_w_point(qp, 3e-5));
        EXPECT_FALSE(is_pass(noisy.tier));
    }
}

// =============================================================================================
// F2 -- probe Z (rowless). x = (1e-5, 1e-5, big), x2 pinned at its lower bound under
// z2 = big + 1, the inequality x0 + x1 <= 0 NOT working, so U is empty: no multiplier can touch
// columns 0 and 1, whose residual is -s/2 + O(s 1e-5) against t = s/2. Not a pass tier; a
// rowless refusal (recorded).
// =============================================================================================
TEST(StationarityWitness, F2_ProbeZ_RowlessRefusal) {
    for (const auto &[s, big] : {std::pair{1e-12, 1e6}, std::pair{1e-14, 1e4}}) {
        SCOPED_TRACE(s);
        QpProblem qp = make_qp(
            3,
            {trip(0, 0, s), trip(1, 1, s), trip(2, 2, 1.0), trip(0, 2, 1e-200), trip(1, 2, 1e-200)},
            vec({-s / 2, -s / 2, 1.0}), 0, {}, 1, {trip(0, 0, 1), trip(0, 1, 1)});
        qp.lower(2) = big; // the pinned column's bound is finite (x2 sits at it)
        Pt p = point(qp);
        p.x = vec({1e-5, 1e-5, big});
        p.bs[2] = BoundState::kAtLower;
        p.z = vec({0, 0, big + 1});
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_FALSE(is_pass(r.tier));
        EXPECT_EQ(r.tier, WitnessTier::kRowless);
    }
}

// =============================================================================================
// F3 -- the review's pattern-join probe (MUTATION KILLER M2, M4): decoupled_ineq_qp(0.1, 1e13)
// with H(0,2) = H(1,2) = coupling and x2 pinned; the unmoved start x = 0 and the inequality not
// working: U is empty, so a rowless refusal -- whatever the coupling. M4 (absorption over a
// non-working row) would absorb through the inactive row and pass.
// =============================================================================================
TEST(StationarityWitness, F3_ReviewProbe_RowlessRefusal) {
    for (double coupling : {1e-12, 1e-200}) {
        SCOPED_TRACE(coupling);
        QpProblem qp = decoupled_ineq_qp(0.1, 1e13);
        Eigen::MatrixXd Hd = Eigen::MatrixXd::Identity(3, 3);
        Hd(0, 2) = coupling;
        Hd(1, 2) = coupling;
        qp.H = Hd.triangularView<Eigen::Upper>().toDenseMatrix().sparseView();
        Pt p = point(qp);
        p.bs[2] = BoundState::kAtLower;
        p.z = vec({0, 0, 1e13});
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_EQ(r.tier, WitnessTier::kRowless);
        EXPECT_FALSE(is_pass(r.tier));
    }
}

// F4 -- decoupled c = 1e-6, big = 1e9 (MUTATION KILLER M3, a global u-floor): the free columns
// carry residual -c against t = c with the row inactive: rowless refusal.
TEST(StationarityWitness, F4_DecoupledSmallCRowlessRefusal) {
    const QpProblem qp = decoupled_ineq_qp(1e-6, 1e9);
    Pt p = point(qp);
    p.bs[2] = BoundState::kAtLower;
    p.z = vec({0, 0, 1e9});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kRowless);
}

// F5 -- the inflation recipe (the reviewer's): rows (1,1,0,0), (1,1+1e-10,0,0), (0,1,1,1),
// g = (dl, 0, -rho, rho), lambda^ = 0. Absorbing dl on column 0 needs multipliers ~dl/1e-10,
// which would inflate every other column's allowance; a from-scratch check refuses.
TEST(StationarityWitness, F5_InflationRecipeIsNotAPassTier) {
    for (const auto &[dl, rho] : {std::pair{1.0, 1e-5}, std::pair{1e-3, 1e-8}}) {
        SCOPED_TRACE(dl);
        const QpProblem qp =
            make_qp(4, {}, vec({dl, 0.0, -rho, rho}), 3,
                    {trip(0, 0, 1), trip(0, 1, 1), trip(1, 0, 1), trip(1, 1, 1 + 1e-10),
                     trip(2, 1, 1), trip(2, 2, 1), trip(2, 3, 1)},
                    0, {});
        const StationarityWitnessReading r = read(qp, point(qp));
        EXPECT_FALSE(is_pass(r.tier)) << static_cast<int>(r.tier);
    }
}

// =============================================================================================
// F6 -- the stale scale (MUTATION KILLERS M13, M13b). H = diag(0, 1), g = (-c, 0), one row
// (1, 1), lambda^ = L: column 0 needs lambda = c, column 1 needs lambda = 0: a conflict, so no
// candidate passes. At L = 1e13 the stale test (t of lambda^, or the stale allowance 3 u 1e13 =
// 3e-3 < c) is the door; at L = 1e17 (A4) the stale allowance 3 u 1e17 = 3e1 would swallow c.
// Both: a refusal.
// =============================================================================================
TEST(StationarityWitness, F6_StaleScaleIsARefusal) {
    for (double L : {1e13, 1e17}) {
        SCOPED_TRACE(L);
        const QpProblem qp = make_qp(2, {trip(1, 1, 1.0)}, vec({-0.1, 0.0}), 1,
                                     {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
        Pt p = point(qp);
        p.le = vec({L});
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_FALSE(is_pass(r.tier));
        EXPECT_EQ(r.tier, WitnessTier::kRefusal);
    }
}

// =============================================================================================
// F7 -- a noise-row multiplier (the SENS-Q class): a free column with g = 0, an empty H column
// and one equality row with |lambda^| = 1e-16. The column's residual 1e-16 is its whole t, so
// the column-local test fails. The row's only column carries no other term (T = 0), so the row is
// rounding-zero and snap(lambda^) = 0 makes r = 0: an exact pass, won by candidate 1 (the v3
// delta's F7 wording, restored with the snap by the C621 amendment).
// =============================================================================================
TEST(StationarityWitness, F7_NoiseRowMultiplierIsExactViaSnap) {
    const QpProblem qp = make_qp(2, {}, Vec::Zero(2), 1, {trip(0, 0, 1.0)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1e-16});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 1);
    EXPECT_EQ(r.snapped_rows, 1);
    EXPECT_EQ(r.rho, 0.0);
    EXPECT_EQ(r.lambda_e(0), 0.0);
}

// =============================================================================================
// F8 -- zero objective, two rows sharing a column, lambda^ noise (MUTATION KILLER M20): H = 0,
// g = 0, x = 0, rows (1,1,0), (0,1,1), lambda^ = (1e-17, -3e-17). r = A'lambda != 0 against
// t = |A'lambda| fails column-locally; every column carries only those two rows, so both are
// rounding-zero and snap(lambda^) = 0 (candidate 1) makes r = 0: exact. S_rel = ||A'lambda||inf =
// 3e-17 (A'lambda = (1e-17, -2e-17, -3e-17)) < 1, so the scale floor BINDS and the plain relative
// stationarity reading refuses (the residual is not 0 against 10 otol 3e-17), and the refusal is
// WITNESSED (tier exact). The same problem with lambda^ = 0: S_rel = 0 < 1 binds, 0 <= 0 passes
// both, no refusals, column-local.
// =============================================================================================
TEST(StationarityWitness, F8_ZeroObjectiveScaleFloorReadings) {
    const QpProblem qp =
        make_qp(3, {}, Vec::Zero(3), 2,
                {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1), trip(1, 2, 1)}, 0, {});
    {
        Pt p = point(qp);
        p.le = vec({1e-17, -3e-17});
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_EQ(r.winning_candidate, 1);
        EXPECT_TRUE(r.scale_floor_binds);
        EXPECT_TRUE(r.scale_relative_stationarity_refusal);
        EXPECT_TRUE(r.scale_relative_witnessed);
        EXPECT_FALSE(r.scale_relative_sign_refusal);
    }
    {
        const Pt p = point(qp);
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_EQ(r.tier, WitnessTier::kColumnLocal);
        EXPECT_TRUE(r.scale_floor_binds);
        EXPECT_FALSE(r.scale_relative_stationarity_refusal);
        EXPECT_FALSE(r.scale_relative_sign_refusal);
        EXPECT_FALSE(r.scale_relative_witnessed);
    }
}

// =============================================================================================
// F9 -- the local-floor boundary, a unit test at FIXED lambda (A12). One free column touched by
// two NON-working inequality rows with lambda_i = (1, -(1 - d)): atl = d, mA = 2 - d, r = d,
// c = 3. The rows are not in U, so no search can move them and the candidate IS the exported
// vector. d = 100 u (residual 50 u mA): e_loc = d - 3 u m - 100 u mA < 0 -> a floor pass.
// d = 400 u (200 u mA): e_loc = 400u - 6u - 200u > 0 and relative to t = r it is > 1: not floor.
// =============================================================================================
TEST(StationarityWitness, F9_LocalFloorBoundary) {
    const QpProblem qp = make_qp(1, {}, Vec::Zero(1), 0, {}, 2, {trip(0, 0, 1), trip(1, 0, 1)});
    for (const auto &[d_over_u, expect_floor] : {std::pair{100.0, true}, std::pair{400.0, false}}) {
        SCOPED_TRACE(d_over_u);
        Pt p = point(qp);
        const double d = d_over_u * kU;
        p.li = vec({1.0, -(1.0 - d)});
        const StationarityWitnessReading r = read(qp, p);
        if (expect_floor) {
            EXPECT_EQ(r.tier, WitnessTier::kFloor);
        } else {
            EXPECT_FALSE(is_pass(r.tier));
            EXPECT_EQ(r.tier, WitnessTier::kRowless);
        }
    }
}

// F10 -- a residual at 5 otol t is a COLUMN-LOCAL pass at tau = 10 otol (MUTATION KILLER M5:
// tau 1x makes it a search, which finds the exact multiplier and lands in the exact tier).
TEST(StationarityWitness, F10_ResidualAtFiveOtolIsColumnLocal) {
    const double otol = QpOptions{}.optimality_tol;
    const QpProblem qp = make_qp(1, {}, vec({1.0}), 1, {trip(0, 0, 1.0)}, 0, {});
    Pt p = point(qp);
    p.le = vec({-(1.0 - 5.0 * otol)}); // r = g + lambda = 5 otol, t = max(|g| = 1, 0, 1 - 5 otol)
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kColumnLocal);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_NEAR(r.rho_hat, 0.5, 1e-6);
}

// =============================================================================================
// F11 -- the z* flip (MUTATION KILLERS M8, M9): free column 0, column 1 pinned at its lower
// bound; one row (1, 1); g = (2, 1); lambda^ = 0 with z^1 = 1 (right sign at a lower bound).
// Column 0 needs lambda* = -2 (exact, by the stage-1 solve); z*_1 = r_1(lambda*) = g1 + lambda* =
// -1 recomputed from scratch: wrong signed at the lower bound, beyond rounding and beyond
// otol t*_1 = otol 2, while z^1 was right-signed: one flip, and the gate's own sign function
// refuses (1 > otol scale* = 2 otol).
// =============================================================================================
TEST(StationarityWitness, F11_BoundSignFlipAndSignRefusal) {
    // z^1 = 1 and z^1 = 5 (the stale leg, MUTATION KILLER M27): from scratch z*_1 = -1 at both (a
    // flip), but the INCREMENTAL z^1 + a * dlambda = 5 - 2 = 3 would show no flip at z^1 = 5.
    for (double z1 : {1.0, 5.0}) {
        SCOPED_TRACE(z1);
        QpProblem qp = make_qp(2, {}, vec({2.0, 1.0}), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
        qp.lower(1) = 0.0;
        Pt p = point(qp);
        p.bs[1] = BoundState::kAtLower;
        p.z = vec({0.0, z1});
        const StationarityWitnessReading r = read(qp, p);
        ASSERT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_NEAR(r.lambda_e(0), -2.0, 1e-12);
        EXPECT_NEAR(r.z(1), -1.0, 1e-12); // from scratch on the touched pinned column
        EXPECT_TRUE(r.bound_sign_flip);
        EXPECT_TRUE(r.sign_refusal);
        EXPECT_FALSE(r.clean);
    }
}

// F12 -- a slack row priced only by the witness (MUTATION KILLER M8): column 0, H = 1, x = 0.5,
// g = -1, the row x0 <= 1 working with lambda^ = 0 (so the row is unpriced there), and a
// decoupled column 1 pinned at its lower bound under z1 = 1e9, whose size makes the DATA HALF's
// global stationarity scale 1e9: at lambda^ the data half HOLDS (residual 0.5 / 1e9 <= 10 otol,
// the slack row unpriced), so this is a point the gate certifies. The column needs lambda* = 0.5
// (exact); the row then carries 0.5 of slack under a priced multiplier, so the data half refuses
// on (x, lambda*). Read on lambda^ instead it would not.
TEST(StationarityWitness, F12_SlackRowPricedOnlyByTheWitness) {
    QpProblem qp = make_qp(2, {trip(0, 0, 1.0), trip(1, 1, 1.0)}, vec({-1.0, 1e9}), 0, {}, 1,
                           {trip(0, 0, 1.0)});
    qp.bi = vec({1.0});
    qp.lower(1) = 0.0; // the pinned column's bound is finite (an infinite one reads inf/inf = NaN)
    Pt p = point(qp);
    p.x = vec({0.5, 0.0});
    p.bs[1] = BoundState::kAtLower;
    p.z = vec({0.0, 1e9});
    p.working = {0};
    {
        WorkingSet ws(qp.n(), qp.mi());
        ws.bound_state() = p.bs;
        ws.add_ineq(0);
        ASSERT_TRUE(certificate_data_half_holds(certificate_reading(qp, ws, p.x, p.le, p.li, p.z),
                                                1e-9, 1e-9))
            << "premise: the data half holds at lambda^";
    }
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_NEAR(r.lambda_i(0), 0.5, 1e-12);
    EXPECT_TRUE(r.data_half_refusal);
    EXPECT_FALSE(r.sign_refusal);
    EXPECT_FALSE(r.clean);
}

// F13 -- N > 1500 is a size skip. A chain of 751 free columns and 750 equality rows
// (row k joins columns k and k+1), column 0 failing: |C| + |U| = 1501.
namespace {
QpProblem chain_qp(Index cols, Index rows, double first_g, std::vector<Trip> extra = {}) {
    std::vector<Trip> ae = std::move(extra);
    for (Index k = 0; k < rows; ++k) {
        ae.push_back(trip(k, k, 1.0));
        ae.push_back(trip(k, k + 1, 1.0));
    }
    Vec g = Vec::Zero(cols);
    g(0) = first_g;
    return make_qp(cols, {}, g, rows, ae, 0, {});
}
} // namespace

TEST(StationarityWitness, F13_OversizeComponentIsASizeSkip) {
    const QpProblem qp = chain_qp(751, 750, 1.0);
    const StationarityWitnessReading r = read(qp, point(qp));
    EXPECT_EQ(r.tier, WitnessTier::kSizeSkip);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.component_columns + r.component_rows, 1501);
    // 750 + 750 = 1500 is the largest allowed (a chain of 750 columns / 750 rows, row k joining
    // column k to k+1 for k < 749 plus a last row on column 749 alone): solvable, not skipped.
    std::vector<Trip> ae;
    for (Index k = 0; k < 750; ++k) {
        ae.push_back(trip(k, k, 1.0));
        if (k + 1 < 750) {
            ae.push_back(trip(k, k + 1, 1.0));
        }
    }
    Vec g = Vec::Zero(750);
    g(0) = 1.0;
    const QpProblem qp2 = make_qp(750, {}, g, 750, ae, 0, {});
    const StationarityWitnessReading r2 = read(qp2, point(qp2));
    EXPECT_EQ(r2.component_columns + r2.component_rows, 1500);
    EXPECT_NE(r2.tier, WitnessTier::kSizeSkip);
    EXPECT_GE(r2.factorizations, 1);
}

// F13b -- the same block joined ONLY through an explicit stored zero (MUTATION KILLER M6): a
// small failing component {column 0, row e0}, whose row also stores an explicit 0.0 at column 1,
// the head of an 800-column chain (+800 rows) that would push the component past 1500 if the
// zero joined. The zero never joins: the component is {0} x {e0} and the reading is exact.
TEST(StationarityWitness, F13b_ExplicitStoredZeroNeverJoins) {
    // Row 0 = e0: a 1 at column 0 and a stored zero at column 1; rows 1..800 chain columns 1..801.
    std::vector<Trip> ae = {trip(0, 0, 1.0), trip(0, 1, 0.0)};
    for (Index k = 1; k <= 800; ++k) {
        ae.push_back(trip(k, k, 1.0));
        ae.push_back(trip(k, k + 1, 1.0));
    }
    Vec g = Vec::Zero(802);
    g(0) = 1.0;
    const QpProblem qp = make_qp(802, {}, g, 801, ae, 0, {});
    ASSERT_EQ(qp.Ae.nonZeros(), 2 + 2 * 800); // the explicit zero is STORED
    const StationarityWitnessReading r = read(qp, point(qp));
    EXPECT_EQ(r.component_columns, 1);
    EXPECT_EQ(r.component_rows, 1);
    EXPECT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_NEAR(r.lambda_e(0), -1.0, 1e-12);
}

// F14 -- overflow and NaN are numerical skips, never passes (MUTATION KILLER M7, a NaN-dropping
// max). lambda^ = 1e308 on a coefficient-10 row overflows A'lambda; a NaN multiplier is a
// non-finite input.
TEST(StationarityWitness, F14_OverflowAndNaNAreNumericalSkips) {
    const QpProblem qp =
        make_qp(2, {}, vec({1.0, 0.0}), 1, {trip(0, 0, 10.0), trip(0, 1, 1.0)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1e308});
    EXPECT_EQ(read(qp, p).tier, WitnessTier::kNumericalSkip);
    {
        // The single non-finite column (M7 would read it as a column-local pass): n = 1, g = 1,
        // row (10), lambda^ = 1e308 -> A'lambda overflows to +inf on the only column.
        const QpProblem one = make_qp(1, {}, vec({1.0}), 1, {trip(0, 0, 10.0)}, 0, {});
        Pt q1 = point(one);
        q1.le = vec({1e308});
        EXPECT_EQ(read(one, q1).tier, WitnessTier::kNumericalSkip);
    }
    p.le = vec({std::numeric_limits<double>::quiet_NaN()});
    EXPECT_EQ(read(qp, p).tier, WitnessTier::kNumericalSkip);
    // The exact analogue on a non-multiplier input: a NaN in x.
    Pt q = point(qp);
    q.x(0) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(read(qp, q).tier, WitnessTier::kNumericalSkip);
}

// =============================================================================================
// A skip folds as a skip, never as a pass (MUTATION KILLER M10; F13, F14, F19).
TEST(StationarityWitness, SkipsFoldAsSkipsNeverPasses) {
    const QpProblem big = chain_qp(751, 750, 1.0);
    hven::test::WitnessView w;
    fold_witness_reading(w, read(big, point(big)));
    EXPECT_EQ(w.witness_size_skips, 1);
    const QpProblem qp =
        make_qp(2, {}, vec({1.0, 0.0}), 1, {trip(0, 0, 10.0), trip(0, 1, 1.0)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1e308});
    fold_witness_reading(w, read(qp, p));
    EXPECT_EQ(w.witness_numerical_skips, 1);
    EXPECT_EQ(w.witness_column_local_passes + w.witness_exact_passes + w.witness_floor_passes, 0);
    EXPECT_EQ(tier_sum(w), 2);
}

// =============================================================================================
// F15 -- power-of-two metamorphic legs: rows, columns, objective. A power-of-two scaling is
// exact in IEEE arithmetic, so rho(lambda^) and rho (and the pass tier) are BIT-identical to the
// unscaled reading's. Restricted to pass tiers and rho (A12): the diagnostic tiers need not be.
// =============================================================================================
namespace {
struct Scaled {
    QpProblem qp;
    Pt p;
};

// Scales rows by 2^rk[j] (lambda by 2^-rk), columns by 2^ck[i] (x by 2^-ck), objective by 2^ok.
Scaled scaled(const QpProblem &qp0, const Pt &p0, int rk, int ck, int ok) {
    Scaled s{qp0, p0};
    const Index n = qp0.n();
    Vec d(n);
    for (Index i = 0; i < n; ++i) {
        d(i) = std::ldexp(1.0, ((i % 2) == 0 ? ck : -ck));
    }
    const double so = std::ldexp(1.0, ok);
    // H' = so D H D, g' = so D g (x' = x / d)
    SpMatRM H = qp0.H;
    for (Index i = 0; i < n; ++i) {
        for (SpMatRM::InnerIterator it(H, i); it; ++it) {
            it.valueRef() *= so * d(it.row()) * d(it.col());
        }
    }
    s.qp.H = H;
    s.qp.g = so * d.cwiseProduct(qp0.g);
    for (Index j = 0; j < qp0.me(); ++j) {
        const double sr = std::ldexp(1.0, (j % 2 == 0) ? rk : -rk);
        for (SpMatRM::InnerIterator it(s.qp.Ae, j); it; ++it) {
            it.valueRef() *= sr * d(it.col());
        }
        s.p.le(j) = p0.le(j) * so / sr;
    }
    for (Index j = 0; j < qp0.mi(); ++j) {
        const double sr = std::ldexp(1.0, (j % 2 == 0) ? rk : -rk);
        for (SpMatRM::InnerIterator it(s.qp.Ai, j); it; ++it) {
            it.valueRef() *= sr * d(it.col());
        }
        s.p.li(j) = p0.li(j) * so / sr;
    }
    s.p.x = p0.x.cwiseQuotient(d);
    s.p.z = so * d.cwiseProduct(p0.z);
    return s;
}

// Two bases the searches resolve to a pass: 0 = a coupled pair needing lambda_e0 = -2 beside a
// noise row (rows (1, -1, 0, 0) and (0, 0, 1, 0), g = (2, -2, 0, -0.5), a stationary decoupled
// column 3), 1 = F11's pinned-column problem, 2 = an inconsistent least squares over a column
// touched by two differently scaled rows (a refusal; kills M12).
std::pair<QpProblem, Pt> metamorphic_base(int which) {
    if (which == 0) {
        QpProblem qp = make_qp(4, {trip(3, 3, 1.0)}, vec({2.0, -2.0, 0.0, -0.5}), 2,
                               {trip(0, 0, 1), trip(0, 1, -1), trip(1, 2, 1.0)}, 0, {});
        Pt p = point(qp);
        p.x = vec({0.0, 0.0, 0.0, 0.5});
        p.le = vec({0.0, std::ldexp(1.0, -53)}); // lambda^_1 = 2^-53: a noise row, still a pass
        return {qp, p};
    }
    if (which == 2) {
        // An INCONSISTENT least squares: rows (1,1,0) and (0,1,1) share column 1, g = (1, .5, 1).
        // No lambda zeroes all three columns, so the result is a refusal whose rho depends on the
        // stage-1 compromise -- which row scaling must not move (M12's 1/max|a| weights move it).
        QpProblem qp = make_qp(3, {}, vec({1.0, 0.5, 1.0}), 2,
                               {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1), trip(1, 2, 1)}, 0, {});
        return {qp, point(qp)};
    }
    // F11-like: a pinned column and an equality that fixes the free one
    QpProblem qp = make_qp(2, {}, vec({2.0, 1.0}), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    qp.lower(1) = 0.0;
    Pt p = point(qp);
    p.bs[1] = BoundState::kAtLower;
    p.z = vec({0.0, 1.0});
    return {qp, p};
}
} // namespace

TEST(StationarityWitness, F15_PowerOfTwoMetamorphic) {
    for (int which : {0, 1, 2}) {
        const auto [qp, p] = metamorphic_base(which);
        const StationarityWitnessReading base = read(qp, p);
        if (which == 2) {
            ASSERT_EQ(base.tier, WitnessTier::kRefusal);
        } else {
            ASSERT_TRUE(is_pass(base.tier));
        }
        for (const auto &[rk, ck, ok] :
             {std::tuple{30, 0, 0}, std::tuple{-30, 0, 0}, std::tuple{0, 8, 0},
              std::tuple{0, -8, 0}, std::tuple{0, 0, 40}, std::tuple{0, 0, -40},
              std::tuple{17, -5, 11}}) {
            SCOPED_TRACE(::testing::Message() << which << " " << rk << " " << ck << " " << ok);
            const Scaled s = scaled(qp, p, rk, ck, ok);
            const StationarityWitnessReading r = read(s.qp, s.p);
            EXPECT_EQ(r.tier, base.tier);
            EXPECT_EQ(r.rho_hat, base.rho_hat);
            EXPECT_EQ(r.rho, base.rho);
            EXPECT_EQ(r.winning_candidate, base.winning_candidate);
        }
    }
}

// F16 -- a small objective with O(1) constraints: the objective scaled by 2^-k on the exported
// point of F11. The tier is the same at every k and the scale-floor reading BINDS once S_rel < 1
// (it is recorded, not asserted beyond binding).
TEST(StationarityWitness, F16_SmallObjectiveTiersAreIdentical) {
    WitnessTier first = WitnessTier::kNumericalSkip;
    for (int k : {0, 10, 20, 30, 40}) {
        SCOPED_TRACE(k);
        const auto [qp, p] = metamorphic_base(1);
        const Scaled s = scaled(qp, p, 0, 0, -k);
        const StationarityWitnessReading r = read(s.qp, s.p);
        if (k == 0) {
            first = r.tier;
        }
        EXPECT_EQ(r.tier, first);
        EXPECT_EQ(r.tier, WitnessTier::kExact);
        // S_rel = max(|Hx|, |g| = 2^-k * 2, |A'lambda| = 0) = 2^(1-k) < 1 for k >= 2.
        if (k >= 2) {
            EXPECT_TRUE(r.scale_floor_binds);
        }
    }
}

// =============================================================================================
// F17 -- the TESTED weights (stage 2) recover a column stage 1 misweights (completeness;
// MUTATION KILLER M24, stage 2 removed). One row (1, 1) over two columns. Column A: H = 1,
// x = 1e3, g = -1e3 - a (so r_A = lambda - a, but t_A ~ 1e3: tolerance tau 1e3 = 1e-5, large).
// Column B: g = -b, H = 0 (r_B = lambda - b, tolerance tau b = 1e-11, tiny). a = b + 1e-6, so
// lambda* = b passes BOTH, and lambda = a passes only A. lambda^ = 2e3 is noise: it inflates
// both columns' stage-1 weights 1/m_i(lambda^) to the same order (m_A = 4e3, m_B = 2e3), so the
// stage-1 compromise lambda = b + 0.2 (a - b) leaves B's residual 2e-7 against 1e-11: no stage-1
// iterate passes. The tested weights 1/tol_i at that point weight B by 1e6 more than A and the
// stage-2 solve lands within 1e-18 of b: an exact pass won by a stage-2 candidate (id >= 5).
// =============================================================================================
TEST(StationarityWitness, F17_TestedWeightsRecoverTheSmallColumn) {
    const double b = 1e-3, a = b + 1e-6;
    const QpProblem qp = make_qp(2, {trip(0, 0, 1.0)}, vec({-1e3 - a, -b}), 1,
                                 {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    Pt p = point(qp);
    p.x = vec({1e3, 0.0});
    p.le = vec({2e3});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_GE(r.winning_candidate, 6); // a stage-2 candidate
    EXPECT_EQ(r.factorizations, 2);
    EXPECT_NEAR(r.lambda_e(0), b, 1e-12);
}

// =============================================================================================
// F21 -- probe v6, s = 1e-10 (engine level, both algebras): H = s I, g = s (-1, -1, 1) with the
// row x0 + x1 <= 1 and x2 in [0, 10]; H certifies the unmoved start x = 0 for s <= 1e-9 (the
// certificate's absolute scale floor), a known false certificate pinned as documented. The
// reading: tier rowless (the row is inactive at x = 0), and S4 binds (S_rel = s < 1) and reads a
// relative stationarity refusal (MUTATION KILLER M20: max(1, .) keeps the floor and never binds).
// =============================================================================================
namespace {
QpProblem probe_v6(double s) {
    QpProblem qp;
    const Index n = 3;
    qp.H = (s * Eigen::MatrixXd::Identity(n, n)).sparseView();
    qp.g = vec({-s, -s, s});
    Eigen::MatrixXd A(1, n);
    A << 1.0, 1.0, 0.0;
    qp.Ai = A.sparseView();
    qp.bi = Vec::Constant(1, 1.0);
    qp.Ae.resize(0, n);
    qp.be = Vec(0);
    qp.lower = vec({-10.0, -10.0, 0.0});
    qp.upper = Vec::Constant(n, 10.0);
    return qp;
}
} // namespace

TEST(StationarityWitness, F21_ProbeV6_EngineLevel) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        const QpSolution s = solve_with(probe_v6(1e-10), engine_opts(true, alg));
        ASSERT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_EQ(s.x(0), 0.0); // H's pinned, documented false certificate
        const hven::test::WitnessView &w =
            hven::test::witness_view(s.counters.diagnostics.experimental);
        EXPECT_EQ(w.witness_reads, 1);
        EXPECT_EQ(w.witness_rowless_refusals, 1);
        EXPECT_EQ(w.witness_scale_floor_binds, 1);
        EXPECT_EQ(w.witness_scale_relative_stationarity_refusals, 1);
        EXPECT_EQ(w.witness_scale_relative_witnessed, 0);
        EXPECT_EQ(tier_sum(w) + w.witness_contract_errors, w.witness_reads);
    }
}

// F1 at ENGINE level on probe W, both algebras (C606 item 6): H's documented false certificate
// leaves the start x = 0, which IS the QP's solution (x2 = x3 = 0 from the e1 / H balance, x0 = x1
// by e0, and x0 + x1 <= 0 against g0 = g1 = -0.1 pins them at 0), so the status is kOptimal and
// x = 0 exactly. The reading must not turn the exported multipliers into a pass tier (the hard
// requirement of A8); the bucket is whichever component-only counter it landed in, recorded.
TEST(StationarityWitness, F1_ProbeW_EngineLevel) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        const QpSolution s = solve_with(probe_w(1.0), engine_opts(true, alg));
        ASSERT_EQ(s.status, QpStatus::kOptimal);
        EXPECT_EQ(s.x.lpNorm<Eigen::Infinity>(), 0.0);
        const hven::test::WitnessView &w =
            hven::test::witness_view(s.counters.diagnostics.experimental);
        EXPECT_EQ(w.witness_reads, 1);
        EXPECT_EQ(w.witness_column_local_passes + w.witness_exact_passes + w.witness_floor_passes,
                  0);
        EXPECT_EQ(tier_sum(w) + w.witness_contract_errors, w.witness_reads);
        EXPECT_EQ(w.witness_contract_errors, 0);
        const Index component_only = w.witness_component_only_k4 + w.witness_component_only_k8 +
                                     w.witness_component_only_k16 + w.witness_component_only_kinf;
        const Index refusals = w.witness_refusals + w.witness_rowless_refusals;
        EXPECT_EQ(component_only + refusals, 1)
            << "the diagnostic tier is recorded, bucket " << w.witness_component_only_k4 << "/"
            << w.witness_component_only_k8 << "/" << w.witness_component_only_k16 << "/"
            << w.witness_component_only_kinf;
    }
}

// F1/F3/F4 at ENGINE level: the unmoved start certified by H on the decoupled probes reads as a
// rowless refusal with the option on, on both algebras.
TEST(StationarityWitness, EngineLevel_DecoupledProbesReadRowless) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        for (const auto &[c, big] : {std::pair{1.0, 1e9}, std::pair{1e-6, 1e9}}) {
            SCOPED_TRACE(c);
            const QpSolution s = solve_with(decoupled_ineq_qp(c, big), engine_opts(true, alg));
            ASSERT_EQ(s.status, QpStatus::kOptimal);
            EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental).witness_reads,
                      1);
            EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental)
                          .witness_rowless_refusals,
                      1);
        }
    }
}

// =============================================================================================
// F18 -- ReadingIsNeutral (MUTATION KILLER M18, a reading that writes back). With the option off
// and on, over a set of QPs, the QpSolution is bitwise equal and QpCounters are equal with
// `.witness` zeroed on both (the defaulted operator==, so a hand-listed comparison cannot miss a
// field). Option off: every witness field is 0.
// =============================================================================================
namespace {
std::vector<QpProblem> neutrality_set() {
    std::vector<QpProblem> v;
    v.push_back(decoupled_ineq_qp(1.0, 1e9));
    v.push_back(decoupled_ineq_qp(1.0, 1e8));
    v.push_back(decoupled_ineq_qp(1.0, 0.0));
    v.push_back(probe_v6(1e-10));
    v.push_back(probe_v6(1.0));
    {
        // a small equality-constrained QP with a bound: min 1/2 |x|^2 - x0 - 2 x1, x0 + x1 = 1, x
        // >= 0
        QpProblem qp = make_qp(2, {trip(0, 0, 1), trip(1, 1, 1)}, vec({-1.0, -2.0}), 1,
                               {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
        qp.be = vec({1.0});
        qp.lower = Vec::Zero(2);
        v.push_back(qp);
    }
    return v;
}

bool same_solution(const QpSolution &a, const QpSolution &b) {
    const auto bits = [](const Vec &x, const Vec &y) {
        return x.size() == y.size() &&
               (x.size() == 0 || std::memcmp(x.data(), y.data(), sizeof(double) * x.size()) == 0);
    };
    return a.status == b.status && bits(a.x, b.x) && bits(a.lambda_e, b.lambda_e) &&
           bits(a.lambda_i, b.lambda_i) && bits(a.z, b.z) && a.bound_state == b.bound_state &&
           a.ineq_active == b.ineq_active && a.tr_active == b.tr_active;
}
} // namespace

TEST(StationarityWitness, F18_ReadingIsNeutral) {
    for (const auto alg : kAlgebras) {
        SCOPED_TRACE(static_cast<int>(alg));
        for (const QpProblem &qp : neutrality_set()) {
            const QpSolution off = solve_with(qp, engine_opts(false, alg));
            const QpSolution onn = solve_with(qp, engine_opts(true, alg));
            EXPECT_TRUE(same_solution(off, onn));
            EXPECT_EQ(hven::test::witness_view(off.counters.diagnostics.experimental),
                      hven::test::WitnessView{});
            QpCounters a = off.counters, b = onn.counters;
            if (onn.status == QpStatus::kOptimal) {
                EXPECT_EQ(
                    hven::test::witness_view(onn.counters.diagnostics.experimental).witness_reads,
                    1);
            }
            EXPECT_EQ(
                tier_sum(hven::test::witness_view(onn.counters.diagnostics.experimental)) +
                    hven::test::witness_view(onn.counters.diagnostics.experimental)
                        .witness_contract_errors,
                hven::test::witness_view(onn.counters.diagnostics.experimental).witness_reads);
            EXPECT_EQ(hven::test::witness_view(onn.counters.diagnostics.experimental)
                          .witness_contract_errors,
                      0);
            // The exit identity (AMENDMENT-QPCS-M8 section 3.2).
            EXPECT_LE(
                hven::test::witness_view(onn.counters.diagnostics.experimental)
                    .witness_exit_data_half_refusals,
                hven::test::witness_view(onn.counters.diagnostics.experimental).witness_reads -
                    hven::test::witness_view(onn.counters.diagnostics.experimental)
                        .witness_contract_errors);
            a.diagnostics.experimental = ExperimentalCounters{};
            b.diagnostics.experimental = ExperimentalCounters{};
            EXPECT_TRUE(a == b);
        }
    }
}

// The option is default OFF, so the production default path reads nothing.
TEST(StationarityWitness, OptionIsOffByDefault) {
    EXPECT_FALSE(hven::detail::QpExperimental{}.stationarity_witness_reading);
    const QpSolution s = solve_with(decoupled_ineq_qp(1.0, 1e9), QpOptions{});
    EXPECT_EQ(hven::test::witness_view(s.counters.diagnostics.experimental),
              hven::test::WitnessView{});
}

// =============================================================================================
// F22 -- ThreadInvariant (MUTATION KILLER M22, threads not pinned). The pin is asserted
// DETERMINISTICALLY (the reading exposes the factor's threads()), and rho / the iterate are
// bitwise equal with the caller's MKL threads at 1 and at 4 on a component of N >= 1000 where
// dsytrf can thread. Linux/MKL only: on Apple the pin is stored and applied to nothing --
// UNOBSERVED.
// =============================================================================================
namespace {
// A consistent N >= 1000 component: lambda_true random on 550 equality rows of 3 random columns
// among 700, g = -A'lambda_true: the system A'lambda = -g has an exact solution.
QpProblem big_consistent_qp() {
    std::mt19937 rng(20261126);
    const Index n = 700, me = 550;
    std::vector<Trip> ae;
    Vec lam(me);
    std::uniform_real_distribution<double> uni(-1.0, 1.0);
    std::uniform_int_distribution<Index> col(0, n - 1);
    Vec g = Vec::Zero(n);
    for (Index j = 0; j < me; ++j) {
        lam(j) = uni(rng);
        std::vector<Index> cs;
        while (cs.size() < 3) {
            const Index c = col(rng);
            if (std::find(cs.begin(), cs.end(), c) == cs.end()) {
                cs.push_back(c);
            }
        }
        for (Index c : cs) {
            const double v = uni(rng);
            ae.push_back(trip(j, c, v));
            g(c) -= v * lam(j);
        }
    }
    return make_qp(n, {}, g, me, ae, 0, {});
}
} // namespace

TEST(StationarityWitness, F22_ThreadInvariant) {
    const QpProblem qp = big_consistent_qp();
    const Pt p = point(qp);
    const StationarityWitnessReading base = read(qp, p);
    EXPECT_EQ(base.factor_threads, 1);
    ASSERT_GE(base.component_columns + base.component_rows, 1000);
    EXPECT_GE(base.factorizations, 1);
#ifdef HVEN_WITNESS_TEST_HAS_MKL
    HVEN_SKIP_IF_MKL_SEQUENTIAL();
    const int in_force = mkl_set_num_threads_local(4);
    const StationarityWitnessReading threaded = read(qp, p);
    mkl_set_num_threads_local(in_force);
    EXPECT_EQ(threaded.tier, base.tier);
    EXPECT_EQ(threaded.rho, base.rho);
    EXPECT_EQ(threaded.rho_hat, base.rho_hat);
    EXPECT_EQ(threaded.winning_candidate, base.winning_candidate);
    ASSERT_EQ(threaded.lambda_e.size(), base.lambda_e.size());
    EXPECT_EQ(std::memcmp(threaded.lambda_e.data(), base.lambda_e.data(),
                          sizeof(double) * base.lambda_e.size()),
              0);
#endif
}

// =============================================================================================
// F23 / M23 -- the check runs over C, not F (settler C601 A3; MUTATION KILLER M23). H = 0,
// g = (0, -1), row (1, 1), lambda^ = 1: F = {0} (r_0 = 1 against t_0 = 1), column 1 passes
// (r_1 = 0). The null candidate zeroes column 0 and breaks column 1; a check over F alone would
// pass it. Over C: refusal.
// =============================================================================================
TEST(StationarityWitness, F23_CheckRunsOverTheComponentNotTheFailingColumns) {
    const QpProblem qp = make_qp(2, {}, vec({0.0, -1.0}), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1.0});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.failing_columns, 1);
    EXPECT_EQ(r.component_columns, 2);
    EXPECT_FALSE(is_pass(r.tier));
    EXPECT_EQ(r.tier, WitnessTier::kRefusal);
}

// =============================================================================================
// Contract, skips, counters (A10, A11): a size mismatch is a contract error and its own counter,
// never a numerical skip; the fold writes exactly one tier per reading.
// =============================================================================================
TEST(StationarityWitness, ShapeMismatchIsAContractErrorNotASkip) {
    const QpProblem qp = make_qp(2, {}, vec({1.0, 0.0}), 1, {trip(0, 0, 1)}, 0, {});
    Pt p = point(qp);
    p.le = Vec::Zero(3); // wrong size
    WorkingSet ws(qp.n(), qp.mi());
    const StationarityWitnessReading r =
        stationarity_witness_reading(qp, ws, p.x, p.le, p.li, p.z, QpOptions{});
    EXPECT_EQ(r.tier, WitnessTier::kContractError);
    hven::test::WitnessView w;
    fold_witness_reading(w, r);
    EXPECT_EQ(w.witness_contract_errors, 1);
    EXPECT_EQ(w.witness_numerical_skips, 0);
    EXPECT_EQ(tier_sum(w), 0);
}

// A non-finite or non-positive optimality_tol is a contract error (never a verdict), whichever
// way it is read: tau = 10 otol must be a positive finite number.
TEST(StationarityWitness, NonPositiveOrNonFiniteToleranceIsAContractError) {
    const QpProblem qp = make_qp(2, {}, vec({1.0, 0.0}), 1, {trip(0, 0, 1)}, 0, {});
    for (double tol : {0.0, -1e-9, std::numeric_limits<double>::quiet_NaN(), kInfty}) {
        SCOPED_TRACE(tol);
        QpOptions o;
        o.optimality_tol = tol;
        const StationarityWitnessReading r = read(qp, point(qp), o);
        EXPECT_EQ(r.tier, WitnessTier::kContractError);
        EXPECT_FALSE(is_pass(r.tier));
    }
}

TEST(StationarityWitness, FoldWritesExactlyOneTierPerReading) {
    QpProblem qp = make_qp(2, {}, vec({2.0, 1.0}), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    qp.lower(1) = 0.0;
    Pt p = point(qp);
    p.bs[1] = BoundState::kAtLower;
    p.z = vec({0.0, 1.0});
    hven::test::WitnessView w;
    fold_witness_reading(w, read(qp, p));
    EXPECT_EQ(tier_sum(w), 1);
    EXPECT_EQ(w.witness_exact_passes, 1);
    EXPECT_GE(w.witness_factorizations, 1);
    EXPECT_EQ(w.witness_reads, 0); // the call site's, never the fold's
    // A11: a pass whose three readings are not all clean is not a clean pass.
    EXPECT_EQ(w.witness_clean_passes, 0);
    EXPECT_EQ(w.witness_sign_refusals, 1);
    EXPECT_EQ(w.witness_bound_sign_flips, 1);
    // The exit identity (AMENDMENT-QPCS-M8 section 3.2) at fold level: `witness_reads` is the call
    // site's, so the readings folded here (one) stand in for it.
    EXPECT_LE(w.witness_exit_data_half_refusals, 1 - w.witness_contract_errors);
}

// A clean exact pass is counted clean, and the rounding-excused / magnitude-dependent readings
// separate it from residual-dominated ones. F7's noise row: residual exactly 0 at lambda*.
TEST(StationarityWitness, CleanExactPassAndAllowanceReadings) {
    const QpProblem qp = make_qp(2, {}, Vec::Zero(2), 1, {trip(0, 0, 1.0)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1e-16});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_TRUE(r.clean);
    EXPECT_FALSE(r.rounding_excused);
    EXPECT_FALSE(r.magnitude_dependent);
}

// =============================================================================================
// THE ROW SNAP (settler C621 amendment). Default options: otol 1e-6, tau = 1e-5; x = 0, H = 0.
// The rounding-zero set S is the fixed point of the header's rule (THE ROW SNAP); kappa_z u =
// 100 u. Every expectation below is derived by hand and was checked on the offline port.
// =============================================================================================

// FS1 -- the snap MUST fire, and the outcome must not depend on the noise value (MUTATION KILLERS
// MS1 no snap, MS5 kappa_z x 10, MS6 kappa_z / 10). Columns 0 (g = 1) and 1 (g = 0, empty H:
// homogeneous); rows e0 = x0 + x1 carrying the noise multiplier, e1 = x0 with lambda^ = -1.
// At lambda^ column 0 reads r = lambda_e0 against t = 1 (passes), column 1 reads r = t =
// |lambda_e0|, rho = 1/tau (fails): F = {1}, C = {0, 1}, U = {e0, e1}. The fixed point: e1's term
// 1 exceeds 100 u max(|g0|) and leaves; e0's term at column 0 is <= 100 u T_0 = 100 u (T_0 = 1),
// and column 1 has T_1 = 0 (no term stays there), so e0 stays: snap(lambda^) = (0, -1) gives
// r = (0, 0), an exact pass at candidate 1 with no factorization -- whether the noise is 1e-21
// (the L4 class), 1e-37 (its FMA residue) or anything below 100 u. The boundary is exact in
// binary: 2^-47 = 64 u fires; 2^-46 = 128 u does not (that point is then won by the search).
TEST(StationarityWitness, FS1_NoiseRowSnapsWhateverTheNoise) {
    const QpProblem qp =
        make_qp(2, {}, vec({1.0, 0.0}), 2, {trip(0, 0, 1), trip(0, 1, 1), trip(1, 0, 1)}, 0, {});
    for (double noise : {1e-21, -1e-21, 1e-37, 3e-30, 1e-25, std::ldexp(1.0, -47)}) {
        SCOPED_TRACE(noise);
        Pt p = point(qp);
        p.le = vec({noise, -1.0});
        const StationarityWitnessReading r = read(qp, p);
        ASSERT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_EQ(r.winning_candidate, 1);
        EXPECT_EQ(r.snapped_rows, 1);
        EXPECT_EQ(r.lambda_e(0), 0.0);
        EXPECT_EQ(r.lambda_e(1), -1.0);
        EXPECT_EQ(r.rho, 0.0);
        EXPECT_EQ(r.factorizations, 0);
    }
    {
        Pt p = point(qp);
        p.le = vec({std::ldexp(1.0, -46), -1.0}); // 128 u > 100 u: visible at column 0
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_NE(r.winning_candidate, 1);
        EXPECT_GE(r.winning_candidate, 3);
    }
}

// FS2 -- the snap must NOT fire on a small multiplier that is needed (MUTATION KILLERS MS3
// data-only liveness, MS4 absolute snap, MS8 one pass). Columns 0 (g = -1e-20) and 1
// (homogeneous); rows e0 = x0 + x1, e1 = x1; lambda^ = (1e-20, 0). Column 1 fails at lambda^
// (r = t = 1e-20). The only exact witness is lambda* = (1e-20, -1e-20) (square, nonsingular).
// snap(lambda^) is empty (e0's term equals |g0| at column 0), null fails column 0, stage 1 solves
// the square system; at its iterate S_0 = {e0, e1}, e0 leaves (visible against g0), then e1's term
// at column 1 is judged against e0's term, which stays, and is not below 100 u of it: S = {}.
// A rule that judges e1 only at columns with data (none) or against the first-pass T (= 0 with e0
// still in S_0) would zero e1 in every candidate and the reading would refuse.
TEST(StationarityWitness, FS2_SmallNeededMultiplierIsNeverSnapped) {
    const QpProblem qp =
        make_qp(2, {}, vec({-1e-20, 0.0}), 2, {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1)}, 0, {});
    Pt p = point(qp);
    p.le = vec({1e-20, 0.0});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 3); // stage 1, k = 0
    EXPECT_EQ(r.snapped_rows, 0);
    EXPECT_NEAR(r.lambda_e(0), 1e-20, 1e-26);
    EXPECT_NEAR(r.lambda_e(1), -1e-20, 1e-26);
}

// FS3 -- two noise rows on a homogeneous column snap TOGETHER (MUTATION KILLER MS2, the delta's
// literal own-excluded sum scale). Columns 0 (g = 1), 1 (g = -1), 2 (homogeneous); rows
// e0 = x0 + x2 (1e-21), e1 = x1 + x2 (-3e-21), e2 = x0 (-1), e3 = x1 (+1). Column 2 fails at
// lambda^ (r = t = 2e-21). Fixed point: e2, e3 leave (visible against g); e0 at column 0 is below
// 100 u max(|g0|, |e2's term|) = 100 u, and column 2 has T = 0 (both noise rows in S): e0 and e1
// stay, snap(lambda^) is exact. Under the literal rule each noise row is scaled at column 2 by the
// OTHER's term (3e-21 vs 1e-21) and neither snaps, so candidate 1 is never built.
TEST(StationarityWitness, FS3_JointNoiseRowsSnapTogether) {
    const QpProblem qp = make_qp(
        3, {}, vec({1.0, -1.0, 0.0}), 4,
        {trip(0, 0, 1), trip(0, 2, 1), trip(1, 1, 1), trip(1, 2, 1), trip(2, 0, 1), trip(3, 1, 1)},
        0, {});
    Pt p = point(qp);
    p.le = vec({1e-21, -3e-21, -1.0, 1.0});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 1);
    EXPECT_EQ(r.snapped_rows, 2);
    EXPECT_EQ(r.lambda_e(0), 0.0);
    EXPECT_EQ(r.lambda_e(1), 0.0);
}

// FF -- the bound sign flip with a NOISE-signed z^ (MUTATION KILLER MF1, the noise share removed).
// Column 0 free (g = 2), column 1 pinned at its lower bound 0 (g = 0), column 2 free and
// homogeneous; rows e0 = x0 + x1, e1 = x1 + x2; lambda^ = (0, -1e-21), z^1 = -1e-21. z^1 is
// wrong-signed only through e1, which is rounding-zero at lambda^ (every column it touches has
// T = 0), so nu^_1 = 1e-21 and wrong_hat = 1e-21 - c u m^ - 1e-21 <= 0: not wrong. The witness
// needs lambda*_e0 = -2 at column 0, so z*_1 = -2: substantively wrong at a lower bound. One flip,
// and the gate's sign function refuses (2 > otol scale*). Without nu, z^1 reads wrong (1e-21 >
// otol 1e-21) and no flip is counted.
TEST(StationarityWitness, FF_FlipCountsBeyondTheNoiseShare) {
    QpProblem qp = make_qp(3, {}, vec({2.0, 0.0, 0.0}), 2,
                           {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1), trip(1, 2, 1)}, 0, {});
    qp.lower = vec({-10.0, 0.0, -10.0});
    qp.upper = vec({10.0, 10.0, 10.0});
    Pt p = point(qp);
    p.bs[1] = BoundState::kAtLower;
    p.le = vec({0.0, -1e-21});
    p.z = vec({0.0, -1e-21, 0.0});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_NEAR(r.lambda_e(0), -2.0, 1e-12);
    EXPECT_NEAR(r.z(1), -2.0, 1e-12);
    EXPECT_TRUE(r.bound_sign_flip);
    EXPECT_TRUE(r.sign_refusal);
}

// FR -- refinement-step killer (MUTATION KILLER C4, refinement steps 0; FIELD level, argued in the
// amendment: stage 2 repairs a stage-1 accuracy loss one solve later, and a TIER-level killer needs
// sigma_min within about a decade of delta, which is rounding-fragile). Rows e0 = -x1,
// e1 = -x0 - x1; g = (1, 1e-6); lambda^ = 0. Column 0 reads 1 - lambda_e1, column 1 reads
// 1e-6 - lambda_e0 - lambda_e1: the exact witness is lambda* = (1e-6 - 1, 1). Stage-1 weights
// 1/m(lambda^) = (1, 1e6) make the unit-scaled M = [[0, -1e-6], [-1, -1]] to leading order,
// sigma_min ~ 7e-7: the k = 0 solve (delta = 1e-8) keeps a relative error ~ delta^2/sigma^2 ~ 1e-4
// on that direction and fails by a wide margin (rho ~ 11); a refinement step passes. WHICH step
// (k = 1 or k = 2) is decided at rounding level -- the floor u/sigma ~ 1.6e-10 on lambda sits
// against column 1's tau t = 1e-11 -- and differs between the unfused port (k = 1) and the
// production build (k = 2), so the fixture asserts the class: a stage-1 refinement candidate (4 or
// 5). Without refinement stage 1 has only candidate 3 and the pass moves to stage 2 (candidate 6).
TEST(StationarityWitness, FR_RefinementWinsInStageOne) {
    const QpProblem qp = make_qp(2, {}, vec({1.0, 1e-6}), 2,
                                 {trip(0, 1, -1), trip(1, 0, -1), trip(1, 1, -1)}, 0, {});
    const Pt p = point(qp);
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_GE(r.winning_candidate, 4); // a stage-1 refinement step, not the k = 0 solve ...
    EXPECT_LE(r.winning_candidate, 5); // ... and not stage 2
    EXPECT_LE(r.rho, 0.01);
    EXPECT_EQ(r.factorizations, 1);
    EXPECT_NEAR(r.lambda_e(0), 1e-6 - 1.0, 1e-9);
    EXPECT_NEAR(r.lambda_e(1), 1.0, 1e-9);
}

// FH -- zero-magnitude weight killer (MUTATION KILLER C3, 2^53 -> 1; FIELD level as FR). Rows
// e0 = 2 x1 + x2, e1 = x0 + x1 + 1e-6 x2, e2 = x2; g = (0, -1, 1e-6); lambda^ = 0. Exact witness
// lambda* = (0.5, 0, -0.500001). Column 0 is homogeneous, m(lambda^) = 0, so its stage-1 weight is
// filled at 2^53 x the heaviest neighbour: stage 1 drives lambda_e1 to rounding level, the snap
// zeroes it (column 0 then reads exactly 0) and a stage-1 candidate passes (k = 1, candidate 4,
// in the builds measured; the fixture asserts the stage-1 class, rider L3). With factor 1
// every stage-1 iterate leaves lambda_e1 between 1e-13 and 3e-5, column 0 reads rho = 1/tau, and
// the pass moves to stage 2.
TEST(StationarityWitness, FH_ZeroMagnitudeColumnHeldInStageOne) {
    const QpProblem qp = make_qp(3, {}, vec({0.0, -1.0, 1e-6}), 3,
                                 {trip(0, 1, 2), trip(0, 2, 1), trip(1, 0, 1), trip(1, 1, 1),
                                  trip(1, 2, 1e-6), trip(2, 2, 1)},
                                 0, {});
    const Pt p = point(qp);
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    // The class, not the step (review rider L3): which stage-1 step lands lambda_e1 at rounding
    // level, and how many rows the snap zeroes there, are rounding-level facts like FR's.
    EXPECT_GE(r.winning_candidate, 3); // stage 1 ...
    EXPECT_LE(r.winning_candidate, 5); // ... not stage 2
    EXPECT_EQ(r.lambda_e(1), 0.0);
    EXPECT_NEAR(r.lambda_e(0), 0.5, 1e-9);
    EXPECT_NEAR(r.lambda_e(2), -0.500001, 1e-9);
}

// FN -- the null candidate wins when the exported row is VISIBLE (MUTATION KILLER M25, null
// removed; with the snap restored, F7/F8 are won by snap(lambda^) and no longer reach null).
// Column 0: H = 1, x0 = 1, g = -1 (r = 0 without multipliers, t = 1); column 1 homogeneous; row
// e0 = x0 + x1 with lambda^ = 1e-3. Column 1 fails (r = t = 1e-3). snap(lambda^) is empty: e0's
// term 1e-3 at column 0 exceeds 100 u T_0 = 100 u. Null (lambda* = 0) gives r = (0, 0): exact at
// candidate 2, no factorization.
TEST(StationarityWitness, FN_NullWinsWhenTheRowIsVisible) {
    const QpProblem qp =
        make_qp(2, {trip(0, 0, 1.0)}, vec({-1.0, 0.0}), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    Pt p = point(qp);
    p.x = vec({1.0, 0.0});
    p.le = vec({1e-3});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 2);
    EXPECT_EQ(r.snapped_rows, 0);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.lambda_e(0), 0.0);
}

// =============================================================================================
// EXACT vs FLOOR AT THE ROUNDING BOUNDARY (settler ruling on the row-snap L4 result, option (a)).
// Exact and floor are a rounding-level sub-classification of PASS: they differ only in whether
// the winning candidate's residual sits within c u m* or within c u m* + kappa_w u mA*. On a
// self-relative column (g = Hx = 0, so t = |r|) balanced by order-10 multipliers the computed
// residual can sit between the two, and which side a least-squares update lands on is decided by
// rounding (FMA contraction, LAPACK, summation order) -- leg L4 found exactly that on one corpus
// case (qpcs_151002_00001 = qpcs_151385_00001, identical inputs). These fixtures assert what IS
// invariant: the verdict is a pass. FBd asserts the sub-tier only where every operation is exact.
// =============================================================================================

namespace {
// Column 1 homogeneous, balanced by rows e1..e3 (each e_j = x1 + x_{j+1}) whose data columns
// 2..4 hold g = -lambda^_j exactly, so columns 2..4 read r = 0 at lambda^; `noise` (row e0 =
// x0 + x1 + x5, column 5 homogeneous) and e4 = x0 (lambda^ -1, column 0 g = 1) are FS1's
// structure: column 5 fails at lambda^ and snap(lambda^) zeroes e0 (candidate 1, no
// factorization). Columns: 0 (g 1), 1 (homogeneous), 2..4 (data), 5 (homogeneous).
std::pair<QpProblem, Pt> balanced_column(double l1, double l2, double l3, double noise) {
    const QpProblem qp =
        make_qp(6, {}, vec({1.0, 0.0, -l1, -l2, -l3, 0.0}), 5,
                {trip(0, 0, 1), trip(0, 1, 1), trip(0, 5, 1), trip(1, 1, 1), trip(1, 2, 1),
                 trip(2, 1, 1), trip(2, 3, 1), trip(3, 1, 1), trip(3, 4, 1), trip(4, 0, 1)},
                0, {});
    Pt p = point(qp);
    p.le = vec({noise, l1, l2, l3, -1.0});
    return {qp, p};
}
} // namespace

// FB -- the boundary case is a PASS, either sub-tier (the ruling's unit fixture; asserted in
// every build, allowing exact or floor). Leg 1, a least-squares landing: lambda^ = (-24.975,
// -0.0999, l3) with l3 = 24.975 + 0.0999 + 11 ulp(25), so column 1's computed residual sits at
// ~7 u m against the exact allowance c u m = 4 u m (c = 4: no e0 here) and the floor allowance
// 104 u m: lambda^ itself is a floor candidate (rank 1), so the reading can never do worse than
// floor; whether the stage-1 update lands the cancellation within 4 u m is the rounding question.
// Leg 2, a snapped landing: FBd's structure with residual 8 ulp(24) = 256 u > c u m = 240 u
// (c = 5), so snap(lambda^) is a floor candidate and the search decides the sub-tier.
TEST(StationarityWitness, FB_BoundaryCaseIsAPassEitherSubTier) {
    {
        const double a = -24.975, b = -0.0999, l3 = -(a + b) + 11.0 * std::ldexp(1.0, -48);
        const QpProblem qp = make_qp(4, {}, vec({0.0, -a, -b, -l3}), 3,
                                     {trip(0, 0, 1), trip(0, 1, 1), trip(1, 0, 1), trip(1, 2, 1),
                                      trip(2, 0, 1), trip(2, 3, 1)},
                                     0, {});
        Pt p = point(qp);
        p.le = vec({a, b, l3});
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_GT(r.rho_hat, 1.0); // column 1 fails the exact test at lambda^ ...
        EXPECT_TRUE(r.tier == WitnessTier::kExact || r.tier == WitnessTier::kFloor)
            << "tier " << static_cast<int>(r.tier); // ... and the verdict is a pass either way
    }
    {
        const double ulp24 = std::ldexp(1.0, -48);
        const auto [qp, p] = balanced_column(-16.0, -8.0, 24.0 + 8.0 * ulp24, 1e-21);
        const StationarityWitnessReading r = read(qp, p);
        EXPECT_TRUE(r.tier == WitnessTier::kExact || r.tier == WitnessTier::kFloor)
            << "tier " << static_cast<int>(r.tier);
        if (r.winning_candidate == 1) {
            EXPECT_EQ(r.tier, WitnessTier::kFloor); // snap(lambda^) itself reads 256 u > 240 u
        }
    }
}

// FBd -- the exact sub-tier where every operation is EXACT (MUTATION KILLER MEF, the exact
// allowance halved in the candidate evaluation: exact turned into floor at the boundary). FB leg
// 2's structure with residual 6 ulp(24) = 192 u: snap(lambda^) = (0, -16, -8, 24 + 6 ulp(24), -1),
// and column 1's partial sums (-16, -24, 6 ulp(24), in any order also 8 + 6 ulp, 16 + 6 ulp) and
// its magnitude 48 + 6 ulp(24) are all representable, so r = 192 u in EVERY build (FMA and
// reassociation cannot move an exact sum), against c u m = 5 u (48 + 6 ulp(24)) ~ 240 u: exact at
// candidate 1, no factorization. Halving the exact allowance (120 u < 192 u) makes candidate 1 a
// floor candidate (rho ~ 4e4, rho_loc = 0) and the pass moves off candidate 1.
TEST(StationarityWitness, FBd_ResidualInsideTheExactAllowanceIsExact) {
    const double ulp24 = std::ldexp(1.0, -48);
    const auto [qp, p] = balanced_column(-16.0, -8.0, 24.0 + 6.0 * ulp24, 1e-21);
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 1);
    EXPECT_EQ(r.snapped_rows, 1);
    EXPECT_EQ(r.rho, 0.0);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.lambda_e(0), 0.0);
}

// =============================================================================================
// REVIEW RIDER M4 -- killers for each snap site the review found uncovered. Default options
// (tau = 1e-5); x = 0 and H = 0 unless stated. Every expectation is derived by hand.
// =============================================================================================

// FT -- T_k's part from a row OUTSIDE U (t_out) keeps a row visible, on a PINNED column
// (MUTATION KILLERS MT1, t_out's equality rows outside U dropped; MP1, pinned columns skipped by
// the snap test). Column 0 free and homogeneous; column 1 pinned at its lower bound 0; rows
// e0 = x0 + x1 (lambda^ 1e-20) and e1 = x1 (outside U: it touches only the pinned column).
// Column 0 fails (r = t = 1e-20): C = {0}, U = {e0}. At column 1, T_1 = t_out = |lambda_e1|:
// with lambda_e1 = 1e-20 the term of e0 equals it, e0 is not removable, snap(lambda^) is not
// built, and null (e0 = 0) is exact: candidate 2. With lambda_e1 = 0, T_1 = 0 (no test) and
// e0 snaps: candidate 1. Either mutant sees T_1 = 0 in the first leg and answers candidate 1.
TEST(StationarityWitness, FT_RowOutsideUOnAPinnedColumnKeepsTheRowVisible) {
    QpProblem qp =
        make_qp(2, {}, Vec::Zero(2), 2, {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1)}, 0, {});
    qp.lower = vec({-10.0, 0.0});
    qp.upper = vec({10.0, 10.0});
    for (const auto &[outside, expect_cand] : {std::pair{1e-20, 2}, std::pair{0.0, 1}}) {
        SCOPED_TRACE(outside);
        Pt p = point(qp);
        p.bs[1] = BoundState::kAtLower;
        p.le = vec({1e-20, outside});
        const StationarityWitnessReading r = read(qp, p);
        ASSERT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_EQ(r.component_rows, 1);
        EXPECT_EQ(r.winning_candidate, expect_cand);
        EXPECT_EQ(r.snapped_rows, expect_cand == 1 ? 1 : 0);
        EXPECT_EQ(r.factorizations, 0);
        EXPECT_EQ(r.lambda_e(0), 0.0);
    }
}

// FHx -- a column with g = 0 and Hx != 0 decides the snap (MUTATION KILLER MH1, |Hx| dropped
// from t_out). Column 0 free and homogeneous; column 1 pinned at its lower bound 1 with x1 = 1,
// H11 = 1e-20, g1 = 0, so (Hx)_1 = 1e-20 and no datum g is nonzero anywhere. Row e0 = x0 + x1
// (lambda^ 1e-20). Column 0 fails; at column 1, T_1 = |(Hx)_1| = e0's term: not removable, null
// is exact (candidate 2). Without |Hx| in T, T_1 = 0, e0 snaps (candidate 1).
TEST(StationarityWitness, FHx_HessianTermOnADataFreeColumnKeepsTheRowVisible) {
    QpProblem qp =
        make_qp(2, {trip(1, 1, 1e-20)}, Vec::Zero(2), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    qp.lower = vec({-10.0, 1.0});
    qp.upper = vec({10.0, 10.0});
    Pt p = point(qp);
    p.x = vec({0.0, 1.0});
    p.bs[1] = BoundState::kAtLower;
    p.le = vec({1e-20});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 2);
    EXPECT_EQ(r.snapped_rows, 0);
    EXPECT_EQ(r.factorizations, 0);
}

// FI -- the snap over an INEQUALITY row (mi > 0: the Ai branch of the snap data and t_out's
// in_in test). FT with inequality rows: i0 = x0 + x1 WORKING (lambda_i 1e-20), i1 = x1
// NON-working (outside U; lambda_i 0 or 1e-20). Leg a (i1 = 0): T_1 = 0, i0 snaps, candidate 1
// with lambda_i(0) == 0.0 (MUTATION KILLER MI1, t_out's in_in test inverted: i0's own term then
// sits in T_1 and keeps it visible, candidate 2). Leg b (i1 = 1e-20): T_1 = |lambda_i1|, i0 is
// visible, null wins, candidate 2 (MUTATION KILLER MI2, inequality rows given no snap entries:
// i0 is then vacuously removable and snaps, candidate 1).
TEST(StationarityWitness, FI_InequalityRowSnapAndOutsideInequalityRow) {
    QpProblem qp =
        make_qp(2, {}, Vec::Zero(2), 0, {}, 2, {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1)});
    qp.lower = vec({-10.0, 0.0});
    qp.upper = vec({10.0, 10.0});
    for (const auto &[outside, expect_cand] : {std::pair{0.0, 1}, std::pair{1e-20, 2}}) {
        SCOPED_TRACE(outside);
        Pt p = point(qp);
        p.bs[1] = BoundState::kAtLower;
        p.working = {0};
        p.li = vec({1e-20, outside});
        const StationarityWitnessReading r = read(qp, p);
        ASSERT_EQ(r.tier, WitnessTier::kExact);
        EXPECT_EQ(r.component_rows, 1);
        EXPECT_EQ(r.winning_candidate, expect_cand);
        EXPECT_EQ(r.snapped_rows, expect_cand == 1 ? 1 : 0);
        EXPECT_EQ(r.lambda_i(0), 0.0);
    }
}

// F3P -- a THREE-PASS eviction chain (MUTATION KILLER MS9, the fixed point capped at two
// passes). Columns 0..5 a chain, rows e_j = x_j - x_{j+1} (j = 0..4) with lambda^ = 1, g0 = -1,
// g5 = 1 (every column reads 0); noise row n = x1 + x6 (1e-21) on homogeneous column 6, which
// fails. Pass 1 removes e0 and e4 (visible against g0, g5); pass 2 removes e1 and e3 (visible
// against e0's and e4's terms, which now stay); pass 3 removes e2; pass 4 changes nothing:
// S = {n}, snap(lambda^) exact at candidate 1. Capped at two passes, e2 is still in S, the snap
// zeroes a needed row and candidate 1 is not exact.
TEST(StationarityWitness, F3P_ThreePassEvictionChain) {
    std::vector<Trip> ae;
    for (Index j = 0; j < 5; ++j) {
        ae.push_back(trip(j, j, 1.0));
        ae.push_back(trip(j, j + 1, -1.0));
    }
    ae.push_back(trip(5, 1, 1.0));
    ae.push_back(trip(5, 6, 1.0));
    const QpProblem qp = make_qp(7, {}, vec({-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0}), 6, ae, 0, {});
    Pt p = point(qp);
    p.le = vec({1.0, 1.0, 1.0, 1.0, 1.0, 1e-21});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.winning_candidate, 1);
    EXPECT_EQ(r.snapped_rows, 1);
    EXPECT_EQ(r.factorizations, 0);
    EXPECT_EQ(r.lambda_e(5), 0.0);
    EXPECT_EQ(r.lambda_e(2), 1.0);
}

// FS2W -- a STAGE-2 winner whose iterate the snap reads through (MUTATION KILLER MSW, stage-2
// iterates not read through). F17's problem (stage 2 recovers column B) plus a homogeneous
// column 2 and a row e1 = x0 + x2 with lambda^ 1e-21, so column 2 fails at lambda^ and joins C.
// e1's exact least-squares value is 0, and column 2's weight is the zero-magnitude fill, so every
// iterate holds e1 at a tiny nonzero value below 100 u of column 0's terms (~1e3): removable. The
// stage-2 winner is snap(iterate), e1 = 0.0 exactly. Not read through, column 2 reads r = t =
// that value (rho = 1/tau) and no stage-2 candidate is exact.
TEST(StationarityWitness, FS2W_StageTwoWinnerIsReadThroughTheSnap) {
    const double b = 1e-3, a = b + 1e-6;
    const QpProblem qp =
        make_qp(3, {trip(0, 0, 1.0)}, vec({-1e3 - a, -b, 0.0}), 2,
                {trip(0, 0, 1), trip(0, 1, 1), trip(1, 0, 1), trip(1, 2, 1)}, 0, {});
    Pt p = point(qp);
    p.x = vec({1e3, 0.0, 0.0});
    p.le = vec({2e3, 1e-21});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_GE(r.winning_candidate, 6); // a stage-2 candidate
    EXPECT_GE(r.snapped_rows, 1);
    EXPECT_EQ(r.lambda_e(1), 0.0);
    EXPECT_NEAR(r.lambda_e(0), b, 1e-12);
}

// FNS -- the STAR side's noise share, on an UNSNAPPED lambda^ that wins the floor tier (MUTATION
// KILLER MF2, nu_star removed; MF1 too). Column 0 free and homogeneous, touched by e0 = x0 + x1
// (lambda^ -1e-20) and two NON-working inequality rows v1 = v2 = x0 with lambda_i = (1, -(1-d)),
// d = 50 u (F9's construction): column 0 reads r = d in every candidate (the 1e-20 is lost
// against 1), t = |r| = d, c u m = 8 u: not exact (rho ~ 8e4), floor (d < 8 u + 200 u). Column 1
// pinned at its lower bound 0, touched by e0 only. C = {0}, U = {e0}; e0 is removable (100 u of
// T_0 = 1 from the outside rows; T_1 = 0), so snap(lambda^), null and every read-through iterate
// are the zero vector, whose reading is bit-identical to lambda^'s: lambda^ (candidate 0) wins
// the floor tier on the (rank, rho, order) key, with e0 in S(lambda*). z*_1 = -1e-20 at a lower
// bound: wrong_star = 1e-20 - c u m* - nu*_1 = -2 u 1e-20 <= 0 with nu*_1 = 1e-20; no flip.
// Without nu_star, 1e-20 (1 - 2u) > otol t*_1 = 1e-26 and a flip is counted on a noise sign.
TEST(StationarityWitness, FNS_UnsnappedFloorWinnerReadsTheStarNoiseShare) {
    QpProblem qp = make_qp(2, {}, Vec::Zero(2), 1, {trip(0, 0, 1), trip(0, 1, 1)}, 2,
                           {trip(0, 0, 1), trip(1, 0, 1)});
    qp.lower = vec({-10.0, 0.0});
    qp.upper = vec({10.0, 10.0});
    Pt p = point(qp);
    p.bs[1] = BoundState::kAtLower;
    p.le = vec({-1e-20});
    p.li = vec({1.0, -(1.0 - 50.0 * kU)});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kFloor);
    EXPECT_EQ(r.winning_candidate, 0);
    EXPECT_EQ(r.snapped_rows, 0);
    EXPECT_EQ(r.lambda_e(0), -1e-20);
    EXPECT_EQ(r.z(1), -1e-20);
    EXPECT_FALSE(r.bound_sign_flip);
}

// FF2 -- FF with the noise share on a pinned column whose T_k is POSITIVE (review rider M3: the
// removable row is tested there, not vacuous). FF's problem plus two equality rows v1 = v2 = x1
// outside U (they touch only the pinned column) with lambda^ (1, -1): T_1 = 1, atl's outside part
// cancels. e1's lambda^ = -50 u, z^_1 = -50 u: e1 is removable (50 u <= 100 u T_1; its other
// column is homogeneous), nu^_1 = 50 u, and wrong_hat = 50 u - c u m^ (c = 5, m^ ~ 2: 10 u) -
// 50 u <= 0: not wrong. Without nu, 40 u > otol t^_1 (t^_1 = |atl^_1| = 50 u): wrong, no flip.
// The witness needs lambda*_e0 = -2, z*_1 = -2 + 1 - 1 = -2: wrong at a lower bound. One flip.
TEST(StationarityWitness, FF2_FlipNoiseShareOnAPinnedColumnWithPositiveScale) {
    QpProblem qp = make_qp(
        3, {}, vec({2.0, 0.0, 0.0}), 4,
        {trip(0, 0, 1), trip(0, 1, 1), trip(1, 1, 1), trip(1, 2, 1), trip(2, 1, 1), trip(3, 1, 1)},
        0, {});
    qp.lower = vec({-10.0, 0.0, -10.0});
    qp.upper = vec({10.0, 10.0, 10.0});
    Pt p = point(qp);
    p.bs[1] = BoundState::kAtLower;
    p.le = vec({0.0, -50.0 * kU, 1.0, -1.0});
    p.z = vec({0.0, -50.0 * kU, 0.0});
    const StationarityWitnessReading r = read(qp, p);
    ASSERT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_EQ(r.component_rows, 2);
    EXPECT_NEAR(r.lambda_e(0), -2.0, 1e-12);
    EXPECT_EQ(r.lambda_e(1), 0.0);
    EXPECT_NEAR(r.z(1), -2.0, 1e-12);
    EXPECT_TRUE(r.bound_sign_flip);
}

// =============================================================================================
// THE EXIT DATA-HALF READING (AMENDMENT-QPCS-M8 section 3): the certificate's data half read,
// non-enforcing, on the EXPORTED point and multipliers, on every reading but a contract error. It
// is not a tier and not a term of `clean`. L(c): min 1/2|x|^2 - c (x0 + x1) s.t. x0 + x1 = 1, the
// box the whole line, both columns free; optimum x = (0.5, 0.5), lambda_e = c - 0.5. Column i's
// residual is r_i = x_i - c + lambda_e, its scale t_i = 1 at c = 1; the row's scale is
// max(1, |b|, |a|_1 |x|inf). Expectations are hand-derived in the amendment (sections 3.4, 3.6).
// =============================================================================================
namespace {
QpProblem line_l(double c) {
    QpProblem qp = make_qp(2, {trip(0, 0, 1), trip(1, 1, 1)}, vec({-c, -c}), 1,
                           {trip(0, 0, 1), trip(0, 1, 1)}, 0, {});
    qp.be = vec({1.0});
    return qp;
}
} // namespace

// FX1 (MUTATION KILLERS ME2, ME4): the row 2e-8 off at row scale 1 + 2e-8 is 20 feas_tol, past the
// data half's 10 feas_tol; stationarity is 0 up to rounding, so the tier is column-local.
TEST(StationarityWitness, FX1_ColumnLocalExitRowPastTenFeasTolRefuses) {
    const QpProblem qp = line_l(1.0);
    Pt p = point(qp);
    p.x = vec({0.5 + 1e-8, 0.5 + 1e-8});
    p.le = vec({0.5 - 1e-8});
    QpOptions opts;
    opts.feasibility_tol = 1e-9;
    opts.optimality_tol = 1e-6;
    const StationarityWitnessReading r = read(qp, p, opts);
    EXPECT_EQ(r.tier, WitnessTier::kColumnLocal);
    EXPECT_TRUE(r.exit_data_half_refusal);
    EXPECT_FALSE(r.data_half_refusal); // not a searched tier
}

// FX2: the exact KKT point holds the exit data half.
TEST(StationarityWitness, FX2_ExactKktPointExitHolds) {
    const QpProblem qp = line_l(1.0);
    Pt p = point(qp);
    p.x = vec({0.5, 0.5});
    p.le = vec({0.5});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kColumnLocal);
    EXPECT_FALSE(r.exit_data_half_refusal);
}

// FX4 (MUTATION KILLER ME5): a contract error reads no exit data half and counts none.
TEST(StationarityWitness, FX4_ContractErrorCountsNoExitRefusal) {
    const QpProblem qp = line_l(1.0);
    Pt p = point(qp);
    p.x = vec({0.5, 0.5});
    p.le = vec({0.5});
    QpOptions opts;
    opts.optimality_tol = 0.0;
    const StationarityWitnessReading r = read(qp, p, opts);
    EXPECT_EQ(r.tier, WitnessTier::kContractError);
    EXPECT_FALSE(r.exit_data_half_refusal);
    hven::test::WitnessView w;
    fold_witness_reading(w, r);
    EXPECT_EQ(w.witness_contract_errors, 1);
    EXPECT_EQ(w.witness_exit_data_half_refusals, 0);
}

// FX5 (MUTATION KILLERS ME1, ME2): a searched exact tier whose witness lambda* = 0.5 differs from
// the exported lambda^ = 0.5 + 2e-8 by >= 1.9e-8. The data half holds at lambda* and refuses at
// lambda^ (exported stationarity 2e-8 = 20 opt_tol, past 10 opt_tol): the exit reading reads the
// exported multipliers. Clean, since `clean` does not include the exit reading.
TEST(StationarityWitness, FX5_SearchedExactTierReadsTheExportedMultipliers) {
    const QpProblem qp = line_l(1.0);
    Pt p = point(qp);
    p.x = vec({0.5, 0.5});
    p.le = vec({0.5 + 2e-8});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kExact);
    EXPECT_GE(r.winning_candidate, 2);
    ASSERT_EQ(r.lambda_e.size(), 1);
    EXPECT_LE(std::abs(r.lambda_e(0) - 0.5), 1e-12);
    EXPECT_TRUE(r.exit_data_half_refusal);
    EXPECT_FALSE(r.data_half_refusal);
    EXPECT_TRUE(r.clean);
}

// FX6 (MUTATION KILLERS ME2, ME3): x = (0.5 + d, 0.5 - d), d = 10.1 opt_tol, on the row; the best
// multiplier leaves residual d on both columns, so no candidate passes and both failing columns
// touch e0: kRefusal. The exported stationarity d = 10.1 opt_tol refuses the exit data half.
TEST(StationarityWitness, FX6_NonPassTierStillReadsTheExit) {
    const QpProblem qp = line_l(1.0);
    Pt p = point(qp);
    const double d = 10.1e-9;
    p.x = vec({0.5 + d, 0.5 - d});
    p.le = vec({0.5});
    const StationarityWitnessReading r = read(qp, p);
    EXPECT_EQ(r.tier, WitnessTier::kRefusal);
    EXPECT_TRUE(r.exit_data_half_refusal);
    EXPECT_FALSE(r.data_half_refusal);
    EXPECT_FALSE(r.clean);
}
