// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// second_order_certificate.cpp -- the restoration certificate's second-order check
// (detail/sqp/globalization/second_order_certificate.h; the derivation is
// docs/notes/2026-12-ainf-second-order-certificate.md).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/core/inf_norm.h>
#include <hven/detail/linear/dense_spectral.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/linear/symmetric_factor.h>

#ifdef HVEN_TESTING
#include <hven/detail/sqp/globalization/second_order_certificate_testing.h>
#endif

namespace hven::detail {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kEpsD = std::numeric_limits<double>::epsilon();

/// The projector's feasibility: the least-norm step w = v - p has arrived when ||A p||_inf <=
/// this * max(1, ||v||_inf).
constexpr double kProjectionTol = 1e-10;
/// A candidate direction's strong rows: ||S d||_inf <= this (unit rows, unit d).
constexpr double kStrongResidualTol = 1e-8;
/// A factorization without perturbation evidence is accepted when a test solve's residual is
/// at most this relative to ||K|| ||x|| + ||b||.
constexpr double kResidualVerifyTol = 1e-8;
/// The (2,2) block -delta I of [I A'; A -delta I], the preconditioner of least_norm: above the
/// backends' pivot perturbation, so that the factorization is clean for rows A of any rank; and
/// the solves least_norm may take.
constexpr double kRowsDelta = 1e-8;
constexpr int kRowsMaxSolves = 50;
/// The search ends where the second projection of a new Lanczos vector of length 1 leaves at most
/// this: more than half of it lay outside the space.
constexpr double kLanczosKeptMin = 0.5;
/// The probes' realised-to-predicted decrease window, and the escape search's Armijo fraction.
constexpr double kProbeRatioLow = 0.5;
constexpr double kProbeRatioHigh = 2.0;
constexpr double kEscapeArmijo = 1e-4;
constexpr int kEscapeDoublings = 40;
constexpr double kEscapeCapRel = 1e2;
/// The arc: a least-squares remainder, or a row on the wrong side of its price, at most this
/// fraction of the largest curvature is none; the step lengths tried, each half the one before.
constexpr double kArcRemainderRel = 1e-9;
constexpr int kArcHalvings = 60;

// Internal unwinding: a limit, a failed evaluation, a failed decomposition.
struct LimitHit {
    SecondOrderLimit which;
};
struct EvalFailed {};
struct NumericalFailure {};
struct CurvatureBound {};

/// A unit row (column, value) in the engine's column metric.
using SparseRow = std::vector<std::pair<Index, double>>;

double row_dot(const SparseRow &r, const Vec &d) {
    double s = 0.0;
    for (const auto &[c, v] : r) {
        s += v * d(c);
    }
    return s;
}

SparseRow unit_row(const SpMatRM &J, Index r, double sign) {
    SparseRow out;
    double nn = 0.0;
    for (SpMatRM::InnerIterator it(J, r); it; ++it) {
        if (it.value() != 0.0) {
            out.emplace_back(it.col(), sign * it.value());
            nn += it.value() * it.value();
        }
    }
    const double nrm = std::sqrt(nn);
    if (!(nrm > 0.0) || !std::isfinite(nrm)) {
        return {};
    }
    for (auto &e : out) {
        e.second /= nrm;
    }
    return out;
}

Mat dense_rows(const std::vector<SparseRow> &rows, Index n) {
    Mat A = Mat::Zero(static_cast<Index>(rows.size()), n);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (const auto &[c, v] : rows[r]) {
            A(static_cast<Index>(r), c) = v;
        }
    }
    return A;
}

/// d' S d for the symmetric S whose stored triangle is @p U (a model Hessian: every stored entry
/// (r, c) stands for itself and its mirror), and the same sum with every term absolute.
double quad_sym(const SpMatRM &U, const Vec &d, double &abs_sum) {
    double q = 0.0;
    abs_sum = 0.0;
    for (Index r = 0; r < U.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(U, r); it; ++it) {
            const double w = (it.col() == r ? 1.0 : 2.0) * it.value() * d(r) * d(it.col());
            q += w;
            abs_sum += std::abs(w);
        }
    }
    return q;
}

/// [D + shift I, A'; A, -delta I], upper triangle; D = h_scale * the upper triangle of @p Hu (or
/// 0).
SpMatRM kkt_upper(const SpMatRM *Hu, double h_scale, double shift,
                  const std::vector<SparseRow> &rows, Index n, double delta = 0.0) {
    const Index m = static_cast<Index>(rows.size());
    std::vector<Eigen::Triplet<double, Index>> t;
    for (Index i = 0; i < n; ++i) {
        t.emplace_back(i, i, shift);
    }
    if (Hu != nullptr) {
        for (Index r = 0; r < Hu->outerSize(); ++r) {
            for (SpMatRM::InnerIterator it(*Hu, r); it; ++it) {
                const Index c = it.col();
                t.emplace_back(std::min(r, c), std::max(r, c), it.value() * h_scale);
            }
        }
    }
    for (Index r = 0; r < m; ++r) {
        for (const auto &[c, v] : rows[static_cast<std::size_t>(r)]) {
            t.emplace_back(c, n + r, v);
        }
        t.emplace_back(n + r, n + r, -delta); // structural diagonal (0 for the projector)
    }
    SpMatRM K(n + m, n + m);
    K.setFromTriplets(t.begin(), t.end());
    K.makeCompressed();
    return K;
}

enum class RowKind : unsigned char { kViolated, kKink, kInactive };

/// One model row's classification at x.
struct RowInfo {
    RowKind kind = RowKind::kInactive;
    double sigma = 0.0; ///< violated: sign(c)
    double norm = 0.0;  ///< ||J_k||_2 (engine metric)
};

/// A row on its kink, or a bound that x stands on, in the search for the arc's second-order part:
/// its change a.w, its curvature q along d (0 for a bound), and its price y in [lo, hi], which is
/// at an end when it is within the margin of that end.
struct ArcRow {
    SparseRow a;
    double q = 0.0, y = 0.0;
    double lo = 0.0, hi = 0.0, margin = 0.0;
    Index bound = -1; ///< the variable of a bound; -1 for a row
    bool inside() const { return lo + margin < y && y < hi - margin; }
};

/// The composite reading along one direction (header note; design note section 3).
struct Composite {
    double h2 = 0.0;   ///< h''(x; d) from the difference
    double thr = 0.0;  ///< the decision threshold: rel * sum |q_k| + the difference error
    double eps1 = 0.0; ///< |h'(x; d)| plus its rounding bound
    double e0 = 0.0;   ///< evaluation noise of h plus the kink-offset bound
};

class Checker {
  public:
    Checker(const SecondOrderCheckInput &in, SecondOrderCheckResult &res)
        : in_(in), model_(*in.model), x_(in.x), n_(model_.n()), me_(model_.me()), mi_(model_.mi()),
          lo_(model_.lower()), up_(model_.upper()), res_(res) {}

    void run();

  private:
    // ---- limits, counted calls ------------------------------------------------------------
    void poll() const {
        if (in_.poll) {
            const SecondOrderLimit l = in_.poll();
            if (l != SecondOrderLimit::kNone) {
                throw LimitHit{l};
            }
        }
    }
    void before_factorization() {
        if (in_.factorizations_left && res_.factorizations >= *in_.factorizations_left) {
            throw LimitHit{SecondOrderLimit::kWork};
        }
        poll();
        ++res_.factorizations;
    }
    /// Every call of the model goes through here. An EvaluationError is the model's word for "not
    /// here" (EvalFailed); any other exception is the caller's and leaves the check unchanged,
    /// past run()'s net for the check's own arithmetic.
    template <class Call> void call_model(Call &&call) {
        try {
            call();
        } catch (const EvaluationError &) {
            throw EvalFailed{};
        } catch (...) {
            foreign_exception_ = true;
            throw;
        }
    }
    void jac_at(const Vec &xp, SpMatRM &Je, SpMatRM &Ji) {
        poll();
        ++res_.jacobian_evals;
        if (!image_is_finite(xp, in_.column_units, ColumnMap::kTimes)) {
            throw EvalFailed{}; // as in h_at: the model is not asked
        }
        call_model([&] {
            Je.resize(me_, n_);
            Ji.resize(mi_, n_);
            if (me_ > 0) {
                model_.eval_jac_e_in_place(xp, Je);
            }
            if (mi_ > 0) {
                model_.eval_jac_i_in_place(xp, Ji);
            }
        });
        for (Index k = 0; k < Je.nonZeros(); ++k) {
            if (!std::isfinite(Je.valuePtr()[k])) {
                throw EvalFailed{};
            }
        }
        for (Index k = 0; k < Ji.nonZeros(); ++k) {
            if (!std::isfinite(Ji.valuePtr()[k])) {
                throw EvalFailed{};
            }
        }
    }
    // Every point the checker evaluates lies inside the variable bounds exactly (as every point
    // the SQP driver evaluates does): each probe point x + t d is formed with t inside the box's
    // room, but the sum can round past a bound, so it is clamped onto the box, which moves no
    // coordinate of a point already inside it.
    Vec on_box(const Vec &y) const { return y.cwiseMax(lo_).cwiseMin(up_); }
    double h_at(const Vec &xp) {
        Vec ce, ci;
        return h_at(xp, ce, ci);
    }
    /// h and its rows at a point that x may be moved to; kInf where there is no value, and then x
    /// is not moved there. Every such point is valued here. One that is not finite in the caller's
    /// variables has no value, and the model is not asked: it can be finite there.
    double h_at(const Vec &xp, Vec &ce, Vec &ci) {
        poll();
        ++res_.value_evals;
        double h = kInf;
        if (image_is_finite(xp, in_.column_units, ColumnMap::kTimes)) {
            call_model([&] { h = restoration_violation_l1(model_, xp, ce, ci); });
        }
        value_missing_ = value_missing_ || h == kInf;
        return h;
    }
    Vec jt_m(const SpMatRM &Je, const SpMatRM &Ji) const {
        Vec g = Vec::Zero(n_);
        if (me_ > 0) {
            g += Je.transpose() * m_e_;
        }
        if (mi_ > 0) {
            g += Ji.transpose() * m_i_;
        }
        return g;
    }

    // ---- exact decision curvatures --------------------------------------------------------
    SpMatRM hessian_with(const Vec &le, const Vec &li);
    void ensure_curvatures(const Vec &d);

    // ---- the pieces -----------------------------------------------------------------------
    bool read_point();
    void classify();
    double box_room(const Vec &d) const;
    bool clean_direction(Vec &d) const;
    Composite composite(const Vec &d, double t_box);
    bool confirm_and_escape(const Vec &d, const Composite &cr, double t_box);
    bool factor_rows(linear::SymmetricFactor &f, const std::vector<SparseRow> &rows);
    bool least_norm(linear::SymmetricFactor &f, const std::vector<SparseRow> &rows, const Vec &r,
                    double tol, Vec &w);
    bool try_candidate(Vec d, double generator);
    bool follow_arcs();
    std::optional<Vec> arc_displacement(const Vec &d);
    bool least_displacement(const std::vector<ArcRow> &rows, const std::vector<std::size_t> &held,
                            Vec &w, Vec &rest);
    bool read_every_row();
    bool confirm_arc(const Vec &d, const Vec &w);
    std::optional<Index> factor_clean(linear::SymmetricFactor &f, const SpMatRM &K,
                                      std::optional<Index> expected_negative);
    void run_dense();
    void run_large();
    int eigen(const Mat &A, Vec &w, Mat &V);
    int svd(const Mat &A, Vec &s, Mat &V);

