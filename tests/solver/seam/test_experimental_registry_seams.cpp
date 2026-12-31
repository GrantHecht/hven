// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE REGISTRY PROBE (docs/testing.md): under HVEN_TESTING the library's experimental registry
// gains test-only rows (detail/core/experimental_registry.h, HVEN_DETAIL_EXPERIMENTAL_TEST_*),
// compiled only into this executable's recompile of the library. They make every refusal path
// of ExperimentalOptions reachable before any production key exists, and prove that an ADDITION
// moves nothing stable: the option sizes equal the production literals and the default dumps
// equal the production fixtures byte for byte.
//
// The rows describe a LATER release: `test.probe_default` (bool, default true),
// `test.probe_retyped` retyped bool -> double (old id tombstoned kRetyped), `test.probe_removed`
// tombstoned kRemoved, `test.probe_integer` (Index, >= 1), `test.probe_double` (unbounded double),
// and `test.probe` (bool). The tags below are declared with the production tag macro, as an old or
// a new consumer's header would.

#include <cmath>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <gtest/gtest.h>

#include <hven/detail/core/experimental_counter_registry.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/experimental/counters.h>
#include <hven/experimental/options.h>
#include <hven/hven.h>

#include "model/support/hs071_problem.h"

#ifndef HVEN_TESTING
#error "the registry probe needs the HVEN_TESTING recompile of the library"
#endif

namespace probe {
// The "new header": the live keys.
HVEN_DETAIL_EXPERIMENTAL_TAG(TestProbe, 4294967295u, "test.probe", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeDefault, 4294967280u, "test.probe_default", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRetypedV2, 4294967282u, "test.probe_retyped", double)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeInteger, 4294967284u, "test.probe_integer", hven::Index)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeDouble, 4294967285u, "test.probe_double", double)
HVEN_DETAIL_EXPERIMENTAL_TAG(QpProbeCounting, 4294967288u, "qp.test_probe_counting", bool)
// The "old header": keys the library has since retyped or removed.
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRetyped, 4294967281u, "test.probe_retyped", bool)
HVEN_DETAIL_EXPERIMENTAL_TAG(ProbeRemoved, 4294967283u, "test.probe_removed", bool)
} // namespace probe

