// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// certificate_seam.h — a test seam on the kOptimal CERTIFICATE of the
// primal active-set walk, on the `HVEN_TESTING` convention docs/testing.md
// describes ("A fourth seam, on the certificate").
//
// WHAT IT DOES. Armed, it replaces the iterate `x` and the bound multipliers
// `z` that `QpEngine::run`'s certificate is about to read with a pair the
// fixture supplies, at the one point the certificate's BOUND HALF begins (M7
// W2 E4). Everything after that point — the bound test, the status it assigns
// and the export of the solution — is the production code, unmodified. That
// is the whole purpose: a point slightly outside its box but inside the
// structural margin is not reachable through a natural walk (the walk re-pins
// what it blocks on), so without this seam the tolerance-preserving half of
// the predicate has no discriminating fixture (Codex E4 review, Important 1).
//
// IT IS AN INJECTOR, and it is narrow: it fires only on the would-be-kOptimal
// branch, only while armed, and it counts its presentations so a fixture can
// prove it was reached. Unarmed it does nothing at all.
//
// PER-THREAD, on `QpWalkObserver`'s conventions and for its reasons.
//
// It compiles to NOTHING without `HVEN_TESTING`, and it is included from
// INSIDE `walk_trace.h`'s own `#ifdef HVEN_TESTING` block, so no production
// translation unit opens it or gains a line.

#ifdef HVEN_TESTING

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <fmt/format.h>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/qp/qp_types.h>

namespace hven::detail::testing {

struct QpCertificateSeam {
    /// Armed: the next certificate on this thread reads `x` and `z` below.
    static inline thread_local bool armed = false;
    /// The iterate and the bound multipliers presented to the certificate.
    /// Their sizes must equal the problem's `n`.
    static inline thread_local Vec x{};
    static inline thread_local Vec z{};
    /// OPTIONAL (M8 QPC): the equality and inequality multipliers presented with them. An EMPTY
    /// vector (the reset state) presents nothing and leaves the walk's own; a non-empty one must
    /// match the problem's me / mi.
    static inline thread_local Vec lambda_e{};
    static inline thread_local Vec lambda_i{};
    /// Present on the FIRST read only: a later read (the incumbent's, after a reverted
    /// polish) then sees the walk's own point and is merely counted.
    static inline thread_local bool first_only = false;
    /// How many times a certificate read the presented pair on this thread.
    static inline thread_local Index presentations = 0;
    /// The effective `dual_mu` / `feas_tol` the certificate ran under, as of
    /// the last presentation, so a fixture computes its margin from the
    /// numbers the predicate actually used.
    static inline thread_local double eff_dual_mu = -1.0;
    static inline thread_local double eff_feas_tol = -1.0;

    static void reset() {
        armed = false;
        first_only = false;
        x = Vec{};
        z = Vec{};
        lambda_e = Vec{};
        lambda_i = Vec{};
        presentations = 0;
        eff_dual_mu = -1.0;
        eff_feas_tol = -1.0;
    }
};

/// The hook, called by the certificate's bound half immediately before it
/// reads `x`, `z` and the multipliers. Unarmed it returns without touching anything.
inline void qp_certificate_present(Vec &x, Vec &z, Vec &lambda_e, Vec &lambda_i,
                                   const QpOptions &eff_opts) {
    using S = QpCertificateSeam;
    if (!S::armed) {
        return;
    }
    if (S::x.size() != x.size() || S::z.size() != z.size()) {
        throw std::invalid_argument(
            fmt::format("QpCertificateSeam: presented sizes x={} z={} do not match n={}",
                        S::x.size(), S::z.size(), x.size()));
    }
    if ((S::lambda_e.size() != 0 && S::lambda_e.size() != lambda_e.size()) ||
        (S::lambda_i.size() != 0 && S::lambda_i.size() != lambda_i.size())) {
        throw std::invalid_argument(fmt::format(
            "QpCertificateSeam: presented sizes lambda_e={} lambda_i={} do not match me={} mi={}",
            S::lambda_e.size(), S::lambda_i.size(), lambda_e.size(), lambda_i.size()));
    }
    const bool present = !(S::first_only && S::presentations > 0);
    if (present) {
        x = S::x;
        z = S::z;
        if (S::lambda_e.size() != 0) {
            lambda_e = S::lambda_e;
        }
        if (S::lambda_i.size() != 0) {
            lambda_i = S::lambda_i;
        }
    }
    S::eff_dual_mu = eff_opts.dual_regularization;
    S::eff_feas_tol = eff_opts.feasibility_tol;
    ++S::presentations;
}

/// THE DATA HALF's VERDICT, observed and optionally forced (M8 QPC: the SQP fold fixtures). Every
/// data-half verdict on this thread is numbered (`gate_reads`, the 0-based ordinal of the read) and
/// every refusal, read or forced, is counted (`gate_refusals`), so a driver-level fixture can
/// compare the certificate_gate_refusals its driver FOLDED against the walk solves that actually
/// refused, whatever site of the driver ran them. Armed, a read whose ordinal lies in [refuse_from,
/// refuse_to) is refused whatever the reading says (the production statements after the verdict --
/// the status, the counter -- run unmodified).
struct QpCertificateGateSeam {
    static inline thread_local bool armed = false;
    static inline thread_local Index refuse_from = 0;
    static inline thread_local Index refuse_to = 0;
    static inline thread_local Index gate_reads = 0;
    static inline thread_local Index gate_refusals = 0;

