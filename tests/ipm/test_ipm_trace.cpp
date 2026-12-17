// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// test_ipm_trace.cpp -- the interior-point driver's trace-v1 records (`iter`,
// `solve.begin`/`solve.end`, `message`, the `ipm.phase.*` and `ipm.kkt_analysis`
// events) as the DRIVER produces them.
//
// The serializer's own golden lines live with every other golden line, in
// tests/trace/test_json_lines_trace_sink.cpp; what is pinned HERE is the driver side:
//
//   (i)   THE CALLBACK IS THE ORACLE. Both are attached at once, and the two
//         are emitted at the same point, so any divergence between the stream
//         and what the callback saw is a bug in one of them.
//
//   (ii)  BOTH EMIT SITES. A converged solve leaves through the converge-check
//         branch, whose row has no step leaving it (`null` step fields); a
//         max-iters solve runs out of the loop and never does.
//
//   (iii) `solve.begin`/`solve.end` on two exit statuses, their census, and
//         their single exit; the `message` records the engine raises.
//
//   (iv)  THE NULL SINK CHANGES NOTHING -- the same result, iteration count and
//         verdict with and without a sink attached.
//
//   (v)   ONE SINK, TWO ENGINES: `seq` stays contiguous across an SQP solve
//         followed by an IPM solve, `sid` takes the next ordinal, and `depth`
//         reads 0 throughout (the interior-point engine nests no driver).

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

// The portable stdout capture both console suites share (M6 W5 T8.7 fix1,
// astra's I2): this file used to carry its own copy, which included <unistd.h>
// and called the POSIX descriptor functions unconditionally -- source that
// cannot be compiled on Windows, where this target is also built.
#include <hven/core/ledger.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/trace/console_trace_sink.h>
#include <hven/trace/json_lines_trace_sink.h>

#include "ipm/support/declared_route.h" // NOLINT(build/include_subdir)
#include "ipm/support/ipm_row_view.h"
#include "ipm/support/terminal_record.h"
#include "model/support/hs_problems.h"
#include "support/console_capture.h"
#include "support/ipm_v020_search.h"

using namespace hven::detail;

namespace hven {
namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// ===========================================================================
// The fixtures
// ===========================================================================

/// @brief The canonical HS071 cell -- the same problem `test_ipm_solver_entry.cpp`
/// pins the interior-point driver's optimum on, so the stream is taken over a
/// trajectory that is already asserted elsewhere.
struct Hs071Problem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 4; }
    int num_cons() const { return 2; }
    int num_jac_nonzeros() const { return 8; }
    int num_hess_nonzeros() const { return 10; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << 1.0, 1.0, 1.0, 1.0;
        xu << 5.0, 5.0, 5.0, 5.0;
        gl << 25.0, 40.0;
        gu << kInfinity, 40.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = x[0] * x[3] * (x[0] + x[1] + x[2]) + x[2];
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[3] * (2.0 * x[0] + x[1] + x[2]);
        g[1] = x[0] * x[3];
        g[2] = x[0] * x[3] + 1.0;
        g[3] = x[0] * (x[0] + x[1] + x[2]);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[1] * x[2] * x[3];
        g[1] = x[0] * x[0] + x[1] * x[1] + x[2] * x[2] + x[3] * x[3];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0, 0, 1, 1, 1, 1;
        c << 0, 1, 2, 3, 0, 1, 2, 3;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1, 2, 2, 2, 3, 3, 3, 3;
        c << 0, 0, 1, 0, 1, 2, 0, 1, 2, 3;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v[0] = x[1] * x[2] * x[3];
        v[1] = x[0] * x[2] * x[3];
        v[2] = x[0] * x[1] * x[3];
        v[3] = x[0] * x[1] * x[2];
        v[4] = 2.0 * x[0];
        v[5] = 2.0 * x[1];
        v[6] = 2.0 * x[2];
        v[7] = 2.0 * x[3];
    }
    void eval_hessian(hven::ConstVecRef x, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        const double x0 = x[0], x1 = x[1], x2 = x[2], x3 = x[3];
        v[0] = obj_factor * 2 * x3 + lambda[1] * 2;
        v[1] = obj_factor * x3 + lambda[0] * x2 * x3;
        v[2] = lambda[1] * 2;
        v[3] = obj_factor * x3 + lambda[0] * x1 * x3;
        v[4] = lambda[0] * x0 * x3;
        v[5] = lambda[1] * 2;
        v[6] = obj_factor * (2 * x0 + x1 + x2) + lambda[0] * x1 * x2;
        v[7] = obj_factor * x0 + lambda[0] * x0 * x2;
        v[8] = obj_factor * x0 + lambda[0] * x0 * x1;
        v[9] = lambda[1] * 2;
    }
    std::string name() const override { return "Hs071Problem"; }
};

/// @brief A second program with a DIFFERENT structure: two variables, one
/// inequality row, a diagonal Hessian. Nothing about its KKT pattern can be
/// HS071's, so a solver that has just solved HS071 must lay a fresh analysis to
/// solve this one -- which is the situation M6 W5 T8.7 fix1's L3 pins the
/// per-call factorization delta across.
struct TwoVarProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -10.0, -10.0;
        xu << 10.0, 10.0;
        gl << 1.0;
        gu << kInfinity;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = (x[0] - 2.0) * (x[0] - 2.0) + (x[1] - 3.0) * (x[1] - 3.0);
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 2.0 * (x[0] - 2.0);
        g[1] = 2.0 * (x[1] - 3.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v[0] = 1.0;
        v[1] = 1.0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = 2.0 * obj_factor;
        v[1] = 2.0 * obj_factor;
    }
    std::string name() const override { return "TwoVarProblem"; }
};

/// @brief THE DETERMINISTIC FACTOR-TIME MESSAGE FIXTURE (M6 W5 T8.7b fix1,
/// astra's I2 with the lane's section 2.2 ruling).
///
/// A two-variable box-constrained problem whose objective is CONCAVE --
/// `f = -50 (x0^2 + x1^2)`, so the Hessian is `-100 I` at every point and the
/// KKT system's (1,1) block is negative definite at the start point, well
/// beyond anything the bound-barrier diagonal adds back. Its FIRST
/// factorization therefore has the wrong inertia by construction.
///
/// Paired with `max_refac = 0` -- legal, validated `>= 0` only
/// (`ipm_options.cpp:160`), and the ladder is `for (i = 0; i < max_refac; ++i)`
/// -- the wrong-inertia factorization falls straight through an EMPTY ladder to
/// the `inertia_exhausted` emit at `factor_impl`'s tail, on iteration 0, with
/// `k == 0`. No backend behaviour is being relied on to produce it, which is
/// why this is the fixture rather than a duplicated-row `rank_deficiency`
/// probe: whether Pardiso reports a duplicated equality row as an inertia
/// mismatch or as a perturbed pivot is the BACKEND's choice and would make the
/// pin MKL-only.
struct NonconvexProblem : Nlp {
    hven::NlpDimensions dimensions() const override {
        return {num_vars(), num_cons(), num_jac_nonzeros(), num_hess_nonzeros()};
    }

    int num_vars() const { return 2; }
    int num_cons() const { return 1; }
    int num_jac_nonzeros() const { return 2; }
    int num_hess_nonzeros() const { return 2; }

    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -10.0, -10.0;
        xu << 10.0, 10.0;
        gl << 1.0;
        gu << kInfinity;
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        f = -50.0 * (x[0] * x[0] + x[1] * x[1]);
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = -100.0 * x[0];
        g[1] = -100.0 * x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[0] + x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v[0] = 1.0;
        v[1] = 1.0;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = -100.0 * obj_factor;
        v[1] = -100.0 * obj_factor;
    }
    std::string name() const override { return "NonconvexProblem"; }
};

Eigen::VectorXd nonconvex_start() {
    Eigen::VectorXd x0(2);
    x0 << 0.5, 0.5;
    return x0;
}

/// A solver over `NonconvexProblem` with the empty ladder and no console, with
/// the program it solves (M6 W5 T8.9: declared_route.h's IpmCase). On the v0.2.0 search: the
/// empty ladder is its inertia ladder (the 0.2.1 default's Algorithm IC does not read the cap).
hven_ipm_tests::IpmCase nonconvex_solver() {
    hven_ipm_tests::IpmCase c{hven::detail::make_nlp_program(std::make_shared<NonconvexProblem>()),
                              std::make_unique<hven::IpmSolver>()};
    auto o = hven::test_support::ipm_v020_search(c.engine->options());
    o.common.verbosity = hven::Verbosity::kSilent;
    o.advanced.max_inertia_correction_attempts = 0;
    c.engine->set_options(std::move(o));
    return c;
}

Eigen::VectorXd two_var_start() {
    Eigen::VectorXd x0(2);
    x0 << 0.0, 0.0;
    return x0;
}

Eigen::VectorXd hs071_start() {
    Eigen::VectorXd x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    return x0;
}

/// @brief A problem with NO feasible point: x0^2 + x1^2 + 1 = 0, whose violation
/// has a strict stationary point at the origin -- the shape the restoration phase
/// converges to and then declares locally infeasible. It is the cheapest cell
/// that drives the engine to that door.
struct InfeasibleProblem : Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl << -kInfinity, -kInfinity;
        xu << kInfinity, kInfinity;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = x[0] * x[0] + x[1] * x[1] + 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v << 2.0 * x[0], 2.0 * x[1];
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v << 2.0 * lambda[0], 2.0 * lambda[0];
    }
    std::string name() const override { return "InfeasibleProblem"; }
};

/// @brief The SQP side of pin (v): the smallest model that makes `SqpSolver`
/// write a `solve.begin`/`solve.end` pair -- min (x0-2)^2 + (x1+1)^2 s.t. x0 + x1 = 1,
/// 0 <= x <= 4. Nothing about it is asserted except that its stream exists.
class TinySqpModel : public NlpModel {
  public:
    TinySqpModel() : lower_(Vec::Zero(2)), upper_(Vec::Constant(2, 4.0)) {}

    Index n() const override { return 2; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }

    double eval_f(const Vec &x) const override {
        return (x(0) - 2.0) * (x(0) - 2.0) + (x(1) + 1.0) * (x(1) + 1.0);
    }
    Vec eval_grad(const Vec &x) const override {
        Vec g(2);
        g << 2.0 * (x(0) - 2.0), 2.0 * (x(1) + 1.0);
        return g;
    }
    Vec eval_ce(const Vec &x) const override {
        Vec c(1);
        c << x(0) + x(1) - 1.0;
        return c;
    }
    Vec eval_ci(const Vec &) const override { return Vec(0); }

    SpMatRM eval_hess(const Vec &, double obj_scale, const Vec &, const Vec &) const override {
        SpMatRM h(2, 2);
        std::vector<Eigen::Triplet<double>> t{{0, 0, 2.0 * obj_scale}, {1, 1, 2.0 * obj_scale}};
        h.setFromTriplets(t.begin(), t.end());
        h.makeCompressed();
        return h;
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        SpMatRM j(1, 2);
        std::vector<Eigen::Triplet<double>> t{{0, 0, 1.0}, {0, 1, 1.0}};
        j.setFromTriplets(t.begin(), t.end());
        j.makeCompressed();
        return j;
    }
    SpMatRM eval_jac_i(const Vec &) const override {
        SpMatRM j(0, 2);
        j.makeCompressed();
        return j;
    }

    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return Vec::Constant(2, 0.5); }

  private:
    Vec lower_;
    Vec upper_;
};

// ===========================================================================
// Stream helpers -- the writer's layout is ASSUMED, exactly as the T1 pins do
// ===========================================================================

std::vector<std::string> split_lines(const std::string &s) {
    std::vector<std::string> out;
    std::size_t begin = 0;
    while (begin < s.size()) {
        const std::size_t nl = s.find('\n', begin);
        if (nl == std::string::npos) {
            out.push_back(s.substr(begin));
            break;
        }
        out.push_back(s.substr(begin, nl - begin));
        begin = nl + 1;
    }
    return out;
}

/// @brief The token a key maps to, or an empty string when the key is absent.
/// Flat events only, which is every event this file reads.
std::string field(const std::string &line, const std::string &k) {
    const std::string pat = "\"" + k + "\":";
    const std::size_t p = line.find(pat);
    if (p == std::string::npos) {
        return {};
    }
    const std::size_t begin = p + pat.size();
    std::size_t e = begin;
    bool in_str = false;
    bool esc = false;
    for (; e < line.size(); ++e) {
        const char c = line[e];
        if (in_str) {
            if (esc) {
                esc = false;
            } else if (c == '\\') {
                esc = true;
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }
        if (c == '"') {
            in_str = true;
        } else if (c == ',' || c == '}') {
            break;
        }
    }
    return line.substr(begin, e - begin);
}

std::vector<std::string> lines_of_event(const std::string &stream, const std::string &ev) {
    std::vector<std::string> out;
    for (const std::string &l : split_lines(stream)) {
        if (field(l, "ev") == "\"" + ev + "\"") {
            out.push_back(l);
        }
    }
    return out;
}

/// @brief The whole `iter` body, keys included, so a comparison against a
/// second serialization of the same record is byte-for-byte. The envelope (which
/// carries the sink-owned `seq` and `sid`) is cut off at the `eng` key.
std::string body_after_envelope(const std::string &line) {
    const std::string pat = "\"eng\":\"";
    const std::size_t p = line.find(pat);
    if (p == std::string::npos) {
        return {};
    }
    const std::size_t comma = line.find(',', p);
    if (comma == std::string::npos) {
        return {};
    }
    return line.substr(comma + 1);
}

/// @brief Serializes one record through a throwaway sink, so a recorded
/// `IterationRecord` is compared through the SAME writer the stream used -- a
/// field-by-field comparison here would be a second, weaker copy of the key
/// list.
std::string serialize_iter(const IterationRecord &record) {
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    sink.on_iter(IterTraceEvent{record});
    return body_after_envelope(split_lines(os.str()).front());
}

/// @brief Records every `IterationRecord` the TRACE hands out.
///
/// ONE SINK MAY BE ATTACHED AT A TIME, so this one FORWARDS: the solver sees
/// this object, and this object hands every event on to the JsonLines sink the
/// stream assertions read. The stream is byte-for-byte what it would have been
/// with the writer attached directly -- the forwarding adds nothing to it and
/// drops nothing from it.
struct RecordOracle : public TraceSink {
    TraceSink *inner = nullptr;
    std::vector<IterationRecord> seen;

    explicit RecordOracle(TraceSink *next) : inner(next) {}

    void on_iter(const IterTraceEvent &e) override {
        seen.push_back(e.record);
        inner->on_iter(e);
    }
    void on_solve_begin(const SolveBeginTraceEvent &e) override { inner->on_solve_begin(e); }
    void on_message(const MessageTraceEvent &e) override { inner->on_message(e); }
    void on_solve_end(const SolveEndTraceEvent &e) override { inner->on_solve_end(e); }
    void on_ipm_phase_begin(const IpmPhaseTraceEvent &e) override { inner->on_ipm_phase_begin(e); }
    void on_ipm_phase_end(const IpmPhaseTraceEvent &e) override { inner->on_ipm_phase_end(e); }
    void on_ipm_kkt_analysis(const IpmKktAnalysisTraceEvent &e) override {
        inner->on_ipm_kkt_analysis(e);
    }
    void on_ipm_phase_exit(const IpmPhaseExitTraceEvent &e) override {
        inner->on_ipm_phase_exit(e);
    }
    void on_ipqp_iter(const IpqpIterTraceEvent &e) override { inner->on_ipqp_iter(e); }
    void on_ipqp_reg(const IpqpRegTraceEvent &e) override { inner->on_ipqp_reg(e); }
    void on_ipqp_restart(const IpqpRestartTraceEvent &e) override { inner->on_ipqp_restart(e); }
    void on_ipqp_route(const IpqpRouteTraceEvent &e) override { inner->on_ipqp_route(e); }
    void on_ipqp_certify(const IpqpCertifyTraceEvent &e) override { inner->on_ipqp_certify(e); }
    void on_ipqp_escape(const IpqpEscapeTraceEvent &e) override { inner->on_ipqp_escape(e); }
    void on_qp_mode(const QpModeTraceEvent &e) override { inner->on_qp_mode(e); }
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &e) override {
        inner->on_fallback_verdict(e);
    }
};

