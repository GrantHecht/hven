// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include <hven/detail/qp/kernel/basis_layer.h>
#include <hven/detail/qp/kernel/descent_certificate.h>
#include <hven/detail/qp/kernel/multiplier_bound.h>
#include <hven/detail/qp/kernel/reduced_hessian.h>

/// @file
/// @brief One run over the superbasic labels: forms the reduced Hessian M = Z'HZ of a basis with
/// its error bound and tries to prove that it is positive definite.
///
/// What M, Z and the bounds are stands in reduced_hessian.h; every unit is 1 here. For each label
/// the run makes two solves with the basis and one product with H, and it forms EVERY column anew.
/// For k labels that is k (k + 1) / 2 entries, each a sparse product with a column of A and one of
/// H's results; then come up to 4 Cholesky factorizations of order k. The matrix and the work
/// array of the test take 2 k^2 + k doubles.
/// Nothing is kept between two runs, and nothing of an earlier one can be handed in: whoever calls
/// this gets a statement about the basis, the labels and the H of this call alone.
///
/// The solves can be as wrong as they like: a wrong solution costs the bound and never makes a
/// false one, because the residuals are formed from the stored A and H. What a proof rests on
/// besides is `sigma`, and the result says which one that was and whether it was proven.
///
/// The arithmetic of the bounds is that of reduced_hessian.h and is compiled strict. This file has
/// none that a bound depends on: it is ordinary code, to be called while a cert::SolveFpGuard is in
/// force, as everything in a solve.

namespace hven::detail::kernel {

using basis::Index;

/// A lower bound of the smallest singular value of the present basis, or an estimate of it.
struct BasisSigma {
    cert::EvidenceClass evidence = cert::EvidenceClass::kIndicated;
    double value = 0.0; ///< of an estimate: 0 if there is none
};
/// The proven bound if the basis may be called certified (BasisFactor::evidence()). Otherwise the
/// estimate of the factorization, which is one of the inverse's 1-norm, divided by sqrt(rows); it
/// can be above the true value. Not for a problem without rows, which has no basis.
[[nodiscard]] BasisSigma basis_sigma(const basis::BasisFactor &factor);
/// That estimate, also if there is a proven bound. 0 if there is none.
[[nodiscard]] double estimated_sigma(const basis::BasisFactor &factor);

/// The basis as a run needs it. Vectors are by label (n + m) or by row (m), never by basic
/// position, so it does not matter to a run if a solve puts the basic labels in another order.
class BasisSolver {
  public:
    enum class Answer : std::uint8_t {
        kSolved,
        kFailed,       ///< no solution
        kBasisChanged, ///< no solution, and the basic labels are others now
    };
    BasisSolver() = default;
    virtual ~BasisSolver() = default;
    BasisSolver(const BasisSolver &) = delete;
    BasisSolver &operator=(const BasisSolver &) = delete;

    /// The basic labels, m of them.
    [[nodiscard]] virtual std::span<const Index> labels() const = 0;
    /// Of the present basis. A run reads it once, before its first solve. A bound speaks of the
    /// matrix B and not of its factors, so it stays true if a solve factorizes the same basic
    /// labels again, in whatever order. It is worth nothing for another basis: after every solve
    /// the run compares the basic labels with those it began with, whatever the answer was, and
    /// ends with kBasisChanged if they are not the same.
    [[nodiscard]] virtual BasisSigma sigma() const = 0;
    /// B x_B = rhs: writes the entries of `x` at the basic labels and no other.
    virtual Answer solve(std::span<const double> rhs, std::span<double> x) = 0;
    /// B'y = c_B: reads the entries of `c` at the basic labels.
    virtual Answer solve_transpose(std::span<const double> c, std::span<double> y) = 0;
};

/// The checked solves of the basis layer, with all that the layer does about a solve that fails its
/// check: it can factorize again, repair the basis, or end the solve. `layer` and what `point`
/// refers to must outlive it. The layer must have been started and have usable factors, as it has
/// after every call that ended with kDone or kRepaired. Its proven bound of sigma has to be asked
/// for BEFORE the run (BasisLayer::certify()); without it the result is an indication.
///
/// AFTER A RUN the caller has to look at outcome(): it is the answer of the last call to the layer,
/// to be treated like that of any solve of the caller's own (a repair has changed the labels, a
/// status has a reason). Whether the solve then goes on is the caller's decision. After
/// ReducedReason::kBasisChanged the event can be kStatus too: a repair that did not succeed.
class LayerSolver final : public BasisSolver {
  public:
    LayerSolver(basis::BasisLayer &layer, const basis::KernelPoint &point,
                Index superbasic_limit = basis::kNoSuperbasicLimit);
    [[nodiscard]] std::span<const Index> labels() const override;
    [[nodiscard]] BasisSigma sigma() const override;
    Answer solve(std::span<const double> rhs, std::span<double> x) override;
    Answer solve_transpose(std::span<const double> c, std::span<double> y) override;

