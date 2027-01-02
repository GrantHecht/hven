// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE TERMINAL CERTIFICATE (detail/qp/walk/terminal_certificate.h; design and measurements:
// docs/notes/2026-12-qp-terminal-certificate.md). Once per would-be kOptimal exit, O(nnz).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/core/inf_norm.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/qp/kernel/low_rank.h>
#include <hven/detail/qp/low_rank_hessian.h>
#include <hven/detail/qp/walk/exact_sum.h>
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

namespace {

// The stationarity terms by column, for exact residuals: full symmetric H and the constraint
// matrices column-major, built once (O(nnz)).
struct ColumnTerms {
    using SpMatCM = Eigen::SparseMatrix<double, Eigen::ColMajor, SpMatRM::StorageIndex>;
    SpMatCM h;
    SpMatCM ae;
    SpMatCM ai;
    cert::LowRankView low_rank{};
    cert::LowRankParts parts;
    bool parts_exact = true;

    explicit ColumnTerms(const QpProblem &qp, const LowRankHessian *lr = nullptr,
                         const Vec *x = nullptr)
        : ae(qp.Ae), ai(qp.Ai) {
        h = qp.H.selfadjointView<Eigen::Upper>();
        if (lr == nullptr || x == nullptr) {
            return;
        }
        const Index nv = lr->vars;
        low_rank = {nv,           lr->u->cols(), lr->v->cols(), lr->u->data(), lr->theta->data(),
                    lr->v->data()};
        parts_exact = cert::low_rank_exact_parts(
            low_rank, std::span<const double>(x->data(), static_cast<std::size_t>(nv)), parts);
    }
    // Loads (Hx + g + Ae'le + Ai'li)_i into @p acc EXACTLY (cleared first).
    void load(const QpProblem &qp, const Vec &x, const Vec &le, const Vec &li, Index i,
              ExactAccumulator &acc) const {
        acc.clear();
        acc.add_product({qp.g(i)});
        for (SpMatCM::InnerIterator it(ae, i); it; ++it) {
            acc.add_product({it.value(), le(it.row())});
        }
        for (SpMatCM::InnerIterator it(ai, i); it; ++it) {
            acc.add_product({it.value(), li(it.row())});
        }
        add_hessian_product(x, i, acc);
    }
    // Adds (Hx)_i, the low-rank part included.
    void add_hessian_product(const Vec &x, Index i, ExactAccumulator &acc) const {
        for (SpMatCM::InnerIterator it(h, i); it; ++it) {
            acc.add_product({it.value(), x(it.row())});
        }
        if (cert::low_rank_empty(low_rank)) {
            return;
        }
        if (!parts_exact) {
            acc.add_product({std::numeric_limits<double>::quiet_NaN()});
            return;
        }
        cert::low_rank_add_entry(acc, low_rank, i, parts);
    }
};

constexpr double kUnit = 0.5 * std::numeric_limits<double>::epsilon();

// WHERE A SUM OVERFLOWS. An infinite size makes 0 of any error divided by it, and a partial sum
// that is infinite says nothing of the value: a_j x - b_j = -inf is a row that is met or one that
// is violated, by the order of its terms. These readings take the sums exactly; the order and the
// size of the terms do not matter, and a term that is not finite makes them NaN.

// |num| / |den|, where both can lie past the largest double.
double exact_ratio(ExactAccumulator &num, ExactAccumulator &den) {
    for (int shift = 0;; shift -= 1000) {
        const double a = std::abs(num.value(shift));
        const double b = std::abs(den.value(shift));
        if (!std::isinf(a) && !std::isinf(b)) {
            return a / b;
        }
    }
}

// Makes |size| at least @p least.
void raise_to(ExactAccumulator &size, double least) {
    if (std::abs(size.value()) < least) {
        size.clear();
        size.add_product({least});
    }
}

struct RowReading {
    double violation;
    double relative; ///< the violation over max(1, |b|, ||a_j||_1 xmag)
    double floor;    ///< (nnz + 1) u (|a_j||x| + |b|)
};

RowReading read_row_exactly(const SpMatRM &A, Index j, const Vec &x, double b, bool two_sided,
                            double xmag) {
    ExactAccumulator sum;
    ExactAccumulator size;
    ExactAccumulator floor;
    double nnz = 0.0;
    sum.add_product({b}, /*negate=*/true);
    floor.add_product({std::abs(b), kUnit});
    for (SpMatRM::InnerIterator it(A, j); it; ++it) {
        const double a = std::abs(it.value());
        const double xi = x(it.col());
        sum.add_product({it.value(), xi});
        size.add_product({a, xmag});
        floor.add_product({a, std::abs(xi), kUnit});
        nnz += 1.0;
    }
    raise_to(size, std::max(1.0, std::abs(b)));
    if (!two_sided && sum.sign() == ExactSign::kNegative) {
        sum.clear();
    }
    return {std::abs(sum.value()), exact_ratio(sum, size), (nnz + 1.0) * floor.value()};
}

// C of the certificate. @p bound: the finite bound that x_i is measured from, @p price: its |z_i|,
// 0 where x_i is not inside it or there is none.
double read_complementarity_exactly(const QpProblem &qp, const Vec &x, const Vec &hx,
                                    const Vec &lambda_i, const Vec &price, const Vec &bound) {
    ExactAccumulator gap;
    ExactAccumulator term;
    for (Index j = 0; j < lambda_i.size(); ++j) {
        const double l = lambda_i(j);
        if (l <= 0.0) {
            continue;
        }
        if (std::isnan(l)) {
            return l;
        }
        term.clear();
        term.add_product({qp.bi(j)});
        for (SpMatRM::InnerIterator it(qp.Ai, j); it; ++it) {
            term.add_product({it.value(), x(it.col())}, /*negate=*/true);
        }
        if (term.sign() == ExactSign::kNegative) {
            continue;
        }
        gap.add_product({l, qp.bi(j)});
        for (SpMatRM::InnerIterator it(qp.Ai, j); it; ++it) {
            gap.add_product({l, it.value(), x(it.col())}, /*negate=*/true);
        }
    }
    ExactAccumulator twice_f;
    for (Index i = 0; i < x.size(); ++i) {
        if (price(i) != 0.0) {
            const bool above = x(i) >= bound(i);
            gap.add_product({price(i), x(i)}, /*negate=*/!above);
            gap.add_product({price(i), bound(i)}, /*negate=*/above);
        }
        twice_f.add_product({hx(i), x(i)});
        twice_f.add_product({qp.g(i), x(i)});
        twice_f.add_product({qp.g(i), x(i)});
    }
    raise_to(twice_f, 2.0);
    return 2.0 * exact_ratio(gap, twice_f);
}

} // namespace