/// @brief Records every event the SHARED ITERATION CALLBACK is handed -- the
/// oracle (M6 W5 T8.6; it recorded `IpmIterate` from the late callback until
/// that callback was retired). Installed alongside the sink so both observe the
/// same iterations.
///
/// WHAT IT CAN STILL COMPARE, AND WHAT IT CANNOT. The old oracle re-serialized
/// the very record the stream had written, so its comparison covered every
/// field of the line. The shared event is a DIFFERENT view -- declared space,
/// caller units, four shared diagnostics in place of the engine's own -- so the
/// two overlap in the row's IDENTITY (`iter`) and its OBJECTIVE (`prim_obj`,
/// which is `f` at obj_scale 1) and in nothing else. Those two are what these
/// tests now compare, one per row and in order, plus the count identity that
/// was always the point: one event per `iter` line.
struct CallbackOracle {
    struct Seen {
        Index iteration = 0;
        Index phase = 0;
        double f = 0.0;
    };
    std::vector<Seen> seen;

    hven::IterationCallback hook() {
        return [this](const hven::IterationEvent &ev) {
            this->seen.push_back(
                Seen{ev.iteration, (ev.ipm ? ev.ipm->phase : hven::Index{-1}), ev.f});
            return hven::CallbackAction::kContinue;
        };
    }
};

// ===========================================================================
// (i) THE CALLBACK IS THE ORACLE
// ===========================================================================

TEST(IpmTrace, IterCountEqualsTheReportedIterationsAndTheCallbackInvocations) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    CallbackOracle oracle;
    solver.attach_trace(&sink);
    solver.set_iteration_callback(oracle.hook());

    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    const hven::SolveStatus flag = result.status;
    ASSERT_EQ(flag, hven::SolveStatus::kOptimal);

    const std::vector<std::string> iter_lines = lines_of_event(os.str(), "iter");
    const Index reported = result.iterations;
    ASSERT_GT(reported, 1);
    // IDENTITY 1: the interior-point engine's `iter` lines are its `iterations`.
    EXPECT_EQ(static_cast<Index>(iter_lines.size()), reported);
    EXPECT_EQ(oracle.seen.size(), iter_lines.size());
}

TEST(IpmTrace, EveryIterLineIsTheRecordTheCallbackSawInTheSameOrder) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    RecordOracle records(&sink);
    CallbackOracle oracle;
    solver.attach_trace(&records);
    solver.set_iteration_callback(oracle.hook());
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const std::vector<std::string> iter_lines = lines_of_event(os.str(), "iter");
    ASSERT_EQ(iter_lines.size(), oracle.seen.size());
    ASSERT_EQ(iter_lines.size(), records.seen.size());
    ASSERT_FALSE(iter_lines.empty());

    // (a) EVERY FIELD OF EVERY LINE, byte for byte (M6 W5 T8.6 fix1, astra item
    //     6). The recorded record is re-serialized through the SAME writer, so
    //     this covers the whole key list -- the two `null` conventions included
    //     -- and not a subset chosen by hand.
    for (std::size_t k = 0; k < iter_lines.size(); ++k) {
        EXPECT_EQ(body_after_envelope(iter_lines[k]), serialize_iter(records.seen[k]))
            << "at iter line " << k;
    }
    // FALSIFIABILITY: the comparison above must be able to fail. A record whose
    // iteration index is bumped serializes differently.
    IterationRecord mutated = records.seen.back();
    mutated.iteration += 1;
    EXPECT_NE(body_after_envelope(iter_lines.back()), serialize_iter(mutated));

    // (b) AND THE EVENT ORACLE, on the two quantities the event and the line
    //     share. Two instruments, two claims: (a) says the LINE is the record,
    //     (b) says the EVENT is the same iterate as the line.
    for (std::size_t k = 0; k < iter_lines.size(); ++k) {
        // ONE EVENT PER LINE, IN ORDER, describing the SAME iterate: the row's
        // own index and the objective at it. `{:.17g}` round-trips exactly, so
        // the objective comparison is an equality and not a tolerance -- the
        // line's `f` is the caller-unit objective, exactly the event's.
        EXPECT_EQ(std::stoll(field(iter_lines[k], "iteration")), oracle.seen[k].iteration)
            << "at iter line " << k;
        EXPECT_EQ(std::stod(field(iter_lines[k], "f")), oracle.seen[k].f) << "at iter line " << k;
        EXPECT_EQ(std::stoll(field(iter_lines[k], "phase")), oracle.seen[k].phase)
            << "at iter line " << k;
    }
    // FALSIFIABILITY: the comparison above must be able to fail. Shifted by one
    // row it does -- consecutive iterates of this solve carry distinct indices
    // and distinct objectives.
    ASSERT_GT(iter_lines.size(), 1u);
    EXPECT_NE(std::stoll(field(iter_lines.back(), "iteration")),
              oracle.seen[oracle.seen.size() - 2].iteration);
}

TEST(IpmTrace, TheLastIterLineEqualsTheLastRecordTheCallbackSaw) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    CallbackOracle oracle;
    solver.attach_trace(&sink);
    solver.set_iteration_callback(oracle.hook());
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const std::vector<std::string> iter_lines = lines_of_event(os.str(), "iter");
    ASSERT_FALSE(iter_lines.empty());
    ASSERT_FALSE(oracle.seen.empty());
    // THE TERMINAL ROW FIRES TOO (M6 W5 T8.6's `IpmTerminalRowStillFires`, read
    // from the trace's side): the last event describes the last line.
    EXPECT_EQ(std::stoll(field(iter_lines.back(), "iteration")), oracle.seen.back().iteration);
    EXPECT_EQ(std::stod(field(iter_lines.back(), "f")), oracle.seen.back().f);
}

TEST(IpmTrace, TheTwoProximalShiftsAreNullOnTheClassicPathAndNumbersUnderProximalMode) {
    // The absence rule: "proximal mode off" is `null`. The classic path has no
    // proximal shift on any iteration, which is not a shift of 0.
    const auto classic_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver classic;
    hven::IpmResult classic_result;
    {
        auto o = classic.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        classic.set_options(std::move(o));
    }
    std::ostringstream os_classic;
    JsonLinesTraceSink sink_classic(os_classic);
    classic.attach_trace(&sink_classic);
    classic_result = classic.solve(hven::detail::problem_ref(*classic_program), hs071_start());
    ASSERT_EQ(classic_result.status, hven::SolveStatus::kOptimal);
    // 12b: `regularization_dual` is the reaching step's dual shift on EITHER path (a number,
    // 0 when none was applied); only a phase's first row, which no step reached, is `null`.
    bool first_line = true;
    for (const std::string &l : lines_of_event(os_classic.str(), "iter")) {
        EXPECT_EQ(field(l, "proximal_primal"), "null");
        if (first_line) {
            EXPECT_EQ(field(l, "regularization_dual"), "null");
        } else {
            EXPECT_NE(field(l, "regularization_dual"), "null") << l;
            EXPECT_GE(std::stod(field(l, "regularization_dual")), 0.0) << l;
        }
        first_line = false;
    }

    const auto prox_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver prox;
    hven::IpmResult prox_result;
    {
        auto o = prox.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        prox.set_options(std::move(o));
    }
    {
        auto o = prox.options();
        o.advanced.inertia_mode = IpmInertiaMode::kProximalRegularization;
        prox.set_options(std::move(o));
    }
    std::ostringstream os_prox;
    JsonLinesTraceSink sink_prox(os_prox);
    prox.attach_trace(&sink_prox);
    prox.solve(hven::detail::problem_ref(*prox_program), hs071_start());
    const std::vector<std::string> prox_lines = lines_of_event(os_prox.str(), "iter");
    ASSERT_FALSE(prox_lines.empty());
    // NOT EVERY line: the converge-check exit fires before any factorization,
    // so its row has no step leaving it and carries `null`. At least one
    // factorized iteration must report a real pair, or "null" would mean nothing.
    int numeric = 0;
    for (const std::string &l : prox_lines) {
        if (field(l, "proximal_primal") != "null") {
            ++numeric;
            EXPECT_NE(field(l, "regularization_dual"), "null");
        }
    }
    EXPECT_GT(numeric, 0);
}

// ===========================================================================
// (ii) BOTH EMIT SITES
// ===========================================================================

/// @brief Does this line come from SITE 1, the converge-check early exit?
///
/// THAT SITE'S ROW IS REACHED BY A STEP AND LEFT BY NONE: the branch leaves
/// before any factorization, line search or barrier evaluation, so every field
/// the step would have produced is `null` (the step, the acceptance, the three
/// alphas, the line-search count, the barrier objective and the merit). Site 2's
/// row has all of them written from the iteration that just ran.
///
/// NOT `inertia_corrections` alone: it counts INERTIA-PERTURBATION ladder steps,
/// not factorizations, and reads 0 at site 2 on a cell that never needs one --
/// but it is `null` at site 1 with the rest.
bool looks_like_the_early_exit_site(const std::string &line) {
    // 12b: the row's step members describe the step that REACHED it, which the early-exit
    // row has; the one fact of the step LEAVING a row is the barrier objective at the next mu.
    return field(line, "barrier_objective_next_mu") == "null";
}

TEST(IpmTrace, AConvergedSolveLeavesThroughTheConvergeCheckSiteAndAMaxItersSolveDoesNot) {
    const auto converged_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver converged;
    hven::IpmResult converged_result;
    {
        auto o = converged.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        converged.set_options(std::move(o));
    }
    std::ostringstream os_c;
    JsonLinesTraceSink sink_c(os_c);
    converged.attach_trace(&sink_c);
    converged_result =
        converged.solve(hven::detail::problem_ref(*converged_program), hs071_start());
    ASSERT_EQ(converged_result.status, hven::SolveStatus::kOptimal);
    const std::vector<std::string> c_lines = lines_of_event(os_c.str(), "iter");
    ASSERT_GT(c_lines.size(), 1u);

    // EXACTLY ONE line comes from site 1, and it is the LAST: the branch that
    // fires it also leaves the loop.
    int early = 0;
    for (const std::string &l : c_lines) {
        early += looks_like_the_early_exit_site(l) ? 1 : 0;
    }
    EXPECT_EQ(early, 1);
    EXPECT_TRUE(looks_like_the_early_exit_site(c_lines.back()));
    // Every other line is site 2's, so BOTH sites emitted on this one solve.
    EXPECT_FALSE(looks_like_the_early_exit_site(c_lines.front()));

    const auto truncated_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver truncated;
    hven::IpmResult truncated_result;
    {
        auto o = truncated.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 3;
        truncated.set_options(std::move(o));
    }
    std::ostringstream os_t;
    JsonLinesTraceSink sink_t(os_t);
    truncated.attach_trace(&sink_t);
    truncated_result =
        truncated.solve(hven::detail::problem_ref(*truncated_program), hs071_start());
    ASSERT_EQ(truncated_result.status, hven::SolveStatus::kIterationLimit);
    const std::vector<std::string> t_lines = lines_of_event(os_t.str(), "iter");
    // THE CONTROL that makes the signature above mean something: a solve that
    // runs out of iterations never reaches site 1, so no line matches -- the
    // predicate is not simply true of every line.
    ASSERT_EQ(t_lines.size(), 3u);
    for (const std::string &l : t_lines) {
        EXPECT_FALSE(looks_like_the_early_exit_site(l)) << l;
    }
}

TEST(IpmTrace, ThePerturbedPivotCountIsTheBackendsOwnAndNeverAFabricatedZero) {
    // CLAUDE.md section 6. `KktFactorization::ppivs()` projects an ABSENT
    // backend count to the integer 0 (`.value_or(0)`), so the stream must read
    // the factorization's own optional instead of repeating that 0.
    //
    // BOTH ARMS ARE COMPILED FROM ONE SOURCE and the backend picks which runs,
    // so the macOS lane executes the Accelerate arm without an edit here.
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        // The count is the PLATFORM backend's own, so the sparse arm on purpose
        // (M8 DN-3 flip: HS071 is below kAuto's threshold; the dense arm reports none).
        o.linear.dense_policy = hven::linear::DensePolicy::kNever;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const std::vector<std::string> iter_lines = lines_of_event(os.str(), "iter");
    ASSERT_GT(iter_lines.size(), 1u);
    int factorized = 0;
    for (const std::string &l : iter_lines) {
        if (field(l, "regularization_dual") == "null") {
            // NOTHING REACHED IT (a phase's first row, 12b): no factorization is reported on
            // it, so there is no pivot count on either backend -- `null`, not a 0 default.
            EXPECT_EQ(field(l, "perturbed_pivots"), "null") << l;
            continue;
        }
        ++factorized;
#if defined(USE_ACCELERATE_SPARSE)
        // Accelerate reports NO perturbed-pivot count at all, so every
        // factorized line is `null` too. UNOBSERVED here; the macOS lane runs
        // this arm.
        EXPECT_EQ(field(l, "perturbed_pivots"), "null") << l;
#else
        // MKL Pardiso does count them, so a factorized line carries a NUMBER --
        // which is what makes the `null`s above a reading rather than a blanket.
        const std::string v = field(l, "perturbed_pivots");
        EXPECT_NE(v, "null") << l;
        EXPECT_GE(std::stoll(v), 0) << l;
#endif
    }
    EXPECT_GT(factorized, 0) << "the cell must actually factorize";
}

// ===========================================================================
// (iii) `ipm.solve`
// ===========================================================================

TEST(IpmTrace, SolveWritesExactlyOnePairPerEntryPointAndBracketsEveryIterLine) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const std::vector<std::string> all = split_lines(os.str());
    ASSERT_GE(all.size(), 3u);
    EXPECT_EQ(field(all.front(), "ev"), "\"solve.begin\"");
    EXPECT_EQ(field(all.back(), "ev"), "\"solve.end\"");
    EXPECT_EQ(lines_of_event(os.str(), "solve.begin").size(), 1u);
    EXPECT_EQ(lines_of_event(os.str(), "solve.end").size(), 1u);
    for (const std::string &l : all) {
        EXPECT_EQ(field(l, "depth"), "0");
        EXPECT_EQ(field(l, "sid"), "1") << "one depth-0 solve, one sid";
        EXPECT_EQ(field(l, "eng"), "\"ipm\"");
        EXPECT_EQ(field(l, "v"), "1");
    }
    // LINES PER RECORD KIND, and no out-of-schema spelling anywhere.
    EXPECT_EQ(static_cast<Index>(lines_of_event(os.str(), "iter").size()), result.iterations)
        << "identity 1";
    // The quoted token: the counter name ipm.curvature_tests_unknown_pivots (written by the 0.2.1
    // default) contains the bare word, and is in the schema.
    EXPECT_EQ(os.str().find("\"unknown\""), std::string::npos);
}

TEST(IpmTrace, SolveBeginCarriesHs071sDimensionsCensusAndSettings) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 40;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);

    const std::vector<std::string> begin = lines_of_event(os.str(), "solve.begin");
    ASSERT_EQ(begin.size(), 1u);
    const std::string &b = begin.front();
    // THE DECLARED PROBLEM'S CENSUS (`ProblemStatistics`, verbatim): all four
    // variables carry 1 <= x <= 5, so every one of them is `boxed`. HS071 enters
    // as a split-form program (me equalities, mi rows c_I <= 0), whose census is
    // `ProblemStatistics`' split form: one equality row and one `upper_bounded` row.
    EXPECT_EQ(field(b, "variables"), "4");
    EXPECT_EQ(field(b, "free_variables"), "0");
    EXPECT_EQ(field(b, "lower_bounded_variables"), "0");
    EXPECT_EQ(field(b, "upper_bounded_variables"), "0");
    EXPECT_EQ(field(b, "boxed_variables"), "4");
    EXPECT_EQ(field(b, "fixed_variables"), "0");
    EXPECT_EQ(field(b, "constraints"), "2");
    EXPECT_EQ(field(b, "equality_rows"), "1");
    EXPECT_EQ(field(b, "lower_bounded_rows"), "0");
    EXPECT_EQ(field(b, "upper_bounded_rows"), "1");
    EXPECT_EQ(field(b, "range_rows"), "0");
    EXPECT_EQ(field(b, "free_rows"), "0");
    EXPECT_EQ(field(b, "max_iterations"), "40");
    // The solver's own split (HS071's one two-sided row is split by the
    // transcription into an equality and an inequality) is in the `ipm` block.
    EXPECT_EQ(field(b, "reduced_variables"), "4");
    EXPECT_EQ(field(b, "equality_rows"), "1");
    EXPECT_EQ(field(b, "inequality_rows"), "1");
    EXPECT_EQ(field(b, "phases"), "1");
    EXPECT_EQ(field(b, "hven_version").empty(), false);
    EXPECT_EQ(field(b, "inertia_mode"), "\"classic\"");
    EXPECT_EQ(field(b, "restoration_mode"), "\"l1_nested\""); // the default since 0.2.1
}

