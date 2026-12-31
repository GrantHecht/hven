// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_dump_writer.h -- the QP dump writer behind SqpAdvancedOptions::qp_dump_directory.
//
// One text file per qualifying solve of the walk or of the active-set kernel, format and file name
// in docs/qp-dump-format.md.
// A file is written to a temporary name and linked into place; an existing file of the final
// name is never replaced. Library code does not print: a directory that cannot be created or a
// file that cannot be written or already exists throws QpDumpError naming the path.

#include <cstdint>
#include <stdexcept>
#include <string>

#include <hven/core/solver_counters.h>
#include <hven/detail/qp/qp_experimental.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/qp_solve_overrides.h>
#include <hven/qp/qp_options.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

/// @brief A dump file the caller asked for could not be written. A type of its own, so that the SQP
///        driver can tell it from a failure of the solve (detail/sqp/inner_boundary.h); a caller
///        sees a std::runtime_error.
class QpDumpError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/// @brief Where dumps go and which solves qualify. `dir` empty or `policy == kOff` is off.
struct QpDumpConfig {
    std::string dir;
    QpDumpPolicy policy = QpDumpPolicy::kOff;
    std::uint64_t solver_id = 0; ///< The driver's token in the file name.
    bool enabled() const noexcept { return !dir.empty() && policy != QpDumpPolicy::kOff; }
};

/// @brief The file-name tag of the next QP solve; set by the driver before each solve. A walk solve
///        resets `site` to the default after it.
struct QpDumpTag {
    Index depth = 0;  ///< 0 the primary driver, 1 the restoration sub-driver.
    Index major = -1; ///< The driver's major iteration; -1 untagged.
    std::string site =
        "qp"; ///< `main`, `soc`, `retry`, `fallback`, `rung<k>`, `end`: [A-Za-z0-9_].
};

/// @brief One finished solve, as the writer needs it.
struct QpDumpSolve {
    const QpProblem *qp = nullptr;
    const QpOptions *opts = nullptr; ///< The engine's options as constructed.
    /// The engine's resolved experimental configuration, written as the `experimental` line
    /// (version 2); required (null throws std::invalid_argument).
    const QpExperimental *experimental = nullptr;
    int threads = 0;
    const QpSolveOverrides *overrides = nullptr;
    bool warm = false;
    const QpSolution *seed = nullptr; ///< Null on a cold solve.
    bool hot = false;
    QpStatus status = QpStatus::kOptimal;
    const QpCounters *counters = nullptr;
    Index max_iter = 0; ///< The cap the solve ran at.
    const Vec *x_final = nullptr;
    /// The solve's terminal certificate reading; a failed one adds `tcr=<reason>` to the result
    /// line (absent otherwise, so a dump without a failed reading is byte-identical).
    const TerminalCertificate *certificate = nullptr;
};

/// @brief A process-unique driver token for QpDumpConfig::solver_id.
std::uint64_t next_qp_dump_solver_id() noexcept;

/// @brief True iff @p cfg asks for a dump of a solve that ended @p status.
bool qp_dump_wanted(const QpDumpConfig &cfg, QpStatus status) noexcept;

/// @brief Writes the dump file; returns its path.
/// Writes version 2 (`D4QP 2`, docs/qp-dump-format.md).
/// @throws QpDumpError if the directory cannot be created, the file cannot be written,
///         or a file of that name exists; std::invalid_argument if `s.experimental` is null.
std::string write_qp_dump(const QpDumpConfig &cfg, const QpDumpTag &tag, const QpDumpSolve &s);

} // namespace hven::detail
