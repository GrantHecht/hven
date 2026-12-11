// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// QP-INDEP SPIKE (D2 stage 1): THROWAWAY measurement prototype; see qp_indep_spike.h. NOT FOR MERGE.
// Textually included at the end of ws_independence.cpp (so the PCH membership list is untouched).

#include <hven/detail/qp/walk/qp_indep_spike.h>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>

#include <Eigen/Dense>
#include <Eigen/SVD>

#include <hven/detail/linear/dense_spectral.h>

namespace hven::detail::indep_spike {

Mode mode() {
    static const Mode m = [] {
        const char *e = std::getenv("HVEN_QPINDEP");
        if (e == nullptr) {
            return Mode::kOff;
        }
        if (std::strcmp(e, "shadow") == 0) {
            return Mode::kShadow;
        }
        if (std::strcmp(e, "elim") == 0) {
            return Mode::kElim;
        }
        if (std::strcmp(e, "on") == 0) {
            return Mode::kOn;
        }
        if (std::strcmp(e, "orc") == 0) {
            return Mode::kOrc;
        }
        if (std::strcmp(e, "bre") == 0) {
            return Mode::kBre;
        }
        if (std::strcmp(e, "s0") == 0) {
            return Mode::kS0;
        }
        return Mode::kOff;
    }();
    return m;
}

bool oracle_enabled() {
    static const bool b = [] {
        const char *e = std::getenv("HVEN_QPINDEP_ORACLE");
        return e != nullptr && e[0] == '1';
    }();
    return b;
}

double tau_ind() {
    static const double t = [] {
        const char *e = std::getenv("HVEN_QPINDEP_TAU");
        return e != nullptr ? std::strtod(e, nullptr) : 1e-10;
    }();
    return t;
}

bool strict() {
    static const bool b = [] {
        const char *e = std::getenv("HVEN_QPINDEP_STRICT");
        return e != nullptr && e[0] == '1';
    }();
    return b;
}

void log(const char *fmt, ...) {
    // The path is re-read per call: the oracle replay points it at a per-arm file (S0).
    static std::mutex mu;
    static FILE *f = nullptr;
    static std::string open_path;
    const std::lock_guard<std::mutex> lock(mu);
    const char *p = std::getenv("HVEN_QPINDEP_LOG");
    if (p == nullptr) {
        return;
    }
    if (open_path != p) {
        if (f != nullptr) {
            std::fclose(f);
        }
        f = std::fopen(p, "a");
        open_path = p;
    }
    if (f == nullptr) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fflush(f);
}

void DenseOracle::build(const QpProblem &qp, const WorkingSet &ws) {
    built = true;
    const Index n = qp.n();
    const std::vector<Index> &aw = ws.active_ineq();
    fpos.assign(static_cast<std::size_t>(n), -1);
    nfree = 0;
    for (Index i = 0; i < n; ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] == BoundState::kFree) {
            fpos[static_cast<std::size_t>(i)] = nfree++;
        }
    }
    m = qp.me() + static_cast<Index>(aw.size());
    const double mm = static_cast<double>(m);
    const double nf = static_cast<double>(nfree);
    if (mm * nf * std::min(mm, nf) > kCostCap) {
        skipped = true;
        return;
    }
    rank = 0;
    if (m == 0 || nfree == 0) {
        U.resize(nfree, 0);
        return;
    }
    Eigen::MatrixXd Mt = Eigen::MatrixXd::Zero(nfree, m); // M_F^T, columns = normalized rows
    Index col = 0;
    for (Index r = 0; r < qp.me(); ++r, ++col) {
        double nrm2 = 0.0;
        for (SpMatRM::InnerIterator it(qp.Ae, r); it; ++it) {
            nrm2 += it.value() * it.value();
        }
        const double nrm = std::sqrt(nrm2);
        if (nrm > 0.0) {
            for (SpMatRM::InnerIterator it(qp.Ae, r); it; ++it) {
                const Index p = fpos[static_cast<std::size_t>(it.col())];
                if (p >= 0) {
                    Mt(p, col) = it.value() / nrm;
                }
            }
        }
    }
    for (const Index r : aw) {
        double nrm2 = 0.0;
        for (SpMatRM::InnerIterator it(qp.Ai, r); it; ++it) {
            nrm2 += it.value() * it.value();
        }
        const double nrm = std::sqrt(nrm2);
        if (nrm > 0.0) {
            for (SpMatRM::InnerIterator it(qp.Ai, r); it; ++it) {
                const Index p = fpos[static_cast<std::size_t>(it.col())];
                if (p >= 0) {
                    Mt(p, col) = it.value() / nrm;
                }
            }
        }
        ++col;
    }
    // Exactly-zero columns (a row whose nonzeros all sit at pinned columns: structurally dependent)
    // are counted as deficiency directly and left out of the SVD (BDCSVD's deflation returned NaN on
    // them under this build's fast-math); a NaN result falls back to JacobiSVD.
    std::vector<Index> keep;
    for (Index c = 0; c < m; ++c) {
        if (Mt.col(c).squaredNorm() > 0.0) {
            keep.push_back(c);
        }
    }
    Eigen::MatrixXd Mk(nfree, static_cast<Index>(keep.size()));
    for (std::size_t k = 0; k < keep.size(); ++k) {
        Mk.col(static_cast<Index>(k)) = Mt.col(keep[k]);
    }
    if (Mk.cols() == 0) {
        U.resize(nfree, 0);
        return;
    }
    Eigen::VectorXd s;
    Eigen::MatrixXd Uf;
    {
        Eigen::BDCSVD<Eigen::MatrixXd, Eigen::ComputeThinU> svd(Mk);
        s = svd.singularValues();
        Uf = svd.matrixU();
    }
    if (!s.allFinite() || !Uf.allFinite()) {
        Eigen::JacobiSVD<Eigen::MatrixXd, Eigen::ComputeThinU> jsvd(Mk);
        s = jsvd.singularValues();
        Uf = jsvd.matrixU();
        jacobi_fallbacks++;
    }
    const double smax = s.size() > 0 ? s(0) : 0.0;
    if (!(smax > 0.0) || !s.allFinite() || !Uf.allFinite()) {
        skipped = true;
        return;
    }
    for (Index k = 0; k < s.size(); ++k) {
        if (s(k) > kRankRel * smax) {
            rank = k + 1;
        }
    }
    smin_rel = rank > 0 ? s(rank - 1) / smax : 0.0;
    snext_rel = rank < s.size() ? s(rank) / smax : 0.0;
    U = Uf.leftCols(rank);
}

