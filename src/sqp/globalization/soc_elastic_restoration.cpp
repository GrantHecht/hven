// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The executable form of the SQP driver's three step-recovery tiers: the
// second-order correction (detail/sqp/globalization/soc.h), the elastic l1
// exact-penalty tier (elastic.h), and the restoration phase's
// feasibility-model wrapper (restoration.h). Every contract, derivation and
// "why" stays in those headers.

// One include, deliberately not the three obvious ones: soc.h and restoration.h
// are NOT self-contained -- their declarations name `NlpEval`, which only
// sqp/sqp_solver.h defines -- and that header includes all three at exactly
// the point after NlpEval where they belong. Including them here directly does
// not work and must not be "restored" by a tidying pass or an
// include-what-you-use run: clang-format sorts `detail/sqp/globalization/...`
// ahead of `detail/sqp/sqp_solver_impl.h`, which would put the three headers BEFORE the
// definition they depend on and fail to compile.
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <hven/core/compiler.h>
#include <hven/core/errors.h>
#include <hven/detail/core/inf_norm.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

using namespace hven::detail;

namespace hven {

QpProblem detail::build_soc_subproblem(const QpProblem &qp, const NlpEval &ev,
                                       const NlpEval &ev_trial, const Vec &p,
                                       const std::vector<bool> &ineq_active) {
    QpProblem soc_qp = qp;
    if (qp.me() > 0) {
        const Vec residual_e = ev_trial.ce - ev.ce - qp.Ae * p;
        soc_qp.be = -ev.ce - residual_e;
    }
    if (qp.mi() > 0) {
        if (static_cast<Index>(ineq_active.size()) != qp.mi()) {
            throw std::invalid_argument(fmt::format(
                "build_soc_subproblem: ineq_active has size {}, expected {} (= qp.mi())",
                ineq_active.size(), qp.mi()));
        }
        const Vec Ai_p = qp.Ai * p;
        Vec bi_soc = qp.bi; // inactive rows keep their rhs; only active rows get the correction
        for (Index j = 0; j < qp.mi(); ++j) {
            if (ineq_active[j]) {
                const double residual_i = ev_trial.ci(j) - ev.ci(j) - Ai_p(j);
                bi_soc(j) = -ev.ci(j) - residual_i;
            }
        }
        soc_qp.bi = std::move(bi_soc);
    }
    return soc_qp;
}

Vec ElasticQp::slacks(const Vec &x_aug) const {
    return x_aug.size() == qp.n() ? Vec(x_aug.tail(ns)) : Vec::Zero(ns);
}

Vec ElasticQp::slack_violations(const Vec &x_aug) const {
    return slacks(x_aug).cwiseProduct(slack_scale);
}

std::optional<ElasticQp::CallerViolation> ElasticQp::caller_violation(const Vec &x_aug) const {
    if (units.eq.size() == 0 && units.ineq.size() == 0) {
        return std::nullopt;
    }
    Vec slack = slack_violations(x_aug);
    for (std::size_t k = 0; k < eq_slack.size(); ++k) {
        if (eq_slack[k] != kNoSlack) {
            slack(eq_slack[k] - n_orig) /= units.eq(static_cast<Index>(k));
        }
    }
    for (std::size_t j = 0; j < ineq_slack.size(); ++j) {
        if (ineq_slack[j] != kNoSlack) {
            slack(ineq_slack[j] - n_orig) /= units.ineq(static_cast<Index>(j));
        }
    }
    CallerViolation v;
    if (slack.size() > 0) {
        v.slack_max = slack.maxCoeff();
        v.slack_sum = slack.lpNorm<1>();
    }
    if (qp.me() > 0) {
        v.residual_sum += (qp.Ae * x_aug - qp.be).cwiseAbs().cwiseQuotient(units.eq).sum();
    }
    if (qp.mi() > 0) {
        v.residual_sum += (qp.Ai * x_aug - qp.bi).cwiseMax(0.0).cwiseQuotient(units.ineq).sum();
    }
    return v;
}

double ElasticQp::largest_slack_unit() const {
    double largest = 0.0;
    for (std::size_t k = 0; k < eq_slack.size() && units.eq.size() > 0; ++k) {
        if (eq_slack[k] != kNoSlack) {
            largest = std::max(largest, units.eq(static_cast<Index>(k)));
        }
    }
    for (std::size_t j = 0; j < ineq_slack.size() && units.ineq.size() > 0; ++j) {
        if (ineq_slack[j] != kNoSlack) {
            largest = std::max(largest, units.ineq(static_cast<Index>(j)));
        }
    }
    return largest > 0.0 ? largest : 1.0;
}

ElasticQp detail::build_elastic_subproblem(const QpProblem &qp, double tr_radius, double rho,
                                           double tol, const CallerRowUnits *units, double cap) {
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();

    ElasticQp e;
    e.n_orig = n;
    e.p_ref = Vec::Zero(n);
    if (units != nullptr && (units->eq.size() > 0 || units->ineq.size() > 0)) {
        if (units->eq.size() != me || units->ineq.size() != mi) {
            throw std::invalid_argument(fmt::format(
                "build_elastic_subproblem: row units of sizes {} and {}, expected {} and {}",
                units->eq.size(), units->ineq.size(), me, mi));
        }
        e.units = *units;
    }
    // From what on row k is relaxed.
    const auto relaxed_from = [&](const Vec &u, Index k) {
        return std::min(cap, u.size() > 0 ? tol * u(k) : tol);
    };

    Vec lo(n), up(n);
    const bool tr = std::isfinite(tr_radius);
    for (Index i = 0; i < n; ++i) {
        e.p_ref(i) = std::min(std::max(0.0, qp.lower(i)), qp.upper(i));
        lo(i) = tr ? std::max(qp.lower(i), e.p_ref(i) - tr_radius) : qp.lower(i);
        up(i) = tr ? std::min(qp.upper(i), e.p_ref(i) + tr_radius) : qp.upper(i);
    }

    // Which rows are violated at p_ref, and by how much.
    const Vec eq_res = me > 0 ? Vec(qp.be - qp.Ae * e.p_ref) : Vec(0);
    const Vec in_res = mi > 0 ? Vec(qp.Ai * e.p_ref - qp.bi) : Vec(0);
    e.eq_slack.assign(static_cast<std::size_t>(me), kNoSlack);
    e.ineq_slack.assign(static_cast<std::size_t>(mi), kNoSlack);
    std::vector<double> scales;
    Index ns = 0;
    for (Index k = 0; k < me; ++k) {
        if (std::abs(eq_res(k)) > relaxed_from(e.units.eq, k)) {
            e.eq_slack[static_cast<std::size_t>(k)] = n + ns++;
            e.violation_l1 += std::abs(eq_res(k));
            scales.push_back(std::max(1.0, std::abs(eq_res(k))));
        }
    }
    for (Index j = 0; j < mi; ++j) {
        if (in_res(j) > relaxed_from(e.units.ineq, j)) {
            e.ineq_slack[static_cast<std::size_t>(j)] = n + ns++;
            e.violation_l1 += in_res(j);
            scales.push_back(std::max(1.0, in_res(j)));
        }
    }
    e.useful_fall = kElasticUsefulShare * std::min(1.0, tr_radius) * e.violation_l1;
    e.ns = ns;
    e.slack_scale = Eigen::Map<const Vec>(scales.data(), ns);
    const Index n2 = n + ns;

    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(qp.H.nonZeros()));
    for (Index i = 0; i < n; ++i) {
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
    }
    e.qp.H = SpMatRM(n2, n2);
    e.qp.H.setFromTriplets(t.begin(), t.end());
    e.qp.H.makeCompressed();