namespace {

using hven::ExperimentalKeyState;
using hven::ExperimentalOptions;
using hven::ExperimentalValue;

std::string refusal(const std::function<void()> &call) {
    try {
        call();
    } catch (const std::invalid_argument &e) {
        return e.what();
    }
    return "<no throw>";
}

bool has(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

// ---- live keys: typed and by-name access -------------------------------------------------------

TEST(ExperimentalRegistrySeam, TypedSetGetIsSetResetRoundTrip) {
    ExperimentalOptions o;
    EXPECT_FALSE(o.is_set<probe::TestProbe>());
    EXPECT_FALSE(o.get<probe::TestProbe>());
    o.set<probe::TestProbe>(true);
    EXPECT_TRUE(o.is_set<probe::TestProbe>());
    EXPECT_TRUE(o.get<probe::TestProbe>());
    EXPECT_EQ(o.get("test.probe"), "true");
    o.reset<probe::TestProbe>();
    EXPECT_FALSE(o.is_set<probe::TestProbe>());
    EXPECT_TRUE(o.empty());
}

TEST(ExperimentalRegistrySeam, AnUnsetKeyReadsTheLibrarysDefault) {
    // The tag carries no default: the library supplies it (true for probe_default).
    const ExperimentalOptions o;
    EXPECT_TRUE(o.get<probe::ProbeDefault>());
    EXPECT_EQ(o.get("test.probe_default"), "true");
    EXPECT_EQ(o.get("test.probe_integer"), "1");
    EXPECT_EQ(o.get("test.probe_retyped"), "0");
}

TEST(ExperimentalRegistrySeam, AnExplicitDefaultIsStoredAndPrinted) {
    hven::SqpOptions o;
    o.experimental.set<probe::ProbeDefault>(true);
    EXPECT_TRUE(o.experimental.is_set("test.probe_default"));
    std::ostringstream out;
    hven::dump_options(o, out);
    EXPECT_TRUE(has(out.str(), "experimental.test.probe_default = true\n")) << out.str();
}

TEST(ExperimentalRegistrySeam, ByNameRoundTripsInDumpSpelling) {
    ExperimentalOptions o;
    o.set("test.probe", "true").set("test.probe_retyped", "1e-06").set("test.probe_integer", "7");
    EXPECT_EQ(o.get("test.probe"), "true");
    EXPECT_EQ(o.get("test.probe_retyped"), "1e-06");
    EXPECT_EQ(o.get("test.probe_integer"), "7");
    EXPECT_DOUBLE_EQ(o.get<probe::ProbeRetypedV2>(), 1e-6);
    EXPECT_EQ(o.get<probe::ProbeInteger>(), 7);
    // entries(): ascending by id (probe_retyped 4294967282 < probe_integer < probe).
    const auto e = o.entries();
    ASSERT_EQ(e.size(), 3U);
    EXPECT_EQ(e[0].first, "test.probe_retyped");
    EXPECT_EQ(e[1].first, "test.probe_integer");
    EXPECT_EQ(e[2].first, "test.probe");
    // A dumped value replays: set from each entry's spelling, compare.
    ExperimentalOptions replay;
    for (const auto &[name, value] : e)
        replay.set(name, value);
    EXPECT_EQ(replay, o);
    // The key's range (finite, >= 0) refuses inf.
    EXPECT_THROW(o.set("test.probe_retyped", "inf"), std::invalid_argument);
}

TEST(ExperimentalRegistrySeam, DoublesAreReadAsStdFromCharsReadsThem) {
    ExperimentalOptions o;
    const std::pair<std::string, double> accepted[] = {
        {"0.5", 0.5},
        {"-0.25", -0.25},
        {"1e-3", 1e-3},
        {"1E3", 1E3},
        {".5", .5},
        {"5.", 5.},
        {"4.9406564584124654e-324", 4.9406564584124654e-324},
        {"1e-310", 1e-310},
        {"1.7976931348623157e308", 1.7976931348623157e308},
    };
    for (const auto &[text, expected] : accepted) {
        o.set("test.probe_double", text);
        EXPECT_EQ(o.get<probe::ProbeDouble>(), expected) << text;
    }
    for (const char *text : {"inf", "INF", "infinity", "-inf"}) {
        o.set("test.probe_double", text);
        EXPECT_TRUE(std::isinf(o.get<probe::ProbeDouble>())) << text;
        EXPECT_EQ(std::signbit(o.get<probe::ProbeDouble>()), text[0] == '-') << text;
    }

    const std::string refused[] = {
        "",
        " 1",
        "1 ",
        "+1",
        "0x1p3",
        "-0x1",
        "1,5",
        "1e",
        "1e400",
        "1e-400",
        "1.0f",
        std::string("1"
                    "\0"
                    "2",
                    3),
        "--1",
        "- 1",
    };
    for (const std::string &text : refused)
        EXPECT_THROW(o.set("test.probe_double", text), std::invalid_argument) << text;
}

TEST(ExperimentalRegistrySeam, ByNameTypedValueConversionRules) {
    ExperimentalOptions o;
    // An integer is accepted by a double key when it converts exactly.
    o.set("test.probe_retyped", ExperimentalValue{std::int64_t{3}});
    EXPECT_DOUBLE_EQ(o.get<probe::ProbeRetypedV2>(), 3.0);
    EXPECT_TRUE(has(refusal([&] {
                        o.set("test.probe_retyped",
                              ExperimentalValue{std::int64_t{9007199254740993}});
                    }),
                    "no exact double"));
    // A bool only by a bool key.
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe_retyped", ExperimentalValue{true}); }),
                    "takes a double"));
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe", ExperimentalValue{std::int64_t{1}}); }),
                    "takes a bool"));
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe_integer", ExperimentalValue{2.0}); }),
                    "takes an integer"));
    o.set("test.probe", ExperimentalValue{true});
    EXPECT_TRUE(o.get<probe::TestProbe>());
}

TEST(ExperimentalRegistrySeam, KeyStateTellsLiveRemovedAndUnknownApart) {
    EXPECT_EQ(hven::experimental_key_state("test.probe"), ExperimentalKeyState::kLive);
    EXPECT_EQ(hven::experimental_key_state("test.probe_retyped"), ExperimentalKeyState::kLive);
    EXPECT_EQ(hven::experimental_key_state("test.probe_removed"), ExperimentalKeyState::kRemoved);
    EXPECT_EQ(hven::experimental_key_state("test.nope"), ExperimentalKeyState::kUnknown);
}

// ---- the refusal paths: one test per path, each fails if its refusal is removed ----------------

TEST(ExperimentalRegistrySeam, RefusesAnUnknownName) {
    ExperimentalOptions o;
    const std::string m = refusal([&] { o.set("test.nope", "true"); });
    EXPECT_TRUE(has(m, "'test.nope' is not known to hven")) << m;
}

TEST(ExperimentalRegistrySeam, RefusesARemovedKeyByNameAndByOldTag) {
    ExperimentalOptions o;
    for (const std::string &m : {refusal([&] { o.set("test.probe_removed", "true"); }),
                                 refusal([&] { (void)o.get("test.probe_removed"); }),
                                 refusal([&] { (void)o.is_set("test.probe_removed"); }),
                                 refusal([&] { o.reset("test.probe_removed"); }),
                                 refusal([&] { o.set<probe::ProbeRemoved>(true); }),
                                 refusal([&] { (void)o.get<probe::ProbeRemoved>(); }),
                                 refusal([&] { (void)o.is_set<probe::ProbeRemoved>(); }),
                                 refusal([&] { o.reset<probe::ProbeRemoved>(); })}) {
        EXPECT_TRUE(has(m, "'test.probe_removed' was removed in 0.2.1")) << m;
        EXPECT_TRUE(has(m, "the solver always does this")) << m;
    }
}

