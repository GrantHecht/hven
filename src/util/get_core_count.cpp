// Copyright (C) 2001-2003
// William E. Kempf
// Copyright (C) 2007-8 Anthony Williams
// (C) Copyright 2011-2012 Vicente J. Botet Escriba
// (C) Copyright 2007 David Deakins
// (C) Copyright 2007 Anthony Williams
//
//  Distributed under the Boost Software License, Version 1.0. (See accompanying
//  file LICENSE_1_0.txt or copy at http://www.boost.org/LICENSE_1_0.txt)
//
// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <hven/detail/util/get_core_count.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define VC_EXTRALEAN
#include <Windows.h>
#include <malloc.h>
#include <stdio.h>
#include <tchar.h>
#endif // _WIN32

#if defined(__APPLE__) || defined(__FreeBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#endif
#if defined(__linux__)
#include <sched.h>
#include <unistd.h>
#endif

int hven::detail::core_count_from_cpuinfo(std::string_view cpuinfo,
                                          const std::set<int> &allowed_cpus, int fallback) {
    if (cpuinfo.empty()) {
        return std::max(1, fallback);
    }
    try {
        std::set<std::pair<int, int>> cores; // [physical id, core id]
        std::pair<int, int> current{0, 0};
        bool have_processor = false;
        bool block_allowed = allowed_cpus.empty();
        const char *const end = cpuinfo.data() + cpuinfo.size();
        const char *line = cpuinfo.data();
        while (line < end) {
            const char *eol = static_cast<const char *>(
                std::memchr(line, '\n', static_cast<std::size_t>(end - line)));
            if (eol == nullptr) {
                eol = end;
            }
            const char *a = line;
            const char *z = eol;
            while (a < z && std::isspace(static_cast<unsigned char>(*a))) {
                ++a;
            }
            // The stream version skipped only lines that were EMPTY; a line of
            // whitespace has no colon and so falls back, which this keeps.
            if (line == eol) {
                line = eol + 1;
                continue;
            }
            const char *colon = static_cast<const char *>(
                std::memchr(line, ':', static_cast<std::size_t>(eol - line)));
            if (colon == nullptr) {
                return std::max(1, fallback);
            }
            const char *ke = colon;
            while (ke > a && std::isspace(static_cast<unsigned char>(*(ke - 1)))) {
                --ke;
            }
            const auto klen = static_cast<std::size_t>(ke - a);
            const bool is_processor = klen == 9 && std::memcmp(a, "processor", 9) == 0;
            const bool is_phys = klen == 11 && std::memcmp(a, "physical id", 11) == 0;
            const bool is_core = klen == 7 && std::memcmp(a, "core id", 7) == 0;
            if (is_processor || is_phys || is_core) {
                std::string value(colon + 1, eol);
                const int v = std::atoi(
                    value.c_str()); // atoi skips leading space and stops at the first non-digit
                if (is_processor) {
                    have_processor = true;
                    block_allowed = allowed_cpus.empty() || allowed_cpus.count(v) != 0;
                } else if (is_phys) {
                    current.first = v;
                } else {
                    current.second = v;
                    if (allowed_cpus.empty() || (have_processor && block_allowed)) {
                        cores.insert(current);
                    }
                }
            }
            line = eol + 1;
        }
        return cores.size() != 0 ? int(cores.size()) : std::max(1, fallback);
    } catch (...) {
        return std::max(1, fallback);
    }
}

int hven::detail::get_core_count() {

    const int tcount = static_cast<int>(std::thread::hardware_concurrency());
    const auto at_most_logical = [tcount](int cores) {
        return tcount > 0 ? std::min(tcount, cores) : cores;
    };

#if defined(_WIN32)

    auto Run = [tcount, at_most_logical]() {
        try {
            unsigned cores = 0;
            DWORD size = 0;
            GetLogicalProcessorInformation(NULL, &size);
            if (ERROR_INSUFFICIENT_BUFFER != GetLastError())
                return tcount;
            const size_t Elements = size / sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);

            std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> buffer(Elements);
            if (GetLogicalProcessorInformation(&buffer.front(), &size) == FALSE)
                return tcount;

            // Only cores that this process may run on. The mask is zero, so without a say, for a
            // process whose threads span several processor groups.
            DWORD_PTR usable = 0, installed = 0;
            if (GetProcessAffinityMask(GetCurrentProcess(), &usable, &installed) == FALSE)
                usable = 0;
            for (size_t i = 0; i < Elements; ++i) {
                if (buffer[i].Relationship == RelationProcessorCore &&
                    (usable == 0 || (buffer[i].ProcessorMask & usable) != 0))
                    ++cores;
            }
            return at_most_logical(int(cores));

        } catch (...) {
            return tcount;
        }
    };

