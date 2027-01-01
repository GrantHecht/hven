// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include <hven/core/types.h>
#include <hven/detail/qp/kernel/feasibility_kernel.h>
#include <hven/detail/qp/low_rank_hessian.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/qp/qp_types.h>

/// @file
/// @brief The active-set QP kernel as an engine for a QpProblem: the problem in the kernel's form,
/// the kernel's answer in the form of a QpSolution, and the reasons for which there is none.
///
/// THE PROBLEM. A row of Ae becomes a row with two equal sides, a row of Ai one with an upper side
/// only; the box, g and H are handed over as they are. The variable is not shifted: for a step
/// subproblem 0 is the present iterate, and the model has the value 0 there.
///
/// SIGNS. The kernel writes g + H x = A'y + z, QpProblem g + H x + Ae'lambda_e + Ai'lambda_i = z.
/// So lambda = -y and z = z. A PROOF OF INFEASIBILITY HAS SIGNS OF ITS OWN: its y is taken as it
/// is, with y >= 0 on the rows of Ai.
///
/// WHAT DECIDES. An answer is kOptimal if the kernel has called it so, whose tests are strict, or
/// has found the same tests to hold at 0 in its place (kernel::move_end_to_zero), AND
/// detail::terminal_certificate, which is rounded, holds for it in the data of the QpProblem, as
/// for an answer of the walk. Neither alone makes an answer optimal. "Infeasible" is given only
/// with crossed bounds or with a y that cert::verify_farkas_exact has accepted once more, on the
/// data of the QpProblem.
///
/// A SIDE THAT IS LET GO. With KernelQpRequest::inexact an inexact answer can be refused for its
/// signs in two ways: relative to the scale of the stationarity, and by an absolute limit, which is
/// there because the NLP's own test of the signs has it. That test reads the inequality rows alone;
/// the NLP prices the bounds itself and has a wrong one in its stationarity. So where the relative
/// test holds and the absolute limit alone refuses, the variables whose bound has a multiplier of
/// the wrong sign are reported as free with the multiplier 0, and everything is read again. The
/// stationarity of such a variable gets worse by the size of the multiplier, which the relative
/// test has found within the tolerance of the stationarity. The point and the rows stay as they
/// are. What the kernel has found of the reduced Hessian is not used then, neither a factorization
/// nor a certificate: that was for the sides that held. A variable that is not exactly on its side
/// is not let go. NOR ARE SIDES THAT MATTER BESIDE THE STEP: the tolerance of the stationarity is
/// relative, so where the scale is large the multipliers can be large in absolute size
/// (KernelQpAnswer::let_go). The sum of |multiplier| times the way to the other side of the box,
/// window included, is what they could still gain, to first order. It has to be at most kLetGoShare
/// of the decrease of the model. If it is not, if there is no decrease, or if a way has no end, the
/// answer stays refused. If the second reading is refused too, its certificate is the one handed
/// back: the stationarity there contains the multipliers that were dropped, and dual_sign does not.
/// Nothing of this applies to an answer of the walk, or without `inexact`.
///
/// THE FLOATING-POINT MODE. KernelQpAdapter::solve switches flushing of subnormal numbers off for
/// its time, whatever the mode of the caller is, and puts the caller's control word back, also if
/// it throws. The constructor does not: its tests of the options run in the caller's mode. A
/// floating-point exception that is raised in KernelQpAdapter::solve is not reported. The adapter
/// does not test the mode again: if code that is called from here changes it, an allocation
/// function for instance, only the kernel notices.
/// Nothing of this is about the data: what was flushed before the call stays lost.
/// KernelQpAdapter::solve does not set the rounding mode: the kernel gives no answer to a caller
/// who does not round to nearest.