TEST(ExperimentalRegistrySeam, RefusesARetypedKeyThroughItsOldTag) {
    ExperimentalOptions o;
    for (const std::string &m : {refusal([&] { o.set<probe::ProbeRetyped>(true); }),
                                 refusal([&] { (void)o.get<probe::ProbeRetyped>(); }),
                                 refusal([&] { (void)o.is_set<probe::ProbeRetyped>(); }),
                                 refusal([&] { o.reset<probe::ProbeRetyped>(); })}) {
        EXPECT_TRUE(has(m, "'test.probe_retyped' (id 4294967281, bool) was retyped in 0.2.1 to "
                           "double (id 4294967282)"))
            << m;
    }
    // The new tag round-trips.
    o.set<probe::ProbeRetypedV2>(0.5);
    EXPECT_DOUBLE_EQ(o.get<probe::ProbeRetypedV2>(), 0.5);
}

// A hand-made key whose type disagrees with the live key's.
struct WrongType {
    using value_type = double;
    static constexpr std::uint32_t id = 4294967295u;
    static constexpr std::string_view name = "test.probe";
};

TEST(ExperimentalRegistrySeam, RefusesAWrongType) {
    ExperimentalOptions o;
    const std::string m = refusal([&] { o.set("test.probe", "yes"); });
    EXPECT_TRUE(has(m, "'test.probe' takes a bool ('true' or 'false'); got 'yes'")) << m;
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe_integer", "1.5"); }), "decimal integer"));
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe_retyped", "x"); }), "takes a double"));
    // A typed call whose type disagrees with the live key's (a hand-made key) is refused by id.
    EXPECT_TRUE(has(refusal([&] { o.set<WrongType>(1.0); }), "is a bool in hven"));
    EXPECT_TRUE(o.empty());
}

TEST(ExperimentalRegistrySeam, RefusesAValueOutOfRange) {
    ExperimentalOptions o;
    const std::string m = refusal([&] { o.set<probe::ProbeRetypedV2>(-1.0); });
    EXPECT_TRUE(has(m, "'test.probe_retyped' (-1) must be finite, >= 0")) << m;
    EXPECT_TRUE(has(refusal([&] { o.set("test.probe_retyped", "nan"); }), "must be"));
    EXPECT_TRUE(has(refusal([&] { o.set<probe::ProbeInteger>(0); }), "must be >= 1"));
    EXPECT_TRUE(o.empty()) << "a refused value is not stored";
}

TEST(ExperimentalRegistrySeam, RefusesAKeyOnTheWrongEngine) {
    hven::IpmOptions ipm;
    ipm.experimental.set<probe::TestProbe>(true); // the container accepts it; validate refuses
    const std::string m = refusal([&] { hven::validate(ipm); });
    EXPECT_TRUE(has(m, "IpmSolver: experimental option 'test.probe' applies to SqpSolver only"))
        << m;
    EXPECT_THROW(hven::IpmSolver{ipm}, std::invalid_argument);
    hven::SqpOptions sqp;
    sqp.experimental = ipm.experimental;
    EXPECT_NO_THROW(hven::validate(sqp));
}

// ---- resolution, dump, info: an addition moves nothing stable ----------------------------------

TEST(ExperimentalRegistrySeam, TheProbeResolvesIntoTheEnginesStruct) {
    hven::SqpOptions o;
    EXPECT_FALSE(hven::detail::resolve_sqp_experimental(o.experimental).probe);
    EXPECT_TRUE(hven::detail::resolve_sqp_experimental(o.experimental).probe_default);
    o.experimental.set<probe::TestProbe>(true).set<probe::ProbeInteger>(5);
    const hven::detail::SqpExperimental r = hven::detail::resolve_sqp_experimental(o.experimental);
    EXPECT_TRUE(r.probe);
    EXPECT_EQ(r.probe_integer, 5);
    // And a solver built from it validates and resolves without complaint.
    EXPECT_NO_THROW(hven::SqpSolver{o});
}

TEST(ExperimentalRegistrySeam, ExperimentalEntriesPrintAfterTheStableLines) {
    hven::SqpOptions o;
    std::ostringstream plain;
    hven::dump_options(o, plain);
    o.experimental.set<probe::TestProbe>(true).set("test.probe_retyped", "0.25");
    std::ostringstream with;
    hven::dump_options(o, with);
    EXPECT_EQ(with.str(), plain.str() + "experimental.test.probe_retyped = 0.25\n"
                                        "experimental.test.probe = true\n");
}

