// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE TERMINAL CERTIFICATE (detail/qp/walk/terminal_certificate.h; design and measurements:
// docs/notes/2026-12-qp-terminal-certificate.md). Once per would-be kOptimal exit, O(nnz).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

#include <hven/detail/core/inf_norm.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/walk/walk_engine.h>

namespace hven::detail {

const char *certificate_refusal_name(QpCertificateRefusal r) noexcept {
    switch (r) {
    case QpCertificateRefusal::kNone:
        return "none";
    case QpCertificateRefusal::kRowStructural:
        return "row_structural";
    case QpCertificateRefusal::kRowGray:
        return "row_gray";
    case QpCertificateRefusal::kBound:
        return "bound";
    case QpCertificateRefusal::kRowAccuracyCap:
        return "row_accuracy_cap";
    case QpCertificateRefusal::kSign:
        return "sign";
    case QpCertificateRefusal::kStationarity:
        return "stationarity";
    case QpCertificateRefusal::kComplementarity:
        return "complementarity";
    case QpCertificateRefusal::kSecondOrderUnverified:
        return "second_order_unverified";
    }
    return "unknown";
}

TerminalCertificate terminal_certificate(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                         const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                         const QpOptions &opts, double row_accuracy_cap,
                                         Index row_accuracy_eq_rows, bool inertia_trusted,
                                         Vec *z_repriced) {
    constexpr double kUnit = 0.5 * std::numeric_limits<double>::epsilon();
    const auto smax = [](double acc, double v) { return nan_sticky_max(acc, v); };
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    const auto &bs = ws.bound_state();
    const double tau_p = kCertificateRowFactor * opts.feasibility_tol;
    const double tau_s = kCertificateStationarityFactor * opts.optimality_tol;
    const double tau_c = kCertificateComplementarityFactor * opts.feasibility_tol;

    TerminalCertificate out;
    out.read = true;
    out.cap = row_accuracy_cap;
    out.inertia_trusted = inertia_trusted;
    out.nonconvex = !(opts.hessian_known_convex || hessian_is_nonneg_diagonal(qp.H));

    const double xmag = x.lpNorm<Eigen::Infinity>();
    const double ib = qp.infinite_bound;
    const auto lo_of = [&](Index i) { return normalize_bound(qp.lower(i), ib); };
    const auto up_of = [&](Index i) { return normalize_bound(qp.upper(i), ib); };

    // --- The stationarity terms, per column -------------------------------------------------
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * x;
    out.curvature = x.dot(hx);
    Vec atl = Vec::Zero(n);
    // m: the sum of the term magnitudes (|z| added after the re-price); c: the term count.
    const SpMatRM h_abs = qp.H.cwiseAbs();
    Vec m = h_abs.selfadjointView<Eigen::Upper>() * x.cwiseAbs() + qp.g.cwiseAbs();
    Vec c = SpMatRM(h_abs.cwiseSign()).selfadjointView<Eigen::Upper>() * Vec::Ones(n) +
            Vec::Constant(n, 2.0);
    if (me > 0) {
        atl += qp.Ae.transpose() * lambda_e;
        const SpMatRM a_abs = qp.Ae.cwiseAbs();
        m += a_abs.transpose() * lambda_e.cwiseAbs();
        c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(me);
    }
    if (mi > 0) {
        atl += qp.Ai.transpose() * lambda_i;
        const SpMatRM a_abs = qp.Ai.cwiseAbs();
        m += a_abs.transpose() * lambda_i.cwiseAbs();
        c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(mi);
    }
    const Vec r0 = hx + qp.g + atl;
    double s_data = 1.0;
    for (Index i = 0; i < n; ++i) {
        s_data = smax(s_data, smax(std::abs(qp.g(i)), std::abs(hx(i))));
    }

    // --- Step 0: the bound re-price ---------------------------------------------------------
    // Every ACTIVE column is priced at x: pinned in the working set, or sitting exactly on a
    // finite bound of the effective box (an active bound the working set does not hold; KKT allows
    // it a multiplier of the right sign, and D reads that sign). A free column off its bounds
    // carries none.
    // A column the working set leaves FREE that sits exactly on a bound is priced only when its
    // residual is NOT NEGLIGIBLE -- above the sign tolerance's scale tau_D x data scale -- or NaN
    // (ruling 5 of stage B): a negligible one keeps z = 0 and S reads it, which it passes by
    // construction (S's tolerance is the same). A priced one of the admissible sign is exported
    // at its bound by the walk, so the export invariant "no multiplier on a kFree column" holds
    // on the point certified; a wrong-signed one fails D.
    const double negligible = tau_s * s_data;
    Vec zr = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const bool pinned = bs[static_cast<std::size_t>(i)] != BoundState::kFree;
        const bool on_bound = x(i) == lo_of(i) || x(i) == up_of(i);
        if (pinned || (on_bound && !(std::abs(r0(i)) <= negligible))) {
            zr(i) = r0(i);
            const double floor_i = c(i) * kUnit * (m(i) + std::abs(z(i)));
            if (!(std::abs(zr(i) - z(i)) <= floor_i)) {
                ++out.repriced;
            }
        }
    }