    /// kDone if there was no call.
    [[nodiscard]] const basis::LayerOutcome &outcome() const { return outcome_; }
    /// Whether any of the calls has factorized. The basis can then have another order: a vector by
    /// basic position that was formed before is void.
    [[nodiscard]] bool refactorized() const { return refactorized_; }

  private:
    Answer note(basis::LayerOutcome outcome);
    basis::BasisLayer &layer_;
    basis::KernelPoint point_;
    Index limit_;
    basis::LayerOutcome outcome_;
    bool refactorized_ = false;
    std::vector<double> by_position_;
};

/// Why a run has not proved that M is positive definite.
enum class ReducedReason : std::uint8_t {
    kNone,          ///< it has
    kUnsupported,   ///< no guard for this environment; nothing was formed
    kSolveFailed,   ///< BasisSolver::Answer::kFailed, at `label`
    kBasisChanged,  ///< a solve has changed the basis, whether it then succeeded or not: the labels
                    ///< of the call are no longer right
    kNotFinite,     ///< H z or an entry of M is not finite, at `label`
    kSigma,         ///< sigma is not finite or not > 0, so no column has a bound; also without a
                    ///< label: nothing says that the basis is regular
    kColumnBound,   ///< the bound of a column is not finite although sigma is usable, at `label`
    kNotFactorized, ///< a diagonal entry of M as computed is not > 0, or M has, without a shift, no
                    ///< Cholesky factor with pivots > 0, or a number of the test overflows
    kErrorTooLarge, ///< it has one, but no shift less the error of M was proven to be > 0
};
[[nodiscard]] const char *to_string(ReducedReason reason);

struct ReducedRun {
    /// H is positive definite on the directions that keep every label at its value that is neither
    /// basic nor in the list. False in every run that has not shown it, whatever `reason` is. A
    /// PROOF if sigma.evidence is kCertified, otherwise an indication. These two are what
    /// cert::SecondOrderEvidence asks for as reduced_positive_definite, reduced_sigma_class and
    /// reduced_sigma.
    bool positive_definite = false;
    BasisSigma sigma; ///< the one that was used; without rows certified and +inf

    /// lambda_lo, 0 < lambda_lo <= the smallest eigenvalue of M: a bound in the class of `sigma`,
    /// so with an estimate it can be false. Defined if positive_definite is true, but for a run
    /// without a label: M has no order then, and no number is needed.
    cert::CurvatureBound lambda;

    ReducedReason reason = ReducedReason::kNone;
    Index label = -1; ///< the label that `reason` speaks of, or -1

    /// M as computed, all of it: entry i + j k for k labels, both triangles, in the order of the
    /// labels. For ReducedFactor::make(). Empty after kUnsupported, kSolveFailed, kBasisChanged and
    /// kNotFinite; after every other reason it is there, and a factor of it can be used to solve
    /// even if nothing is proved.
    std::vector<double> matrix;
    /// A bound of |M - matrix|, 2-norm, with the class of sigma; 0 without a label.
    double error = std::numeric_limits<double>::infinity();

    // Counters.
    Index runs = 0;         ///< 1, or 0 if nothing is formed: without a label, or kUnsupported
    Index columns = 0;      ///< formed, each with two solves and one product with H
    int factorizations = 0; ///< Cholesky factorizations, at most 4
};

/// The run. `a` and `h` are the stored matrix that the solver's basis belongs to and the stored
/// Hessian (n rows, also if H = 0; both triangles). No column of `a` stores a row twice, which is
/// not tested here; BasisFactor::reset() refuses such a matrix.
///
/// `reduced` must hold EVERY superbasic label (BasisLayer::superbasics() is their number), those
/// too that have no place in a factor. The result is about the directions that move the labels
/// handed over and hold all others. With one missing it is still true of those, but it says NOTHING
/// about the point, and a report made of it can be false; nothing here can notice it. The matrix is
/// in the order of `reduced`. A label that is temporary does not belong there, and the result says
/// nothing about directions that move one.
///
/// Without a label: positive definite if sigma is usable, because no direction is left then, and
/// the solver is asked for sigma alone; it is a proof if that is certified, like any other.
/// Without rows the solver is not used at all. The run ends at the first column that has no
/// solution or a value that is not finite; a column without a bound does not end it, because the
/// matrix is still of use.
/// A solve that fails is a reason and no exception. Asking for a repaired basis again is a new run.
/// @throws std::invalid_argument if a view is malformed, sizes do not fit, or a label of `reduced`
/// does not exist, is basic or is given twice. Whatever the solver throws passes.
[[nodiscard]] ReducedRun run_reduced_hessian(const cert::SparseColumns &a, cert::SymCsrView h,
                                             std::span<const Index> reduced, BasisSolver &solver);

} // namespace hven::detail::kernel