std::string read_fixture(const std::string &name) {
    std::ifstream in(std::string(HVEN_OPTIONS_FIXTURE_DIR) + "/" + name);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

TEST(ExperimentalRegistrySeam, AnAdditionMovesNoStableDumpOrSize) {
    std::ostringstream ipm, sqp;
    hven::dump_options(hven::IpmOptions{}, ipm);
    hven::dump_options(hven::SqpOptions{}, sqp);
    EXPECT_EQ(ipm.str(), read_fixture("ipm_default.txt"));
    EXPECT_EQ(sqp.str(), read_fixture("sqp_default.txt"));
#if defined(__linux__) && defined(__x86_64__)
    // The production literals of tests/solver/test_options_dump.cpp.
    static_assert(sizeof(hven::IpmOptions) == 480);
    static_assert(sizeof(hven::SqpOptions) == 760);
    static_assert(sizeof(hven::QpOptions) == 88);
    static_assert(sizeof(hven::ExperimentalOptions) == 24);
#endif
}

TEST(ExperimentalRegistrySeam, InfoRowsAndTombstonesComeFromTheRegistry) {
    bool found = false;
    for (const hven::OptionInfo &r : hven::sqp_option_info()) {
        if (r.name == "experimental.test.probe_retyped") {
            found = true;
            EXPECT_EQ(r.tier, hven::OptionTier::kExperimental);
            EXPECT_EQ(r.since, "0.2.1");
            EXPECT_EQ(r.type, "double");
            EXPECT_EQ(r.default_value, "0");
            EXPECT_EQ(r.range, "finite, >= 0");
        }
    }
    EXPECT_TRUE(found);
    // The interior-point engine's experimental rows are its own keys; every probe row is
    // SQP-scope.
    for (const hven::OptionInfo &r : hven::ipm_option_info())
        if (r.tier == hven::OptionTier::kExperimental)
            EXPECT_TRUE(r.name == "experimental.ipm.line_search_alpha_min" ||
                        r.name == "experimental.ipm.acceptance_reset_on_free_mu" ||
                        r.name == "experimental.ipm.perturbed_pivot_curvature_test" ||
                        r.name == "experimental.ipm.barrier_model_slope" ||
                        r.name == "experimental.ipm.unit_multiplier_start" ||
                        r.name == "experimental.ipm.free_mu_sigma_min" ||
                        r.name == "experimental.ipm.slack_multiplier_clamp" ||
                        r.name == "experimental.ipm.primal_divergence_test" ||
                        r.name == "experimental.ipm.undamped_bound_multiplier_step" ||
                        r.name == "experimental.ipm.slack_reset_rule" ||
                        r.name == "experimental.ipm.monotone_barrier" ||
                        r.name == "experimental.ipm.published_inertia_correction" ||
                        r.name == "experimental.ipm.relax_inequality_rows" ||
                        r.name == "experimental.ipm.gradient_scaling" ||
                        r.name == "experimental.ipm.published_multiplier_estimate" ||
                        r.name == "experimental.ipm.step_residual_test" ||
                        r.name == "experimental.ipm.filter_augment_above_theta_min" ||
                        r.name == "experimental.ipm.violation_limit_factor")
                << r.name;
    std::vector<hven::RemovedExperimentalOption> dead; // the test build's own rows
    for (const hven::RemovedExperimentalOption &r : hven::removed_experimental_options()) {
        if (r.id >= 4294967000u) {
            dead.push_back(r);
        }
    }
    ASSERT_EQ(dead.size(), 3U);
    EXPECT_EQ(dead[0].id, 4294967281u);
    EXPECT_EQ(dead[0].tag, "ProbeRetyped");
    EXPECT_EQ(dead[0].kind, "retyped");
    EXPECT_EQ(dead[1].tag, "ProbeRemoved");
    EXPECT_EQ(dead[1].kind, "removed");
    EXPECT_EQ(dead[2].tag, "QpProbeRemoved");
}

} // namespace

// ---- Experimental counters (the counter half of the registry probe) ---------------------------
namespace probe_counters {
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterLive, 4294967270u, "test.probe_counter_live")
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterOwned, 4294967271u, "test.probe_counter_owned")
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(QpProbeCounter, 4294967272u, "qp.test_probe_counter")
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(ProbeCounterRemoved, 4294967273u, "test.probe_counter_removed")
} // namespace probe_counters

