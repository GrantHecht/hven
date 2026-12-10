// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <cmath>

#include <hven/detail/qp/walk/exact_sum.h>

// Error-free transformations are destroyed by reassociation and by contraction. The build compiles
// this TU strict (src/CMakeLists.txt) and the pragmas below hold it strict in every target that
// carries it; tests/qp/test_exact_sum.cpp proves the result (1e16 + 1 - 1e16 and random exactness).
#if defined(__clang__)
// File-scope strictness that holds in every target that compiles this TU (the production library
// and the HVEN_TESTING object library alike), whatever the target's own FP flags are.
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

namespace hven::detail {

void ExactSum::clear() {
    comp_.clear();
    refused_ = false;
}

void ExactSum::add(double v) {
    if (refused_) {
        return;
    }
    if (!std::isfinite(v)) {
        refused_ = true;
        return;
    }
    if (v == 0.0) {
        return;
    }
    // Shewchuk's Grow-Expansion with zero elimination; TwoSum is Knuth's six-operation form.
    std::size_t kept = 0;
    double q = v;
    for (std::size_t i = 0; i < comp_.size(); ++i) {
        const double e = comp_[i];
        const double s = q + e;
        const double bb = s - q;
        const double err = (q - (s - bb)) + (e - bb);
        if (!std::isfinite(s)) {
            refused_ = true;
            return;
        }
        q = s;
        if (err != 0.0) {
            comp_[kept++] = err;
        }
    }
    comp_.resize(kept);
    if (q != 0.0) {
        comp_.push_back(q);
    }
}

void ExactSum::add_product(double a, double y) {
    if (refused_) {
        return;
    }
    if (a == 0.0 || y == 0.0) {
        return;
    }
    const double p = a * y;
    if (!std::isfinite(p) || std::abs(p) < kMinProduct) {
        refused_ = true; // overflow, or underflow where the TwoProduct error term is inexact
        return;
    }
    const double err = std::fma(a, y, -p);
    add(p);
    add(err);
}

ExactSign ExactSum::sign() const noexcept {
    if (refused_) {
        return ExactSign::kRefused;
    }
    if (comp_.empty()) {
        return ExactSign::kZero;
    }
    return comp_.back() > 0.0 ? ExactSign::kPositive : ExactSign::kNegative;
}

} // namespace hven::detail