    e.qp.g = Vec::Zero(n2);
    e.qp.g.head(n) = qp.g;
    e.qp.g.tail(ns) = rho * e.slack_scale; // rho * (the VIOLATION), see set_elastic_penalty

    t.clear();
    t.reserve(static_cast<std::size_t>(qp.Ae.nonZeros()) + static_cast<std::size_t>(me));
    for (Index k = 0; k < me; ++k) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(qp.Ae, k); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
        const Index col = e.eq_slack[static_cast<std::size_t>(k)];
        if (col != kNoSlack) {
            const double sigma = e.slack_scale(col - n);
            t.emplace_back(k, col, eq_res(k) > 0.0 ? sigma : -sigma);
        }
    }
    e.qp.Ae = Eigen::SparseMatrix<double, Eigen::RowMajor>(me, n2);
    e.qp.Ae.setFromTriplets(t.begin(), t.end());
    e.qp.Ae.makeCompressed();
    e.qp.be = qp.be;

    t.clear();
    t.reserve(static_cast<std::size_t>(qp.Ai.nonZeros()) + static_cast<std::size_t>(mi));
    for (Index j = 0; j < mi; ++j) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(qp.Ai, j); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
        const Index col = e.ineq_slack[static_cast<std::size_t>(j)];
        if (col != kNoSlack) {
            t.emplace_back(j, col, -e.slack_scale(col - n));
        }
    }
    e.qp.Ai = Eigen::SparseMatrix<double, Eigen::RowMajor>(mi, n2);
    e.qp.Ai.setFromTriplets(t.begin(), t.end());
    e.qp.Ai.makeCompressed();
    e.qp.bi = qp.bi;

    e.qp.infinite_bound = qp.infinite_bound;
    e.qp.lower = Vec::Zero(n2);
    e.qp.upper = Vec::Zero(n2);
    e.qp.lower.head(n) = lo;
    e.qp.upper.head(n) = up;
    // THE SLACK CEILING: violation_l1 IN ACTUAL UNITS, i.e. violation_l1 /
    // sigma_j in the scaled variable, rather than +inf. The relaxation may not
    // leave the linearization MORE violated in total than it already is at
    // p_ref, and it cannot cut off the witness point, whose actual violation
    // |r_j| is at most sum_k |r_k| = violation_l1 by construction. A slack
    // that saturates it reports kAtUpper, which walk_engine.h's is_runaway skips
    // outright ("pinned at a bound: it did not run away").
    for (Index k = 0; k < ns; ++k) {
        e.qp.upper(n + k) = e.violation_l1 / e.slack_scale(k);
    }
    return e;
}

namespace {

constexpr double kEps = std::numeric_limits<double>::epsilon();
constexpr double kHuge = std::numeric_limits<double>::max();

// The size of every row, max(1, sum |a_ij|), rounded up. eps is twice the unit roundoff, which
// covers the rounding of the correction itself, here and below.
Vec row_sizes(const SpMatRM &a) {
    Vec size(a.rows());
    for (Index i = 0; i < a.rows(); ++i) {
        double sum = 0.0;
        Index terms = 0;
        for (SpMatRM::InnerIterator it(a, i); it; ++it) {
            sum += std::abs(it.value());
            ++terms;
        }
        size(i) = std::max(1.0, sum * (1.0 + static_cast<double>(terms + 1) * kEps));
    }
    return size;
}

std::span<const double> span_of(const Vec &v) {
    return {v.data(), static_cast<std::size_t>(v.size())};
}

} // namespace

LeastViolationTest::LeastViolationTest(const ElasticQp &e, double row_tol)
    : e_(e), row_tol_(row_tol), lower_(e.qp.lower), upper_(e.qp.upper), size_e_(row_sizes(e.qp.Ae)),
      size_i_(row_sizes(e.qp.Ai)), terms_(e.qp.n() + e.qp.me() + e.qp.mi() + e.ns + 8) {
    for (Index j = 0; j < e.qp.n(); ++j) {
        // An absent side stays as it is.
        if (std::abs(lower_(j)) < e.qp.infinite_bound) {
            lower_(j) = std::nextafter(lower_(j) - row_tol, -kHuge);
        }
        if (std::abs(upper_(j)) < e.qp.infinite_bound) {
            upper_(j) = std::nextafter(upper_(j) + row_tol, kHuge);
        }
    }
}

double LeastViolationTest::margin(const Vec &y_e, const Vec &y_i) const {
    double sum = 0.0;
    for (Index i = 0; i < y_e.size(); ++i) {
        sum += std::abs(y_e(i)) * size_e_(i);
    }
    for (Index i = 0; i < y_i.size(); ++i) {
        sum += std::max(y_i(i), 0.0) * size_i_(i);
    }
    return row_tol_ * sum * (1.0 + static_cast<double>(terms_) * kEps);
}

