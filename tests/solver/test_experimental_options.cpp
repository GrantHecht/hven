// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExperimentalOptions against the PRODUCTION registry (empty at this step: no live key, no
// tombstone). What the production registry can reach is tested here: the unknown-name refusal on
// every by-name entry point and every engine, the container's value semantics, the dump and info
// rows of an empty container, and the stable layout. The refusal paths that need a live or a
// removed key (removed, retyped, wrong type, out of range, wrong engine) run in
// hven_solver_seam_tests against the HVEN_TESTING probe rows
// (seam/test_experimental_registry_seams.cpp).

#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include <hven/experimental/options.h>
#include <hven/hven.h>

namespace {

using hven::ExperimentalKeyState;
using hven::ExperimentalOptions;
using hven::ExperimentalValue;

// The message names the key and points at the reference.
void expect_unknown(const std::function<void()> &call, const std::string &name) {
    try {
        call();
        ADD_FAILURE() << "no throw for " << name;
    } catch (const std::invalid_argument &e) {
        const std::string what = e.what();
        EXPECT_NE(what.find("'" + name + "'"), std::string::npos) << what;
        EXPECT_NE(what.find("is not known to hven"), std::string::npos) << what;
        EXPECT_NE(what.find("Experimental options"), std::string::npos) << what;
    }
}

TEST(ExperimentalOptions, AnUnknownNameIsRefusedByEveryByNameEntryPoint) {
    ExperimentalOptions o;
    const std::string k = "qp.no_such_key";
    expect_unknown([&] { o.set(k, "true"); }, k);
    expect_unknown([&] { o.set(k, std::string_view("1")); }, k);
    expect_unknown([&] { o.set(k, ExperimentalValue{true}); }, k);
    expect_unknown([&] { (void)o.get(k); }, k);
    expect_unknown([&] { (void)o.is_set(k); }, k);
    expect_unknown([&] { o.reset(k); }, k);
    EXPECT_TRUE(o.empty()) << "a refused set stores nothing";
}

TEST(ExperimentalOptions, KeyStateOfAnUnknownNameIsUnknown) {
    EXPECT_EQ(hven::experimental_key_state("qp.no_such_key"), ExperimentalKeyState::kUnknown);
    EXPECT_EQ(hven::experimental_key_state(""), ExperimentalKeyState::kUnknown);
}

// A typed call carrying an id this library does not know (an object built against a LATER
// release's header, or a hand-made key) is refused by id.
struct ForeignKey {
    using value_type = bool;
    static constexpr std::uint32_t id = 4000000000u;
    static constexpr std::string_view name = "qp.foreign";
};

TEST(ExperimentalOptions, ATypedCallWithAnUnknownIdIsRefused) {
    static_assert(hven::ExperimentalOptionKey<ForeignKey>);
    ExperimentalOptions o;
    EXPECT_THROW(o.set<ForeignKey>(true), std::invalid_argument);
    EXPECT_THROW((void)o.get<ForeignKey>(), std::invalid_argument);
    EXPECT_THROW((void)o.is_set<ForeignKey>(), std::invalid_argument);
    EXPECT_THROW(o.reset<ForeignKey>(), std::invalid_argument);
    try {
        o.set<ForeignKey>(true);
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("id 4000000000"), std::string::npos) << e.what();
    }
}

TEST(ExperimentalOptions, AnEmptyContainerHasValueSemantics) {
    ExperimentalOptions a;
    EXPECT_TRUE(a.empty());
    EXPECT_TRUE(a.entries().empty());
    ExperimentalOptions b = a;
    EXPECT_EQ(a, b);
    ExperimentalOptions c = std::move(b);
    EXPECT_EQ(a, c);
    c.clear();
    EXPECT_TRUE(c.empty());
    static_assert(std::is_nothrow_move_assignable_v<ExperimentalOptions>);
    static_assert(std::is_nothrow_move_constructible_v<ExperimentalOptions>);
}

TEST(ExperimentalOptions, TheDefaultOptionsDumpPrintsNoExperimentalLine) {
    std::ostringstream ipm, sqp;
    hven::dump_options(hven::IpmOptions{}, ipm);
    hven::dump_options(hven::SqpOptions{}, sqp);
    EXPECT_EQ(ipm.str().find("experimental"), std::string::npos);
    EXPECT_EQ(sqp.str().find("experimental"), std::string::npos);
}