    void limited(SecondOrderLimitedReason r) {
        res_.outcome = SecondOrderOutcome::kLimited;
        res_.limited_reason = r;
    }

    const SecondOrderCheckInput &in_;
    const NlpModel &model_;
    const Vec &x_;
    const Index n_, me_, mi_;
    const Vec &lo_, &up_;
    SecondOrderCheckResult &res_;
    bool foreign_exception_ = false; ///< The model threw something else than EvaluationError.
    bool value_missing_ = false;     ///< The rows had no finite value at a point the check asked.

    Vec ce_, ci_;
    SpMatRM Je_, Ji_;
    std::vector<RowInfo> rows_e_, rows_i_;
    Vec m_e_, m_i_;
    std::vector<SparseRow> strong_, weak_; ///< weak: oriented, w.d <= 0 allowed
    std::vector<char> strong_bound_;       ///< coordinate held at d_i = 0
    std::vector<signed char> weak_bound_;  ///< +1: d_i >= 0 allowed only; -1: d_i <= 0
    std::vector<Index> weak_bound_row_;    ///< weak_ index of a weak bound row, or -1
    Vec bound_slope_, bound_floor_; ///< J'm and the least slope that prices a bound, per variable
    bool stationary_ = true;        ///< The multiplier is, to stationarity_tol: a pass's premise.
    bool inconsistent_ = false;     ///< The multiplier is not stationary, to the gross limit.
    double xinf_ = 0.0;
    int candidates_left_ = kSecondOrderMaxCandidates;
    std::vector<Vec> unconfirmed_; ///< exact mode: the clean candidates that refuted nothing
    // Exact mode: sum_viol sigma_k grad^2 c_k (one evaluation) and each kink row's own grad^2 c_k
    // (one evaluation each, unit multiplier), at x, objective weight 0, exact zeros pruned;
    // evaluated on first need and kept for every later candidate of the check.
    std::optional<SpMatRM> h_viol_;
    std::vector<std::optional<SpMatRM>> h_row_e_, h_row_i_;
    Index curvature_evals_ = 0;
};

/// One model Hessian at x with objective weight 0 and the given row multipliers: polled, counted
/// when attempted, finite or EvalFailed; exact zeros dropped (they contribute nothing to d'H d).
SpMatRM Checker::hessian_with(const Vec &le, const Vec &li) {
    poll();
    ++res_.hessian_evals;
    ++curvature_evals_;
    SpMatRM H;
    call_model([&] { model_.eval_hess_in_place(x_, 0.0, le, li, H); });
    if (H.rows() != n_ || H.cols() != n_) {
        throw EvalFailed{};
    }
    for (Index k = 0; k < H.nonZeros(); ++k) {
        if (!std::isfinite(H.valuePtr()[k])) {
            throw EvalFailed{};
        }
    }
    H.prune([](auto, auto, double v) { return v != 0.0; });
    return H;
}

/// The Hessians the exact composite reading along @p d needs and the check does not hold yet:
/// the violated rows' sum (if any row is violated) and every kink row that enters h''(x; d) --
/// all kink equalities, and the kink inequalities on their face or left on the violating side
/// (one left strictly feasible contributes 0). CurvatureBound when evaluating them would take
/// the check past kSecondOrderMaxCurvatureEvals.
void Checker::ensure_curvatures(const Vec &d) {
    if (h_row_e_.empty() && me_ > 0) {
        h_row_e_.resize(static_cast<std::size_t>(me_));
    }
    if (h_row_i_.empty() && mi_ > 0) {
        h_row_i_.resize(static_cast<std::size_t>(mi_));
    }
    bool any_violated = false;
    std::vector<Index> need_e, need_i;
    for (Index k = 0; k < me_; ++k) {
        const RowInfo &ri = rows_e_[static_cast<std::size_t>(k)];
        any_violated = any_violated || ri.kind == RowKind::kViolated;
        if (ri.kind == RowKind::kKink && !h_row_e_[static_cast<std::size_t>(k)]) {
            need_e.push_back(k);
        }
    }
    for (Index j = 0; j < mi_; ++j) {
        const RowInfo &ri = rows_i_[static_cast<std::size_t>(j)];
        any_violated = any_violated || ri.kind == RowKind::kViolated;
        if (ri.kind != RowKind::kKink || h_row_i_[static_cast<std::size_t>(j)]) {
            continue;
        }
        double s = 0.0;
        for (SpMatRM::InnerIterator it(Ji_, j); it; ++it) {
            s += it.value() * d(it.col());
        }
        if (std::abs(s) <= kSecondOrderConeTol * ri.norm || s > 0.0) {
            need_i.push_back(j);
        }
    }
    const Index count = (any_violated && !h_viol_ ? 1 : 0) + static_cast<Index>(need_e.size()) +
                        static_cast<Index>(need_i.size());
    if (curvature_evals_ + count > kSecondOrderMaxCurvatureEvals) {
        throw CurvatureBound{};
    }
    if (any_violated && !h_viol_) {
        Vec le = Vec::Zero(me_), li = Vec::Zero(mi_);
        for (Index k = 0; k < me_; ++k) {
            const RowInfo &ri = rows_e_[static_cast<std::size_t>(k)];
            if (ri.kind == RowKind::kViolated) {
                le(k) = ri.sigma;
            }
        }
        for (Index j = 0; j < mi_; ++j) {
            const RowInfo &ri = rows_i_[static_cast<std::size_t>(j)];
            if (ri.kind == RowKind::kViolated) {
                li(j) = ri.sigma;
            }
        }
        h_viol_ = hessian_with(le, li);
    }
    for (const Index k : need_e) {
        Vec le = Vec::Zero(me_), li = Vec::Zero(mi_);
        le(k) = 1.0;
        h_row_e_[static_cast<std::size_t>(k)] = hessian_with(le, li);
    }
    for (const Index j : need_i) {
        Vec le = Vec::Zero(me_), li = Vec::Zero(mi_);
        li(j) = 1.0;
        h_row_i_[static_cast<std::size_t>(j)] = hessian_with(le, li);
    }
}

bool Checker::read_point() {
    if (in_.at_x != nullptr) {
        const NlpEval &e = *in_.at_x;
        if (e.ce.size() != me_ || e.ci.size() != mi_ || e.Je.rows() != me_ || e.Ji.rows() != mi_ ||
            (me_ > 0 && e.Je.cols() != n_) || (mi_ > 0 && e.Ji.cols() != n_)) {
            throw std::invalid_argument(
                fmt::format("check_restoration_second_order: at_x has ce {} / ci {} / Je {}x{} / "
                            "Ji {}x{}, the model {} x {} + {}",
                            e.ce.size(), e.ci.size(), e.Je.rows(), e.Je.cols(), e.Ji.rows(),
                            e.Ji.cols(), n_, me_, mi_));
        }
        ce_ = e.ce;
        ci_ = e.ci;
        Je_ = me_ > 0 ? e.Je : SpMatRM(0, n_);
        Ji_ = mi_ > 0 ? e.Ji : SpMatRM(0, n_);
    } else {
        poll();
        ++res_.full_evals; // counted whether or not it throws
        call_model([&] {
            ce_ = Vec(0);
            ci_ = Vec(0);
            Je_.resize(me_, n_);
            Ji_.resize(mi_, n_);
            if (me_ > 0) {
                model_.eval_ce_in_place(x_, ce_);
                model_.eval_jac_e_in_place(x_, Je_);
            }
            if (mi_ > 0) {
                model_.eval_ci_in_place(x_, ci_);
                model_.eval_jac_i_in_place(x_, Ji_);
            }
        });
    }
    if (!ce_.allFinite() || !ci_.allFinite()) {
        return false;
    }
    for (Index k = 0; k < Je_.nonZeros(); ++k) {
        if (!std::isfinite(Je_.valuePtr()[k])) {
            return false;
        }
    }
    for (Index k = 0; k < Ji_.nonZeros(); ++k) {
        if (!std::isfinite(Ji_.valuePtr()[k])) {
            return false;
        }
    }
    res_.h0 = ce_.lpNorm<1>() + ci_.cwiseMax(0.0).sum();
    xinf_ = x_.size() > 0 ? x_.lpNorm<Eigen::Infinity>() : 0.0;
    return std::isfinite(res_.h0);
}

