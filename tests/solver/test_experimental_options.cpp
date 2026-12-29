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
            // 0.2.1 added the interior-point engine's keys and three SQP-scope keys, 0.2.3 one.
            const bool since_021 = r.name.rfind("experimental.ipm.", 0) == 0 ||
                                   r.name == "experimental.sqp.trust_region_shrink_to_step" ||
                                   r.name == "experimental.qp.restore_face_before_pricing";
            const bool since_023 = r.name == "experimental.sqp.certify_second_order";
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
            "experimental.ipm.filter_augment_above_theta_min"}));
    EXPECT_EQ(sqp_exp, (std::vector<std::string>{"experimental.qp.stationarity_witness_reading",
                                                 "experimental.qp.converged_refinement",
                                                 "experimental.qp.strict_row_certificate",
                                                 "experimental.sqp.restoration_slack_reset",
                                                 "experimental.sqp.restoration_proximity",
                                                 "experimental.sqp.row_scaling_power_of_two",
                                                 "experimental.sqp.trust_region_shrink_to_step",
                                                 "experimental.qp.restore_face_before_pricing",
                                                 "experimental.sqp.certify_second_order"}));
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
    EXPECT_EQ(removed, (std::vector<std::string>{"19 sqp.trust_region_reset removed 0.2.3"}));
    EXPECT_TRUE(hven::removed_experimental_counters().empty());
}

// Step 9d: the three SQP-layer keys (the former SqpAdvancedOptions::restoration_slack_reset,
// ::restoration_proximity and SqpOptions::row_scaling_power_of_two) default to the fields' old
// values, refuse an out-of-range value at `set` (typed and by name), are SQP-scoped, and the
// proximity keeps its cross-field rule against kLbfgsDamped in validate().
TEST(ExperimentalOptions, TheSqpKeysDefaultOffRefuseOutOfRangeAndAreSqpScoped) {
    using hven::experimental::SqpRestorationProximity;
    using hven::experimental::SqpRestorationSlackReset;
    using hven::experimental::SqpRowScalingPowerOfTwo;
    hven::SqpOptions o;
    EXPECT_FALSE(o.experimental.get<SqpRestorationSlackReset>());
    EXPECT_EQ(o.experimental.get<SqpRestorationProximity>(), 0.0);
    EXPECT_FALSE(o.experimental.get<SqpRowScalingPowerOfTwo>());
    for (const double bad : {-1.0, std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity()}) {
        try {
            o.experimental.set<SqpRestorationProximity>(bad);
            ADD_FAILURE() << "set accepted " << bad;
        } catch (const std::invalid_argument &e) {
            const std::string what = e.what();
            EXPECT_NE(what.find("experimental option 'sqp.restoration_proximity'"),
                      std::string::npos)
                << what;
            EXPECT_NE(what.find("must be finite, >= 0"), std::string::npos) << what;
        }
    }
    EXPECT_THROW(o.experimental.set("sqp.restoration_proximity", "-0.5"), std::invalid_argument);
    EXPECT_FALSE(o.experimental.is_set<SqpRestorationProximity>()) << "nothing ill-formed stored";
    o.experimental.set<SqpRestorationProximity>(0.25).set<SqpRestorationSlackReset>(true).set(
        "sqp.row_scaling_power_of_two", "true");
    EXPECT_NO_THROW(hven::validate(o));
    // The cross-field rule: a positive weight under the quasi-Newton curvature source refuses.
    o.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    try {
        hven::validate(o);
        ADD_FAILURE() << "kLbfgsDamped with sqp.restoration_proximity > 0 was accepted";
    } catch (const std::invalid_argument &e) {
        EXPECT_NE(std::string(e.what()).find("'sqp.restoration_proximity' (0.25) > 0"),
                  std::string::npos)
            << e.what();
    }
    o.experimental.set<SqpRestorationProximity>(0.0);
    EXPECT_NO_THROW(hven::validate(o)) << "0 is the term's OFF state";
    // SQP-scoped: each key refuses in an IpmOptions at validate().
    for (const char *name : {"sqp.restoration_slack_reset", "sqp.restoration_proximity",
                             "sqp.row_scaling_power_of_two", "sqp.trust_region_shrink_to_step"}) {
        hven::IpmOptions ipm;
        ipm.experimental.set(
            name,
            std::string_view(std::string(name) == "sqp.restoration_proximity" ? "0.5" : "true"));
        try {
            hven::validate(ipm);
            ADD_FAILURE() << name << " was accepted by IpmOptions";
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("applies to SqpSolver only"), std::string::npos)
                << e.what();
        }
    }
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