TerminalCertificate terminal_certificate(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                         const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                         const QpOptions &opts, double row_accuracy_cap,
                                         Index row_accuracy_eq_rows, bool inertia_trusted,
                                         Vec *z_repriced, const LowRankHessian *low_rank) {
    const auto smax = [](double acc, double v) { return nan_sticky_max(acc, v); };
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    const auto &bs = ws.bound_state();
    const double tau_p = kCertificateRowFactor * opts.feasibility_tol;
    const double tau_s = kCertificateStationarityFactor * opts.optimality_tol;
    const double tau_c = kCertificateComplementarityFactor * opts.feasibility_tol;

    // WHAT IS CERTIFIED. qp is the EFFECTIVE problem: a variable the trust region holds is a pinned
    // column of it, priced by z here like any bound. The walk then exports without that price
    // (QpSolution::tr_active: z(i) = 0, bound_state kFree, by design), so for the RETURNED
    // (x, lambda, z) the certificate speaks as follows. Stationarity holds on every column not held
    // by a trust-region bound. On a TR-held column the returned residual
    // (Hx + g + Ae'le + Ai'li)_i is the trust-region bound's multiplier, and its SIGN (D) is
    // certified; its magnitude is not an error, it is the price of the radius.
    TerminalCertificate out;
    out.read = true;
    out.cap = row_accuracy_cap;
    out.inertia_trusted = inertia_trusted;
    out.nonconvex = low_rank != nullptr
                        ? !opts.hessian_known_convex
                        : !(opts.hessian_known_convex || hessian_is_nonneg_diagonal(qp.H));

    const double xmag = x.lpNorm<Eigen::Infinity>();
    const double ib = qp.infinite_bound;
    const auto lo_of = [&](Index i) { return normalize_bound(qp.lower(i), ib); };
    const auto up_of = [&](Index i) { return normalize_bound(qp.upper(i), ib); };

    // --- The stationarity terms, per column -------------------------------------------------
    Vec hx = qp.H.selfadjointView<Eigen::Upper>() * x;
    if (low_rank != nullptr) {
        add_low_rank_product(*low_rank, x, hx);
    }
    std::optional<ColumnTerms> column_terms; // built where a column is read exactly
    const auto exact_terms = [&]() -> const ColumnTerms & {
        if (!column_terms) {
            column_terms.emplace(qp, low_rank, low_rank != nullptr ? &x : nullptr);
        }
        return *column_terms;
    };
    ExactAccumulator acc;
    if (!hx.allFinite()) [[unlikely]] {
        for (Index i = 0; i < n; ++i) {
            if (!std::isfinite(hx(i))) {
                acc.clear();
                exact_terms().add_hessian_product(x, i, acc);
                hx(i) = acc.value();
            }
        }
    }
    out.curvature = x.dot(hx);
    if (!std::isfinite(out.curvature)) [[unlikely]] {
        set_inner_product(acc, x.data(), hx.data(), n);
        out.curvature = acc.value();
    }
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
    if (low_rank != nullptr) {
        const Index nv = low_rank->vars;
        const Index p = low_rank->u->cols();
        const Index q = low_rank->v->cols();
        add_low_rank_magnitudes(*low_rank, x, m);
        // The low-rank inner products are rounded too, so each column's floor counts them.
        c.head(nv).array() += static_cast<double>(nv + p + q + 3);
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
    // residual is NOT NEGLIGIBLE -- above the sign tolerance's scale tau_D x data scale -- or NaN:
    // a negligible one keeps z = 0 and S reads it, which it passes by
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

    // --- The exact reading of a column the double one cannot resolve (v0.2.1) ----------------
    // S's double reading is honest only within its rounding floor fl_i = c_i u (m_i + |z_i|): the
    // true residual of the returned (x, lambda, z) is within fl_i of the computed one. Where fl_i
    // exceeds the tolerance itself (tau_S s) the computed residual says nothing at tolerance level
    // -- multipliers of 1e70 on near-dependent rows (MSS1), a necessary 2e9 multiplier on a row of
    // norm 1e-8 (ALLINITC), terms of 1e7 cancelling in Hx (CRESC) -- so that column is read
    // EXACTLY instead: r_i = (Hx)_i + g_i + (Ae'lambda_e)_i + (Ai'lambda_i)_i summed in an integer
    // long accumulator (ExactAccumulator: no rounding, no FP mode dependence) and rounded once,
    // correctly (to nearest, ties to even: |err| <= u |r_i|, and the 3 u allowed below is slack).
    // An active column is re-priced on that exact value, so its z is the correctly rounded
    // multiplier and its residual is that last rounding alone.
    Vec fl = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        // The standard model with underflow (Higham Sec. 2.1): each product also carries an
        // absolute error of up to eta/2 = denorm_min/2, and the sums of subnormals are exact, so
        // c_i products cost (c_i + 4) denorm_min in total (the 4 absorbs the final subtraction
        // and the re-price). Without it a column whose products all underflow reads fl_i = 0 and
        // is trusted at a rounded-to-zero residual. It is ~1e-321 and moves no realistic floor.
        fl(i) = c(i) * kUnit * (m(i) + std::abs(zr(i))) +
                (c(i) + 4.0) * std::numeric_limits<double>::denorm_min();
    }
    const double tol_level = tau_s * s_data;
    std::vector<Index> exact_cols;
    std::vector<char> is_exact(static_cast<std::size_t>(n), 0);
    for (Index i = 0; i < n; ++i) {
        out.floor_ratio = smax(out.floor_ratio, fl(i) / tol_level);
        if (!(fl(i) <= tol_level)) {
            exact_cols.push_back(i);
            is_exact[static_cast<std::size_t>(i)] = 1;
        }
    }
    // r_exact(k): the exact residual of column exact_cols[k] WITH its re-priced z subtracted,
    // rounded; NaN when a term is not finite.
    Vec r_exact;
    if (!exact_cols.empty()) {
        out.exact_columns = static_cast<Index>(exact_cols.size());
        const ColumnTerms &terms = exact_terms();
        r_exact.resize(static_cast<Index>(exact_cols.size()));
        for (std::size_t k = 0; k < exact_cols.size(); ++k) {
            const Index i = exact_cols[k];
            terms.load(qp, x, lambda_e, lambda_i, i, acc);
            const double r_ex = acc.value();
            // The re-price on the exact value (step 0's rule, read exactly).
            const bool pinned = bs[static_cast<std::size_t>(i)] != BoundState::kFree;
            const bool on_bound = x(i) == lo_of(i) || x(i) == up_of(i);
            if (pinned || (on_bound && !(std::abs(r_ex) <= negligible))) {
                zr(i) = r_ex;
            } else {
                zr(i) = 0.0;
            }
            acc.add_product({zr(i)}, /*negate=*/true);
            r_exact(static_cast<Index>(k)) = acc.value();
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
        double viol = std::isnan(r) ? r : (two_sided ? std::abs(r) : std::max(0.0, r));
        double floor_j = (nnz + 1.0) * kUnit * (mag + std::abs(b(j)));
        const double scale = std::max({1.0, std::abs(b(j)), norm1 * xmag});
        double rel = std::isnan(viol) ? viol : std::max(0.0, viol - floor_j) / scale;
        if (!std::isfinite(r) || !std::isfinite(scale) || !std::isfinite(floor_j)) [[unlikely]] {
            const RowReading exact = read_row_exactly(A, j, x, b(j), two_sided, xmag);
            viol = exact.violation;
            rel = exact.relative;
            floor_j = exact.floor;
        }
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
        if (!std::isfinite(x(i))) { // an infinite size would hide the other bounds
            bound_worst = smax(bound_worst, std::abs(x(i)));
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
    const auto on_lower_side = [&](Index i) {
        const double lo = lo_of(i);
        const double up = up_of(i);
        const double dlo = std::isfinite(lo) ? x(i) - lo : std::numeric_limits<double>::infinity();
        const double dup = std::isfinite(up) ? up - x(i) : std::numeric_limits<double>::infinity();
        // The distance to a finite bound can overflow too.
        return dlo <= dup && (std::isfinite(lo) || !std::isfinite(up));
    };
    double wrong = 0.0;
    double gap = 0.0;
    bool slack_finite = true;
    for (Index j = 0; j < mi; ++j) {
        const double l = lambda_i(j);
        wrong = smax(wrong, std::isnan(l) ? l : std::max(0.0, -l));
    }
    if (mi > 0) {
        const Vec slack = qp.bi - qp.Ai * x;
        slack_finite = slack.allFinite();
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
        const bool fixed = std::isfinite(lo) && std::isfinite(up) && lo == up;
        const bool side_lo = on_lower_side(i);
        const double zi = zr(i);
        if (std::isnan(zi)) {
            wrong = smax(wrong, zi);
            gap = std::numeric_limits<double>::quiet_NaN();
            continue;
        }
        if (!fixed) {
            wrong = smax(wrong, side_lo ? std::max(0.0, -zi) : std::max(0.0, zi));
        }
        if (zi != 0.0 && std::isfinite(side_lo ? lo : up)) {
            gap += std::abs(zi) * std::max(side_lo ? x(i) - lo : up - x(i), 0.0);
        }
    }
    out.sign = wrong / s_data;
    // THE NLP-UNIT DUAL-SIGN READING (qp-cert-contract): the same quantity the SQP's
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
        const double zi = zr(i);
        dual_sign =
            smax(dual_sign,
                 std::isnan(zi) ? zi : (on_lower_side(i) ? std::max(0.0, -zi) : std::max(0.0, zi)));
    }
    out.dual_sign = dual_sign;
    const double f = qp.g.dot(x) + 0.5 * x.dot(hx);
    out.complementarity = gap / std::max(1.0, std::abs(f));
    if (!slack_finite || !std::isfinite(gap) || !std::isfinite(f)) [[unlikely]] {
        Vec price = Vec::Zero(n);
        Vec bound = Vec::Zero(n);
        for (Index i = 0; i < n; ++i) {
            const bool side_lo = on_lower_side(i);
            const double side = side_lo ? lo_of(i) : up_of(i);
            const bool outside = side_lo ? x(i) <= side : x(i) >= side;
            if (std::isnan(zr(i)) || (std::isfinite(side) && !outside)) {
                price(i) = std::abs(zr(i));
                bound(i) = side;
            }
        }
        out.complementarity = read_complementarity_exactly(qp, x, hx, lambda_i, price, bound);
    }

    // --- S: stationarity on every column, beyond rounding, over the data scale ---------------
    // A column holds iff R_i <= tau_S s + min(fl_i, tau_S s): the rounding excuse is at most the
    // tolerance itself (v0.2.1). R_i is the double residual |r_i| where fl_i <= tau_S s, so the
    // true residual of the returned point is at most |r_i| + fl_i <= 3 tau_S s; and the exact one
    // (above, plus its last rounding, allowed 3 u |r_i|) where fl_i > tau_S s, so it is at most
    // 2 tau_S s. Every certified column's true residual is thus within 3 tau_S s, whatever the
    // multipliers' size. (The cap was the data scale s at f31f55844, which still let a residual as
    // large as the gradient through; multipliers of 1e70 on MSS1's rows of norm 1e-35 made the
    // uncapped floor excuse 1.8e19 against s = 7.)
    // std::max keeps a NaN that is its first argument, also the one of two infinities.
    double stat = 0.0;
    for (Index i = 0; i < n; ++i) {
        if (is_exact[static_cast<std::size_t>(i)] != 0) {
            continue;
        }
        const double res = r0(i) - zr(i);
        stat = smax(stat, std::max(std::abs(res) - fl(i), 0.0));
    }
    for (std::size_t k = 0; k < exact_cols.size(); ++k) {
        const double re = r_exact(static_cast<Index>(k));
        const double bound = std::abs(re) * (1.0 + 3.0 * kUnit);
        stat = smax(stat, std::max(bound - tol_level, 0.0));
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
    // and EVERY failing condition is recorded: a consumer refusing on a sign must see it
    // behind a gray row too.
    using R = QpCertificateRefusal;
    const auto mark = [&out](R r) { out.failed |= 1u << static_cast<unsigned>(r); };
    if (!(row_worst <= tau_p)) {
        mark(row_structural ? R::kRowStructural : R::kRowGray);
    }
    if (!(bound_worst <= tau_p)) {
        mark(R::kBound);
    }
    // An infinite residual is not excused by an infinite floor.
    const bool over_cap =
        std::isfinite(row_accuracy_cap) &&
        !(cap_residual <= std::max(row_accuracy_cap, cap_floor) && std::isfinite(cap_residual));
    if (over_cap) {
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
    } else if (over_cap) {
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

bool certificate_multiplier_fit(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                int threads, hven::linear::DensePolicy dense, const QpOptions &opts,
                                Vec &lambda_e, Vec &lambda_i, Index &factorizations,
                                QpCounters &counters) {
    const Index n = qp.n();
    const Index me = qp.me();
    const Index mi = qp.mi();
    const auto &bs = ws.bound_state();
    const double ib = qp.infinite_bound;
    if (lambda_e.size() != me || lambda_i.size() != mi) {
        throw std::invalid_argument(
            fmt::format("certificate_multiplier_fit: multipliers sized ({}, {}), expected ({}, {})",
                        lambda_e.size(), lambda_i.size(), me, mi));
    }
    const Vec lambda_e_in = lambda_e;
    const Vec lambda_i_in = lambda_i;
    const Vec v = qp.H.selfadjointView<Eigen::Upper>() * x + qp.g;
    if (!v.allFinite() || !x.allFinite()) {
        return false;
    }
    double s_data = 1.0;
    for (Index i = 0; i < n; ++i) {
        s_data = std::max(s_data, std::abs(v(i) - qp.g(i)));
        s_data = std::max(s_data, std::abs(qp.g(i)));
    }
    const double sign_tol = kCertificateStationarityFactor * opts.optimality_tol * s_data;
    const double tol_level = sign_tol; // tau_S s: tau_S = tau_D
    const ColumnTerms terms(qp);
    // ACTIVE columns (pinned, or exactly on a bound of the effective box) carry a free bound
    // multiplier, so they are left out of the fit and priced from its answer, as the certificate's
    // step 0 prices them; a sign drop below moves one into the fit (its z then 0).
    std::vector<char> in_fit(static_cast<std::size_t>(n), 0);
    std::vector<char> lower_side(static_cast<std::size_t>(n), 0);
    std::vector<char> fixed(static_cast<std::size_t>(n), 0);
    for (Index i = 0; i < n; ++i) {
        const auto si = static_cast<std::size_t>(i);
        const double lo = normalize_bound(qp.lower(i), ib);
        const double up = normalize_bound(qp.upper(i), ib);
        const bool on_lo = x(i) == lo;
        const bool on_up = x(i) == up;
        in_fit[si] = (bs[si] == BoundState::kFree && !on_lo && !on_up) ? 1 : 0;
        lower_side[si] =
            (bs[si] == BoundState::kAtLower || (bs[si] == BoundState::kFree && on_lo)) ? 1 : 0;
        fixed[si] = (bs[si] == BoundState::kFixed || (on_lo && on_up)) ? 1 : 0;
    }
    std::vector<char> ineq_out(static_cast<std::size_t>(mi), 0);
    const std::vector<Index> &working = ws.active_ineq();

    for (Index attempt = 0; attempt <= kCertificateSignDrops; ++attempt) {
        // The fit's columns F and its unknowns: every equality row and every working inequality
        // row not dropped, each scaled to unit norm on F (so the regularization reads every row
        // alike and the fit minimizes the TERMS' size, scale-invariantly: a row of norm 1e-8 whose
        // multiplier is necessary keeps it, one of norm 1e-35 carrying 1e70 loses it).
        std::vector<Index> fpos(static_cast<std::size_t>(n), -1);
        Index nf = 0;
        for (Index i = 0; i < n; ++i) {
            if (in_fit[static_cast<std::size_t>(i)] != 0) {
                fpos[static_cast<std::size_t>(i)] = nf++;
            }
        }
        struct Unknown {
            bool eq;
            Index row;
            double scale;
        };
        std::vector<Unknown> unknowns;
        const auto add_unknown = [&](const SpMatRM &A, Index j, bool eq) {
            double sq = 0.0;
            for (SpMatRM::InnerIterator it(A, j); it; ++it) {
                if (fpos[static_cast<std::size_t>(it.col())] >= 0) {
                    sq += it.value() * it.value();
                }
            }
            const double nrm = std::sqrt(sq);
            if (nrm > 0.0 && std::isfinite(nrm)) {
                unknowns.push_back(Unknown{eq, j, 1.0 / nrm});
            }
        };
        for (Index j = 0; j < me; ++j) {
            add_unknown(qp.Ae, j, true);
        }
        for (const Index j : working) {
            if (ineq_out[static_cast<std::size_t>(j)] == 0) {
                add_unknown(qp.Ai, j, false);
            }
        }
        const auto nu = static_cast<Index>(unknowns.size());
        const Index dim = nf + nu;
        if (dim == 0) {
            // No free column, hence no row with an entry on one: there is no system to factorize
            // (the factor refuses an empty matrix). Refused as a failed factorization is.
            return false;
        }
        // K = [I, M; M', -rho I] (upper triangle), M(f, k) = a_{row_k, f} scale_k; the system
        // [I, M; M', 0][r; y] = [-v_F; 0] is the least-squares stationarity fit
        // min ||v_F + M y||, r its residual. Factorized once with the -rho block (Tikhonov): a
        // direction of singular value below sqrt(rho) stays near zero -- that is what bounds the
        // multipliers -- and refined on the same factor against EXACT residuals (below).
        std::vector<Eigen::Triplet<double, SpMatRM::StorageIndex>> trip;
        trip.reserve(static_cast<std::size_t>(dim));
        for (Index f = 0; f < nf; ++f) {
            trip.emplace_back(static_cast<SpMatRM::StorageIndex>(f),
                              static_cast<SpMatRM::StorageIndex>(f), 1.0);
        }
        for (Index k = 0; k < nu; ++k) {
            const Unknown &u = unknowns[static_cast<std::size_t>(k)];
            const SpMatRM &A = u.eq ? qp.Ae : qp.Ai;
            for (SpMatRM::InnerIterator it(A, u.row); it; ++it) {
                const Index f = fpos[static_cast<std::size_t>(it.col())];
                if (f >= 0 && it.value() != 0.0) {
                    trip.emplace_back(static_cast<SpMatRM::StorageIndex>(f),
                                      static_cast<SpMatRM::StorageIndex>(nf + k),
                                      it.value() * u.scale);
                }
            }
            trip.emplace_back(static_cast<SpMatRM::StorageIndex>(nf + k),
                              static_cast<SpMatRM::StorageIndex>(nf + k),
                              -kCertificateMultiplierFitRegularization);
        }
        SpMatRM K(dim, dim);
        K.setFromTriplets(trip.begin(), trip.end());
        K.makeCompressed();
        Vec rhs = Vec::Zero(dim);
        for (Index i = 0; i < n; ++i) {
            const Index f = fpos[static_cast<std::size_t>(i)];
            if (f >= 0) {
                rhs(f) = -v(i);
            }
        }
        // THE EXACT-RESIDUAL REFINEMENT (mixed-precision iterative refinement, Higham ch. 12):
        // the fit's own solve is accurate only to the system's conditioning times u, and the
        // multipliers' terms can be far larger than the gradient they balance (SAWPATH: rows of
        // norm 6e10), so each step reads the stationarity residual of the CURRENT multipliers
        // EXACTLY on F, solves the fit for its correction on the same factor, and keeps the best
        // vector by that exact residual. Measured on SAWPATH qp1: the walk's multipliers read 137x
        // the tolerance exactly; refined so, the same rows reach 1e-2 of it.
        const auto lambda_of = [&](const Vec &y, Vec &le, Vec &li) {
            le.setZero(me);
            li.setZero(mi);
            for (Index k = 0; k < nu; ++k) {
                const Unknown &u = unknowns[static_cast<std::size_t>(k)];
                (u.eq ? le : li)(u.row) = y(k) * u.scale;
            }
        };
        Vec le = Vec::Zero(me);
        Vec li = Vec::Zero(mi);
        Vec rf(nf);
        ExactAccumulator acc;
        const auto exact_residual = [&](const Vec &lev, const Vec &liv) {
            double worst = 0.0;
            for (Index i = 0; i < n; ++i) {
                const Index f = fpos[static_cast<std::size_t>(i)];
                if (f < 0) {
                    continue;
                }
                terms.load(qp, x, lev, liv, i, acc);
                rf(f) = acc.value();
                worst = nan_sticky_max(worst, std::abs(rf(f)));
            }
            return worst;
        };
        Vec y;
        {
            // The factor and its sessions belong to this block alone (no handle on them is
            // taken), so they are released on every way out of it: a return, a refusal, a throw.
            KktFactor local(threads, dense);
            try {
                const DenseTallyScope tally(local, counters.dense_factorizations,
                                            counters.diagnostics.dense_flagged_factorizations,
                                            counters.diagnostics.dense_singular_refactors,
                                            counters.diagnostics.dense_platform_retakes);
                ++factorizations;
                ++counters.diagnostics.terminal_certificate.resolves;
                (void)factorize_checked(local, K);
                Vec sol = solve_vec(local, rhs);
                if (!sol.allFinite()) {
                    return false;
                }
                // Refines y in place on the factor; returns the best exact residual reached.
                const auto refine = [&](Vec &yv) {
                    lambda_of(yv, le, li);
                    double best = exact_residual(le, li);
                    Vec best_y = yv;
                    for (Index step = 0; step < kCertificateMultiplierFitRefinements; ++step) {
                        if (!(best > kCertificateMultiplierFitTarget * tol_level)) {
                            break;
                        }
                        Vec r2 = Vec::Zero(dim);
                        r2.head(nf) = -rf;
                        const Vec d = solve_vec(local, r2);
                        if (!d.allFinite()) {
                            break;
                        }
                        yv += d.tail(nu);
                        lambda_of(yv, le, li);
                        const double w = exact_residual(le, li);
                        if (w < best) {
                            best = w;
                            best_y = yv;
                        } else if (!(w < 2.0 * best)) {
                            break; // diverging (or NaN): keep the best
                        }
                    }
                    yv = best_y;
                    return best;
                };
                // From zero first (the small multipliers); then, if that does not reach the
                // target, from the multipliers the caller holds: Tikhonov leaves a necessary
                // component on a direction of singular value below sqrt(rho) at zero, and a
                // correction from multipliers that already carry it keeps it. The smaller exact
                // residual wins.
                y = sol.tail(nu);
                const double from_zero = refine(y);
                if (from_zero > kCertificateMultiplierFitTarget * tol_level &&
                    lambda_e_in.allFinite() && lambda_i_in.allFinite()) {
                    Vec yw(nu);
                    for (Index k = 0; k < nu; ++k) {
                        const Unknown &u = unknowns[static_cast<std::size_t>(k)];
                        yw(k) = (u.eq ? lambda_e_in : lambda_i_in)(u.row) / u.scale;
                    }
                    if (yw.allFinite() && refine(yw) < from_zero) {
                        y = yw;
                    }
                }
            } catch (const std::runtime_error &) {
                return false;
            }
        }
        Vec sol = Vec::Zero(dim);
        sol.tail(nu) = y;
        if (!sol.allFinite()) {
            return false;
        }
        lambda_of(sol.tail(nu), le, li);
        lambda_e = le;
        lambda_i = li;
        // THE SIGNS (a degenerate face's fit may spread a multiplier across members so one turns
        // wrong-signed while a right-signed vector exists): the worst wrong-signed member leaves
        // the fit -- a working row at lambda = 0, an active column into F at z = 0 -- and the fit
        // is taken again, at most kCertificateSignDrops times. Soundness never rests on this: the
        // caller re-reads the whole certificate, signs included, on what comes back.
        const Vec zfull = v + qp.Ae.transpose() * le + qp.Ai.transpose() * li;
        double worst = sign_tol;
        Index worst_idx = -1;
        bool worst_is_ineq = false;
        for (const Index j : working) {
            if (ineq_out[static_cast<std::size_t>(j)] == 0 && -li(j) > worst) {
                worst = -li(j);
                worst_idx = j;
                worst_is_ineq = true;
            }
        }
        for (Index i = 0; i < n; ++i) {
            const auto si = static_cast<std::size_t>(i);
            if (in_fit[si] != 0 || fixed[si] != 0) {
                continue;
            }
            const double wrong = lower_side[si] != 0 ? -zfull(i) : zfull(i);
            if (wrong > worst) {
                worst = wrong;
                worst_idx = i;
                worst_is_ineq = false;
            }
        }
        if (worst_idx < 0) {
            return true;
        }
        if (attempt == kCertificateSignDrops) {
            return true; // the caller's certificate reads the sign that remains
        }
        if (worst_is_ineq) {
            ineq_out[static_cast<std::size_t>(worst_idx)] = 1;
        } else {
            in_fit[static_cast<std::size_t>(worst_idx)] = 1;
        }
    }
    return true;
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