// CLASSIFY (design note section 2): rows -> violated / kink / inactive with the multiplier m,
// the strong rows (two-sided: a.d = 0) and the weak rows (one-sided, oriented w.d <= 0); bounds
// priced by g = J'm against a stationarity floor. A price within the margin of its interval's
// end is read at the end (the larger cone).
void Checker::classify() {
    const double tol = in_.feas_tol;
    const double end = 1.0 - kSecondOrderPriceMargin;
    m_e_ = Vec::Zero(me_);
    m_i_ = Vec::Zero(mi_);
    rows_e_.assign(static_cast<std::size_t>(me_), RowInfo{});
    rows_i_.assign(static_cast<std::size_t>(mi_), RowInfo{});
    for (Index k = 0; k < me_; ++k) {
        RowInfo &ri = rows_e_[static_cast<std::size_t>(k)];
        ri.norm = Je_.row(k).norm();
        if (std::abs(ce_(k)) > tol) {
            ri.kind = RowKind::kViolated;
            ri.sigma = ce_(k) > 0.0 ? 1.0 : -1.0;
            m_e_(k) = ri.sigma;
            continue;
        }
        ri.kind = RowKind::kKink;
        const double lam = std::clamp(in_.lambda_e(k), -1.0, 1.0);
        m_e_(k) = lam;
        if (std::abs(lam) >= end) {
            // lambda = +1: |a.d| - a.d = 0 iff a.d >= 0, i.e. (-a).d <= 0; -1: a.d <= 0.
            SparseRow w = unit_row(Je_, k, lam > 0.0 ? -1.0 : 1.0);
            if (!w.empty()) {
                weak_.push_back(std::move(w));
            }
        } else {
            SparseRow a = unit_row(Je_, k, 1.0);
            if (!a.empty()) {
                strong_.push_back(std::move(a));
            }
        }
    }
    for (Index j = 0; j < mi_; ++j) {
        RowInfo &ri = rows_i_[static_cast<std::size_t>(j)];
        ri.norm = Ji_.row(j).norm();
        if (ci_(j) > tol) {
            ri.kind = RowKind::kViolated;
            ri.sigma = 1.0;
            m_i_(j) = 1.0;
            continue;
        }
        if (ci_(j) < -tol) {
            ri.kind = RowKind::kInactive;
            continue;
        }
        ri.kind = RowKind::kKink;
        const double mu = std::clamp(in_.lambda_i(j), 0.0, 1.0);
        m_i_(j) = mu;
        if (mu <= kSecondOrderPriceMargin) {
            SparseRow w = unit_row(Ji_, j, 1.0); // b.d <= 0
            if (!w.empty()) {
                weak_.push_back(std::move(w));
            }
        } else if (mu >= end) {
            SparseRow w = unit_row(Ji_, j, -1.0); // b.d >= 0
            if (!w.empty()) {
                weak_.push_back(std::move(w));
            }
        } else {
            SparseRow b = unit_row(Ji_, j, 1.0);
            if (!b.empty()) {
                strong_.push_back(std::move(b));
            }
        }
    }
    // Bound prices g = J'm (stationarity: g is the bound multiplier) against the column's
    // attainable gradient sum_r |J_ri| |m_r| and the phase's stationarity tolerance.
    const Vec g = jt_m(Je_, Ji_);
    Vec zscale = Vec::Zero(n_);
    for (Index k = 0; k < me_; ++k) {
        for (SpMatRM::InnerIterator it(Je_, k); it; ++it) {
            zscale(it.col()) += std::abs(it.value()) * std::abs(m_e_(k));
        }
    }
    for (Index j = 0; j < mi_; ++j) {
        for (SpMatRM::InnerIterator it(Ji_, j); it; ++it) {
            zscale(it.col()) += std::abs(it.value()) * std::abs(m_i_(j));
        }
    }
    bound_slope_ = g;
    bound_floor_ = (kSecondOrderPriceMargin * zscale).array() + in_.stationarity_tol;
    strong_bound_.assign(static_cast<std::size_t>(n_), 0);
    weak_bound_.assign(static_cast<std::size_t>(n_), 0);
    weak_bound_row_.assign(static_cast<std::size_t>(n_), -1);
    for (Index i = 0; i < n_; ++i) {
        const auto si = static_cast<std::size_t>(i);
        const double floor = bound_floor_(i);
        const bool at_lo = x_(i) - lo_(i) <= tol;
        const bool at_up = up_(i) - x_(i) <= tol;
        // The multiplier must be stationary: no slope that the coordinate can follow downhill. The
        // tolerance is one in the caller's columns.
        const double slope = std::max(at_up ? 0.0 : -g(i), at_lo ? 0.0 : g(i));
        const double slope_tol =
            in_.stationarity_tol * (in_.column_units != nullptr ? (*in_.column_units)(i) : 1.0);
        // AN ALLOWANCE THAT IS NOT FINITE ALLOWS NOTHING, here and below.
        const double allowed = kSecondOrderMultiplierGross * zscale(i) + slope_tol;
        const bool gross = !(slope <= allowed) || !std::isfinite(allowed);
        inconsistent_ = inconsistent_ || gross;
        stationary_ = stationary_ && slope <= slope_tol;
        if (!at_lo && !at_up) {
            continue;
        }
        const bool priced = at_lo ? g(i) > floor : -g(i) > floor;
        if ((at_lo && at_up) || priced) {
            strong_bound_[si] = 1;
            strong_.push_back({{i, 1.0}});
        } else {
            weak_bound_[si] = at_lo ? 1 : -1;
            weak_bound_row_[si] = static_cast<Index>(weak_.size());
            weak_.push_back({{i, at_lo ? -1.0 : 1.0}});
        }
    }
}

/// The largest t with x + t d inside the box (d box-feasible on the active bounds).
double Checker::box_room(const Vec &d) const {
    double t = kInf;
    for (Index i = 0; i < n_; ++i) {
        if (d(i) > 0.0) {
            t = std::min(t, (up_(i) - x_(i)) / d(i));
        } else if (d(i) < 0.0) {
            t = std::min(t, (x_(i) - lo_(i)) / -d(i));
        }
    }
    return t;
}

/// Zeroes the held coordinates exactly, puts weak-bound coordinates on their allowed side when
/// they miss it by rounding, and normalizes; false when d is not a usable cone direction.
bool Checker::clean_direction(Vec &d) const {
    if (!d.allFinite()) {
        return false;
    }
    for (Index i = 0; i < n_; ++i) {
        const auto si = static_cast<std::size_t>(i);
        if (strong_bound_[si] != 0) {
            d(i) = 0.0;
        } else if (weak_bound_[si] != 0 && d(i) * weak_bound_[si] < 0.0) {
            if (std::abs(d(i)) > kSecondOrderConeTol * d.norm()) {
                return false;
            }
            d(i) = 0.0;
        }
    }
    const double nn = d.norm();
    if (!(nn > 0.0) || !std::isfinite(nn)) {
        return false;
    }
    d /= nn;
    for (const SparseRow &a : strong_) {
        if (std::abs(row_dot(a, d)) > kStrongResidualTol) {
            return false;
        }
    }
    return true;
}

// THE COMPOSITE READING (design note section 3): q_k = d' grad^2 c_k d for every row that enters
// h''(x; d), then h''(x; d) row by row. EXACT mode: the model's own second
// derivatives -- the violated rows' sigma-weighted sum from one Hessian evaluation, each kink row's
// q_k from its own (ensure_curvatures) -- so h''(x; d) < 0 on a critical d is a proof of a local
// decrease. DIFFERENCED mode: one forward difference of the Jacobian along d (x + eps d stays in
// the box, clamped onto it against rounding; a centred difference would leave it on the
// weak-bound coordinates), whose truncation
// error has no a-priori bound: a reading, never a proof.
Composite Checker::composite(const Vec &d, double t_box) {
    const bool exact = in_.exact_hessian;
    const double eps =
        std::min(std::sqrt(kEpsD) * std::max(1.0, xinf_), 0.5 * t_box); // ||d||_2 = 1
    SpMatRM Je1, Ji1;
    double q_viol = 0.0, q_viol_abs = 0.0;
    if (exact) {
        ensure_curvatures(d);
        if (h_viol_) {
            q_viol = quad_sym(*h_viol_, d, q_viol_abs);
        }
    } else {
        if (!(eps > 0.0)) {
            throw NumericalFailure{};
        }
        jac_at(on_box(x_ + eps * d), Je1, Ji1);
    }
    const double qform_err = 2.0 * static_cast<double>(n_) * kEpsD; // a quadratic form's rounding
    const Vec dabs = d.cwiseAbs();
    const Vec xabs = x_.cwiseAbs();
    Composite cr;
    double curv_abs = 0.0, err = 0.0, slope = 0.0, slope_err = 0.0, noise = 0.0, kink_off = 0.0;
    if (exact) {
        cr.h2 += q_viol;
        curv_abs += std::abs(q_viol);
        err += qform_err * q_viol_abs;
    }
    const auto row = [&](RowKind kind, double sigma, double c, double s, double s_scale, double q,
                         double q_err, double row_abs_x, double row_abs_d, bool equality) {
        if (kind == RowKind::kInactive) {
            return;
        }
        noise += std::abs(c) + row_abs_x;
        slope_err += row_abs_d;
        if (kind == RowKind::kViolated) {
            slope += sigma * s;
            if (!exact) { // exact: in q_viol above
                cr.h2 += sigma * q;
                curv_abs += std::abs(q);
                err += q_err;
            }
            return;
        }
        curv_abs += std::abs(q);
        err += q_err;
        const bool on_face = std::abs(s) <= kSecondOrderConeTol * s_scale;
        if (equality) {
            cr.h2 += on_face ? std::abs(q) : (s > 0.0 ? q : -q);
            slope += std::abs(s);
        } else {
            cr.h2 += on_face ? std::max(0.0, q) : (s > 0.0 ? q : 0.0);
            slope += std::max(0.0, s);
        }
        if (std::abs(q) > q_err || !on_face) {
            kink_off += 2.0 * std::abs(c);
        }
    };
    const auto block = [&](const SpMatRM &J0, const SpMatRM &J1, const Vec &c,
                           const std::vector<RowInfo> &info,
                           const std::vector<std::optional<SpMatRM>> &h_row, bool equality) {
        for (Index k = 0; k < J0.rows(); ++k) {
            double s0 = 0.0, a0 = 0.0, ax = 0.0;
            for (SpMatRM::InnerIterator it(J0, k); it; ++it) {
                s0 += it.value() * d(it.col());
                a0 += std::abs(it.value()) * dabs(it.col());
                ax += std::abs(it.value()) * xabs(it.col());
            }
            const RowInfo &ri = info[static_cast<std::size_t>(k)];
            double q = 0.0, q_err = 0.0;
            if (exact) {
                if (ri.kind == RowKind::kKink && h_row[static_cast<std::size_t>(k)]) {
                    double q_abs = 0.0;
                    q = quad_sym(*h_row[static_cast<std::size_t>(k)], d, q_abs);
                    q_err = qform_err * q_abs;
                }
            } else {
                double s1 = 0.0, a1 = 0.0;
                for (SpMatRM::InnerIterator it(J1, k); it; ++it) {
                    s1 += it.value() * d(it.col());
                    a1 += std::abs(it.value()) * dabs(it.col());
                }
                q = (s1 - s0) / eps;
                q_err = 2.0 * kEpsD * (a0 + a1) / eps + 2.0 * kEpsD * std::abs(q);
            }
            row(ri.kind, ri.sigma, c(k), s0, ri.norm, q, q_err, ax, a0, equality);
        }
    };
    block(Je_, Je1, ce_, rows_e_, h_row_e_, true);
    block(Ji_, Ji1, ci_, rows_i_, h_row_i_, false);
    cr.thr = kSecondOrderCompositeRel * curv_abs + err;
    cr.eps1 = std::abs(slope) + 4.0 * static_cast<double>(n_) * kEpsD * slope_err;
    cr.e0 = 8.0 * kEpsD * noise + kink_off;
    return cr;
}

// THE CONFIRMATION (design note sections 4 and 13): three probes of the true h at t = 4 t1, 2 t1,
// t1, shrinking, all inside the local radius and the box. t1 is the smallest step at which the
// prediction h''/2 t^2 dominates the stated remainder R(t) = e0 + t eps1 (evaluation noise, kink
// offsets, the first-order residual) by kSecondOrderRemainderFactor.
//  EXACT mode: the exact h'' < 0 is the proof; the probes are a guard against evaluation noise
//  only -- each must realise a decrease h0 - h(t) > R(t), one the stated noise cannot produce.
//  DIFFERENCED mode: each must realise between half and twice the predicted decrease; what that
//  verifies is a strictly lower-violation point within the local radius at three shrinking
//  scales, nothing about local minimality.
// Then the escape point: doubling from 4 t1 while h keeps an Armijo-like decrease; it is a point
// whose evaluated h is strictly below h0 (the last test), never an extrapolation.
bool Checker::confirm_and_escape(const Vec &d, const Composite &cr, double t_box) {
    const double kappa = std::abs(cr.h2);
    const double C = kSecondOrderRemainderFactor;
    double t1 =
        (C * cr.eps1 + std::sqrt(C * C * cr.eps1 * cr.eps1 + 2.0 * C * kappa * cr.e0)) / kappa;
    t1 = std::max(t1, std::sqrt(kEpsD) * std::max(1.0, xinf_));
    const double radius = std::min(kSecondOrderProbeRadiusRel * (1.0 + xinf_), t_box);
    if (!(4.0 * t1 <= radius)) {
        return false;
    }
    double h_far = kInf;
    for (const double t : {4.0 * t1, 2.0 * t1, t1}) {
        const double ht = h_at(on_box(x_ + t * d));
        if (in_.exact_hessian) {
            if (!(res_.h0 - ht > cr.e0 + t * cr.eps1)) {
                return false;
            }
        } else {
            const double ratio = (res_.h0 - ht) / (0.5 * kappa * t * t);
            if (!(ratio >= kProbeRatioLow && ratio <= kProbeRatioHigh)) {
                return false;
            }
        }
        if (t == 4.0 * t1) {
            h_far = ht;
        }
    }
    res_.probe_step = t1;
    Vec best = on_box(x_ + 4.0 * t1 * d);
    double h_best = h_far;
    const double cap = kEscapeCapRel * (1.0 + xinf_);
    double t = 4.0 * t1;
    for (int k = 0; k < kEscapeDoublings; ++k) {
        t *= 2.0;
        if (t > cap) {
            break;
        }
        const Vec y = on_box(x_ + t * d);
        const double hy = h_at(y);
        if (!(hy < h_best) || !(res_.h0 - hy >= kEscapeArmijo * 0.5 * kappa * t * t)) {
            break;
        }
        best = y;
        h_best = hy;
    }
    if (!(h_best < res_.h0)) {
        return false;
    }
    res_.x_escape = std::move(best);
    res_.h_escape = h_best;
    return true;
}

