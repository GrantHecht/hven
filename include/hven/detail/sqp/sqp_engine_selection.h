// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

namespace hven {
struct SqpOptions;
namespace detail {
struct QpExperimental;
bool select_active_set_kernel(const SqpOptions &opts, const QpExperimental &qp);
} // namespace detail
} // namespace hven