// THE ENGINE BLOCK'S ROW COUNTS ON A PROBLEM WHOSE TWO COUNTS DIFFER (M8 step 12c). HS071
// has one equality and one inequality, so a writer that swapped the two engine-block members
// passed every HS071 test; HS43 has none and three. Read from inside the `ipm` / `sqp` block:
// the top-level census also carries an `equality_rows` key, which a whole-line lookup finds
// first. Both engines.
TEST(IpmTrace, SolveBeginEngineBlockRowCountsOnUnequalCounts) {
    const test_support::HsProblem p = test_support::make_hs(43);
    const Index me = p.model->me();
    const Index mi = p.model->mi();
    ASSERT_NE(me, mi) << "fixture premise: the two counts differ";
    for (const bool sqp : {false, true}) {
        SCOPED_TRACE(sqp ? "sqp" : "ipm");
        std::ostringstream os;
        JsonLinesTraceSink sink(os);
        if (sqp) {
            SqpOptions opts;
            opts.common.max_iterations = 60;
            SqpSolver driver(opts);
            driver.attach_trace(&sink);
            (void)driver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
        } else {
            hven::IpmSolver solver;
            auto o = solver.options();
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.max_iterations = 60;
            solver.set_options(std::move(o));
            solver.attach_trace(&sink);
            (void)solver.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
        }
        const std::vector<std::string> begin = lines_of_event(os.str(), "solve.begin");
        ASSERT_EQ(begin.size(), 1u);
        const std::string open = sqp ? "\"sqp\":{" : "\"ipm\":{";
        const std::size_t at = begin.front().find(open);
        ASSERT_NE(at, std::string::npos);
        const std::string block = begin.front().substr(at + open.size());
        EXPECT_EQ(field(block, "equality_rows"), std::to_string(me));
        EXPECT_EQ(field(block, "inequality_rows"), std::to_string(mi));
    }
}

// SOLVE.END'S IPM TIMINGS ARE IpmResult::timing, FIELD FOR FIELD (M8 step 12c), read off the
// event a capture sink receives: a member filled from the wrong clock (other_seconds from
// print_seconds, say) differs from the result's own field. Wall-clock values are compared for
// identity of source, not asserted as measurements.
TEST(IpmTrace, SolveEndIpmTimingsAreTheResultsTimingFieldForField) {
    struct EndCapture : public TraceSink {
        std::optional<IpmSolveEndInfo> ipm;
        void on_solve_end(const SolveEndTraceEvent &e) override { ipm = e.ipm; }
    };
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    EndCapture cap;
    solver.attach_trace(&cap);
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    ASSERT_TRUE(cap.ipm.has_value());
    const IpmSolveEndInfo &i = *cap.ipm;
    const hven::IpmTiming &t = result.timing;
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.total_seconds),
              std::bit_cast<std::uint64_t>(t.total_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.preprocessing_seconds),
              std::bit_cast<std::uint64_t>(t.preprocessing_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.evaluation_seconds),
              std::bit_cast<std::uint64_t>(t.evaluation_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.kkt_seconds),
              std::bit_cast<std::uint64_t>(t.kkt_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.print_seconds),
              std::bit_cast<std::uint64_t>(t.print_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.solver_initialization_seconds),
              std::bit_cast<std::uint64_t>(t.solver_initialization_seconds));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(i.other_seconds),
              std::bit_cast<std::uint64_t>(t.other_seconds()));
    // NON-VACUITY: the seven are not all one value, so a member read from a sibling clock
    // differs (a silent solve still spends time outside the four categorized clocks).
    EXPECT_NE(t.other_seconds(), t.print_seconds);
    EXPECT_NE(t.total_seconds, t.other_seconds());
}

TEST(IpmTrace, SolveOptimizeReportsTwoPhasesAndNumbersItsIterLinesByPhase) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    {
        auto o = solver.options();
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());

    const std::vector<std::string> begin = lines_of_event(os.str(), "solve.begin");
    ASSERT_EQ(begin.size(), 1u);
    EXPECT_EQ(field(begin.front(), "phases"), "2");
    // ONE pair for the whole entry point, not one per phase -- which is why the
    // per-line `phase` key exists: `iter` restarts at 0 in each phase.
    EXPECT_EQ(lines_of_event(os.str(), "solve.end").size(), 1u);
    // BOTH phases must appear (fix round 1, M-3): tracking only phase 1 would
    // be satisfied by an entirely phase-1 stream, which is exactly the bug a
    // mis-set `trace_phase_` would produce.
    bool saw_phase_zero = false;
    bool saw_phase_one = false;
    for (const std::string &l : lines_of_event(os.str(), "iter")) {
        const std::string p = field(l, "phase");
        EXPECT_TRUE(p == "0" || p == "1") << p;
        saw_phase_zero = saw_phase_zero || p == "0";
        saw_phase_one = saw_phase_one || p == "1";
    }
    EXPECT_TRUE(saw_phase_zero);
    EXPECT_TRUE(saw_phase_one);
    // ... and the FIRST phase's lines precede the second's, so `phase` is
    // monotone over the stream rather than merely present in both values.
    Index last = 0;
    for (const std::string &l : lines_of_event(os.str(), "iter")) {
        const Index p = static_cast<Index>(std::stoll(field(l, "phase")));
        EXPECT_GE(p, last);
        last = p;
    }
}

TEST(IpmTrace, SolveEndReportsTheDriversOwnStatusOnTwoDifferentExits) {
    const auto converged_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver converged;
    hven::IpmResult converged_result;
    {
        auto o = converged.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        converged.set_options(std::move(o));
    }
    std::ostringstream os_c;
    JsonLinesTraceSink sink_c(os_c);
    converged.attach_trace(&sink_c);
    converged_result =
        converged.solve(hven::detail::problem_ref(*converged_program), hs071_start());
    ASSERT_EQ(converged_result.status, hven::SolveStatus::kOptimal);
    const std::vector<std::string> end_c = lines_of_event(os_c.str(), "solve.end");
    ASSERT_EQ(end_c.size(), 1u);
    // The event carries `SolveStatus`, so a converged solve reads `optimal` and a
    // truncated one `max_iter`; the declared result fields ride along.
    EXPECT_EQ(field(end_c.front(), "status"), "\"optimal\"");
    EXPECT_EQ(field(end_c.front(), "stop_reason"),
              std::string("\"") + to_string(converged_result.stop_reason) + "\"");
    EXPECT_EQ(field(end_c.front(), "iterations"), std::to_string(converged_result.iterations));
    EXPECT_NE(field(end_c.front(), "message"), "null");
    EXPECT_EQ(field(end_c.front(), "returned_best_iterate"), "false");

    const auto truncated_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver truncated;
    hven::IpmResult truncated_result;
    {
        auto o = truncated.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 3;
        truncated.set_options(std::move(o));
    }
    std::ostringstream os_t;
    JsonLinesTraceSink sink_t(os_t);
    truncated.attach_trace(&sink_t);
    truncated_result =
        truncated.solve(hven::detail::problem_ref(*truncated_program), hs071_start());
    ASSERT_EQ(truncated_result.status, hven::SolveStatus::kIterationLimit);
    const std::vector<std::string> end_t = lines_of_event(os_t.str(), "solve.end");
    ASSERT_EQ(end_t.size(), 1u);
    EXPECT_EQ(field(end_t.front(), "status"), "\"max_iter\"");
    EXPECT_EQ(field(end_t.front(), "iterations"), "3");
}

TEST(IpmTrace, ARefusedCallWritesNoLineAtAll) {
    // The `begin` emit sits AFTER every argument refusal, so a call that never
    // ran leaves no opening line dangling in the artifact.
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    Eigen::VectorXd wrong(3);
    wrong << 1.0, 1.0, 1.0;
    EXPECT_THROW((void)solver.solve(hven::detail::problem_ref(*program), wrong),
                 std::invalid_argument);
    EXPECT_EQ(os.str(), "");
    EXPECT_EQ(sink.lines_written(), 0);
    EXPECT_EQ(sink.depth(), 0);
}

// ===========================================================================
// (iv) THE NULL SINK CHANGES NOTHING
// ===========================================================================

TEST(IpmTrace, AttachingASinkMovesNoResultField) {
    const auto bare_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver bare;
    hven::IpmResult bare_result;
    {
        auto o = bare.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        bare.set_options(std::move(o));
    }
    bare_result = bare.solve(hven::detail::problem_ref(*bare_program), hs071_start());
    const hven::SolveStatus bare_flag = bare_result.status;
    const hven::IpmResult &b = bare_result;
    const int bare_iters = b.iterations;
    const double bare_obj = b.f;
    const double bare_kkt = b.convergence.stationarity;
    const double bare_barr = b.convergence.complementarity;
    const double bare_econ = b.convergence.equality;
    const double bare_icon = b.convergence.inequality;
    const Eigen::VectorXd bare_x = bare_result.x;

    const auto traced_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver traced;
    hven::IpmResult traced_result;
    {
        auto o = traced.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        traced.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    traced.attach_trace(&sink);
    traced_result = traced.solve(hven::detail::problem_ref(*traced_program), hs071_start());
    const hven::SolveStatus traced_flag = traced_result.status;
    const hven::IpmResult &t = traced_result;

    EXPECT_EQ(traced_flag, bare_flag);
    EXPECT_EQ(t.iterations, bare_iters);
    EXPECT_EQ(t.f, bare_obj);
    EXPECT_EQ(t.convergence.stationarity, bare_kkt);
    EXPECT_EQ(t.convergence.complementarity, bare_barr);
    EXPECT_EQ(t.convergence.equality, bare_econ);
    EXPECT_EQ(t.convergence.inequality, bare_icon);
    EXPECT_EQ(traced_result.x, bare_x);
    // NON-VACUITY: the sink really did run.
    EXPECT_GT(sink.lines_written(), 2);
}

TEST(IpmTrace, DetachingMidLifetimeStopsTheStreamAndChangesNothingElse) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    const Index first = sink.lines_written();
    ASSERT_GT(first, 0);

    solver.attach_trace(nullptr);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(sink.lines_written(), first);
}

// ===========================================================================
// (v) ONE SINK, TWO ENGINES
// ===========================================================================

TEST(IpmTrace, SeqIsContiguousAcrossAnSqpSolveThenAnIpmSolveOnOneSinkAtDepthZero) {
    std::ostringstream os;
    JsonLinesTraceSink sink(os);

    SqpOptions opts;
    opts.common.max_iterations = 20;
    SqpSolver driver(opts);
    driver.attach_trace(&sink);
    TinySqpModel model;
    const SqpResult sqp_out = driver.solve(hven::detail::problem_ref(model), model.start_point());
    ASSERT_GT(sink.lines_written(), 0);
    EXPECT_EQ(sqp_out.status, SolveStatus::kOptimal);
    const Index after_sqp = sink.lines_written();

    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_GT(sink.lines_written(), after_sqp);

    const std::vector<std::string> all = split_lines(os.str());
    ASSERT_EQ(static_cast<Index>(all.size()), sink.lines_written());
    const std::vector<std::string> begins = lines_of_event(os.str(), "solve.begin");
    const std::vector<std::string> ends = lines_of_event(os.str(), "solve.end");
    ASSERT_EQ(begins.size(), 2u);
    ASSERT_EQ(ends.size(), 2u);
    // The two solves PARTITION the artifact: the SQP pair closes before the IPM
    // pair opens, and `sid` (1 then 2) says which solve every line belongs to.
    const std::size_t first_end_line = [&] {
        for (std::size_t k = 0; k < all.size(); ++k) {
            if (field(all[k], "ev") == "\"solve.end\"") {
                return k;
            }
        }
        return all.size();
    }();
    for (std::size_t k = 0; k < all.size(); ++k) {
        EXPECT_EQ(field(all[k], "seq"), std::to_string(k + 1)) << "at line " << k;
        EXPECT_EQ(field(all[k], "depth"), "0") << "at line " << k;
        EXPECT_EQ(field(all[k], "v"), "1");
        EXPECT_EQ(field(all[k], "sid"), k <= first_end_line ? "1" : "2") << "at line " << k;
        EXPECT_EQ(field(all[k], "eng"), k <= first_end_line ? "\"sqp\"" : "\"ipm\"")
            << "at line " << k;
    }
    EXPECT_EQ(field(all.front(), "ev"), "\"solve.begin\"");
    EXPECT_EQ(field(all.back(), "ev"), "\"solve.end\"");
    EXPECT_EQ(field(begins[0], "eng"), "\"sqp\"");
    EXPECT_EQ(field(begins[1], "eng"), "\"ipm\"");
    EXPECT_LT(std::stoll(field(ends[0], "seq")), std::stoll(field(begins[1], "seq")));
}

// ===========================================================================
// (vi) `message` -- the diagnostics the engine raises, and their identities
// ===========================================================================

/// The `message` lines of a stream, as `kind` tokens in order.
std::vector<std::string> message_kinds(const std::string &stream) {
    std::vector<std::string> out;
    for (const std::string &l : lines_of_event(stream, "message")) {
        out.push_back(field(l, "kind"));
    }
    return out;
}

TEST(IpmTrace, ACallbackStopWritesOneStopAtIterationMessageWithSourceCallback) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    Index seen = 0;
    solver.set_iteration_callback([&](const hven::IterationEvent &) {
        return ++seen >= 3 ? hven::CallbackAction::kStop : hven::CallbackAction::kContinue;
    });
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.stop_reason, StopReason::kCallbackStop);

    // EXACTLY ONE, and the identity is "== 1 iff stop_reason is a stop".
    const std::vector<std::string> stops = lines_of_event(os.str(), "message");
    Index stop_messages = 0;
    for (const std::string &l : stops) {
        if (field(l, "kind") != "\"stop_at_iteration\"") {
            continue;
        }
        ++stop_messages;
        EXPECT_EQ(field(l, "s"), "\"callback\"");
        EXPECT_EQ(field(l, "severity"), "\"notice\"");
        EXPECT_EQ(field(l, "eng"), "\"ipm\"");
        EXPECT_NE(field(l, "iteration"), "null");
    }
    EXPECT_EQ(stop_messages, 1);
    EXPECT_EQ(os.str().find("interrupt_at_iteration"), std::string::npos) << "the v0 kind is gone";
    EXPECT_EQ(static_cast<Index>(lines_of_event(os.str(), "iter").size()), result.iterations)
        << "identity 1 at the callback-stop door";
}

TEST(IpmTrace, ATokenStopWritesOneStopAtIterationMessageWithSourceToken) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    hven::StopSource source;
    source.request_stop();
    hven::SolveBudget budget;
    budget.stop = source.token();
    const hven::IpmResult result =
        solver.solve(hven::detail::problem_ref(*program), hs071_start(), {}, budget);
    ASSERT_EQ(result.stop_reason, StopReason::kStopRequested);

    Index stop_messages = 0;
    for (const std::string &l : lines_of_event(os.str(), "message")) {
        if (field(l, "kind") != "\"stop_at_iteration\"") {
            continue;
        }
        ++stop_messages;
        EXPECT_EQ(field(l, "s"), "\"token\"");
        EXPECT_EQ(field(l, "severity"), "\"notice\"");
    }
    EXPECT_EQ(stop_messages, 1);
    EXPECT_EQ(static_cast<Index>(lines_of_event(os.str(), "iter").size()), result.iterations)
        << "identity 1 at the token-stop door";
}