std::optional<double> LeastViolationTest::violation_above(const Vec &x) const {
    for (Index j = 0; j < x.size(); ++j) {
        if (!(x(j) >= lower_(j) && x(j) <= upper_(j))) {
            return std::nullopt;
        }
    }
    double sum = 0.0;
    // What a row is missed by, and the rounding of that, bounded by the sizes of its terms.
    const auto add_row = [&](const SpMatRM &a, Index i, double b, double size, bool equality) {
        double r = -b;
        double terms = std::abs(b);
        Index count = 2;
        for (SpMatRM::InnerIterator it(a, i); it; ++it) {
            const double p = it.value() * x(it.col());
            r += p;
            terms += std::abs(p);
            ++count;
        }
        const double rounding = static_cast<double>(count) * kEps * terms;
        const double missed = equality ? std::abs(r) : std::max(r, 0.0);
        if (!(missed <= row_tol_ * size)) {
            return false;
        }
        // An inequality with more room than the rounding is not missed at all.
        if (equality || r + rounding > 0.0) {
            sum += missed + rounding;
        }
        return true;
    };
    for (Index i = 0; i < e_.qp.me(); ++i) {
        if (!add_row(e_.qp.Ae, i, e_.qp.be(i), size_e_(i), true)) {
            return std::nullopt;
        }
    }
    for (Index i = 0; i < e_.qp.mi(); ++i) {
        if (!add_row(e_.qp.Ai, i, e_.qp.bi(i), size_i_(i), false)) {
            return std::nullopt;
        }
    }
    for (Index k = 0; k < e_.ns; ++k) {
        // As the ladder reads it: a slack can lie below 0 by the tolerance.
        sum += std::abs(e_.slack_scale(k) * x(e_.n_orig + k));
    }
    return sum * (1.0 + static_cast<double>(terms_) * kEps);
}

double LeastViolationTest::plain_gap(const Vec &y_e, const Vec &y_i, double w, double t) const {
    Vec price = Vec::Zero(e_.qp.n());
    price.tail(e_.ns) = w * e_.slack_scale;
    double gap = -w * t - margin(y_e, y_i);
    for (Index i = 0; i < e_.qp.me(); ++i) {
        gap -= y_e(i) * e_.qp.be(i);
        for (SpMatRM::InnerIterator it(e_.qp.Ae, i); it; ++it) {
            price(it.col()) += it.value() * y_e(i);
        }
    }
    for (Index i = 0; i < e_.qp.mi(); ++i) {
        if (!(y_i(i) > 0.0)) {
            continue;
        }
        gap -= y_i(i) * e_.qp.bi(i);
        for (SpMatRM::InnerIterator it(e_.qp.Ai, i); it; ++it) {
            price(it.col()) += it.value() * y_i(i);
        }
    }
    for (Index j = 0; j < price.size(); ++j) {
        if (price(j) == 0.0) {
            continue;
        }
        const double side = price(j) > 0.0 ? lower_(j) : upper_(j);
        if (!(std::abs(side) < e_.qp.infinite_bound)) {
            return -kHuge;
        }
        gap += price(j) * side;
    }
    return gap;
}

bool LeastViolationTest::proves_above(const Vec &y_e, const Vec &y_i, double w, double t) {
    const Index mi = e_.qp.mi();
    if (rows_.rows() == 0) {
        rows_ = SpMatRM(mi + 1, e_.qp.n());
        rows_.reserve(e_.qp.Ai.nonZeros() + e_.ns);
        for (Index i = 0; i < mi; ++i) {
            rows_.startVec(i);
            for (SpMatRM::InnerIterator it(e_.qp.Ai, i); it; ++it) {
                rows_.insertBack(i, it.col()) = it.value();
            }
        }
        rows_.startVec(mi);
        for (Index k = 0; k < e_.ns; ++k) {
            rows_.insertBack(mi, e_.n_orig + k) = e_.slack_scale(k);
        }
        rows_.finalize();
    }
    Vec b(mi + 1);
    Vec y(mi + 1);
    b.head(mi) = e_.qp.bi;
    y.head(mi) = y_i;
    b(mi) = t;
    y(mi) = w;
    cert::FarkasInput in;
    in.ae = cert::csr_view(e_.qp.Ae);
    in.be = span_of(e_.qp.be);
    in.ai = cert::csr_view(rows_);
    in.bi = span_of(b);
    in.lower = span_of(lower_);
    in.upper = span_of(upper_);
    in.infinite_bound = e_.qp.infinite_bound;
    in.y_e = span_of(y_e);
    in.y_i = span_of(y);
    in.margin = margin(y_e, y_i);
    return cert::verify_farkas_exact(in).verdict == cert::FarkasVerdict::kCertified;
}

bool LeastViolationTest::proves_least(const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                                      double rho, const Vec &prev_e, const Vec &prev_i,
                                      double prev_rho, double feasibility_tol,
                                      ElasticStopCounts &counts) {
    ++counts.asked;
    const std::optional<double> v = violation_above(x);
    if (!v) {
        return false;
    }
    double e = std::max(kElasticLeastTolFraction * feasibility_tol, kElasticLeastRel * *v);
    if (e_.violation_l1 - *v <= e_.useful_fall) {
        e = std::min(e, e_.useful_fall);
    }
    // Not below the tolerance: a step with a violation of at most that would close the relaxation.
    const double t = std::max(std::nextafter(*v - e, kHuge), feasibility_tol);
    struct Candidate {
        Vec y_e, y_i;
        double w = 0.0;
        double gap = 0.0; // per unit of w: how far the plain bound lies above t
    };
    std::vector<Candidate> candidates;
    const auto add = [&](Vec y_e, Vec y_i, double w) {
        const double gap = plain_gap(y_e, y_i, w, t);
        if (gap > 0.0) {
            candidates.push_back({std::move(y_e), std::move(y_i), w, gap / w});
        }
    };
    add(lambda_e, lambda_i, rho);
    if (prev_rho > 0.0) {
        add(lambda_e - prev_e, lambda_i - prev_i, rho - prev_rho);
    }
    if (candidates.size() == 2 && candidates[1].gap > candidates[0].gap) {
        std::swap(candidates[0], candidates[1]);
    }
    for (const Candidate &c : candidates) {
        ++counts.exact;
        if (proves_above(c.y_e, c.y_i, c.w, t)) {
            ++counts.stops;
            return true;
        }
    }
    return false;
}