namespace hven::detail {

/// The share of the model's decrease that sides which are let go may still be worth. A tenth, as
/// kInexactAcceptanceFraction: an error of the answer has to be a decade below what it is measured
/// against. Without such a limit an answer with hardly a step in it could pass, by a large scale
/// alone, at a point that the nonlinear problem's absolute test does not accept.
inline constexpr double kLetGoShare = 0.1;

/// Why the kernel gave no answer that can be used. The subproblem has then failed.
enum class KernelQpRefusal : std::uint8_t {
    kNone, ///< there is an answer
    kStopped,
    // Before the kernel is asked.
    kWindowElsewhere, ///< a finite radius about another point than the point of the box nearest 0
    kCrossedBounds,   ///< two bounds cross by no more than the tolerance: the engines differ there
    kInvalidInput,    ///< the kernel refused the data with std::invalid_argument
    // Ends of the kernel.
    kIterationLimit,
    kSuperbasicLimit,
    kFeasibilityUncertified,
    kInfeasibleUnproved, ///< no feasible point found and no proof
    kUnbounded,          ///< the objective falls along a direction with no side; proved only where
                         ///< ray_exact == 1
    kBasis,              ///< the factorization of the basis
    /// A broken contract of the kernel, or no floating-point environment. Also an end that this
    /// file does not know, and a crossed pair of ROW sides, which a QpProblem cannot have.
    kKernelDefect,
    // Findings of this file.
    kProofRejected,  ///< the kernel's proof of infeasibility does not hold on the caller's data
    kReading,        ///< the reading fails in a way that no inexact answer may
    kInexactRefused, ///< qp_inexact_verdict with KernelQpRequest::inexact refuses the answer
    kNotFinite,
    /// 0 meets every row exactly, and the model is above its value there: twice, the second time
    /// from 0. And 0 itself has not passed the tests of an answer.
    kWorseThanZero,
    kRepeatInfeasible, ///< the first solve gave a point, and the one from 0 "infeasible"
    kTimeLimit,
    kCount
};
[[nodiscard]] const char *to_string(KernelQpRefusal r) noexcept;

/// asked = optimal + inexact + infeasible + the sum of `refused`. A call that throws is in none.
struct KernelQpCounters {
    Index asked = 0;
    Index optimal = 0;
    Index inexact = 0;
    Index infeasible = 0;
    std::array<Index, static_cast<std::size_t>(KernelQpRefusal::kCount)> refused{};

    Index cold = 0; ///< by the start of the first solve, where the kernel was asked
    Index seeded = 0;
    Index warm = 0;

    // The test against x = 0 (ZeroStepReading). Where it fails for the first answer, 0 itself is
    // the answer if it meets every row and passes all tests of one (kernel::move_end_to_zero, and
    // the reading). Otherwise the problem is solved again from 0. So zero_failed = zero_repaired +
    // zero_given_unproved + zero_failed_again + zero_repeat_no_point + zero_repeat_infeasible +
    // zero_repeat_refused.
    Index zero_read = 0;
    Index zero_failed = 0;
    Index zero_repaired = 0;          ///< 0 itself, or a second answer that passed it, was given
    Index zero_given_unproved = 0;    ///< it failed too and was given: KernelQpAnswer::zero_holds
    Index zero_failed_again = 0;      ///< kWorseThanZero
    Index zero_repeat_no_point = 0;   ///< the second solve ended without a point
    Index zero_repeat_infeasible = 0; ///< kRepeatInfeasible
    Index zero_repeat_refused = 0;    ///< a second point that was refused for another reason

    // Where the kernel's status and the reading of its point differ. The answer is kInexact in
    // both.
    Index optimal_read_inexact = 0;
    Index inexact_read_optimal = 0; ///< every condition of the reading held, and nothing follows
    /// Given as kInexact after sides of variables or of the window were let go: their multipliers
    /// had the wrong sign within the tolerance of the stationarity, and nothing but the absolute
    /// limit of the signs refused the answer. Such a side is kFree with the multiplier 0, one of
    /// the window has tr_active, and every condition was read again.
    Index signs_freed = 0;
    /// Not done, and the answer refused as it was: a variable to be let go was not exactly on its
    /// side.
    Index signs_off_side = 0;
    /// Not done, and the answer refused as it was: the sides could still gain more than kLetGoShare
    /// of the model's decrease.
    Index signs_too_dear = 0;