TEST(IpmTrace, TheLocallyInfeasibleDoorWritesRestorationExitedWithSourceLocallyInfeasible) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<InfeasibleProblem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.phases = {IpmPhase::kOptimize};
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 200;
        solver.set_options(std::move(o));
    }
    {
        auto o = solver.options();
        o.advanced.restoration_mode = IpmRestorationMode::kL1Nested;
        o.advanced.max_restoration_entries = 1;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    Eigen::VectorXd x0(2);
    x0 << 1.0, 1.0;
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), x0);
    ASSERT_EQ(result.status, SolveStatus::kInfeasible) << "the locally-infeasible exit";

    // ONE `message` replaces v0's exit-row marker AND its message kind: the door's
    // exit, as a warning, carrying the violation and the threshold it was judged
    // against.
    Index doors = 0;
    for (const std::string &l : lines_of_event(os.str(), "message")) {
        if (field(l, "kind") != "\"restoration_exited\"") {
            continue;
        }
        ++doors;
        EXPECT_EQ(field(l, "s"), "\"locally_infeasible\"");
        EXPECT_EQ(field(l, "severity"), "\"warning\"");
        EXPECT_NE(field(l, "a"), "null") << "the violation at exit";
        EXPECT_NE(field(l, "b"), "null") << "the threshold it was judged against";
        EXPECT_NE(field(l, "iteration"), "null");
    }
    EXPECT_EQ(doors, 1);
    EXPECT_EQ(os.str().find("\"kind\":\"restoration_locally_infeasible\""), std::string::npos)
        << "folded into restoration_exited";
    EXPECT_EQ(os.str().find("restoration_exit_row"), std::string::npos);
    // One `restoration_exited` per door, here the only restoration this solve ran.
    EXPECT_EQ(result.counters.restoration_entries, 1);
    // Identity 1 at the locally-infeasible door (the row is emitted, then the
    // door leaves).
    EXPECT_EQ(static_cast<Index>(lines_of_event(os.str(), "iter").size()), result.iterations);
}

// ===========================================================================
// M6 W5 T8.7 -- THE LEDGER ON THE INTERIOR-POINT ENGINE, and the console the
// engine now attaches for itself.
// ===========================================================================

namespace {

/// The live console pins below read the process's real `stdout`: the SOLVER
/// builds its own console and gives it `stdout`, and the print sites this task
/// left direct write there too. `hven::testing::StdoutCapture`
/// (tests/support/console_capture.h) is that redirection, in one portable
/// place -- this file used to carry its own copy of it (M6 W5 T8.7 fix1,
/// astra's I2).
using hven::testing::StdoutCapture;

/// Every line carrying a wall-clock reading, replaced by a marker.
///
/// The console prints the `solver_initialized` milliseconds and the footer's
/// `time` line; both carry a wall-clock reading; CLAUDE.md section 7 makes those informational, and
/// two runs of one solve differ there by construction. Everything else -- the
/// banner, the statistics, every row with its colours, the Beginning/Finished
/// pair and the verdict -- is compared byte for byte.
std::string strip_timing(const std::string &text) {
    std::string out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t eol = text.find('\n', pos);
        const std::size_t end = (eol == std::string::npos) ? text.size() : eol;
        const std::string line = text.substr(pos, end - pos);
        const bool timed = line.find(" ms") != std::string::npos ||
                           line.find("(informational)") != std::string::npos;
        out += timed ? "<TIMING LINE MASKED>" : line;
        if (eol == std::string::npos) {
            break;
        }
        out += '\n';
        pos = eol + 1;
    }
    return out;
}

/// Replaces every WALL-CLOCK value in a JSON-lines stream with a fixed token
/// (M6 W5 T8.7b).
///
/// WHY A MASK RATHER THAN A DROPPED LINE. Two runs of one solve differ in
/// every `_s` field by construction -- CLAUDE.md section 7 makes those
/// informational and never asserted -- so a byte comparison of two streams has
/// to do something about them. Dropping the lines that carry one would throw
/// away every other key on those lines; masking keeps them. The list is the
/// whole of the schema's wall-clock vocabulary: `solve.end`'s `wall_seconds` and the
/// `ipm` block's seven,
/// `ipm.kkt_analysis`'s one, and `ipm.phase.exit`'s five (its own four plus the
/// embedded report's `phase_seconds`).
std::string mask_wall_clock(const std::string &stream) {
    static const std::vector<std::string> kTimeKeys = {
        "total_seconds", "preprocessing_seconds", "evaluation_seconds",
        "kkt_seconds",   "print_seconds",         "solver_initialization_seconds",
        "other_seconds", "analysis_seconds",      "phase_seconds",
        "wall_seconds"};
    std::string out = stream;
    for (const std::string &k : kTimeKeys) {
        const std::string needle = "\"" + k + "\":";
        std::size_t pos = 0;
        while ((pos = out.find(needle, pos)) != std::string::npos) {
            const std::size_t vstart = pos + needle.size();
            std::size_t vend = vstart;
            while (vend < out.size() && out[vend] != ',' && out[vend] != '}') {
                ++vend;
            }
            out.replace(vstart, vend - vstart, "<t>");
            pos = vstart + 3;
        }
    }
    return out;
}

/// A silent solver on HS071 -- `print_level` 10 -- so a ledger pin does not
/// also print a table into the test log.
hven_ipm_tests::IpmCase silent_hs071() {
    hven_ipm_tests::IpmCase c{hven::detail::make_nlp_program(std::make_shared<Hs071Problem>()),
                              std::make_unique<hven::IpmSolver>()};
    auto o = c.engine->options();
    o.common.verbosity = hven::Verbosity::kSilent;
    c.engine->set_options(std::move(o));
    return c;
}

} // namespace

TEST(IpmLedger, OneRecordPerSolveCarryingThatCallsOwnCounters) {
    auto solver = silent_hs071();
    Ledger ledger;
    solver.engine->attach_ledger(&ledger, "ipm");
    // EACH RECORD AGAINST ITS OWN CALL'S RESULT (M6 W5 T8.7 fix1, astra's
    // Minor): each call's result is held in its own value, so record 0 is
    // compared against the call that wrote it. Comparing record 0 against the
    // SECOND result would pass on this fixture only because the two calls
    // agree, and would go on passing if the record were written from the wrong
    // call. (M6 W5 T8.9: the engine returns its result by value, so this is
    // simply the two return values.)
    const IpmResult first_result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start());
    ASSERT_EQ(first_result.status, SolveStatus::kOptimal);
    const IpmResult second_result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start());
    ASSERT_EQ(second_result.status, SolveStatus::kOptimal);

    ASSERT_EQ(ledger.ipm_records().size(), 2u);
    // The QP-level and SQP-level vectors are untouched: three kinds of record,
    // three vectors, no collision.
    EXPECT_TRUE(ledger.records().empty());
    EXPECT_TRUE(ledger.sqp_records().empty());

    const IpmSolveRecord &first = ledger.ipm_records()[0];
    const IpmSolveRecord &second = ledger.ipm_records()[1];
    EXPECT_EQ(first.label, "ipm_0");
    EXPECT_EQ(second.label, "ipm_1");
    EXPECT_EQ(first.status, SolveStatus::kOptimal);
    EXPECT_EQ(first.iterations, first_result.iterations);
    EXPECT_EQ(first.total_time, first_result.timing.total_seconds);
    EXPECT_EQ(first.phases_run, 1);
    EXPECT_GT(first.factorizations, 0);
    EXPECT_GT(first.analyses, 0);
    EXPECT_EQ(first.soc_steps_taken, first_result.counters.soc_steps);
    EXPECT_EQ(first.watchdog_activations, first_result.counters.watchdog_activations);
    // The second record likewise, against the SECOND call's result.
    EXPECT_EQ(second.status, second_result.status);
    EXPECT_EQ(second.iterations, second_result.iterations);
    EXPECT_EQ(second.total_time, second_result.timing.total_seconds);
    EXPECT_EQ(second.soc_steps_taken, second_result.counters.soc_steps);
    EXPECT_EQ(second.watchdog_activations, second_result.counters.watchdog_activations);
    // wall_seconds is INFORMATIONAL (CLAUDE.md section 7): populated, never a
    // magnitude.
    EXPECT_GT(first.wall_seconds, 0.0);
}

TEST(IpmLedger, FactorizationsAndAnalysesArePerCallNotLifetime) {
    // THE DEFECT THIS FIELD'S DELTA EXISTS TO AVOID: `kkt_factor_counters` is a
    // LIFETIME snapshot, so a solver reused for a second solve would charge the
    // second record for the first call's factorizations too.
    auto solver = silent_hs071();
    Ledger ledger;
    solver.engine->attach_ledger(&ledger, "reuse");
    const IpmResult first_result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start());
    ASSERT_EQ(first_result.status, SolveStatus::kOptimal);
    const Index lifetime_after_first = first_result.kkt_factor_counters.factorize_count;
    const IpmResult second_result =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start());
    ASSERT_EQ(second_result.status, SolveStatus::kOptimal);
    const Index lifetime_after_second = second_result.kkt_factor_counters.factorize_count;

    ASSERT_EQ(ledger.ipm_records().size(), 2u);
    EXPECT_GT(lifetime_after_second, lifetime_after_first)
        << "premise: the second solve pays factorizations of its own";
    EXPECT_EQ(ledger.ipm_records()[1].factorizations, lifetime_after_second - lifetime_after_first);
    EXPECT_LT(ledger.ipm_records()[1].factorizations, lifetime_after_second)
        << "the record reports THIS call's factorizations, not the lifetime total";
    // `analyses` is already per call, and the SECOND solve on the same program
    // reuses the analysis -- so it is the honest 0 there.
    EXPECT_EQ(ledger.ipm_records()[1].analyses, second_result.counters.symbolic_analyses);
}

TEST(IpmLedger, ThePerCallDeltaSurvivesAReAnalysisInsideTheCall) {
    // M6 W5 T8.7 fix1 (the lane's M3). `FactorizationsAndAnalysesArePerCallNot
    // Lifetime` pins the delta on a solver REUSED ON ONE PROGRAM, where the
    // analysis is reused too. What it does not reach is the other reuse: the
    // same solver handed a DIFFERENT program, which re-lays the analysis inside
    // the call. The delta is only honest there if the factor's lifetime counter
    // is monotone across a re-analysis, and this says so out loud rather than
    // assuming it.
    //
    // (M6 W5 T8.7b, the lane's first rider: a sentence here used to add
    // "nothing in `linear/` resets it", which the premise block below
    // CONTRADICTS -- the re-lay replaces the engine and its per-instance
    // counters restart. What is monotone is `KktFactorization`'s own
    // accumulator, which is exactly what T8.7 fix1 added and what this pins.)
    auto hs = silent_hs071();
    // The second program, laid out and ready to be BORROWED by the first
    // solver: since M6 W5 T8.4 a program is an argument of solve(), so one
    // solver may be handed two.
    const auto other_program = hven::detail::make_nlp_program(std::make_shared<TwoVarProblem>());

    Ledger ledger;
    hs.engine->attach_ledger(&ledger, "cross");
    const IpmResult first_result =
        hs.engine->solve(hven::detail::problem_ref(*hs.program), hs071_start());
    ASSERT_EQ(first_result.status, SolveStatus::kOptimal);
    const IpmResult second_result =
        hs.engine->solve(hven::detail::problem_ref(*other_program), two_var_start());

    ASSERT_EQ(ledger.ipm_records().size(), 2u) << "two calls, two records";
    const IpmSolveRecord &first = ledger.ipm_records()[0];
    const IpmSolveRecord &second = ledger.ipm_records()[1];

    // THE PREMISE, IN TWO PARTS. The second call really did re-lay the
    // analysis -- and, because re-transcribing REPLACES the linear engine
    // (`set_qp_params()` calls `KktFactorization::reconfigure()`), the engine
    // counters in the result went BACKWARDS across the two calls. That second
    // fact is the defect this pin was asked for: differencing THOSE counters
    // (which is what the record did until M6 W5 T8.7 fix1) reports a negative
    // number of factorizations.
    EXPECT_GT(second_result.counters.symbolic_analyses, 0)
        << "premise: a different program must re-lay the analysis";
    EXPECT_EQ(second.analyses, second_result.counters.symbolic_analyses);
    const Index engine_count_after_first = first_result.kkt_factor_counters.factorize_count;
    const Index engine_count_after_second = second_result.kkt_factor_counters.factorize_count;
    EXPECT_GT(engine_count_after_first, 0);
    EXPECT_LT(engine_count_after_second, engine_count_after_first)
        << "premise: the re-lay replaced the engine, so its per-instance counters restarted; "
           "if this ever stops holding, the defect below has changed shape and this pin must be "
           "re-derived rather than deleted";

    // AND THE RECORD IS THIS CALL'S OWN WORK, NON-NEGATIVE, ON BOTH SIDES OF
    // THE RE-LAY. The first call ran on the engine built with the solver, so
    // its record is that engine's whole count; the second ran on an engine born
    // INSIDE it, so every factorization that engine counts is the second call's.
    EXPECT_EQ(first.factorizations, engine_count_after_first);
    EXPECT_GT(second.factorizations, 0) << "a per-call count is never negative";
    EXPECT_EQ(second.factorizations, engine_count_after_second)
        << "the second call's record must be the work done after the re-lay, which is all the "
           "work the replacement engine has ever done";
    EXPECT_EQ(second.status, second_result.status);
    EXPECT_EQ(second.iterations, second_result.iterations);
}

TEST(IpmLedger, AMultiPhaseCallCountsOnlyThePhasesThatRan) {
    // M6 W5 T8.7 fix1 (astra's Minor). `phases_run` is the count of
    // `result.phases[i].ran`, which is NOT `phases.size()`: a sequence whose
    // first phase is stopped never runs the second. Both halves are pinned
    // here, on the same two-phase sequence.
    auto both = silent_hs071();
    Ledger ledger;
    both.engine->attach_ledger(&ledger, "seq");
    {
        auto o = both.engine->options();
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
        both.engine->set_options(std::move(o));
    }
    const IpmResult ran_both =
        both.engine->solve(hven::detail::problem_ref(*both.program), hs071_start());
    ASSERT_EQ(ran_both.status, SolveStatus::kOptimal);
    ASSERT_EQ(ran_both.phases.size(), 2u) << "premise: two phases were declared";
    EXPECT_TRUE(ran_both.phases[0].ran);
    EXPECT_TRUE(ran_both.phases[1].ran);
    ASSERT_EQ(ledger.ipm_records().size(), 1u);
    EXPECT_EQ(ledger.ipm_records()[0].phases_run, 2);

    // THE SKIPPED PHASE: the callback stops the solve inside phase 0, and the
    // sequence ends there.
    auto stopped = silent_hs071();
    Ledger stop_ledger;
    stopped.engine->attach_ledger(&stop_ledger, "stop");
    stopped.engine->set_iteration_callback(
        [](const IterationEvent &) { return CallbackAction::kStop; });
    {
        auto o = stopped.engine->options();
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
        stopped.engine->set_options(std::move(o));
    }
    const IpmResult stopped_result =
        stopped.engine->solve(hven::detail::problem_ref(*stopped.program), hs071_start());
    ASSERT_EQ(stopped_result.phases.size(), 2u);
    ASSERT_TRUE(stopped_result.phases[0].ran);
    ASSERT_FALSE(stopped_result.phases[1].ran) << "premise: the second phase was skipped";
    ASSERT_EQ(stop_ledger.ipm_records().size(), 1u);
    EXPECT_EQ(stop_ledger.ipm_records()[0].phases_run, 1)
        << "a skipped phase must not be counted as run";
    EXPECT_EQ(stop_ledger.ipm_records()[0].status, stopped_result.status);
    EXPECT_EQ(stop_ledger.ipm_records()[0].iterations, stopped_result.iterations);
}