double DenseOracle::distance(const QpProblem &qp, bool is_ineq, Index idx) const {
    if (!built || skipped) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    Eigen::VectorXd a = Eigen::VectorXd::Zero(nfree);
    double anorm2 = 0.0;
    if (is_ineq) {
        for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
            anorm2 += it.value() * it.value();
            const Index p = fpos[static_cast<std::size_t>(it.col())];
            if (p >= 0) {
                a(p) = it.value();
            }
        }
    } else {
        anorm2 = 1.0;
        const Index p = fpos[static_cast<std::size_t>(idx)];
        if (p >= 0) {
            a(p) = 1.0;
        }
    }
    if (!(anorm2 > 0.0)) {
        return 0.0;
    }
    Eigen::VectorXd r = a;
    if (rank > 0) {
        r -= U * (U.transpose() * a);
    }
    return r.norm() / std::sqrt(anorm2);
}

char oracle_class(double d) {
    if (std::isnan(d)) {
        return '-';
    }
    if (d <= 1e-9) {
        return 'D';
    }
    if (d >= 1e-6) {
        return 'I';
    }
    return 'N';
}

// ---- S0 logging ------------------------------------------------------------------------------

thread_local char g_site = '?';

namespace {
struct MemberSnap {
    bool have = false;
    std::vector<BoundState> bs;
    std::vector<Index> rows;
};
thread_local MemberSnap g_snap;

void append(std::string &out, const char *fmt, long long v) {
    char buf[48];
    std::snprintf(buf, sizeof buf, fmt, v);
    out += buf;
}

// The dense reading of a working set (rows over their full-column 2-norms, restricted to the free
// columns): thin SVD of M_F^T, cached on the set.
struct WsSvd {
    const QpProblem *qp = nullptr;
    std::vector<BoundState> bs;
    std::vector<Index> rows;
    bool skipped = false;
    Index m = 0;
    Index nfree = 0;
    std::vector<Index> fpos;
    Eigen::MatrixXd Mt; // nfree x m
    Eigen::VectorXd s;
    Eigen::MatrixXd V;  // m x m
    double sig_min = 0.0;
};
thread_local WsSvd g_wsvd;

void add_row(Eigen::MatrixXd &Mt, Index col, const SpMatRM &A, Index r,
             const std::vector<Index> &fpos) {
    double nrm2 = 0.0;
    for (SpMatRM::InnerIterator it(A, r); it; ++it) {
        nrm2 += it.value() * it.value();
    }
    const double nrm = std::sqrt(nrm2);
    if (!(nrm > 0.0)) {
        return;
    }
    for (SpMatRM::InnerIterator it(A, r); it; ++it) {
        const Index p = fpos[static_cast<std::size_t>(it.col())];
        if (p >= 0) {
            Mt(p, col) = it.value() / nrm;
        }
    }
}

double smallest_sv(const Eigen::MatrixXd &M) {
    if (M.cols() == 0) {
        return std::numeric_limits<double>::infinity();
    }
    if (M.rows() < M.cols()) {
        return 0.0;
    }
    Vec sv;
    Mat v;
    if (hven::linear::dense_svd_right(M, sv, v, 1) != 0 || sv.size() == 0) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return sv.minCoeff();
}

// Builds (or reuses) the dense reading of `ws`: LAPACK dgesvd of M_F^T for the singular values
// and the right vectors (U is never formed: U' a = S^-1 V' M_F a).
WsSvd &ws_svd(const QpProblem &qp, const WorkingSet &ws) {
    WsSvd &w = g_wsvd;
    if (w.qp == &qp && w.bs == ws.bound_state() && w.rows == ws.active_ineq()) {
        return w;
    }
    w = WsSvd{};
    w.qp = &qp;
    w.bs = ws.bound_state();
    w.rows = ws.active_ineq();
    const Index n = qp.n();
    w.fpos.assign(static_cast<std::size_t>(n), -1);
    for (Index i = 0; i < n; ++i) {
        if (w.bs[static_cast<std::size_t>(i)] == BoundState::kFree) {
            w.fpos[static_cast<std::size_t>(i)] = w.nfree++;
        }
    }
    w.m = qp.me() + static_cast<Index>(w.rows.size());
    const double mm = static_cast<double>(w.m);
    const double nf = static_cast<double>(w.nfree);
    if (mm * nf * std::min(mm, nf) > DenseOracle::kCostCap) {
        w.skipped = true;
        return w;
    }
    w.Mt = Eigen::MatrixXd::Zero(w.nfree, w.m);
    Index col = 0;
    for (Index r = 0; r < qp.me(); ++r) {
        add_row(w.Mt, col++, qp.Ae, r, w.fpos);
    }
    for (const Index r : w.rows) {
        add_row(w.Mt, col++, qp.Ai, r, w.fpos);
    }
    if (w.m > 0 && w.nfree > 0) {
        Vec sv;
        Mat v;
        if (hven::linear::dense_svd_right(w.Mt, sv, v, 1) != 0) {
            w.skipped = true;
            return w;
        }
        w.s = Eigen::VectorXd::Zero(w.m);
        w.s.head(sv.size()) = sv;
        w.V = v;
        w.sig_min = w.m > w.nfree ? 0.0 : sv.minCoeff();
    } else {
        w.sig_min = w.m == 0 ? std::numeric_limits<double>::infinity() : 0.0;
    }
    return w;
}
} // namespace