// THE STEP ONTO ROWS. The factors of [I A'; A -delta I] (unit rows A of any rank m) must be clean
// with exactly m negative pivots; then the (2,2) block of the inverse is -(A A' + delta I)^-1, a
// positive definite preconditioner for conjugate gradients on A A' s = r. False: unclean.
bool Checker::factor_rows(linear::SymmetricFactor &f, const std::vector<SparseRow> &rows) {
    return factor_clean(f, kkt_upper(nullptr, 0.0, 1.0, rows, n_, kRowsDelta),
                        static_cast<Index>(rows.size()))
        .has_value();
}

// The least-norm w with A w = r, w = A's, measured on the rows themselves. Rows that depend on
// others cost nothing: the iteration stays in the range of A. False: ||r - A w|| > tol after
// kRowsMaxSolves solves (w is the last iterate).
bool Checker::least_norm(linear::SymmetricFactor &f, const std::vector<SparseRow> &rows,
                         const Vec &r, double tol, Vec &w) {
    const auto m = static_cast<Index>(rows.size());
    w = Vec::Zero(n_);
    Vec rest = r, s = Vec::Zero(m);
    double before = 0.0;
    for (int k = 0; !(nan_sticky_inf_norm(rest) <= tol); ++k) { // a NaN never arrives
        if (k == kRowsMaxSolves) {
            return false;
        }
        Vec rhs = Vec::Zero(n_ + m), sol = Vec::Zero(n_ + m);
        rhs.tail(m) = rest;
        f.solve(rhs, sol);
#ifdef HVEN_TESTING
        if (testing::SecondOrderCheckSeam::sparse_fault == 4) {
            sol.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
#endif
        const Vec z = -sol.tail(m);
        const double now = rest.dot(z);
        if (!(now > 0.0) || !std::isfinite(now)) {
            return false;
        }
        s = k == 0 ? z : Vec(z + (now / before) * s);
        before = now;
        Vec q = Vec::Zero(n_);
        for (Index i = 0; i < m; ++i) {
            for (const auto &[c, v] : rows[static_cast<std::size_t>(i)]) {
                q(c) += v * s(i);
            }
        }
        const double qq = q.squaredNorm();
        if (!(qq > 0.0) || !std::isfinite(qq)) {
            return false;
        }
        w += (now / qq) * q;
        for (Index i = 0; i < m; ++i) {
            rest(i) = r(i) - row_dot(rows[static_cast<std::size_t>(i)], w);
        }
#ifdef HVEN_TESTING
        testing::SecondOrderCheckSeam::spoil(2, rest);
#endif
    }
    return true;
}

/// One candidate: clean it, read the composite curvature, confirm. True when refuted.
bool Checker::try_candidate(Vec d, double generator) {
    if (!clean_direction(d)) {
        return false;
    }
    const double t_box = box_room(d);
    if (!(t_box > 0.0)) {
        return false;
    }
    if (candidates_left_ <= 0) {
        return false;
    }
    --candidates_left_;
    ++res_.candidates;
    const Composite cr = composite(d, t_box);
    res_.generator_curvature = generator;
    res_.composite_curvature = cr.h2;
    if (!(cr.h2 < -cr.thr) || !(cr.h2 < 0.0) || !confirm_and_escape(d, cr, t_box)) {
        if (in_.exact_hessian) {
            unconfirmed_.push_back(std::move(d));
        }
        return false;
    }
    res_.outcome = SecondOrderOutcome::kRefuted;
    return true;
}

int Checker::eigen(const Mat &A, Vec &w, Mat &V) {
    before_factorization();
#ifdef HVEN_TESTING
    if (testing::SecondOrderCheckSeam::dense_fault == 1) {
        return 1;
    }
#endif
    const int info = linear::dense_symmetric_eigen(A, w, V, in_.threads);
#ifdef HVEN_TESTING
    if (info == 0 && testing::SecondOrderCheckSeam::dense_fault == 2 && w.size() > 0) {
        w(0) = std::numeric_limits<double>::quiet_NaN();
    }
#endif
    return info;
}

int Checker::svd(const Mat &A, Vec &s, Mat &V) {
    before_factorization();
#ifdef HVEN_TESTING
    if (testing::SecondOrderCheckSeam::dense_fault == 3) {
        return 1;
    }
#endif
    return linear::dense_svd_right(A, s, V, in_.threads);
}

// THE DENSE TIER (design note section 5.1): exhaustive on the cone when the face enumeration
// completes.
void Checker::run_dense() {
    res_.tier = SecondOrderTier::kDense;
    // The cone's span: null(S) by a rank-revealing SVD of the strong rows.
    Mat Z0;
    if (strong_.empty()) {
        Z0 = Mat::Identity(n_, n_);
    } else {
        Vec s;
        Mat V;
        if (svd(dense_rows(strong_, n_), s, V) != 0 || !s.allFinite() || !V.allFinite()) {
            throw NumericalFailure{};
        }
        Index rank = 0;
        for (Index i = 0; i < s.size(); ++i) {
            if (s(i) > kSecondOrderRankRel * s(0)) {
                ++rank;
            }
        }
        Z0 = V.rightCols(n_ - rank);
    }
    const Index k0 = Z0.cols();
    res_.cone_dim = k0;
    if (k0 == 0) {
        // THE CONE IS {0}: a FIRST-order fact. The strong rows come
        // from the exact Jacobian at x and the sub-solve's prices (classify()), their rank from
        // this SVD; no second derivative -- exact or differenced -- has been evaluated, so the
        // second-order necessary condition holds vacuously and the pass stands in BOTH modes.
        res_.outcome = SecondOrderOutcome::kPassed;
        return;
    }
    // The generator H = sum m_k grad^2 c_k, dense: one Hessian evaluation, or one Jacobian
    // difference per coordinate that is not held (each a single-coordinate step into the box).
    Mat H = Mat::Zero(n_, n_);
    double asym = 0.0;
    if (in_.exact_hessian) {
        poll();
        ++res_.hessian_evals; // attempted
        SpMatRM Hu;
        call_model([&] { model_.eval_hess_in_place(x_, 0.0, m_e_, m_i_, Hu); });
        for (Index r = 0; r < Hu.outerSize(); ++r) {
            for (SpMatRM::InnerIterator it(Hu, r); it; ++it) {
                H(r, it.col()) = it.value();
                H(it.col(), r) = it.value();
            }
        }
    } else {
        const Vec g0 = jt_m(Je_, Ji_);
        for (Index i = 0; i < n_; ++i) {
            if (strong_bound_[static_cast<std::size_t>(i)] != 0) {
                continue; // held: its column never reaches the reduced operator
            }
            double step = std::sqrt(kEpsD) * std::max(1.0, std::abs(x_(i)));
            const double room_up = up_(i) - x_(i), room_lo = x_(i) - lo_(i);
            double sign = 1.0;
            if (room_up < step) {
                if (room_lo >= step) {
                    sign = -1.0;
                } else {
                    sign = room_up >= room_lo ? 1.0 : -1.0;
                    step = 0.5 * std::max(room_up, room_lo);
                }
            }
            if (!(step > 0.0)) {
                throw NumericalFailure{};
            }
            Vec xp = x_;
            xp(i) += sign * step;
            xp = on_box(xp); // the room test above is in floating point; the sum can round past
            SpMatRM Je1, Ji1;
            jac_at(xp, Je1, Ji1);
            ++res_.hv_products;
            H.col(i) = (jt_m(Je1, Ji1) - g0) / (sign * step);
        }
        asym = (H - H.transpose()).norm();
        H = 0.5 * (H + H.transpose());
    }
    if (!H.allFinite()) {
        throw EvalFailed{};
    }
    const double scale = H.norm();
    const double eps_gen = std::max(64.0 * static_cast<double>(n_) * kEpsD * scale, asym);
    if (!std::isfinite(eps_gen)) { // finite entries whose squares overflow
        throw NumericalFailure{};
    }

    const Mat H0 = Z0.transpose() * H * Z0;
    const Mat W = dense_rows(weak_, n_);
    const Mat WZ0 = W * Z0;
    const auto nw = static_cast<int>(weak_.size());

    // FACES: every subset T of the weak rows, by size, each generated once (from T minus its
    // largest element); a face whose reduced operator has no eigenvalue below -eps_gen prunes
    // every superset (a subspace of a PSD subspace is PSD), and so does a face whose new row
    // is dependent on the held ones (same span, nothing new to find).
    std::vector<std::vector<int>> queue{{}};
    std::vector<std::vector<int>> psd_faces;
    bool found_negative = false;
    std::size_t head = 0;
    const auto superset_of_psd = [&](const std::vector<int> &T) {
        for (const auto &P : psd_faces) {
            if (std::includes(T.begin(), T.end(), P.begin(), P.end())) {
                return true;
            }
        }
        return false;
    };
    while (head < queue.size()) {
        if (res_.faces >= kSecondOrderMaxFaces) {
            limited(found_negative ? SecondOrderLimitedReason::kUnconfirmed
                                   : SecondOrderLimitedReason::kEnumerationBound);
            return;
        }
        const std::vector<int> T = queue[head++];
        if (superset_of_psd(T)) {
            continue;
        }
        ++res_.faces;
        Mat Y;
        if (T.empty()) {
            Y = Mat::Identity(k0, k0);
        } else {
            Mat M(static_cast<Index>(T.size()), k0);
            for (std::size_t r = 0; r < T.size(); ++r) {
                M.row(static_cast<Index>(r)) = WZ0.row(T[r]);
            }
            Vec s;
            Mat V;
            if (svd(M, s, V) != 0 || !s.allFinite() || !V.allFinite()) {
                throw NumericalFailure{};
            }
            Index rank = 0;
            for (Index i = 0; i < s.size(); ++i) {
                if (s(i) > kSecondOrderRankRel * std::max(s(0), 1.0)) {
                    ++rank;
                }
            }
            if (rank < static_cast<Index>(T.size())) {
                continue; // a dependent row: this face's span is a smaller face's
            }
            Y = V.rightCols(k0 - rank);
        }
        if (Y.cols() == 0) {
            psd_faces.push_back(T);
            continue;
        }
        const Mat Hf = Y.transpose() * H0 * Y;
        Vec w;
        Mat E;
        if (eigen(Hf, w, E) != 0 || !w.allFinite() || !E.allFinite()) {
            throw NumericalFailure{};
        }
        if (!(w(0) < -eps_gen)) {
            psd_faces.push_back(T);
            continue;
        }
        // In-cone negative eigen-directions of this face: candidates.
        for (Index e = 0; e < w.size() && w(e) < -eps_gen; ++e) {
            Vec d = Z0 * (Y * E.col(e));
            d.normalize();
            for (const double sgn : {1.0, -1.0}) {
                const Vec dd = sgn * d;
                bool in_cone = true;
                for (int r = 0; r < nw && in_cone; ++r) {
                    if (!std::binary_search(T.begin(), T.end(), r) &&
                        W.row(r).dot(dd) > kSecondOrderConeTol) {
                        in_cone = false;
                    }
                }
                if (!in_cone) {
                    continue;
                }
                found_negative = true;
                if (try_candidate(dd, w(e))) {
                    return;
                }
                if (candidates_left_ <= 0) {
                    limited(SecondOrderLimitedReason::kUnconfirmed);
                    return;
                }
            }
        }
        const int start = T.empty() ? 0 : T.back() + 1;
        for (int r = start; r < nw; ++r) {
            std::vector<int> child = T;
            child.push_back(r);
            queue.push_back(std::move(child));
        }
    }
    if (found_negative) {
        limited(SecondOrderLimitedReason::kUnconfirmed);
        return;
    }
    if (!in_.exact_hessian) {
        // DIFFERENCED: an enumeration that finds nothing found no negative curvature at the
        // differencing resolution -- a symmetric difference bias can erase true curvature,
        // so it is never a pass.
        limited(SecondOrderLimitedReason::kDifferencedNoProof);
        return;
    }
    res_.outcome = SecondOrderOutcome::kPassed;
}

// ---- the large tier --------------------------------------------------------------------------

/// A clean hven::linear factorization: kOk, observed inertia accounting for the whole matrix,
/// no zero class, the expected negative count when given, and either no perturbed pivot or --
/// where the backend reports no perturbation evidence -- a test solve whose residual verifies it.
bool clean_factor(const linear::SymmetricFactor &f, const linear::FactorizeOutcome &out,
                  const SpMatRM &K, std::optional<Index> expected_negative) {
    const linear::InertiaEvidence &in = out.inertia;
    const Index dim = K.rows();
    if (out.status != linear::FactorizeOutcome::Status::kOk ||
        in.state != linear::InertiaEvidence::State::kObserved || in.positive < 0 ||
        in.negative < 0 || in.positive + in.negative != dim || in.zero != 0) {
        return false;
    }
    if (expected_negative && in.negative != *expected_negative) {
        return false;
    }
    if (in.perturbed_pivots.has_value()) {
        return *in.perturbed_pivots == 0;
    }
    Vec b(dim);
    for (Index i = 0; i < dim; ++i) {
        b(i) = hash_uniform(static_cast<std::uint64_t>(i), 0x5EC0ULL);
    }
    Vec s = Vec::Zero(dim);
    f.solve(b, s);
    if (!s.allFinite()) {
        return false;
    }
    Vec r = K.selfadjointView<Eigen::Upper>() * s - b;
#ifdef HVEN_TESTING
    testing::SecondOrderCheckSeam::spoil(1, r);
#endif
    double knorm = 0.0;
    for (Index k = 0; k < K.nonZeros(); ++k) {
        knorm = std::max(knorm, std::abs(K.valuePtr()[k]));
    }
    const double allowed =
        kResidualVerifyTol * (knorm * s.lpNorm<Eigen::Infinity>() + b.lpNorm<Eigen::Infinity>());
    return std::isfinite(allowed) && nan_sticky_inf_norm(r) <= allowed;
}

/// Factorizes K; its negative count when the factorization is clean (clean_factor).
std::optional<Index> Checker::factor_clean(linear::SymmetricFactor &f, const SpMatRM &K,
                                           std::optional<Index> expected_negative) {
    before_factorization();
    linear::FactorizeOutcome out;
    try {
        f.analyze(K);
        out = f.factorize(K);
    } catch (const std::exception &) {
        return std::nullopt;
    }
#ifdef HVEN_TESTING
    switch (testing::SecondOrderCheckSeam::sparse_fault) {
    case 1:
        out.status = linear::FactorizeOutcome::Status::kBackendError;
        break;
    case 2:
        out.inertia.perturbed_pivots = 1;
        break;
    case 3:
        out.inertia.perturbed_pivots.reset();
        break;
    case 5: // a backend that perturbs the pivots of a matrix with a zero on its diagonal
        for (Index i = 0; i < K.rows(); ++i) {
            if (K.coeff(i, i) == 0.0) {
                out.inertia.perturbed_pivots = 1;
            }
        }
        break;
    case 6: // a factorization that reads one negative pivot too few
        --out.inertia.negative;
        ++out.inertia.positive;
        break;
    default:
        break;
    }
#endif
    if (!clean_factor(f, out, K, expected_negative)) {
        return std::nullopt;
    }
    return out.inertia.negative;
}

// ---- the arc ---------------------------------------------------------------------------------

// THE ARC (header note, question iii). Along a critical d a row on its kink that is curved leaves
// the kink on the straight line and raises h, although h falls along
//     x(t) = x + t d + t^2/2 w
// for a w that bends the line back onto the kink. With v_k = d' grad^2 c_k d + a_k.w the second
// derivative of h along the arc is
//     A(w) = sum_viol sigma_k v_k + sum_{kink E, held} |v_k| + sum_{kink I, held} max(0, v_k)
// plus, for a row that d takes off its kink, the term of the side it goes to. Tried only where
// the check would end kLimited, in exact mode, for each direction it has found: such a check
// changes in nothing else, and any other one does no work here.
bool Checker::follow_arcs() {
    for (const Vec &d : unconfirmed_) {
        const std::optional<Vec> w = arc_displacement(d);
        if (w && confirm_arc(d, *w)) {
            return true;
        }
    }
    return false;
}

/// The w with the least A(w), or nothing when some stationary price has no negative curvature
/// along d (then no arc along d has one either) or the search ends without an answer. It starts
/// from the phase's prices. F holds the rows and bounds whose price is inside its interval, and w
/// is the shortest one that keeps them in place, v = 0.
///  - There is such a w: what is outside F must move to the side its price allows. The first one
///    that does not joins F.
///  - There is none: the remainder of the least squares is a change of the prices that keeps them
///    stationary and raises the curvature. They go along it until one reaches an end of its
///    interval, and that one leaves F.
/// A wrong decision here costs an answer, never a wrong one: confirm_arc evaluates h.
std::optional<Vec> Checker::arc_displacement(const Vec &d) {
    const double qform_err = 2.0 * static_cast<double>(n_) * kEpsD;
    std::vector<ArcRow> rows;
    double base = 0.0, err = 0.0;
    if (h_viol_) {
        double q_abs = 0.0;
        base += quad_sym(*h_viol_, d, q_abs);
        err += qform_err * q_abs;
    }
    const auto kinks = [&](const SpMatRM &J, const std::vector<RowInfo> &info,
                           const std::vector<std::optional<SpMatRM>> &h_row, const Vec &m,
                           bool equality) {
        for (Index k = 0; k < J.rows(); ++k) {
            const auto sk = static_cast<std::size_t>(k);
            if (info[sk].kind != RowKind::kKink || !h_row[sk]) {
                continue; // without a Hessian: an inequality that d takes off its kink inwards
            }
            ArcRow r;
            for (SpMatRM::InnerIterator it(J, k); it; ++it) {
                r.a.emplace_back(it.col(), it.value());
            }
            double q_abs = 0.0;
            r.q = quad_sym(*h_row[sk], d, q_abs);
            const double slope = row_dot(r.a, d);
            if (std::abs(slope) > kSecondOrderConeTol * info[sk].norm) {
                const double side = slope > 0.0 ? 1.0 : (equality ? -1.0 : 0.0);
                base += side * r.q;
                err += side != 0.0 ? qform_err * q_abs : 0.0;
                continue;
            }
            err += qform_err * q_abs;
            r.y = m(k);
            r.lo = equality ? -1.0 : 0.0;
            r.hi = 1.0;
            r.margin = kSecondOrderPriceMargin;
            rows.push_back(std::move(r));
        }
    };
    kinks(Je_, rows_e_, h_row_e_, m_e_, true);
    kinks(Ji_, rows_i_, h_row_i_, m_i_, false);
    double q_max = 0.0;
    for (const ArcRow &r : rows) {
        q_max = std::max(q_max, std::abs(r.q));
    }
    for (Index i = 0; i < n_; ++i) {
        const bool at_lo = x_(i) - lo_(i) <= in_.feas_tol, at_up = up_(i) - x_(i) <= in_.feas_tol;
        if (!(at_lo || at_up) || d(i) != 0.0) {
            continue; // free, or a bound that d leaves
        }
        // a.w <= 0 moves into the box. A variable that both bounds hold has a price of either
        // sign, always inside: its w is 0.
        ArcRow r;
        const double out = at_lo ? -1.0 : 1.0;
        r.a = {{i, out}};
        r.y = -out * bound_slope_(i);
        r.lo = at_lo && at_up ? -kInf : 0.0;
        r.hi = kInf;
        r.y = std::max(r.y, r.lo);
        r.margin = bound_floor_(i);
        r.bound = i;
        rows.push_back(std::move(r));
    }
    std::vector<std::size_t> held;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        if (rows[r].inside()) {
            held.push_back(r);
        }
    }
    const double none = kArcRemainderRel * q_max;
    const auto rounds = std::clamp<std::size_t>(2 * rows.size(), 1, kSecondOrderArcMaxRounds);
    for (std::size_t round = 0; round < rounds; ++round) {
        double curvature = base;
        for (const ArcRow &r : rows) {
            curvature += r.y * r.q;
        }
        if (!(curvature < -err)) {
            return std::nullopt;
        }
        Vec w = Vec::Zero(n_), rest = Vec::Zero(static_cast<Index>(held.size()));
        if (!held.empty() && !least_displacement(rows, held, w, rest)) {
            return std::nullopt;
        }
        if (!w.allFinite() || !rest.allFinite()) {
            return std::nullopt;
        }
        if (rest.size() > 0 && rest.lpNorm<Eigen::Infinity>() > none) {
            double step = kInf;
            for (std::size_t k = 0; k < held.size(); ++k) {
                const ArcRow &r = rows[held[k]];
                const double c = rest(static_cast<Index>(k));
                if (std::abs(c) > 1e-3 * none) {
                    step = std::min(step, std::max(0.0, ((c > 0.0 ? r.hi : r.lo) - r.y) / c));
                }
            }
            if (!std::isfinite(step)) {
                return std::nullopt; // the curvature of the prices has no upper bound
            }
            std::vector<std::size_t> still;
            for (std::size_t k = 0; k < held.size(); ++k) {
                ArcRow &r = rows[held[k]];
                r.y = std::clamp(r.y + step * rest(static_cast<Index>(k)), r.lo, r.hi);
                if (r.inside()) {
                    still.push_back(held[k]);
                }
            }
            held = std::move(still);
            continue;
        }
        std::size_t wrong = rows.size();
        for (std::size_t r = 0; r < rows.size() && wrong == rows.size(); ++r) {
            if (std::binary_search(held.begin(), held.end(), r)) {
                continue;
            }
            const double v = rows[r].q + row_dot(rows[r].a, w);
            const bool at_hi = !(rows[r].y < rows[r].hi - rows[r].margin);
            if (at_hi ? v < -none : v > none) {
                wrong = r;
            }
        }
        if (wrong < rows.size()) {
            held.insert(std::lower_bound(held.begin(), held.end(), wrong), wrong);
            continue;
        }
        // The arc starts into the box: exactly 0 where the bound is held, and not outwards by the
        // tolerance of the test above elsewhere.
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const Index i = rows[r].bound;
            if (i >= 0 && (std::binary_search(held.begin(), held.end(), r) ||
                           rows[r].a.front().second * w(i) > 0.0)) {
                w(i) = 0.0;
            }
        }
        return w;
    }
    return std::nullopt;
}

