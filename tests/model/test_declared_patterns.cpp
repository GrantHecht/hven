// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE SPARSITY PATTERNS COME FROM THE DECLARATION. An engine lays its matrices before it has
// evaluated any point, and it used to read the patterns off an evaluation at a point the caller
// never named: the origin projected onto the bounds, and again wherever feasibility restoration
// started. A model undefined there made solve() throw. These tests pin that a layout over an Nlp
// evaluates nothing, on both engines and through every wrapper, that the declared patterns are
// the evaluated ones, and that a model without a declaration is still evaluated.

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/make_nlp_program.h>
#include <hven/detail/model/nlp_model_assembly.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/equality_basis.h>
#include <hven/detail/sqp/globalization/restoration.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>

namespace {

using namespace hven;
using hven::detail::NlpModel;
using hven::detail::NlpProblemModel;

/// Counts every callback; each derived problem states where it is defined.
struct CountedNlp : Nlp {
    mutable int values = 0, jacobians = 0, hessians = 0;
    int calls() const { return values + jacobians + hessians; }
};

/// min x + y s.t. 1/x + 1/y = 1; the minimizer is (2, 2). No callback is defined at the origin.
struct ReciprocalNlp : CountedNlp {
    bool with_hessian = true;

    static void require_defined(ConstVecRef x) {
        if (!(x[0] > 1e-3 && x[1] > 1e-3)) {
            throw EvaluationError("undefined outside the positive quadrant");
        }
    }
    NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-kInfinity);
        xu.setConstant(kInfinity);
        gl.setOnes();
        gu.setOnes();
    }
    double eval_f(ConstVecRef x) const override {
        ++values;
        require_defined(x);
        return x[0] + x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        ++values;
        require_defined(x);
        g.setOnes();
    }
    void eval_g(ConstVecRef x, VecRef g) const override {
        ++values;
        require_defined(x);
        g[0] = 1.0 / x[0] + 1.0 / x[1];
    }
    void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 0, 0;
        cols << 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        ++jacobians;
        require_defined(x);
        v << -1.0 / (x[0] * x[0]), -1.0 / (x[1] * x[1]);
    }
    bool has_hessian() const override { return with_hessian; }
    void hessian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 0, 1;
        cols << 0, 1;
    }
    void eval_hessian(ConstVecRef x, double, ConstVecRef lambda, VecRef v) const override {
        ++hessians;
        require_defined(x);
        v << 2.0 * lambda[0] / std::pow(x[0], 3), 2.0 * lambda[0] / std::pow(x[1], 3);
    }
};

/// min x + y s.t. x^2 + y^2 = 1, x y^2 = 0.5 in a box: no feasible point, and a solve from
/// (0.2, -1) enters restoration. The Hessian is defined at the origin and at the start alone.
struct RestoringNlp : CountedNlp {
    NlpDimensions dimensions() const override { return {2, 2, 4, 3}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-4.0);
        xu.setConstant(4.0);
        gl << 1.0, 0.5;
        gu = gl;
    }
    static Vec start() { return Vec{{0.2, -1.0}}; }
    double eval_f(ConstVecRef x) const override { return x[0] + x[1]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g.setOnes(); }
    void eval_g(ConstVecRef x, VecRef g) const override {
        g << x[0] * x[0] + x[1] * x[1], x[0] * x[1] * x[1];
    }
    void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 0, 0, 1, 1;
        cols << 0, 1, 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        ++jacobians;
        v << 2.0 * x[0], 2.0 * x[1], x[1] * x[1], 2.0 * x[0] * x[1];
    }
    void hessian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 0, 1, 1;
        cols << 0, 0, 1;
    }
    void eval_hessian(ConstVecRef x, double, ConstVecRef lambda, VecRef v) const override {
        ++hessians;
        if (!x.isZero(0.0) && x != start()) {
            throw EvaluationError("no second derivatives here");
        }
        v << 2.0 * lambda[0], 2.0 * lambda[1] * x[1], 2.0 * lambda[0] + 2.0 * lambda[1] * x[0];
    }
};

