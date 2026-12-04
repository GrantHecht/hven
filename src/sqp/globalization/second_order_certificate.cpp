// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// second_order_certificate.cpp -- the restoration certificate's second-order check
// (detail/sqp/globalization/second_order_certificate.h, whose note is the argument).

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

#include <hven/detail/sqp/globalization/second_order_certificate.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::detail {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kEpsD = std::numeric_limits<double>::epsilon();

/// The (2,2) block of both KKT matrices: -delta I on unit-normalized rows. Small next to
/// every nonzero singular value of a unit-row block that is not itself near-dependent, and
/// it gives a dependent row one negative eigenvalue, so n_neg - |A| stays the reduced count.
constexpr double kKktDelta = 1e-10;

/// A held-out weak row w (oriented: w.d <= 0 is its allowed side) is violated by a unit d
/// when w.d exceeds this.
constexpr double kWeakSideTol = 1e-8;

/// The CG residual is converged (no negative curvature from this start) at this fraction of
/// its initial norm.
constexpr double kCgRelTol = 1e-12;

/// The Armijo-like fraction of the predicted second-order decrease a doubled step keeps.
constexpr double kExpandFraction = 1e-4;
/// The locality probe must realise at least this fraction of its predicted decrease.
constexpr double kProbeRealised = 0.25;
/// Doublings of the probe step, and the step cap in units of 1 + ||x||inf.
constexpr int kMaxDoublings = 40;
constexpr double kStepCapFactor = 1e2;