/// The shortest w that minimizes the sum of squares of rest = q + a.w over the @p held rows. False
/// when it was not computed. The dense tier decides the rank of the rows as the check does; the
/// large one has the projector's factorization, which is clean only for rows of full rank (then
/// rest is 0), and answers nothing otherwise.
bool Checker::least_displacement(const std::vector<ArcRow> &rows,
                                 const std::vector<std::size_t> &held, Vec &w, Vec &rest) {
    const auto m = static_cast<Index>(held.size());
    if (res_.tier == SecondOrderTier::kDense) {
        Mat At = Mat::Zero(n_, m);
        Vec q(m);
        for (Index k = 0; k < m; ++k) {
            const ArcRow &r = rows[held[static_cast<std::size_t>(k)]];
            q(k) = r.q;
            for (const auto &[c, v] : r.a) {
                At(c, k) = v;
            }
        }
        Vec s;
        Mat U; // the left singular vectors of the rows
        if (svd(At, s, U) != 0 || !s.allFinite() || !U.allFinite()) {
            return false;
        }
        Index rank = 0;
        while (rank < s.size() && s(rank) > kSecondOrderRankRel * s(0)) {
            ++rank;
        }
        const Vec c = U.leftCols(rank).transpose() * q;
        rest = q - U.leftCols(rank) * c;
        w = -(At * (U.leftCols(rank) * c.cwiseQuotient(s.head(rank).cwiseAbs2())));
        return true;
    }
    std::vector<SparseRow> unit;
    Vec rhs = Vec::Zero(n_ + m);
    for (Index k = 0; k < m; ++k) {
        const ArcRow &r = rows[held[static_cast<std::size_t>(k)]];
        double nn = 0.0;
        for (const auto &[c, v] : r.a) {
            nn += v * v;
        }
        const double nrm = std::sqrt(nn);
        if (!(nrm > 0.0)) {
            return false;
        }
        unit.push_back(r.a);
        for (auto &e : unit.back()) {
            e.second /= nrm;
        }
        rhs(n_ + k) = -r.q / nrm;
    }
    linear::SymmetricFactor::Options fopts;
    fopts.threads = in_.threads;
    linear::SymmetricFactor f(fopts);
    if (!factor_clean(f, kkt_upper(nullptr, 0.0, 1.0, unit, n_), m)) {
        return false;
    }
    Vec sol = Vec::Zero(n_ + m);
    f.solve(rhs, sol);
    w = sol.head(n_);
    Vec missed(m);
    for (Index k = 0; k < m; ++k) {
        missed(k) = row_dot(unit[static_cast<std::size_t>(k)], w) - rhs(n_ + k);
    }
#ifdef HVEN_TESTING
    testing::SecondOrderCheckSeam::spoil(3, missed);
#endif
    return nan_sticky_inf_norm(missed) <= kArcRemainderRel * rhs.lpNorm<Eigen::Infinity>();
}