TEST(IpmLedger, ACallbackThatThrowsAfterWorkBeganWritesNoRecord) {
    // M6 W5 T8.7 fix1 (astra's Minor). `ARefusedCallRecordsNothingAndConsumes
    // NoLabel` covers the throw that happens ABOVE the funnel, at the argument
    // check. This is the other one: a call that got as far as iterating and
    // then left by an exception raised in CALLER code. The record is written
    // after `wall.stop()` on the normal path only, so an exception carries the
    // call past it -- no record, and no label number consumed.
    auto solver = silent_hs071();
    Ledger ledger;
    solver.engine->attach_ledger(&ledger, "boom");
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(ledger.ipm_records().size(), 1u);

    Index fired = 0;
    solver.engine->set_iteration_callback([&](const IterationEvent &) -> CallbackAction {
        ++fired;
        throw std::runtime_error("from inside the callback, after work began");
    });
    EXPECT_THROW(solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()),
                 std::runtime_error);
    EXPECT_GE(fired, 1) << "premise: the solve had begun iterating";
    EXPECT_EQ(ledger.ipm_records().size(), 1u) << "a throw out of a solve records nothing";

    // ... and the number it did not consume is the next one.
    solver.engine->clear_iteration_callback();
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(ledger.ipm_records().size(), 2u);
    EXPECT_EQ(ledger.ipm_records()[1].label, "boom_1");
}

TEST(IpmLedger, AttachResetsTheCounterAndADetachStopsRecording) {
    auto solver = silent_hs071();
    Ledger first_ledger;
    solver.engine->attach_ledger(&first_ledger, "a");
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    EXPECT_EQ(first_ledger.ipm_records().size(), 1u);

    Ledger second_ledger;
    solver.engine->attach_ledger(&second_ledger, "b");
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(second_ledger.ipm_records().size(), 1u);
    EXPECT_EQ(second_ledger.ipm_records()[0].label, "b_0")
        << "attach_ledger restarts the label sequence";
    EXPECT_EQ(first_ledger.ipm_records().size(), 1u) << "the old ledger stopped receiving";

    solver.engine->attach_ledger(nullptr, "");
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    EXPECT_EQ(second_ledger.ipm_records().size(), 1u);
}

TEST(IpmLedger, ARefusedCallRecordsNothingAndConsumesNoLabel) {
    auto solver = silent_hs071();
    Ledger ledger;
    solver.engine->attach_ledger(&ledger, "throw");
    // One good solve first, which is also what TRANSCRIBES the program this
    // test then hands a bad start to.
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(ledger.ipm_records().size(), 1u);
    EXPECT_EQ(ledger.ipm_records()[0].label, "throw_0");

    // A start vector of the wrong length is refused at the public boundary,
    // ABOVE the funnel that writes the record.
    Eigen::VectorXd bad(3);
    bad << 1.0, 1.0, 1.0;
    EXPECT_THROW(solver.engine->solve(hven::detail::problem_ref(*solver.program), bad),
                 std::invalid_argument);
    EXPECT_EQ(ledger.ipm_records().size(), 1u) << "a refused call records nothing";

    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(ledger.ipm_records().size(), 2u);
    EXPECT_EQ(ledger.ipm_records()[1].label, "throw_1") << "the refusal consumed no number";
}

TEST(IpmLedger, TheSummaryTableIsEmptyWithoutRecordsAndHasARowPerRecordWithThem) {
    Ledger empty;
    EXPECT_EQ(empty.ipm_summary_table(), "");

    auto solver = silent_hs071();
    Ledger ledger;
    solver.engine->attach_ledger(&ledger, "tbl");
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);
    ASSERT_EQ(
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start()).status,
        SolveStatus::kOptimal);

    const std::string table = ledger.ipm_summary_table();
    EXPECT_NE(table.find("Label"), std::string::npos);
    EXPECT_NE(table.find("Factorizations"), std::string::npos);
    EXPECT_NE(table.find("tbl_0"), std::string::npos);
    EXPECT_NE(table.find("tbl_1"), std::string::npos);
    // Header, rule, two rows.
    EXPECT_EQ(std::count(table.begin(), table.end(), '\n'), 4);
    // NO TIMING COLUMN: both time fields are informational, and a table is
    // where an informational number gets quoted as a measurement.
    EXPECT_EQ(table.find("Time"), std::string::npos);
    EXPECT_EQ(table.find("Wall"), std::string::npos);
}

TEST(IpmTrace, SolveBeginCarriesTheEngineFactsTheConsoleHeaderNeeds) {
    // Read off a REAL solve rather than a scripted event: the four acceptable
    // tolerances, the KKT size and the internal row count.
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, SolveStatus::kOptimal);

    const std::vector<std::string> begin = lines_of_event(os.str(), "solve.begin");
    ASSERT_EQ(begin.size(), 1u);
    const std::string &b = begin.front();
    // HS071 declares no fixed variable, so the MakeConstraint treatment
    // installs no internal row -- a reading, not a missing value.
    EXPECT_EQ(field(b, "internal_fixed_rows"), "0");
    // The KKT system is real: a positive dimension and a positive fill.
    EXPECT_GT(std::stoll(field(b, "kkt_dimension")), 0);
    EXPECT_GT(std::stoll(field(b, "kkt_nonzeros")), 0);
    // The acceptable tolerances are the shipped defaults, and each is LOOSER than
    // its convergence counterpart -- the ordering `validate()` enforces.
    EXPECT_GT(std::stod(field(b, "acceptable_stationarity_tol")),
              std::stod(field(b, "optimality_tol")));
    EXPECT_GT(std::stod(field(b, "acceptable_equality_tol")),
              std::stod(field(b, "feasibility_tol")));
    EXPECT_GT(std::stod(field(b, "acceptable_inequality_tol")),
              std::stod(field(b, "feasibility_tol")));
    EXPECT_GT(std::stod(field(b, "acceptable_complementarity_tol")), 0.0);
    EXPECT_GT(std::stoll(field(b, "acceptable_iterations")), 0);
    EXPECT_EQ(field(b, "barrier_initial").empty(), false);
    EXPECT_EQ(field(b, "objective_scale"), "1");
}

// ===========================================================================
// M6 W5 T8.7b -- THE PHASE EVENTS ON A LIVE SOLVE.
//
// The engine's last direct prints are events. These pin the SHAPE of the
// stream they make -- the per-phase bracket, the analysis count, the embedded
// report, and the line arithmetic -- where the BYTES are pinned by
// tests/trace/test_console_sink.cpp and by the live-transcript leg.
// ===========================================================================

namespace {

/// One live IPM stream, with the events this task added counted by name.
struct StreamShape {
    std::string text;
    std::vector<std::string> order; ///< Every `ipm.*` event name, in order.
    Index begin = 0;
    Index end = 0;
    Index phase_begin = 0;
    Index phase_end = 0;
    Index phase_exit = 0;
    Index analysis = 0;
    Index iter = 0;
    Index message = 0;
    Index lines = 0;
};

StreamShape shape_of(const std::string &stream) {
    StreamShape sh;
    sh.text = stream;
    for (const std::string &l : split_lines(stream)) {
        ++sh.lines;
        std::string ev = field(l, "ev");
        // `field` returns the RAW token, quotes included.
        if (ev.size() >= 2) {
            ev = ev.substr(1, ev.size() - 2);
        }
        sh.order.push_back(ev);
        sh.begin += (ev == "solve.begin") ? 1 : 0;
        sh.end += (ev == "solve.end") ? 1 : 0;
        sh.phase_begin += (ev == "ipm.phase.begin") ? 1 : 0;
        sh.phase_end += (ev == "ipm.phase.end") ? 1 : 0;
        sh.phase_exit += (ev == "ipm.phase.exit") ? 1 : 0;
        sh.analysis += (ev == "ipm.kkt_analysis") ? 1 : 0;
        sh.iter += (ev == "iter") ? 1 : 0;
        sh.message += (ev == "message") ? 1 : 0;
    }
    return sh;
}

} // namespace

TEST(IpmPhaseEvents, TheLineCountIsTheDeclaredArithmeticOnThreePhaseShapes) {
    // THE ARITHMETIC, DECLARED BEFORE THE RUN and stated here in the form the
    // CODE makes true:
    //
    //     lines = 2 + 3P + A + R + M
    //
    // with P the phases that RAN (each writing `phase.begin`, `phase.exit` and
    // `phase.end`), A the KKT analyses, R the `iter` rows and M the messages.
    // (The v0 restoration-door marker is a `message` in v1, so it is in M.)
    //
    // A IS NOT P, and that is the one place this differs from the brief's §5
    // A2, which lists `kkt_analysis` among the four things "per phase ran".
    // The brief's own §2 says "+1 per KKT analysis", which is what the engine
    // does: `init_impl` runs once before the loop and once more at the END of
    // every phase body that is not the last STEP -- ahead of the next
    // iteration's conditional-skip test. So a sequence whose second phase is
    // SKIPPED still pays for its analysis:
    //
    //     A = 1 + #{phases that ran, were not the last step, and did not break}
    //
    // On the two arms where every requested phase runs, A == P and the formula
    // reduces to A2's `2 + 4P` exactly. The third arm below is the one that
    // separates them. DECLARED, not changed silently -- see
    // `.superpowers/w5-t8-7b-progress.md` §1b.
    auto run = [](int which) {
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        {
            auto o = solver.options();
            o.common.verbosity = hven::Verbosity::kSilent;
            solver.set_options(std::move(o));
        }
        std::ostringstream os;
        JsonLinesTraceSink sink(os);
        solver.attach_trace(&sink);
        if (which == 0) {
            result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
            EXPECT_EQ(result.status, SolveStatus::kOptimal);
        } else if (which == 1) {
            auto o = solver.options();
            o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
            solver.set_options(std::move(o));
            result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
        } else {
            auto o = solver.options();
            o.phases = {IpmPhase::kOptimize, IpmPhase::kSolve}; // what optimize_solve() ran
            solver.set_options(std::move(o));
            result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
            EXPECT_EQ(result.status, SolveStatus::kOptimal);
        }
        return shape_of(os.str());
    };

    // (a) COLD `optimize()`: one requested phase, one run, one analysis.
    {
        const StreamShape sh = run(0);
        EXPECT_EQ(sh.begin, 1);
        EXPECT_EQ(sh.end, 1);
        EXPECT_EQ(sh.phase_begin, 1);
        EXPECT_EQ(sh.phase_exit, 1);
        EXPECT_EQ(sh.phase_end, 1);
        EXPECT_EQ(sh.analysis, 1);
        const Index p = sh.phase_begin;
        EXPECT_EQ(sh.lines, 2 + 3 * p + sh.analysis + sh.iter + sh.message);
        // A2's own form, which holds here because A == P.
        EXPECT_EQ(sh.analysis, p);
        EXPECT_EQ(sh.lines, 2 + 4 * p + sh.iter + sh.message);
        // `phases` REQUESTED, read off the begin line rather than assumed equal
        // to the count that ran.
        EXPECT_EQ(field(lines_of_event(sh.text, "solve.begin").front(), "phases"), "1");
    }

    // (b) `{kSolve, kOptimize}`: the second phase is UNCONDITIONAL (a kOptimize
    // that follows a kSolve always runs), so both run and A == P == 2.
    {
        const StreamShape sh = run(1);
        EXPECT_EQ(field(lines_of_event(sh.text, "solve.begin").front(), "phases"), "2");
        EXPECT_EQ(sh.phase_begin, 2);
        EXPECT_EQ(sh.phase_exit, 2);
        EXPECT_EQ(sh.phase_end, 2);
        EXPECT_EQ(sh.analysis, 2);
        const Index p = sh.phase_begin;
        EXPECT_EQ(sh.lines, 2 + 3 * p + sh.analysis + sh.iter + sh.message);
        EXPECT_EQ(sh.lines, 2 + 4 * p + sh.iter + sh.message);
    }

    // (c) `{kOptimize, kSolve}`: the trailing kSolve is CONDITIONAL on the
    // optimize phase not converging. HS071 converges, so it is skipped -- and
    // the inter-phase re-initialization has ALREADY run and written its
    // analysis by then. P = 1, A = 2, and A2's `2 + 4P` is one line short.
    {
        const StreamShape sh = run(2);
        EXPECT_EQ(field(lines_of_event(sh.text, "solve.begin").front(), "phases"), "2")
            << "premise: two phases were REQUESTED";
        EXPECT_EQ(sh.phase_begin, 1) << "premise: the conditional second phase was skipped";
        EXPECT_EQ(sh.phase_exit, 1);
        EXPECT_EQ(sh.phase_end, 1);
        EXPECT_EQ(sh.analysis, 2) << "the inter-phase re-init runs before the skip test";
        const Index p = sh.phase_begin;
        EXPECT_EQ(sh.lines, 2 + 3 * p + sh.analysis + sh.iter + sh.message);
        EXPECT_NE(sh.lines, 2 + 4 * p + sh.iter + sh.message)
            << "and this is the arm on which the two forms differ";
        // `ran` is read off the exit line, not inferred from `phases`.
        EXPECT_EQ(field(lines_of_event(sh.text, "ipm.phase.exit").front(), "ran"), "true");
    }
}

TEST(IpmPhaseEvents, TheOrderIsAnalysisThenTheBracketWithTheExitInsideIt) {
    // THE ORDER THE ENGINE EMITS IN, pinned so a later change that moves one of
    // these has to say so. The analysis is OUTSIDE the bracket, ahead of it:
    // `init_impl` runs before the phase loop for the first phase and at the end
    // of the previous phase's body for every later one.
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    {
        auto o = solver.options();
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    const StreamShape sh = shape_of(os.str());

    // The skeleton, with the rows and any messages removed.
    std::vector<std::string> skeleton;
    for (const std::string &ev : sh.order) {
        if (ev != "iter" && ev != "message") {
            skeleton.push_back(ev);
        }
    }
    const std::vector<std::string> expected = {
        "solve.begin",   "ipm.kkt_analysis", "ipm.phase.begin", "ipm.phase.exit",
        "ipm.phase.end", "ipm.kkt_analysis", "ipm.phase.begin", "ipm.phase.exit",
        "ipm.phase.end", "solve.end"};
    EXPECT_EQ(skeleton, expected);

    // THE PHASE INDICES and entries (v1 has no `label` key: it is derivable from
    // `entry`). `solve_optimize` runs the feasibility phase first.
    const std::vector<std::string> begins = lines_of_event(os.str(), "ipm.phase.begin");
    const std::vector<std::string> ends = lines_of_event(os.str(), "ipm.phase.end");
    ASSERT_EQ(begins.size(), 2u);
    ASSERT_EQ(ends.size(), 2u);
    EXPECT_EQ(field(begins[0], "label"), "") << "no `label` key in v1";
    EXPECT_EQ(field(begins[0], "entry"), "\"solve\"");
    EXPECT_EQ(field(begins[0], "phase"), "0");
    EXPECT_EQ(field(begins[1], "entry"), "\"optimize\"");
    EXPECT_EQ(field(begins[1], "phase"), "1");
    // The closing line of a phase carries the same two values as its opener.
    for (std::size_t k = 0; k < 2; ++k) {
        EXPECT_EQ(field(ends[k], "label"), "");
        EXPECT_EQ(field(ends[k], "entry"), field(begins[k], "entry"));
        EXPECT_EQ(field(ends[k], "phase"), field(begins[k], "phase"));
    }
    // THE FIRST ANALYSIS COMPUTES, the inter-phase one refactorizes.
    const std::vector<std::string> analyses = lines_of_event(os.str(), "ipm.kkt_analysis");
    ASSERT_EQ(analyses.size(), 2u);
    EXPECT_EQ(field(analyses[0], "docompute"), "true");
    EXPECT_EQ(field(analyses[1], "docompute"), "false");
    EXPECT_NE(field(analyses[0], "factor_mem"), "null");
    EXPECT_EQ(field(analyses[1], "factor_mem"), "null")
        << "a refactorization's figures are the previous analysis's, so they are absent";
}

TEST(IpmPhaseEvents, TheExitEventEmbedsTheReportTheSolveReturns) {
    // ONE SHAPE BY CONSTRUCTION. The event holds `IpmResult::phases[i]` itself,
    // so this compares the LINE against the RETURNED report field for field --
    // everything except `phase_seconds`, which is wall-clock and never asserted
    // (CLAUDE.md §7).
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    {
        auto o = solver.options();
        o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize}; // what solve_optimize() ran
        solver.set_options(std::move(o));
    }
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());

    const std::vector<std::string> exits = lines_of_event(os.str(), "ipm.phase.exit");
    ASSERT_EQ(exits.size(), 2u);
    ASSERT_EQ(result.phases.size(), 2u);
    for (std::size_t k = 0; k < exits.size(); ++k) {
        const IpmPhaseReport &report = result.phases[k];
        EXPECT_EQ(field(exits[k], "phase"), std::to_string(k));
        EXPECT_EQ(field(exits[k], "entry"),
                  std::string("\"") + (report.phase == IpmPhase::kOptimize ? "optimize" : "solve") +
                      "\"");
        EXPECT_EQ(field(exits[k], "status"), std::string("\"") + to_string(report.status) + "\"");
        EXPECT_EQ(field(exits[k], "iterations"), std::to_string(report.iterations));
        EXPECT_EQ(field(exits[k], "stop_reason"),
                  std::string("\"") + to_string(report.stop_reason) + "\"");
        EXPECT_EQ(field(exits[k], "ran"), report.ran ? "true" : "false");
        // AND THE ITERATION COUNT IS THE ROW COUNT of that phase: the `ms/iter`
        // divisor the console block uses is `iters.size()`, which is what the
        // report counts.
        Index rows = 0;
        for (const std::string &l : lines_of_event(os.str(), "iter")) {
            rows += (field(l, "phase") == std::to_string(k)) ? 1 : 0;
        }
        EXPECT_EQ(rows, report.iterations);
    }
}