void reset_members() {
    g_snap = MemberSnap{};
    g_wsvd = WsSvd{};
}

void log_members(const WorkingSet &ws, long long minor) {
    const std::vector<BoundState> &bs = ws.bound_state();
    const std::vector<Index> &rows = ws.active_ineq();
    std::string out;
    if (!g_snap.have) {
        out = "E " + std::to_string(minor) + " r";
        for (const Index r : rows) {
            append(out, " %lld", static_cast<long long>(r));
        }
        out += " p";
        for (std::size_t i = 0; i < bs.size(); ++i) {
            if (bs[i] != BoundState::kFree) {
                append(out, " %lld", static_cast<long long>(i));
            }
        }
    } else {
        std::string d;
        std::size_t a = 0;
        std::size_t b = 0;
        const std::vector<Index> &pr = g_snap.rows;
        while (a < pr.size() || b < rows.size()) {
            if (b >= rows.size() || (a < pr.size() && pr[a] < rows[b])) {
                append(d, " -r%lld", static_cast<long long>(pr[a++]));
            } else if (a >= pr.size() || rows[b] < pr[a]) {
                append(d, " +r%lld", static_cast<long long>(rows[b++]));
            } else {
                ++a;
                ++b;
            }
        }
        for (std::size_t i = 0; i < bs.size(); ++i) {
            const bool was = g_snap.bs[i] != BoundState::kFree;
            const bool is = bs[i] != BoundState::kFree;
            if (was != is) {
                append(d, is ? " +p%lld" : " -p%lld", static_cast<long long>(i));
            }
        }
        if (d.empty()) {
            return;
        }
        out = "M " + std::to_string(minor) + d;
    }
    g_snap.have = true;
    g_snap.bs = bs;
    g_snap.rows = rows;
    log("%s", out.c_str());
}

