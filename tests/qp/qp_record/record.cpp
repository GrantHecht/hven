// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// record.cpp -- records the standing set of QP subproblems (README.md). A tool, not a test:
//
//   hven_qp_record FOLDER [--problem NAME]...
//   hven_qp_record --check FOLDER
//
// FOLDER is new or empty. The default is every problem of record.h. Exit code:
// 0 done, 1 a failed check or an error, 2 a wrong command line, 3 a reserved problem was named.

#include "qp/qp_record/record.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#if !defined(HVEN_USE_ACCELERATE_LAPACK)
#include <mkl_service.h>
#endif
#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

#include "qp_record_commit.h"

namespace {

constexpr const char *kNotRecorded = "not recorded";

std::string processor_name() {
#if defined(__APPLE__)
    char name[256] = {};
    std::size_t size = sizeof(name) - 1;
    if (sysctlbyname("machdep.cpu.brand_string", name, &size, nullptr, 0) == 0) {
        return name;
    }
#elif defined(__linux__)
    std::ifstream in("/proc/cpuinfo");
    for (std::string line; std::getline(in, line);) {
        const auto colon = line.find(": ");
        if (line.starts_with("model name") && colon != std::string::npos) {
            return line.substr(colon + 2);
        }
    }
#endif
    return kNotRecorded;
}

std::string linear_algebra() {
#if defined(HVEN_USE_ACCELERATE_LAPACK)
    return fmt::format("Accelerate, version {}", kNotRecorded);
#else
    char version[256] = {};
    mkl_get_version_string(version, static_cast<int>(sizeof(version) - 1));
    const std::string text = version;
    return text.substr(0, text.find_last_not_of(' ') + 1);
#endif
}

std::string header_text(const std::vector<std::string> &args) {
#if defined(__APPLE__)
    const char *system = "macOS";
#elif defined(_WIN32)
    const char *system = "Windows";
#else
    const char *system = "Linux";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    const char *machine = "aarch64";
#else
    const char *machine = "x86_64";
#endif
#if defined(_MSC_VER) && !defined(__clang__)
    const std::string compiler = fmt::format("MSVC {}", _MSC_VER);
#else
    const std::string compiler = __VERSION__;
#endif
#ifdef NDEBUG
    const char *asserts = "off";
#else
    const char *asserts = "on";
#endif
    // The folder is not named: its path may hold a user's name.
    std::string command = "hven_qp_record FOLDER";
    for (std::size_t i = 1; i < args.size(); ++i) {
        command += " " + args[i];
    }
    const std::chrono::year_month_day today{
        std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())};
    return fmt::format("commit {}\ndate {}-{:02}-{:02} UTC\ncompiler {}\nplatform {} {}\n"
                       "processor {}\nlinear_algebra {}\nfp_mode {}\nasserts {}\nengine {}\n"
                       "command {}\n",
                       HVEN_QP_RECORD_COMMIT, static_cast<int>(today.year()),
                       static_cast<unsigned>(today.month()), static_cast<unsigned>(today.day()),
                       compiler, system, machine, processor_name(), linear_algebra(),
                       HVEN_QP_RECORD_FP_MODE, asserts, hven::qp_record::kEngine, command);
}

int usage() {
    std::fputs("usage: hven_qp_record FOLDER [--problem NAME]...\n"
               "       hven_qp_record --check FOLDER\n",
               stderr);
    return 2;
}

} // namespace

int main(int argc, char **argv) {
    namespace qr = hven::qp_record;
    const std::vector<std::string> args(argv + 1, argv + argc);
#if defined(__APPLE__)
    // Accelerate runs its own threads whatever SqpOptions says, and its results then differ from
    // process to process in the last bits. Set before the first call into it.
    setenv("VECLIB_MAXIMUM_THREADS", "1", 1);
#endif
    try {
        if (args.size() == 2 && args[0] == "--check") {
            std::size_t qps = 0;
            const auto wrong = qr::check(args[1], qps);
            for (const std::string &w : wrong) {
                std::cout << w << '\n';
            }
            std::cout << "QPs: " << qps << ", faults: " << wrong.size() << '\n';
            return wrong.empty() ? 0 : 1;
        }
        if (args.empty() || args[0].starts_with("--")) {
            return usage();
        }
        std::vector<std::string> only;
        for (std::size_t i = 1; i < args.size(); i += 2) {
            if (i + 1 == args.size() || args[i] != "--problem") {
                return usage();
            }
            if (qr::is_reserved(args[i + 1])) {
                std::cerr << "hven_qp_record: " << args[i + 1]
                          << " is reserved for final evaluation\n";
                return 3;
            }
            only.push_back(args[i + 1]);
        }
        qr::record(args[0], only, header_text(args), std::cout);
    } catch (const std::exception &e) {
        std::cerr << "hven_qp_record: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