    [[nodiscard]] Index taken() const { return optimal + inexact + infeasible; }
};

/// Whether an answer is no worse than x = 0, where the model has the value 0. For the step of the
/// main subproblem only: a correction or an elastic problem has no such reference. It is read if 0
/// is in the box exactly and misses no row by more than a tolerance. With value_hi an upper bound
/// of q(x) with a low-rank part and the smallest double not below it without one, if holds(),
///   q(x) <= value_hi <= allowance <= sum_i max(0, -lambda_e_i be_i)
///                                  + sum_i max(0, lambda_i_i) max(0, -bi_i),
/// so that q(x) <= 0 if 0 misses no row. An inequality row that 0 meets gives no allowance,
/// whatever the sign of its multiplier is. Every operation is rounded to the safe side. Nothing is
/// asked of H, of the status or of the multipliers. The promise is about this x and these
/// multipliers: it does not go with a step that is changed afterwards, by a projection for
/// instance.
///
/// It can fail for a right answer. For a convex problem it does so by no more than the tolerances
/// of the tests explain, and at any minimizer next to 0 by a rounding of the step. 0 can be as good
/// an answer then, and is given if it passes the tests itself (KernelQpCounters::zero_repaired). If
/// 0 misses a row, it is no feasible point, and the allowance prices the closing of the row to
/// first order only: where the model curves downwards along the step, even the only feasible point
/// can fail.
struct ZeroStepReading {
    bool read = false;
    /// The largest amount by which 0 misses a row, exactly. 0: it meets all of them.
    double missed = 0.0;
    /// With a low-rank part an upper bound of q(x); without one the smallest double not below it.
    double value_hi = std::numeric_limits<double>::infinity();
    double allowance = 0.0;
    // Both compute in the floating-point mode of the calling thread. holds() is the exact
    // comparison only where subnormal numbers are not flushed; under flushing it can hold, and
    // excess() can be 0, though value_hi is above the allowance. The adapter calls them with
    // flushing off and reports the outcome in KernelQpAnswer::against_zero.
    [[nodiscard]] bool holds() const { return value_hi <= allowance; }
    [[nodiscard]] double excess() const { return value_hi - allowance; }
};
/// Reads x, lambda_e and lambda_i of an answer of any engine. value_hi is formed in any case; it is
/// +inf if x is not finite. With low_rank, qp.H is S, the bound adds the low-rank part and is an
/// upper bound of q(x).
/// @throws std::invalid_argument if one of the three does not have the size of the problem.
[[nodiscard]] ZeroStepReading read_against_zero(const QpProblem &qp, const QpSolution &answer,
                                                double tolerance,
                                                const LowRankHessian *low_rank = nullptr);

struct KernelQpRequest {
    const QpProblem &qp;
    /// The activity and x that a walk would start from, or null. x may be empty: 0.
    const QpSolution *seed = nullptr;
    /// A point to start from in place of the seed's x, without changing the labels or the centre.
    /// Null: the seed's x, as before. A correction passes the end of the step it corrects.
    /// Requires a seed and not request.start.
    const Vec *start_x = nullptr;
    double radius = std::numeric_limits<double>::infinity();
    /// Read once per iteration of the kernel.
    const std::atomic<bool> *stop = nullptr;
    /// The absolute deadline of the kernel, if any; passed as KernelOptions::deadline.
    std::optional<std::chrono::steady_clock::time_point> deadline;
    /// The bounds an inexact answer has to meet, or null: then every kInexact is given, and the
    /// caller decides. Asked with the pure qp_inexact_verdict: no counter of the solver moves.
    const QpInexactBounds *inexact = nullptr;
    /// Whether the value 0 at x = 0 is a reference for the answer. Not for a problem with slacks
    /// that have to be positive at 0.
    bool compare_with_zero = true;
    /// The tolerance within which the NLP takes an iterate for feasible. The answer is compared
    /// with 0 if 0 misses no row by more than the larger of this and QpOptions::feasibility_tol.
    /// With the smaller one nothing would be said at an iterate between the two.
    double nlp_feasibility_tol = 0.0;
    /// Whether KernelQpAnswer::last_point is wanted where there is no answer.
    bool give_last_point = false;
    /// Whether an answer that `inexact` refuses is given all the same if its step is lower by an
    /// estimate with its own multipliers (KernelQpAnswer::taken_refused). Read without
    /// compare_with_zero only.
    bool take_lower_step = false;
    /// KernelOptions::leave_points.
    bool leave_points = true;
    /// Whether QpOptions::hessian_known_convex counts. False where the answer is to say something
    /// about the curvature: with the declaration it would only repeat it.
    bool use_declaration = true;
    /// The row limit of this call, the kernel's feasibility tolerance in place of
    /// QpOptions::feasibility_tol; 0: the option (qp_row_limit.h).
    double row_limit = 0.0;
    /// Whether the kernel's prices are held to what the SQP's own test asks, down to the smallest
    /// normal double. With `inexact`, the
    /// cap of column j is inexact->dual_sign * min(1, u_j) / 10, rounded down (cert::price_cap),
    /// where u_j = 1 without
    /// inexact->caller_units, else units.obj * (units.cols ? (*units.cols)(j) : 1). Units of the
    /// wrong length are refused, read or not.
    bool cap_prices = false;
    /// Labels and point to start from, in place of what `seed` says; `seed` stays the fallback.
    /// A start is a matter of the path. Neither "optimal" nor "infeasible" rests on anything
    /// handed over here; a wrong one costs iterations, and with a limit of them
    /// perhaps the answer.
    const kernel::KernelStart *start = nullptr;
    /// The low-rank part of the Hessian on the first low_rank->vars variables. The kernel solves
    /// the subproblem itself, with the Hessian as a sparse and a low-rank part; qp.H holds S
    /// alone, and the readings add the low-rank part from these factors. Null: qp.H is the whole
    /// Hessian.
    const LowRankHessian *low_rank = nullptr;
};

/// What an answer promises against x = 0.
enum class ZeroComparison : std::uint8_t {
    /// Nothing: 0 is no reference, or there is no point.
    kNotRead,
    /// The model at x is above its value at 0 by at most ZeroStepReading::allowance, which is 0 if
    /// 0 meets every row.
    kHolds,
    /// Nothing. 0 misses a row; the first answer failed the test, and so did this one, by
    /// ZeroStepReading::excess(), which can be more than KernelQpAnswer::zero_first_excess. It is
    /// given because of how it was found: the solve started at 0, met the rows from there and then
    /// took steps that lower the model. Neither how far the rows moved x nor what the resets of the
    /// tolerances added is bounded here. The caller decides.
    kUnproved,
};

/// What the sides to be let go are worth (A SIDE THAT IS LET GO).
struct LetGoMeasure {
    double multiplier = 0.0; ///< the largest of their multipliers, in absolute size
    double relative = 0.0;   ///< the same over TerminalCertificate::data_scale
    /// The sum of |multiplier| times the way to the other side, rounded up. +inf: a way has no end.
    double gain = 0.0;
    /// The decrease of the model, rounded down, from its value 0 at x = 0. Without
    /// KernelQpRequest::compare_with_zero ZeroStepReading::allowance is added, the price of closing
    /// the rows that 0 misses.
    double decrease = 0.0;
};

struct KernelQpAnswer {
    KernelQpRefusal refusal = KernelQpRefusal::kNone;
    [[nodiscard]] bool usable() const { return refusal == KernelQpRefusal::kNone; }
    /// kStopped or kTimeLimit if the word of the kernel's last solve, or of an end that it
    /// replaced, names that cause, also where there is an answer. A certificate that was cut leaves
    /// kNone.
    KernelQpRefusal stopped_by = KernelQpRefusal::kNone;