    // --- P: every row and bound, no regularization allowance --------------------------------
    double row_worst = 0.0;
    bool row_structural = false;
    double cap_residual = 0.0;
    double cap_floor = 0.0;
    const Index cap_eq = row_accuracy_eq_rows < 0 ? me : std::min(row_accuracy_eq_rows, me);
    const auto read_row = [&](const SpMatRM &A, const Vec &b, Index j, bool two_sided, double mult,
                              bool in_cap) {
        double dot = 0.0;
        double mag = 0.0;
        double norm1 = 0.0;
        double nnz = 0.0;
        for (SpMatRM::InnerIterator it(A, j); it; ++it) {
            dot += it.value() * x(it.col());
            mag += std::abs(it.value()) * std::abs(x(it.col()));
            norm1 += std::abs(it.value());
            nnz += 1.0;
        }
        const double r = dot - b(j);
        const double viol = std::isnan(r) ? r : (two_sided ? std::abs(r) : std::max(0.0, r));
        const double floor_j = (nnz + 1.0) * kUnit * (mag + std::abs(b(j)));
        const double scale = std::max({1.0, std::abs(b(j)), norm1 * xmag});
        const double rel = std::isnan(viol) ? viol : std::max(0.0, viol - floor_j) / scale;
        row_worst = smax(row_worst, rel);
        if (!(rel <= tau_p)) {
            // The walk's own structural margin, footprint allowance included
            // (QpEngine::violation_is_structural): past it the row is the walk's evidence of
            // infeasibility; inside it, a gray row.
            const double row_tol = std::max(opts.feasibility_tol * scale,
                                            std::min(opts.dual_regularization * std::abs(mult),
                                                     kInfeasibilityAbsorbTol * scale));
            if (!(viol <= kInfeasibilityMarginFactor * row_tol)) {
                row_structural = true;
            }
        }
        if (in_cap) {
            cap_residual += viol;
            cap_floor += floor_j;
        }
    };
    for (Index j = 0; j < me; ++j) {
        read_row(qp.Ae, qp.be, j, true, lambda_e(j), j < cap_eq);
    }
    for (Index j = 0; j < mi; ++j) {
        read_row(qp.Ai, qp.bi, j, false, lambda_i(j), true);
    }
    double bound_worst = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double lo = lo_of(i);
        const double up = up_of(i);
        const double below =
            std::isfinite(lo) ? lo - x(i) : -std::numeric_limits<double>::infinity();
        const double above =
            std::isfinite(up) ? x(i) - up : -std::numeric_limits<double>::infinity();
        if (std::isnan(x(i))) {
            bound_worst = smax(bound_worst, x(i));
            continue;
        }
        const double v = std::max({0.0, below, above});
        if (v > 0.0) {
            const double bound = below >= above ? lo : up;
            bound_worst = smax(bound_worst, v / std::max({1.0, std::abs(bound), xmag}));
        }
    }
    out.row = row_worst;
    out.bound = bound_worst;
    out.cap_residual = cap_residual;
    out.cap_floor = cap_floor;

    // --- D and C: signs and complementarity, against the side x sits on ----------------------
    double wrong = 0.0;
    double gap = 0.0;
    for (Index j = 0; j < mi; ++j) {
        const double l = lambda_i(j);
        wrong = smax(wrong, std::isnan(l) ? l : std::max(0.0, -l));
    }
    if (mi > 0) {
        const Vec slack = qp.bi - qp.Ai * x;
        for (Index j = 0; j < mi; ++j) {
            const double l = lambda_i(j);
            const double s = slack(j);
            gap += (std::isnan(l) || std::isnan(s)) ? std::numeric_limits<double>::quiet_NaN()
                                                    : std::max(l, 0.0) * std::max(s, 0.0);
        }
    }
    for (Index i = 0; i < n; ++i) {
        const double lo = lo_of(i);
        const double up = up_of(i);
        const double dlo = std::isfinite(lo) ? x(i) - lo : std::numeric_limits<double>::infinity();
        const double dup = std::isfinite(up) ? up - x(i) : std::numeric_limits<double>::infinity();
        const bool fixed = std::isfinite(lo) && std::isfinite(up) && lo == up;
        const bool side_lo = dlo <= dup;
        const double zi = zr(i);
        if (std::isnan(zi)) {
            wrong = smax(wrong, zi);
            gap = std::numeric_limits<double>::quiet_NaN();
            continue;
        }
        if (!fixed) {
            wrong = smax(wrong, side_lo ? std::max(0.0, -zi) : std::max(0.0, zi));
        }
        const double dist =
            side_lo ? (std::isfinite(dlo) ? dlo : 0.0) : (std::isfinite(dup) ? dup : 0.0);
        if (zi != 0.0) {
            gap += std::abs(zi) * std::max(dist, 0.0);
        }
    }
    out.sign = wrong / s_data;
    // THE NLP-UNIT DUAL-SIGN READING (qp-cert-contract review, R2'): the same quantity the SQP's
    // termination conjunct reads (SqpKkt::dual_sign), on the QP's own rows -- a wrong-signed row
    // price at its reach into stationarity, |lambda_j^-| max(1, ||a_j||inf), and a wrong-signed
    // bound price (a unit row) at |z_i^-| -- absolute, so no global data scale dilutes it.
    double dual_sign = 0.0;
    for (Index j = 0; j < mi; ++j) {
        const double l = lambda_i(j);
        if (std::isnan(l)) {
            dual_sign = smax(dual_sign, l);
            continue;
        }
        if (l < 0.0) {
            double row_inf = 0.0;
            for (SpMatRM::InnerIterator it(qp.Ai, j); it; ++it) {
                row_inf = smax(row_inf, std::abs(it.value()));
            }
            dual_sign = smax(dual_sign, -l * std::max(1.0, row_inf));
        }
    }
    for (Index i = 0; i < n; ++i) {
        const double lo = lo_of(i);
        const double up = up_of(i);
        if (std::isfinite(lo) && std::isfinite(up) && lo == up) {
            continue; // a fixed column is unsigned
        }
        const double dlo = std::isfinite(lo) ? x(i) - lo : std::numeric_limits<double>::infinity();
        const double dup = std::isfinite(up) ? up - x(i) : std::numeric_limits<double>::infinity();
        const double zi = zr(i);
        dual_sign = smax(
            dual_sign, std::isnan(zi) ? zi : (dlo <= dup ? std::max(0.0, -zi) : std::max(0.0, zi)));
    }
    out.dual_sign = dual_sign;
    const double f = qp.g.dot(x) + 0.5 * x.dot(hx);
    out.complementarity = gap / std::max(1.0, std::abs(f));

    // --- S: stationarity on every column, beyond rounding, over the data scale ---------------
    // The rounding floor is excused only up to the data scale itself (v0.2.1 K1): it grows with the
    // multipliers' magnitudes, so multipliers blown up on (near-)dependent rows -- 1e70 on MSS1's
    // rows of norm 1e-35 -- would otherwise excuse ANY residual (1.8e19 there, against a data scale
    // of 7). An allowance larger than the gradient being certified verifies nothing: a certified
    // column has |r_i| <= tau_S s_data + min(c_i u m_i, s_data). Legitimately cancelling
    // multiplier terms stay excused (SAWPATH's rank-deficient equality block: floor 1.5 at s 356).
    const double floor_cap = s_data;
    double stat = 0.0;
    for (Index i = 0; i < n; ++i) {
        const double res = r0(i) - zr(i);
        const double floor_i = std::min(c(i) * kUnit * (m(i) + std::abs(zr(i))), floor_cap);
        stat = smax(stat, std::isnan(res) ? res : std::max(0.0, std::abs(res) - floor_i));
    }
    out.stationarity = stat / s_data;

    // --- Weakly active working members (reported only) --------------------------------------
    const double weak_tol = tau_s * s_data;
    for (const Index j : ws.active_ineq()) {
        if (std::abs(lambda_i(j)) <= weak_tol) {
            ++out.weakly_active;
        }
    }
    for (Index i = 0; i < n; ++i) {
        const BoundState st = bs[static_cast<std::size_t>(i)];
        if ((st == BoundState::kAtLower || st == BoundState::kAtUpper) &&
            std::abs(zr(i)) <= weak_tol) {
            ++out.weakly_active;
        }
    }

    // --- The verdict: the first condition that fails names the reason -----------------------
    // and EVERY failing condition is recorded (R1): a consumer refusing on a sign must see it
    // behind a gray row too.
    using R = QpCertificateRefusal;
    const auto mark = [&out](R r) { out.failed |= 1u << static_cast<unsigned>(r); };
    if (!(row_worst <= tau_p)) {
        mark(row_structural ? R::kRowStructural : R::kRowGray);
    }
    if (!(bound_worst <= tau_p)) {
        mark(R::kBound);
    }
    if (std::isfinite(row_accuracy_cap) &&
        !(cap_residual <= std::max(row_accuracy_cap, cap_floor))) {
        mark(R::kRowAccuracyCap);
    }
    if (!(out.sign <= tau_s)) {
        mark(R::kSign);
    }
    if (!(out.stationarity <= tau_s)) {
        mark(R::kStationarity);
    }
    if (!(out.complementarity <= tau_c)) {
        mark(R::kComplementarity);
    }
    if (out.nonconvex && !inertia_trusted) {
        mark(R::kSecondOrderUnverified);
    }
    if (!(row_worst <= tau_p) && row_structural) {
        out.reason = R::kRowStructural;
    } else if (!(bound_worst <= tau_p)) {
        out.reason = R::kBound;
    } else if (!(row_worst <= tau_p)) {
        out.reason = R::kRowGray;
    } else if (std::isfinite(row_accuracy_cap) &&
               !(cap_residual <= std::max(row_accuracy_cap, cap_floor))) {
        out.reason = R::kRowAccuracyCap;
    } else if (!(out.sign <= tau_s)) {
        out.reason = R::kSign;
    } else if (!(out.stationarity <= tau_s)) {
        out.reason = R::kStationarity;
    } else if (!(out.complementarity <= tau_c)) {
        out.reason = R::kComplementarity;
    } else if (out.nonconvex && !inertia_trusted) {
        out.reason = R::kSecondOrderUnverified;
    } else {
        out.reason = R::kNone;
    }
    out.holds = out.reason == R::kNone;
    out.data_scale = s_data;
    if (z_repriced != nullptr) {
        *z_repriced = std::move(zr);
    }
    return out;
}

