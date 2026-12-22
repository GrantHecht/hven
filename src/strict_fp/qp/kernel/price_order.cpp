// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// price_order.cpp -- detail/qp/kernel/price_order.h. A strict floating-point translation unit: each
// operation is one IEEE operation, in the written order.

#include <cmath>
#include <cstddef>

#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/price_order.h>

#if defined(__clang__)
#pragma float_control(precise, on)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif

// The arithmetic stands in a function of its own that is not inlined, so that none of it can move
// across the guard's writes of the control register.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_CERT_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_CERT_NOINLINE __declspec(noinline)
#else
#define HVEN_CERT_NOINLINE
#endif

namespace hven::detail::cert {

namespace {

HVEN_CERT_NOINLINE std::int64_t first_body(std::span<const WeightedAmount> candidates) {
    std::int64_t best = -1;
    double best_score = 0.0;
    std::int64_t best_key = 0;
    for (std::size_t c = 0; c < candidates.size(); ++c) {
        const WeightedAmount &q = candidates[c];
        const double score = std::fabs(q.amount) / q.weight;
        // The first one is taken without a comparison: its score can be 0.
        if (best < 0 || score > best_score || (score == best_score && q.key < best_key)) {
            best = static_cast<std::int64_t>(c);
            best_score = score;
            best_key = q.key;
        }
    }
    return best;
}

} // namespace

std::int64_t first_in_price_order(std::span<const WeightedAmount> candidates) {
    const FpEnvGuard guard;
    return first_body(candidates);
}

} // namespace hven::detail::cert