kernel::KernelStart detail::widen_start(const ElasticQp &e, const QpProblem &qp,
                                        const kernel::KernelStart &failed, double row_limit) {
    const auto n = static_cast<std::size_t>(e.n_orig);
    const auto ns = static_cast<std::size_t>(e.ns);
    const auto me = static_cast<std::size_t>(qp.me());
    kernel::KernelStart out = failed;
    auto &[state, side] = out.labels;
    if (failed.x.size() != n || state.size() != n + me + e.ineq_slack.size() ||
        side.size() != state.size()) {
        return {};
    }
    const auto after = static_cast<std::ptrdiff_t>(n);
    out.x.resize(n + ns, 0.0);
    state.insert(state.begin() + after, ns, kernel::LabelState::kNonbasic);
    side.insert(side.begin() + after, ns, kernel::NonbasicSide::kLower);
    // `label` is that of the row, `missing` b - a'x, `entry` the slack's in the row.
    const auto place = [&](std::size_t label, Index col, double missing, double entry,
                           kernel::NonbasicSide at) {
        const auto slack = static_cast<std::size_t>(col);
        if (!(std::abs(missing) > row_limit) || !(missing / entry > 0.0)) {
            return;
        }
        out.x[slack] = std::min(missing / entry, e.qp.upper(col));
        const bool basic = state[label] == kernel::LabelState::kBasic;
        state[slack] = basic ? kernel::LabelState::kBasic : kernel::LabelState::kSuperbasic;
        if (basic) {
            state[label] = kernel::LabelState::kNonbasic;
            side[label] = at;
        }
    };
    const Eigen::Map<const Vec> x(failed.x.data(), e.n_orig);
    const Vec eq = qp.be - qp.Ae * x;
    const Vec ineq = qp.bi - qp.Ai * x;
    for (std::size_t k = 0; k < me; ++k) {
        const auto row = static_cast<Index>(k);
        if (const Index col = e.eq_slack[k]; col != kNoSlack) {
            place(n + ns + k, col, eq(row), e.qp.Ae.coeff(row, col), kernel::NonbasicSide::kLower);
        }
    }
    for (std::size_t k = 0; k < e.ineq_slack.size(); ++k) {
        const auto row = static_cast<Index>(k);
        if (const Index col = e.ineq_slack[k]; col != kNoSlack) {
            place(n + ns + me + k, col, ineq(row), e.qp.Ai.coeff(row, col),
                  kernel::NonbasicSide::kUpper);
        }
    }
    return out;
}

QpSolution detail::elastic_seed(const ElasticQp &e, const QpSolution &failed) {
    const Index n2 = e.qp.n();
    QpSolution s;
    s.status = QpStatus::kOptimal;
    s.x = Vec::Zero(n2);
    s.bound_state.assign(static_cast<std::size_t>(n2), BoundState::kFree);
    if (static_cast<Index>(failed.bound_state.size()) == e.n_orig) {
        for (Index i = 0; i < e.n_orig; ++i) {
            s.bound_state[static_cast<std::size_t>(i)] =
                failed.bound_state[static_cast<std::size_t>(i)];
        }
    }
    s.ineq_active = static_cast<Index>(failed.ineq_active.size()) == e.qp.mi()
                        ? failed.ineq_active
                        : std::vector<bool>(static_cast<std::size_t>(e.qp.mi()), false);
    return s;
}

void detail::place_elastic_seed_at_witness(const ElasticQp &e, const QpProblem &qp,
                                           QpSolution &seed) {
    const Index n = e.n_orig;
    const Index n2 = e.qp.n();
    if (seed.x.size() != n2 || static_cast<Index>(seed.bound_state.size()) != n2 || qp.n() != n) {
        return;
    }
    // The residuals build_elastic_subproblem relaxed, re-measured at the same point.
    const Vec eq_res = qp.me() > 0 ? Vec(qp.be - qp.Ae * e.p_ref) : Vec(0);
    const Vec in_res = qp.mi() > 0 ? Vec(qp.Ai * e.p_ref - qp.bi) : Vec(0);
    seed.x.head(n) = e.p_ref;
    seed.x.tail(n2 - n).setZero();
    for (Index k = 0; k < qp.me(); ++k) {
        const Index col = e.eq_slack[static_cast<std::size_t>(k)];
        if (col != kNoSlack) {
            seed.x(col) = std::abs(eq_res(k)) / e.slack_scale(col - n);
        }
    }
    for (Index j = 0; j < qp.mi(); ++j) {
        const Index col = e.ineq_slack[static_cast<std::size_t>(j)];
        if (col != kNoSlack) {
            seed.x(col) = in_res(j) / e.slack_scale(col - n);
        }
    }
    for (Index i = 0; i < n2; ++i) {
        BoundState &bs = seed.bound_state[static_cast<std::size_t>(i)];
        const bool keep = (bs == BoundState::kAtLower && e.qp.lower(i) == seed.x(i)) ||
                          (bs == BoundState::kAtUpper && e.qp.upper(i) == seed.x(i));
        if ((bs == BoundState::kAtLower || bs == BoundState::kAtUpper) && !keep) {
            bs = BoundState::kFree;
        }
    }
}

