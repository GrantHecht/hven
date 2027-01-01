// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace hven::test_support {

/// The SQP driver's files, names relative to src/sqp.
inline std::vector<std::string> sqp_driver_file_names() {
    return {"driver/sqp_elastic_ladder.cpp",
            "driver/sqp_elastic_ladder.h",
            "driver/sqp_evaluation.cpp",
            "driver/sqp_evaluation.h",
            "driver/sqp_major.cpp",
            "driver/sqp_qp_engines.cpp",
            "driver/sqp_qp_engines.h",
            "driver/sqp_qp_failure.cpp",
            "driver/sqp_record.cpp",
            "driver/sqp_record.h",
            "driver/sqp_restoration.cpp",
            "driver/sqp_scaled_solve.cpp",
            "driver/sqp_solver.cpp",
            "driver/sqp_solver_internal.h",
            "driver/sqp_solver_state.h",
            "driver/sqp_start.cpp",
            "driver/sqp_start.h",
            "driver/sqp_subproblem.cpp",
            "driver/sqp_subproblem.h",
            "driver/sqp_termination.cpp"};
}

struct SqpDriverFile {
    std::string name;
    std::string text;
};

inline std::vector<SqpDriverFile> read_sqp_driver_files(const std::filesystem::path &src_root) {
    std::vector<SqpDriverFile> files;
    for (const std::string &name : sqp_driver_file_names()) {
        const std::filesystem::path path = src_root / "sqp" / name;
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            throw std::runtime_error("cannot open SQP driver file: " + path.string());
        }
        std::ostringstream body;
        body << in.rdbuf();
        SqpDriverFile file{name, body.str()};
        if (file.text.empty()) {
            throw std::runtime_error("empty SQP driver file: " + path.string());
        }
        files.push_back(std::move(file));
    }
    return files;
}

/// Whether a source text belongs to the SQP driver.
inline bool belongs_to_sqp_driver(const std::string &text) {
    return text.find("SqpSolverImpl::") != std::string::npos ||
           text.find("\"sqp_solver_internal.h\"") != std::string::npos ||
           text.find("\"sqp_solver_state.h\"") != std::string::npos;
}

/// .cpp and .h files under src_root / "sqp" that are not listed and either stand in driver/ or
/// belong to the driver.
inline std::vector<std::string> unlisted_sqp_driver_files(const std::filesystem::path &src_root) {
    const std::filesystem::path dir = src_root / "sqp";
    const std::vector<std::string> listed = sqp_driver_file_names();
    std::vector<std::string> out;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(dir)) {
        if (!entry.is_regular_file()) {
            continue;
        }
        const std::string ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".h") {
            continue;
        }
        const std::string name = entry.path().lexically_relative(dir).generic_string();
        if (std::find(listed.begin(), listed.end(), name) != listed.end()) {
            continue;
        }
        std::ifstream in(entry.path(), std::ios::binary);
        if (!in) {
            throw std::runtime_error("cannot open SQP driver file: " + entry.path().string());
        }
        std::ostringstream body;
        body << in.rdbuf();
        if (name.starts_with("driver/") || belongs_to_sqp_driver(body.str())) {
            out.push_back(name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace hven::test_support
