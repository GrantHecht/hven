// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// QpEngine's named friend for hven_qp_tests, the ORDINARY executable (moved here from
// test_walk_engine_indefinite.cpp when test_degeneracy_bands.cpp needed it too). The seam
// executable has its own definition in qp/support/qp_engine_test_access.h; the two headers are
// never included in one TU. Nothing in a test may use this for anything the public surface can
// answer.

#include <memory>

#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/dense_independence.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/walk/ws_independence.h>

namespace hven::detail {
// M6 W2 T7 fix 3 (Y-5). The named friend of QpEngine, DEFINED here so R5's
// first pin can be read off `probe_inertia` itself instead of only off its
// consequence in the counters.
struct QpEngineTestAccess {
    using Pick0 = QpEngine::ExchangePick;
    static detail::InertiaVerdict probe(const QpEngine &eng, const QpProblem &qp,
                                        const WorkingSet &ws, detail::KktFactor &kkt,
                                        EliminatedFace &face, BorderState &border,
                                        QpCounters &counters, const QpOptions &opts) {
        return eng.probe_inertia(qp, ws, Vec::Zero(qp.n()), kkt, face, border, counters, opts);
    }
    // M7 QN stage 2: the convex certificate's gate, read directly (the flag's one consumer).
    static bool convex_overrules(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                 const Vec &lambda_e, const Vec &lambda_i, QpCounters &counters,
                                 const QpOptions &opts, detail::InertiaVerdict &verdict) {
        return QpEngine::convex_overrules_wrong_inertia(qp, ws, x, lambda_e, lambda_i, counters,
                                                        opts, verdict);
    }
    // The Farkas row-half verifier, read directly (the add-site's second reading and the terminal
    // classification's candidate check).
    static bool farkas_certifies(const QpEngine &eng, const QpProblem &qp, const Vec &x,
                                 const QpOptions &opts, const Vec &y_e, const Vec &y_i_raw) {
        Vec ai_norm1 = Vec::Zero(qp.mi());
        Vec ae_norm1 = Vec::Zero(qp.me());
        for (Index j = 0; j < qp.mi(); ++j) {
            ai_norm1(j) = qp.Ai.row(j).cwiseAbs().sum();
        }
        for (Index j = 0; j < qp.me(); ++j) {
            ae_norm1(j) = qp.Ae.row(j).cwiseAbs().sum();
        }
        return eng.farkas_certifies(qp, x, ai_norm1, ae_norm1, opts, y_e, y_i_raw);
    }
    // qp-indep R2: the no-admissible-member exit's certificate for a metric-free near-dependency.
    static bool near_dependency_farkas(const QpEngine &eng, const QpProblem &qp,
                                       const WorkingSet &ws, const Vec &x, const Pick0 &pick,
                                       bool is_ineq, Index idx, double row_scale,
                                       const QpOptions &opts, QpFarkasCertificate &cert) {
        Vec ai_norm1 = Vec::Zero(qp.mi());
        Vec ae_norm1 = Vec::Zero(qp.me());
        for (Index j = 0; j < qp.mi(); ++j) {
            ai_norm1(j) = qp.Ai.row(j).cwiseAbs().sum();
        }
        for (Index j = 0; j < qp.me(); ++j) {
            ae_norm1(j) = qp.Ae.row(j).cwiseAbs().sum();
        }
        return eng.verify_near_dependency_farkas(qp, ws, x, ai_norm1, ae_norm1, pick, is_ineq, idx,
                                                 row_scale, opts, cert);
    }
    // PF-2d: the dependency test on one candidate, counted (the grey re-read lives here).
    static detail::DepTest candidate(const QpProblem &qp, const WorkingSet &ws,
                                     const detail::DepFactorView &view, bool is_ineq, Index idx,
                                     QpCounters &counters, const QpOptions &opts) {
        return QpEngine::test_candidate(qp, ws, view, is_ineq, idx, counters, opts);
    }
    // QPD R1a: one ratio test, the blocker read back as plain values.
    struct RatioOut {
        double alpha = 0.0;
        int kind = 0; // 0 none, 1 row, 2 bound
        Index idx = -1;
        BoundState state = BoundState::kFree;
    };
    static RatioOut ratio(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                          const Vec &p, bool cap_at_unit, QpCounters &counters,
                          const BandCtx *band) {
        QpEngine::BlockKind k = QpEngine::BlockKind::kNone;
        RatioOut out;
        out.alpha = QpEngine::ratio_test(qp, ws, x, Aix, p, k, out.idx, out.state, cap_at_unit,
                                         counters, band);
        out.kind = k == QpEngine::BlockKind::kNone ? 0 : (k == QpEngine::BlockKind::kIneq ? 1 : 2);
        return out;
    }
    // QPD R1c: the exchange's selection, on hand-built dependency coefficients (the point memory
    // empty), and the closing exchange's commit.
    using Pick = QpEngine::ExchangePick;
    static Pick select_exchange(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                                const DepTest &t, bool is_ineq, Index idx, BoundState side,
                                const Vec &lambda_e, const Vec &lambda_i, const Vec &z, bool moves,
                                bool unlock, const ExchangeBand *xb) {
        const QpEngine::WalkSeen seen{};
        return QpEngine::select_exchange(qp, ws, shift, seen, t, is_ineq, idx, side, lambda_e,
                                         lambda_i, z, moves, unlock, xb);
    }
    // qp-indep S1b: the metric-free exchange (leaver from the dependency's support, re-tested in
    // ratio order), on the point memory empty and no band.
    static Pick supported_exchange(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                                   const DepTest &t, bool is_ineq, Index idx, BoundState side,
                                   const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                   DenseIndependence &dense, QpCounters &counters) {
        const QpEngine::WalkSeen seen{};
        return QpEngine::select_supported_exchange(qp, ws, shift, seen, t, is_ineq, idx, side,
                                                   lambda_e, lambda_i, z, /*moves=*/true,
                                                   /*unlock=*/false, nullptr, dense, counters);
    }
    static void commit_exchange_band(BandState &band, QpCounters &counters, const Pick &pick,
                                     bool entering_is_ineq, Index entering_idx) {
        QpEngine::commit_exchange_band(band, counters, pick,
                                       entering_is_ineq ? QpEngine::BlockKind::kIneq
                                                        : QpEngine::BlockKind::kBound,
                                       entering_idx);
    }
    // QPD R1a: the pass-over scan (shared band decision), built once and asked repeatedly.
    using Scan = QpEngine::PassOverScan;
    static RatioOut scan_next(Scan &scan, const Vec &p, bool cap_at_unit) {
        QpEngine::BlockKind k = QpEngine::BlockKind::kNone;
        RatioOut out;
        out.alpha = scan.next(p, k, out.idx, out.state, cap_at_unit);
        out.kind = k == QpEngine::BlockKind::kNone ? 0 : (k == QpEngine::BlockKind::kIneq ? 1 : 2);
        return out;
    }
    // qp-terminal-cert stage B: the enforced certificate's decision at one exit, read directly.
    static TerminalCertOutcome enforce_cert(const QpEngine &eng, const QpProblem &qp,
                                            const WorkingSet &ws, Vec &x, Vec &lambda_e,
                                            Vec &lambda_i, Vec &z, const QpOptions &opts,
                                            double cap, bool trusted, bool gray_return_allowed,
                                            bool release_allowed, TerminalCertBudget &budget,
                                            QpCounters &counters) {
        return eng.enforce_terminal_certificate(qp, ws, x, lambda_e, lambda_i, z, opts, cap, -1,
                                                trusted, gray_return_allowed, release_allowed,
                                                budget, counters);
    }
};
} // namespace hven::detail
