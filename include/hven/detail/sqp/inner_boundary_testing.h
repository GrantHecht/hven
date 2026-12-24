// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// inner_boundary_testing.h -- the inner boundary's injector (inner_boundary.h).
// Compiles to nothing unless HVEN_TESTING is defined, which only the standalone seam-test
// executables do (docs/testing.md, "Seam tests").

#ifdef HVEN_TESTING

#include <array>
#include <cstddef>
#include <functional>

#include <hven/detail/sqp/ladder_testing.h>

namespace hven::detail {
enum class InnerPlace : int;
} // namespace hven::detail

namespace hven::detail::testing {

/// Throws from inside one of the driver's calls into a QP engine or the equality basis, as that
/// engine would: no small problem makes a sound engine throw at a chosen place.
struct InnerThrowSeam {
    /// kInnerPlaces of inner_boundary.h, which includes this header (asserted there).
    static constexpr std::size_t kPlaces = 31;
    /// Throws what the engine is to throw; empty = off.
    static inline std::function<void()> throw_this;
    static inline InnerPlace place{};
    /// Only calls of a restoration sub-solve; otherwise only the main solve's.
    static inline bool in_restoration = false;
    /// Throw when the engine has finished its work, not before it starts: its state is then the
    /// one a completed solve leaves.
    static inline bool after_the_call = false;
    /// Let this many calls at the place through first.
    static inline int skip = 0;
    /// Then throw at this many calls; negative = at every one.
    static inline int times = 1;
    /// How often it threw (read by the test).
    static inline int thrown = 0;
    /// How many calls each place made, main solve and restoration (read by the test).
    static inline std::array<int, kPlaces> calls{};
    static inline std::array<int, kPlaces> restoration_calls{};

    static void visit(InnerPlace at, bool after) {
        const bool nested = SqpLadderSeam::sub_driver_depth > 0;
        if (!after) {
            ++(nested ? restoration_calls : calls)[static_cast<std::size_t>(at)];
        }
        if (!throw_this || at != place || nested != in_restoration || after != after_the_call ||
            times == 0) {
            return;
        }
        if (skip > 0) {
            --skip;
            return;
        }
        if (times > 0) {
            --times;
        }
        ++thrown;
        throw_this();
    }

    static void reset() {
        throw_this = nullptr;
        place = InnerPlace{};
        in_restoration = false;
        after_the_call = false;
        skip = 0;
        times = 1;
        thrown = 0;
        calls.fill(0);
        restoration_calls.fill(0);
    }
};

} // namespace hven::detail::testing

#endif
