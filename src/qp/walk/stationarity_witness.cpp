// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The stationarity-witness reading (M8 QPC-S). The contract, the tier partition and the claim a
// pass makes are in include/hven/detail/qp/walk/stationarity_witness.h; this file is the
// algorithm. CLAUDE.md section 5: orchestration, not a hot path -- it runs once per walk exit and
// only with the option on, so it lives in a translation unit of its own.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <limits>
#include <stdexcept>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/core/inf_norm.h>
#include <hven/detail/qp/walk/stationarity_witness.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/linear/dense_symmetric_factor.h>

namespace hven::detail {

namespace {

constexpr double kUnitRoundoff = 0.5 * std::numeric_limits<double>::epsilon();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr int kCandidateLambdaHat = 0;
constexpr int kCandidateSnapHat = 1;
constexpr int kCandidateNull = 2;
constexpr int kCandidateStage1 = 3; // 3, 4, 5
constexpr int kCandidateStage2 = 6; // 6, 7, 8
static_assert(kWitnessSnapFactor == kCertificateGateRoundingZeroFactor,
              "the row snap's kappa_z is the gate's rounding-zero factor");

using SpMatCM = Eigen::SparseMatrix<double, Eigen::ColMajor>;

// ratio_i = e / (tau t): 0/0 = 0, e > 0 over t = 0 = +inf.
double column_ratio(double e, double t, double tau) {
    if (e == 0.0) {
        return 0.0;
    }
    if (t > 0.0) {
        return e / (tau * t);
    }
    return kInf;
}

// The multiplier-independent data of a reading: Hx, the |H||x| + |g| magnitude, the nonzero counts.
class Fixed {
  public:
    const QpProblem &qp_;
    const WorkingSet &ws_;
    Index n_ = 0;
    double tau_ = 0.0;
    Vec hx_;  // H x
    Vec mhg_; // (|H||x|)_i + |g_i|
    Vec c_;   // c_i, certificate_reading's nonzero count
    SpMatRM ae_abs_, ai_abs_;
    SpMatCM ae_cm_, ai_cm_; // column access (all rows)
    std::vector<char> is_free_;

    Fixed(const QpProblem &q, const WorkingSet &w, const Vec &x, double otol)
        : qp_(q), ws_(w), n_(q.n()), tau_(kCertificateGateStationarityFactor * otol) {
        hx_ = qp_.H.selfadjointView<Eigen::Upper>() * x;
        const SpMatRM h_abs = qp_.H.cwiseAbs();
        const SpMatRM h_pat = h_abs.cwiseSign();
        mhg_ = h_abs.selfadjointView<Eigen::Upper>() * x.cwiseAbs() + qp_.g.cwiseAbs();
        const Vec ones_n = Vec::Ones(n_);
        c_ = h_pat.selfadjointView<Eigen::Upper>() * ones_n + Vec::Constant(n_, 1.0);
        if (qp_.me() > 0) {
            ae_abs_ = qp_.Ae.cwiseAbs();
            const Vec ones_e = Vec::Ones(qp_.me());
            c_ += SpMatRM(ae_abs_.cwiseSign()).transpose() * ones_e;
            ae_cm_ = SpMatCM(qp_.Ae);
        }
        if (qp_.mi() > 0) {
            ai_abs_ = qp_.Ai.cwiseAbs();
            const Vec ones_i = Vec::Ones(qp_.mi());
            c_ += SpMatRM(ai_abs_.cwiseSign()).transpose() * ones_i;
            ai_cm_ = SpMatCM(qp_.Ai);
        }
        is_free_.assign(static_cast<std::size_t>(n_), 0);
        for (Index i = 0; i < n_; ++i) {
            is_free_[static_cast<std::size_t>(i)] =
                ws_.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree ? 1 : 0;
        }
    }
};

// THE ONE per-column routine every reading goes through (tier L, tier F, candidate 0, every other
// candidate, the witness readings): column i of R(lambda), from scratch, in one fixed summation
// order, so no two readings of the same multipliers can differ.
struct ColumnVals {
    double r = 0.0, m = 0.0, m_a = 0.0, t = 0.0;
    bool finite() const { return std::isfinite(r) && std::isfinite(m) && std::isfinite(t); }
};

ColumnVals read_column(const Fixed &f, Index i, const Vec &le, const Vec &li) {
    const QpProblem &qp = f.qp_;
    double atl = 0.0, mA = 0.0;
    if (qp.me() > 0) {
        for (SpMatCM::InnerIterator it(f.ae_cm_, i); it; ++it) {
            atl += it.value() * le(it.row());
            mA += std::abs(it.value()) * std::abs(le(it.row()));
        }
    }
    if (qp.mi() > 0) {
        for (SpMatCM::InnerIterator it(f.ai_cm_, i); it; ++it) {
            atl += it.value() * li(it.row());
            mA += std::abs(it.value()) * std::abs(li(it.row()));
        }
    }
    ColumnVals v;
    v.r = f.hx_(i) + qp.g(i) + atl;
    v.m = f.mhg_(i) + mA;
    v.m_a = mA;
    v.t = std::max({std::abs(qp.g(i)), std::abs(f.hx_(i)), std::abs(atl)});
    return v;
}

// |r_i| - c_i u m_i, and e_i = max(0, that): the evaluation-rounding excess every verdict reads.
double column_base(const Fixed &f, Index i, const ColumnVals &v) {
    return std::abs(v.r) - f.c_(i) * kUnitRoundoff * v.m;
}

double column_excess(const Fixed &f, Index i, const ColumnVals &v) {
    return std::max(0.0, column_base(f, i, v));
}

// The component C (free columns) and U (equality rows, then working inequality rows), both
// ascending, and what the search reads about them.
struct Component {
    std::vector<Index> cols;           // C
    std::vector<Index> rows;           // U: id < me is equality row id, else inequality row id - me
    std::vector<Index> col_pos;        // full column -> position in C, or -1
    std::vector<Index> col_row_degree; // per C position: stored nonzeros over U rows
    Vec col_row_abs_sum;               // per C position: sum_{j in U} |a_ji|
    Mat b;                             // nc x nu, b(i, j) = a_{U_j, C_i}

