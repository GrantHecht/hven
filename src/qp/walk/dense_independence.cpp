// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The walk's metric-free working-set independence test, dense path. The contract is in
// hven/detail/qp/walk/dense_independence.h; the design in
// docs/notes/2026-12-qp-independence-test-design.md (sections 4, 5.4).

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <Eigen/Jacobi>
#include <Eigen/QR>
#include <fmt/format.h>

#include <hven/detail/linear/dense_spectral.h>
#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/dense_independence_seam.h>
#include <hven/linear/dense_symmetric_factor.h>

namespace hven::detail {

namespace {

constexpr double kEps = std::numeric_limits<double>::epsilon();
constexpr double kInf = std::numeric_limits<double>::infinity();

std::uint64_t mix64(std::uint64_t z) {
    z += 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

// Removes row `r` and column `c` (either may be -1: none) of a dense matrix.
Mat remove_row_col(const Mat &a, Index r, Index c) {
    const Index nr = a.rows() - (r >= 0 ? 1 : 0);
    const Index nc = a.cols() - (c >= 0 ? 1 : 0);
    Mat out(nr, nc);
    Index oi = 0;
    for (Index i = 0; i < a.rows(); ++i) {
        if (i == r) {
            continue;
        }
        Index oj = 0;
        for (Index j = 0; j < a.cols(); ++j) {
            if (j == c) {
                continue;
            }
            out(oi, oj++) = a(i, j);
        }
        ++oi;
    }
    return out;
}

} // namespace

DenseIndependence::DenseIndependence(double tau_sigma) : tau_(tau_sigma) {
    if (!(tau_sigma > 0.0) || !std::isfinite(tau_sigma)) {
        throw std::invalid_argument(
            fmt::format("DenseIndependence: tau_sigma must be finite and > 0, got {}", tau_sigma));
    }
}

void DenseIndependence::compute_scaling(const QpProblem &qp) {
    // Design rev C1a: F0 = the columns with lower != upper; a fixed column is not a variable and
    // enters no row norm. D = I (no column equilibration). Each row's norm is its 2-norm over F0.
    const Index n = qp.n();
    std::vector<char> f0(static_cast<std::size_t>(n));
    for (Index j = 0; j < n; ++j) {
        f0[static_cast<std::size_t>(j)] = qp.lower(j) != qp.upper(j) ? 1 : 0;
    }
    const auto in_f0 = [&](Index j) { return f0[static_cast<std::size_t>(j)] != 0; };
    const auto norms = [&](const SpMatRM &A, Vec &out, std::vector<char> &fixed_mass) {
        out.resize(A.rows());
        fixed_mass.assign(static_cast<std::size_t>(A.rows()), 0);
        for (Index r = 0; r < A.rows(); ++r) {
            for (SpMatRM::InnerIterator it(A, r); it; ++it) {
                if (!in_f0(it.col()) && it.value() != 0.0) {
                    fixed_mass[static_cast<std::size_t>(r)] = 1;
                }
            }
            double s = 0.0;
            if (fixed_mass[static_cast<std::size_t>(r)] == 0) {
                // No mass on a fixed column: the full-column norm, computed as it always was.
                for (SpMatRM::InnerIterator it(A, r); it; ++it) {
                    s += it.value() * it.value();
                }
            } else {
                for (SpMatRM::InnerIterator it(A, r); it; ++it) {
                    if (in_f0(it.col())) {
                        s += it.value() * it.value();
                    }
                }
            }
            s = std::sqrt(s);
            out(r) = s > 0.0 && std::isfinite(s) ? s : 1.0; // an empty row by 1
        }
    };
    norms(qp.Ae, enorm_, efix_);
    norms(qp.Ai, inorm_, ifix_);
    scaled_ = true;
}

std::uint64_t DenseIndependence::fingerprint() const {
    std::uint64_t h = mix64(static_cast<std::uint64_t>(m_) * 1000003ULL + nf_);
    for (const WsMember &c : cols_) {
        h += mix64((static_cast<std::uint64_t>(c.idx) << 2) |
                   (c.kind == WsMember::Kind::kEq ? 1 : 2));
    }
    for (const Index j : frow_) {
        h += mix64((static_cast<std::uint64_t>(j) << 2) | 3);
    }
    return h;
}

// fingerprint() of the set with the working row `leaver` dropped (the same additive hash).
std::uint64_t DenseIndependence::fingerprint_without_row(Index leaver) const {
    std::uint64_t h = mix64(static_cast<std::uint64_t>(m_ - 1) * 1000003ULL + nf_);
    for (const WsMember &c : cols_) {
        if (c.kind == WsMember::Kind::kRow && c.idx == leaver) {
            continue;
        }
        h += mix64((static_cast<std::uint64_t>(c.idx) << 2) |
                   (c.kind == WsMember::Kind::kEq ? 1 : 2));
    }
    for (const Index j : frow_) {
        h += mix64((static_cast<std::uint64_t>(j) << 2) | 3);
    }
    return h;
}

std::vector<std::uint64_t> DenseIndependence::set_key() const {
    std::vector<std::uint64_t> key;
    key.reserve(cols_.size() + frow_.size());
    for (const WsMember &c : cols_) {
        key.push_back((static_cast<std::uint64_t>(c.idx) << 2) |
                      (c.kind == WsMember::Kind::kEq ? 1 : 2));
    }
    for (const Index j : frow_) {
        key.push_back((static_cast<std::uint64_t>(j) << 2) | 3);
    }
    std::sort(key.begin(), key.end());
    return key;
}

bool DenseIndependence::cache_lookup() {
    const std::uint64_t fp = fingerprint();
    for (const CachedBracket &e : cache_) {
        if (e.fp == fp && e.key == set_key()) {
            sigma_lo_ = e.lo;
            sigma_hi_ = e.hi;
            measured_ = true;
            return true;
        }
    }
    return false;
}

void DenseIndependence::cache_store() {
    CachedBracket e{fingerprint(), set_key(), sigma_lo_, sigma_hi_};
    if (cache_.size() < kDenseBracketCacheSize) {
        cache_.push_back(std::move(e));
    } else {
        cache_[cache_next_] = std::move(e);
        cache_next_ = (cache_next_ + 1) % kDenseBracketCacheSize;
    }
}

void DenseIndependence::refactor(QpCounters &counters) {
    if (nf_ == 0 || m_ == 0) {
        q_ = Mat::Identity(nf_, nf_);
        t_ = Mat::Zero(nf_, m_);
    } else {
        const Eigen::HouseholderQR<Mat> qr(at_);
        q_ = qr.householderQ();
        t_ = qr.matrixQR().triangularView<Eigen::Upper>();
    }
    updates_ = 0;
    ++counters.indep_qr_refreshes;
}

void DenseIndependence::rebuild(const QpProblem &qp, const WorkingSet &ws, QpCounters &counters) {
    if (!scaled_ || qp.me() != enorm_.size() || qp.mi() != inorm_.size()) {
        compute_scaling(qp);
    }
    n_ = qp.n();
    fpos_.assign(static_cast<std::size_t>(n_), -1);
    frow_.clear();
    for (Index i = 0; i < n_; ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree) {
            fpos_[static_cast<std::size_t>(i)] = static_cast<Index>(frow_.size());
            frow_.push_back(i);
        }
    }
    nf_ = static_cast<Index>(frow_.size());
    cols_.clear();
    cnorm_.clear();
    for (Index r = 0; r < qp.me(); ++r) {
        cols_.push_back({WsMember::Kind::kEq, r});
        cnorm_.push_back(enorm_(r));
    }
    for (const Index r : ws.active_ineq()) {
        cols_.push_back({WsMember::Kind::kRow, r});
        cnorm_.push_back(inorm_(r));
    }
    m_ = static_cast<Index>(cols_.size());
    at_ = Mat::Zero(nf_, m_);
    for (Index k = 0; k < m_; ++k) {
        const bool eq = cols_[static_cast<std::size_t>(k)].kind == WsMember::Kind::kEq;
        const SpMatRM &A = eq ? qp.Ae : qp.Ai;
        for (SpMatRM::InnerIterator it(A, cols_[static_cast<std::size_t>(k)].idx); it; ++it) {
            const Index p = fpos_[static_cast<std::size_t>(it.col())];
            if (p >= 0) {
                at_(p, k) = it.value() / cnorm_[static_cast<std::size_t>(k)];
            }
        }
    }
    refactor(counters);
    built_ = true;
    unread_ = true;
    unread_by_growth_ = false;
    measured_ = false;
    degraded_ = false;
    sigma_lo_ = m_ == 0 ? kInf : 0.0;
    sigma_hi_ = m_ == 0 ? kInf : 1.0;
    approved_.clear();
}

Vec DenseIndependence::candidate(const QpProblem &qp, bool is_ineq, Index idx) const {
    Vec a = Vec::Zero(nf_);
    if (is_ineq) {
        const double nrm = inorm_(idx);
        for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
            const Index p = fpos_[static_cast<std::size_t>(it.col())];
            if (p >= 0) {
                a(p) = it.value() / nrm;
            }
        }
    } else {
        const Index p = fpos_[static_cast<std::size_t>(idx)];
        if (p >= 0) {
            a(p) = 1.0;
        }
    }
    return a;
}

