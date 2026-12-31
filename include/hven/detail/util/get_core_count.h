// Derived from ASSET (AlabamaASRL/asset_asrl), https://github.com/AlabamaASRL/asset_asrl
// Copyright 2020-present The University of Alabama-Astrodynamics and Space Research Lab.
// Original developer: James B. Pezent. Licensed under the Apache License, Version 2.0
// (notices/asset-apache2.txt).
//
// Modified in hven. Copyright 2026-present Grant R. Hecht. Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <set>
#include <string_view>

namespace hven::detail {

/// @brief Return the number of physical CPU cores on the current machine that
///        this process may use. The count is taken once, at the first call.
///
/// On Linux, counts the distinct physical cores among the CPUs in the main
/// thread's affinity mask (so `taskset`, a batch job or a container CPU set
/// lowers the count, while a pinned worker asking first does not), using
/// platform-specific APIs to query the physical core count. Falls back to
/// `std::thread::hardware_concurrency()`, or the number of CPUs the mask allows
/// when it is known, when the platform query is unavailable or fails.
///
/// @return The usable physical core count, never below 1.
int get_core_count();

/// @brief Count the distinct `(physical id, core id)` pairs in the text of
///        `/proc/cpuinfo`, over the processor blocks whose `processor` number is
///        in @p allowed_cpus.
///
/// @param cpuinfo           Text of `/proc/cpuinfo`.
/// @param allowed_cpus      CPU numbers the process may use; empty means no
///                          restriction is known.
/// @param fallback          Value returned (at least 1) for an unreadable or
///                          unusual file (a non-empty line without a colon, or
///                          no core ids).
/// @return The distinct physical-core count, or @p fallback; never below 1.
int core_count_from_cpuinfo(std::string_view cpuinfo, const std::set<int> &allowed_cpus,
                            int fallback);

} // namespace hven::detail