/// Three rows of three kinds. The declaration names one Jacobian and one Hessian coordinate
/// twice, out of order, and one of each whose value is always zero.
struct UntidyNlp : CountedNlp {
    NlpDimensions dimensions() const override { return {3, 3, 7, 6}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-10.0);
        xu.setConstant(10.0);
        gl << 1.0, -kInfinity, 0.0;
        gu << 1.0, 4.0, 0.0;
    }
    double eval_f(ConstVecRef x) const override { return 0.5 * x.squaredNorm(); }
    void eval_grad_f(ConstVecRef x, VecRef g) const override { g = x; }
    // x0 + x1 = 1; x0^2 + x2^2 <= 4; x2 - x0 = 0
    void eval_g(ConstVecRef x, VecRef g) const override {
        g << x[0] + x[1], x[0] * x[0] + x[2] * x[2], x[2] - x[0];
    }
    void jacobian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 2, 0, 1, 0, 1, 1, 2;
        cols << 2, 1, 2, 0, 0, 2, 0;
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        ++jacobians;
        v << 1.0, 1.0, x[2], 1.0, 2.0 * x[0], x[2], -1.0;
    }
    void hessian_structure(IndexVecRef rows, IndexVecRef cols) const override {
        rows << 2, 1, 0, 2, 0, 2;
        cols << 2, 1, 0, 2, 0, 1;
    }
    void eval_hessian(ConstVecRef, double s, ConstVecRef lambda, VecRef v) const override {
        ++hessians;
        v << s, s, s, 2.0 * lambda[1], 2.0 * lambda[1], 0.0;
    }
};

/// The same functions as a model that declares no structure.
struct UndeclaredModel final : NlpModel {
    mutable int hessians = 0, jacobians = 0;
    Vec lower_ = Vec::Constant(1, 0.5), upper_ = Vec::Constant(1, 4.0);
    Index n() const override { return 1; }
    Index me() const override { return 1; }
    Index mi() const override { return 0; }
    double eval_f(const Vec &x) const override { return x[0]; }
    Vec eval_grad(const Vec &) const override { return Vec::Ones(1); }
    Vec eval_ce(const Vec &x) const override { return Vec::Constant(1, x[0] - 2.0); }
    Vec eval_ci(const Vec &) const override { return Vec(0); }
    static SpMatRM one(double v) {
        SpMatRM m(1, 1);
        m.insert(0, 0) = v;
        m.makeCompressed();
        return m;
    }
    SpMatRM eval_hess(const Vec &, double, const Vec &, const Vec &) const override {
        ++hessians;
        return one(0.0);
    }
    SpMatRM eval_jac_e(const Vec &) const override {
        ++jacobians;
        return one(1.0);
    }
    SpMatRM eval_jac_i(const Vec &) const override { return SpMatRM(0, 1); }
    const Vec &lower() const override { return lower_; }
    const Vec &upper() const override { return upper_; }
    Vec start_point() const override { return lower_; }
};

using Coordinates = std::vector<std::pair<int, int>>;
/// The stored coordinates in storage order; a matrix that is not compressed has none.
Coordinates coordinates(const SpMatRM &m) {
    Coordinates out;
    EXPECT_TRUE(m.isCompressed());
    for (int row = 0; row < m.outerSize(); ++row) {
        for (SpMatRM::InnerIterator it(m, row); it; ++it) {
            out.emplace_back(static_cast<int>(it.row()), static_cast<int>(it.col()));
        }
    }
    return out;
}

/// The declared patterns are, coordinate for coordinate and in order, the evaluated ones.
void expect_declared_is_evaluated(const NlpModel &model, const Vec &x) {
    SpMatRM je, ji, h, je_at, ji_at, h_at;
    ASSERT_TRUE(model.declared_patterns(je, ji, h));
    model.eval_jac_e_in_place(x, je_at);
    model.eval_jac_i_in_place(x, ji_at);
    model.eval_hess_in_place(x, 0.0, Vec::Zero(model.me()), Vec::Zero(model.mi()), h_at);
    const auto same = [](const SpMatRM &declared, const SpMatRM &evaluated, const char *what) {
        SCOPED_TRACE(what);
        EXPECT_EQ(declared.rows(), evaluated.rows());
        EXPECT_EQ(declared.cols(), evaluated.cols());
        EXPECT_EQ(coordinates(declared), coordinates(evaluated));
    };
    same(je, je_at, "eval_jac_e");
    same(ji, ji_at, "eval_jac_i");
    same(h, h_at, "eval_hess");
}

/// Laying @p model calls no callback of @p problem.
void expect_layout_evaluates_nothing(const NlpModel &model, const CountedNlp &problem) {
    const int before = problem.calls();
    const hven::detail::NlpModelAssembly laid(
        std::shared_ptr<const NlpModel>(std::shared_ptr<void>(), &model));
    EXPECT_EQ(problem.calls(), before);
}