IndepReading DenseIndependence::reading(const Vec &a) const {
    IndepReading r;
    Vec g;
    if (m_ == 0) {
        r.c = Vec(0);
        r.rho = a.norm();
        g = Vec(0);
    } else if (m_ >= nf_) {
        // At or past the count (a set this rule never builds, only met as unread growth): the
        // least-squares coefficients; the grown set is rank-deficient by count, read below.
        r.c = at_.completeOrthogonalDecomposition().solve(a);
        const Vec res = a - at_ * r.c;
        r.rho = res.norm();
        g = at_.transpose() * res;
    } else {
        const auto R = t_.topLeftCorner(m_, m_).triangularView<Eigen::Upper>();
        Vec c = R.solve(Vec(q_.leftCols(m_).transpose() * a));
        Vec res = a - at_ * c;
        Vec gc = at_.transpose() * res;
        // One correction step on the same factor (design 4.3, DAQP's refine_pivot): kept when it
        // lowers ||A r||, the orthogonality defect the lower bound pays for.
        const Vec c2 = c + R.solve(Vec(q_.leftCols(m_).transpose() * res));
        const Vec res2 = a - at_ * c2;
        const Vec g2 = at_.transpose() * res2;
        if (g2.allFinite() && g2.norm() < gc.norm()) {
            c = c2;
            res = res2;
            gc = g2;
        }
        if (!c.allFinite()) {
            // A singular R (a set held unread, below the invariant): least squares instead.
            c = at_.completeOrthogonalDecomposition().solve(a);
            res = a - at_ * c;
            gc = at_.transpose() * res;
        }
        r.c = std::move(c);
        r.rho = res.norm();
        g = std::move(gc);
    }
    r.c_norm = r.c.norm();
    const double c1 = r.c.lpNorm<1>();
    r.phi = kDenseFloorKappa * static_cast<double>(nf_ + m_ + 1) * kEps * (1.0 + c1);
    const double den = std::sqrt(1.0 + r.c_norm * r.c_norm);
    r.s_hi = (r.rho + r.phi) / den;
    // The orthogonality defect (design 4.3, 2): d* >= rho - phi - ||A r|| / sigma_lo and
    // ||c*|| <= ||c|| + ||A r|| / sigma_lo^2; ||A r|| carries its own floor.
    const double gn = g.size() > 0 ? g.norm() + kDenseFloorKappa * static_cast<double>(nf_) * kEps *
                                                    std::sqrt(static_cast<double>(m_)) * r.rho
                                   : 0.0;
    r.g_norm = gn;
    r.s_lo = s_lo_at(r, sigma_lo_);
    if (m_ >= nf_ && m_ > 0) {
        r.s_hi = 0.0; // m + 1 > n_F rows: sigma_min of the grown set is 0
    }
    return r;
}

double DenseIndependence::s_lo_at(const IndepReading &r, double sigma_lo) const {
    if (m_ >= nf_ && m_ > 0) {
        return 0.0; // m + 1 > n_F rows: sigma_min of the grown set is 0
    }
    double d_lo = r.rho - r.phi;
    double c_hi = r.c_norm;
    const double gn = r.g_norm;
    if (gn > 0.0) {
        if (sigma_lo > 0.0) {
            d_lo -= gn / sigma_lo;
            c_hi += gn / (sigma_lo * sigma_lo);
        } else {
            d_lo = 0.0;
        }
    }
    return std::max(0.0, d_lo) / std::sqrt(1.0 + c_hi * c_hi);
}

bool DenseIndependence::remeasure_changes_verdict(const IndepReading &r, bool floor) const {
    if (measured_ || !(sigma_hi_ > sigma_lo_) || r.verdict == IndepVerdict::kDependent) {
        return false; // nothing a re-measure can move (DEPENDENT reads s_hi alone)
    }
    const double s_lo = s_lo_at(r, sigma_hi_);
    const double grown = dense_grow_lo(sigma_hi_, s_lo);
    return floor ? grown >= kDenseFloorTol : (s_lo >= tau_ && grown >= target());
}

void DenseIndependence::reread_after_remeasure(IndepReading &r) const {
    r.s_lo = s_lo_at(r, sigma_lo_);
    classify(r);
    r.remeasured = true;
}