/// Reads the second derivatives of every row the check does not hold yet, inactive ones included:
/// the arc's length and its rounding need each row's own. False, with nothing read, when that would
/// take the check past kSecondOrderMaxCurvatureEvals.
bool Checker::read_every_row() {
    h_row_e_.resize(static_cast<std::size_t>(me_));
    h_row_i_.resize(static_cast<std::size_t>(mi_));
    const auto missing = [](const std::vector<std::optional<SpMatRM>> &h) {
        return static_cast<Index>(
            std::count_if(h.begin(), h.end(), [](const auto &e) { return !e.has_value(); }));
    };
    if (curvature_evals_ + missing(h_row_e_) + missing(h_row_i_) > kSecondOrderMaxCurvatureEvals) {
        return false;
    }
    for (Index k = 0; k < me_; ++k) {
        if (!h_row_e_[static_cast<std::size_t>(k)]) {
            Vec le = Vec::Zero(me_);
            le(k) = 1.0;
            h_row_e_[static_cast<std::size_t>(k)] = hessian_with(le, Vec::Zero(mi_));
        }
    }
    for (Index j = 0; j < mi_; ++j) {
        if (!h_row_i_[static_cast<std::size_t>(j)]) {
            Vec li = Vec::Zero(mi_);
            li(j) = 1.0;
            h_row_i_[static_cast<std::size_t>(j)] = hessian_with(Vec::Zero(me_), li);
        }
    }
    return true;
}

// THE LENGTH AND THE EVALUATION. With kappa = -A(w) less its rounding, h at x(t) is below h(x) by
// at least P(t) + E, where
//     P(t) = kappa t^2/2 - s t - D(t) - E,
//     s    = the slope of h that is left along d, plus its rounding,
//     D(t) = sum of D_k(t) = t^3/2 |d' grad^2 c_k w| + t^4/8 |w' grad^2 c_k w| over the rows that
//            count in h: all that follows for a quadratic row, and an estimate for another one,
//     E    = the rounding of h at both points, for a row
//            e_k = 2^-43 (|c_k| + |a_k|.|x| + |x|' |grad^2 c_k| |x|),
// as long as no row changes its role: a violated one keeps its sign, an inactive one stays inactive
// with its own D_k added, one that d takes off its kink does not come back. t is the length with
// the largest P among the halvings of the local radius, which bounds the whole move x(t) - x. Then
// h is EVALUATED there. It has fallen when the measured fall exceeds E; otherwise half of t is
// tried, as long as P(t) > E. What refutes is this evaluation, and nothing before it: a point of
// lower violation was found, which can happen at a strict local minimizer of h whose slope is
// below the tolerance. Last, the doubling of the straight escape, with the whole move under its
// cap.
bool Checker::confirm_arc(const Vec &d, const Vec &w) {
    if (!read_every_row()) {
        return false;
    }
    struct Row {
        double c, s, v;   ///< value, slope along d, second derivative along the arc
        double d3, d4;    ///< D_k = d3 t^3 + d4 t^4
        double at_x;      ///< e_k at x
        Vec a;            ///< a_k, dense
        const SpMatRM *h; ///< grad^2 c_k
        bool equality, kink, counts, leaves;
    };
    const double tol = in_.feas_tol;
    const double qform_err = 2.0 * static_cast<double>(n_) * kEpsD;
    const Vec dabs = d.cwiseAbs(), wabs = w.cwiseAbs(), xabs = x_.cwiseAbs();
    const auto rounding = [](double c, const Vec &a, const SpMatRM &H, const Vec &xp) {
        double quad = 0.0;
        quad_sym(H, xp, quad);
        return kSecondOrderRowRounding * (std::abs(c) + a.cwiseAbs().dot(xp.cwiseAbs()) + quad);
    };
    std::vector<Row> rows;
    double curvature = 0.0, curvature_err = 0.0, slope = 0.0, slope_err = 0.0;
    double d3 = 0.0, d4 = 0.0, noise = 0.0;
    const auto read = [&](const SpMatRM &J, const Vec &c, const std::vector<RowInfo> &info,
                          const std::vector<std::optional<SpMatRM>> &h_row, bool equality) {
        for (Index k = 0; k < J.rows(); ++k) {
            const auto sk = static_cast<std::size_t>(k);
            Row r;
            r.h = &*h_row[sk];
            r.equality = equality;
            r.kink = info[sk].kind == RowKind::kKink;
            r.counts = info[sk].kind != RowKind::kInactive;
            r.a = Vec::Zero(n_);
            for (SpMatRM::InnerIterator it(J, k); it; ++it) {
                r.a(it.col()) = it.value();
            }
            r.c = c(k);
            r.s = r.a.dot(d);
            double q_abs = 0.0, unused = 0.0;
            r.v = quad_sym(*r.h, d, q_abs) + r.a.dot(w);
            r.d3 = 0.5 * std::abs(d.dot(r.h->selfadjointView<Eigen::Upper>() * w));
            r.d4 = 0.125 * std::abs(quad_sym(*r.h, w, unused));
            r.leaves = r.kink && std::abs(r.s) > kSecondOrderConeTol * info[sk].norm;
            r.at_x = r.counts ? rounding(r.c, r.a, *r.h, x_) : 0.0;
            if (r.counts) {
                const double sigma = info[sk].sigma;
                const double up = r.s > 0.0 ? 1.0 : (equality ? -1.0 : 0.0);
                const auto kinked = [&](double u) {
                    return equality ? std::abs(u) : std::max(0.0, u);
                };
                curvature += !r.kink ? sigma * r.v : r.leaves ? up * r.v : kinked(r.v);
                slope += !r.kink ? sigma * r.s : kinked(r.s);
                curvature_err += qform_err * (q_abs + r.a.cwiseAbs().dot(wabs));
                slope_err += qform_err * r.a.cwiseAbs().dot(dabs);
                d3 += r.d3;
                d4 += r.d4;
                noise += r.at_x;
            }
            rows.push_back(std::move(r));
        }
    };
    read(Je_, ce_, rows_e_, h_row_e_, true);
    read(Ji_, ci_, rows_i_, h_row_i_, false);
    res_.composite_curvature = curvature;
    const double kappa = -curvature - curvature_err;
    if (!(kappa > 0.0)) {
        return false;
    }
    const double s = slope + slope_err;
    const double radius = kSecondOrderProbeRadiusRel * (1.0 + xinf_);
    const auto move = [&](double t) -> Vec { return t * d + (0.5 * t * t) * w; };
    const auto promised = [&](double t) {
        return 0.5 * kappa * t * t - s * t - d3 * t * t * t - d4 * t * t * t * t - 2.0 * noise;
    };
    const auto fits = [&](double t) {
        const Vec m = move(t);
        if (!(m.norm() <= radius)) {
            return false;
        }
        for (Index i = 0; i < n_; ++i) {
            if (m(i) > 0.0 ? m(i) > up_(i) - x_(i) : -m(i) > x_(i) - lo_(i)) {
                return false;
            }
        }
        for (const Row &r : rows) {
            const double change = t * r.s + 0.5 * t * t * r.v, u = r.c + change;
            if (!r.counts) {
                if (!(u + r.d3 * t * t * t + r.d4 * t * t * t * t <= 0.0)) {
                    return false;
                }
            } else if (!r.kink) {
                if (r.c > 0.0 ? u < 0.0 : u > 0.0) {
                    return false;
                }
            } else if (r.leaves) {
                if (r.s > 0.0 ? change < 0.0 && u < 0.0 : change > 0.0 && u > 0.0) {
                    return false;
                }
            }
        }
        return true;
    };
    double t = 0.0, best_promise = -kInf, trial = radius;
    for (int k = 0; k < kArcHalvings; ++k, trial *= 0.5) {
        if (promised(trial) > best_promise && fits(trial)) {
            best_promise = promised(trial);
            t = trial;
        }
    }
    double h_best = 0.0;
    Vec best;
    for (; promised(t) > 2.0 * noise; t *= 0.5) {
        if (!fits(t)) {
            continue;
        }
        const Vec y = on_box(x_ + move(t));
        Vec ce, ci;
        const double hy = h_at(y, ce, ci);
        if (hy == kInf) {
            continue; // no value there: a shorter step may have one
        }
        // The rounding at y, with each row's gradient carried there by its second derivatives.
        double e = noise;
        const Vec step = y - x_;
        for (std::size_t k = 0; k < rows.size(); ++k) {
            const Row &r = rows[k];
            const double cy =
                r.equality ? ce(static_cast<Index>(k)) : ci(static_cast<Index>(k) - me_);
            if (r.equality || cy >= -tol) {
                const Vec ay = r.a + r.h->selfadjointView<Eigen::Upper>() * step;
                e += rounding(cy, ay, *r.h, y);
            }
        }
        if (res_.h0 - hy > e) {
            res_.arc_fall = res_.h0 - hy;
            res_.arc_rounding = e;
            h_best = hy;
            best = y;
            break;
        }
    }
    if (best.size() == 0) {
        return false;
    }
    res_.probe_step = t;
    const double cap = kEscapeCapRel * (1.0 + xinf_);
    for (int k = 0; k < kEscapeDoublings; ++k) {
        t *= 2.0;
        const Vec m = move(t);
        if (!(m.norm() <= cap)) {
            break;
        }
        const Vec y = on_box(x_ + m);
        const double hy = h_at(y);
        if (!(hy < h_best) || !(res_.h0 - hy >= kEscapeArmijo * 0.5 * kappa * t * t)) {
            break;
        }
        best = y;
        h_best = hy;
    }
    res_.x_escape = std::move(best);
    res_.h_escape = h_best;
    return true;
}