namespace {

using namespace probe_counters;

std::vector<std::string> written_names(const hven::ExperimentalCounters &c) {
    std::vector<std::string> out;
    for (const auto &[name, value] : c.written())
        out.push_back(name);
    return out;
}

TEST(ExperimentalCountersSeam, ActivationSetsExactlyTheUnownedAndEffectivelyOwnedBitsPerLayer) {
    using V = std::vector<std::string>;
    // The SQP layer's unowned production counters (0.2.2, declared): every SQP solve writes them.
    const V sqp_unowned{"sqp.box_projected_steps", "sqp.box_projection_peak_change_eps",
                        "sqp.box_projection_refused_steps", "sqp.box_projection_converged_steps"};
    const auto with_sqp_unowned = [&](V tail) {
        V all = sqp_unowned;
        all.insert(all.end(), tail.begin(), tail.end());
        return all;
    };
    { // SQP layer, defaults: qp.test_probe_counting (default false) owns the QP counter;
        // test.probe (default false) owns ProbeCounterOwned; ProbeCounterLive is on the test
        // layer only. A default solve of the testing build writes only the unowned counters.
        hven::ExperimentalCounters c;
        hven::detail::activate_experimental_counters(c, hven::detail::SqpExperimental{});
        EXPECT_EQ(written_names(c), sqp_unowned);
    }
    { // SQP layer, both owners on.
        hven::detail::SqpExperimental r;
        r.probe = true;
        r.qp.test_probe_counting = true;
        hven::ExperimentalCounters c;
        hven::detail::activate_experimental_counters(c, r);
        EXPECT_EQ(written_names(c),
                  with_sqp_unowned({"test.probe_counter_owned", "qp.test_probe_counter"}));
    }
    { // SQP layer, test.probe on and qp.test_probe_counting off.
        hven::detail::SqpExperimental r;
        r.probe = true;
        hven::ExperimentalCounters c;
        hven::detail::activate_experimental_counters(c, r);
        EXPECT_EQ(written_names(c), with_sqp_unowned({"test.probe_counter_owned"}));
    }
    { // QP layer: only the QP counter, and only while its owner is effectively true.
        hven::detail::QpExperimental r;
        r.test_probe_counting = true;
        hven::ExperimentalCounters on, off;
        hven::detail::activate_experimental_counters(on, r);
        hven::detail::activate_experimental_counters(off, hven::detail::QpExperimental{});
        EXPECT_EQ(written_names(on), V{"qp.test_probe_counter"});
        EXPECT_TRUE(off.written().empty());
    }
    { // IPM layer: no probe counter is on it; the production line-search counters are (0.2.1):
      // the three unowned ones always, the ones a key owns only with it set. Each case starts
      // from the v0.2.0 values (every owner off); the 0.2.1 defaults turn the owners on.
        hven::detail::IpmExperimental v020;
        v020.line_search_alpha_min = false;
        v020.perturbed_pivot_curvature_test = false;
        v020.barrier_model_slope = false;
        v020.slack_multiplier_clamp = false;
        v020.primal_divergence_test = false;
        v020.undamped_bound_multiplier_step = false;
        v020.slack_reset_rule = 0;
        v020.monotone_barrier = false;
        v020.published_inertia_correction = false;
        v020.step_residual_test = false;
        hven::ExperimentalCounters c;
        hven::detail::activate_experimental_counters(c, v020);
        EXPECT_EQ(written_names(c),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested"}));
        hven::ExperimentalCounters d;
        hven::detail::activate_experimental_counters(d, hven::detail::IpmExperimental{});
        EXPECT_EQ(written_names(d),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested", "ipm.line_search_alpha_min_exits",
                     "ipm.line_search_failure_exits", "ipm.line_search_tiny_steps",
                     "ipm.line_search_watchdog_steps", "ipm.line_search_soft_steps",
                     "ipm.curvature_tests", "ipm.curvature_test_failures",
                     "ipm.curvature_tests_unknown_pivots", "ipm.second_order_corrections_accepted",
                     "ipm.step_refinement_solves", "ipm.step_reanalyses"}))
            << "the 0.2.1 defaults (declared)";
        hven::detail::IpmExperimental on = v020;
        on.line_search_alpha_min = true;
        hven::ExperimentalCounters k;
        hven::detail::activate_experimental_counters(k, on);
        EXPECT_EQ(written_names(k),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested", "ipm.line_search_alpha_min_exits",
                     "ipm.line_search_failure_exits", "ipm.line_search_tiny_steps",
                     "ipm.line_search_watchdog_steps", "ipm.line_search_soft_steps",
                     "ipm.second_order_corrections_accepted"}));
        hven::detail::IpmExperimental free_mu = v020;
        free_mu.acceptance_reset_on_free_mu = true;
        hven::ExperimentalCounters f;
        hven::detail::activate_experimental_counters(f, free_mu);
        EXPECT_EQ(written_names(f),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested", "ipm.acceptance_free_mu_resets"}));
        hven::detail::IpmExperimental curvature = v020;
        curvature.perturbed_pivot_curvature_test = true;
        hven::ExperimentalCounters t;
        hven::detail::activate_experimental_counters(t, curvature);
        EXPECT_EQ(written_names(t),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested", "ipm.curvature_tests",
                     "ipm.curvature_test_failures", "ipm.curvature_tests_unknown_pivots"}));
        hven::detail::IpmExperimental residual = v020;
        residual.step_residual_test = true;
        hven::ExperimentalCounters s;
        hven::detail::activate_experimental_counters(s, residual);
        EXPECT_EQ(written_names(s),
                  (V{"ipm.untested_step_commits", "ipm.line_search_exhausted_ladders",
                     "ipm.line_search_rungs_tested", "ipm.step_refinement_solves",
                     "ipm.step_reanalyses"}));
    }
    { // The test layer: the unowned counter, whatever the owners say.
        hven::ExperimentalCounters c;
        hven::detail::activate_experimental_counter_layer(c, hven::detail::kCounterLayerTest,
                                                          [](std::uint32_t) { return false; });
        EXPECT_EQ(written_names(c), V{"test.probe_counter_live"});
    }
}