double dense_grow_lo(double sigma_lo, double s_lo) {
    if (!(sigma_lo > 0.0) || !(s_lo > 0.0)) {
        return 0.0;
    }
    if (std::isinf(sigma_lo)) {
        return s_lo; // an empty set: the candidate alone
    }
    return sigma_lo * s_lo / std::hypot(sigma_lo, s_lo);
}

void DenseIndependence::classify(IndepReading &r) const {
    r.sig_hi = std::min(sigma_hi_, r.s_hi);
    r.sig_lo = dense_grow_lo(sigma_lo_, r.s_lo);
    r.witnessed = r.rho + r.phi <= kDenseWitnessTol;
    r.target = target();
    // Design rev 3.4: the verdicts on the candidate's own s_hi (a DEGRADED set's sigma_hi may sit
    // below tau; in NORMAL min(sigma_hi, s_hi) < tau iff s_hi < tau).
    if (r.witnessed || r.s_hi < kDenseFloorTol) {
        r.verdict = IndepVerdict::kDependent;
    } else if (r.s_hi < tau_) {
        r.verdict = IndepVerdict::kNearDependent;
    } else if (r.s_lo >= tau_ && r.sig_lo >= r.target) {
        r.verdict = IndepVerdict::kIndependent;
    } else {
        r.verdict = IndepVerdict::kUndecided;
    }
}

void DenseIndependence::settle_state(QpCounters &counters) {
    if (degraded_ && sigma_lo_ >= tau_) {
        degraded_ = false; // the bracket reached the target again
        ++counters.indep_normal_returns;
    }
}

void DenseIndependence::remeasure(QpCounters &counters) {
    if (cache_lookup()) {
        ++counters.indep_remeasure_cache_hits;
        settle_state(counters);
        return;
    }
    ++counters.indep_remeasures;
    measured_ = true;
    if (m_ == 0) {
        sigma_lo_ = kInf;
        sigma_hi_ = kInf;
        return;
    }
    if (m_ > nf_) {
        sigma_lo_ = 0.0;
        sigma_hi_ = 0.0;
        return;
    }
    Vec s;
    if (hven::linear::dense_singular_values(at_, s, 1) != 0 || s.size() == 0 || !s.allFinite()) {
        return; // the bracket stays as it was (never widened by a failed reading)
    }
    const double smin = s.minCoeff();
    const double err = kDenseFloorKappa * static_cast<double>(nf_ + m_) * kEps *
                       std::sqrt(static_cast<double>(m_));
    sigma_lo_ = std::max(0.0, smin - err);
    sigma_hi_ = smin + err;
    cache_store();
    settle_state(counters);
}

IndepReading DenseIndependence::test(const QpProblem &qp, bool is_ineq, Index idx,
                                     QpCounters &counters) {
    const Vec a = candidate(qp, is_ineq, idx);
    IndepReading r = reading(a);
    classify(r);
    if (r.verdict == IndepVerdict::kUndecided && remeasure_changes_verdict(r, false)) {
        // Design rev 2 R2 (2a): re-measure only when the verdict would change were sigma_lo
        // sigma_hi -- never because sigma_hi is loose in itself. R2 item 3: at most
        // max(kDenseRemeasureBudgetMin, minors / kDenseRemeasureBudgetDiv) re-measures per solve;
        // past it a set met again is still served from the cache, else the unmeasured verdict
        // stands (QpCounters::indep_remeasure_budget_refusals).
        const Index budget = std::max<Index>(kDenseRemeasureBudgetMin,
                                             counters.minor_iters / kDenseRemeasureBudgetDiv);
        if (counters.indep_remeasures < budget) {
            remeasure(counters);
            reread_after_remeasure(r);
        } else if (cache_lookup()) {
            ++counters.indep_remeasure_cache_hits;
            settle_state(counters);
            reread_after_remeasure(r);
        } else {
            ++counters.indep_remeasure_budget_refusals;
        }
    }
    ++counters.indep_tests;
    counters.indep_witnessed += r.witnessed ? 1 : 0;
    if (r.verdict == IndepVerdict::kDependent || r.verdict == IndepVerdict::kNearDependent) {
        // THE CENSUS (design rev 6 E0): rank versus conditioning, on the candidate's own distance.
        if (r.rho <= kIndepCensusRankTol) {
            ++counters.indep_census_refused_rho_at_rank_tol;
        } else {
            ++counters.indep_census_refused_rho_above_rank_tol;
        }
    }
#ifdef HVEN_TESTING
    if (testing::QpIndepSeam::on_test) {
        testing::QpIndepSeam::on_test(at_, a, r);
    }
#endif
    switch (r.verdict) {
    case IndepVerdict::kIndependent:
        ++counters.indep_independent;
        approved_.push_back({is_ineq, idx, r.sig_lo, r.sig_hi, fingerprint()});
        break;
    case IndepVerdict::kDependent:
        ++counters.indep_dependent;
        break;
    case IndepVerdict::kNearDependent:
        ++counters.indep_near_dependent;
        break;
    case IndepVerdict::kUndecided:
        ++counters.indep_undecided;
        break;
    }
    return r;
}

void DenseIndependence::add_column(const Vec &a, WsMember mem, QpCounters &counters) {
    Vec w = nf_ > 0 ? Vec(q_.transpose() * a) : Vec(0);
    for (Index i = nf_ - 1; i > m_; --i) {
        Eigen::JacobiRotation<double> G;
        G.makeGivens(w(i - 1), w(i));
        w.applyOnTheLeft(i - 1, i, G.adjoint());
        q_.applyOnTheRight(i - 1, i, G);
        w(i) = 0.0;
    }
    t_.conservativeResize(nf_, m_ + 1);
    t_.col(m_) = w;
    at_.conservativeResize(nf_, m_ + 1);
    at_.col(m_) = a;
    cols_.push_back(mem);
    ++m_;
    ++updates_;
    ++counters.indep_qr_updates;
}

void DenseIndependence::delete_column(Index k, QpCounters &counters) {
    t_ = remove_row_col(t_, -1, k);
    at_ = remove_row_col(at_, -1, k);
    cols_.erase(cols_.begin() + k);
    cnorm_.erase(cnorm_.begin() + k);
    --m_;
    const Index last = std::min(m_ - 1, nf_ - 2);
    for (Index j = k; j <= last; ++j) {
        Eigen::JacobiRotation<double> G;
        G.makeGivens(t_(j, j), t_(j + 1, j));
        t_.applyOnTheLeft(j, j + 1, G.adjoint());
        q_.applyOnTheRight(j, j + 1, G);
        t_(j + 1, j) = 0.0;
    }
    ++updates_;
    ++counters.indep_qr_updates;
}

