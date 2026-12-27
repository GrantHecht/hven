// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// record.cpp -- records the standing set of QP subproblems (README.md). A tool, not a test:
//
//   hven_qp_record FOLDER [--hessian exact|qn|both] [--problem NAME]...
//   hven_qp_record --check FOLDER
//
// FOLDER is new or empty. The default is --hessian both and every problem of record.h. Exit code:
// 0 done, 1 a failed check or an error, 2 a wrong command line, 3 a reserved problem was named.

#include "qp/qp_record/record.h"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "qp_record_commit.h"

namespace {

std::string header_text(int argc, char **argv) {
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
    std::string command;
    for (int i = 0; i < argc; ++i) {
        command += fmt::format("{}{}", i == 0 ? "" : " ", argv[i]);
    }
    return fmt::format("commit {}\ncompiler {}\nplatform {} {}\nfp_mode {}\nasserts {}\n"
                       "engine {}\ncommand {}\n",
                       HVEN_QP_RECORD_COMMIT, compiler, system, machine, HVEN_QP_RECORD_FP_MODE,
                       asserts, hven::qp_record::kEngine, command);
}

int usage() {
    std::fputs("usage: hven_qp_record FOLDER [--hessian exact|qn|both] [--problem NAME]...\n"
               "       hven_qp_record --check FOLDER\n",
               stderr);
    return 2;
}

} // namespace

int main(int argc, char **argv) {
    using hven::SqpHessianMode;
    namespace qr = hven::qp_record;
    const std::vector<std::string> args(argv + 1, argv + argc);
#if defined(__APPLE__)
    // Accelerate runs its own threads whatever SqpOptions says, and its results then differ from
    // process to process in the last bits. Set before the first call into it.
    setenv("VECLIB_MAXIMUM_THREADS", "1", 1);
#endif
    try {
        if (args.size() == 2 && args[0] == "--check") {
            const auto wrong = qr::check(args[1]);
            for (const std::string &w : wrong) {
                std::cout << w << '\n';
            }
            return wrong.empty() ? 0 : 1;
        }
        if (args.empty() || args[0].starts_with("--")) {
            return usage();
        }
        std::vector<SqpHessianMode> hessians{SqpHessianMode::kExact, SqpHessianMode::kLbfgsDamped};
        std::vector<std::string> only;
        for (std::size_t i = 1; i < args.size(); i += 2) {
            if (i + 1 == args.size()) {
                return usage();
            }
            const std::string &value = args[i + 1];
            if (args[i] == "--problem") {
                if (qr::is_reserved(value)) {
                    std::cerr << "hven_qp_record: " << value
                              << " is reserved for final evaluation\n";
                    return 3;
                }
                only.push_back(value);
            } else if (args[i] == "--hessian" && value == "exact") {
                hessians = {SqpHessianMode::kExact};
            } else if (args[i] == "--hessian" && value == "qn") {
                hessians = {SqpHessianMode::kLbfgsDamped};
            } else if (args[i] != "--hessian" || value != "both") {
                return usage();
            }
        }
        qr::record(args[0], only, hessians, std::cout);
        std::ofstream header(qr::fs::path(args[0]) / qr::kHeader, std::ios::binary);
        header << header_text(argc, argv);
        header.close();
        if (!header) {
            std::cerr << "hven_qp_record: cannot write the header\n";
            return 1;
        }
    } catch (const std::exception &e) {
        std::cerr << "hven_qp_record: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
