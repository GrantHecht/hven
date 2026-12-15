// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// consumer.cpp -- THE RELEASE CONSUMER of the patch rule (docs/stability.md): an object compiled
// against one release's installed headers, linked against a later patch's libhven.a, must behave
// as the later release documents. scripts/check_patch_compat.sh compiles the BASE tag's copy of
// this file against the base's installed headers and links it to the candidate library; ctest
// also runs it against its own build (PatchCompat.ConsumerAgainstThisBuild). It is frozen at each
// tag, so it derives every expectation at run time from the library it runs against, never from a
// list of its own:
//   - every stable options, counters and result struct is constructed, copied, moved and
//     destroyed here (this object's layout) and handed to the library;
//   - the stable defaults this object's headers compiled in equal the library's own: each stable
//     row of sqp_option_info() / ipm_option_info() (built inside the library) against
//     dump_options() of a default value built HERE;
//   - one SQP and one interior-point solve of HS071 end kOptimal;
//   - every experimental key this object's <hven/experimental/options.h> names either is
//     tombstoned in the running library (every typed call then throws a message naming the
//     tombstone's kind and the key) or reads the running library's default, which a typed set of
//     it accepts.
//   - every experimental counter this object's <hven/experimental/counters.h> names either is
//     tombstoned in the running library (every typed read then throws a message naming the
//     tombstone's kind and the counter) or is live: an unwritten store reads it as 0, not written.
// Exit status 0 on success; every failure is printed.

#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include <hven/experimental/counters.h>
#include <hven/experimental/options.h>
#include <hven/hven.h>

namespace {

int g_failures = 0;

void fail(const std::string &what) {
    std::fprintf(stderr, "consumer: FAIL: %s\n", what.c_str());
    ++g_failures;
}

using namespace hven;

constexpr double kHs071Optimum = 17.0140173;

struct Hs071 : Nlp {
    NlpDimensions dimensions() const override {
        return {.n = 4,
                .m = 2,
                .jacobian_nonzeros = dense_jacobian_nonzeros(2, 4),
                .hessian_nonzeros = dense_lower_hessian_nonzeros(4)};
    }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(1.0);
        xu.setConstant(5.0);
        gl << 25.0, 40.0;
        gu << kInfinity, 40.0;
    }
    double eval_f(ConstVecRef x) const override {
        return x[0] * x[3] * (x[0] + x[1] + x[2]) + x[2];
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        g << x[3] * (2 * x[0] + x[1] + x[2]), x[0] * x[3], x[0] * x[3] + 1,
            x[0] * (x[0] + x[1] + x[2]);
    }
    void eval_g(ConstVecRef x, VecRef g) const override {
        g << x[0] * x[1] * x[2] * x[3], x.squaredNorm();
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        dense_jacobian_structure(2, 4, r, c);
    }
    void eval_jacobian(ConstVecRef x, VecRef v) const override {
        v << x[1] * x[2] * x[3], x[0] * x[2] * x[3], x[0] * x[1] * x[3], x[0] * x[1] * x[2],
            2 * x[0], 2 * x[1], 2 * x[2], 2 * x[3];
    }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        dense_lower_hessian_structure(4, r, c);
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef v) const override {
        v << obj_factor * 2 * x[3] + lambda[1] * 2, obj_factor * x[3] + lambda[0] * x[2] * x[3],
            lambda[1] * 2, obj_factor * x[3] + lambda[0] * x[1] * x[3], lambda[0] * x[0] * x[3],
            lambda[1] * 2, obj_factor * (2 * x[0] + x[1] + x[2]) + lambda[0] * x[1] * x[2],
            obj_factor * x[0] + lambda[0] * x[0] * x[2],
            obj_factor * x[0] + lambda[0] * x[0] * x[1], lambda[1] * 2;
    }
};

// Construct, copy, move, destroy: the value's lifetime spans this object and the library.
template <class T> void lifetime(const char *name) {
    try {
        T a{};
        T b = a;
        T c = std::move(b);
        b = c;
        c = std::move(a);
        (void)c;
    } catch (const std::exception &e) {
        fail(std::string(name) + ": construct/copy/move threw: " + e.what());
    }
}