void DenseIndependence::delete_free_row(Index p, QpCounters &counters) {
    // Zero Q's row p down to its first entry; T turns upper Hessenberg, and with Q's column 0
    // (= +-e_p) and T's row 0 removed, the rest is the factor of A' without row p.
    for (Index i = nf_ - 1; i >= 1; --i) {
        Eigen::JacobiRotation<double> G;
        G.makeGivens(q_(p, i - 1), q_(p, i));
        q_.applyOnTheRight(i - 1, i, G);
        t_.applyOnTheLeft(i - 1, i, G.adjoint());
        q_(p, i) = 0.0;
    }
    q_ = remove_row_col(q_, p, 0);
    t_ = remove_row_col(t_, 0, -1);
    // T's subdiagonal entries below row m are rounding: exact zeros by construction.
    for (Index j = 0; j < std::min(m_, t_.rows()); ++j) {
        for (Index i = j + 1; i < t_.rows(); ++i) {
            t_(i, j) = 0.0;
        }
    }
    at_ = remove_row_col(at_, p, -1);
    const Index col = frow_[static_cast<std::size_t>(p)];
    frow_.erase(frow_.begin() + p);
    fpos_[static_cast<std::size_t>(col)] = -1;
    for (std::size_t q = static_cast<std::size_t>(p); q < frow_.size(); ++q) {
        fpos_[static_cast<std::size_t>(frow_[q])] = static_cast<Index>(q);
    }
    --nf_;
    ++updates_;
    ++counters.indep_qr_updates;
}

void DenseIndependence::add_free_row(const QpProblem &qp, Index j, QpCounters &counters) {
    Vec b = Vec::Zero(m_);
    for (Index k = 0; k < m_; ++k) {
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        const SpMatRM &A = c.kind == WsMember::Kind::kEq ? qp.Ae : qp.Ai;
        const double v = A.coeff(c.idx, j);
        if (v != 0.0) {
            b(k) = v / cnorm_[static_cast<std::size_t>(k)];
        }
    }
    Mat q2 = Mat::Zero(nf_ + 1, nf_ + 1);
    q2.topLeftCorner(nf_, nf_) = q_;
    q2(nf_, nf_) = 1.0;
    q_ = std::move(q2);
    t_.conservativeResize(nf_ + 1, m_);
    t_.row(nf_) = b.transpose();
    at_.conservativeResize(nf_ + 1, m_);
    at_.row(nf_) = b.transpose();
    for (Index k = 0; k < std::min(m_, nf_); ++k) {
        Eigen::JacobiRotation<double> G;
        G.makeGivens(t_(k, k), t_(nf_, k));
        t_.applyOnTheLeft(k, nf_, G.adjoint());
        q_.applyOnTheRight(k, nf_, G);
        t_(nf_, k) = 0.0;
    }
    fpos_[static_cast<std::size_t>(j)] = nf_;
    frow_.push_back(j);
    ++nf_;
    ++updates_;
    ++counters.indep_qr_updates;
}

bool DenseIndependence::certifies(const WorkingSet &ws) const {
    return certify_gap(ws) == CertifyGap::kNone;
}

DenseIndependence::CertifyGap DenseIndependence::certify_gap(const WorkingSet &ws) const {
    if (!built_) {
        return CertifyGap::kUnbuilt;
    }
    if (unread_) {
        return unread_by_growth_ ? CertifyGap::kUnreadGrowth : CertifyGap::kUnreadSinceBuild;
    }
    if (degraded_) {
        return CertifyGap::kDegraded;
    }
    if (ws.n() != n_) {
        return CertifyGap::kShapeMismatch;
    }
    // sync's bookkeeping on the additive fingerprint (fingerprint()): the member and free-column
    // codes, and the count term re-mixed at each intermediate set.
    const auto row_code = [](const WsMember &c) {
        return mix64((static_cast<std::uint64_t>(c.idx) << 2) |
                     (c.kind == WsMember::Kind::kEq ? 1 : 2));
    };
    const auto free_code = [](Index j) { return mix64((static_cast<std::uint64_t>(j) << 2) | 3); };
    const auto count_term = [](Index m, Index nf) {
        return mix64(static_cast<std::uint64_t>(m) * 1000003ULL + nf);
    };
    std::uint64_t sum = fingerprint() - count_term(m_, nf_);
    Index m = m_;
    Index nf = nf_;
    const std::vector<Index> &aw = ws.active_ineq();
    const std::vector<BoundState> &bs = ws.bound_state();
    for (const WsMember &c : cols_) {
        if (c.kind == WsMember::Kind::kRow && !std::binary_search(aw.begin(), aw.end(), c.idx)) {
            sum -= row_code(c);
            --m;
        }
    }
    for (Index j = 0; j < n_; ++j) {
        if (fpos_[static_cast<std::size_t>(j)] < 0 &&
            bs[static_cast<std::size_t>(j)] == BoundState::kFree) {
            sum += free_code(j);
            ++nf;
        }
    }
    // kNone: an approval on this intermediate set at a bracket >= tau; else kBelowTauGrowth when
    // one exists only below tau, kUntestedGrowth when none does.
    const auto approved = [&](bool is_ineq, Index idx) {
        const std::uint64_t fp = count_term(m, nf) + sum;
        bool below = false;
        for (const Approval &a : approved_) {
            if (a.is_ineq == is_ineq && a.idx == idx && a.base == fp) {
                if (a.sig_lo >= tau_) {
                    return CertifyGap::kNone;
                }
                below = true;
            }
        }
        return below ? CertifyGap::kBelowTauGrowth : CertifyGap::kUntestedGrowth;
    };
    for (Index j = 0; j < n_; ++j) {
        if (fpos_[static_cast<std::size_t>(j)] >= 0 &&
            bs[static_cast<std::size_t>(j)] != BoundState::kFree) {
            if (const CertifyGap g = approved(false, j); g != CertifyGap::kNone) {
                return g;
            }
            sum -= free_code(j);
            --nf;
        }
    }
    for (const Index r : aw) {
        const bool held = std::any_of(cols_.begin(), cols_.end(), [&](const WsMember &c) {
            return c.kind == WsMember::Kind::kRow && c.idx == r;
        });
        if (!held) {
            if (const CertifyGap g = approved(true, r); g != CertifyGap::kNone) {
                return g;
            }
            sum += row_code({WsMember::Kind::kRow, r});
            ++m;
        }
    }
    return CertifyGap::kNone;
}