    Index nc() const { return static_cast<Index>(cols.size()); }
    Index nu() const { return static_cast<Index>(rows.size()); }
};

// The result of reading one multiplier vector over C.
struct CandidateEval {
    bool finite = true;
    double rho = 0.0, rho_loc = 0.0, rho_comp = 0.0;
    double kappa_req = 0.0;
    Vec rho_col; // per C position, the column ratio
    Vec r, m, m_a, t;
};

struct Candidate {
    int id = 0;
    Vec lam_u;         // over U
    Index snapped = 0; // rows the snap zeroed to form lam_u
    CandidateEval ev;
    int rank() const { return ev.rho <= 1.0 ? 0 : (ev.rho_loc <= 1.0 ? 1 : 2); }
};

// THE ROW SNAP's data: every stored nonzero of every row of U (any column, free or pinned), and the
// part of T_k that no snap can remove -- max(|g_k|, |(Hx)_k|, max over rows outside U of
// |a_vk lambda^_v|) -- on the union of those rows' columns.
struct SnapData {
    struct Entry {
        Index col;
        double abs_a;
    };
    std::vector<std::vector<Entry>> row_entries; // per U position
    std::vector<Index> cols;                     // union of the rows' columns, ascending
    Vec t_out;                                   // per full column (read on `cols` only)
};

// The rounding-zero set S of the multipliers lam_u over U (header: THE ROW SNAP): S_0 = the rows
// with lam_u != 0; each pass keeps the rows whose term |a_uk lam_u| is <= kappa_z u T_k(S) at
// every column with T_k(S) > 0, T_k(S) the max of t_out and the terms of the rows NOT in S. Every
// violator of a pass leaves at once, so the set is order-free; T only grows as S shrinks, so the
// loop ends within |U| + 1 passes. `t` is scratch of size n.
std::vector<char> rounding_zero_rows(const SnapData &sd, const Vec &lam_u, Vec &t) {
    const std::size_t nu = sd.row_entries.size();
    std::vector<char> in_s(nu, 0);
    for (std::size_t u = 0; u < nu; ++u) {
        in_s[u] = lam_u(static_cast<Index>(u)) != 0.0 ? 1 : 0;
    }
    constexpr double kZu = kWitnessSnapFactor * kUnitRoundoff;
    for (;;) {
        for (Index k : sd.cols) {
            t(k) = sd.t_out(k);
        }
        for (std::size_t u = 0; u < nu; ++u) {
            if (in_s[u]) {
                continue;
            }
            const double lam = std::abs(lam_u(static_cast<Index>(u)));
            for (const SnapData::Entry &e : sd.row_entries[u]) {
                t(e.col) = std::max(t(e.col), e.abs_a * lam);
            }
        }
        bool changed = false;
        std::vector<char> keep = in_s;
        for (std::size_t u = 0; u < nu; ++u) {
            if (!in_s[u]) {
                continue;
            }
            const double lam = std::abs(lam_u(static_cast<Index>(u)));
            for (const SnapData::Entry &e : sd.row_entries[u]) {
                const double tk = t(e.col);
                if (tk > 0.0 && !(e.abs_a * lam <= kZu * tk)) {
                    keep[u] = 0;
                    changed = true;
                    break;
                }
            }
        }
        if (!changed) {
            return in_s;
        }
        in_s = std::move(keep);
    }
}

// snap(lam_u): every row of the rounding-zero set reads as exactly 0.0. Returns the count zeroed.
Index snap_rows(const SnapData &sd, Vec &lam_u, Vec &t) {
    const std::vector<char> in_s = rounding_zero_rows(sd, lam_u, t);
    Index count = 0;
    for (std::size_t u = 0; u < in_s.size(); ++u) {
        if (in_s[u]) {
            lam_u(static_cast<Index>(u)) = 0.0;
            ++count;
        }
    }
    return count;
}

// The flip reading's noise share: nu_k = sum over rows u of the rounding-zero set at lam_u of
// |a_uk lam_u|, on the rows' columns (zero elsewhere).
Vec flip_noise(const SnapData &sd, const Vec &lam_u, Index n, Vec &t) {
    Vec nu = Vec::Zero(n);
    const std::vector<char> in_s = rounding_zero_rows(sd, lam_u, t);
    for (std::size_t u = 0; u < in_s.size(); ++u) {
        if (!in_s[u]) {
            continue;
        }
        const double lam = std::abs(lam_u(static_cast<Index>(u)));
        for (const SnapData::Entry &e : sd.row_entries[u]) {
            nu(e.col) += e.abs_a * lam;
        }
    }
    return nu;
}

// lambda restricted to U written into copies of the exported vectors.
void expand(const Component &comp, Index me, const Vec &le0, const Vec &li0, const Vec &lam_u,
            Vec &le, Vec &li) {
    le = le0;
    li = li0;
    for (Index u = 0; u < comp.nu(); ++u) {
        const Index id = comp.rows[static_cast<std::size_t>(u)];
        if (id < me) {
            le(id) = lam_u(u);
        } else {
            li(id - me) = lam_u(u);
        }
    }
}

// R(lambda*) over C only (settler C601 A3), from scratch, with the three floors.
CandidateEval evaluate(const Fixed &f, const Component &comp, const Vec &le, const Vec &li,
                       const Vec &lam_u) {
    const Index nc = comp.nc();
    CandidateEval ev;
    ev.rho_col = Vec::Zero(nc);
    ev.r.resize(nc);
    ev.m.resize(nc);
    ev.m_a.resize(nc);
    ev.t.resize(nc);
    double lam_max = 0.0;
    for (Index u = 0; u < comp.nu(); ++u) {
        lam_max = std::max(lam_max, std::abs(lam_u(u)));
    }
    if (!std::isfinite(lam_max)) {
        ev.finite = false;
        return ev;
    }
    constexpr double kKw = kWitnessFloorFactor;
    double rho = 0.0, rho_loc = 0.0, rho_comp = 0.0, kappa = 0.0;
    for (Index a = 0; a < nc; ++a) {
        const Index i = comp.cols[static_cast<std::size_t>(a)];
        const ColumnVals v = read_column(f, i, le, li);
        if (!v.finite()) {
            ev.finite = false;
            return ev;
        }
        const double r = v.r, m = v.m, mA = v.m_a, t = v.t;
        ev.r(a) = r;
        ev.m(a) = m;
        ev.m_a(a) = mA;
        ev.t(a) = t;
        const double base = column_base(f, i, v);
        const double e = column_excess(f, i, v);
        const double e_loc = std::max(0.0, base - kKw * kUnitRoundoff * mA);
        const double e_comp =
            std::max(0.0, base - kKw * kUnitRoundoff * comp.col_row_abs_sum(a) * lam_max);
        const double ri = column_ratio(e, t, f.tau_);
        ev.rho_col(a) = ri;
        rho = std::max(rho, ri);
        rho_loc = std::max(rho_loc, column_ratio(e_loc, t, f.tau_));
        rho_comp = std::max(rho_comp, column_ratio(e_comp, t, f.tau_));
        if (e > f.tau_ * t) {
            const double den = kUnitRoundoff * mA;
            const double req = den > 0.0 ? (e - f.tau_ * t) / den : kInf;
            kappa = std::max(kappa, req);
        }
    }
    ev.rho = rho;
    ev.rho_loc = rho_loc;
    ev.rho_comp = rho_comp;
    ev.kappa_req = kappa;
    return ev;
}

// Weights that are 0 mark a column with no magnitude: it gets 2^53 times the heaviest row-relative
// weight of a neighbour -- max over rows j through it and columns k of weight > 0 of
// w_k |a_jk| / |a_ji| -- or 1 if there is none. Only the INPUT's positive weights count (not the
// ones filled here), so the result does not depend on the column order.
Vec fill_zero_weights(const Vec &w_in, const Mat &B) {
    const Index nc = B.rows(), nu = B.cols();
    Vec w = w_in;
    Vec col_max = Vec::Zero(nu);
    for (Index j = 0; j < nu; ++j) {
        for (Index i = 0; i < nc; ++i) {
            if (w_in(i) > 0.0) {
                col_max(j) = std::max(col_max(j), w_in(i) * std::abs(B(i, j)));
            }
        }
    }
    for (Index a = 0; a < nc; ++a) {
        if (w_in(a) > 0.0) {
            continue;
        }
        double best = 0.0;
        for (Index j = 0; j < nu; ++j) {
            if (B(a, j) != 0.0 && col_max(j) > 0.0) {
                best = std::max(best, col_max(j) / std::abs(B(a, j)));
            }
        }
        w(a) = best > 0.0 ? best * kWitnessZeroMagnitudeWeight : 1.0;
    }
    return w;
}

// One least-squares stage: M = Omega B D, K = [[I, M], [M', -delta^2 I]] factorized once, the
// first solve and kWitnessRefinementSteps refinements toward the unregularized system. Fills
// `iterates` with the candidates lam_start + D yhat after each solve. Returns false on a skip.
bool run_stage(const Component &comp, const Vec &omega, const Vec &lam_start, const Vec &r_start,
               StationarityWitnessReading &out, std::vector<Vec> &iterates) {
    const Index nc = comp.nc(), nu = comp.nu();
    const Index N = nc + nu;
    Mat M(nc, nu);
    Vec dscale(nu);
    for (Index j = 0; j < nu; ++j) {
        double sq = 0.0;
        for (Index i = 0; i < nc; ++i) {
            const double v = omega(i) * comp.b(i, j);
            M(i, j) = v;
            sq += v * v;
        }
        const double nrm = std::sqrt(sq);
        dscale(j) = (nrm > 0.0 && std::isfinite(nrm)) ? 1.0 / nrm : 1.0;
        for (Index i = 0; i < nc; ++i) {
            M(i, j) *= dscale(j);
        }
    }
    const Vec b = -(omega.array() * r_start.array()).matrix();
    if (!M.allFinite() || !b.allFinite()) {
        return false;
    }
    Mat K = Mat::Zero(N, N);
    for (Index i = 0; i < nc; ++i) {
        K(i, i) = 1.0;
    }
    for (Index j = 0; j < nu; ++j) {
        K(nc + j, nc + j) = -kWitnessDelta * kWitnessDelta;
        for (Index i = 0; i < nc; ++i) {
            K(i, nc + j) = M(i, j);
        }
    }
    hven::linear::DenseSymmetricFactor factor;
    factor.set_threads(1);
    out.factor_threads = factor.threads();
    ++out.factorizations;
    out.factorization_work += (N * N * N + 2) / 3;
    if (factor.try_factorize(K, hven::linear::Triangle::kUpper) !=
        hven::linear::DenseFactorizeOutcome::kOk) {
        return false;
    }
    Vec s = Vec::Zero(nc), yhat = Vec::Zero(nu);
    Mat rhs(N, 1), sol(N, 1);
    for (int k = 0; k <= kWitnessRefinementSteps; ++k) {
        rhs.col(0).head(nc) = b - s - M * yhat;
        rhs.col(0).tail(nu) = -(M.transpose() * s);
        factor.solve(rhs, sol);
        if (!sol.allFinite()) {
            return false;
        }
        s += sol.col(0).head(nc);
        yhat += sol.col(0).tail(nu);
        Vec cand = lam_start;
        for (Index j = 0; j < nu; ++j) {
            cand(j) += dscale(j) * yhat(j);
        }
        if (!cand.allFinite()) {
            return false;
        }
        iterates.push_back(std::move(cand));
    }
    return true;
}

} // namespace

double stationarity_relative_scale(const QpProblem &qp, const Vec &x, const Vec &lambda_e,
                                   const Vec &lambda_i) {
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * x;
    double s = nan_sticky_max(nan_sticky_inf_norm(hx), nan_sticky_inf_norm(qp.g));
    if (qp.me() > 0) {
        s = nan_sticky_max(s, nan_sticky_inf_norm(Vec(qp.Ae.transpose() * lambda_e)));
    }
    if (qp.mi() > 0) {
        s = nan_sticky_max(s, nan_sticky_inf_norm(Vec(qp.Ai.transpose() * lambda_i)));
    }
    return s;
}

namespace {

void read_body(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &lambda_e,
               const Vec &lambda_i, const Vec &z, const QpOptions &opts,
               StationarityWitnessReading &out) {
    const Index n = qp.n(), me = qp.me(), mi = qp.mi();
    // THE CONTRACT: sizes the caller owns. A mismatch is a bug, never a skip.
    if (x.size() != n || z.size() != n || lambda_e.size() != me || lambda_i.size() != mi ||
        qp.H.rows() != n || qp.H.cols() != n || qp.Ae.cols() != n || qp.Ai.cols() != n ||
        static_cast<Index>(ws.bound_state().size()) != n) {
        throw std::invalid_argument(fmt::format(
            "stationarity_witness_reading: sizes n={} x={} z={} me={} lambda_e={} mi={} "
            "lambda_i={} bound_state={} do not agree",
            n, x.size(), z.size(), me, lambda_e.size(), mi, lambda_i.size(),
            ws.bound_state().size()));
    }
    for (Index row : ws.active_ineq()) {
        if (row < 0 || row >= mi) {
            throw std::invalid_argument(fmt::format(
                "stationarity_witness_reading: working row {} outside [0, {})", row, mi));
        }
    }
    // The tolerance the verdict is read against must be a positive finite number: anything else
    // is a caller bug (a NaN tau would make every ratio false and read as a pass).
    if (!(std::isfinite(opts.optimality_tol) && opts.optimality_tol > 0.0)) {
        throw std::invalid_argument(fmt::format(
            "stationarity_witness_reading: optimality_tol {} must be finite and positive",
            opts.optimality_tol));
    }
    if (!(x.allFinite() && lambda_e.allFinite() && lambda_i.allFinite() && z.allFinite())) {
        out.tier = WitnessTier::kNumericalSkip;
        return;
    }
    const Fixed f(qp, ws, x, opts.optimality_tol);
    // The exported multipliers, read on every free column.
    std::vector<Index> failing;
    double rho_hat = 0.0;
    double worst_e = 0.0;
    for (Index i = 0; i < n; ++i) {
        if (!f.is_free_[static_cast<std::size_t>(i)]) {
            continue;
        }
        const ColumnVals hv = read_column(f, i, lambda_e, lambda_i);
        if (!hv.finite()) {
            out.tier = WitnessTier::kNumericalSkip;
            return;
        }
        const double e = column_excess(f, i, hv);
        worst_e = std::max(worst_e, e);
        const double ri = column_ratio(e, hv.t, f.tau_);
        rho_hat = std::max(rho_hat, ri);
        if (!(ri <= 1.0)) {
            failing.push_back(i);
        }
    }
    out.rho_hat = rho_hat;
    out.rho = rho_hat;
    out.failing_columns = static_cast<Index>(failing.size());
    out.lambda_e = lambda_e;
    out.lambda_i = lambda_i;
    out.z = z;

    // THE SCALE-FLOOR READINGS (S4, plain relative-only form): every certified exit.
    const double s_rel = stationarity_relative_scale(qp, x, lambda_e, lambda_i);
    if (s_rel < 1.0) {
        out.scale_floor_binds = true;
        out.scale_relative_stationarity_refusal =
            !(worst_e <= kCertificateGateStationarityFactor * opts.optimality_tol * s_rel);
        out.scale_relative_sign_refusal =
            !(worst_wrong_sign(qp, ws, lambda_i, z, nullptr) <= opts.optimality_tol * s_rel);
    }
    const auto finish_s4 = [&out]() {
        out.scale_relative_witnessed =
            out.scale_floor_binds && out.scale_relative_stationarity_refusal &&
            (out.tier == WitnessTier::kExact || out.tier == WitnessTier::kFloor);
    };

    // TIER L: the exported multipliers already pass column-locally.
    if (failing.empty()) {
        out.tier = WitnessTier::kColumnLocal;
        finish_s4();
        return;
    }

    // THE COMPONENT: the failing free columns joined to the equality and working inequality rows
    // they touch, and transitively to those rows' other free columns, through stored entries
    // that are not zero.
    Component comp;
    std::vector<char> col_in(static_cast<std::size_t>(n), 0);
    std::vector<char> eq_in(static_cast<std::size_t>(me), 0);
    std::vector<char> in_in(static_cast<std::size_t>(mi), 0);
    std::vector<char> working(static_cast<std::size_t>(mi), 0);
    for (Index row : ws.active_ineq()) {
        working[static_cast<std::size_t>(row)] = 1;
    }
    std::vector<Index> stack;
    for (Index i : failing) {
        col_in[static_cast<std::size_t>(i)] = 1;
        stack.push_back(i);
    }
    const auto join_row = [&](const SpMatRM &A, Index row) {
        for (SpMatRM::InnerIterator it(A, row); it; ++it) {
            const Index k = it.col();
            if (it.value() != 0.0 && f.is_free_[static_cast<std::size_t>(k)] &&
                !col_in[static_cast<std::size_t>(k)]) {
                col_in[static_cast<std::size_t>(k)] = 1;
                stack.push_back(k);
            }
        }
    };
    while (!stack.empty()) {
        const Index i = stack.back();
        stack.pop_back();
        if (qp.me() > 0) { // ae_cm is default-constructed (no outer array) when me == 0
            for (SpMatCM::InnerIterator it(f.ae_cm_, i); it; ++it) {
                const Index j = it.row();
                if (it.value() != 0.0 && !eq_in[static_cast<std::size_t>(j)]) {
                    eq_in[static_cast<std::size_t>(j)] = 1;
                    join_row(qp.Ae, j);
                }
            }
        }
        if (qp.mi() > 0) {
            for (SpMatCM::InnerIterator it(f.ai_cm_, i); it; ++it) {
                const Index j = it.row();
                if (it.value() != 0.0 && working[static_cast<std::size_t>(j)] &&
                    !in_in[static_cast<std::size_t>(j)]) {
                    in_in[static_cast<std::size_t>(j)] = 1;
                    join_row(qp.Ai, j);
                }
            }
        }
    }
    for (Index i = 0; i < n; ++i) {
        if (col_in[static_cast<std::size_t>(i)]) {
            comp.cols.push_back(i);
        }
    }
    for (Index j = 0; j < me; ++j) {
        if (eq_in[static_cast<std::size_t>(j)]) {
            comp.rows.push_back(j);
        }
    }
    for (Index j = 0; j < mi; ++j) {
        if (in_in[static_cast<std::size_t>(j)]) {
            comp.rows.push_back(me + j);
        }
    }
    out.component_columns = comp.nc();
    out.component_rows = comp.nu();
    if (comp.nc() + comp.nu() > kWitnessMaxDimension) {
        out.tier = WitnessTier::kSizeSkip;
        finish_s4();
        return;
    }
    comp.col_pos.assign(static_cast<std::size_t>(n), -1);
    for (Index a = 0; a < comp.nc(); ++a) {
        comp.col_pos[static_cast<std::size_t>(comp.cols[static_cast<std::size_t>(a)])] = a;
    }
    comp.b = Mat::Zero(comp.nc(), comp.nu());
    comp.col_row_degree.assign(static_cast<std::size_t>(comp.nc()), 0);
    comp.col_row_abs_sum = Vec::Zero(comp.nc());
    Vec lam_hat_u(comp.nu());
    for (Index u = 0; u < comp.nu(); ++u) {
        const Index id = comp.rows[static_cast<std::size_t>(u)];
        const bool eq = id < me;
        const SpMatRM &A = eq ? qp.Ae : qp.Ai;
        const Index row = eq ? id : id - me;
        lam_hat_u(u) = eq ? lambda_e(row) : lambda_i(row);
        for (SpMatRM::InnerIterator it(A, row); it; ++it) {
            const Index a = comp.col_pos[static_cast<std::size_t>(it.col())];
            if (it.value() != 0.0 && a >= 0) {
                comp.b(a, u) += it.value();
                ++comp.col_row_degree[static_cast<std::size_t>(a)];
                comp.col_row_abs_sum(a) += std::abs(it.value());
            }
        }
    }

    // THE ROW SNAP's data (header: THE ROW SNAP).
    SnapData sd;
    sd.row_entries.resize(static_cast<std::size_t>(comp.nu()));
    std::vector<char> snap_col(static_cast<std::size_t>(n), 0);
    for (Index u = 0; u < comp.nu(); ++u) {
        const Index id = comp.rows[static_cast<std::size_t>(u)];
        const bool eq = id < me;
        const SpMatRM &A = eq ? qp.Ae : qp.Ai;
        for (SpMatRM::InnerIterator it(A, eq ? id : id - me); it; ++it) {
            if (it.value() != 0.0) {
                sd.row_entries[static_cast<std::size_t>(u)].push_back(
                    {it.col(), std::abs(it.value())});
                snap_col[static_cast<std::size_t>(it.col())] = 1;
            }
        }
    }
    sd.t_out = Vec::Zero(n);
    for (Index k = 0; k < n; ++k) {
        if (!snap_col[static_cast<std::size_t>(k)]) {
            continue;
        }
        sd.cols.push_back(k);
        double tk = std::max(std::abs(qp.g(k)), std::abs(f.hx_(k)));
        if (qp.me() > 0) {
            for (SpMatCM::InnerIterator it(f.ae_cm_, k); it; ++it) {
                if (!eq_in[static_cast<std::size_t>(it.row())]) {
                    tk = std::max(tk, std::abs(it.value()) * std::abs(lambda_e(it.row())));
                }
            }
        }
        if (qp.mi() > 0) {
            for (SpMatCM::InnerIterator it(f.ai_cm_, k); it; ++it) {
                if (!in_in[static_cast<std::size_t>(it.row())]) {
                    tk = std::max(tk, std::abs(it.value()) * std::abs(lambda_i(it.row())));
                }
            }
        }
        sd.t_out(k) = tk;
    }
    Vec snap_scratch = Vec::Zero(n);

    // THE CANDIDATES, in fixed order; stop at the first exact one.
    std::vector<Candidate> cands;
    bool found_exact = false;
    const auto add_candidate = [&](int id, const Vec &lam_u, Index snapped) {
        Candidate c;
        c.id = id;
        c.lam_u = lam_u;
        c.snapped = snapped;
        Vec le, li;
        expand(comp, me, lambda_e, lambda_i, lam_u, le, li);
        c.ev = evaluate(f, comp, le, li, lam_u);
        if (!c.ev.finite) {
            throw std::overflow_error("stationarity_witness_reading: non-finite candidate");
        }
        found_exact = found_exact || c.ev.rho <= 1.0;
        cands.push_back(std::move(c));
    };
    // A least-squares iterate is READ THROUGH the snap: the candidate is snap(iterate).
    const auto add_snapped = [&](int id, const Vec &iterate) {
        Vec lam = iterate;
        const Index k = snap_rows(sd, lam, snap_scratch);
        add_candidate(id, lam, k);
    };
    // Every non-finite quantity below is a numerical skip, never a pass.
    const auto skip = [&]() {
        out.tier = WitnessTier::kNumericalSkip;
        finish_s4();
    };
    try {
        add_candidate(kCandidateLambdaHat, lam_hat_u, 0);
        if (!found_exact && comp.nu() > 0) {
            // snap(lambda^) is a candidate only when it differs from lambda^.
            Vec lam = lam_hat_u;
            const Index k = snap_rows(sd, lam, snap_scratch);
            if (k > 0) {
                add_candidate(kCandidateSnapHat, lam, k);
            }
        }
        if (!found_exact && comp.nu() > 0) {
            add_candidate(kCandidateNull, Vec::Zero(comp.nu()), 0);
            // Stage 1: weights 1/m_i(lambda^).
            const CandidateEval &hat_ev = cands.front().ev;
            Vec w1(comp.nc());
            for (Index a = 0; a < comp.nc(); ++a) {
                w1(a) = hat_ev.m(a) > 0.0 ? 1.0 / hat_ev.m(a) : 0.0;
            }
            std::vector<Vec> its1, its2;
            if (!found_exact &&
                !run_stage(comp, fill_zero_weights(w1, comp.b), lam_hat_u, hat_ev.r, out, its1)) {
                skip();
                return;
            }
            std::size_t best1 = 0;
            for (std::size_t k = 0; k < its1.size() && !found_exact; ++k) {
                add_snapped(kCandidateStage1 + static_cast<int>(k), its1[k]);
            }
            if (!found_exact) {
                // Stage 2 starts from the best stage-1 iterate: smallest rho, earliest on a tie.
                std::size_t first1 = cands.size() - its1.size();
                for (std::size_t k = 1; k < its1.size(); ++k) {
                    if (cands[first1 + k].ev.rho < cands[first1 + best1].ev.rho) {
                        best1 = k;
                    }
                }
                const Candidate &seed = cands[first1 + best1];
                // tol_i = tau t_i + c_i u m_i at the stage-1 point: column i's pass threshold.
                Vec w2(comp.nc());
                for (Index a = 0; a < comp.nc(); ++a) {
                    const Index i = comp.cols[static_cast<std::size_t>(a)];
                    const double tol =
                        f.tau_ * seed.ev.t(a) + f.c_(i) * kUnitRoundoff * seed.ev.m(a);
                    w2(a) = tol > 0.0 ? 1.0 / tol : 0.0;
                }
                if (!run_stage(comp, fill_zero_weights(w2, comp.b), seed.lam_u, seed.ev.r, out,
                               its2)) {
                    skip();
                    return;
                }
                for (std::size_t k = 0; k < its2.size() && !found_exact; ++k) {
                    add_snapped(kCandidateStage2 + static_cast<int>(k), its2[k]);
                }
            }
        }
    } catch (const std::overflow_error &) {
        skip();
        return;
    }

    // SELECTION: key = (rank, rho, candidate order).
    const Candidate *best = &cands.front();
    for (const Candidate &c : cands) {
        if (c.rank() < best->rank() || (c.rank() == best->rank() && c.ev.rho < best->ev.rho)) {
            best = &c;
        }
    }
    if (found_exact) {
        best = &cands.back();
    }
    out.winning_candidate = best->id;
    out.snapped_rows = best->snapped;
    out.rho = best->ev.rho;
    Vec le_star, li_star;
    expand(comp, me, lambda_e, lambda_i, best->lam_u, le_star, li_star);
    out.lambda_e = le_star;
    out.lambda_i = li_star;

    if (best->rank() == 0) {
        out.tier = WitnessTier::kExact;
    } else if (best->rank() == 1) {
        out.tier = WitnessTier::kFloor;
    } else {
        // Component-only: SOME candidate has rho_comp <= 1; kappa_req is the minimum over the
        // candidates (settler C601 A8), so the tier does not depend on which fails least.
        bool any_comp = false;
        double kappa = kInf;
        for (const Candidate &c : cands) {
            any_comp = any_comp || c.ev.rho_comp <= 1.0;
            kappa = std::min(kappa, c.ev.kappa_req);
        }
        if (any_comp) {
            out.tier = WitnessTier::kComponentOnly;
            out.bucket = kappa <= 1e4 ? 0 : (kappa <= 1e8 ? 1 : (kappa <= 1e16 ? 2 : 3));
        } else {
            // Rowless is per failing column of the best candidate (A12): a column that fails and
            // touches no row of U cannot be helped by any multiplier.
            bool rowless = false;
            for (Index a = 0; a < comp.nc(); ++a) {
                if (best->ev.rho_col(a) > 1.0 &&
                    comp.col_row_degree[static_cast<std::size_t>(a)] == 0) {
                    rowless = true;
                }
            }
            out.tier = rowless ? WitnessTier::kRowless : WitnessTier::kRefusal;
        }
        finish_s4();
        return;
    }

    // THE WITNESS READINGS on (x, lambda*, z*), pass tiers only.
    Vec z_star = z;
    std::vector<char> touched(static_cast<std::size_t>(n), 0);
    for (Index u = 0; u < comp.nu(); ++u) {
        const Index id = comp.rows[static_cast<std::size_t>(u)];
        const bool eq = id < me;
        const SpMatRM &A = eq ? qp.Ae : qp.Ai;
        for (SpMatRM::InnerIterator it(A, eq ? id : id - me); it; ++it) {
            if (it.value() != 0.0 && !f.is_free_[static_cast<std::size_t>(it.col())]) {
                touched[static_cast<std::size_t>(it.col())] = 1;
            }
        }
    }
    // z* on a touched pinned column is r(lambda*) from scratch (A1), never z^ + B dlambda.
    for (Index k = 0; k < n; ++k) {
        if (touched[static_cast<std::size_t>(k)]) {
            z_star(k) = read_column(f, k, le_star, li_star).r;
        }
    }
    if (!z_star.allFinite()) {
        skip();
        return;
    }
    out.z = z_star;
    // (a) The gate's own sign function on (lambda*_i, z*), with the scale at lambda*.
    double scale_star = 1.0;
    (void)free_block_stationarity(qp, x, ws, le_star, li_star, scale_star);
    out.sign_refusal =
        !dual_signs_hold(worst_wrong_sign(qp, ws, li_star, z_star, nullptr), scale_star, opts);
    // (b) The bound sign flip, per touched pinned column and beyond rounding, the z^ side at t^
    //     and the z* side at t*, each side's z read without the share nu_k of its rounding-zero
    //     rows (header: THE BOUND SIGN FLIP).
    const Vec nu_hat = flip_noise(sd, lam_hat_u, n, snap_scratch);
    const Vec nu_star = flip_noise(sd, best->lam_u, n, snap_scratch);
    for (Index k = 0; k < n; ++k) {
        if (!touched[static_cast<std::size_t>(k)]) {
            continue;
        }
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(k)];
        if (st != BoundState::kAtLower && st != BoundState::kAtUpper) {
            continue;
        }
        const double sgn = st == BoundState::kAtLower ? -1.0 : 1.0;
        const ColumnVals hv = read_column(f, k, lambda_e, lambda_i);
        const ColumnVals sv = read_column(f, k, le_star, li_star);
        const double wrong_hat = sgn * z(k) - f.c_(k) * kUnitRoundoff * hv.m - nu_hat(k);
        const double wrong_star = sgn * z_star(k) - f.c_(k) * kUnitRoundoff * sv.m - nu_star(k);
        const bool hat_wrong = wrong_hat > opts.optimality_tol * hv.t;
        const bool star_wrong = wrong_star > opts.optimality_tol * sv.t;
        if (star_wrong && !hat_wrong) {
            out.bound_sign_flip = true;
        }
    }
    // (c) The data half on (x, lambda*, z*).
    out.data_half_refusal =
        !certificate_data_half_holds(certificate_reading(qp, ws, x, le_star, li_star, z_star),
                                     opts.feasibility_tol, opts.optimality_tol);
    // Rounding-excused and magnitude-dependent: which columns of C hold only through the allowance.
    const bool floor_tier = out.tier == WitnessTier::kFloor;
    const CandidateEval &hat_ev = cands.front().ev;
    for (Index a = 0; a < comp.nc(); ++a) {
        const Index i = comp.cols[static_cast<std::size_t>(a)];
        const double absr = std::abs(best->ev.r(a));
        if (absr > f.tau_ * best->ev.t(a)) {
            out.rounding_excused = true;
        }
        const double m_min = std::min(best->ev.m(a), hat_ev.m(a));
        double allowance = f.c_(i) * kUnitRoundoff * m_min;
        if (floor_tier) {
            allowance +=
                kWitnessFloorFactor * kUnitRoundoff * std::min(best->ev.m_a(a), hat_ev.m_a(a));
        }
        if (absr - allowance > f.tau_ * best->ev.t(a)) {
            out.magnitude_dependent = true;
        }
    }
    out.clean = !(out.sign_refusal || out.bound_sign_flip || out.data_half_refusal);
    finish_s4();
}

} // namespace