// A deterministic uniform value in [-1, 1] of (i, j): splitmix64, identical on every
// platform and standard library (equality_basis.cpp's generator, the same constants).
double hash_uniform(std::uint64_t i, std::uint64_t j) {
    std::uint64_t z = i * 0x9E3779B97F4A7C15ULL + j + 0x632BE59BD9B4E019ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return static_cast<double>(z >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

/// A row of the face, unit 2-norm, as (column, value) pairs.
using SparseRow = std::vector<std::pair<Index, double>>;

double dot(const SparseRow &r, const Vec &d) {
    double s = 0.0;
    for (const auto &[c, v] : r) {
        s += v * d(c);
    }
    return s;
}

/// Row r of J, unit-normalized; empty when the row is zero (it constrains nothing).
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

SparseRow unit_coordinate(Index i, double sign) { return {{i, sign}}; }

/// Clean factorization evidence (the equality basis's rule): kOk, observed inertia, no
/// zero class, no perturbed pivot where the backend counts them.
bool clean(const linear::FactorizeOutcome &out, Index dim) {
    const linear::InertiaEvidence &in = out.inertia;
    return out.status == linear::FactorizeOutcome::Status::kOk &&
           in.state == linear::InertiaEvidence::State::kObserved && in.positive >= 0 &&
           in.negative >= 0 && in.positive + in.negative == dim && in.zero == 0 &&
           (!in.perturbed_pivots.has_value() || *in.perturbed_pivots == 0);
}

/// [D + diag_shift I, A'; A, -delta I], upper triangle, D = the upper triangle of @p Hu
/// times @p h_scale (empty Hu: D = 0).
SpMatRM kkt_upper(const SpMatRM *Hu, double h_scale, double diag_shift,
                  const std::vector<const SparseRow *> &rows, Index n) {
    const Index m = static_cast<Index>(rows.size());
    std::vector<Eigen::Triplet<double, Index>> t;
    for (Index i = 0; i < n; ++i) {
        t.emplace_back(i, i, diag_shift);
    }
    if (Hu != nullptr) {
        for (Index r = 0; r < Hu->outerSize(); ++r) {
            for (SpMatRM::InnerIterator it(*Hu, r); it; ++it) {
                if (it.col() >= r) {
                    t.emplace_back(r, it.col(), it.value() * h_scale);
                }
            }
        }
    }
    for (Index r = 0; r < m; ++r) {
        for (const auto &[c, v] : *rows[static_cast<std::size_t>(r)]) {
            t.emplace_back(c, n + r, v);
        }
        t.emplace_back(n + r, n + r, -kKktDelta);
    }
    SpMatRM K(n + m, n + m);
    K.setFromTriplets(t.begin(), t.end());
    K.makeCompressed();
    return K;
}

/// The Hessian of the restoration Lagrangian's x-block, sum_k m_k grad^2 c_k, as an
/// operator: the assembled upper triangle, or forward differences of J(x)'m.
class HessianOperator {
  public:
    HessianOperator(const NlpModel &model, const Vec &x, const Vec &m_e, const Vec &m_i,
                    const SpMatRM &Je, const SpMatRM &Ji, bool exact, SecondOrderCheckResult &res)
        : model_(model), x_(x), m_e_(m_e), m_i_(m_i), exact_(exact), res_(res) {
        if (exact_) {
            model_.eval_hess_in_place(x_, 0.0, m_e_, m_i_, H_);
            ++res_.hessian_evals;
            scale_ = 0.0;
            for (Index k = 0; k < H_.nonZeros(); ++k) {
                scale_ = std::max(scale_, std::abs(H_.valuePtr()[k]));
            }
            if (!std::isfinite(scale_)) {
                throw std::runtime_error("non-finite Hessian");
            }
        } else {
            g0_ = Vec::Zero(x_.size());
            if (Je.rows() > 0) {
                g0_ += Je.transpose() * m_e_;
            }
            if (Ji.rows() > 0) {
                g0_ += Ji.transpose() * m_i_;
            }
        }
    }

    bool exact() const { return exact_; }
    const SpMatRM &upper() const { return H_; }

    /// ||H||: the max entry (exact), or the largest ||Hp|| / ||p|| seen so far.
    double scale() const { return scale_; }

    Vec apply(const Vec &v) {
        ++res_.hv_products;
        if (exact_) {
            Vec y = H_.selfadjointView<Eigen::Upper>() * v;
            return y;
        }
        const double vn = v.lpNorm<Eigen::Infinity>();
        if (!(vn > 0.0)) {
            return Vec::Zero(v.size());
        }
        const double eps = std::sqrt(kEpsD) * (1.0 + x_.lpNorm<Eigen::Infinity>()) / vn;
        const Vec xp = x_ + eps * v;
        Vec g = Vec::Zero(x_.size());
        if (model_.me() > 0) {
            model_.eval_jac_e_in_place(xp, Jw_);
            g += Jw_.transpose() * m_e_;
        }
        if (model_.mi() > 0) {
            model_.eval_jac_i_in_place(xp, Jw_);
            g += Jw_.transpose() * m_i_;
        }
        ++res_.difference_jacobian_evals;
        Vec y = (g - g0_) / eps;
        if (!y.allFinite()) {
            throw std::runtime_error("non-finite Hessian-vector product");
        }
        const double pn = v.norm();
        scale_ = std::max(scale_, y.norm() / pn);
        return y;
    }

  private:
    const NlpModel &model_;
    const Vec &x_;
    const Vec &m_e_, &m_i_;
    bool exact_;
    SecondOrderCheckResult &res_;
    SpMatRM H_, Jw_;
    Vec g0_;
    double scale_ = 0.0;
};

/// The projector onto null(A): v -> v - A'(AA' + delta I)^-1 A v through one hven::linear
/// factorization of [I A'; A -delta I]; the identity when A is empty.
class NullProjector {
  public:
    bool build(const std::vector<const SparseRow *> &rows, Index n, SecondOrderCheckResult &res) {
        n_ = n;
        m_ = static_cast<Index>(rows.size());
        if (m_ == 0) {
            return true;
        }
        const SpMatRM P = kkt_upper(nullptr, 0.0, 1.0, rows, n);
        linear::SymmetricFactor::Options opts;
        opts.threads = 1;
        factor_.emplace(opts);
        factor_->analyze(P);
        const linear::FactorizeOutcome out = factor_->factorize(P);
        ++res.factorizations;
        return clean(out, n + m_) && out.inertia.negative == m_;
    }

    Vec apply(const Vec &v) const {
        if (m_ == 0) {
            return v;
        }
        Vec rhs = Vec::Zero(n_ + m_);
        rhs.head(n_) = v;
        Vec sol = Vec::Zero(n_ + m_);
        factor_->solve(rhs, sol);
        return sol.head(n_);
    }

  private:
    Index n_ = 0, m_ = 0;
    std::optional<linear::SymmetricFactor> factor_;
};

/// Projected CG with negative-curvature detection on min 1/2 d'Hd - b'd over null(A),
/// from kSecondOrderCgStarts deterministic right-hand sides. True with @p d (unit) and
/// @p kappa = d'Hd when a search direction p of curvature <= -tau ||p||^2 appeared.
bool projected_cg_negative_curvature(HessianOperator &H, const NullProjector &P, Index n,
                                     Index face_dim, double tau_rel, Vec &d, double &kappa) {
    const int cap = static_cast<int>(std::min<Index>(face_dim, kSecondOrderCgMaxIter));
    for (int s = 0; s < kSecondOrderCgStarts; ++s) {
        Vec b(n);
        for (Index i = 0; i < n; ++i) {
            b(i) =
                hash_uniform(static_cast<std::uint64_t>(i), 0xA1F0ULL + static_cast<unsigned>(s));
        }
        Vec r = -b;
        Vec g = P.apply(r);
        double gg = g.dot(g);
        const double g0 = std::sqrt(gg);
        if (!(g0 > 0.0) || !std::isfinite(g0)) {
            continue;
        }
        Vec p = -g;
        for (int it = 0; it < cap; ++it) {
            const Vec q = H.apply(p);
            const double curv = p.dot(q);
            const double pp = p.dot(p);
            const double tau = tau_rel * H.scale();
            if (curv <= -tau * pp && curv < 0.0) {
                const double pn = std::sqrt(pp);
                d = p / pn;
                kappa = curv / pp;
                return true;
            }
            if (!(curv > 0.0)) {
                break; // zero (or rounding-level) curvature: this start says nothing more
            }
            const double alpha = gg / curv;
            r += alpha * q;
            g = P.apply(r);
            const double gg_new = g.dot(g);
            if (!std::isfinite(gg_new) || std::sqrt(gg_new) <= kCgRelTol * g0) {
                break;
            }
            p = -g + (gg_new / gg) * p;
            gg = gg_new;
        }
    }
    return false;
}

} // namespace

double restoration_violation_l1(const NlpModel &model, const Vec &x) {
    try {
        double h = 0.0;
        Vec c;
        if (model.me() > 0) {
            model.eval_ce_in_place(x, c);
            h += c.lpNorm<1>();
        }
        if (model.mi() > 0) {
            model.eval_ci_in_place(x, c);
            h += c.cwiseMax(0.0).sum();
        }
        return std::isfinite(h) ? h : kInf;
    } catch (const std::exception &) {
        return kInf;
    }
}

SecondOrderCheckResult check_restoration_second_order(const SecondOrderCheckInput &in) {
    if (in.model == nullptr) {
        throw std::invalid_argument("check_restoration_second_order: null model");
    }
    const NlpModel &model = *in.model;
    const Index n = model.n(), me = model.me(), mi = model.mi();
    if (in.x.size() != n || in.lambda_e.size() != me || in.lambda_i.size() != mi ||
        in.z.size() != n || model.lower().size() != n || model.upper().size() != n) {
        throw std::invalid_argument(fmt::format(
            "check_restoration_second_order: x {} / lambda_e {} / lambda_i {} / z {} disagree "
            "with the model ({} x {} + {})",
            in.x.size(), in.lambda_e.size(), in.lambda_i.size(), in.z.size(), n, me, mi));
    }
    SecondOrderCheckResult res;
    res.verdict = SecondOrderVerdict::kInconclusive;
    const Vec &x = in.x;
    const Vec &lo = model.lower();
    const Vec &up = model.upper();
    const double tol = in.feas_tol;

    // The rows and Jacobians at x (one row and one Jacobian evaluation).
    Vec ce, ci;
    SpMatRM Je(me, n), Ji(mi, n);
    if (in.at_x != nullptr) {
        const NlpEval &e = *in.at_x;
        if (e.ce.size() != me || e.ci.size() != mi || e.Je.rows() != me || e.Ji.rows() != mi ||
            (me > 0 && e.Je.cols() != n) || (mi > 0 && e.Ji.cols() != n)) {
            throw std::invalid_argument(
                fmt::format("check_restoration_second_order: at_x has ce {} / ci {} / Je {}x{} / "
                            "Ji {}x{}, the model {} x {} + {}",
                            e.ce.size(), e.ci.size(), e.Je.rows(), e.Je.cols(), e.Ji.rows(),
                            e.Ji.cols(), n, me, mi));
        }
        ce = e.ce;
        ci = e.ci;
        Je = e.Je;
        Ji = e.Ji;
    } else {
        ++res.full_evals; // counted whether or not it throws, as the driver counts its queries
        try {
            if (me > 0) {
                model.eval_ce_in_place(x, ce);
                model.eval_jac_e_in_place(x, Je);
            } else {
                ce = Vec(0);
            }
            if (mi > 0) {
                model.eval_ci_in_place(x, ci);
                model.eval_jac_i_in_place(x, Ji);
            } else {
                ci = Vec(0);
            }
        } catch (const std::exception &) {
            return res;
        }
    }
    if (!ce.allFinite() || !ci.allFinite()) {
        return res;
    }
    res.h0 = ce.lpNorm<1>() + ci.cwiseMax(0.0).sum();
    if (!(res.h0 > 0.0) || !std::isfinite(res.h0)) {
        return res;
    }

    // CLASSIFY (header note): the Hessian multipliers m, the strong rows and the weak rows
    // (oriented so that w.d <= 0 is allowed). Zero rows constrain nothing and are skipped.
    Vec m_e = Vec::Zero(me), m_i = Vec::Zero(mi);
    std::vector<SparseRow> strong, weak;
    enum class RowKind : unsigned char { kViolated, kKink, kInactive };
    std::vector<RowKind> kind_e(static_cast<std::size_t>(me)), kind_i(static_cast<std::size_t>(mi));
    const double end = 1.0 - kSecondOrderPriceMargin;
    for (Index k = 0; k < me; ++k) {
        if (std::abs(ce(k)) > tol) {
            kind_e[static_cast<std::size_t>(k)] = RowKind::kViolated;
            m_e(k) = ce(k) > 0.0 ? 1.0 : -1.0;
            continue;
        }
        kind_e[static_cast<std::size_t>(k)] = RowKind::kKink;
        const double lam = std::clamp(in.lambda_e(k), -1.0, 1.0);
        m_e(k) = lam;
        SparseRow a = lam >= end ? unit_row(Je, k, -1.0) : unit_row(Je, k, 1.0);
        if (a.empty()) {
            continue;
        }
        (std::abs(lam) >= end ? weak : strong).push_back(std::move(a));
    }
    for (Index j = 0; j < mi; ++j) {
        if (ci(j) > tol) {
            kind_i[static_cast<std::size_t>(j)] = RowKind::kViolated;
            m_i(j) = 1.0;
            continue;
        }
        if (ci(j) < -tol) {
            kind_i[static_cast<std::size_t>(j)] = RowKind::kInactive;
            continue;
        }
        kind_i[static_cast<std::size_t>(j)] = RowKind::kKink;
        const double mu = std::clamp(in.lambda_i(j), 0.0, 1.0);
        m_i(j) = mu;
        SparseRow b = mu >= end ? unit_row(Ji, j, -1.0) : unit_row(Ji, j, 1.0);
        if (b.empty()) {
            continue;
        }
        (mu <= kSecondOrderPriceMargin || mu >= end ? weak : strong).push_back(std::move(b));
    }
    // A bound's price is judged against the column's attainable gradient sum_r |J_ri| |m_r|.
    Vec zscale = Vec::Zero(n);
    for (Index k = 0; k < me; ++k) {
        for (SpMatRM::InnerIterator it(Je, k); it; ++it) {
            zscale(it.col()) += std::abs(it.value()) * std::abs(m_e(k));
        }
    }
    for (Index j = 0; j < mi; ++j) {
        for (SpMatRM::InnerIterator it(Ji, j); it; ++it) {
            zscale(it.col()) += std::abs(it.value()) * std::abs(m_i(j));
        }
    }
    for (Index i = 0; i < n; ++i) {
        const bool at_lo = x(i) - lo(i) <= tol;
        const bool at_up = up(i) - x(i) <= tol;
        if (!at_lo && !at_up) {
            continue;
        }
        const bool priced = std::abs(in.z(i)) > kSecondOrderPriceMargin * zscale(i);
        if ((at_lo && at_up) || priced) {
            strong.push_back(unit_coordinate(i, 1.0));
        } else {
            weak.push_back(unit_coordinate(i, at_lo ? -1.0 : 1.0));
        }
    }

    // h'(x; d) of the true violation (the box aside), for the choice of sign.
    const auto slope = [&](const Vec &d) {
        double s = 0.0;
        const Vec ad = me > 0 ? Vec(Je * d) : Vec(0);
        const Vec bd = mi > 0 ? Vec(Ji * d) : Vec(0);
        for (Index k = 0; k < me; ++k) {
            s += kind_e[static_cast<std::size_t>(k)] == RowKind::kViolated ? m_e(k) * ad(k)
                                                                           : std::abs(ad(k));
        }
        for (Index j = 0; j < mi; ++j) {
            const RowKind kd = kind_i[static_cast<std::size_t>(j)];
            s += kd == RowKind::kViolated ? bd(j)
                 : kd == RowKind::kKink   ? std::max(bd(j), 0.0)
                                          : 0.0;
        }
        return s;
    };

    try {
        HessianOperator H(model, x, m_e, m_i, Je, Ji, in.exact_hessian, res);
        if (H.exact() && !(H.scale() > 0.0)) {
            res.verdict = SecondOrderVerdict::kPasses; // H == 0: no curvature at all
            return res;
        }
        std::vector<char> held(weak.size(), 0);
        Vec d;
        double kappa = 0.0;
        std::vector<double> signs;
        bool found = false;
        for (int round = 0; round < kSecondOrderMaxFaceRounds && !found; ++round) {
            std::vector<const SparseRow *> rows;
            for (const SparseRow &a : strong) {
                rows.push_back(&a);
            }
            for (std::size_t w = 0; w < weak.size(); ++w) {
                if (held[w] != 0) {
                    rows.push_back(&weak[w]);
                }
            }
            const Index m = static_cast<Index>(rows.size());
            res.face_dim = n - m;
            if (res.face_dim <= 0) {
                res.verdict = SecondOrderVerdict::kPasses;
                return res;
            }
            if (H.exact()) {
                // ONE factorization of the face's shifted reduced KKT matrix: n_neg - m is the
                // number of reduced eigenvalues below -tau.
                const SpMatRM K =
                    kkt_upper(&H.upper(), 1.0 / H.scale(), kSecondOrderCurvatureRel, rows, n);
                linear::SymmetricFactor::Options opts;
                opts.threads = 1;
                linear::SymmetricFactor factor(opts);
                factor.analyze(K);
                const linear::FactorizeOutcome out = factor.factorize(K);
                ++res.factorizations;
                if (!clean(out, n + m)) {
                    return res; // kInconclusive
                }
                if (out.inertia.negative - m <= 0) {
                    res.verdict = SecondOrderVerdict::kPasses;
                    return res;
                }
            }
            NullProjector P;
            if (!P.build(rows, n, res)) {
                return res; // kInconclusive
            }
            if (!projected_cg_negative_curvature(H, P, n, res.face_dim, kSecondOrderCurvatureRel, d,
                                                 kappa)) {
                // Exact: the inertia promised a direction CG did not find. Differences: the
                // CG is the detector, and it found none.
                res.verdict =
                    H.exact() ? SecondOrderVerdict::kInconclusive : SecondOrderVerdict::kPasses;
                return res;
            }
            res.curvature = kappa;
            std::vector<std::size_t> v_plus, v_minus;
            for (std::size_t w = 0; w < weak.size(); ++w) {
                if (held[w] != 0) {
                    continue;
                }
                const double wd = dot(weak[w], d);
                if (wd > kWeakSideTol) {
                    v_plus.push_back(w);
                }
                if (-wd > kWeakSideTol) {
                    v_minus.push_back(w);
                }
            }
            if (v_plus.empty() || v_minus.empty()) {
                if (v_plus.empty()) {
                    signs.push_back(1.0);
                }
                if (v_minus.empty()) {
                    signs.push_back(-1.0);
                }
                found = true;
                break;
            }
            for (std::size_t w : v_plus.size() <= v_minus.size() ? v_plus : v_minus) {
                held[w] = 1;
            }
        }
        if (!found) {
            return res; // kInconclusive: no in-cone direction within the face rounds
        }
        if (signs.size() == 2 && slope(-d) < slope(d)) {
            std::swap(signs[0], signs[1]);
        }

        // THE REALISED DECREASE: the locality probe, then doubling.
        const double eps_h = kSecondOrderProbeFraction * res.h0;
        const double t_s = std::sqrt(2.0 * eps_h / std::abs(kappa));
        const double t_cap = kStepCapFactor * (1.0 + x.lpNorm<Eigen::Infinity>());
        const auto at = [&](double t, double sign) -> Vec {
            return (x + (sign * t) * d).cwiseMax(lo).cwiseMin(up);
        };
        for (double sign : signs) {
            const Vec ys = at(t_s, sign);
            const double hs = restoration_violation_l1(model, ys);
            ++res.value_evals;
            if (!(hs <= res.h0 - kProbeRealised * eps_h)) {
                continue;
            }
            Vec best = ys;
            double h_best = hs;
            double t = t_s;
            for (int k = 0; k < kMaxDoublings; ++k) {
                t *= 2.0;
                if (t > t_cap) {
                    break;
                }
                const Vec y = at(t, sign);
                const double hy = restoration_violation_l1(model, y);
                ++res.value_evals;
                if (!(hy < h_best) ||
                    !(res.h0 - hy >= kExpandFraction * 0.5 * std::abs(kappa) * t * t)) {
                    break;
                }
                best = y;
                h_best = hy;
            }
            res.verdict = SecondOrderVerdict::kEscape;
            res.x_escape = std::move(best);
            res.h_escape = h_best;
            return res;
        }
        res.verdict = SecondOrderVerdict::kNoDecrease;
        return res;
    } catch (const std::exception &) {
        // A model evaluation, a backend call or a solve failed: the certificate stands.
        res.verdict = SecondOrderVerdict::kInconclusive;
        return res;
    }
}

} // namespace hven::detail