TEST(ExperimentalOptions, TheExperimentalInfoRowsAndTheTombstonesAreTheRegistrys) {
    std::vector<std::string> ipm_exp, sqp_exp;
    for (const auto *rows : {&hven::ipm_option_info(), &hven::sqp_option_info()}) {
        for (const hven::OptionInfo &r : *rows) {
            EXPECT_NE(r.name, "experimental") << "the container row is not an info row";
            if (r.tier != hven::OptionTier::kExperimental) {
                EXPECT_TRUE(r.since.empty()) << r.name;
                continue;
            }
            // The 0.2.3 and 0.2.5 additions are listed separately from the older keys.
            const bool since_021 = r.name.rfind("experimental.ipm.", 0) == 0 ||
                                   r.name == "experimental.sqp.trust_region_shrink_to_step" ||
                                   r.name == "experimental.qp.restore_face_before_pricing";
            const bool since_023 = r.name == "experimental.ipm.violation_limit_factor" ||
                                   r.name == "experimental.sqp.certify_second_order" ||
                                   r.name == "experimental.sqp.relative_optimality_test" ||
                                   r.name == "experimental.sqp.active_set_kernel";
            const bool since_024 = r.name == "experimental.sqp.first_violation_limit" ||
                                   r.name == "experimental.sqp.estimate_initial_multipliers";
            if (since_024)
                EXPECT_EQ(r.since, "0.2.5") << r.name;
            else
                EXPECT_EQ(r.since, since_023 ? "0.2.3" : since_021 ? "0.2.1" : "0.2.0") << r.name;
            (rows == &hven::ipm_option_info() ? ipm_exp : sqp_exp).push_back(r.name);
        }
    }
    EXPECT_EQ(
        ipm_exp,
        (std::vector<std::string>{
            "experimental.ipm.line_search_alpha_min",
            "experimental.ipm.acceptance_reset_on_free_mu",
            "experimental.ipm.perturbed_pivot_curvature_test",
            "experimental.ipm.barrier_model_slope", "experimental.ipm.unit_multiplier_start",
            "experimental.ipm.free_mu_sigma_min", "experimental.ipm.slack_multiplier_clamp",
            "experimental.ipm.primal_divergence_test",
            "experimental.ipm.undamped_bound_multiplier_step", "experimental.ipm.slack_reset_rule",
            "experimental.ipm.monotone_barrier", "experimental.ipm.published_inertia_correction",
            "experimental.ipm.relax_inequality_rows", "experimental.ipm.gradient_scaling",
            "experimental.ipm.published_multiplier_estimate", "experimental.ipm.step_residual_test",
            "experimental.ipm.filter_augment_above_theta_min",
            "experimental.ipm.violation_limit_factor"}));
    EXPECT_EQ(sqp_exp, (std::vector<std::string>{"experimental.qp.stationarity_witness_reading",
                                                 "experimental.qp.converged_refinement",
                                                 "experimental.qp.strict_row_certificate",
                                                 "experimental.sqp.trust_region_shrink_to_step",
                                                 "experimental.qp.restore_face_before_pricing",
                                                 "experimental.sqp.certify_second_order",
                                                 "experimental.sqp.relative_optimality_test",
                                                 "experimental.sqp.active_set_kernel",
                                                 "experimental.sqp.first_violation_limit",
                                                 "experimental.sqp.estimate_initial_multipliers"}));
    std::vector<std::string> removed;
    for (const hven::RemovedExperimentalOption &r : hven::removed_experimental_options()) {
        removed.push_back(std::to_string(r.id) + " " + r.name + " " + r.kind + " " + r.removed_in);
        hven::SqpOptions o;
        try {
            o.experimental.set(r.name, "true");
            ADD_FAILURE() << r.name << " can still be set";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find(r.name), std::string::npos) << e.what();
            EXPECT_NE(std::string(e.what()).find(r.replacement), std::string::npos) << e.what();
        }
    }
    EXPECT_EQ(removed, (std::vector<std::string>{"4 sqp.restoration_slack_reset removed 0.2.3",
                                                 "5 sqp.restoration_proximity removed 0.2.3",
                                                 "6 sqp.row_scaling_power_of_two removed 0.2.3",
                                                 "19 sqp.trust_region_reset removed 0.2.3"}));
    EXPECT_TRUE(hven::removed_experimental_counters().empty());
}

TEST(ExperimentalOptions, AnSqpKeyRefusesInTheInteriorPointOptions) {
    // SQP-scoped: each key refuses in an IpmOptions at validate().
    for (const char *name : {"sqp.trust_region_shrink_to_step", "sqp.certify_second_order",
                             "sqp.relative_optimality_test", "sqp.active_set_kernel"}) {
        hven::IpmOptions ipm;
        ipm.experimental.set(name, "true");
        try {
            hven::validate(ipm);
            ADD_FAILURE() << name << " was accepted by IpmOptions";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("applies to SqpSolver only"), std::string::npos)
                << e.what();
        }
    }
}

TEST(ExperimentalOptions, TheIpmViolationLimitFactorIsRefusedBySqp) {
    hven::SqpOptions opts;
    opts.experimental.set<hven::experimental::IpmViolationLimitFactor>(1.0);
    EXPECT_THROW(hven::validate(opts), std::invalid_argument);
}

TEST(ExperimentalOptions, DefaultOptionsValidateWithAnEmptyContainer) {
    EXPECT_NO_THROW(hven::validate(hven::IpmOptions{}));
    EXPECT_NO_THROW(hven::validate(hven::SqpOptions{}));
}

// The container is the stable layout: one std::vector of entries (Linux x86-64, observed).
#if defined(__linux__) && defined(__x86_64__)
static_assert(sizeof(ExperimentalOptions) == 24, "ExperimentalOptions' layout moved");
#endif

} // namespace