    /// As the walk would return it: kOptimal, kInexact with its reason, or kInfeasible, and
    /// `certificate` with the reading. What failed in the kernel is marked as failed there too.
    /// The reading prices the bounds once more. With kOptimal, `z` is what the kernel has tested,
    /// from which the prices of the reading can differ by a rounding, and `bound_exports` is empty.
    /// With kInexact, `z` is what was read, and as in the walk a variable on a bound at which the
    /// kernel does not hold it can have a multiplier there: it is reported at that bound and named
    /// in `bound_exports`. Of the counters only minor_iters and factorizations (of the basis) are
    /// set, for both solves if there were two. Without an answer: kIterationLimit where that is the
    /// refusal, else kNumericalError, and nothing else but for `certificate` with kReading and
    /// kInexactRefused.
    QpSolution solution;
    /// With kInfeasible and a proof, by row: Ae'proof_e + Ai'proof_i is larger than
    /// be'proof_e + bi'proof_i in the whole box, the window included. proof_i >= 0. Empty with
    /// crossed bounds.
    Vec proof_e;
    Vec proof_i;
    /// Whether the radius cuts off a part of the box of the problem. If it does, kInfeasible says
    /// that no point of the WINDOW meets the rows, and nothing about the problem without it. False
    /// also with crossed bounds, where the box is empty by itself.
    bool window_cuts = false;
    /// With kInfeasible: whether it holds for the problem without the window too. True with crossed
    /// bounds, and if the exact verifier accepts the same proof with the bounds of the problem
    /// alone. False says only that this proof needs the window: the problem without it can be
    /// infeasible all the same.
    bool without_window = false;