QpSolution detail::elastic_project(const ElasticQp &e, const QpProblem &qp, const QpSolution &aug,
                                   bool carry_multipliers) {
    const Index n = e.n_orig;
    QpSolution out;
    out.status = aug.status;
    out.counters = aug.counters;
    // The rung answer's report, verbatim: it describes the ELASTIC QP (the row's `elastic` flag
    // says so). Reporting only.
    out.second_order = aug.second_order;
    out.x = aug.x.size() >= n ? Vec(aug.x.head(n)) : Vec::Zero(n);
    // z IS QUARANTINED WITH THE MULTIPLIERS, not carried independently: a
    // bound price at index i is the stationarity residual there, so it is
    // contaminated by exactly the same rho the row multipliers are (see the
    // carry_multipliers handling of lambda_e/lambda_i below). SqpSolver never
    // reads QpSolution::z -- it reports the MODEL-implied bound multiplier
    // instead -- so this changes nothing today; it removes a trap for the
    // next reader.
    out.z = carry_multipliers && aug.z.size() >= n ? Vec(aug.z.head(n)) : Vec::Zero(n);
    out.lambda_e =
        carry_multipliers && aug.lambda_e.size() == qp.me() ? aug.lambda_e : Vec::Zero(qp.me());
    out.lambda_i =
        carry_multipliers && aug.lambda_i.size() == qp.mi() ? aug.lambda_i : Vec::Zero(qp.mi());
    out.ineq_active = static_cast<Index>(aug.ineq_active.size()) == qp.mi()
                          ? aug.ineq_active
                          : std::vector<bool>(static_cast<std::size_t>(qp.mi()), false);
    out.bound_state.assign(static_cast<std::size_t>(n), BoundState::kFree);
    out.tr_active.assign(static_cast<std::size_t>(n), false);
    if (static_cast<Index>(aug.bound_state.size()) < n) {
        return out;
    }
    for (Index i = 0; i < n; ++i) {
        const auto si = static_cast<std::size_t>(i);
        const BoundState st = aug.bound_state[si];
        const bool tr = (st == BoundState::kAtLower && e.qp.lower(i) > qp.lower(i)) ||
                        (st == BoundState::kAtUpper && e.qp.upper(i) < qp.upper(i));
        out.tr_active[si] = tr;
        out.bound_state[si] = tr ? BoundState::kFree : st;
        if (tr) {
            out.z(i) = 0.0;
        }
    }
    return out;
}

RestorationModel::RestorationModel(const NlpModel &model, const Vec &x_entry, const NlpEval &ev)
    : RestorationModel(model, x_entry, ev, x_entry, 0.0) {}

RestorationModel::RestorationModel(const NlpModel &model, const Vec &x_entry, const NlpEval &ev,
                                   const Vec &x_centre, double proximity)
    : RestorationModel(model, x_entry, ev, x_centre, proximity, false) {}

RestorationModel::RestorationModel(const NlpModel &model, const Vec &x_entry, const NlpEval &ev,
                                   const Vec &x_centre, double proximity,
                                   bool regularized_curvature, double infinite_bound)
    : model_(model), nx_(model.n()), me_(model.me()), mi_(model.mi()),
      regularized_(regularized_curvature) {
    if (x_entry.size() != nx_) {
        throw std::invalid_argument(
            fmt::format("RestorationModel: x_entry has size {}, expected {} (= model.n())",
                        x_entry.size(), nx_));
    }
    // THE PROXIMITY TERM'S VALIDATION IS AT THIS BOUNDARY TOO, not only at
    // SqpOptions::validate: this wrapper is constructible by anyone holding an
    // NlpModel, and a centre of the wrong length or a negative/non-finite
    // weight would otherwise be discovered as an Eigen assert in Debug and as
    // nothing at all in Release (CLAUDE.md section 4).
    if (!(proximity >= 0.0) || !std::isfinite(proximity)) {
        throw std::invalid_argument(
            fmt::format("RestorationModel: proximity ({}) must be a finite value >= 0 (0 = OFF, "
                        "the shipped state)",
                        proximity));
    }
    if (proximity > 0.0 && x_centre.size() != nx_) {
        throw std::invalid_argument(
            fmt::format("RestorationModel: x_centre has size {}, expected {} (= model.n()); it is "
                        "the requesting iterate the proximity term is centred on",
                        x_centre.size(), nx_));
    }
    if (!(infinite_bound > 0.0)) {
        throw std::invalid_argument(
            fmt::format("RestorationModel: infinite_bound ({}) must be > 0 (kInfinity is legal)",
                        infinite_bound));
    }
    n_ = nx_ + 2 * me_ + mi_;

    // THE MODEL'S BOX AS THE ENGINE READS IT, for the two clamps below:
    // through the absent-bound rule at the parent bridge's threshold, so a bound
    // absent to the engine never clamps the centre or the start. The wrapper's
    // own box repeats the model's as declared, like every NlpModel box; the
    // sub-solve's bridge reads it under the same threshold.
    Vec box_lower = model.lower();
    Vec box_upper = model.upper();
    detail::normalize_bounds(box_lower, infinite_bound);
    detail::normalize_bounds(box_upper, infinite_bound);

    // COMPUTED ONCE, FROM DATA ALREADY IN HAND, and only when the term is on:
    // at the shipped OFF nothing is stored and nothing is copied. d_i =
    // min(1, 1/|x_{k,i}|) is the interior-point engine's own per-coordinate
    // scaling (detail/ipm/globalization/proximal_restoration.h): a coordinate with
    // |x_{k,i}| <= 1 is unscaled, a larger one shrinks in proportion to the
    // centre's magnitude so the proximal curvature stays bounded near a large
    // centre, and |x_{k,i}| == 0 takes the first branch without a division.
    if (proximity > 0.0) {
        zeta_ = proximity;
        // THE CENTRE IS CLAMPED INTO THE BOX, like the start
        // below: a term pulling x toward an out-of-box point would pull it out.
        centre_ = x_centre.cwiseMax(box_lower).cwiseMin(box_upper);
        d_ = Vec::Ones(nx_);
        for (Index i = 0; i < nx_; ++i) {
            const double a = std::abs(centre_(i));
            d_(i) = a > 1.0 ? 1.0 / a : 1.0;
        }
    }

    sigma_e_ = Vec::Ones(me_);
    for (Index k = 0; k < me_; ++k) {
        double row_max = 0.0;
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(ev.Je, k); it; ++it) {
            row_max = std::max(row_max, std::abs(it.value()));
        }
        sigma_e_(k) = std::max(1.0, row_max);
    }
    sigma_i_ = Vec::Ones(mi_);
    for (Index j = 0; j < mi_; ++j) {
        double row_max = 0.0;
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(ev.Ji, j); it; ++it) {
            row_max = std::max(row_max, std::abs(it.value()));
        }
        sigma_i_(j) = std::max(1.0, row_max);
    }

    lower_ = Vec::Zero(n_);
    upper_ = Vec::Constant(n_, kRestorationSlackBound);
    lower_.head(nx_) = model.lower();
    upper_.head(nx_) = model.upper();

    // THE START POINT IS FEASIBLE FOR THIS WRAPPER BY CONSTRUCTION, with
    // objective exactly h(x_start): put each row's whole violation into
    // the slack that absorbs it, in that slack's own units.
    //
    // x_start IS x_entry CLAMPED INTO THE BOX. An
    // out-of-box entry (YORKNET's CUTEst x0, 40 components) made the
    // sub-solve's first QP box-infeasible. Only then are the rows re-evaluated,
    // once, at the clamped point; the sigmas stay the entry's. An in-box entry
    // takes the original arithmetic, with no model call.
    const Vec &lo = box_lower;
    const Vec &up = box_upper;
    for (Index i = 0; i < nx_; ++i) {
        if (x_entry(i) < lo(i) || x_entry(i) > up(i)) {
            ++start_clamps_;
        }
    }
    start_ = Vec::Zero(n_);
    Vec ce_start, ci_start;
    if (start_clamps_ > 0) {
        start_.head(nx_) = x_entry.cwiseMax(lo).cwiseMin(up);
        const Vec xs = start_.head(nx_);
        // A model that cannot be evaluated at its own bound -- it throws EvaluationError
        // there, or a row is not finite -- keeps the entry: the
        // sub-solve refuses a non-finite start by throwing, and the entry's rows
        // are finite (the driver requests restoration only from a measured point).
        bool evaluable = true;
        try {
            if (me_ > 0) {
                model.eval_ce_in_place(xs, ce_start);
            }
            if (mi_ > 0) {
                model.eval_ci_in_place(xs, ci_start);
            }
            evaluable = ce_start.allFinite() && ci_start.allFinite();
        } catch (const EvaluationError &) {
            evaluable = false;
        }
        if (!evaluable) {
            start_clamps_ = 0;
            start_.head(nx_) = x_entry;
        }
    } else {
        start_.head(nx_) = x_entry;
    }
    const Vec &ce = start_clamps_ > 0 ? ce_start : ev.ce;
    const Vec &ci = start_clamps_ > 0 ? ci_start : ev.ci;
    if (ce.size() != me_ || ci.size() != mi_) {
        throw std::invalid_argument(
            fmt::format("RestorationModel: the start point's rows are {} / {}, expected {} / {}",
                        ce.size(), ci.size(), me_, mi_));
    }
    for (Index k = 0; k < me_; ++k) {
        const double c = ce(k);
        start_(nx_ + k) = std::max(0.0, -c) / sigma_e_(k);      // sp
        start_(nx_ + me_ + k) = std::max(0.0, c) / sigma_e_(k); // sm
    }
    for (Index j = 0; j < mi_; ++j) {
        start_(nx_ + 2 * me_ + j) = std::max(0.0, ci(j)) / sigma_i_(j); // si
    }
    // THE REGULARIZED CURVATURE'S SCALING: the proximity term's own d
    // when that term is on, else the same rule read at the start point -- a
    // coordinate with |x_i| <= 1 unscaled, a larger one in proportion, so the model
    // curvature is in the variable's own units. Computed once, O(n), no model call.
    if (regularized_ && zeta_ == 0.0) {
        d_ = Vec::Ones(nx_);
        for (Index i = 0; i < nx_; ++i) {
            const double a = std::abs(start_(i));
            d_(i) = a > 1.0 ? 1.0 / a : 1.0;
        }
    }
}