bool DenseIndependence::holds(const WorkingSet &ws) const {
    if (!built_ || ws.n() != n_ || static_cast<Index>(fpos_.size()) != n_) {
        return false;
    }
    const std::vector<Index> &aw = ws.active_ineq();
    const std::vector<BoundState> &bs = ws.bound_state();
    Index nf = 0;
    for (Index j = 0; j < n_; ++j) {
        const bool free = bs[static_cast<std::size_t>(j)] == BoundState::kFree;
        nf += free ? 1 : 0;
        if (free != (fpos_[static_cast<std::size_t>(j)] >= 0)) {
            return false;
        }
    }
    if (nf != nf_) {
        return false;
    }
    // Members: as many rows as ws holds, each of them in ws (sorted, unique), and the rest the
    // equality rows (the factor holds every equality row as a member).
    Index rows = 0;
    for (const WsMember &c : cols_) {
        if (c.kind == WsMember::Kind::kRow) {
            if (!std::binary_search(aw.begin(), aw.end(), c.idx)) {
                return false;
            }
            ++rows;
        }
    }
    return rows == static_cast<Index>(aw.size()) && m_ == static_cast<Index>(cols_.size());
}

NullspaceEqp DenseIndependence::solve_nullspace_eqp(const QpProblem &qp, const WorkingSet &ws,
                                                    const Vec &x_k, double delta,
                                                    Index order_cap) const {
    const Index n = qp.n();
    if (x_k.size() != n || ws.n() != n || ws.mi() != qp.mi() ||
        static_cast<Index>(ws.bound_state().size()) != n || qp.H.rows() != n || qp.H.cols() != n ||
        qp.Ae.cols() != n || qp.Ai.cols() != n || qp.be.size() != qp.me() ||
        qp.bi.size() != qp.mi() || qp.lower.size() != n || qp.upper.size() != n) {
        throw std::invalid_argument(fmt::format(
            "DenseIndependence::solve_nullspace_eqp: sizes disagree (n {}, x_k {}, ws n {}, ws mi "
            "{}, mi {}, me {}, be {}, bi {})",
            n, x_k.size(), ws.n(), ws.mi(), qp.mi(), qp.me(), qp.be.size(), qp.bi.size()));
    }
    if (!std::isfinite(delta) || delta < 0.0 || order_cap < 0) {
        throw std::invalid_argument(fmt::format(
            "DenseIndependence::solve_nullspace_eqp: delta {} must be finite and >= 0 and the "
            "order cap {} >= 0",
            delta, order_cap));
    }
    NullspaceEqp out;
    // THE FACTOR MUST BE THIS SET'S, NORMAL: never refactored here (a factor of some other set, or
    // one certified only above the floor, is the regularized solve's pass).
    if (!holds(ws) || unread_ || degraded_ || !(sigma_lo_ >= tau_) || m_ > nf_ ||
        m_ != qp.me() + static_cast<Index>(ws.active_ineq().size()) ||
        static_cast<Index>(cols_.size()) != m_ || q_.rows() != nf_ || q_.cols() != nf_ ||
        t_.rows() != nf_ || t_.cols() != m_ || at_.rows() != nf_ || at_.cols() != m_) {
        return out;
    }
    const Index nf = nf_;
    const Index m = m_;
    const Index nz = nf - m;
    out.order = nz;
    if (nz > order_cap) {
        out.outcome = NullspaceEqp::Outcome::kOrderCap;
        return out;
    }
    const std::vector<BoundState> &bs = ws.bound_state();
    // The pinned part, and the proximal right-hand side on the free columns.
    Vec xb = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const BoundState st = bs[static_cast<std::size_t>(i)];
        if (st != BoundState::kFree) {
            xb(i) = st == BoundState::kAtUpper ? qp.upper(i) : qp.lower(i);
        }
    }
    const Vec hxb = qp.H.selfadjointView<Eigen::Upper>() * xb;
    Mat ht = Mat::Zero(nf, nf); // H_FF + delta I, both triangles
    for (Index i = 0; i < n; ++i) {
        const Index pi = fpos_[static_cast<std::size_t>(i)];
        if (pi < 0) {
            continue;
        }
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            const Index j = it.col();
            const Index pj = fpos_[static_cast<std::size_t>(j)];
            if (j < i || pj < 0) {
                continue; // the upper triangle only (H's contract)
            }
            ht(pi, pj) = it.value();
            ht(pj, pi) = it.value();
        }
    }
    Vec r(nf);
    for (Index a = 0; a < nf; ++a) {
        const Index i = frow_[static_cast<std::size_t>(a)];
        ht(a, a) += delta;
        r(a) = -qp.g(i) - hxb(i) + delta * x_k(i);
    }
    Vec b(m);
    for (Index k = 0; k < m; ++k) {
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        const bool eq = c.kind == WsMember::Kind::kEq;
        const SpMatRM &A = eq ? qp.Ae : qp.Ai;
        const double rhs = eq ? qp.be(c.idx) : qp.bi(c.idx);
        b(k) = (rhs - A.row(c.idx).dot(xb)) / cnorm_[static_cast<std::size_t>(k)];
    }
    const auto Y = q_.leftCols(m);
    const auto Z = q_.rightCols(nz);
    const auto R = t_.topLeftCorner(m, m).triangularView<Eigen::Upper>();
    linear::DenseSymmetricFactor hz;
    if (nz > 0) {
        Mat hr = Z.transpose() * ht * Z;
        hr = (0.5 * (hr + hr.transpose())).eval();
        if (!hr.allFinite()) {
            out.outcome = NullspaceEqp::Outcome::kNonFinite;
            return out;
        }
        if (hz.try_factorize(hr, linear::Triangle::kUpper) ==
            linear::DenseFactorizeOutcome::kExactlySingular) {
            out.outcome = NullspaceEqp::Outcome::kSingular;
            return out;
        }
        const std::optional<linear::BunchKaufmanBlockEvidence> ev = hz.block_evidence();
        if (!ev.has_value()) {
            out.outcome = NullspaceEqp::Outcome::kNonFinite;
            return out;
        }
        out.indefinite = ev->neg_eigs > 0;
    }
    // One solve of the system through the factors: (dx, dl) for residuals (rd, rp).
    const auto solve = [&](const Vec &rd, const Vec &rp, Vec &dx, Vec &dl) {
        const Vec w = R.transpose().solve(rp);
        dx = Y * w;
        if (nz > 0) {
            const Vec t = Z.transpose() * (rd - ht * dx);
            Mat p(nz, 1);
            hz.solve(t, p);
            dx += Z * p.col(0);
        }
        dl = R.solve(Vec(Y.transpose() * (rd - ht * dx)));
    };
    Vec x;
    Vec lam;
    solve(r, b, x, lam);
    // THE REFINEMENT STEP, against the EXPLICIT rows (A' as held, not Q T): the face residual
    // of a Givens-updated factor is what it removes.
    {
        Vec dx;
        Vec dl;
        solve(Vec(r - ht * x - at_ * lam), Vec(b - at_.transpose() * x), dx, dl);
        x += dx;
        lam += dl;
    }
    if (!x.allFinite() || !lam.allFinite()) {
        out.outcome = NullspaceEqp::Outcome::kNonFinite;
        return out;
    }
    out.x = xb;
    for (Index a = 0; a < nf; ++a) {
        out.x(frow_[static_cast<std::size_t>(a)]) = x(a);
    }
    const std::vector<Index> &aw = ws.active_ineq();
    out.lambda_e = Vec::Zero(qp.me());
    out.lambda_w = Vec::Zero(static_cast<Index>(aw.size()));
    for (Index k = 0; k < m; ++k) {
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        const double v = lam(k) / cnorm_[static_cast<std::size_t>(k)];
        if (c.kind == WsMember::Kind::kEq) {
            out.lambda_e(c.idx) = v;
        } else {
            const auto it = std::lower_bound(aw.begin(), aw.end(), c.idx);
            out.lambda_w(static_cast<Index>(it - aw.begin())) = v;
        }
    }
    out.outcome = NullspaceEqp::Outcome::kSolved;
    return out;
}