    /// The variables whose side was let go for this answer (A SIDE THAT IS LET GO), in ascending
    /// order; x is exactly on the side. `solution` does not tell them from a variable that was free
    /// on its bound before. Empty without an answer.
    std::vector<Index> sides_let_go;
    /// Of those sides, and also where they were not let go because they are worth too much. All 0
    /// where no side came into question.
    LetGoMeasure let_go;

    ZeroComparison against_zero = ZeroComparison::kNotRead;
    /// `solution` is a kInexact answer that KernelQpRequest::inexact refuses and that is given all
    /// the same (KernelQpRequest::take_lower_step): its step is lower by an estimate (the decrease
    /// of the model, with the price of the rows that 0 misses, is above 0). Nothing says that it is
    /// near a minimizer, and the step in some of its variables can be 0.
    bool taken_refused = false;
    /// The numbers of the last point: that of `solution`, with its multipliers, if there is an
    /// answer. Where 0 meets every row, no answer is given that is above the value at 0.
    ZeroStepReading zero;
    /// The amount by which the point of the first solve failed, if it did; it can be +inf.
    double zero_first_excess = 0.0;

    /// Without an answer, with KernelQpRequest::give_last_point, and if the kernel has made a
    /// working set: what a failed walk leaves. kNumericalError, no multipliers, the working set of
    /// the last solve without the sides of the window (tr_active). x is the last point if it may be
    /// tried as a step: finite, in the box and the window and on the rows within the tolerances of
    /// the reading, and the refusal is not one that puts the point itself in doubt. Otherwise x is
    /// 0 and x_stands_in is set. It is no answer, and nothing about it has been proved.
    std::optional<QpSolution> last_point;

    /// With kInfeasible and an accepted proof: the last point and the last labels of the kernel,
    /// kind kWarm, for KernelQpRequest::start of a relaxed problem. None with crossed bounds, and
    /// for a point that is not finite.
    std::optional<kernel::KernelStart> infeasible_end;