Index certified_bound_export(const QpProblem &qp, const Vec &x, Vec &z,
                             std::vector<BoundState> &bound_state) {
    Index exported = 0;
    for (Index i = 0; i < qp.n(); ++i) {
        const auto si = static_cast<std::size_t>(i);
        if (bound_state[si] != BoundState::kFree || z(i) == 0.0) {
            continue;
        }
        BoundState side = BoundState::kFree;
        if (x(i) == qp.lower(i) && x(i) == qp.upper(i)) {
            side = BoundState::kFixed;
        } else if (x(i) == qp.lower(i) && z(i) > 0.0) {
            side = BoundState::kAtLower;
        } else if (x(i) == qp.upper(i) && z(i) < 0.0) {
            side = BoundState::kAtUpper;
        }
        if (side == BoundState::kFree) {
            z(i) = 0.0;
        } else {
            bound_state[si] = side;
            ++exported;
        }
    }
    return exported;
}

void count_terminal_certificate(QpCounters &counters, const TerminalCertificate &cert) noexcept {
    if (!cert.read) {
        return;
    }
    ++counters.diagnostics.terminal_certificate.reads;
    if (cert.weakly_active > 0) {
        ++counters.diagnostics.terminal_certificate.weakly_active;
    }
    if (cert.repriced > 0) {
        ++counters.diagnostics.terminal_certificate.reprices;
    }
    switch (cert.reason) {
    case QpCertificateRefusal::kNone:
        break;
    case QpCertificateRefusal::kRowStructural:
        ++counters.diagnostics.terminal_certificate.row_structural;
        break;
    case QpCertificateRefusal::kRowGray:
        ++counters.diagnostics.terminal_certificate.row_feasibility;
        break;
    case QpCertificateRefusal::kBound:
        ++counters.diagnostics.terminal_certificate.bound;
        break;
    case QpCertificateRefusal::kRowAccuracyCap:
        ++counters.diagnostics.terminal_certificate.cap;
        break;
    case QpCertificateRefusal::kSign:
        ++counters.diagnostics.terminal_certificate.sign;
        break;
    case QpCertificateRefusal::kStationarity:
        ++counters.diagnostics.terminal_certificate.stationarity;
        break;
    case QpCertificateRefusal::kComplementarity:
        ++counters.diagnostics.terminal_certificate.complementarity;
        break;
    case QpCertificateRefusal::kSecondOrderUnverified:
        ++counters.diagnostics.terminal_certificate.second_order;
        break;
    }
}

} // namespace hven::detail