void DenseIndependence::sync(const QpProblem &qp, const WorkingSet &ws, QpCounters &counters) {
    if (!built_ || ws.n() != n_) {
        rebuild(qp, ws, counters);
        return;
    }
    const std::vector<Index> &aw = ws.active_ineq();
    const std::vector<BoundState> &bs = ws.bound_state();
    bool dropped = false;
    // Drops: a row leaves, a pin is freed.
    for (Index k = m_ - 1; k >= 0; --k) {
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        if (c.kind == WsMember::Kind::kRow && !std::binary_search(aw.begin(), aw.end(), c.idx)) {
            delete_column(k, counters);
            dropped = true;
        }
    }
    for (Index j = 0; j < n_; ++j) {
        if (fpos_[static_cast<std::size_t>(j)] < 0 &&
            bs[static_cast<std::size_t>(j)] == BoundState::kFree) {
            add_free_row(qp, j, counters);
            dropped = true;
        }
    }
    if (dropped) {
        measured_ = false;
        sigma_hi_ = m_ == 0 ? kInf : 1.0; // sigma_lo survives a drop (interlacing)
        if (m_ == 0) {
            sigma_lo_ = kInf;
        }
        settle_state(counters);
        if (degraded_) {
            remeasure(counters); // a drop while DEGRADED may restore NORMAL (design rev 3.4)
        }
    }
    // Growth: a pin joins, a row joins.
    const auto grow = [&](bool is_ineq, Index idx) {
        const std::uint64_t fp = fingerprint();
        const auto it = std::find_if(approved_.begin(), approved_.end(), [&](const Approval &a) {
            return a.is_ineq == is_ineq && a.idx == idx && a.base == fp;
        });
        double lo = 0.0;
        double hi = 0.0;
        bool certified = false;
        if (it != approved_.end()) {
            lo = it->sig_lo;
            hi = it->sig_hi;
            certified = true;
        } else {
            ++counters.indep_ungated_growth;
            IndepReading r = reading(candidate(qp, is_ineq, idx));
            classify(r);
            if (r.verdict == IndepVerdict::kIndependent) {
                lo = r.sig_lo;
                hi = r.sig_hi;
                certified = true;
            }
        }
        if (is_ineq) {
            cnorm_.push_back(inorm_(idx));
            add_column(candidate(qp, true, idx), {WsMember::Kind::kRow, idx}, counters);
        } else {
            delete_free_row(fpos_[static_cast<std::size_t>(idx)], counters);
        }
        measured_ = false;
        if (certified) {
            sigma_lo_ = lo;
            sigma_hi_ = hi;
            if (lo < tau_) {
                degraded_ = true; // a forced exit's growth (design rev C4 E4)
            } else {
                settle_state(counters);
            }
        } else {
            unread_ = true;
            unread_by_growth_ = true;
            sigma_lo_ = 0.0;
            sigma_hi_ = std::min(sigma_hi_, 1.0);
        }
    };
    for (Index j = 0; j < n_; ++j) {
        if (fpos_[static_cast<std::size_t>(j)] >= 0 &&
            bs[static_cast<std::size_t>(j)] != BoundState::kFree) {
            grow(false, j);
        }
    }
    for (const Index r : aw) {
        const bool held = std::any_of(cols_.begin(), cols_.end(), [&](const WsMember &c) {
            return c.kind == WsMember::Kind::kRow && c.idx == r;
        });
        if (!held) {
            grow(true, r);
        }
    }
    approved_.clear();
    if (updates_ >= kDenseIndependenceRefresh) {
        refactor(counters);
    }
}