void Checker::run_large() {
    res_.tier = SecondOrderTier::kLarge;
    const bool exact = in_.exact_hessian;
    // Under differences the operator is only ever applied in the box: the weak-bound
    // coordinates are held too (a smaller cone; this mode never claims a pass from the search).
    std::vector<SparseRow> base = strong_;
    std::vector<char> held_bound(static_cast<std::size_t>(n_), 0);
    std::vector<char> weak_held(weak_.size(), 0);
    if (!exact) {
        for (Index i = 0; i < n_; ++i) {
            if (weak_bound_[static_cast<std::size_t>(i)] != 0) {
                base.push_back({{i, 1.0}});
                held_bound[static_cast<std::size_t>(i)] = 1;
                weak_held[static_cast<std::size_t>(weak_bound_row_[static_cast<std::size_t>(i)])] =
                    1;
            }
        }
    }
    linear::SymmetricFactor::Options fopts;
    fopts.threads = in_.threads;
    const auto factor = [this](linear::SymmetricFactor &f, const SpMatRM &K,
                               std::optional<Index> neg) { return factor_clean(f, K, neg); };

    // THE CONE IS {0}: [-e I A'; A -delta I], e the inertia shift, clean with exactly as many
    // negative pivots as strong rows, proves A'A > e delta I: no singular value of the unit rows
    // is below 1e-5, whatever their number (dependent rows are not taken for independent ones), so
    // no critical direction is left. A FIRST-order fact (the exact Jacobian at x and the
    // sub-solve's prices, no second derivative evaluated), so it passes in BOTH modes. Not shown:
    // the search below decides.
    if (static_cast<Index>(strong_.size()) >= n_ && n_ > 0) {
        linear::SymmetricFactor sf(fopts);
        if (factor(sf,
                   kkt_upper(nullptr, 0.0, -kSecondOrderLargeShiftRel, strong_, n_,
                             kSecondOrderLargeKktDelta),
                   static_cast<Index>(strong_.size()))) {
            res_.cone_dim = 0;
            res_.outcome = SecondOrderOutcome::kPassed;
            return;
        }
    }
    SpMatRM Hu;
    double hscale = 0.0;
    if (exact) {
        poll();
        ++res_.hessian_evals;
        call_model([&] { model_.eval_hess_in_place(x_, 0.0, m_e_, m_i_, Hu); });
        for (Index k = 0; k < Hu.nonZeros(); ++k) {
            const double v = Hu.valuePtr()[k];
            if (!std::isfinite(v)) {
                throw EvalFailed{};
            }
            hscale = std::max(hscale, std::abs(v));
        }
        if (!(hscale > 0.0)) {
            res_.cone_dim = n_; // not measured: H == 0 needs no cone
            res_.outcome = SecondOrderOutcome::kPassed;
            return;
        }
    }
    const Vec g0 = exact ? Vec() : jt_m(Je_, Ji_);
    // Every coordinate this tier holds under differences: the strong-bound ones and the weak-bound
    // ones added to `base` above. The projected Lanczos vector carries only roundoff on each, so
    // the difference zeroes it there and roundoff outward does not force the split difference.
    std::vector<char> held_all = strong_bound_;
    for (std::size_t i = 0; i < held_all.size(); ++i) {
        if (held_bound[i] != 0) {
            held_all[i] = 1;
        }
    }
    double qn_scale = 0.0;
    const auto apply_h = [&](const Vec &v) -> Vec {
        ++res_.hv_products;
        if (exact) {
            poll();
            return Hu.selfadjointView<Eigen::Upper>() * v;
        }
        // THE DIFFERENCE INSIDE THE BOX (v0.2.2; box_differenced_hv). v is zeroed on the held
        // coordinates first, as clean_direction holds the strong-bound ones: the Lanczos
        // vectors are projected numerically and carry roundoff there, and a fixed variable
        // (l = u) has no room either way, so a nonzero v_i on it would leave no step at all.
        const BoxDifferencedProduct d =
            box_differenced_hv(x_, lo_, up_, held_all, v, std::sqrt(kEpsD) * std::max(1.0, xinf_),
                               g0, [&](const Vec &y) {
                                   SpMatRM Je1, Ji1;
                                   jac_at(y, Je1, Ji1);
                                   return Vec(jt_m(Je1, Ji1));
                               });
        if (d.hv.size() != n_) {
            throw NumericalFailure{};
        }
        if (d.t > 0.0) {
            qn_scale = std::max(qn_scale, d.hv.norm() / v.norm());
        }
        return d.hv;
    };
    // Faces: the held rows plus a set of weak rows (the two branches a direction leaving the
    // cone opens), at most kSecondOrderLargeMaxFaces.
    std::vector<std::vector<int>> faces{{}};
    bool negative_seen = false, refused = false;
    for (std::size_t fi = 0; fi < faces.size() && fi < kSecondOrderLargeMaxFaces; ++fi) {
        const std::vector<int> T = faces[fi];
        ++res_.faces;
        std::vector<SparseRow> rows = base;
        for (const int w : T) {
            rows.push_back(weak_[static_cast<std::size_t>(w)]);
        }
        const auto m = static_cast<Index>(rows.size());
        if (fi == 0) {
            res_.cone_dim = std::max<Index>(0, n_ - m); // at least: the rows may be dependent
        }
        // THE INERTIA FIRST (exact only) of K = [H/s + shift I, A'; A, -delta I]: n_neg(K) - m =
        // n_neg(H/s + shift I + A'A / delta) >= n_neg(Z'(H/s + shift I)Z), for rows of any rank (a
        // restriction to null(A) cannot have more negative directions), so EXACTLY m negative
        // pivots prove the reduced H has no eigenvalue below -shift * max|H_ij|, whatever delta;
        // fewer are impossible and show a wrong factorization. More are only a reason to search,
        // and so is a factorization that is not clean: the search can refute, never pass.
        if (exact) {
            const SpMatRM K = kkt_upper(&Hu, 1.0 / hscale, kSecondOrderLargeShiftRel, rows, n_,
                                        kSecondOrderLargeKktDelta);
            linear::SymmetricFactor kf(fopts);
            const std::optional<Index> neg = factor(kf, K, std::nullopt);
            if (neg && *neg == m) {
                if (fi == 0) {
                    res_.outcome = SecondOrderOutcome::kPassed; // Sylvester, on the span of C
                    return;
                }
                continue; // this branch holds no negative curvature
            }
            (neg && *neg > m ? negative_seen : refused) = true;
        }
        // THE PROJECTION onto the null space of the rows, for the search alone.
        linear::SymmetricFactor proj(fopts);
        if (m > 0 && !factor_rows(proj, rows)) {
            limited(SecondOrderLimitedReason::kNumerical);
            return;
        }
        const auto project = [&](const Vec &v) -> Vec {
            if (m == 0) {
                return v;
            }
            Vec av(m), w;
            for (Index r = 0; r < m; ++r) {
                av(r) = row_dot(rows[static_cast<std::size_t>(r)], v);
            }
            if (!least_norm(proj, rows, av,
                            kProjectionTol * std::max(1.0, v.lpNorm<Eigen::Infinity>()), w)) {
                throw NumericalFailure{};
            }
            return v - w;
        };
        // LANCZOS on P H P (full reorthogonalization), from a deterministic start.
        const Index kmax = std::min<Index>(n_, kSecondOrderLanczosMax);
        Vec b(n_);
        for (Index i = 0; i < n_; ++i) {
            b(i) = held_bound[static_cast<std::size_t>(i)] != 0
                       ? 0.0
                       : hash_uniform(static_cast<std::uint64_t>(i), 0x1A2C0ULL + fi);
        }
        Vec q = project(b);
        double qn = q.norm();
        if (!(qn > kStrongResidualTol * b.norm())) {
            continue; // nothing is left of a full vector: no direction
        }
        q /= qn;
        Mat V(n_, kmax);
        std::vector<double> alpha, beta;
        Index k = 0;
        for (; k < kmax; ++k) {
            V.col(k) = q;
            Vec w = project(apply_h(q));
            const double a = q.dot(w);
            alpha.push_back(a);
            w -= a * q;
            if (k > 0) {
                w -= beta.back() * V.col(k - 1);
            }
            for (int pass = 0; pass < 2; ++pass) {
                w -= V.leftCols(k + 1) * (V.leftCols(k + 1).transpose() * w);
            }
            const double bnext = w.norm();
            if (!std::isfinite(bnext) || !std::isfinite(a)) {
                limited(SecondOrderLimitedReason::kNumerical);
                return;
            }
            if (bnext <= kStrongResidualTol * (exact ? hscale : qn_scale) || k + 1 == kmax) {
                ++k;
                break;
            }
            // Projected again at length 1, which is what the projection's tolerance refers to: near
            // the end of the space w is short, and dividing by its length would raise what is left
            // of the rows in it (a q that lies on them costs no solve). V stays orthogonal.
            q = project(w / bnext);
            qn = q.norm();
            if (!(qn > kLanczosKeptMin)) {
                ++k;
                break; // w was mostly the projection's error: the space is spanned
            }
            q /= qn;
            beta.push_back(bnext);
        }
        Mat Tm = Mat::Zero(k, k);
        for (Index i = 0; i < k; ++i) {
            Tm(i, i) = alpha[static_cast<std::size_t>(i)];
            if (i + 1 < k) {
                Tm(i, i + 1) = beta[static_cast<std::size_t>(i)];
                Tm(i + 1, i) = beta[static_cast<std::size_t>(i)];
            }
        }
        Vec theta;
        Mat S;
        if (eigen(Tm, theta, S) != 0 || !theta.allFinite() || !S.allFinite()) {
            limited(SecondOrderLimitedReason::kNumerical);
            return;
        }
        const double tau = kSecondOrderLargeShiftRel * (exact ? hscale : qn_scale);
        if (!(theta(0) < -tau)) {
            continue; // absent from this Krylov space
        }
        // VERIFY: finite, feasible for the held rows, curvature recomputed.
        Vec d = project(V.leftCols(k) * S.col(0));
        if (!d.allFinite() || !(d.norm() > 0.0)) {
            limited(SecondOrderLimitedReason::kNumerical);
            return;
        }
        d.normalize();
        const double curv = d.dot(apply_h(d));
        if (!(curv < -tau)) {
            continue;
        }
        negative_seen = true;
        std::vector<int> v_plus, v_minus;
        for (int r = 0; r < static_cast<int>(weak_.size()); ++r) {
            if (std::find(T.begin(), T.end(), r) != T.end()) {
                continue;
            }
            if (weak_held[static_cast<std::size_t>(r)] != 0) {
                continue; // held already
            }
            const double wd = row_dot(weak_[static_cast<std::size_t>(r)], d);
            if (wd > kSecondOrderConeTol) {
                v_plus.push_back(r);
            }
            if (-wd > kSecondOrderConeTol) {
                v_minus.push_back(r);
            }
        }
        if (v_plus.empty() && try_candidate(d, curv)) {
            return;
        }
        if (v_minus.empty() && try_candidate(-d, curv)) {
            return;
        }
        for (const auto *grow : {&v_plus, &v_minus}) {
            if (grow->empty()) {
                continue;
            }
            std::vector<int> child = T;
            child.insert(child.end(), grow->begin(), grow->end());
            std::sort(child.begin(), child.end());
            faces.push_back(std::move(child));
        }
    }
    limited(refused                  ? SecondOrderLimitedReason::kNumerical
            : exact && negative_seen ? SecondOrderLimitedReason::kUnconfirmed
                                     : SecondOrderLimitedReason::kNotExhaustive);
}