// The stable defaults: this object's headers (dump of a default value built here) against the
// library's own (the info rows, built from a default value inside the library).
template <class O>
void stable_defaults(const char *engine, const O &here, const std::vector<OptionInfo> &rows) {
    std::ostringstream os;
    dump_options(here, os);
    std::map<std::string, std::string> dumped;
    std::istringstream in(os.str());
    for (std::string line; std::getline(in, line);) {
        const std::size_t eq = line.find(" = ");
        if (eq != std::string::npos)
            dumped[line.substr(0, eq)] = line.substr(eq + 3);
    }
    std::size_t compared = 0;
    for (const OptionInfo &r : rows) {
        if (r.tier == OptionTier::kExperimental || r.name == "experimental")
            continue;
        const auto it = dumped.find(r.name);
        if (it == dumped.end()) {
            fail(std::string(engine) + ": the library's option '" + r.name +
                 "' is not in this object's options");
        } else if (it->second != r.default_value) {
            fail(std::string(engine) + ": stable default of '" + r.name + "' is '" +
                 r.default_value + "' in the library but '" + it->second + "' in this object");
        }
        ++compared;
    }
    if (compared == 0)
        fail(std::string(engine) + ": no stable option row to compare");
}

std::string message_of(const std::function<void()> &call) {
    try {
        call();
    } catch (const std::invalid_argument &e) {
        return e.what();
    } catch (const std::exception &e) {
        return std::string("<wrong exception type> ") + e.what();
    }
    return "<no throw>";
}

// One experimental key this object's header names, against the running library.
template <class K> void experimental_key() {
    const std::string name(K::name);
    for (const RemovedExperimentalOption &t : removed_experimental_options()) {
        if (t.id != K::id)
            continue;
        ExperimentalOptions o;
        const typename K::value_type v{};
        const std::pair<const char *, std::function<void()>> calls[] = {
            {"set", [&] { o.template set<K>(v); }},
            {"get", [&] { (void)o.template get<K>(); }},
            {"is_set", [&] { (void)o.template is_set<K>(); }},
            {"reset", [&] { o.template reset<K>(); }}};
        for (const auto &[what, call] : calls) {
            const std::string m = message_of(call);
            if (m.find(t.kind) == std::string::npos || m.find(name) == std::string::npos)
                fail("experimental '" + name + "' (tombstoned " + t.kind + "): " + what +
                     " gave '" + m + "'");
        }
        return;
    }
    const auto &rows = name.rfind("ipm.", 0) == 0 ? ipm_option_info() : sqp_option_info();
    const OptionInfo *row = nullptr;
    for (const OptionInfo &r : rows)
        if (r.name == "experimental." + name)
            row = &r;
    if (row == nullptr) {
        fail("experimental '" + name + "' is neither live nor tombstoned in the library");
        return;
    }
    try {
        ExperimentalOptions o;
        const typename K::value_type d = o.template get<K>();
        o.template set<K>(d);
        if (o.get(name) != row->default_value)
            fail("experimental '" + name + "' reads '" + o.get(name) +
                 "', the library's default is '" + row->default_value + "'");
    } catch (const std::exception &e) {
        fail("experimental '" + name + "': " + e.what());
    }
}

// One experimental counter this object's header names, against the running library.
template <class K> void experimental_counter() {
    const std::string name(K::name);
    const ExperimentalCounters c;
    for (const RemovedExperimentalOption &t : removed_experimental_counters()) {
        if (t.id != K::id)
            continue;
        const std::pair<const char *, std::function<void()>> calls[] = {
            {"get", [&] { (void)c.template get<K>(); }},
            {"written", [&] { (void)c.template written<K>(); }}};
        for (const auto &[what, call] : calls) {
            const std::string m = message_of(call);
            if (m.find(t.kind) == std::string::npos || m.find(name) == std::string::npos)
                fail("experimental counter '" + name + "' (tombstoned " + t.kind + "): " + what +
                     " gave '" + m + "'");
        }
        return;
    }
    try {
        if (c.template get<K>() != 0 || c.template written<K>() || c.get(name) != 0)
            fail("experimental counter '" + name + "' reads non-zero or written in an empty store");
    } catch (const std::exception &e) {
        fail("experimental counter '" + name + "' is neither live nor tombstoned: " + e.what());
    }
}

