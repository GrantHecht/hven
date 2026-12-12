// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// ExperimentalOptions against the PRODUCTION registry (empty at this step: no live key, no
// tombstone). What the production registry can reach is tested here: the unknown-name refusal on
// every by-name entry point and every engine, the container's value semantics, the dump and info
// rows of an empty container, and the stable layout. The refusal paths that need a live or a
// removed key (removed, retyped, wrong type, out of range, wrong engine) run in
// hven_solver_seam_tests against the HVEN_TESTING probe rows
// (seam/test_experimental_registry_seams.cpp).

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

TEST(ExperimentalOptions, TheExperimentalInfoRowsAreTheRegistrysAndNoTombstoneExists) {
    std::vector<std::string> ipm_exp, sqp_exp;
    for (const auto *rows : {&hven::ipm_option_info(), &hven::sqp_option_info()}) {
        for (const hven::OptionInfo &r : *rows) {
            EXPECT_NE(r.name, "experimental") << "the container row is not an info row";
            if (r.tier != hven::OptionTier::kExperimental) {
                EXPECT_TRUE(r.since.empty()) << r.name;
                continue;
            }
            EXPECT_EQ(r.since, "0.2.0") << r.name;
            (rows == &hven::ipm_option_info() ? ipm_exp : sqp_exp).push_back(r.name);
        }
    }
    EXPECT_TRUE(ipm_exp.empty());
    EXPECT_EQ(sqp_exp, (std::vector<std::string>{"experimental.qp.stationarity_witness_reading",
                                                 "experimental.qp.converged_refinement",
                                                 "experimental.qp.strict_row_certificate"}));
    EXPECT_TRUE(hven::removed_experimental_options().empty());
    EXPECT_TRUE(hven::removed_experimental_counters().empty());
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
