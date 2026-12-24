// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The LU objects keep their storage from one factorization to the next, also across a restart().
// Here all of it is spoiled before every factorization: numbers become NaN, and an index points far
// outside every array, so that its use ends the program. A solve that read an entry which its own
// factorization had not written would end there or differ. The storage is larger than a first
// factorization asks for, so that the entries behind it are spoiled as well.

#include <algorithm>
#include <cstdint>
#include <limits>
#include <type_traits>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/basis_factor_seam.h>

#include "../../../dep/lusol-cpp/src/factorization_impl.hpp"
#include "qp/support/kernel_repeat_support.h"

namespace {

using namespace hven::kernel_test::repeat;
using hven::detail::testing::BasisFactorSeam;

void spoil(lusol::Factorization &f) {
    f.reserve(64, 64, 20000);
    // The state's type has no public name, and the access of the library's tests gives it as const;
    // the object is not const.
    using State = std::remove_cvref_t<decltype(lusol::detail::FactorizationAccess::impl(f))>;
    auto &s = const_cast<State &>(lusol::detail::FactorizationAccess::impl(f));
    for (auto *v : {&s.a, &s.w, &s.ws1, &s.ws2, &s.ws3}) {
        std::fill(v->begin(), v->end(), std::numeric_limits<double>::quiet_NaN());
    }
    for (auto *v : {&s.indc, &s.indr, &s.p, &s.q, &s.lenc, &s.lenr, &s.locc, &s.locr, &s.iploc,
                    &s.iqloc, &s.ipinv, &s.iqinv}) {
        std::fill(v->begin(), v->end(), std::numeric_limits<std::int64_t>::min() / 16);
    }
}

struct FactorStorage : ::testing::Test {
    ~FactorStorage() override { BasisFactorSeam::reset(); }
    int spoiled = 0;
    void spoil_each() {
        BasisFactorSeam::before_factorization = [this](lusol::Factorization &f) {
            spoil(f);
            ++spoiled;
        };
    }
};

TEST_F(FactorStorage, NoSolveReadsWhatItsFactorizationHasNotWritten) {
    KernelWorkspace work;
    basis::BasisLayer layer;
    hven::detail::basis::Index updates = 0;
    for (std::uint64_t seed = 1; seed <= 80; ++seed) {
        SCOPED_TRACE(seed);
        // Every fourth one is large enough for refactorizations and long sequences of updates.
        const int n =
            seed % 4 == 0 ? 30 + static_cast<int>(seed % 11) : 1 + static_cast<int>(seed * 7 % 9);
        const Problem p = make(seed, n, seed % 4 == 0 ? 20 : static_cast<int>(seed * 5 % 7));
        BasisFactorSeam::reset();
        const Solved cold = solve(p, {}, nullptr);
        KernelStart seeded{StartKind::kSeeded, cold.r.x, cold.r.labels};
        KernelStart warm{StartKind::kWarm, cold.r.x, cold.r.labels};
        const bool labels = !cold.r.labels.state.empty();
        const Solved from_seed = labels ? solve(p, seeded, nullptr) : Solved{};
        const Solved from_labels = labels ? solve(p, warm, nullptr) : Solved{};
        updates += cold.r.iterations;

        spoil_each();
        expect_same(cold, solve(p, {}, nullptr));
        layer.restart({});
        expect_same(cold, solve_on(layer, p, {}, &work));
        if (labels) {
            expect_same(from_seed, solve(p, seeded, &work));
            expect_same(from_labels, solve(p, warm, &work));
        }
    }
    EXPECT_GT(spoiled, 500);
    EXPECT_GT(updates, 1000);
}

} // namespace