TEST(ExperimentalCountersSeam, AWrittenCounterReadsItsValueAnUnwrittenOneReadsZero) {
    hven::ExperimentalCounters c;
    hven::detail::activate_experimental_counter_layer(c, hven::detail::kCounterLayerTest,
                                                      [](std::uint32_t) { return false; });
    constexpr std::size_t kLive = hven::detail::experimental_counter_slot(4294967270u);
    hven::detail::exp_slot(c, kLive) += 3;
    EXPECT_TRUE(c.written<ProbeCounterLive>());
    EXPECT_EQ(c.get<ProbeCounterLive>(), 3);
    EXPECT_EQ(c.get("test.probe_counter_live"), 3);
    EXPECT_FALSE(c.written<ProbeCounterOwned>());
    EXPECT_FALSE(c.written("test.probe_counter_owned"));
    EXPECT_EQ(c.get<ProbeCounterOwned>(), 0);
    ASSERT_EQ(c.written().size(), 1U);
    EXPECT_EQ(c.written()[0], (std::pair<std::string, hven::Index>{"test.probe_counter_live", 3}));
    EXPECT_TRUE(hven::detail::experimental_clear_slots_are_zero(c));
}

TEST(ExperimentalCountersSeam, TheFoldSumsValuesAndOrsWrittenBits) {
    hven::ExperimentalCounters qp1, qp2, sqp;
    hven::detail::QpExperimental counting;
    counting.test_probe_counting = true;
    hven::detail::activate_experimental_counters(qp1, counting);
    constexpr std::size_t kQp = hven::detail::experimental_counter_slot(4294967272u);
    hven::detail::exp_slot(qp1, kQp) = 2;
    hven::detail::exp_slot(qp2, kQp) = 0; // a solve that had the counter off: bit clear, slot 0
    sqp += qp2;
    EXPECT_FALSE(sqp.written<QpProbeCounter>());
    sqp += qp1;
    EXPECT_TRUE(sqp.written<QpProbeCounter>());
    EXPECT_EQ(sqp.get<QpProbeCounter>(), 2);
}

TEST(ExperimentalCountersSeam, ARemovedCounterRefusesByIdAndByName) {
    const hven::ExperimentalCounters c;
    for (const std::string &m : {refusal([&] { (void)c.get<ProbeCounterRemoved>(); }),
                                 refusal([&] { (void)c.written<ProbeCounterRemoved>(); }),
                                 refusal([&] { (void)c.get("test.probe_counter_removed"); }),
                                 refusal([&] { (void)c.written("test.probe_counter_removed"); })})
        EXPECT_NE(m.find("experimental counter 'test.probe_counter_removed' was removed in 0.2.1 "
                         "(removed; nothing counts it)"),
                  std::string::npos)
            << m;
    const auto &dead = hven::removed_experimental_counters();
    ASSERT_EQ(dead.size(), 1U);
    EXPECT_EQ(dead[0].id, 4294967273u);
    EXPECT_EQ(dead[0].tag, "ProbeCounterRemoved");
    EXPECT_EQ(dead[0].name, "test.probe_counter_removed");
    EXPECT_EQ(dead[0].kind, "removed");
    EXPECT_EQ(dead[0].removed_in, "0.2.1");
}

TEST(ExperimentalCountersSeam, TheProbeRowsTakeTheTopSlots) {
    // The three probe rows after the 55 production counters (qp.witness_*, slots 0-25; the six
    // qp.converged_refinement counters, slots 26-31; the eight ipm.* line-search counters, slots
    // 32-39; ipm.acceptance_free_mu_resets, slot 40; the three ipm.curvature_* counters, slots
    // 41-43; ipm.second_order_corrections_accepted, slot 44; the two ipm.step_* counters, slots
    // 45-46; the four sqp.box_* counters, slots 47-50; the two sqp asked-QP counters, slots 51-52;
    // the two sqp.standing_price_* counters, slots 53-54).
    EXPECT_EQ(hven::detail::kExperimentalCounterCount, 55U + 3U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(48u), 47U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(49u), 48U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(50u), 49U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(51u), 50U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(26u), 25U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(32u), 31U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(37u), 36U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(40u), 39U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(4294967270u), 127U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(4294967271u), 126U);
    EXPECT_EQ(hven::detail::experimental_counter_slot(4294967272u), 125U);
#if defined(__linux__) && defined(__x86_64__)
    static_assert(sizeof(hven::ExperimentalCounters) == 1040, "an addition moves no layout");
#endif
}

} // namespace