SqpSolver sqp(SqpHessianMode mode) {
    SqpOptions options;
    options.hessian_mode = mode;
    return SqpSolver(options);
}

} // namespace

// ---------------------------------------------------------------------------
// A model undefined at the origin
// ---------------------------------------------------------------------------

TEST(DeclaredPatterns, TheSqpSolvesAModelUndefinedAtTheOrigin) {
    for (const SqpHessianMode mode : {SqpHessianMode::kExact, SqpHessianMode::kLbfgsDamped}) {
        SCOPED_TRACE(mode == SqpHessianMode::kExact ? "exact" : "l-bfgs");
        auto nlp = std::make_shared<ReciprocalNlp>();
        Problem problem(nlp);
        SqpSolver solver = sqp(mode);
        SqpResult r;
        ASSERT_NO_THROW(r = solver.solve(problem, Vec{{3.0, 1.5}}));
        EXPECT_EQ(r.status, SolveStatus::kOptimal);
        EXPECT_NEAR(r.f, 4.0, 1e-6);
        EXPECT_EQ(nlp->hessians, r.counters.diagnostics.eval_hess_calls);
    }
}

TEST(DeclaredPatterns, TheInteriorPointSolvesAModelUndefinedAtTheOrigin) {
    Problem problem(std::make_shared<ReciprocalNlp>());
    IpmOptions options;
    options.common.verbosity = Verbosity::kSilent;
    IpmSolver solver(options);
    IpmResult r;
    ASSERT_NO_THROW(r = solver.solve(problem, Vec{{3.0, 1.5}}));
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, 4.0, 1e-6);
}

// The Jacobian was read at the origin too, whatever the curvature source.
TEST(DeclaredPatterns, AModelWithoutAHessianUndefinedAtTheOriginIsSolved) {
    auto nlp = std::make_shared<ReciprocalNlp>();
    nlp->with_hessian = false;
    Problem problem(nlp);
    SqpSolver solver = sqp(SqpHessianMode::kLbfgsDamped);
    SqpResult r;
    ASSERT_NO_THROW(r = solver.solve(problem, Vec{{3.0, 1.5}}));
    EXPECT_EQ(r.status, SolveStatus::kOptimal);
    EXPECT_NEAR(r.f, 4.0, 1e-6);
    EXPECT_EQ(nlp->hessians, 0);
}

// ---------------------------------------------------------------------------
// A Hessian undefined where restoration starts
// ---------------------------------------------------------------------------

TEST(DeclaredPatterns, AHessianUndefinedWhereRestorationStartsEndsTheSolveWithAStatus) {
    auto nlp = std::make_shared<RestoringNlp>();
    Problem problem(nlp);
    SqpSolver solver = sqp(SqpHessianMode::kExact);
    SqpResult r;
    ASSERT_NO_THROW(r = solver.solve(problem, RestoringNlp::start()));
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_GE(r.evaluation_errors.count, 1);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(nlp->hessians, r.counters.diagnostics.eval_hess_calls);
}

TEST(DeclaredPatterns, TheQuasiNewtonModeNeverCallsTheHessianNotEvenInRestoration) {
    auto nlp = std::make_shared<RestoringNlp>();
    Problem problem(nlp);
    SqpSolver solver = sqp(SqpHessianMode::kLbfgsDamped);
    SqpResult r;
    ASSERT_NO_THROW(r = solver.solve(problem, RestoringNlp::start()));
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_NE(r.status, SolveStatus::kOptimal);
    EXPECT_EQ(nlp->hessians, 0);
}

// ---------------------------------------------------------------------------
// The layouts, the wrappers and the patterns themselves
// ---------------------------------------------------------------------------

TEST(DeclaredPatterns, LayingAnNlpEvaluatesNothing) {
    auto nlp = std::make_shared<UntidyNlp>();
    const NlpProblemModel model(nlp);
    expect_layout_evaluates_nothing(model, *nlp);
    EXPECT_NE(hven::detail::make_nlp_program(nlp), nullptr);
    EXPECT_EQ(nlp->calls(), 0);
}

