// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// get_core_count (hven/detail/util/get_core_count.h): the physical-core probe is taken once per
// process, so every call -- on any thread -- returns the same value, and that value is a usable
// thread cap: at least 1, at most the logical concurrency.

#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#include <unistd.h>
#endif

#include <gtest/gtest.h>

#include <hven/detail/util/get_core_count.h>

namespace {

TEST(CoreCount, IsAtLeastOneAndNeverAboveTheLogicalConcurrency) {
    const int n = hven::detail::get_core_count();
    EXPECT_GE(n, 1);
    const auto logical = static_cast<int>(std::thread::hardware_concurrency());
    if (logical > 0) {
        EXPECT_LE(n, logical);
    }
}

#if defined(__linux__)
// The line-by-line stream parse the production probe replaced, kept here as the reference: the
// buffered scan must return exactly what it returned on this machine under the same affinity mask.
int reference_linux_core_count() {
    const int tcount = static_cast<int>(std::thread::hardware_concurrency());
    std::set<int> allowed;
    bool mask_known = false;
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (sched_getaffinity(getpid(), sizeof(mask), &mask) == 0) {
        for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
            if (CPU_ISSET(cpu, &mask)) {
                allowed.insert(cpu);
            }
        }
        mask_known = !allowed.empty();
    }
    const int fallback = mask_known ? static_cast<int>(allowed.size()) : tcount;
    const auto trim = [](std::string &s) {
        s.erase(s.begin(), std::find_if(s.begin(), s.end(),
                                        [](unsigned char ch) { return !std::isspace(ch); }));
        s.erase(
            std::find_if(s.rbegin(), s.rend(), [](unsigned char ch) { return !std::isspace(ch); })
                .base(),
            s.end());
    };
    std::ifstream in("/proc/cpuinfo");
    std::set<std::pair<int, int>> cores;
    std::pair<int, int> current{0, 0};
    std::string line;
    bool have_processor = false;
    bool block_allowed = allowed.empty();
    int physical = 0;
    if (!in.good()) {
        physical = fallback;
    }
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        const auto pos = line.find(':');
        if (pos == std::string::npos) {
            physical = fallback;
            break;
        }
        std::string key = line.substr(0, pos);
        std::string value = line.erase(0, pos + 1);
        trim(key);
        trim(value);
        if (key == "processor") {
            have_processor = true;
            block_allowed = allowed.empty() || allowed.count(std::atoi(value.c_str())) != 0;
        } else if (key == "physical id") {
            current.first = std::atoi(value.c_str());
        } else if (key == "core id") {
            current.second = std::atoi(value.c_str());
            if (allowed.empty() || (have_processor && block_allowed)) {
                cores.insert(current);
            }
        }
    }
    if (physical == 0) {
        physical = cores.empty() ? fallback : static_cast<int>(cores.size());
    }
    int c = std::max(1, physical);
    if (!mask_known && tcount > 0) {
        c = std::min(tcount, c);
    }
    return std::max(1, c);
}

TEST(CoreCount, MatchesTheStreamParseOfProcCpuinfoOnThisMachine) {
    EXPECT_EQ(hven::detail::get_core_count(), reference_linux_core_count());
}

TEST(CoreCount, PureParseCountsTwoSocketsHyperthreadsAndMasks) {
    const std::string cpuinfo = "processor : 0\nphysical id : 0\ncore id : 0\n"
                                "processor : 1\nphysical id : 0\ncore id : 0\n"
                                "processor : 2\nphysical id : 0\ncore id : 1\n"
                                "processor : 3\nphysical id : 0\ncore id : 1\n"
                                "processor : 4\nphysical id : 1\ncore id : 0\n"
                                "processor : 5\nphysical id : 1\ncore id : 0\n"
                                "processor : 6\nphysical id : 1\ncore id : 1\n"
                                "processor : 7\nphysical id : 1\ncore id : 1\n";
    using hven::detail::core_count_from_cpuinfo;
    // Two sockets, two physical cores each, two hyperthreads per core.
    EXPECT_EQ(core_count_from_cpuinfo(cpuinfo, {}, 99), 4);
    // One thread of each of two distinct cores.
    EXPECT_EQ(core_count_from_cpuinfo(cpuinfo, {0, 2}, 99), 2);
    // Both threads of one core.
    EXPECT_EQ(core_count_from_cpuinfo(cpuinfo, {0, 1}, 99), 1);
    // One thread of three distinct cores across both sockets.
    EXPECT_EQ(core_count_from_cpuinfo(cpuinfo, {0, 2, 4}, 99), 3);
}