StationarityWitnessReading stationarity_witness_reading(const QpProblem &qp, const WorkingSet &ws,
                                                        const Vec &x, const Vec &lambda_e,
                                                        const Vec &lambda_i, const Vec &z,
                                                        const QpOptions &opts) {
    StationarityWitnessReading out;
    // ONE try block around the whole reading (settler C601 A10): a throw anywhere is exactly one
    // skip, a shape or logic bug is counted apart so it cannot hide as skips.
    try {
        read_body(qp, ws, x, lambda_e, lambda_i, z, opts, out);
    } catch (const std::invalid_argument &) {
        StationarityWitnessReading err;
        err.tier = WitnessTier::kContractError;
        err.factorizations = out.factorizations;
        err.factorization_work = out.factorization_work;
        return err;
    } catch (const std::logic_error &) {
        StationarityWitnessReading err;
        err.tier = WitnessTier::kContractError;
        err.factorizations = out.factorizations;
        err.factorization_work = out.factorization_work;
        return err;
    } catch (const hven::BackendError &) {
        // A failed factorization or solve of the backend: one numerical skip.
        out.tier = WitnessTier::kNumericalSkip;
        out.bucket = -1;
        out.sign_refusal = out.bound_sign_flip = out.data_half_refusal = false;
        out.rounding_excused = out.magnitude_dependent = out.clean = false;
        out.scale_relative_witnessed = false;
    } catch (const std::exception &) {
        // Anything else (std::bad_alloc, ...) is not a numerical outcome of the data: counted as a
        // contract error so it cannot hide among the skips.
        StationarityWitnessReading err;
        err.tier = WitnessTier::kContractError;
        err.factorizations = out.factorizations;
        err.factorization_work = out.factorization_work;
        return err;
    }
    // THE EXIT DATA-HALF READING (AMENDMENT-QPCS-M8 section 3): the certificate's data half read on
    // the EXPORTED point and multipliers, on every reading that did not end in a contract error,
    // whatever its tier. Non-enforcing; a non-finite exported vector refuses (finite == false).
    try {
        out.exit_data_half_refusal =
            !certificate_data_half_holds(certificate_reading(qp, ws, x, lambda_e, lambda_i, z),
                                         opts.feasibility_tol, opts.optimality_tol);
    } catch (const std::exception &) {
        StationarityWitnessReading err;
        err.tier = WitnessTier::kContractError;
        err.factorizations = out.factorizations;
        err.factorization_work = out.factorization_work;
        return err;
    }
    return out;
}

