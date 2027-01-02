// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A model with one value that is NaN or infinite, at each entry of each quantity in turn: neither
// engine may end with a word about the point (optimal, acceptable) or about the problem
// (infeasible). The fault holds at every point but the start, which stays clean when it is asked
// again. The engines screen what a model returns, so this says nothing about a NaN that their own
// arithmetic makes from finite values; the tests of the measures themselves do (test_inf_norm.cpp,
// test_ssn_engine.cpp, test_walk_engine.cpp, test_step_residual_test.cpp).

#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <fmt/format.h>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>

namespace {

enum class Part { kObjective, kGradient, kRows, kJacobian, kHessian };

constexpr int kVars = 5;
constexpr int kRowCount = 5;
constexpr int kEqualities = 2;
constexpr int kNoEntry = -1; // no fault

int entries(Part p) {
    switch (p) {
    case Part::kObjective:
        return 1;
    case Part::kGradient:
    case Part::kHessian:
        return kVars;
    case Part::kRows:
        return kRowCount;
    case Part::kJacobian:
        return 2 * kRowCount;
    }
    return 0;
}

// min sum (x_i - 2)^2 + x_i^4 / 10 under five rows x_i + x_{i+1}^2 / 4 (indices modulo 5): the
// first two equal 1, the others at most 1. No two rows have the same variables, and
// x = (3/4, 1, 0, 0, 0) meets the three inequalities strictly. Five entries: one more than a packet
// of 2 or 4.
class OneBadEntry final : public hven::Nlp {
  public:
    OneBadEntry(Part part, int entry, double value) : part_(part), entry_(entry), value_(value) {}

    mutable int fired = 0;

    hven::NlpDimensions dimensions() const override {
        return {kVars, kRowCount, 2 * kRowCount, kVars};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        constexpr double kInf = std::numeric_limits<double>::infinity();
        xl.setConstant(-10.0);
        xu.setConstant(10.0);
        gl.setConstant(-kInf);
        gl.head(kEqualities).setOnes();
        gu.setOnes();
    }
    double eval_f(hven::ConstVecRef x) const override {
        const double f = (x.array() - 2.0).square().sum() + 0.1 * x.array().pow(4).sum();
        return bad(Part::kObjective, x) ? value_ : f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g = 2.0 * (x.array() - 2.0) + 0.4 * x.array().cube();
        spoil(Part::kGradient, x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        for (int r = 0; r < kRowCount; ++r) {
            g[r] = x[r % kVars] + 0.25 * x[(r + 1) % kVars] * x[(r + 1) % kVars];
        }
        spoil(Part::kRows, x, g);
    }
    void jacobian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        for (int r = 0; r < kRowCount; ++r) {
            rows[2 * r] = rows[2 * r + 1] = r;
            cols[2 * r] = r % kVars;
            cols[2 * r + 1] = (r + 1) % kVars;
        }
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        for (int r = 0; r < kRowCount; ++r) {
            v[2 * r] = 1.0;
            v[2 * r + 1] = 0.5 * x[(r + 1) % kVars];
        }
        spoil(Part::kJacobian, x, v);
    }
    void hessian_structure(hven::IndexVecRef rows, hven::IndexVecRef cols) const override {
        for (int i = 0; i < kVars; ++i) {
            rows[i] = cols[i] = i;
        }
    }
    void eval_hessian(hven::ConstVecRef x, double factor, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v = factor * (2.0 + 1.2 * x.array().square());
        for (int r = 0; r < kRowCount; ++r) {
            v[(r + 1) % kVars] += 0.5 * lambda[r];
        }
        spoil(Part::kHessian, x, v);
    }

    static Eigen::VectorXd start() { return Eigen::VectorXd::Constant(kVars, 0.5); }

  private:
    bool bad(Part p, hven::ConstVecRef x) const {
        const bool hit = entry_ != kNoEntry && p == part_ && x != start();
        fired += hit ? 1 : 0;
        return hit;
    }
    void spoil(Part p, hven::ConstVecRef x, hven::VecRef v) const {
        if (bad(p, x)) {
            v[entry_] = value_;
        }
    }

    Part part_;
    int entry_;
    double value_;
};

template <class Solver, class Options>
hven::SolveResult solve(const std::shared_ptr<OneBadEntry> &nlp) {
    Options options;
    options.common.verbosity = hven::Verbosity::kSilent;
    hven::Problem problem(nlp);
    Solver solver(options);
    return solver.solve(problem, OneBadEntry::start());
}

void expect_no_word(const hven::SolveResult &r) {
    EXPECT_NE(r.status, hven::SolveStatus::kOptimal) << r.message;
    EXPECT_NE(r.status, hven::SolveStatus::kAcceptable) << r.message;
    EXPECT_NE(r.status, hven::SolveStatus::kInfeasible) << r.message;
}

TEST(NonFinitePositions, TheProblemWithoutAFaultIsSolved) {
    for (const bool ipm : {true, false}) {
        auto nlp = std::make_shared<OneBadEntry>(Part::kObjective, kNoEntry, 0.0);
        const hven::SolveResult r = ipm ? solve<hven::IpmSolver, hven::IpmOptions>(nlp)
                                        : solve<hven::SqpSolver, hven::SqpOptions>(nlp);
        EXPECT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    }
}

TEST(NonFinitePositions, NoEngineGivesAWordWhereAnyOneEntryIsNotFinite) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (const Part part :
         {Part::kObjective, Part::kGradient, Part::kRows, Part::kJacobian, Part::kHessian}) {
        for (int entry = 0; entry < entries(part); ++entry) {
            for (const double value : {std::numeric_limits<double>::quiet_NaN(), kInf, -kInf}) {
                SCOPED_TRACE(
                    fmt::format("part {} entry {} value {}", static_cast<int>(part), entry, value));
                auto for_ipm = std::make_shared<OneBadEntry>(part, entry, value);
                expect_no_word(solve<hven::IpmSolver, hven::IpmOptions>(for_ipm));
                EXPECT_GT(for_ipm->fired, 0);
                auto for_sqp = std::make_shared<OneBadEntry>(part, entry, value);
                expect_no_word(solve<hven::SqpSolver, hven::SqpOptions>(for_sqp));
                EXPECT_GT(for_sqp->fired, 0);
            }
        }
    }
}

} // namespace