TEST(CoreCount, PureParseFallsBackForMissingCoreIdsAndEmptyText) {
    using hven::detail::core_count_from_cpuinfo;
    const std::string no_core_ids = "processor : 0\nphysical id : 0\nflags : fpu vme\n\n"
                                    "processor : 1\nphysical id : 0\nflags : fpu vme\n";
    EXPECT_EQ(core_count_from_cpuinfo(no_core_ids, {0, 1}, 7), 7);
    EXPECT_EQ(core_count_from_cpuinfo(no_core_ids, {}, 7), 7);
    EXPECT_EQ(core_count_from_cpuinfo("", {}, 7), 7);
    EXPECT_EQ(core_count_from_cpuinfo("", {0, 1}, 7), 7);
    EXPECT_EQ(core_count_from_cpuinfo("processor 0\n", {0}, 7), 7);
}
#endif

#if defined(__linux__)
/// A number from /sys/devices/system/cpu/cpu<cpu>/topology/, or -1.
int topology(int cpu, const char *entry) {
    std::ifstream in("/sys/devices/system/cpu/cpu" + std::to_string(cpu) + "/topology/" + entry);
    int value = -1;
    in >> value;
    return in ? value : -1;
}

/// Whether `/proc/cpuinfo` names a `core id` entry.
bool cpuinfo_names_core_ids() {
    std::ifstream in("/proc/cpuinfo");
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("core id") == 0 && line.find(':') != std::string::npos)
            return true;
    }
    return false;
}

/// Restricts this process to `cpus` and returns the count it then takes, or -1.
int count_restricted_to(const std::vector<int> &cpus) {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    for (const int cpu : cpus)
        CPU_SET(cpu, &mask);
    if (sched_setaffinity(getpid(), sizeof(mask), &mask) != 0)
        return -1;
    return hven::detail::get_core_count();
}

// A container or a CI machine can hand a process two of the machine's cores. The count is taken
// once per process, so each mask is set in a child that starts the test program anew.
TEST(CoreCountDeathTest, ARestrictedAffinityMaskLimitsTheCount) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    cpu_set_t mask;
    CPU_ZERO(&mask);
    if (sched_getaffinity(getpid(), sizeof(mask), &mask) != 0)
        GTEST_SKIP() << "the system refuses sched_getaffinity";
    if (sched_setaffinity(getpid(), sizeof(mask), &mask) != 0)
        GTEST_SKIP() << "the system refuses sched_setaffinity";
    int first = -1, sibling = -1, other = -1;
    std::pair<int, int> core;
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &mask))
            continue;
        const std::pair<int, int> here{topology(cpu, "physical_package_id"),
                                       topology(cpu, "core_id")};
        if (first < 0) {
            first = cpu;
            core = here;
        } else if (here == core) {
            sibling = cpu;
        } else if (other < 0) {
            other = cpu;
        }
    }
    ASSERT_GE(first, 0);
    EXPECT_EXIT(std::_Exit(count_restricted_to({first}) == 1 ? 0 : 1), testing::ExitedWithCode(0),
                "");
    if (core.first < 0 || core.second < 0 || !cpuinfo_names_core_ids())
        GTEST_SKIP() << "the system names no cores";
    if (sibling >= 0) {
        EXPECT_EXIT(std::_Exit(count_restricted_to({first, sibling}) == 1 ? 0 : 1),
                    testing::ExitedWithCode(0), "");
    }
    if (other >= 0) {
        EXPECT_EXIT(std::_Exit(count_restricted_to({first, other}) == 2 ? 0 : 1),
                    testing::ExitedWithCode(0), "");
    }
}
#endif

TEST(CoreCount, RepeatedCallsAndConcurrentCallsAgree) {
    const int first = hven::detail::get_core_count();
    for (int i = 0; i < 50; ++i) {
        EXPECT_EQ(hven::detail::get_core_count(), first);
    }
    std::vector<int> seen(8, 0);
    std::vector<std::thread> threads;
    threads.reserve(seen.size());
    for (std::size_t t = 0; t < seen.size(); ++t) {
        threads.emplace_back([&seen, t] { seen[t] = hven::detail::get_core_count(); });
    }
    for (auto &th : threads) {
        th.join();
    }
    for (const int v : seen) {
        EXPECT_EQ(v, first);
    }
}

} // namespace