#elif defined(__linux__)

    auto Run = [tcount, at_most_logical]() {
        try {
            // Adapted from boost::thread::physical_concurrency
            // (boostorg/thread, pthread/thread.cpp), modified to work without
            // boost.

            struct AffinitySet {
                cpu_set_t *set = nullptr;
                explicit AffinitySet(unsigned cpus) : set(CPU_ALLOC(cpus)) {}
                ~AffinitySet() {
                    if (set != nullptr) {
                        CPU_FREE(set);
                    }
                }
                AffinitySet(const AffinitySet &) = delete;
                AffinitySet &operator=(const AffinitySet &) = delete;
            };

            // Take the affinity mask of the MAIN thread with getpid(), so that a
            // pinned worker thread that asks first does not shrink the answer for
            // the whole process. The mask starts at 1024 CPUs and doubles when the
            // kernel's mask is wider (sched_getaffinity returns EINVAL), up to
            // 65536; a refused call or a wider mask leaves the restriction unknown.
            std::set<int> allowed_cpus;
            bool mask_known = false;
            for (unsigned cpus = 1024; cpus <= 65536; cpus *= 2) {
                AffinitySet mask(cpus);
                if (mask.set == nullptr) {
                    break;
                }
                const std::size_t size = CPU_ALLOC_SIZE(cpus);
                CPU_ZERO_S(size, mask.set);
                if (sched_getaffinity(getpid(), size, mask.set) != 0) {
                    if (errno != EINVAL) {
                        break;
                    }
                    continue;
                }
                for (unsigned cpu = 0; cpu < cpus; ++cpu) {
                    if (CPU_ISSET_S(cpu, size, mask.set)) {
                        allowed_cpus.insert(static_cast<int>(cpu));
                    }
                }
                mask_known = !allowed_cpus.empty();
                break;
            }
            // Where the fallback used to be hardware_concurrency(), use the number
            // of allowed CPUs when the mask is known.
            const int fallback = mask_known ? static_cast<int>(allowed_cpus.size()) : tcount;

            // Same reading and fallback as the line-by-line stream parse this
            // replaced (every "physical id" / "core id" pair counted once; a
            // non-empty line with no colon, or no core id anywhere, falls back),
            // but read as one buffer and scanned in place: the stream version copied
            // every line (the long "flags" lines included) and cost ~0.28M
            // instructions on a 16-thread machine.
            std::FILE *fp = std::fopen("/proc/cpuinfo", "r");
            if (fp == nullptr) {
                return fallback;
            }
            std::string text;
            {
                char buf[8192];
                std::size_t got = 0;
                while ((got = std::fread(buf, 1, sizeof(buf), fp)) > 0) {
                    text.append(buf, got);
                }
                std::fclose(fp);
            }
            const int cores = core_count_from_cpuinfo(text, allowed_cpus, fallback);
            return mask_known ? cores : at_most_logical(cores);
        } catch (...) {
            return tcount;
        }
    };

#elif defined(__APPLE__)
    auto Run = [tcount, at_most_logical]() {
        int count;
        size_t size = sizeof(count);
        int result = sysctlbyname("hw.physicalcpu", &count, &size, NULL, 0);
        if (result == 0)
            return at_most_logical(count);
        return tcount;
    };

#else
    auto Run = [tcount]() { return tcount; };
#endif

    // Taken once per process: the interior-point solver asks for it at every
    // solve, and the probe costs ~0.28M instructions of the ~0.65M a tiny
    // solve takes. An affinity mask changed after the first call is not seen.
    static const int probed = std::max(1, Run());
    return probed;
}