Index RestorationModel::start_clamps() const { return start_clamps_; }

Index RestorationModel::n() const { return n_; }

Index RestorationModel::me() const { return me_; }

Index RestorationModel::mi() const { return mi_; }

Vec RestorationModel::original_x(const Vec &y) const {
    return y.size() >= nx_ ? Vec(y.head(nx_)) : Vec::Zero(nx_);
}

StepVerdict RestorationViolationStrategy::judge(const StepContext &ctx) {
    last_cause_ = RejectCause::kNone;
    if (!std::isfinite(ctx.f_old) || !std::isfinite(ctx.f_new) || !std::isfinite(ctx.pred_df)) {
        last_cause_ = RejectCause::kNonFinite;
        return StepVerdict::kReject;
    }
    const double fall = ctx.f_old - ctx.f_new;
    // fall > 0 too: kFunnelSigma * pred_df can round to 0.
    if (ctx.pred_df > 0.0 && fall > 0.0 && fall >= kFunnelSigma * ctx.pred_df) {
        return StepVerdict::kAcceptObjectiveStep;
    }
    last_cause_ = RejectCause::kArmijo;
    return StepVerdict::kReject;
}

double RestorationModel::original_violation_l1(const Vec &y, const Vec &ce, const Vec &ci) const {
    if (y.size() != n_ || ce.size() != me_ || ci.size() != mi_) {
        throw std::invalid_argument(fmt::format(
            "RestorationModel::original_violation_l1: sizes (y {}, ce {}, ci {}) are not the "
            "wrapper's ({}, {}, {})",
            y.size(), ce.size(), ci.size(), n_, me_, mi_));
    }
    double h = 0.0;
    for (Index k = 0; k < me_; ++k) {
        h += std::abs(ce(k) - sigma_e_(k) * (y(nx_ + k) - y(nx_ + me_ + k)));
    }
    for (Index j = 0; j < mi_; ++j) {
        const double c = ci(j) + sigma_i_(j) * y(nx_ + 2 * me_ + j);
        // std::max would drop a NaN row; the comparison keeps it.
        h += c > 0.0 ? c : (std::isnan(c) ? c : 0.0);
    }
    return h;
}

void RestorationModel::reset_slacks(Vec &y, const Vec &ce, const Vec &ci) const {
    if (y.size() != n_ || ce.size() != me_ || ci.size() != mi_) {
        throw std::invalid_argument(
            fmt::format("RestorationModel::reset_slacks: sizes (y {}, ce {}, ci {}) are not the "
                        "wrapper's ({}, {}, {})",
                        y.size(), ce.size(), ci.size(), n_, me_, mi_));
    }
    if (!ce.allFinite() || !ci.allFinite()) {
        throw std::invalid_argument(
            "RestorationModel::reset_slacks: a row value is not finite; there are no closed-form "
            "slacks for a point whose rows are not measured");
    }
    // The parent rows read back out of the wrapper's: cE = ce - sigmaE (sp - sm), cI = ci + sigmaI
    // si (original_violation_l1's identities), then the start point's construction.
    for (Index k = 0; k < me_; ++k) {
        const double c = ce(k) - sigma_e_(k) * (y(nx_ + k) - y(nx_ + me_ + k));
        y(nx_ + k) = std::max(0.0, -c) / sigma_e_(k);      // sp
        y(nx_ + me_ + k) = std::max(0.0, c) / sigma_e_(k); // sm
    }
    for (Index j = 0; j < mi_; ++j) {
        const double c = ci(j) + sigma_i_(j) * y(nx_ + 2 * me_ + j);
        y(nx_ + 2 * me_ + j) = std::max(0.0, c) / sigma_i_(j); // si
    }
}