void fold_witness_reading(ExperimentalCounters &s, const StationarityWitnessReading &r) {
    exp_slot(s, kExpSlotQpWitnessFactorizations) += r.factorizations;
    exp_slot(s, kExpSlotQpWitnessFactorizationWork) += r.factorization_work;
    switch (r.tier) {
    case WitnessTier::kColumnLocal:
        ++exp_slot(s, kExpSlotQpWitnessColumnLocalPasses);
        break;
    case WitnessTier::kExact:
        ++exp_slot(s, kExpSlotQpWitnessExactPasses);
        break;
    case WitnessTier::kFloor:
        ++exp_slot(s, kExpSlotQpWitnessFloorPasses);
        break;
    case WitnessTier::kComponentOnly:
        switch (r.bucket) {
        case 0:
            ++exp_slot(s, kExpSlotQpWitnessComponentOnlyK4);
            break;
        case 1:
            ++exp_slot(s, kExpSlotQpWitnessComponentOnlyK8);
            break;
        case 2:
            ++exp_slot(s, kExpSlotQpWitnessComponentOnlyK16);
            break;
        default:
            ++exp_slot(s, kExpSlotQpWitnessComponentOnlyKinf);
            break;
        }
        break;
    case WitnessTier::kRowless:
        ++exp_slot(s, kExpSlotQpWitnessRowlessRefusals);
        break;
    case WitnessTier::kRefusal:
        ++exp_slot(s, kExpSlotQpWitnessRefusals);
        break;
    case WitnessTier::kSizeSkip:
        ++exp_slot(s, kExpSlotQpWitnessSizeSkips);
        break;
    case WitnessTier::kNumericalSkip:
        ++exp_slot(s, kExpSlotQpWitnessNumericalSkips);
        break;
    case WitnessTier::kContractError:
        ++exp_slot(s, kExpSlotQpWitnessContractErrors);
        return; // no other reading survives a contract error
    }
    exp_slot(s, kExpSlotQpWitnessSignRefusals) += r.sign_refusal ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessBoundSignFlips) += r.bound_sign_flip ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessDataHalfRefusals) += r.data_half_refusal ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessRoundingExcusedPasses) += r.rounding_excused ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessMagnitudeDependentPasses) += r.magnitude_dependent ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessCleanPasses) += r.clean ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessScaleFloorBinds) += r.scale_floor_binds ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessScaleRelativeStationarityRefusals) +=
        r.scale_relative_stationarity_refusal ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessScaleRelativeSignRefusals) +=
        r.scale_relative_sign_refusal ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessScaleRelativeWitnessed) += r.scale_relative_witnessed ? 1 : 0;
    exp_slot(s, kExpSlotQpWitnessExitDataHalfRefusals) += r.exit_data_half_refusal ? 1 : 0;
}

} // namespace hven::detail