bool DenseIndependence::exchange_retest(const QpProblem &qp, bool leaver_is_ineq, Index leaver,
                                        bool is_ineq, Index idx, QpCounters &counters, bool floor) {
    bool bracketed = m_ > 0 && m_ <= nf_ && sigma_lo_ > 0.0 && std::isfinite(sigma_lo_);
    Index kj = -1;
    for (Index k = 0; leaver_is_ineq && k < m_; ++k) {
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        if (c.kind == WsMember::Kind::kRow && c.idx == leaver) {
            kj = k;
            break;
        }
    }
    if (floor) {
        // THE DEGRADED EXCHANGE's sign certificate (the header): no certified coefficient, no
        // exchange.
        const Vec a = candidate(qp, is_ineq, idx);
        // The certificate read with the bracket's lower end @p sig (design rev 2 R2 (2b): a refusal
        // re-measures only when it would pass at sigma_hi).
        const auto coefficient_certified = [&](double sig) {
            if (!(m_ > 0 && m_ <= nf_ && sig > 0.0 && std::isfinite(sig))) {
                return false;
            }
            const IndepReading r = reading(a);
            const double err = r.g_norm / (sig * sig) + r.phi;
            bool certified = false;
            if (leaver_is_ineq) {
                certified = kj >= 0 && std::abs(r.c(kj)) - err > 0.0;
            } else if (fpos_[static_cast<std::size_t>(leaver)] < 0) {
                // The pin's coefficient: the candidate's residual on its column, a_j - b_j'c.
                double bsq = 0.0;
                double bc = 0.0;
                double babs = 0.0;
                for (Index k = 0; k < m_; ++k) {
                    const WsMember &c = cols_[static_cast<std::size_t>(k)];
                    const SpMatRM &A = c.kind == WsMember::Kind::kEq ? qp.Ae : qp.Ai;
                    const double b = A.coeff(c.idx, leaver) / cnorm_[static_cast<std::size_t>(k)];
                    bsq += b * b;
                    bc += b * r.c(k);
                    babs += std::abs(b * r.c(k));
                }
                const double aj = is_ineq ? qp.Ai.coeff(idx, leaver) / inorm_(idx) : 0.0;
                const double round =
                    kDenseFloorKappa * static_cast<double>(m_ + 1) * kEps * (std::abs(aj) + babs);
                certified = std::abs(aj - bc) - std::sqrt(bsq) * err - round > 0.0;
            }
            return certified && std::isfinite(err);
        };
        bool certified = coefficient_certified(sigma_lo_);
        if (!certified && !measured_ && sigma_hi_ > sigma_lo_ && coefficient_certified(sigma_hi_)) {
            // Design rev 2 (s1i) defect 3: err divides by sigma_lo^2, and a bracket carried
            // across drops and certified growth decays; a refusal on it is the bracket's, not the
            // coefficient's. Re-measure once, then certify (QpCounters::indep_floor_remeasures).
            ++counters.indep_floor_remeasures;
            remeasure(counters);
            bracketed = m_ > 0 && m_ <= nf_ && sigma_lo_ > 0.0 && std::isfinite(sigma_lo_);
            certified = coefficient_certified(sigma_lo_);
        }
        if (!certified) {
            return false;
        }
    }
    const double t_x = floor ? kDenseFloorTol : tau_;
    double lemma_lo = 0.0; // the lemma's bound on N' when it was read (defect 4's memo)
    // THE EXCHANGE LEMMA (design rev C4 E2(i); the header): a row leaver, before any copy.
    if (bracketed && kj >= 0) {
        const Vec a = candidate(qp, is_ineq, idx);
        const IndepReading r = reading(a);
        const double err = r.g_norm / (sigma_lo_ * sigma_lo_) + r.phi;
        const double cj = std::abs(r.c(kj)) - err;
        if (cj > 0.0 && std::isfinite(cj)) {
            const double ce = r.c_norm + err;
            const double lo = sigma_lo_ * cj / std::sqrt(1.0 + ce * ce);
            lemma_lo = lo;
            if (lo >= t_x) {
                ++counters.indep_exchange_lemma_passes;
                approved_.push_back({is_ineq, idx, lo, 1.0, fingerprint_without_row(leaver)});
#ifdef HVEN_TESTING
                if (testing::QpIndepSeam::on_test) {
                    // The oracle reads N' itself: A' without the leaver, the candidate, and
                    // the certified bound as an INDEPENDENT reading against T_x.
                    IndepReading lr = r;
                    lr.verdict = IndepVerdict::kIndependent;
                    lr.sig_lo = lo;
                    lr.sig_hi = 1.0;
                    lr.target = t_x;
                    testing::QpIndepSeam::on_test(remove_row_col(at_, -1, kj), a, lr);
                }
#endif
                return true;
            }
        }
    }
    DenseIndependence copy = *this;
    copy.approved_.clear();
    if (leaver_is_ineq) {
        for (Index k = 0; k < copy.m_; ++k) {
            const WsMember &c = copy.cols_[static_cast<std::size_t>(k)];
            if (c.kind == WsMember::Kind::kRow && c.idx == leaver) {
                copy.delete_column(k, counters);
                break;
            }
        }
    } else if (copy.fpos_[static_cast<std::size_t>(leaver)] < 0) {
        copy.add_free_row(qp, leaver, counters);
    }
    copy.measured_ = false;
    copy.sigma_hi_ = copy.m_ == 0 ? kInf : 1.0;
    if (copy.m_ == 0) {
        copy.sigma_lo_ = kInf;
    }
    IndepReading r;
    bool pass = false;
    if (!floor) {
        r = copy.test(qp, is_ineq, idx, counters);
        pass = r.verdict == IndepVerdict::kIndependent;
    } else {
        // The grown set's bound against the floor alone; one re-measure when the copy's bracket
        // is the binding term.
        const Vec a = copy.candidate(qp, is_ineq, idx);
        r = copy.reading(a);
        copy.classify(r);
        if (!(r.sig_lo >= kDenseFloorTol) && copy.remeasure_changes_verdict(r, true)) {
            copy.remeasure(counters);
            copy.reread_after_remeasure(r);
        }
        pass = r.verdict != IndepVerdict::kDependent && r.sig_lo >= kDenseFloorTol;
#ifdef HVEN_TESTING
        if (pass && testing::QpIndepSeam::on_test) {
            IndepReading fr = r; // checked by the oracle as an admission against the floor
            fr.verdict = IndepVerdict::kIndependent;
            fr.target = kDenseFloorTol;
            testing::QpIndepSeam::on_test(copy.at_, a, fr);
        }
#endif
    }
    cache_ = std::move(copy.cache_);
    cache_next_ = copy.cache_next_;
    if (!pass) {
        // Design rev 2 defect 4: a target refusal the floor mode would repeat on this set and
        // bracket (the same copy reading; its re-measure condition already spent or false; no lemma
        // bound at the floor) is remembered, and the degraded exchange skips the leaver.
        const bool floor_final =
            !floor && !(lemma_lo >= kDenseFloorTol) &&
            (r.verdict == IndepVerdict::kDependent ||
             (!(r.sig_lo >= kDenseFloorTol) && !copy.remeasure_changes_verdict(r, true)));
        if (floor_final) {
            if (floor_refused_.size() >= 64) {
                floor_refused_.clear();
            }
            floor_refused_.push_back(
                {fingerprint(), sigma_lo_, leaver_is_ineq, leaver, is_ineq, idx});
        }
        return false;
    }
    approved_.push_back({is_ineq, idx, r.sig_lo, r.sig_hi, copy.fingerprint()});
    return true;
}

Index DenseIndependence::floor_refused_leavers(bool is_ineq, Index idx,
                                               std::vector<std::pair<bool, Index>> &out) const {
    Index added = 0;
    if (floor_refused_.empty()) {
        return added;
    }
    const std::uint64_t fp = fingerprint();
    for (const FloorRefusal &f : floor_refused_) {
        if (f.fp != fp || f.sigma_lo != sigma_lo_ || f.is_ineq != is_ineq || f.idx != idx) {
            continue; // another set, a re-measured bracket, or another candidate
        }
        const std::pair<bool, Index> key{f.leaver_is_ineq, f.leaver};
        if (std::find(out.begin(), out.end(), key) == out.end()) {
            out.push_back(key);
            ++added;
        }
    }
    return added;
}

bool DenseIndependence::forced_admission(const QpProblem &qp, bool is_ineq, Index idx,
                                         QpCounters &counters) {
    const Vec a = candidate(qp, is_ineq, idx);
    IndepReading r = reading(a);
    classify(r);
    if (!(r.sig_lo >= kDenseFloorTol) && remeasure_changes_verdict(r, true)) {
        remeasure(counters); // the bracket is the binding term
        reread_after_remeasure(r);
    }
    if (r.verdict == IndepVerdict::kDependent || !(r.sig_lo >= kDenseFloorTol)) {
        return false;
    }
#ifdef HVEN_TESTING
    if (testing::QpIndepSeam::on_test) {
        IndepReading fr = r; // checked by the oracle as an admission against the floor
        fr.verdict = IndepVerdict::kIndependent;
        fr.target = kDenseFloorTol;
        testing::QpIndepSeam::on_test(at_, a, fr);
    }
#endif
    approved_.push_back({is_ineq, idx, r.sig_lo, r.sig_hi, fingerprint()});
    return true;
}