void log_pass_rank(const QpProblem &qp, const WorkingSet &ws, long long minor) {
    WsSvd &w = ws_svd(qp, ws);
    Index rank = 0;
    double smax = w.s.size() > 0 ? w.s.maxCoeff() : 0.0;
    for (Index k = 0; k < w.s.size(); ++k) {
        rank += w.s(k) > DenseOracle::kRankRel * smax ? 1 : 0;
    }
    log("P %lld 0 %lld %lld %lld %.3e 0 %d", minor, static_cast<long long>(w.m),
        static_cast<long long>(w.nfree), static_cast<long long>(rank), w.sig_min,
        w.skipped ? 1 : 0);
}

void log_add(long long minor, char site, bool is_ineq, Index idx) {
    log("A %lld %c %c %lld", minor, site, is_ineq ? 'r' : 'p', static_cast<long long>(idx));
}

void log_candidate(const QpProblem &qp, const WorkingSet &ws, long long minor, bool is_ineq,
                   Index idx, char prod, double prod_rho) {
    if (!oracle_enabled()) {
        return;
    }
    WsSvd &w = ws_svd(qp, ws);
    const char kind = is_ineq ? 'r' : 'p';
    if (w.skipped) {
        log("Q %lld %c %c %lld %c %.3e skip", minor, g_site, kind, static_cast<long long>(idx), prod,
            prod_rho);
        return;
    }
    // The candidate, as the members: a row over its full-column 2-norm, restricted to F; a pin e_j.
    Eigen::VectorXd a = Eigen::VectorXd::Zero(w.nfree);
    if (is_ineq) {
        double nrm2 = 0.0;
        for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
            nrm2 += it.value() * it.value();
        }
        const double nrm = std::sqrt(nrm2);
        if (nrm > 0.0) {
            for (SpMatRM::InnerIterator it(qp.Ai, idx); it; ++it) {
                const Index p = w.fpos[static_cast<std::size_t>(it.col())];
                if (p >= 0) {
                    a(p) = it.value() / nrm;
                }
            }
        }
    } else if (w.fpos[static_cast<std::size_t>(idx)] >= 0) {
        a(w.fpos[static_cast<std::size_t>(idx)]) = 1.0;
    }
    // c = pinv(M_F^T) a (cut 1e-14 sigma_max), r = a - M_F^T c.
    Eigen::VectorXd c = Eigen::VectorXd::Zero(w.m);
    if (w.m > 0 && w.nfree > 0) {
        const double cut = 1e-14 * w.s.maxCoeff();
        const Eigen::VectorXd va = w.V.transpose() * (w.Mt.transpose() * a);
        for (Index k = 0; k < w.s.size(); ++k) {
            if (w.s(k) > cut) {
                c += w.V.col(k) * (va(k) / (w.s(k) * w.s(k)));
            }
        }
    }
    const Eigen::VectorXd r = w.m > 0 && w.nfree > 0 ? Eigen::VectorXd(a - w.Mt * c) : a;
    const double rho = r.norm();
    const double c2 = c.norm();
    const double c1 = c.lpNorm<1>();
    constexpr double kEps = std::numeric_limits<double>::epsilon();
    const double phi = 10.0 * static_cast<double>(w.nfree + w.m) * kEps * (1.0 + c1);
    const double den = std::sqrt(1.0 + c2 * c2);
    const double s_hi = (rho + phi) / den;
    const double s_lo = std::max(0.0, rho - phi) / den;
    const double tau = [] {
        const char *e = std::getenv("HVEN_QPINDEP_TAU_SIGMA");
        return e != nullptr ? std::strtod(e, nullptr) : 1e-6;
    }();
    char v = 'U';
    if (rho + phi <= 1e-10) {
        v = 'D';
    } else if (std::min(w.sig_min, s_hi) < tau) {
        v = 'N';
    } else if (std::min(w.sig_min, s_lo) / std::sqrt(2.0) >= tau) {
        v = 'I';
    }
    // The oracle: sigma_min of the grown set [M_F; a_F^T] (as columns of its transpose).
    double sig_n = std::numeric_limits<double>::quiet_NaN();
    if (w.nfree > 0) {
        Eigen::MatrixXd N(w.nfree, w.m + 1);
        if (w.m > 0) {
            N.leftCols(w.m) = w.Mt;
        }
        N.col(w.m) = a;
        sig_n = smallest_sv(N);
    } else {
        sig_n = 0.0;
    }
    log("Q %lld %c %c %lld %c %.3e %.3e %.3e %.3e %.3e %.3e %.3e %c %lld %lld", minor, g_site, kind,
        static_cast<long long>(idx), prod, prod_rho, rho, c2, c1, s_hi, w.sig_min, sig_n, v,
        static_cast<long long>(w.m), static_cast<long long>(w.nfree));
}

} // namespace hven::detail::indep_spike
