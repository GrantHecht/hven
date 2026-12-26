// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The main QP subproblems the SQP driver has asked and left without a judged step, since
///        the last step the globalization judged (library-internal).
///
/// A step within the no-motion tolerance is committed without a judgement, so nothing keeps the
/// driver from asking a QP it has asked before. Where one comes up again with every input equal bit
/// for bit, the multipliers are estimated anew (SqpSolverImpl::fit_standing_prices). If that does
/// not end the solve, the QP is solved once more by an engine that keeps nothing from earlier QPs
/// but the warm start of the driver, once until a step is judged again; the next repeat ends the
/// solve.
///
/// When. A subproblem is remembered where the driver leaves it unjudged and goes on -- a step
/// committed without a judgement, a retry after a failed subproblem, a refused walk step, a
/// hand-off of the equality basis -- before anything it was asked with changes. A subproblem is
/// compared only while the list holds one, so a solve whose every step is judged builds no key.
///
/// What is compared. The subproblem's g, J, right-hand sides and box are the model's at x, and its
/// exact Hessian the model's at (x, lambda), so x and lambda stand for them; the quasi-Newton
/// Hessian is compared as the lift the subproblem sees; the rest of the inputs are listed in
/// SubproblemKey. One checksum of the subproblem's data and of the key is kept per entry, and the
/// keys are compared only where checksums agree. The subproblem's data are in the checksum alone:
/// where a model answers differently at the same x the checksum will in general differ, and the QP
/// is asked, but 64 bits cannot tell every two subproblems apart.
///
/// Not compared: factorizations an engine keeps from earlier solves. They do not change the
/// question, but near a solution an answer can turn on them, as it can on the labels the kernel
/// kept, which are compared. The one further solve goes without both.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/qp_solve_overrides.h>
#include <hven/detail/sqp/quasi_newton/lbfgs_damped.h>

namespace hven::detail {

/// The split of the equality rows that a subproblem's rows were made with: the rows set aside and
/// the matrix C that reads them from the retained ones (EqualityBasis::coefficients).
struct RowSplit {
    std::vector<Index> dropped;
    Eigen::SparseMatrix<double> C;
};

/// @p held where it is this split bit for bit, else a new copy of the split.
[[nodiscard]] std::shared_ptr<const RowSplit> hold_row_split(std::shared_ptr<const RowSplit> held,
                                                             const std::vector<Index> &dropped,
                                                             const Eigen::SparseMatrix<double> &C);

/// Every input of a main QP that the driver holds, besides the subproblem's own data.
struct SubproblemKey {
    Vec x, lambda_e, lambda_i;
    QpSolveOverrides overrides; ///< radius, regularizations, row-accuracy pair
    /// The accuracy the QP engine is asked for. The bounds an inexact answer has to meet follow
    /// from it and the SQP's own tolerances, which a solve does not change. The same QP asked to
    /// other limits is another question.
    double feasibility_limit = 0.0;
    double optimality_limit = 0.0;
    /// The split of the equality rows, or null where the QP carries every one of them.
    std::shared_ptr<const RowSplit> split;
    int rung = 0;        ///< the retry rung the solve applies
    bool seeded = false; ///< a warm start is offered
    Vec seed_x;          ///< its primal point
    std::vector<BoundState> seed_bounds;
    std::vector<bool> seed_rows;
    std::vector<std::uint8_t> labels; ///< the kernel's labels of its last answer, if it uses them
    bool leave_points = false; ///< the kernel is asked to look for a way down (KernelQpRequest)
    /// The quasi-Newton Hessian, or null under an exact one.
    std::shared_ptr<const MixedLiftData> lift;
};

/// Every field equal, doubles by their bits.
[[nodiscard]] bool same_subproblem_key(const SubproblemKey &a, const SubproblemKey &b);
/// The bits of two vectors are equal.
[[nodiscard]] bool same_bits(const Vec &a, const Vec &b);
/// A checksum of the subproblem's data and of its key.
[[nodiscard]] std::uint64_t subproblem_checksum(const QpProblem &qp, const SubproblemKey &key);

/// The list itself. It gains at most one entry per major.
class AskedSubproblems {
  public:
    void clear() noexcept {
        entries_.clear();
        asked_afresh_ = false;
    }
    [[nodiscard]] Index size() const noexcept { return static_cast<Index>(entries_.size()); }

    /// The quasi-Newton data @p now as an entry holds it: the newest entry's copy where the bits
    /// are the same, else a new one.
    [[nodiscard]] std::shared_ptr<const MixedLiftData> hold(const MixedLiftData &now) const;

    /// True the first time since the last clear(): the QP that came up again may be solved once
    /// more with nothing kept from earlier QPs.
    [[nodiscard]] bool ask_afresh() noexcept { return !std::exchange(asked_afresh_, true); }

    /// An entry has this checksum and the same key.
    [[nodiscard]] bool holds(std::uint64_t checksum, const SubproblemKey &key) const;
    void remember(std::uint64_t checksum, SubproblemKey key);

  private:
    struct Entry {
        std::uint64_t checksum;
        SubproblemKey key;
    };
    std::vector<Entry> entries_;
    bool asked_afresh_ = false;
};

} // namespace hven::detail