    static void reset() {
        armed = false;
        refuse_from = 0;
        refuse_to = 0;
        gate_reads = 0;
        gate_refusals = 0;
    }
};

/// The hook, called with the data half's verdict at the certified exit; returns the verdict the
/// exit acts on.
inline bool qp_certificate_gate_verdict(bool holds) {
    using S = QpCertificateGateSeam;
    const Index k = S::gate_reads++;
    if (S::armed && k >= S::refuse_from && k < S::refuse_to) {
        holds = false;
    }
    if (!holds) {
        ++S::gate_refusals;
    }
    return holds;
}

/// KOPT-1X R2: a REPAIR-PATH injector. Armed, it moves the iterate along one equality row's
/// normal to `floor_units` floor units of that row's residual, immediately before the walk's
/// successful rank-repair `continue` and with every walk flag (the gray hold included) left
/// as it stood. The pass after the repair then meets a gray-zone row on the production
/// statements. One-shot per arming; counts its firings.
struct QpRepairSeam {
    static inline thread_local bool armed = false;
    static inline thread_local Index row = 0;
    static inline thread_local double floor_units = 0.0;
    /// Fired at most this many times per arming.
    static inline thread_local Index max_fires = 1;
    static inline thread_local Index fires = 0;
    /// The row's residual in floor units before and after the last firing.
    static inline thread_local double ratio_before = 0.0;
    static inline thread_local double ratio_after = 0.0;
    /// Also set the gray-hold flag at the firing (a pass that held, then repaired).
    static inline thread_local bool force_hold = false;
    static inline thread_local Index minor_at_fire = -1;
    static inline thread_local bool hold_at_fire = false;
    /// `gray_hold_prev` at the first pass after the firing (-1 before it): the hold a repair
    /// `continue` must not have spent.
    static inline thread_local int prev_after_fire = -1;

    static void reset() {
        armed = false;
        row = 0;
        floor_units = 0.0;
        max_fires = 1;
        fires = 0;
        ratio_before = 0.0;
        ratio_after = 0.0;
        force_hold = false;
        minor_at_fire = -1;
        hold_at_fire = false;
        prev_after_fire = -1;
    }
};

/// Called at the top of every pass: records what the pass after the firing inherited.
inline void qp_repair_seam_note_prev(bool gray_hold_prev) {
    using S = QpRepairSeam;
    if (S::armed && S::fires > 0 && S::prev_after_fire < 0) {
        S::prev_after_fire = gray_hold_prev ? 1 : 0;
    }
}

/// The hook, called before the successful rank-repair `continue`. Unarmed it returns at once.
inline void qp_post_repair_perturb(const QpProblem &qp, Vec &x, const QpOptions &eff_opts,
                                   Index minor, bool &gray_hold) {
    using S = QpRepairSeam;
    if (!S::armed || S::fires >= S::max_fires || S::row < 0 || S::row >= qp.me()) {
        return;
    }
    const Vec a = qp.Ae.row(S::row).transpose();
    const double b = qp.be(S::row);
    const double scale =
        std::max({1.0, std::abs(b), a.cwiseAbs().sum() * x.lpNorm<Eigen::Infinity>()});
    const double floor = eff_opts.feasibility_tol * scale;
    S::ratio_before = std::abs(a.dot(x) - b) / floor;
    const double target = S::floor_units * floor;
    x += ((target - (a.dot(x) - b)) / a.squaredNorm()) * a;
    S::ratio_after = std::abs(a.dot(x) - b) / floor;
    S::minor_at_fire = minor;
    S::hold_at_fire = gray_hold;
    if (S::force_hold) {
        gray_hold = true;
    }
    ++S::fires;
}

/// QPD rider N4: THE ZERO-MOTION CAP's SIZE, overridden. Armed (`cap >= 0`), the walk's cap test
/// reads `cap` in place of the derived 2 (n + mi + repair re-releases) on this thread; the test
/// itself (`pt_events > cap` ends the solve kNumericalError, zero_motion_cap_hits) is the
/// production code. It exists because, after the cap was sized correctly, the cap is reached only
/// by rare QPs whose walks are build-sensitive, so the cap's ENDING of the solve (the Lean model's
/// cap premise) would otherwise have no fixture that holds in every build. Unarmed (-1) it does
/// nothing.
struct QpZeroMotionCapSeam {
    static inline thread_local Index cap = -1;
    static Index size(Index derived) { return cap >= 0 ? cap : derived; }
};

/// walk-rows: THE ROW GUARD's arming (walk_engine.h section 5), per thread, read by
/// HVEN_QP_ROW_GUARD_ARMED() in the guard's condition. `disarmed` set: the guard does not run, so
/// a fixture can reproduce the leak the guard answers (QpRowGuard.*LeaksWithoutTheGuard).
struct QpRowGuardSeam {
    static inline thread_local bool disarmed = false;
    static bool armed() { return !disarmed; }
};

} // namespace hven::detail::testing

#endif // HVEN_TESTING
