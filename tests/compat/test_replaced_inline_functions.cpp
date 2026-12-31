// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// hven's own answers do not depend on the program's copies of its inline functions. This program
// contains wrong copies of materialized_bound_digest and counter_absent_at_pos_inf
// (replaced_inline_functions.cpp); the keys, the warm-start check, the counter dump and the trace
// must be right all the same. BoundDigestFiniteMath checks the library's digest compiled with
// finite-math-only (bound_digest_finite_math.cpp).
//
// The tests can see a call of the wrong copy only where the library's compiler did not inline the
// header's function.

#include <cstdint>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/model/nlp_model_assembly.h>
#include <hven/detail/model/nlp_problem_model.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/hven.h>
#include <hven/model/structure_identity.h>
#include <hven/trace/json_lines_trace_sink.h>

extern std::uint64_t (*const replaced_bound_digest)(const hven::AssemblyDeclaration &);
extern bool (*const replaced_counter_absent)(double);

namespace hven::detail {
std::uint64_t finite_math_bound_digest(const AssemblyDeclaration &declaration);
}

namespace {

using hven::AssemblyDeclaration;
using hven::ConstVecRef;
using hven::Index;
using hven::kInfinity;
using hven::MatRef;
using hven::Vec;
using hven::VecRef;

struct Term {
    double target;
    static constexpr Index kInputs = 1;
    double value(ConstVecRef v) const { return (v[0] - target) * (v[0] - target); }
    void gradient(ConstVecRef v, VecRef g) const { g[0] = 2.0 * (v[0] - target); }
    void hessian(ConstVecRef, MatRef H) const { H(0, 0) = 2.0; }
};

// min (x0 - 3)^2 + (x1 + 1)^2 + (x2 - 2)^2 with bounds on x0.
AssemblyDeclaration declared(double lower, double upper) {
    AssemblyDeclaration d(3);
    const double targets[] = {3.0, -1.0, 2.0};
    for (int i = 0; i < 3; ++i) {
        d.add_objective(Term{targets[i]}, Eigen::MatrixXi::Constant(1, 1, i));
    }
    d.set_bounds(0, lower, upper);
    return d;
}

// The digest written out: per variable its index, then 1 (finite lower side) + 2 (finite upper
// side)
// + 4 (equal sides).
std::uint64_t expected(const std::vector<int> &structures) {
    hven::Fnv1a hash;
    for (std::size_t i = 0; i < structures.size(); ++i) {
        hash.feed_index(static_cast<std::int64_t>(i));
        hash.feed_index(structures[i]);
    }
    return hash.value();
}

// min x^2 over a box of one variable, without a Hessian.
class Box : public hven::Nlp {
  public:
    Box(double lower, double upper) : lower_(lower), upper_(upper) {}
    hven::NlpDimensions dimensions() const override { return {.n = 1}; }
    void bounds(VecRef x_lower, VecRef x_upper, VecRef, VecRef) const override {
        x_lower[0] = lower_;
        x_upper[0] = upper_;
    }
    double eval_f(ConstVecRef x) const override { return x[0] * x[0]; }
    void eval_grad_f(ConstVecRef x, VecRef grad) const override { grad[0] = 2.0 * x[0]; }
    bool has_hessian() const override { return false; }