const Vec &RestorationModel::slack_scale_e() const { return sigma_e_; }

const Vec &RestorationModel::slack_scale_i() const { return sigma_i_; }

Vec RestorationModel::bound_activity_tolerance(double tol) const {
    Vec t = Vec::Constant(n_, tol);
    for (Index k = 0; k < me_; ++k) {
        t(nx_ + k) = tol / sigma_e_(k);       // sp
        t(nx_ + me_ + k) = tol / sigma_e_(k); // sm
    }
    for (Index j = 0; j < mi_; ++j) {
        t(nx_ + 2 * me_ + j) = tol / sigma_i_(j); // si
    }
    return t;
}

double RestorationModel::proximity() const { return zeta_; }

bool RestorationModel::regularized_curvature() const { return regularized_; }

Index RestorationModel::curvature_residual_evals() const { return curvature_evals_; }

namespace {

// The memo's lookup: an exact match on the point (the driver evaluates the
// Hessian at a point whose rows it has just evaluated), never an approximate one.
const double *memo_lookup(const Vec &x, const auto &memo) {
    for (const auto &m : memo) {
        if (m.valid && m.x.size() == x.size() && m.x == x) {
            return &m.value;
        }
    }
    return nullptr;
}

} // namespace

double RestorationModel::curvature_violation(const Vec &x) const {
    double h = 0.0;
    // ONE values query per point, however many row blocks it had to read (the
    // evals_values convention: a model query is a point, not a block).
    bool queried = false;
    if (me_ > 0) {
        if (const double *v = memo_lookup(x, memo_e_)) {
            h += *v;
        } else {
            Vec c;
            model_.eval_ce_in_place(x, c);
            queried = true;
            h += c.lpNorm<1>();
        }
    }
    if (mi_ > 0) {
        if (const double *v = memo_lookup(x, memo_i_)) {
            h += *v;
        } else {
            Vec c;
            model_.eval_ci_in_place(x, c);
            queried = true;
            h += c.cwiseMax(0.0).sum();
        }
    }
    if (queried) {
        ++curvature_evals_;
    }
    return h;
}

double RestorationModel::eval_f(const Vec &y) const {
    double s = 0.0;
    for (Index k = 0; k < me_; ++k) {
        s += sigma_e_(k) * (y(nx_ + k) + y(nx_ + me_ + k));
    }
    for (Index j = 0; j < mi_; ++j) {
        s += sigma_i_(j) * y(nx_ + 2 * me_ + j);
    }
    // THE PROXIMITY TERM, BRANCHED OUT AT OFF (class note): at zeta == 0 this
    // function is the linear violation sum that has always shipped, to the byte.
    if (zeta_ > 0.0) {
        double p = 0.0;
        for (Index i = 0; i < nx_; ++i) {
            const double t = d_(i) * (y(i) - centre_(i));
            p += t * t;
        }
        s += 0.5 * zeta_ * p;
    }
    return s;
}

Vec RestorationModel::eval_grad(const Vec &y) const {
    Vec g = Vec::Zero(n_);
    g.segment(nx_, me_) = sigma_e_;
    g.segment(nx_ + me_, me_) = sigma_e_;
    g.segment(nx_ + 2 * me_, mi_) = sigma_i_;
    // AND ITS GRADIENT, on the x-block alone -- the slacks enter the term not at
    // all, so their coefficients above are untouched at every weight. At
    // zeta == 0 the x-block stays the structural zero the class note's
    // stationarity argument rests on, and `y` is not read.
    if (zeta_ > 0.0) {
        for (Index i = 0; i < nx_; ++i) {
            g(i) = zeta_ * d_(i) * d_(i) * (y(i) - centre_(i));
        }
    }
    return g;
}

Vec RestorationModel::eval_ce(const Vec &y) const {
    if (me_ == 0) {
        return Vec(0);
    }
    Vec c;
    const Vec x = original_x(y);
    model_.eval_ce_in_place(x, c);
    if (regularized_) {
        ViolationMemo &m = memo_e_[memo_e_next_];
        memo_e_next_ = 1 - memo_e_next_;
        m.x = x;
        m.value = c.lpNorm<1>();
        m.valid = true;
    }
    for (Index k = 0; k < me_; ++k) {
        c(k) += sigma_e_(k) * (y(nx_ + k) - y(nx_ + me_ + k));
    }
    return c;
}

Vec RestorationModel::eval_ci(const Vec &y) const {
    if (mi_ == 0) {
        return Vec(0);
    }
    Vec c;
    const Vec x = original_x(y);
    model_.eval_ci_in_place(x, c);
    if (regularized_) {
        ViolationMemo &m = memo_i_[memo_i_next_];
        memo_i_next_ = 1 - memo_i_next_;
        m.x = x;
        m.value = c.cwiseMax(0.0).sum();
        m.valid = true;
    }
    for (Index j = 0; j < mi_; ++j) {
        c(j) -= sigma_i_(j) * y(nx_ + 2 * me_ + j);
    }
    return c;
}

SpMatRM RestorationModel::eval_hess(const Vec &y, double obj_scale, const Vec &lambda_e,
                                    const Vec &lambda_i) const {
    if (regularized_) {
        // THE REGULARIZED CURVATURE (header note): the x-block diagonal, emitted for
        // every original coordinate at every call (the pattern invariance), with the
        // proximity term's exact curvature summed in when that term is on.
        const double mu = std::min(1.0, curvature_violation(original_x(y)));
        // mu is not weighted by obj_scale: it models h's curvature, not the objective's,
        // and the phase's sub-solve runs unscaled (row_scaling = false), so no factor is owed.
        return regularized_hess(zeta_ > 0.0 ? mu + obj_scale * zeta_ : mu);
    }
    SpMatRM inner;
    model_.eval_hess_in_place(original_x(y), 0.0, lambda_e, lambda_i, inner);
    return augment_hess(inner, obj_scale);
}