// Spec 2.7: `restoration_entered` lines == counters.restoration_entries, one `restoration_exited`
// per entered.
TEST(IpmTrace, EveryRestorationEntryWritesARestorationEnteredMessage) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<InfeasibleProblem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.phases = {IpmPhase::kOptimize};
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.max_iterations = 200;
        solver.set_options(std::move(o));
    }
    {
        auto o = solver.options();
        o.advanced.restoration_mode = IpmRestorationMode::kL1Nested;
        o.advanced.max_restoration_entries = 1;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    Eigen::VectorXd x0(2);
    x0 << 1.0, 1.0;
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), x0);
    Index entered = 0;
    Index exited = 0;
    for (const std::string &k : message_kinds(os.str())) {
        entered += (k == "\"restoration_entered\"") ? 1 : 0;
        exited += (k == "\"restoration_exited\"") ? 1 : 0;
    }
    EXPECT_EQ(entered, result.counters.restoration_entries);
    EXPECT_EQ(exited, entered);
}

TEST(IpmTrace, AWholeHs071StreamHasOneLinePerRecordKindAndNoUnknownSpelling) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    solver.attach_trace(&sink);
    const hven::IpmResult result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, SolveStatus::kOptimal);

    const StreamShape sh = shape_of(os.str());
    EXPECT_EQ(sh.begin, 1);
    EXPECT_EQ(sh.end, 1);
    EXPECT_EQ(sh.iter, result.iterations) << "identity 1";
    EXPECT_EQ(sh.phase_begin, 1);
    EXPECT_EQ(sh.phase_end, 1);
    EXPECT_EQ(sh.phase_exit, 1);
    EXPECT_EQ(sh.analysis, 1);
    EXPECT_EQ(sh.lines, sh.begin + sh.end + sh.iter + sh.message + sh.phase_begin + sh.phase_end +
                            sh.phase_exit + sh.analysis)
        << "no record kind outside the interior-point alphabet";
    // The quoted token: the counter name ipm.curvature_tests_unknown_pivots (written by the 0.2.1
    // default) contains the bare word, and is in the schema.
    EXPECT_EQ(os.str().find("\"unknown\""), std::string::npos);
    EXPECT_EQ(os.str().find("\"ev\":\"ipm.iter\""), std::string::npos) << "no v0 record";
    // Identity 3: the last row's factorization count never exceeds the end line's
    // work total.
    const std::vector<std::string> rows = lines_of_event(os.str(), "iter");
    const std::vector<std::string> ends = lines_of_event(os.str(), "solve.end");
    ASSERT_FALSE(rows.empty());
    ASSERT_EQ(ends.size(), 1u);
    const std::string work = ends.front().substr(ends.front().find("\"work\":"));
    EXPECT_LE(std::stoll(field(rows.back(), "factorizations")),
              std::stoll(field(work, "factorizations")));
}

// ===========================================================================
// THE DEFERRAL, PINNED FROM A FACTOR-TIME MESSAGE (M6 W5 T8.7b fix1)
//
// WHAT THE T8.7b PINS DID NOT ESTABLISH (astra's I2). The installing sink
// below used to install from `on_iter` AS WELL, and its premise asserted
// only that ROWS were seen -- so on HS071, where no factor-time warning is
// reached, the whole pin ran through the iteration fallback and proved nothing
// about a set made from inside a FACTORIZATION, which is the case the deferral
// exists for. It now installs from `on_message` ONLY, over a fixture whose
// first factorization raises `inertia_exhausted` by construction
// (`NonconvexProblem` + `max_refac = 0`), and asserts the KIND it saw.
//
// THE INITIALIZATION NOTICE CANNOT BE PINNED THE SAME WAY, and this is the
// place that says so. `solver_initialized` fires at most ONCE PER PROCESS --
// `ensure_solver_initialized()` is a `std::call_once` over a function-local
// `std::once_flag` (src/ipm/solver_init.cpp:19) with no reset -- and this
// file's tests share one process with every other interior test, in an order
// no test controls. No test here can be the process's first solve, so an
// assertion about a set made from that notice would be vacuous whenever it did
// not fire, which is always. What CAN be said, and is: the notice is emitted
// from `ensure_solver_initialized()`, called at `run_phase_sequence`'s
// :5535 -- INSIDE the solve guard armed at :5069 -- through the very
// `emit_message` every other kind goes through, so it takes the same
// `solve_in_flight_` branch of the setter that the `inertia_exhausted` pin
// below exercises. The branch does not read the kind.
// ===========================================================================

TEST(IpmDeferral, AHookInstalledFromInsideAFactorTimeMessageReachesTheNEXTSolve) {
    // M6 W5 T8.7b (the lane's Q5). The six setters DEFER while a solve is in
    // flight. Before this task a `set_kkt_hook` made from inside a SINK method
    // -- which since T8.7b fires from inside a factorization -- took the direct
    // branch and armed the hook mid-iteration; now it lands at the next solve's
    // entry, and THIS solve is bitwise the solve it would have been.
    struct HookInstallingSink final : TraceSink {
        IpmSolver *solver = nullptr;
        Index *hook_calls = nullptr;
        Index messages = 0;
        Index rows = 0;
        bool saw_inertia_exhausted = false;
        bool installed = false;
        // ONE ORIGIN ONLY: `on_message`. There is deliberately no install
        // from `on_iter` -- that fallback is what made this pin vacuous.
        void on_message(const MessageTraceEvent &e) override {
            ++messages;
            if (e.kind == MessageKind::kInertiaExhausted) {
                saw_inertia_exhausted = true;
            }
            if (installed) {
                return;
            }
            installed = true;
            solver->set_kkt_hook([this](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                        double, hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                        hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                        Eigen::SparseMatrix<double, Eigen::RowMajor> &) {
                ++*hook_calls;
                return 0;
            });
        }
        void on_iter(const IterTraceEvent &) override { ++rows; }
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    };

    auto solver = nonconvex_solver();
    Index hook_calls = 0;
    HookInstallingSink sink;
    sink.solver = solver.engine.get();
    sink.hook_calls = &hook_calls;
    solver.engine->attach_trace(&sink);
    (void)solver.engine->solve(hven::detail::problem_ref(*solver.program), nonconvex_start());
    // THE PREMISE, NON-VACUOUS: a FACTOR-TIME message really was raised, and it
    // is the kind the fixture is built to raise.
    ASSERT_GT(sink.messages, 0) << "premise: the sink saw a message to install from";
    ASSERT_TRUE(sink.saw_inertia_exhausted)
        << "premise: the message the sink installed from is the factor-time one";
    ASSERT_TRUE(sink.installed);
    EXPECT_EQ(hook_calls, 0)
        << "a hook installed from inside a sink method must not arm the solve that is running";

    // ... and the NEXT solve runs it, from its first iteration on.
    const IpmResult second =
        solver.engine->solve(hven::detail::problem_ref(*solver.program), nonconvex_start());
    EXPECT_GT(hook_calls, 0) << "the deferral must be applied at the next solve's entry";
    // AND THE VERIFICATION IS ARMED FOR IT: the hand-out site sets the flag
    // beside the hand-out itself, so a hook that arrives this way still forces
    // every factorization from its first hand-out on to re-derive the pattern.
    EXPECT_GT(second.kkt_factor_counters.pattern_verify_count, 0);
}

TEST(IpmDeferral, TheSolveIsBitwiseUnchangedByASinkThatSetsAHookMidSolve) {
    // THE OTHER HALF, and the one that matters for the trajectory: the stream
    // a JSON sink records is IDENTICAL whether or not a second sink beside it
    // installs a hook mid-solve -- wall-clock masked, as everywhere else.
    //
    // FROM A FACTOR-TIME MESSAGE (M6 W5 T8.7b fix1, astra's I2). This pin used
    // to install from `on_iter` on HS071, which is BETWEEN factorizations;
    // the case the deferral exists for is a set made from INSIDE one, so it
    // installs from `on_message` over the `inertia_exhausted` fixture now.
    //
    // THROUGH A FAN-OUT, because `JsonLinesTraceSink` is `final`: the recording
    // half is the shipped writer, unmodified, and the installing half is a
    // separate sink watching the same stream.
    struct Installer final : TraceSink {
        IpmSolver *solver = nullptr;
        bool arm = false;
        bool done = false;
        void on_message(const MessageTraceEvent &e) override {
            if (e.kind != MessageKind::kInertiaExhausted || !arm || done) {
                return;
            }
            done = true;
            solver->set_kkt_hook([](int, double, hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                    double, hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                    hven::detail::ConstEigenRef<Eigen::VectorXd>,
                                    Eigen::SparseMatrix<double, Eigen::RowMajor> &) { return 0; });
        }
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    };
    // ONE THROWAWAY SOLVE FIRST, for the reason `TheConsoleDoesNotDisplaceAUser
    // Sink` states: the process-global initialization runs on the first solve
    // of the process and writes an `ipm.message`/`solver_initialized` line when
    // it does, which would put one extra line -- and a one-off `seq` shift --
    // into whichever arm ran first.
    {
        {
            auto c = silent_hs071();
            (void)c.engine->solve(hven::detail::problem_ref(*c.program), hs071_start());
        }
    }
    auto run = [](bool install) {
        auto solver = nonconvex_solver();
        std::ostringstream os;
        JsonLinesTraceSink json(os);
        Installer inst;
        inst.solver = solver.engine.get();
        inst.arm = install;
        FanOutTraceSink fan(&json, &inst);
        solver.engine->attach_trace(&fan);
        (void)solver.engine->solve(hven::detail::problem_ref(*solver.program), nonconvex_start());
        EXPECT_EQ(inst.done, install) << "premise: the installing arm really did install";
        return os.str();
    };
    const std::string quiet = run(false);
    const std::string armed = run(true);
    ASSERT_FALSE(quiet.empty());
    EXPECT_EQ(mask_wall_clock(quiet), mask_wall_clock(armed))
        << "a sink that installed a hook mid-solve changed the solve it was watching";
}

namespace {

/// @brief Every non-timing thing a solve ANSWERS, for the retry pin below.
///
/// The stream carries no vector (schema section 2's rule), so the vectors are
/// compared here off `IpmResult` and the per-row/per-phase fields are compared
/// through the masked JSON stream beside it. Together they are the T8.6 reuse
/// enumeration: status, iterations, the objective, the four engine residuals,
/// the primal point, all three multiplier blocks, and both constraint vectors.
struct IpmAnswer {
    SolveStatus status = SolveStatus::kIterationLimit;
    int iterations = -1;
    double f = 0.0;
    double kkt_inf = 0.0, barr_inf = 0.0, econ_inf = 0.0, icon_inf = 0.0;
    Eigen::VectorXd x, lambda_e, lambda_i, z, ce, ci;
};

IpmAnswer answer_of(const IpmResult &r) {
    IpmAnswer a;
    a.status = r.status;
    a.iterations = r.iterations;
    a.f = r.f;
    a.kkt_inf = r.convergence.stationarity;
    a.barr_inf = r.convergence.complementarity;
    a.econ_inf = r.convergence.equality;
    a.icon_inf = r.convergence.inequality;
    a.x = r.x;
    a.lambda_e = hven::detail::engine_rows(r).lambda_e;
    a.lambda_i = hven::detail::engine_rows(r).lambda_i;
    a.z = r.z;
    a.ce = hven::detail::engine_rows(r).ce;
    a.ci = hven::detail::engine_rows(r).ci;
    return a;
}

void expect_bits(double lhs, double rhs, const char *what) {
    EXPECT_EQ(std::bit_cast<std::uint64_t>(lhs), std::bit_cast<std::uint64_t>(rhs)) << what;
}

void expect_bits(const Eigen::VectorXd &lhs, const Eigen::VectorXd &rhs, const char *what) {
    ASSERT_EQ(lhs.size(), rhs.size()) << what;
    for (Eigen::Index i = 0; i < lhs.size(); ++i) {
        EXPECT_EQ(std::bit_cast<std::uint64_t>(lhs[i]), std::bit_cast<std::uint64_t>(rhs[i]))
            << what << " [" << i << "]";
    }
}

void expect_same_ipm_answer(const IpmAnswer &lhs, const IpmAnswer &rhs) {
    EXPECT_EQ(lhs.status, rhs.status);
    EXPECT_EQ(lhs.iterations, rhs.iterations);
    expect_bits(lhs.f, rhs.f, "f");
    expect_bits(lhs.kkt_inf, rhs.kkt_inf, "kkt_inf");
    expect_bits(lhs.barr_inf, rhs.barr_inf, "barr_inf");
    expect_bits(lhs.econ_inf, rhs.econ_inf, "econ_inf");
    expect_bits(lhs.icon_inf, rhs.icon_inf, "icon_inf");
    expect_bits(lhs.x, rhs.x, "x");
    expect_bits(lhs.lambda_e, rhs.lambda_e, "lambda_e");
    expect_bits(lhs.lambda_i, rhs.lambda_i, "lambda_i");
    expect_bits(lhs.z, rhs.z, "z");
    expect_bits(lhs.ce, rhs.ce, "ce");
    expect_bits(lhs.ci, rhs.ci, "ci");
}

/// @brief Replaces the three keys on `ipm.kkt_analysis` that REPORT the reuse.
///
/// `docompute`, `factor_mem` and `factor_flops` are the reuse itself: a solve
/// that refactorizes on an existing analysis writes `false` and two `null`s
/// where a solve that computed one writes `true` and the factor's figures. They
/// are the ONE declared difference between the retry and the fresh arm below,
/// and the test asserts their values EXPLICITLY on each side rather than
/// letting this mask hide anything: what the mask buys is that every other key
/// on that line -- `kkt_dim`, `nnz` -- stays inside the byte comparison.
std::string mask_analysis_reuse(const std::string &stream) {
    // `symbolic_analyses` is the same fact in the end line's counters object: the
    // retry paid none, the fresh arm paid one.
    static const std::vector<std::string> kReuseKeys = {"docompute", "factor_mem", "factor_flops",
                                                        "symbolic_analyses"};
    std::string out = stream;
    for (const std::string &k : kReuseKeys) {
        const std::string needle = "\"" + k + "\":";
        std::size_t pos = 0;
        while ((pos = out.find(needle, pos)) != std::string::npos) {
            const std::size_t vstart = pos + needle.size();
            std::size_t vend = vstart;
            while (vend < out.size() && out[vend] != ',' && out[vend] != '}') {
                ++vend;
            }
            out.replace(vstart, vend - vstart, "<reuse>");
            pos = vstart + 7;
        }
    }
    return out;
}

/// A sink that THROWS once, from the first factor-time message it is handed.
struct ThrowingMessageSink final : TraceSink {
    bool threw = false;
    Index messages = 0;
    void on_message(const MessageTraceEvent &e) override {
        ++messages;
        if (threw || e.kind != MessageKind::kInertiaExhausted) {
            return;
        }
        threw = true;
        throw std::runtime_error("a sink that throws from inside a factorization");
    }
    void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const QpModeTraceEvent &) override {}
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
};

} // namespace