// ---- Activation by the engines (step 8c-2) ----------------------------------------------------
// The engines activate their stores from the solve's resolved configuration: the walk at each run
// and at refine_on_face, the SQP driver at its solve body (restoration's sub-driver included) and
// the IPM at each phase sequence. The QP probe counter's owner `qp.test_probe_counting` defaults
// to false, so a default solve of this testing build writes no experimental counter and its seam
// output is the production output; with the owner on, the store, `dump_counters` and the trace
// all list the counter (value 0: nothing increments a probe).
namespace {

hven::detail::QpProblem probe_qp() { // min 1/2||x||^2 - 10 (x1 + x2), unconstrained
    hven::detail::QpProblem qp;
    qp.H = Eigen::MatrixXd::Identity(2, 2).sparseView();
    qp.g = hven::Vec::Constant(2, -10.0);
    qp.Ae.resize(0, 2);
    qp.be = hven::Vec(0);
    qp.Ai.resize(0, 2);
    qp.bi = hven::Vec(0);
    qp.lower = hven::Vec::Constant(2, -1e20);
    qp.upper = hven::Vec::Constant(2, 1e20);
    return qp;
}

struct ProbeQpRun {
    std::vector<std::string> run;    // the walk's run
    std::vector<std::string> refine; // refine_on_face on the run's answer
};

ProbeQpRun probe_qp_solve(const hven::detail::QpExperimental &experimental) {
    using hven::detail::QpEngine;
    const hven::detail::QpProblem qp = probe_qp();
    QpEngine engine{hven::QpOptions{}, 0, hven::linear::DensePolicy::kNever, experimental};
    const hven::detail::QpSolution sol = engine.solve(qp);
    EXPECT_EQ(sol.status, hven::QpStatus::kOptimal);
    hven::detail::QpSolution refined;
    (void)engine.refine_on_face(qp, sol, hven::detail::QpSolveOverrides{}, refined);
    return {written_names(sol.counters.diagnostics.experimental),
            written_names(refined.counters.diagnostics.experimental)};
}

struct ProbeSqpRun {
    hven::SqpResult result;
    std::string dump;
    std::string trace;
};

ProbeSqpRun probe_sqp_solve(bool counting, bool sqp_probe = false) {
    hven::SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    if (counting)
        o.experimental.set<probe::QpProbeCounting>(true);
    if (sqp_probe)
        o.experimental.set<probe::TestProbe>(true);
    hven::SqpSolver solver(o);
    std::ostringstream trace;
    hven::JsonLinesTraceSink sink(trace);
    solver.attach_trace(&sink);
    hven::Problem problem(std::make_shared<hven_model_tests::Hs071Problem>());
    hven::Vec x0(4);
    x0 << 1.0, 5.0, 5.0, 1.0;
    ProbeSqpRun run;
    run.result = solver.solve(problem, x0);
    std::ostringstream dump;
    hven::dump_counters(run.result, dump);
    run.dump = dump.str();
    run.trace = trace.str();
    return run;
}

TEST(ExperimentalCountersSeam, ADefaultQpSolveWritesNoExperimentalCounter) {
    const ProbeQpRun run = probe_qp_solve(hven::detail::QpExperimental{});
    EXPECT_TRUE(run.run.empty());
    EXPECT_TRUE(run.refine.empty());
}

TEST(ExperimentalCountersSeam, TheOwnerOnMakesTheWalkWriteTheProbeCounter) {
    hven::detail::QpExperimental counting;
    counting.test_probe_counting = true;
    const ProbeQpRun run = probe_qp_solve(counting);
    EXPECT_EQ(run.run, std::vector<std::string>{"qp.test_probe_counter"}) << "QpEngine::run";
    EXPECT_EQ(run.refine, std::vector<std::string>{"qp.test_probe_counter"})
        << "QpEngine::refine_on_face";
}

// RE-DERIVED at 0.2.2 (declared): a default SQP solve writes the four unowned sqp.box_* counters
// (read 0 on this interior solve) and no probe or owned counter.
TEST(ExperimentalCountersSeam, ADefaultSqpSolveWritesOnlyTheUnownedSqpCounters) {
    const ProbeSqpRun run = probe_sqp_solve(false);
    EXPECT_EQ(run.result.status, hven::SolveStatus::kOptimal);
    const hven::ExperimentalCounters &c = run.result.counters.diagnostics.experimental;
    ASSERT_EQ(c.written().size(), 4U);
    EXPECT_EQ(c.written()[0], (std::pair<std::string, hven::Index>{"sqp.box_projected_steps", 0}));
    EXPECT_EQ(c.written()[1],
              (std::pair<std::string, hven::Index>{"sqp.box_projection_peak_change_eps", 0}));
    EXPECT_EQ(c.written()[2],
              (std::pair<std::string, hven::Index>{"sqp.box_projection_refused_steps", 0}));
    EXPECT_EQ(c.written()[3],
              (std::pair<std::string, hven::Index>{"sqp.box_projection_converged_steps", 0}));
    EXPECT_EQ(run.dump.find("diagnostics.experimental.qp."), std::string::npos) << run.dump;
    EXPECT_EQ(run.dump.find("diagnostics.experimental.test."), std::string::npos) << run.dump;
    EXPECT_EQ(run.trace.find("qp.test_probe_counter"), std::string::npos);
    EXPECT_NE(run.trace.find("\"experimental\":{\"sqp.box_projected_steps\":0,"
                             "\"sqp.box_projection_peak_change_eps\":0,"
                             "\"sqp.box_projection_refused_steps\":0,"
                             "\"sqp.box_projection_converged_steps\":0}"),
              std::string::npos);
}

TEST(ExperimentalCountersSeam, TheOwnerOnMakesTheSqpSolveWriteTheProbeCounter) {
    const ProbeSqpRun run = probe_sqp_solve(true);
    EXPECT_EQ(run.result.status, hven::SolveStatus::kOptimal);
    const hven::ExperimentalCounters &c = run.result.counters.diagnostics.experimental;
    ASSERT_EQ(c.written().size(), 5U) << "the four unowned sqp.box_* counters and the probe";
    EXPECT_EQ(c.written()[4], (std::pair<std::string, hven::Index>{"qp.test_probe_counter", 0}));
    EXPECT_NE(run.dump.find("diagnostics.experimental.qp.test_probe_counter"), std::string::npos)
        << run.dump;
    EXPECT_NE(run.trace.find("\"qp.test_probe_counter\":0}"), std::string::npos);
}

// The SQP layer's own probe counter (test.probe_counter_owned, owner test.probe, SQP layer only):
// the testing build's SqpSolver counts it once per solve body, so nothing but the SQP-level
// activation marks it written -- no QP fold carries it.
TEST(ExperimentalCountersSeam, TheSqpOnlyProbeCounterIsWrittenAndCountedBySqpActivation) {
    const ProbeSqpRun run = probe_sqp_solve(false, true);
    EXPECT_EQ(run.result.status, hven::SolveStatus::kOptimal);
    const hven::ExperimentalCounters &c = run.result.counters.diagnostics.experimental;
    ASSERT_EQ(c.written().size(), 5U) << "the four unowned sqp.box_* counters and the probe";
    EXPECT_EQ(c.written()[4], (std::pair<std::string, hven::Index>{"test.probe_counter_owned", 1}));
    EXPECT_NE(run.trace.find("\"test.probe_counter_owned\":1}"), std::string::npos);
    const ProbeSqpRun off = probe_sqp_solve(false, false);
    EXPECT_FALSE(off.result.counters.diagnostics.experimental.written("test.probe_counter_owned"));
    EXPECT_EQ(off.result.counters.diagnostics.experimental.get("test.probe_counter_owned"), 0);
}

// The SSN and IPQP tiers' answers are QP solves too: their stores are activated with the solve's
// resolved QP configuration (written counters read 0: those tiers write none).
TEST(ExperimentalCountersSeam, TheSsnAndIpqpAnswersAreActivatedLikeEveryQpSolve) {
    hven::detail::QpExperimental counting;
    counting.test_probe_counting = true;
    const hven::detail::QpSolution s_on =
        hven::detail::ssn_result_to_qp_solution(hven::detail::SsnResult{}, counting);
    const hven::detail::QpSolution i_on =
        hven::detail::ipqp_result_to_qp_solution(hven::detail::IpqpResult{}, counting);
    for (const hven::detail::QpSolution *q : {&s_on, &i_on}) {
        const hven::ExperimentalCounters &c = q->counters.diagnostics.experimental;
        EXPECT_EQ(c.written(),
                  (std::vector<std::pair<std::string, hven::Index>>{{"qp.test_probe_counter", 0}}));
    }
    const hven::detail::QpSolution s_off =
        hven::detail::ssn_result_to_qp_solution(hven::detail::SsnResult{}, {});
    const hven::detail::QpSolution i_off =
        hven::detail::ipqp_result_to_qp_solution(hven::detail::IpqpResult{}, {});
    EXPECT_TRUE(s_off.counters.diagnostics.experimental.written().empty());
    EXPECT_TRUE(i_off.counters.diagnostics.experimental.written().empty());
}

} // namespace