SpMatRM RestorationModel::regularized_hess(double weight) const {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(nx_));
    for (Index i = 0; i < nx_; ++i) {
        t.emplace_back(i, i, weight * d_(i) * d_(i));
    }
    SpMatRM H(n_, n_);
    H.setFromTriplets(t.begin(), t.end());
    H.makeCompressed();
    return H;
}

SpMatRM RestorationModel::augment_hess(const SpMatRM &inner, double obj_scale) const {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(inner.nonZeros()) +
              (zeta_ > 0.0 ? static_cast<std::size_t>(nx_) : std::size_t{0}));
    for (Index i = 0; i < nx_; ++i) {
        for (SpMatRM::InnerIterator it(inner, i); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
    }
    // THE PROXIMITY TERM'S OWN CURVATURE, and it is the ONE thing on this
    // wrapper that `obj_scale` reaches (header note). Emitted for EVERY original
    // coordinate whenever the term is on -- never skipped on a zero value or a
    // zero obj_scale -- because nlp_model.h's STRUCTURAL PATTERN INVARIANCE
    // precondition makes the pattern a property of the model and not of the
    // arguments. setFromTriplets SUMS duplicates, so a diagonal entry the inner
    // model already emitted is added to rather than replaced.
    if (zeta_ > 0.0) {
        for (Index i = 0; i < nx_; ++i) {
            t.emplace_back(i, i, obj_scale * zeta_ * d_(i) * d_(i));
        }
    }
    SpMatRM H(n_, n_);
    H.setFromTriplets(t.begin(), t.end());
    H.makeCompressed();
    return H;
}

Eigen::SparseMatrix<double, Eigen::RowMajor> RestorationModel::eval_jac_e(const Vec &y) const {
    if (me_ == 0) {
        return SpMatRM(me_, n_);
    }
    SpMatRM Je;
    model_.eval_jac_e_in_place(original_x(y), Je);
    return augment_jac_e(Je);
}

SpMatRM RestorationModel::augment_jac_e(const SpMatRM &Je) const {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(Je.nonZeros() + 2 * me_));
    for (Index k = 0; k < me_; ++k) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(Je, k); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
        t.emplace_back(k, nx_ + k, sigma_e_(k));
        t.emplace_back(k, nx_ + me_ + k, -sigma_e_(k));
    }
    SpMatRM J(me_, n_);
    J.setFromTriplets(t.begin(), t.end());
    J.makeCompressed();
    return J;
}

Eigen::SparseMatrix<double, Eigen::RowMajor> RestorationModel::eval_jac_i(const Vec &y) const {
    if (mi_ == 0) {
        return SpMatRM(mi_, n_);
    }
    SpMatRM Ji;
    model_.eval_jac_i_in_place(original_x(y), Ji);
    return augment_jac_i(Ji);
}

SpMatRM RestorationModel::augment_jac_i(const SpMatRM &Ji) const {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(Ji.nonZeros() + mi_));
    for (Index j = 0; j < mi_; ++j) {
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(Ji, j); it; ++it) {
            t.emplace_back(it.row(), it.col(), it.value());
        }
        t.emplace_back(j, nx_ + 2 * me_ + j, -sigma_i_(j));
    }
    SpMatRM J(mi_, n_);
    J.setFromTriplets(t.begin(), t.end());
    J.makeCompressed();
    return J;
}

bool RestorationModel::declared_patterns(SpMatRM &jac_e, SpMatRM &jac_i, SpMatRM &hess) const {
    SpMatRM inner_jac_e, inner_jac_i, inner_hess;
    if (!model_.declared_patterns(inner_jac_e, inner_jac_i, inner_hess)) {
        return false;
    }
    if (!model_.has_hessian()) {
        inner_hess = SpMatRM(nx_, nx_); // the model need not have sized it
    }
    augment_patterns(inner_hess, inner_jac_e, inner_jac_i, hess, jac_e, jac_i);
    return true;
}

void RestorationModel::augment_patterns(const SpMatRM &inner_hess, const SpMatRM &inner_jac_e,
                                        const SpMatRM &inner_jac_i, SpMatRM &hess, SpMatRM &jac_e,
                                        SpMatRM &jac_i) const {
    hess = regularized_ ? regularized_hess(1.0) : augment_hess(inner_hess, 1.0);
    jac_e = augment_jac_e(inner_jac_e);
    jac_i = augment_jac_i(inner_jac_i);
}

const Vec &RestorationModel::lower() const { return lower_; }

const Vec &RestorationModel::upper() const { return upper_; }

Vec RestorationModel::start_point() const { return start_; }

// COMPUTED, NOT INFERRED, AND THAT IS THE WHOLE POINT OF THIS FUNCTION. The
// first implementation gated the certificate on
// `||grad P||_inf` instead, on the identity that the two coincide at an EXACTLY
// stationary point of the wrapper. A sub-solve returns kOptimal at a FINITE
// tolerance, so what it delivers is `grad P + J^T lambda - z = e` with
// `||e||_inf <= kkt_tol`, and the quantity the certificate needs is
// `e - grad P`: bounding `||grad P||_inf` bounds it only by `2*kkt_tol`, and
// the two terms can reinforce, so a point whose true residual is ABOVE
// tolerance could be certified. A certificate that can be false is not a
// certificate. The header states the rule; the design page's section 3.4 states
// why the correction the first draft proposed is refused.
//
// It is the quantity tests/sqp/test_sqp_restoration.cpp's `check_certificate`
// recomputes from the model, which is what makes that helper an independent
// oracle rather than a restatement.
double detail::subgradient_certificate_residual_inf(const NlpEval &ev, const Vec &lambda_e,
                                                    const Vec &lambda_i, const Vec &z) {
    Vec r = -z;
    if (ev.Je.rows() > 0) {
        r += ev.Je.transpose() * lambda_e;
    }
    if (ev.Ji.rows() > 0) {
        r += ev.Ji.transpose() * lambda_i;
    }
    return detail::nan_sticky_inf_norm(r);
}

} // namespace hven