TEST(IpmMessageSink, ARetryAfterAThrowingFactorTimeSinkIsBitwiseAFreshSolve) {
    // THE RECOVERY CONTRACT, AS THE CODE HAS IT (M6 W5 T8.7b fix1, astra's I1
    // with the lane's section 2.1 ruling).
    //
    // WHAT THE DOCUMENTATION USED TO SAY: that after a message sink throws, the
    // next solve "re-analyzes rather than reusing" the factorization. It does
    // not. The solve's scope guards clear `solve_in_flight_` and the borrowed
    // model and NOTHING invalidates `qp_analyzed_` or the structure stamps, so
    // an unchanged-model retry takes `claim_kkt_analysis()`'s REUSE branch --
    // asserted below as `kkt_analyses_this_call == 0`.
    //
    // AND THE REUSE IS SOUND, which is the other half and the reason the fix is
    // the sentence and not the guard: the symbolic analysis depends only on the
    // PATTERN, no ladder step changes the pattern (the perturbations add to
    // diagonal VALUES in place), and `init_impl` reassembles every value --
    // primal diagonals, slacks, a full INIT evaluation into the KKT buffer --
    // before it factorizes. So the retry is the computation a FRESH solver
    // performs, bit for bit, and that is what is pinned: the whole masked JSON
    // stream and every vector the result carries.
    //
    // A THROWAWAY SOLVE FIRST, for the reason the console pins state: the
    // once-per-process initialization notice would otherwise land in whichever
    // arm ran first and shift its `seq`.
    {
        auto warm = nonconvex_solver();
        (void)warm.engine->solve(hven::detail::problem_ref(*warm.program), nonconvex_start());
    }

    // ARM ONE: the solve that dies inside a factorization, then the retry.
    auto reused = nonconvex_solver();
    ThrowingMessageSink thrower;
    reused.engine->attach_trace(&thrower);
    EXPECT_THROW(
        (void)reused.engine->solve(hven::detail::problem_ref(*reused.program), nonconvex_start()),
        std::runtime_error);
    ASSERT_TRUE(thrower.threw) << "premise: the sink threw from a FACTOR-TIME message";
    reused.engine->attach_trace(nullptr);

    std::ostringstream retry_os;
    JsonLinesTraceSink retry_sink(retry_os);
    reused.engine->attach_trace(&retry_sink);
    const IpmResult retry_result =
        reused.engine->solve(hven::detail::problem_ref(*reused.program), nonconvex_start());
    const IpmAnswer retry = answer_of(retry_result);
    EXPECT_EQ(retry_result.counters.symbolic_analyses, 0)
        << "the retry must take the REUSE branch -- that is the fact the contract now states";

    // ARM TWO: a solver that never saw the throw, on the same model.
    auto fresh = nonconvex_solver();
    std::ostringstream fresh_os;
    JsonLinesTraceSink fresh_sink(fresh_os);
    fresh.engine->attach_trace(&fresh_sink);
    const IpmResult fresh_result =
        fresh.engine->solve(hven::detail::problem_ref(*fresh.program), nonconvex_start());
    const IpmAnswer cold = answer_of(fresh_result);
    EXPECT_GT(fresh_result.counters.symbolic_analyses, 0)
        << "premise: the fresh arm really did pay the analysis the retry skipped";

    // THE PIN. The stream carries every row, every phase event and the phase
    // exit's residuals and diagnostics; the answer carries the vectors the
    // stream does not.
    ASSERT_FALSE(retry_os.str().empty());
    EXPECT_EQ(mask_analysis_reuse(mask_wall_clock(retry_os.str())),
              mask_analysis_reuse(mask_wall_clock(fresh_os.str())))
        << "the retry after a throwing factor-time sink is not the solve a fresh solver runs";
    expect_same_ipm_answer(retry, cold);

    // THE ONE DIFFERENCE, ASSERTED RATHER THAN MASKED AWAY. The two streams
    // differ on exactly one line and exactly three keys, and those three keys
    // ARE the reuse: the retry refactorized on the analysis the thrown solve
    // had laid, the fresh arm computed its own. Every other byte of both
    // streams -- the row, the residuals, the phase exit, the verdict -- is
    // identical, which is the whole claim.
    const std::vector<std::string> retry_analysis =
        lines_of_event(retry_os.str(), "ipm.kkt_analysis");
    const std::vector<std::string> fresh_analysis =
        lines_of_event(fresh_os.str(), "ipm.kkt_analysis");
    ASSERT_EQ(retry_analysis.size(), 1u);
    ASSERT_EQ(fresh_analysis.size(), 1u);
    EXPECT_EQ(field(retry_analysis[0], "docompute"), "false");
    EXPECT_EQ(field(retry_analysis[0], "factor_mem"), "null");
    EXPECT_EQ(field(retry_analysis[0], "factor_flops"), "null");
    EXPECT_EQ(field(fresh_analysis[0], "docompute"), "true");
    EXPECT_NE(field(fresh_analysis[0], "factor_mem"), "null");

    // NON-VACUOUS: the stream really does carry the factor-time messages, so
    // the arm being compared is the one that reaches the interrupted ladder.
    EXPECT_GT(lines_of_event(retry_os.str(), "message").size(), 0u);
}

TEST(IpmDeferral, TheLastWriteWinsWhenASinkAndACallbackBothSetInOneSolve) {
    // ONE SLOT PER SETTER (M6 W5 T8.7b fix1, the lane's M3). A sink-origin park
    // and an invocation-origin call in the SAME solve share one
    // `std::optional`: the second overwrites the first, value AND origin flag,
    // so the sink's value is LOST and the callback's lands post-invocation.
    // Last write wins is a defensible rule -- the most recent request from the
    // caller is the one that takes effect, whoever made it -- but it was
    // undocumented. It is on the setters now, and pinned here.
    //
    // THE SINK ORIGIN IS `on_iter`, ON HS071, and that is deliberate. Any
    // sink method takes the same branch: the setter reads
    // `callback_in_flight_ || kkt_hook_in_flight_` and nothing about WHICH
    // method the sink is in, so a factor-time `on_message` parks
    // identically (`AHookInstalledFromInsideAFactorTimeMessageReachesTheNEXT
    // Solve` is that case). What HS071 buys is a solve with enough iterations
    // for the sink to park FIRST and a callback invocation to overwrite it
    // AFTERWARDS, which is the order the rule is about; the `inertia_exhausted`
    // fixture exits after a single iteration and cannot express it.
    struct InstallingSink final : TraceSink {
        IpmSolver *solver = nullptr;
        Index *sink_installed_calls = nullptr;
        bool installed = false;
        void on_iter(const IterTraceEvent &) override {
            if (installed) {
                return;
            }
            installed = true;
            Index *counter = sink_installed_calls;
            solver->set_iteration_callback([counter](const IterationEvent &) {
                ++*counter;
                return CallbackAction::kContinue;
            });
        }
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    };

    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    Index sink_calls = 0;
    Index first_calls = 0;
    Index second_calls = 0;
    InstallingSink sink;
    sink.solver = &solver;
    sink.sink_installed_calls = &sink_calls;
    solver.attach_trace(&sink);
    solver.set_iteration_callback([&](const IterationEvent &) {
        ++first_calls;
        // On its THIRD invocation -- by which point the sink has certainly
        // parked from a row -- this callback parks OVER the sink's value.
        if (first_calls == 3) {
            solver.set_iteration_callback([&](const IterationEvent &) {
                ++second_calls;
                return CallbackAction::kContinue;
            });
        }
        return CallbackAction::kContinue;
    });
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, SolveStatus::kOptimal);

    ASSERT_TRUE(sink.installed) << "premise: the sink really did park a callback";
    ASSERT_GE(first_calls, 3) << "premise: the callback reached its third invocation";
    EXPECT_GT(second_calls, 0)
        << "the invocation-origin park must land when that invocation returns, in THIS solve";
    EXPECT_EQ(sink_calls, 0) << "the sink's parked value was overwritten: last write wins";

    // AND IT IS GONE, not queued: the next solve's entry does not resurrect it.
    const Index second_calls_after_first_solve = second_calls;
    result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
    ASSERT_EQ(result.status, SolveStatus::kOptimal);
    EXPECT_EQ(sink_calls, 0) << "an overwritten park must not be applied at a later entry";
    EXPECT_GT(second_calls, second_calls_after_first_solve)
        << "the callback the second write installed is the one that survived";
}

TEST(IpmConsole, TheIterationsRungWritesTheTableAndTheSilentRungWritesNothing) {
    // The console the SOLVER attaches for itself, on a live solve. What is
    // pinned here is the SHAPE -- the header, the column header, the
    // rows, the footer -- and that a silent level writes not one byte. The BYTES
    // are pinned in tests/trace/test_console_sink.cpp.
    std::string printed;
    Index iterations = 0;
    {
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kIterations;
        solver.set_options(std::move(o));
        StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
        printed = capture.text();
        iterations = result.iterations;
    }
    EXPECT_NE(printed.find("-- interior-point engine\n"), std::string::npos);
    EXPECT_NE(printed.find("\nproblem    variables 4 (boxed 4) "), std::string::npos);
    EXPECT_NE(printed.find("\nengine     KKT dim "), std::string::npos);
    EXPECT_NE(printed.find("\ntolerances optimality "), std::string::npos);
    EXPECT_EQ(printed.find("legend"), std::string::npos) << "the legend is gone (TR-S1)";
    EXPECT_NE(printed.find("\n iter t      objective"), std::string::npos);
    EXPECT_NE(printed.find("\nexit        Optimal"), std::string::npos);
    EXPECT_NE(printed.find("\niterations  "), std::string::npos);
    // ONE ROW PER ITERATION: the lines that start `{iter:>5} B `.
    Index rows = 0;
    for (const std::string &l : split_lines(printed)) {
        rows += (l.size() > 8 && l[5] == ' ' && l[6] == 'B' && l[7] == ' ') ? 1 : 0;
    }
    EXPECT_EQ(rows, iterations);
    // The wide layout is gone with its option, and so are the old banners.
    EXPECT_EQ(printed.find("Max EMult"), std::string::npos);
    EXPECT_EQ(printed.find("hven Interior-Point Solver"), std::string::npos);

    std::string silent;
    {
        auto solver = silent_hs071();
        StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        solver.engine->solve(hven::detail::problem_ref(*solver.program), hs071_start());
        silent = capture.text();
    }
    EXPECT_EQ(silent, "");
}

TEST(IpmConsole, TheConsoleDoesNotDisplaceAUserSink) {
    // The fan-out's invariant on the interior-point side: the caller's stream
    // is byte-identical with printing on and off.
    //
    // ONE THROWAWAY SOLVE FIRST (M6 W5 T8.7b), for the reason
    // `AttachTraceDuringASolveIsRefusedAndTheConsoleRunsOnUnbroken` states and
    // this test now shares: the process-global initialization runs on the
    // FIRST solve of the process and, since T8.7b, writes an
    // `ipm.message`/`solver_initialized` line when it does. Whichever arm below
    // ran first would carry a line the other does not, whatever either arm did
    // with its sink. Warming it makes the two arms' line structure identical by
    // construction rather than by luck.
    {
        {
            auto c = silent_hs071();
            (void)c.engine->solve(hven::detail::problem_ref(*c.program), hs071_start());
        }
    }
    auto run = [](hven::Verbosity print_level) {
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        auto o = solver.options();
        o.common.verbosity = print_level;
        solver.set_options(std::move(o));
        std::ostringstream os;
        JsonLinesTraceSink sink(os);
        solver.attach_trace(&sink);
        StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        solver.solve(hven::detail::problem_ref(*program), hs071_start());
        return std::pair<std::string, std::string>{os.str(), capture.text()};
    };
    const auto silent = run(hven::Verbosity::kSilent);
    const auto printing = run(hven::Verbosity::kIterations);
    EXPECT_FALSE(silent.first.empty());

    // EVERY WALL-CLOCK VALUE IS MASKED AND EVERYTHING ELSE IS COMPARED BYTE FOR
    // BYTE. CLAUDE.md section 7 makes those fields informational and never
    // asserted, and two runs of one solve differ in them by construction --
    // console or no console.
    //
    // A MASK RATHER THAN A DROPPED LINE (M6 W5 T8.7b). Until this task only
    // `ipm.solve.end` carried a `_s` field and the test simply removed that one
    // line; `ipm.kkt_analysis` and `ipm.phase.exit` now carry them too, and
    // dropping those lines would throw away the analysis's size and fill and
    // the whole of the phase's exit -- the most informative new lines in the
    // stream. Masked, every other key on them is still pinned.
    EXPECT_EQ(mask_wall_clock(silent.first), mask_wall_clock(printing.first))
        << "the console perturbed the caller's stream";
    // NON-VACUOUS: the mask really did leave the new lines in place, with their
    // non-timing keys intact.
    EXPECT_EQ(lines_of_event(silent.first, "ipm.phase.begin").size(), 1u);
    EXPECT_EQ(lines_of_event(silent.first, "ipm.phase.exit").size(), 1u);
    EXPECT_EQ(lines_of_event(silent.first, "ipm.phase.end").size(), 1u);
    EXPECT_EQ(lines_of_event(silent.first, "ipm.kkt_analysis").size(), 1u);
    EXPECT_NE(mask_wall_clock(silent.first).find("\"kkt_factor_status\":\"success\""),
              std::string::npos);
    const std::vector<std::string> silent_end = lines_of_event(silent.first, "solve.end");
    const std::vector<std::string> printing_end = lines_of_event(printing.first, "solve.end");
    ASSERT_EQ(silent_end.size(), 1u);
    ASSERT_EQ(printing_end.size(), 1u);
    EXPECT_EQ(field(silent_end[0], "status"), field(printing_end[0], "status"));
    EXPECT_EQ(field(silent_end[0], "iters"), field(printing_end[0], "iters"));

    EXPECT_EQ(silent.second, "");
    EXPECT_FALSE(printing.second.empty());
}