    // What the kernel said in its last solve, also without an answer. For reports: no decision is
    // to be made with it.
    /// 0: it was not asked, and the rest says nothing. 2: the second is from 0. With 1 the answer
    /// can be 0 in place of the end of that solve: then zero_first_excess is above 0.
    int solves = 0;
    kernel::KernelStatus status = kernel::KernelStatus::kNumericalError;
    kernel::KernelReason reason = kernel::KernelReason::kNone;
    basis::BasisReason basis_reason = basis::BasisReason::kNone;
    /// kCertified and kIndicated count in `certificate` only with the status kOptimal (its
    /// inertia_trusted): at a point that fails a test of first order they speak of H and the
    /// working sides alone.
    cert::SecondOrder report = cert::SecondOrder::kUnverified;
    /// cert::SecondOrderEvidence::columns_aside: `report` says nothing of these variables.
    Index columns_aside = 0;
    /// What the search for a way down from the kernel's last point has found, where only the second
    /// order was not verified.
    kernel::DescentSearch search = kernel::DescentSearch::kNotAsked;
    kernel::DescentSearchCounters searched; ///< of the last solve
    std::optional<double> fall_since_left;  ///< KernelResult's, of the last solve
    /// With it: KernelResult::left_end. A side of the window is no bound here either: the variable
    /// is free, in tr_active, and its z is 0.
    std::optional<QpSolution> left_end;
    kernel::StartKind start = kernel::StartKind::kCold;
    /// KernelQpRequest::start was given and did not fit; it was ignored and `seed` used as
    /// without it.
    bool start_refused = false;
    Index basic_structurals = 0;
    Index superbasics = 0;
    // The work of both solves, also without an answer.
    Index iterations = 0;
    Index factorizations = 0; ///< of the basis and for its rank, but for the one that places a seed
};

/// The kernel's options that come from the driver: whether to certify the second order and the
/// threads of its dense factorization.
struct KernelQpAdapterOptions {
    bool certify = false;
    int threads = 1;
};

/// Keeps a basis layer and the labels of its last answer for the next problem of the same shape.
class KernelQpAdapter {
  public:
    /// The kernel gets feasibility_tol, optimality_tol, hessian_known_convex and max_iterations;
    /// nothing else of the options has a meaning for it. The reading gets the options as they are,
    /// but without hessian_known_convex where the request does not let it count.
    /// @throws std::invalid_argument for a tolerance that is not finite and positive, or
    /// max_iterations below 1.
    explicit KernelQpAdapter(const QpOptions &options, KernelQpAdapterOptions kernel = {});
    ~KernelQpAdapter();
    KernelQpAdapter(KernelQpAdapter &&) noexcept;
    KernelQpAdapter &operator=(KernelQpAdapter &&) noexcept;

    /// Starts from the kept labels if the seed is the activity of the last answer, else from the
    /// activity of the seed, else cold. The kept labels hold no side of the last window: such a
    /// variable starts free. Each of the two solves has the whole iteration limit. As in the walk,
    /// a part of the seed of the wrong size is not read.
    /// @throws std::invalid_argument for a problem that QpProblem::validate or validate_values
    /// refuses, a bound state that is none, a radius that is NaN or negative, a start_x of another
    /// size or not finite, or without a seed or with request.start, or an nlp_feasibility_tol or
    /// a row_limit that is not finite and >= 0. For nothing that the kernel finds.
    [[nodiscard]] KernelQpAnswer solve(const KernelQpRequest &request);
    /// Whether a solve of @p request is told that H is positive semidefinite.
    [[nodiscard]] bool declares_convex(const KernelQpRequest &request) const noexcept;

    /// Keeps the labels of the last answer aside, or that there are none, and put_back_labels()
    /// makes that the present state again. For a problem that is solved between two others and has
    /// no part in what follows, as a rejected correction. Both use storage of the adapter. One set
    /// aside is put back once, and labels of another shape than the present one are not taken. The
    /// basis layer is not part of it: which basis it holds is a matter of the work and of the path.
    void set_labels_aside();
    void put_back_labels() noexcept;

    [[nodiscard]] const KernelQpCounters &counters() const noexcept;
    /// The labels a solve whose seed has this activity would go on from, or null.
    [[nodiscard]] const kernel::StartingLabels *warm_labels(const QpSolution &seed) const noexcept;
    /// The same as the last solve() found it on entry: what warm_labels answered before it.
    [[nodiscard]] const kernel::StartingLabels *
    offered_labels(const QpSolution &seed) const noexcept;
    /// Forgets the labels and the basis layer, not the counters. The adapter does so by itself
    /// after an error of the kernel, an exception and a change of the problem's shape. It keeps the
    /// memory of its vectors, which no answer depends on, but not after an exception.
    void forget() noexcept;
    /// Labels of an earlier answer are kept, for whatever activity they belong to.
    [[nodiscard]] bool keeps_labels() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hven::detail
