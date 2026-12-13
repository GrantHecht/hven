// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <span>

#include <hven/detail/qp/kernel/fp_outward.h>

/// @file
/// @brief The rank certificate of the certified active-set kernel (design rev8, section 5.2;
/// module M-R of section 10.2): exact power-of-two row scaling (SCALE), a certified lower bound
/// on sigma_min of the working matrix (Theorem S, S-FP), the certified distance of a candidate to
/// the working rows' span with its three-way verdict (Theorem R, R-FP), the bound for the grown
/// set (Theorem G, G-FP), and the pivot-as-distance bound (Lemma B, B-FP).
///
/// Every bound is a THEOREM about the stored doubles, valid for ANY approximate inputs a caller
/// supplies (any X_hat, any c_hat, any direction p): rounding in how those were computed affects
/// only how tight a bound is, never whether it holds. Every arithmetic step runs in a strict-FP
/// TU under FpEnvGuard (round to nearest, no flush-to-zero), so the results are bit-identical
/// whatever floating-point environment the caller is in.
///
/// Matrices are column-major views: A (n x m) holds the stored working rows as COLUMNS a_k.
/// A dimension or term count above 2^26 makes a routine report invalid / undefined. Mismatched
/// sizes are programming errors and throw std::invalid_argument. Nothing in the kernel calls this
/// module yet.

namespace hven::detail::cert {

/// Column-major view: column k starts at data + k * stride; stride >= rows when cols > 0.
struct ColsView {
    const double *data;
    Index rows;
    Index cols;
    Index stride;
};

/// SCALE (design 5.2 steps 1-3). k is the power-of-two exponent the row and its right-hand side
/// are multiplied by; exact is true iff every scaled nonzero entry and the scaled right-hand side
/// are representable (then the scaled row's 2-norm lies in [0.49, 1.01]). A row with no nonzero
/// entry gets k = 0, exact = true (it is a constant, never a candidate). A non-finite entry or
/// right-hand side gives exact = false.
struct RowScale {
    int k;
    bool exact;
};
[[nodiscard]] RowScale exact_row_scale(std::span<const double> values, double rhs);

/// nu_k = nrm2_hi(a_k) >= ||a_k||, kappa_a = max_k nu_k, alpha_f = sqrt_up(sum_up nu_k^2) >=
/// ||A||_F. The span `nu` refers to caller storage.
struct ColumnNorms {
    std::span<const double> nu;
    double kappa_a;
    double alpha_f;
};
/// Fills nu (size a.cols), kappa_a and alpha_f. Returns false (outputs then unusable) on a
/// non-finite entry, an overflowing norm, or a dimension above 2^26.
[[nodiscard]] bool column_norms(ColsView a, std::span<double> nu, double &kappa_a, double &alpha_f);

/// S-FP. defined => sigma_lo <= sigma_min(A) (A then has full column rank). For m = 0 the
/// certificate is defined with sigma_lo = +inf (sigma_min of an empty column set). eta_hi and xi_hi
/// are the certified ||(A X)^T (A X) - I||_2 and ||X_hat||_2 upper bounds of the last rebuild.
struct SigmaCertificate {
    bool defined;
    double sigma_lo;
    double eta_hi;
    double xi_hi;
};
/// x_hat is any m x m matrix (in practice fl(R^-1) of a QR of A); nothing is assumed about it.
[[nodiscard]] SigmaCertificate certify_sigma_min(ColsView a, const ColumnNorms &na, ColsView x_hat);

enum class RankVerdict { kIndependent, kNear, kBand };

/// R-FP. valid => d_lo <= d* <= d_hi and ||c*|| <= c_hi, d* = dist(cand, range A), c* = A^+ cand;
/// g_hi >= ||A^T r|| for the computed residual, e_r >= ||r - r_hat||. kIndependent iff valid and
/// d_lo >= tau_r (so d* >= tau_r > 0); kNear iff valid and d_hi < tau_r; kBand otherwise.
struct RankReading {
    RankVerdict verdict;
    bool valid;
    double d_lo;
    double d_hi;
    double c_hi;
    double g_hi;
    double e_r;
};
/// cand has a.rows entries, c_hat a.cols (any values). sigma_lo must come from a defined
/// certificate for the same A (sigma_lo = +inf only for m = 0); tau_r > 0 and finite.
[[nodiscard]] RankReading certify_rank(ColsView a, const ColumnNorms &na,
                                       std::span<const double> cand, std::span<const double> c_hat,
                                       double sigma_lo, double tau_r);

/// G-FP. From a defined certificate for A and a reading (d_lo, c_hi) of the admitted candidate a,
/// a certificate for [A a]: defined => sigma_lo <= sigma_min([A a]). d_lo <= 0 or a non-finite
/// input gives undefined. eta_hi and xi_hi are carried from s unchanged.
[[nodiscard]] SigmaCertificate grow_sigma(const SigmaCertificate &s, double d_lo, double c_hi);

/// B-FP. valid => d_lo_b <= d* and ||c*|| <= c_hi_b, for any direction p (a.rows entries).
struct PivotReading {
    bool valid;
    double d_lo_b;
    double c_hi_b;
};
[[nodiscard]] PivotReading certify_pivot_distance(ColsView a, const ColumnNorms &na,
                                                  std::span<const double> cand,
                                                  std::span<const double> p, double sigma_lo);

} // namespace hven::detail::cert
