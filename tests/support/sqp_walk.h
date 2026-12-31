// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <hven/experimental/options.h>
#include <hven/sqp/sqp_options.h>

namespace hven::test_support {

inline SqpOptions with_sqp_walk(SqpOptions opts = {}) {
    opts.experimental.set<experimental::SqpActiveSetKernel>(false);
    return opts;
}

} // namespace hven::test_support