// Instantiated, never called: the key checks compile at every commit, the empty lists included.
HVEN_DETAIL_EXPERIMENTAL_TAG(CompileCheckKey, 0u, "compile.check", double)
HVEN_DETAIL_EXPERIMENTAL_COUNTER_TAG(CompileCheckCounter, 0u, "compile.check_counter")

} // namespace

int main() {
    (void)&experimental_key<CompileCheckKey>;
    (void)&experimental_counter<CompileCheckCounter>;

    // Stable structs: lifetime in this object.
    lifetime<CommonOptions>("CommonOptions");
    lifetime<IpmOptions>("IpmOptions");
    lifetime<SqpOptions>("SqpOptions");
    lifetime<QpOptions>("QpOptions");
    lifetime<IpqpOptions>("IpqpOptions");
    lifetime<ExperimentalOptions>("ExperimentalOptions");
    lifetime<IpmCounters>("IpmCounters");
    lifetime<SqpCounters>("SqpCounters");
    lifetime<QpCounters>("QpCounters");
    lifetime<ExperimentalCounters>("ExperimentalCounters");
    lifetime<SolveResult>("SolveResult");
    lifetime<IpmResult>("IpmResult");
    lifetime<SqpResult>("SqpResult");
    lifetime<IterationRecord>("IterationRecord");
    lifetime<SolveRecord>("SolveRecord");

    // Stable defaults: this object's against the library's.
    stable_defaults("SqpOptions", SqpOptions{}, sqp_option_info());
    stable_defaults("IpmOptions", IpmOptions{}, ipm_option_info());

    // Options built here, validated and used by the library.
    try {
        SqpOptions s;
        validate(s);
        IpmOptions i;
        validate(i);
    } catch (const std::exception &e) {
        fail(std::string("validate(default) threw: ") + e.what());
    }

    // One solve per engine.
    try {
        Problem problem(std::make_shared<Hs071>());
        const Vec x0{{1.0, 5.0, 5.0, 1.0}};
        SqpSolver sqp{SqpOptions{}};
        const SqpResult rs = sqp.solve(problem, x0);
        if (rs.status != SolveStatus::kOptimal || !(std::abs(rs.f - kHs071Optimum) < 1e-5))
            fail(std::string("SqpSolver on HS071: ") + to_string(rs.status));
        IpmSolver ipm{IpmOptions{}};
        const IpmResult ri = ipm.solve(problem, x0);
        if (ri.status != SolveStatus::kOptimal || !(std::abs(ri.f - kHs071Optimum) < 1e-5))
            fail(std::string("IpmSolver on HS071: ") + to_string(ri.status));
    } catch (const std::exception &e) {
        fail(std::string("a solve threw: ") + e.what());
    }

    // Every experimental key this object's header names.
    std::size_t keys = 0;
#define HVEN_COMPAT_KEY(T, i, n, Ty)                                                               \
    experimental_key<hven::experimental::T>();                                                     \
    ++keys;
    HVEN_EXPERIMENTAL_OPTION_KEYS(HVEN_COMPAT_KEY)
#undef HVEN_COMPAT_KEY

    // Every experimental counter this object's header names.
    std::size_t counters = 0;
#define HVEN_COMPAT_COUNTER(T, i, n)                                                               \
    experimental_counter<hven::experimental::T>();                                                 \
    ++counters;
    HVEN_EXPERIMENTAL_COUNTER_KEYS(HVEN_COMPAT_COUNTER)
#undef HVEN_COMPAT_COUNTER

    std::printf("consumer: %zu experimental keys and %zu experimental counters checked; %d "
                "failure(s)\n",
                keys, counters, g_failures);
    return g_failures == 0 ? 0 : 1;
}