DepTest DenseIndependence::to_dep_test(const QpProblem &qp, const WorkingSet &ws,
                                       const IndepReading &r, bool is_ineq, Index idx) const {
    const Index n = qp.n();
    const std::vector<Index> &aw = ws.active_ineq();
    DepTest t;
    t.v_e = Vec::Zero(qp.me());
    t.v_w = Vec::Zero(static_cast<Index>(aw.size()));
    t.v_pin = Vec::Zero(n);
    t.verdict =
        r.verdict == IndepVerdict::kIndependent ? DepVerdict::kIndependent : DepVerdict::kDependent;
    t.inexact = r.verdict != IndepVerdict::kIndependent && !r.witnessed;
    // The candidate in full space and its own scale (a pin: 1).
    Vec res = Vec::Zero(n);
    double anorm = 1.0;
    if (is_ineq) {
        anorm = inorm_(idx);
        for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
            res(it.col()) = it.value();
        }
    } else {
        res(idx) = 1.0;
    }
    const double cut =
        kDenseCoeffEpsFactor * kEps * (r.c.size() > 0 ? r.c.lpNorm<Eigen::Infinity>() : 0.0);
    for (Index k = 0; k < r.c.size(); ++k) {
        const double ck = r.c(k);
        if (!(std::abs(ck) > cut)) {
            continue; // eps_den: too small to name a leaver
        }
        const WsMember &c = cols_[static_cast<std::size_t>(k)];
        const double v = ck * anorm / cnorm_[static_cast<std::size_t>(k)];
        const SpMatRM &A = c.kind == WsMember::Kind::kEq ? qp.Ae : qp.Ai;
        if (c.kind == WsMember::Kind::kEq) {
            t.v_e(c.idx) = v;
        } else {
            const auto it = std::lower_bound(aw.begin(), aw.end(), c.idx);
            if (it == aw.end() || *it != c.idx) {
                throw std::logic_error(fmt::format(
                    "DenseIndependence::to_dep_test: row {} is not in the working set", c.idx));
            }
            t.v_w(static_cast<Index>(it - aw.begin())) = v;
        }
        for (SpMatRM::InnerIterator it(A, c.idx); it; ++it) {
            res(it.col()) -= v * it.value();
        }
    }
    for (Index j = 0; j < n; ++j) {
        if (ws.bound_state()[static_cast<std::size_t>(j)] != BoundState::kFree) {
            t.v_pin(j) = res(j); // the pins absorb the pinned columns exactly
        }
    }
    // rho in the candidate's FULL-column units (the implied test's convention): the reading's
    // rho is relative to the candidate's B norm (over F0); a row with mass on fixed columns is
    // rescaled by its F0 norm over its full norm (a row without such mass, and a pin, as read).
    t.rho = r.rho;
    if (is_ineq && ifix_[static_cast<std::size_t>(idx)] != 0) {
        double full_sq = 0.0;
        for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
            full_sq += it.value() * it.value();
        }
        const double full = std::sqrt(full_sq);
        if (full > 0.0 && std::isfinite(full)) {
            t.rho = r.rho * (anorm / full);
        }
    }
    return t;
}

IndepSetReading DenseIndependence::read_set(const QpProblem &qp, const WorkingSet &ws,
                                            const Vec &shift, const QpOptions &opts,
                                            QpCounters &counters) {
    rebuild(qp, ws, counters);
    ++counters.indep_readings;
    IndepSetReading out;
    if (m_ == 0) {
        unread_ = false;
        unread_by_growth_ = false;
        measured_ = true;
        degraded_ = false;
        out.sigma_min = kInf;
        return out;
    }
    Vec s;
    Mat v;
    if (nf_ == 0) {
        s = Vec(0);
        v = Mat::Identity(m_, m_);
    } else if (hven::linear::dense_svd_right(at_, s, v, 1) != 0 || !s.allFinite()) {
        out.outcome = IndepSetReading::Outcome::kRefused;
        return out;
    }
    const double smin = m_ > nf_ || s.size() == 0 ? 0.0 : s.minCoeff();
    const double err = kDenseFloorKappa * static_cast<double>(nf_ + m_) * kEps *
                       std::sqrt(static_cast<double>(m_));
    sigma_lo_ = std::max(0.0, smin - err);
    sigma_hi_ = smin + err;
    measured_ = true;
    cache_store();
    out.sigma_min = smin;
    if (sigma_lo_ >= tau_) {
        unread_ = false;
        unread_by_growth_ = false;
        settle_state(counters);
        return out;
    }
    std::vector<Index> nulls;
    for (Index k = 0; k < m_; ++k) {
        if (k >= s.size() || s(k) < tau_ + err) {
            nulls.push_back(k);
        }
    }
    Eigen::MatrixXd Y(m_, static_cast<Index>(nulls.size()));
    for (std::size_t q = 0; q < nulls.size(); ++q) {
        Y.col(static_cast<Index>(q)) = v.col(nulls[q]);
    }
    out.release = rank_release_from_null(qp, ws, shift, opts, Y);
    switch (out.release.outcome) {
    case RankRepair::Outcome::kRelease:
        out.outcome = IndepSetReading::Outcome::kRelease;
        counters.indep_reading_releases += static_cast<Index>(out.release.release.size());
        break;
    case RankRepair::Outcome::kStuck:
        out.outcome = IndepSetReading::Outcome::kStuck;
        ++counters.indep_reading_stuck;
        break;
    case RankRepair::Outcome::kFullRank:
        out.outcome = IndepSetReading::Outcome::kFixedPart;
        ++counters.indep_fixed_part_readings;
        break;
    case RankRepair::Outcome::kRefused:
        out.outcome = IndepSetReading::Outcome::kRefused;
        break;
    }
    if ((out.outcome == IndepSetReading::Outcome::kStuck ||
         out.outcome == IndepSetReading::Outcome::kFixedPart) &&
        sigma_lo_ >= kDenseFloorTol && m_ <= nf_) {
        // Design rev C3: certified full rank above the hard floor -- held, read, DEGRADED.
        out.outcome = IndepSetReading::Outcome::kDegraded;
        degraded_ = true;
        unread_ = false;
        unread_by_growth_ = false;
        ++counters.indep_degraded_readings;
    }
    return out;
}

} // namespace hven::detail
