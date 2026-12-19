// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// Boundary refusal tables for the QP engines' direct entries (CLAUDE.md section 4): the walk's
// QpEngine::solve and QpEngine::refine_on_face, SsnEngine::solve and IpqpEngine::solve, each
// reachable without the SQP driver. One row per refused condition: an input ill-formed in exactly
// one way and the substring its std::invalid_argument must carry. Each table first solves the
// unmutated case, so a row cannot pass by refusing everything, and a companion table per engine
// lists inputs the contract calls legal (absent and fixed bounds, crossed finite bounds, an
// uncompressed H, the boundary values of each option domain), which must not throw.

#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>

namespace {

using hven::BoundState;
using hven::Index;
using hven::IpqpOptions;
using hven::QpOptions;
using hven::QpWorkingSetAlgebra;
using hven::SpMatRM;
using hven::Vec;
using hven::detail::IpqpEngine;
using hven::detail::IpqpSeed;
using hven::detail::QpEngine;
using hven::detail::QpExperimental;
using hven::detail::QpProblem;
using hven::detail::QpSolution;
using hven::detail::QpSolveOverrides;
using hven::detail::SsnEngine;
using hven::detail::SsnOptions;
using hven::detail::SsnResult;
using hven::detail::SsnStart;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

// min x0^2 + x1^2 - 2 x0 - 5 x1  s.t.  x0 + x1 = 1,  x0 - x1 <= 0.5,  0 <= x <= 10.
QpProblem base_qp() {
    QpProblem qp;
    qp.H = SpMatRM(2, 2);
    qp.H.insert(0, 0) = 2.0;
    qp.H.insert(0, 1) = 0.0; // an explicit zero, legal
    qp.H.insert(1, 1) = 2.0;
    qp.H.makeCompressed();
    qp.g = Vec(2);
    qp.g << -2.0, -5.0;
    qp.Ae = SpMatRM(1, 2);
    qp.Ae.insert(0, 0) = 1.0;
    qp.Ae.insert(0, 1) = 1.0;
    qp.Ae.makeCompressed();
    qp.be = Vec::Constant(1, 1.0);
    qp.Ai = SpMatRM(1, 2);
    qp.Ai.insert(0, 0) = 1.0;
    qp.Ai.insert(0, 1) = -1.0;
    qp.Ai.makeCompressed();
    qp.bi = Vec::Constant(1, 0.5);
    qp.lower = Vec::Zero(2);
    qp.upper = Vec::Constant(2, 10.0);
    return qp;
}

// The problem-value rows, shared by every entry: `entry` is the message's prefix.
struct ProblemRow {
    const char *label;
    std::function<void(QpProblem &)> mutate;
    const char *expect;
    bool shape = false; // refused by QpProblem::validate, which names itself
};

// The message prefix a problem row's refusal carries at `entry`.
const char *prefix(const ProblemRow &row, const char *entry) {
    return row.shape ? "QpProblem::validate" : entry;
}

std::vector<ProblemRow> problem_rows() {
    return {
        {"H diagonal NaN", [](QpProblem &q) { q.H.coeffRef(0, 0) = kNaN; },
         "qp.H has a non-finite"},
        {"H off-diagonal +inf", [](QpProblem &q) { q.H.coeffRef(0, 1) = kInf; }, "(row=0, col=1)"},
        {"Ae -inf", [](QpProblem &q) { q.Ae.coeffRef(0, 1) = -kInf; }, "qp.Ae has a non-finite"},
        {"Ai NaN", [](QpProblem &q) { q.Ai.coeffRef(0, 0) = kNaN; }, "qp.Ai has a non-finite"},
        {"g NaN", [](QpProblem &q) { q.g(1) = kNaN; }, "qp.g(1)"},
        {"g +inf", [](QpProblem &q) { q.g(0) = kInf; }, "qp.g(0)"},
        {"be +inf", [](QpProblem &q) { q.be(0) = kInf; }, "qp.be(0)"},
        {"bi -inf", [](QpProblem &q) { q.bi(0) = -kInf; }, "qp.bi(0)"},
        {"bi NaN", [](QpProblem &q) { q.bi(0) = kNaN; }, "qp.bi(0)"},
        {"lower NaN", [](QpProblem &q) { q.lower(1) = kNaN; }, "variable 1's bound is NaN"},
        {"upper NaN", [](QpProblem &q) { q.upper(0) = kNaN; }, "variable 0's bound is NaN"},
        {"lower +inf", [](QpProblem &q) { q.lower(0) = kInf; }, "qp.lower(0) is +inf"},
        {"upper -inf", [](QpProblem &q) { q.upper(1) = -kInf; }, "qp.upper(1) is -inf"},
        {"shape: be too long", [](QpProblem &q) { q.be = Vec::Zero(2); }, "be has size 2", true},
        {"shape: lower-triangle H entry",
         [](QpProblem &q) {
             q.H.insert(1, 0) = 1.0;
             q.H.makeCompressed();
         },
         "lower-triangle entry", true},
        {"infinite_bound NaN", [](QpProblem &q) { q.infinite_bound = kNaN; }, "infinite_bound",
         true},
    };
}

// The legal problems: none of them may throw at any entry.
struct LegalProblem {
    const char *label;
    std::function<void(QpProblem &)> mutate;
};

std::vector<LegalProblem> legal_problems() {
    return {
        {"unmutated", [](QpProblem &) {}},
        {"absent bounds at +-inf",
         [](QpProblem &q) {
             q.lower = Vec::Constant(2, -kInf);
             q.upper = Vec::Constant(2, kInf);
         }},
        {"absent bounds beyond infinite_bound",
         [](QpProblem &q) {
             q.lower(0) = -1e25;
             q.upper(1) = 1e25;
         }},
        {"an uncompressed H",
         [](QpProblem &q) {
             q.H = SpMatRM(2, 2);
             q.H.reserve(Eigen::VectorXi::Constant(2, 2));
             q.H.insert(0, 0) = 2.0;
             q.H.insert(0, 1) = 0.5;
             q.H.insert(1, 1) = 2.0; // never compressed: per-row slack stays in the arrays
         }},
        {"infinite_bound +inf", [](QpProblem &q) { q.infinite_bound = kInf; }},
    };
}

void expect_refusal(const std::function<void()> &call, const char *entry, const char *expect) {
    try {
        call();
        ADD_FAILURE() << "the entry accepted the ill-formed input";
    } catch (const std::invalid_argument &e) {
        const std::string what = e.what();
        EXPECT_NE(what.find(expect), std::string::npos) << "message was: " << what;
        EXPECT_NE(what.find(entry), std::string::npos) << "message was: " << what;
    }
}

// --- QpEngine::solve -----------------------------------------------------------------------

struct WalkCase {
    QpProblem qp = base_qp();
    QpOptions opts;
    QpSolveOverrides ov;
    QpSolution seed;
    bool warm = false;
};

QpSolution walk_solve(const WalkCase &c) {
    const QpEngine engine(c.opts, 0, hven::linear::DensePolicy::kNever, QpExperimental{});
    return c.warm ? engine.solve(c.qp, c.seed, c.ov) : engine.solve(c.qp, c.ov);
}

QpSolution warm_seed() {
    QpSolution s;
    s.x = Vec::Zero(2);
    s.bound_state.assign(2, BoundState::kFree);
    s.ineq_active.assign(1, false);
    return s;
}

struct WalkRow {
    const char *label;
    std::function<void(WalkCase &)> mutate;
    const char *expect;
};

TEST(QpBoundaryRefusals, WalkSolveRefusesEveryIllFormedInput) {
    EXPECT_EQ(walk_solve(WalkCase{}).status, hven::QpStatus::kOptimal);
    for (const ProblemRow &row : problem_rows()) {
        SCOPED_TRACE(row.label);
        WalkCase c;
        row.mutate(c.qp);
        expect_refusal([&] { (void)walk_solve(c); }, prefix(row, "QpEngine::solve"), row.expect);
    }
    const std::vector<WalkRow> rows = {
        {"feasibility_tol zero", [](WalkCase &c) { c.opts.feasibility_tol = 0.0; },
         "QpOptions.feasibility_tol"},
        {"feasibility_tol NaN", [](WalkCase &c) { c.opts.feasibility_tol = kNaN; },
         "QpOptions.feasibility_tol"},
        {"feasibility_tol +inf", [](WalkCase &c) { c.opts.feasibility_tol = kInf; },
         "QpOptions.feasibility_tol"},
        {"optimality_tol negative", [](WalkCase &c) { c.opts.optimality_tol = -1e-9; },
         "QpOptions.optimality_tol"},
        {"optimality_tol NaN", [](WalkCase &c) { c.opts.optimality_tol = kNaN; },
         "QpOptions.optimality_tol"},
        {"optimality_tol +inf", [](WalkCase &c) { c.opts.optimality_tol = kInf; },
         "QpOptions.optimality_tol"},
        {"schur_condition_max below 1", [](WalkCase &c) { c.opts.schur_condition_max = 0.5; },
         "QpOptions.schur_condition_max"},
        {"schur_condition_max NaN", [](WalkCase &c) { c.opts.schur_condition_max = kNaN; },
         "QpOptions.schur_condition_max"},
        {"schur_condition_max +inf", [](WalkCase &c) { c.opts.schur_condition_max = kInf; },
         "QpOptions.schur_condition_max"},
        {"max_schur_border_dimension negative",
         [](WalkCase &c) { c.opts.max_schur_border_dimension = -1; },
         "QpOptions.max_schur_border_dimension"},
        {"working_set_algebra out of range",
         [](WalkCase &c) { c.opts.working_set_algebra = static_cast<QpWorkingSetAlgebra>(7); },
         "QpOptions.working_set_algebra"},
        {"max_iterations zero", [](WalkCase &c) { c.opts.max_iterations = 0; },
         "QpOptions.max_iterations"},
        {"stored primal_regularization negative",
         [](WalkCase &c) { c.opts.primal_regularization = -1.0; },
         "QpOptions.primal_regularization"},
        {"stored primal_regularization +inf",
         [](WalkCase &c) { c.opts.primal_regularization = kInf; },
         "from QpOptions.primal_regularization"},
        {"stored dual_regularization NaN", [](WalkCase &c) { c.opts.dual_regularization = kNaN; },
         "QpOptions.dual_regularization"},
        {"stored dual_regularization +inf", [](WalkCase &c) { c.opts.dual_regularization = kInf; },
         "from QpOptions.dual_regularization"},
        {"stored trust_region_radius negative",
         [](WalkCase &c) { c.opts.trust_region_radius = -1.0; }, "QpOptions.trust_region_radius"},
        {"stored trust_region_radius NaN", [](WalkCase &c) { c.opts.trust_region_radius = kNaN; },
         "QpOptions.trust_region_radius"},
        {"override trust_region_radius negative",
         [](WalkCase &c) { c.ov.trust_region_radius = -1.0; },
         "QpSolveOverrides.trust_region_radius"},
        {"override trust_region_radius NaN", [](WalkCase &c) { c.ov.trust_region_radius = kNaN; },
         "QpSolveOverrides.trust_region_radius"},
        {"override primal_regularization NaN",
         [](WalkCase &c) { c.ov.primal_regularization = kNaN; },
         "QpSolveOverrides.primal_regularization"},
        {"override primal_regularization +inf",
         [](WalkCase &c) { c.ov.primal_regularization = kInf; },
         "from QpSolveOverrides.primal_regularization"},
        {"override dual_regularization NaN", [](WalkCase &c) { c.ov.dual_regularization = kNaN; },
         "QpSolveOverrides.dual_regularization"},
        {"override dual_regularization +inf", [](WalkCase &c) { c.ov.dual_regularization = kInf; },
         "from QpSolveOverrides.dual_regularization"},
        {"seed.x NaN",
         [](WalkCase &c) {
             c.warm = true;
             c.seed = warm_seed();
             c.seed.x(1) = kNaN;
         },
         "seed.x(1)"},
        {"seed.x +inf",
         [](WalkCase &c) {
             c.warm = true;
             c.seed = warm_seed();
             c.seed.x(0) = kInf;
         },
         "seed.x(0)"},
        {"seed.bound_state out of range",
         [](WalkCase &c) {
             c.warm = true;
             c.seed = warm_seed();
             c.seed.bound_state[1] = static_cast<BoundState>(9);
         },
         "seed.bound_state[1]"},
    };
    for (const WalkRow &row : rows) {
        SCOPED_TRACE(row.label);
        WalkCase c;
        row.mutate(c);
        expect_refusal([&] { (void)walk_solve(c); }, "QpEngine::solve", row.expect);
    }
}

TEST(QpBoundaryRefusals, WalkSolveAcceptsEveryLegalInput) {
    for (const LegalProblem &p : legal_problems()) {
        SCOPED_TRACE(p.label);
        WalkCase c;
        p.mutate(c.qp);
        EXPECT_NO_THROW((void)walk_solve(c));
    }
    const std::vector<std::pair<const char *, std::function<void(WalkCase &)>>> legal = {
        {"a fixed variable", [](WalkCase &c) { c.qp.lower(0) = c.qp.upper(0) = 0.25; }},
        {"regularization 0",
         [](WalkCase &c) {
             c.opts.primal_regularization = 0.0;
             c.opts.dual_regularization = 0.0;
         }},
        {"schur_condition_max 1, border 0",
         [](WalkCase &c) {
             c.opts.schur_condition_max = 1.0;
             c.opts.max_schur_border_dimension = 0;
         }},
        {"trust region 0", [](WalkCase &c) { c.ov.trust_region_radius = 0.0; }},
        {"inert stored +inf regularization under an override",
         [](WalkCase &c) {
             c.opts.primal_regularization = kInf;
             c.ov.primal_regularization = 1e-8;
         }},
        {"a seed of another size is not read",
         [](WalkCase &c) {
             c.warm = true;
             c.seed = warm_seed();
             c.seed.x = Vec::Constant(5, kNaN);
             c.seed.bound_state.assign(3, static_cast<BoundState>(9));
         }},
    };
    for (const auto &[label, mutate] : legal) {
        SCOPED_TRACE(label);
        WalkCase c;
        mutate(c);
        EXPECT_NO_THROW((void)walk_solve(c));
    }
    // Crossed finite bounds are an infeasible box, reported as such, not refused.
    WalkCase crossed;
    crossed.qp.lower(1) = 2.0;
    crossed.qp.upper(1) = 1.0;
    EXPECT_EQ(walk_solve(crossed).status, hven::QpStatus::kInfeasible);
}

// --- QpEngine::refine_on_face --------------------------------------------------------------

TEST(QpBoundaryRefusals, WalkRefineOnFaceRefusesEveryIllFormedProblem) {
    const QpEngine engine(QpOptions{}, 0, hven::linear::DensePolicy::kNever, QpExperimental{});
    const QpProblem good = base_qp();
    const QpSolution face = engine.solve(good);
    ASSERT_EQ(face.status, hven::QpStatus::kOptimal);
    QpSolution out;
    EXPECT_NO_THROW((void)engine.refine_on_face(good, face, QpSolveOverrides{}, out));
    for (const ProblemRow &row : problem_rows()) {
        SCOPED_TRACE(row.label);
        QpProblem qp = base_qp();
        row.mutate(qp);
        expect_refusal([&] { (void)engine.refine_on_face(qp, face, QpSolveOverrides{}, out); },
                       prefix(row, "QpEngine::refine_on_face"), row.expect);
    }
    // The options are resolved by the walk's own rule, named for this entry: one row stands for
    // the table above.
    QpSolveOverrides ov;
    ov.primal_regularization = kInf;
    expect_refusal([&] { (void)engine.refine_on_face(good, face, ov, out); },
                   "QpEngine::refine_on_face", "from QpSolveOverrides.primal_regularization");
    // A face this function cannot read is a status, not a throw (the refusal is the return).
    QpSolution bad_face = face;
    bad_face.x(0) = kNaN;
    EXPECT_EQ(engine.refine_on_face(good, bad_face, QpSolveOverrides{}, out),
              hven::QpStatus::kNumericalError);
    // ... but the options are refused before the face is read: an unreadable face does not hide
    // a caller error.
    expect_refusal([&] { (void)engine.refine_on_face(good, bad_face, ov, out); },
                   "QpEngine::refine_on_face", "from QpSolveOverrides.primal_regularization");
}

// --- SsnEngine::solve ----------------------------------------------------------------------

struct SsnCase {
    QpProblem qp = base_qp();
    QpOptions opts;
    SsnOptions sopts;
    QpSolveOverrides ov;
    SsnStart start;
};

void ssn_solve(const SsnCase &c) {
    SsnEngine engine(c.opts, 0, hven::linear::DensePolicy::kNever);
    SsnResult out;
    engine.solve(c.qp, c.start, c.sopts, c.ov, &out);
}

struct SsnRow {
    const char *label;
    std::function<void(SsnCase &)> mutate;
    const char *expect;
};

TEST(QpBoundaryRefusals, SsnSolveRefusesEveryIllFormedInput) {
    EXPECT_NO_THROW(ssn_solve(SsnCase{}));
    for (const ProblemRow &row : problem_rows()) {
        SCOPED_TRACE(row.label);
        SsnCase c;
        row.mutate(c.qp);
        expect_refusal([&] { ssn_solve(c); }, prefix(row, "SsnEngine::solve"), row.expect);
    }
    const std::vector<SsnRow> rows = {
        {"stored primal_regularization negative",
         [](SsnCase &c) { c.opts.primal_regularization = -1.0; },
         "from QpOptions.primal_regularization"},
        {"stored primal_regularization NaN",
         [](SsnCase &c) { c.opts.primal_regularization = kNaN; },
         "from QpOptions.primal_regularization"},
        {"stored primal_regularization +inf",
         [](SsnCase &c) { c.opts.primal_regularization = kInf; },
         "from QpOptions.primal_regularization"},
        {"stored dual_regularization negative",
         [](SsnCase &c) { c.opts.dual_regularization = -1.0; },
         "from QpOptions.dual_regularization"},
        {"stored dual_regularization +inf", [](SsnCase &c) { c.opts.dual_regularization = kInf; },
         "from QpOptions.dual_regularization"},
        {"override primal_regularization NaN",
         [](SsnCase &c) { c.ov.primal_regularization = kNaN; },
         "QpSolveOverrides.primal_regularization"},
        {"override primal_regularization +inf",
         [](SsnCase &c) { c.ov.primal_regularization = kInf; },
         "from QpSolveOverrides.primal_regularization"},
        {"override dual_regularization +inf", [](SsnCase &c) { c.ov.dual_regularization = kInf; },
         "from QpSolveOverrides.dual_regularization"},
        {"override trust_region_radius negative",
         [](SsnCase &c) { c.ov.trust_region_radius = -1.0; },
         "QpSolveOverrides.trust_region_radius"},
        {"fb_tol zero", [](SsnCase &c) { c.sopts.fb_tol = 0.0; }, "fb_tol"},
        {"fb_tol +inf", [](SsnCase &c) { c.sopts.fb_tol = kInf; }, "fb_tol"},
        {"prox_sigma_init NaN", [](SsnCase &c) { c.sopts.prox_sigma_init = kNaN; },
         "prox_sigma_init"},
        {"prox_sigma_init +inf", [](SsnCase &c) { c.sopts.prox_sigma_init = kInf; },
         "prox_sigma_init"},
        {"hard_budget negative", [](SsnCase &c) { c.sopts.hard_budget = -1; }, "hard_budget"},
        {"uncertain_tol 1", [](SsnCase &c) { c.sopts.uncertain_tol = 1.0; }, "uncertain_tol"},
        {"start.x NaN", [](SsnCase &c) { c.start.x = Vec::Constant(2, kNaN); }, "start.x(0)"},
        {"start.x wrong size", [](SsnCase &c) { c.start.x = Vec::Zero(3); }, "start.x"},
        {"start.lambda_e +inf", [](SsnCase &c) { c.start.lambda_e = Vec::Constant(1, kInf); },
         "start.lambda_e(0)"},
        {"start.lambda_i NaN", [](SsnCase &c) { c.start.lambda_i = Vec::Constant(1, kNaN); },
         "start.lambda_i(0)"},
        {"start.z NaN",
         [](SsnCase &c) {
             c.start.z = Vec::Zero(2);
             c.start.z(1) = kNaN;
         },
         "start.z(1)"},
        {"start.box_center +inf", [](SsnCase &c) { c.start.box_center = Vec::Constant(2, kInf); },
         "box_center"},
        {"activity_hint.bounds out of range",
         [](SsnCase &c) {
             c.start.activity_hint.bounds.assign(2, BoundState::kFree);
             c.start.activity_hint.bounds[0] = static_cast<BoundState>(-1);
         },
         "activity_hint.bounds[0]"},
    };
    for (const SsnRow &row : rows) {
        SCOPED_TRACE(row.label);
        SsnCase c;
        row.mutate(c);
        expect_refusal([&] { ssn_solve(c); }, "SsnEngine::solve", row.expect);
    }
}

// A REFUSED CALL LEAVES THE ENGINE AS IT WAS: every check runs before the engine writes its
// state, so the solve after a refusal is the solve without it, bit for bit.
// This guards the property; it also passed before the checks were moved ahead of the state
// writes, as the order is not observable through the API.
TEST(QpBoundaryRefusals, SsnRefusalLeavesTheEngineUnchanged) {
    const SsnCase good;
    SsnEngine fresh(good.opts, 0, hven::linear::DensePolicy::kNever);
    SsnResult expected;
    fresh.solve(good.qp, good.start, good.sopts, good.ov, &expected);

    SsnEngine refused(good.opts, 0, hven::linear::DensePolicy::kNever);
    SsnResult out;
    QpSolveOverrides huge = good.ov;
    huge.primal_regularization = kInf; // refused after the overrides' own NaN check
    EXPECT_THROW(refused.solve(good.qp, good.start, good.sopts, huge, &out), std::invalid_argument);
    SsnStart bad_start = good.start;
    bad_start.x = Vec::Constant(good.qp.n(), kNaN); // refused by the start check
    EXPECT_THROW(refused.solve(good.qp, bad_start, good.sopts, good.ov, &out),
                 std::invalid_argument);
    refused.solve(good.qp, good.start, good.sopts, good.ov, &out);
    EXPECT_EQ(out.status, expected.status);
    EXPECT_EQ(out.x, expected.x);
    EXPECT_EQ(out.lambda_e, expected.lambda_e);
    EXPECT_EQ(out.lambda_i, expected.lambda_i);
    EXPECT_EQ(out.factorizations, expected.factorizations);
}

TEST(QpBoundaryRefusals, SsnSolveAcceptsEveryLegalInput) {
    for (const LegalProblem &p : legal_problems()) {
        SCOPED_TRACE(p.label);
        SsnCase c;
        p.mutate(c.qp);
        EXPECT_NO_THROW(ssn_solve(c));
    }
    for (const double up : {0.25, 0.1}) { // a fixed variable; crossed finite bounds
        SsnCase z;
        z.qp.lower(0) = 0.25;
        z.qp.upper(0) = up;
        EXPECT_NO_THROW(ssn_solve(z));
    }
    SsnCase c;
    c.opts.primal_regularization = 0.0;
    c.opts.dual_regularization = 0.0;
    c.start.slacks = Vec::Constant(1, kNaN); // never read: only its size is checked
    EXPECT_NO_THROW(ssn_solve(c));
}

// --- IpqpEngine::solve ---------------------------------------------------------------------

struct IpqpCase {
    QpProblem qp = base_qp();
    QpOptions opts;
    IpqpOptions iopts;
    QpSolveOverrides ov;
};

void ipqp_solve(const IpqpCase &c) {
    IpqpEngine engine(c.opts);
    (void)engine.solve(c.qp, nullptr, c.iopts, c.ov);
}

struct IpqpRow {
    const char *label;
    std::function<void(IpqpCase &)> mutate;
    const char *expect;
    const char *entry = "IpqpEngine::solve";
};

TEST(QpBoundaryRefusals, IpqpSolveRefusesEveryIllFormedInput) {
    EXPECT_NO_THROW(ipqp_solve(IpqpCase{}));
    for (const ProblemRow &row : problem_rows()) {
        SCOPED_TRACE(row.label);
        IpqpCase c;
        row.mutate(c.qp);
        expect_refusal([&] { ipqp_solve(c); }, prefix(row, "IpqpEngine::solve"), row.expect);
    }
    const std::vector<IpqpRow> rows = {
        {"feasibility_tol zero", [](IpqpCase &c) { c.opts.feasibility_tol = 0.0; },
         "QpOptions.feasibility_tol"},
        {"feasibility_tol +inf", [](IpqpCase &c) { c.opts.feasibility_tol = kInf; },
         "QpOptions.feasibility_tol"},
        {"optimality_tol NaN", [](IpqpCase &c) { c.opts.optimality_tol = kNaN; },
         "QpOptions.optimality_tol"},
        {"optimality_tol +inf", [](IpqpCase &c) { c.opts.optimality_tol = kInf; },
         "QpOptions.optimality_tol"},
        {"override trust_region_radius NaN", [](IpqpCase &c) { c.ov.trust_region_radius = kNaN; },
         "trust_region_radius"},
        {"override primal_regularization NaN",
         [](IpqpCase &c) { c.ov.primal_regularization = kNaN; }, "must not be NaN"},
        // IpqpOptions are checked by the driver's own validate(IpqpOptions), re-run at the entry.
        {"barrier_initial zero", [](IpqpCase &c) { c.iopts.barrier_initial = 0.0; },
         "advanced.ipqp.barrier_initial", "SqpSolver"},
    };
    for (const IpqpRow &row : rows) {
        SCOPED_TRACE(row.label);
        IpqpCase c;
        row.mutate(c);
        expect_refusal([&] { ipqp_solve(c); }, row.entry, row.expect);
    }
    // The warm seed is refused by its own boundary check (block sizes, finiteness, grade).
    IpqpEngine engine(QpOptions{});
    IpqpSeed seed;
    seed.x = Vec::Constant(2, kNaN);
    expect_refusal([&] { (void)engine.solve(base_qp(), &seed, IpqpOptions{}, QpSolveOverrides{}); },
                   "IpqpEngine::solve", "warm seed block");
}

TEST(QpBoundaryRefusals, IpqpSolveAcceptsEveryLegalInput) {
    for (const LegalProblem &p : legal_problems()) {
        SCOPED_TRACE(p.label);
        IpqpCase c;
        p.mutate(c.qp);
        EXPECT_NO_THROW(ipqp_solve(c));
    }
    // A fixed variable or crossed finite bounds leave a box of zero width: a decline, not a
    // refusal.
    for (const double up : {0.25, 0.1}) {
        IpqpCase z;
        z.qp.lower(0) = 0.25;
        z.qp.upper(0) = up;
        IpqpEngine engine(z.opts);
        EXPECT_TRUE(engine.solve(z.qp, nullptr, z.iopts, z.ov).declined_pinned);
    }
    // The tier validates and does not read the regularization overrides: +inf there is inert.
    IpqpCase c;
    c.ov.primal_regularization = kInf;
    EXPECT_NO_THROW(ipqp_solve(c));
}

} // namespace