TEST(IpmConsole, AttachTraceDuringASolveIsRefusedAndTheConsoleRunsOnUnbroken) {
    // THE IN-FLIGHT RULE (M6 W5 T8.7 fix1, the lane's M1 / astra's I1), the
    // twin of `SqpConsole.AttachTraceDuringASolveIsRefused` on this engine.
    //
    // WHAT THE DEFECT WAS. `attach_trace` wrote `trace_` unconditionally, and
    // `trace_` is the COMPOSITION -- the fan-out over the caller's sink and the
    // console. A call made from inside an iteration callback therefore replaced
    // the composition for the remainder of the solve: the console went silent
    // in the middle of its table and every later event went to the new sink
    // alone. Refusing is what the declaration already promised ("composed at
    // solve entry ... fixed for the solve").
    //
    // CONTINUITY IS THE POINT, so it is what this pins: the callback catches
    // the refusal and lets the solve run on, and the console's output is
    // BYTE-IDENTICAL to the same solve with no such callback at all.
    // ONE THROWAWAY SOLVE FIRST, and this is why: " Solver Initialization : X
    // ms" is printed by `ensure_solver_initialized()` only when the
    // PROCESS-GLOBAL initialization actually ran and took longer than half a
    // millisecond -- so whichever arm below runs first would print a line the
    // other does not, whatever either arm does with its sink. Warming it makes
    // the two arms' line structure identical by construction rather than by
    // luck.
    {
        {
            auto c = silent_hs071();
            (void)c.engine->solve(hven::detail::problem_ref(*c.program), hs071_start());
        }
    }

    auto printing_solve = [](bool attack) {
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        hven::IpmResult result;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kIterations;
        solver.set_options(std::move(o));
        std::ostringstream os;
        JsonLinesTraceSink usurper(os);
        Index refusals = 0;
        if (attack) {
            solver.set_iteration_callback([&](const IterationEvent &) {
                try {
                    solver.attach_trace(&usurper);
                } catch (const std::logic_error &) {
                    ++refusals;
                }
                return CallbackAction::kContinue;
            });
        }
        std::string printed;
        {
            hven::testing::StdoutCapture capture;
            EXPECT_TRUE(capture.active());
            result = solver.solve(hven::detail::problem_ref(*program), hs071_start());
            EXPECT_EQ(result.status, SolveStatus::kOptimal);
            printed = capture.text();
        }
        // The usurper never received a line: it was never attached.
        EXPECT_EQ(os.str(), "");
        return std::pair<std::string, Index>{printed, refusals};
    };
    const auto quiet = printing_solve(false);
    const auto attacked = printing_solve(true);
    EXPECT_GT(attacked.second, 0) << "premise: the callback really did try, every iteration";
    EXPECT_EQ(quiet.second, 0);
    ASSERT_FALSE(quiet.first.empty());
    EXPECT_EQ(strip_timing(quiet.first), strip_timing(attacked.first))
        << "a refused mid-solve attach must leave the console's table untouched";

    // ... and it is legal again the moment the solve has returned.
    const auto after_program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver after;
    hven::IpmResult after_result;
    std::ostringstream os;
    JsonLinesTraceSink sink(os);
    EXPECT_NO_THROW(after.attach_trace(&sink));
}

TEST(IpmConsole, ASinkThatDetachesItselfInsideOnIpmIterThrowsRatherThanCrashing) {
    // THE NULL DEREFERENCE THIS CLOSES (astra's I1). The restoration door emits
    // TWICE in a row -- the row's `iter` and then the door's own marker --
    // and the second emit re-read the member. A sink that called
    // `attach_trace(nullptr)` from inside `on_iter` therefore made the very
    // next statement dereference a null pointer. Two things now stop that: the
    // in-flight refusal below, which makes the detach itself illegal, and the
    // local the emit sites read the member into once per PAIR.
    //
    // HS071 is enough to reach an `iter` -- the FIRST one -- and what is
    // pinned is that the process leaves through an exception rather than a
    // signal.
    struct SelfDetachingSink final : TraceSink {
        IpmSolver *solver = nullptr;
        Index rows = 0;
        void on_iter(const IterTraceEvent &) override {
            ++rows;
            solver->attach_trace(nullptr); // refused: a solve is in flight
        }
        // The six QP-tier virtuals are pure on `TraceSink`; this sink is on the
        // interior-point side and never sees one.
        void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
        void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
        void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
        void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
        void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
        void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
        void on_qp_mode(const QpModeTraceEvent &) override {}
        void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}
    };
    const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    hven::IpmSolver solver;
    hven::IpmResult result;
    {
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        solver.set_options(std::move(o));
    }
    SelfDetachingSink sink;
    sink.solver = &solver;
    solver.attach_trace(&sink);
    EXPECT_THROW(solver.solve(hven::detail::problem_ref(*program), hs071_start()),
                 std::logic_error);
    EXPECT_GE(sink.rows, 1) << "premise: the sink saw a row before it tried to detach";
}

TEST(IpmConsole, TheDetailRungAddsTheKktAnalysisAndThePhaseExitLines) {
    // `kDetail` is the rung above the iteration table: the one-line KKT-analysis
    // and phase-exit blocks join it, and the rung below does not print them.
    const auto run = [](hven::Verbosity rung) {
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = rung;
        solver.set_options(std::move(o));
        StdoutCapture capture;
        EXPECT_TRUE(capture.active());
        solver.solve(hven::detail::problem_ref(*program), hs071_start());
        return capture.text();
    };
    const std::string detail = run(hven::Verbosity::kDetail);
    const std::string iterations = run(hven::Verbosity::kIterations);
    EXPECT_NE(detail.find("\n      . KKT analysis: dim "), std::string::npos);
    EXPECT_NE(detail.find("\n      . phase 0 exit: stop "), std::string::npos);
    EXPECT_EQ(iterations.find(". KKT analysis"), std::string::npos);
    EXPECT_EQ(iterations.find(". phase 0 exit"), std::string::npos);
}

namespace {

/// A sink that THROWS once, from the Nth `iter` row it is handed — the
/// multi-iteration twin of `ThrowingMessageSink`, which can only throw from a
/// factor-time message and therefore only on the iteration that produces one.
struct ThrowingRowSink final : TraceSink {
    explicit ThrowingRowSink(Index throw_on_row) : throw_on_row_(throw_on_row) {}

    bool threw = false;
    Index rows = 0;

    void on_iter(const IterTraceEvent &) override {
        ++rows;
        if (threw || rows != throw_on_row_) {
            return;
        }
        threw = true;
        throw std::runtime_error("a sink that throws from an iteration row");
    }
    void on_ipqp_iter(const IpqpIterTraceEvent &) override {}
    void on_ipqp_reg(const IpqpRegTraceEvent &) override {}
    void on_ipqp_restart(const IpqpRestartTraceEvent &) override {}
    void on_ipqp_route(const IpqpRouteTraceEvent &) override {}
    void on_ipqp_certify(const IpqpCertifyTraceEvent &) override {}
    void on_ipqp_escape(const IpqpEscapeTraceEvent &) override {}
    void on_qp_mode(const QpModeTraceEvent &) override {}
    void on_fallback_verdict(const SqpFallbackVerdictTraceEvent &) override {}

  private:
    Index throw_on_row_;
};

/// One HS071 engine and the program it solves, configured identically on both
/// arms of the pin below.
struct RetryCase {
    std::shared_ptr<hven::detail::NonLinearProgram> program =
        hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
    std::unique_ptr<hven::IpmSolver> engine = std::make_unique<hven::IpmSolver>();

    RetryCase() {
        auto o = engine->options();
        o.common.verbosity = hven::Verbosity::kSilent;
        o.common.threads = 1;
        engine->set_options(std::move(o));
    }
};

} // namespace

// THE MULTI-ITERATION RETRY PIN (M6 W6 T2; registered at the W5 T8.7b fix1 lane
// re-check, docs/notes/2026-08-m6-ledger.md:4263).
//
// `ARetryAfterAThrowingFactorTimeSinkIsBitwiseAFreshSolve` above pins the same
// contract on a ONE-ITERATION fixture: `NonconvexProblem` with an empty ladder
// reaches `inertia_exhausted` on iteration 0, which is the only reason that pin
// can throw from a factor-time message at all. The lane's non-gating note was
// that a one-iteration fixture leaves the interesting half untested — a solve
// that has already ACCEPTED steps, moved its iterate, advanced mu and filled a
// history when the throw lands. This is that fixture: HS071, a throw from the
// third `iter` row, and the same pin.
//
// The contract is unchanged and so is its reasoning: nothing invalidates
// `qp_analyzed_` or the structure stamps, so an unchanged-model retry takes
// `claim_kkt_analysis()`'s REUSE branch, and the reuse is sound because the
// symbolic analysis depends on the PATTERN alone while `init_impl` reassembles
// every value before it factorizes. A retry therefore computes what a FRESH
// solver computes, bit for bit, however many iterations the interrupted solve
// had already taken.
TEST(IpmMessageSink, AMultiIterationRetryAfterAThrowingRowSinkIsBitwiseAFreshSolve) {
    // A throwaway solve first, for the reason the console pins state: the
    // once-per-process initialization notice would otherwise land in whichever
    // arm ran first and shift its `seq`.
    {
        RetryCase warm;
        (void)warm.engine->solve(hven::detail::problem_ref(*warm.program), hs071_start());
    }

    // ARM ONE: the solve that dies on its third row, then the retry.
    RetryCase reused;
    ThrowingRowSink thrower(/*throw_on_row=*/3);
    reused.engine->attach_trace(&thrower);
    EXPECT_THROW(
        (void)reused.engine->solve(hven::detail::problem_ref(*reused.program), hs071_start()),
        std::runtime_error);
    ASSERT_TRUE(thrower.threw) << "premise: the sink threw from an iteration row";
    ASSERT_EQ(thrower.rows, 3) << "premise: the throw landed on the third row, so the interrupted "
                                  "solve had already accepted steps and moved its iterate";
    reused.engine->attach_trace(nullptr);

    std::ostringstream retry_os;
    JsonLinesTraceSink retry_sink(retry_os);
    reused.engine->attach_trace(&retry_sink);
    const IpmResult retry_result =
        reused.engine->solve(hven::detail::problem_ref(*reused.program), hs071_start());
    const IpmAnswer retry = answer_of(retry_result);
    EXPECT_EQ(retry_result.counters.symbolic_analyses, 0)
        << "the retry must take the REUSE branch -- the same fact the one-iteration pin states";

    // ARM TWO: a solver that never saw the throw, on the same model.
    RetryCase fresh;
    std::ostringstream fresh_os;
    JsonLinesTraceSink fresh_sink(fresh_os);
    fresh.engine->attach_trace(&fresh_sink);
    const IpmResult fresh_result =
        fresh.engine->solve(hven::detail::problem_ref(*fresh.program), hs071_start());
    const IpmAnswer cold = answer_of(fresh_result);
    EXPECT_GT(fresh_result.counters.symbolic_analyses, 0)
        << "premise: the fresh arm really did pay the analysis the retry skipped";

    // THE MULTI-ITERATION PREMISE, asserted rather than assumed: this fixture
    // runs many iterations, so the interrupted solve was well past its first.
    ASSERT_GT(fresh_result.iterations, 3)
        << "premise: the fixture must take more iterations than the row the throw landed on";
    EXPECT_EQ(retry_result.status, SolveStatus::kOptimal);

    // THE PIN, as on the one-iteration fixture.
    ASSERT_FALSE(retry_os.str().empty());
    EXPECT_EQ(mask_analysis_reuse(mask_wall_clock(retry_os.str())),
              mask_analysis_reuse(mask_wall_clock(fresh_os.str())))
        << "the retry after a throwing row sink is not the solve a fresh solver runs";
    expect_same_ipm_answer(retry, cold);

    // THE ONE DIFFERENCE, asserted rather than masked away.
    const std::vector<std::string> retry_analysis =
        lines_of_event(retry_os.str(), "ipm.kkt_analysis");
    const std::vector<std::string> fresh_analysis =
        lines_of_event(fresh_os.str(), "ipm.kkt_analysis");
    ASSERT_EQ(retry_analysis.size(), 1u);
    ASSERT_EQ(fresh_analysis.size(), 1u);
    EXPECT_EQ(field(retry_analysis[0], "docompute"), "false");
    EXPECT_EQ(field(retry_analysis[0], "factor_mem"), "null");
    EXPECT_EQ(field(retry_analysis[0], "factor_flops"), "null");
    EXPECT_EQ(field(fresh_analysis[0], "docompute"), "true");
    EXPECT_NE(field(fresh_analysis[0], "factor_mem"), "null");
    // The THIRD reuse key on the fresh side too, so all three keys the mask
    // replaces are asserted on BOTH arms rather than two of three: a retry that
    // silently reported the figures, or a fresh solve that silently reported
    // none, would otherwise pass on this one.
    EXPECT_NE(field(fresh_analysis[0], "factor_flops"), "null");
}

// ===========================================================================
// THE TERMINAL RECORD (12b-3): an uncorrectable factorization ends the solve
// ===========================================================================
// The empty-ladder nonconvex fixture: iteration 0's factorization has the wrong inertia and no
// rung corrects it, nothing can re-centre or restore, so the phase ends kNumericalError
// (singular_abort) with no step taken. That attempt -- its zero-rung ladder, its line search,
// the zero length taken -- is on a TERMINAL record at the start point, after record 0 (the
// phase's first, stepless), on both inertia paths.
class IpmTerminalSingular : public ::testing::TestWithParam<hven::IpmInertiaMode> {};

TEST_P(IpmTerminalSingular, AnUncorrectableFactorizationIsOnTheLastRecord) {
    const auto solve = [](hven::IpmSolver &engine) {
        const auto program = hven::detail::make_nlp_program(std::make_shared<NonconvexProblem>());
        return engine.solve(hven::detail::problem_ref(*program), nonconvex_start());
    };
    const auto configured = [] {
        hven_ipm_tests::IpmCase c = nonconvex_solver();
        auto o = c.engine->options();
        o.advanced.inertia_mode = GetParam();
        c.engine->set_options(std::move(o));
        return c;
    };
    hven_ipm_tests::IpmCase bare_case = configured();
    const hven::IpmResult bare = solve(*bare_case.engine);
    hven_ipm_tests::IpmCase c = configured();
    const hven::test::TerminalCarriers run = hven::test::solve_with_carriers(*c.engine, solve);
    const hven::IpmResult &r = run.result;
    ASSERT_EQ(r.status, hven::SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.iterations, 1) << "unchanged: one counted iteration";
    ASSERT_EQ(r.history.size(), 2U);
    hven::test::expect_terminal_record(run, bare);
    const IterationRecord &first = r.history[0];
    const IterationRecord &last = r.history[1];
    // Record 0 is the phase's first: nothing reached it.
    EXPECT_FALSE(first.step_norm.has_value());
    EXPECT_FALSE(first.ipm->inertia_corrections.has_value());
    EXPECT_FALSE(first.ipm->line_search_trials.has_value());
    // The terminal record carries the attempt that failed: the ladder ran no rung, the line
    // search ran, and the length taken was zero.
    EXPECT_EQ(last.ipm->inertia_corrections, std::optional<Index>(0));
    EXPECT_TRUE(last.ipm->line_search_trials.has_value());
    EXPECT_EQ(last.step_norm, std::optional<double>(0.0));
    EXPECT_EQ(last.accepted, std::optional<bool>(false));
    EXPECT_EQ(last.ipm->alpha_primal, std::optional<double>(0.0));
    EXPECT_TRUE(last.ipm->regularization_primal.has_value());
    // The counters do not see it.
    EXPECT_EQ(r.counters.inertia_corrections, bare.counters.inertia_corrections);
}

INSTANTIATE_TEST_SUITE_P(BothInertiaPaths, IpmTerminalSingular,
                         ::testing::Values(hven::IpmInertiaMode::kClassic,
                                           hven::IpmInertiaMode::kProximalRegularization),
                         [](const ::testing::TestParamInfo<hven::IpmInertiaMode> &info) {
                             return info.param == hven::IpmInertiaMode::kClassic
                                        ? std::string("Classic")
                                        : std::string("ProximalRegularization");
                         });

// A converged solve and a capped one make no terminal record: their exits were decided by the
// state and by the budget, not by an attempt (the attempt the capped iteration computed is
// discarded unrecorded, as on the SQP).
TEST(IpmTerminalRecord, ConvergedAndCappedSolvesHaveNone) {
    for (const Index cap : {Index{0}, Index{3}}) {
        SCOPED_TRACE("cap " + std::to_string(cap));
        const auto program = hven::detail::make_nlp_program(std::make_shared<Hs071Problem>());
        hven::IpmSolver solver;
        auto o = solver.options();
        o.common.verbosity = hven::Verbosity::kSilent;
        if (cap > 0) {
            o.common.max_iterations = cap;
        }
        solver.set_options(std::move(o));
        const hven::IpmResult r = solver.solve(hven::detail::problem_ref(*program), hs071_start());
        EXPECT_EQ(r.status,
                  cap > 0 ? hven::SolveStatus::kIterationLimit : hven::SolveStatus::kOptimal);
        EXPECT_EQ(static_cast<Index>(r.history.size()), r.iterations);
    }
}

} // namespace
} // namespace hven