  private:
    double lower_;
    double upper_;
};

TEST(ReplacedInlineFunctions, TheCopiesAreWrong) {
    EXPECT_EQ(replaced_bound_digest(declared(0.0, kInfinity)), 42U);
    EXPECT_TRUE(replaced_counter_absent(0.5));
}

TEST(ReplacedInlineFunctions, DeclarationKeyIsRight) {
    EXPECT_EQ(hven::declaration_key(declared(0.0, kInfinity)).bound_digest, expected({1, 0, 0}));
    EXPECT_EQ(hven::declaration_key(declared(-kInfinity, 5.0)).bound_digest, expected({2, 0, 0}));
    EXPECT_EQ(hven::declaration_key(declared(0.0, 5.0)).bound_digest, expected({3, 0, 0}));
}

TEST(ReplacedInlineFunctions, InteriorPointStructureKeyIsRight) {
    hven::detail::NonLinearProgram program(1);
    program.adopt_declaration(declared(-kInfinity, 5.0));
    EXPECT_EQ(program.model_structure_key().bound_digest, expected({2, 0, 0}));
}

TEST(ReplacedInlineFunctions, SqpStructureKeyIsRight) {
    const hven::detail::NlpModelAssembly assembly(
        std::make_shared<hven::detail::NlpProblemModel>(std::make_shared<Box>(-kInfinity, 5.0)));
    EXPECT_EQ(assembly.model_structure_key().bound_digest, expected({2}));
}

TEST(ReplacedInlineFunctions, WarmStartOfOtherSidesIsRefused) {
    const Vec start = Vec::Constant(3, 0.5);
    hven::Problem saved_from(declared(0.0, kInfinity));
    const hven::IpmResult first = hven::IpmSolver{}.solve(saved_from, start);
    ASSERT_EQ(first.status, hven::SolveStatus::kOptimal);

    hven::Problem same(declared(0.0, kInfinity));
    EXPECT_EQ(hven::IpmSolver{}.solve(same, start, first.warm_start).status,
              hven::SolveStatus::kOptimal);
    hven::Problem other_side(declared(-kInfinity, 5.0));
    EXPECT_THROW(hven::IpmSolver{}.solve(other_side, start, first.warm_start),
                 std::invalid_argument);
    hven::Problem no_side(declared(-kInfinity, kInfinity));
    EXPECT_THROW(hven::IpmSolver{}.solve(no_side, start, first.warm_start), std::invalid_argument);
}

TEST(ReplacedInlineFunctions, MeasuredCountersAreNotReportedAbsent) {
    hven::SqpResult result;
    hven::IpqpCounters &ipqp = result.counters.diagnostics.ipqp;
    ipqp.ipqp_alpha_p_min = 0.5;
    ipqp.ipqp_alpha_d_min = kInfinity;

    std::ostringstream dump;
    hven::dump_counters(result, dump);
    EXPECT_NE(dump.str().find("ipqp_alpha_p_min = 0.5\n"), std::string::npos);
    EXPECT_NE(dump.str().find("ipqp_alpha_d_min = null\n"), std::string::npos);

    hven::SolveEndTraceEvent event;
    event.engine = hven::TraceEngine::kSqp;
    event.sqp.emplace();
    event.sqp->counters = &result.counters;
    std::ostringstream trace;
    hven::JsonLinesTraceSink sink(trace);
    sink.on_solve_end(event);
    EXPECT_NE(trace.str().find("\"ipqp_alpha_p_min\":0.5,"), std::string::npos);
    EXPECT_NE(trace.str().find("\"ipqp_alpha_d_min\":null,"), std::string::npos);
}

TEST(BoundDigestFiniteMath, InfiniteSidesAreNotTakenForFiniteOnes) {
    const double largest = std::numeric_limits<double>::max();
    const double tiny = std::numeric_limits<double>::denorm_min();
    const struct {
        double lower;
        double upper;
        int structure;
    } cases[] = {
        {-kInfinity, kInfinity, 0}, {0.0, kInfinity, 1}, {-kInfinity, 5.0, 2}, {0.0, 5.0, 3},
        {-largest, largest, 3},     {0.0, tiny, 3},      {2.0, 2.0, 7},        {-0.0, 0.0, 7},
        {kInfinity, kInfinity, 4}};
    for (const auto &c : cases) {
        EXPECT_EQ(hven::detail::finite_math_bound_digest(declared(c.lower, c.upper)),
                  expected({c.structure, 0, 0}))
            << c.lower << " <= x <= " << c.upper;
    }
}

} // namespace