TEST(DeclaredPatterns, DuplicateAndZeroEntriesAreLaidAsTheyAreEvaluated) {
    auto nlp = std::make_shared<UntidyNlp>();
    const NlpProblemModel model(nlp);
    const Vec x{{0.3, -0.4, 0.7}};
    expect_declared_is_evaluated(model, x);
    SpMatRM je, ji, h;
    ASSERT_TRUE(model.declared_patterns(je, ji, h));
    // One stored entry for a coordinate named twice, and one for the zero-valued coordinate.
    EXPECT_EQ(coordinates(ji), (Coordinates{{0, 0}, {0, 2}}));
    EXPECT_EQ(coordinates(h), (Coordinates{{0, 0}, {1, 1}, {1, 2}, {2, 2}}));

    // min 0.5 |x|^2, x1 = 1 - x0, x2 = x0: x0 = 1/3.
    Problem problem(nlp);
    IpmOptions options;
    options.common.verbosity = Verbosity::kSilent;
    IpmSolver ipm(options);
    SqpSolver exact = sqp(SqpHessianMode::kExact);
    const IpmResult ri = ipm.solve(problem, x);
    const SqpResult rs = exact.solve(problem, x);
    EXPECT_EQ(ri.status, SolveStatus::kOptimal);
    EXPECT_EQ(rs.status, SolveStatus::kOptimal);
    EXPECT_NEAR(ri.x[0], 1.0 / 3.0, 1e-6);
    EXPECT_NEAR(rs.x[0], 1.0 / 3.0, 1e-6);
}

TEST(DeclaredPatterns, TheWrappersForwardAndTransformTheDeclaredPatterns) {
    auto nlp = std::make_shared<UntidyNlp>();
    const NlpProblemModel model(nlp);
    const Vec x{{0.3, -0.4, 0.7}};
    {
        SCOPED_TRACE("column scaling");
        const hven::detail::ColumnScaledModel scaled(model, Vec{{2.0, 0.5, 4.0}});
        expect_layout_evaluates_nothing(scaled, *nlp);
        expect_declared_is_evaluated(scaled, x);
    }
    {
        SCOPED_TRACE("equality subset");
        const hven::detail::EqualityRowSubsetModel subset(model, {1});
        expect_layout_evaluates_nothing(subset, *nlp);
        expect_declared_is_evaluated(subset, x);
    }
    {
        SCOPED_TRACE("feasible-point witness");
        const hven::detail::FeasiblePointWitness witness(model, model.lower(), model.upper(),
                                                         nullptr, 1e-6);
        expect_layout_evaluates_nothing(witness, *nlp);
        expect_declared_is_evaluated(witness, x);
    }
    struct Case {
        const char *what;
        double proximity;
        bool regularized;
    };
    for (const Case &c :
         {Case{"restoration", 0.0, false}, Case{"restoration with a proximity term", 0.5, false},
          Case{"regularized restoration", 0.0, true}}) {
        SCOPED_TRACE(c.what);
        const hven::detail::NlpEval at_x = hven::detail::eval_nlp(model, x);
        const hven::detail::RestorationModel phase(model, x, at_x, x, c.proximity, c.regularized);
        expect_layout_evaluates_nothing(phase, *nlp);
        EXPECT_EQ(phase.curvature_residual_evals(), 0);
        expect_declared_is_evaluated(phase, phase.start_point());
    }
}

TEST(DeclaredPatterns, AModelWithoutADeclarationIsEvaluatedAtItsStartPoint) {
    const UndeclaredModel model;
    const hven::detail::ColumnScaledModel scaled(model, Vec::Constant(1, 2.0));
    const hven::detail::EqualityRowSubsetModel subset(model, {0});
    const hven::detail::FeasiblePointWitness witness(model, model.lower(), model.upper(), nullptr,
                                                     1e-6);
    const Vec x = model.start_point();
    const hven::detail::RestorationModel phase(model, x, hven::detail::eval_nlp(model, x));
    SpMatRM je, ji, h;
    for (const NlpModel *m :
         {static_cast<const NlpModel *>(&model), static_cast<const NlpModel *>(&scaled),
          static_cast<const NlpModel *>(&subset), static_cast<const NlpModel *>(&witness),
          static_cast<const NlpModel *>(&phase)}) {
        EXPECT_FALSE(m->declared_patterns(je, ji, h));
        model.hessians = model.jacobians = 0;
        const hven::detail::NlpModelAssembly laid(
            std::shared_ptr<const NlpModel>(std::shared_ptr<void>(), m));
        EXPECT_EQ(model.hessians, 1);
        EXPECT_EQ(model.jacobians, 1);
    }
}