void Checker::run() {
    res_.outcome = SecondOrderOutcome::kLimited;
    // A LIMIT ALREADY IN FORCE AT ENTRY ends the check like one that arrives later (kStopped): it
    // has decided nothing. One arriving DURING the operation that completes a verdict leaves that
    // verdict standing.
    if (in_.poll) {
        const SecondOrderLimit l = in_.poll();
        if (l != SecondOrderLimit::kNone) {
            res_.outcome = SecondOrderOutcome::kStopped;
            res_.stopped_by = l;
            return;
        }
    }
    if (in_.factorizations_left && *in_.factorizations_left <= 0) {
        res_.outcome = SecondOrderOutcome::kStopped;
        res_.stopped_by = SecondOrderLimit::kWork;
        return;
    }
    try {
        if (!read_point()) {
            limited(SecondOrderLimitedReason::kEvaluationFailed);
            return;
        }
        if (!(res_.h0 > 0.0)) {
            limited(SecondOrderLimitedReason::kNumerical);
            return;
        }
        classify();
        bool large = n_ > kSecondOrderDenseMaxN;
#ifdef HVEN_TESTING
        large = large || testing::SecondOrderCheckSeam::force_large_tier;
#endif
        if (large) {
            run_large();
        } else {
            run_dense();
        }
        if (res_.outcome == SecondOrderOutcome::kLimited && follow_arcs()) {
            res_.outcome = SecondOrderOutcome::kRefuted;
            res_.limited_reason = SecondOrderLimitedReason::kNone;
        }
    } catch (const LimitHit &l) {
        res_.outcome = SecondOrderOutcome::kStopped;
        res_.stopped_by = l.which;
        res_.limited_reason = SecondOrderLimitedReason::kNone;
        res_.x_escape = Vec();
    } catch (const EvalFailed &) {
        limited(SecondOrderLimitedReason::kEvaluationFailed);
        res_.x_escape = Vec();
    } catch (const CurvatureBound &) {
        limited(SecondOrderLimitedReason::kCurvatureEvalBound);
        res_.x_escape = Vec();
    } catch (const NumericalFailure &) {
        limited(SecondOrderLimitedReason::kNumerical);
        res_.x_escape = Vec();
    } catch (const std::exception &) {
        // The check's own arithmetic: a decomposition, a backend, an allocation. An exception of
        // another type out of the model is not that, and is the caller's.
        if (foreign_exception_) {
            throw;
        }
        limited(SecondOrderLimitedReason::kNumerical);
        res_.x_escape = Vec();
    }
    // A point the check needed and could not read: what it left undecided for want of it is a
    // failed evaluation, not a limit of the check. A refutation found elsewhere stands.
    if (res_.outcome == SecondOrderOutcome::kLimited && value_missing_) {
        limited(SecondOrderLimitedReason::kEvaluationFailed);
    }
    // THE SLOPE SPEAKS LAST, and only where the search found nothing: a refutation is a lower
    // violation that was evaluated, and holds whatever the multiplier is. A search that could not
    // read the model did not find nothing: it stays a failed evaluation.
    const bool found_nothing = res_.outcome == SecondOrderOutcome::kPassed ||
                               (res_.outcome == SecondOrderOutcome::kLimited &&
                                res_.limited_reason != SecondOrderLimitedReason::kEvaluationFailed);
    if (found_nothing && inconsistent_) {
        limited(SecondOrderLimitedReason::kMultiplierInconsistent);
    } else if (res_.outcome == SecondOrderOutcome::kPassed && !stationary_) {
        limited(SecondOrderLimitedReason::kSlopeAboveTolerance);
    }
}

} // namespace

BoxDifferencedProduct box_differenced_hv(const Vec &x, const Vec &lo, const Vec &up,
                                         const std::vector<char> &held, const Vec &v_in,
                                         double t_scale, const Vec &g0,
                                         const std::function<Vec(const Vec &)> &grad) {
    // THE DIFFERENCE INSIDE THE BOX (header note). By linearity H v = H v_F + H v_B, each part
    // differenced toward the interior; one evaluation when v_B = 0, which is then exactly the
    // forward difference along v.
    const Index n = x.size();
    if (lo.size() != n || up.size() != n || v_in.size() != n || g0.size() != n ||
        static_cast<Index>(held.size()) != n) {
        throw std::invalid_argument(fmt::format(
            "box_differenced_hv: x, lower, upper, v, g0 and held must all have the same length "
            "(x {}, lower {}, upper {}, v {}, g0 {}, held {})",
            n, lo.size(), up.size(), v_in.size(), g0.size(), held.size()));
    }
    BoxDifferencedProduct out;
    Vec v = v_in;
    for (Index i = 0; i < n; ++i) {
        if (held[static_cast<std::size_t>(i)] != 0) {
            v(i) = 0.0;
        }
    }
    const double vn = n > 0 ? v.lpNorm<Eigen::Infinity>() : 0.0;
    if (!(vn > 0.0)) {
        out.hv = Vec::Zero(n);
        return out;
    }
    // The nominal step, shortened for a coordinate that fits neither way to half the larger of
    // its two rooms: after the loop every nonzero coordinate fits forward or backward.
    double t = t_scale / vn;
    for (Index i = 0; i < n; ++i) {
        const double vi = v(i);
        if (vi == 0.0) {
            continue;
        }
        const double room_up = up(i) - x(i), room_lo = x(i) - lo(i);
        const double fwd = vi > 0.0 ? room_up : room_lo;
        const double bwd = vi > 0.0 ? room_lo : room_up;
        if (t * std::abs(vi) > std::max(fwd, bwd)) {
            t = 0.5 * std::max(fwd, bwd) / std::abs(vi);
        }
    }
    if (!(t > 0.0)) {
        return out;
    }
    out.t = t;
    // FORWARD iff t |v_i| is within the forward room: the same test as the shortening above, so a
    // coordinate goes backward only when its forward room is short, and then its backward room
    // holds t |v_i|. The clamp below absorbs only the rounding of x_i +- t v_i.
    Vec v_fwd = Vec::Zero(n), v_bwd = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const double vi = v(i);
        if (vi == 0.0) {
            continue;
        }
        const double fwd = vi > 0.0 ? up(i) - x(i) : x(i) - lo(i);
        if (t * std::abs(vi) <= fwd) {
            v_fwd(i) = vi;
        } else {
            v_bwd(i) = vi;
        }
    }
    const auto on_box = [&](const Vec &y) -> Vec { return y.cwiseMax(lo).cwiseMin(up); };
    if (v_bwd.lpNorm<Eigen::Infinity>() == 0.0) {
        out.hv = (grad(on_box(x + t * v)) - g0) / t;
        out.gradient_evals = 1;
        return out;
    }
    out.split = true;
    out.hv = Vec::Zero(n);
    if (v_fwd.lpNorm<Eigen::Infinity>() > 0.0) {
        out.hv += (grad(on_box(x + t * v_fwd)) - g0) / t;
        ++out.gradient_evals;
    }
    out.hv += (g0 - grad(on_box(x - t * v_bwd))) / t;
    ++out.gradient_evals;
    return out;
}

double restoration_violation_l1(const NlpModel &model, const Vec &x) {
    Vec ce, ci;
    return restoration_violation_l1(model, x, ce, ci);
}

double restoration_violation_l1(const NlpModel &model, const Vec &x, Vec &ce, Vec &ci) {
    try {
        double h = 0.0;
        if (model.me() > 0) {
            model.eval_ce_in_place(x, ce);
            h += ce.lpNorm<1>();
        }
        if (model.mi() > 0) {
            model.eval_ci_in_place(x, ci);
            // cwiseMax may drop a NaN.
            if (!ci.allFinite()) {
                return kInf;
            }
            h += ci.cwiseMax(0.0).sum();
        }
        return std::isfinite(h) ? h : kInf;
    } catch (const EvaluationError &) {
        return kInf;
    }
}

SecondOrderCheckResult check_restoration_second_order(const SecondOrderCheckInput &in) {
    SecondOrderCheckResult res;
    check_restoration_second_order(in, res);
    return res;
}

void check_restoration_second_order(const SecondOrderCheckInput &in, SecondOrderCheckResult &res) {
    if (in.model == nullptr) {
        throw std::invalid_argument("check_restoration_second_order: null model");
    }
    const NlpModel &model = *in.model;
    const Index n = model.n(), me = model.me(), mi = model.mi();
    if (in.x.size() != n || in.lambda_e.size() != me || in.lambda_i.size() != mi ||
        model.lower().size() != n || model.upper().size() != n || in.threads < 0 ||
        (in.column_units != nullptr && in.column_units->size() != n)) {
        throw std::invalid_argument(fmt::format(
            "check_restoration_second_order: x {} / lambda_e {} / lambda_i {} / threads {} / "
            "column_units {} disagree with the model ({} x {} + {})",
            in.x.size(), in.lambda_e.size(), in.lambda_i.size(), in.threads,
            in.column_units != nullptr ? in.column_units->size() : n, n, me, mi));
    }
    res = SecondOrderCheckResult{};
    Checker(in, res).run();
}

} // namespace hven::detail
