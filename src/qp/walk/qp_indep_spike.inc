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

#include <Eigen/Dense>
#include <Eigen/SVD>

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
    static std::mutex mu;
    static FILE *f = [] {
        const char *p = std::getenv("HVEN_QPINDEP_LOG");
        return p != nullptr ? std::fopen(p, "a") : nullptr;
    }();
    if (f == nullptr) {
        return;
    }
    const std::lock_guard<std::mutex> lock(mu);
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

} // namespace hven::detail::indep_spike
