// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

#include <cstdint>
#include <limits>
#include <optional>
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
/// What M, Z and the bounds are stands in reduced_hessian.h. Each label is read in the unit that
/// its own column asks for (put_in_units()), and the bound is one of the matrix in these units:
/// columns of very different size cost it nothing. The caller's factor takes stored_matrix(). For
/// each label the run makes two solves with the basis and one product with H, and it forms EVERY
/// column. For k labels that is k (k + 1) / 2 entries, each a sparse product with a column of
/// A and one of H's results; then come up to 4 Cholesky factorizations of order k. The matrix and
/// the work array of the test take 2 k^2 + k doubles. With a ReducedReuse (reduced_reuse.h) a run
/// takes over what an earlier one has formed with the same factors, and what it returns is the
/// same, bit for bit; without one nothing is kept between two runs. Either way whoever calls this
/// gets a statement about the basis, the labels and the H of this call alone.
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
/// The condition of the basis: the larger of the estimate of the last fresh factorization, in the
/// 1-norm, and of the reading of its diagonal, if there is one. +inf if one of them is not finite.
[[nodiscard]] double estimated_condition(const basis::BasisFactor &factor);

/// Which factors a basis has: as long as neither number changes, equal right-hand sides have equal
/// solutions, bit for bit.
struct FactorState {
    Index factorization = 0; ///< BasisCounters::working_factorizations
    Index updates = 0;       ///< since then
    friend bool operator==(const FactorState &, const FactorState &) = default;
};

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

    /// The present factors. Without an answer no solution is kept.
    [[nodiscard]] virtual std::optional<FactorState> factors() const { return std::nullopt; }
    /// The solves made so far; one call can take several.
    [[nodiscard]] virtual Index solves_made() const { return 0; }
    /// That many of them were not made, because their solutions were at hand.
    virtual void credit(Index /*solves*/) {}
};

class ReducedReuse;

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
    [[nodiscard]] std::optional<FactorState> factors() const override;
    [[nodiscard]] Index solves_made() const override;
    void credit(Index solves) override;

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

/// The basic labels a series of solves began with.
struct BasicLabels {
    std::vector<Index> labels;
    std::vector<std::uint8_t> marks; ///< by label (n + m), not 0 for a basic one

    /// Whether these are the labels, in whatever order.
    [[nodiscard]] bool same(std::span<const Index> now) const;
};
/// Those of the solver now; none without a row, and the solver is not asked then. `reduced` are
/// labels that must not be basic.
/// @throws std::invalid_argument if there is not one for each row, one does not exist or is basic
/// twice, or a label of `reduced` is basic. Those of `reduced` must exist, which is not tested.
[[nodiscard]] BasicLabels basic_labels(const cert::SparseColumns &a, std::span<const Index> reduced,
                                       const BasisSolver &solver);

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
    kErrorTooLarge, ///< it has one, but no shift less the error of M was proven to be > 0; or
                    ///< ReducedRun::own_column
};
[[nodiscard]] const char *to_string(ReducedReason reason);

/// What a run finds of M, in the units of the labels: everything here speaks of Phi M Phi, with
/// Phi the diagonal matrix of `unit`.
struct ReducedInUnits {
    std::vector<double> unit; ///< in the order of the labels, powers of two. Set with `matrix`
    /// As computed, all of it: entry i + j k for k labels, both triangles, in the order of the
    /// labels. It is there after every reason but kUnsupported, kSolveFailed, kBasisChanged and
    /// kNotFinite, and a factor of it can be used to solve even if nothing is proved.
    std::vector<double> matrix;
    /// How far Phi M Phi can be BELOW `matrix`: Phi M Phi - matrix + error I is positive
    /// semidefinite, with the class of sigma. It can be further above. 0 without a label; without a
    /// matrix there is none.
    double error = std::numeric_limits<double>::infinity();
    /// lambda_lo, 0 < lambda_lo <= the smallest eigenvalue of Phi M Phi: a bound in the class of
    /// `sigma`, so with an estimate it can be false. Defined if positive_definite is true, but for
    /// a run without a label: M has no order then, and no number is needed.
    cert::CurvatureBound lambda;
};
/// The matrix without its units, matrix_ij / (unit_i unit_j): M as ReducedFactor::make() takes it.
[[nodiscard]] std::vector<double> stored_matrix(const ReducedInUnits &m);

struct UnitCounters {
    Index columns = 0;      ///< with a unit that is not 1
    Index slacks = 0;       ///< of these, those of slacks
    Index refused = 0;      ///< that kept the unit 1 because the right one leaves the range
    Index exponent_max = 0; ///< the largest magnitude of the exponent of a unit
};

struct ReducedRun {
    /// H is positive definite on the directions that keep every label at its value that is neither
    /// basic nor in the list. False in every run that has not shown it, whatever `reason` is. A
    /// PROOF if sigma.evidence is kCertified, otherwise an indication. These two are what
    /// cert::SecondOrderEvidence asks for as reduced_positive_definite, reduced_sigma_class and
    /// reduced_sigma.
    bool positive_definite = false;
    BasisSigma sigma; ///< the one that was used; without rows certified and +inf

    ReducedReason reason = ReducedReason::kNone;
    Index label = -1; ///< the label that `reason` speaks of, or -1

    /// Of try_last_label(): the column of the last label has by itself an error that is not below
    /// its diagonal entry. No list with this label has a bound then, for the same basis, sigma, A
    /// and H.
    bool own_column = false;

    ReducedInUnits in_units;

    // Counters.
    Index runs = 0;         ///< 1, or 0 if nothing is formed: without a label, or kUnsupported
    Index columns = 0;      ///< gone through, each worth two solves and one product with H
    Index formed = 0;       ///< of these, those for which one of the three was made in this run
    Index kept = 0;         ///< and those whose residuals and bound were at hand as well
    int factorizations = 0; ///< Cholesky factorizations, at most 4
    UnitCounters units;     ///< of the columns
};

/// What the functions here and in reduced_start.h ask of the stored matrix, of H and of a list of
/// labels, which must exist and be given once.
/// @throws std::invalid_argument
void check_reduced_input(const cert::SparseColumns &a, const cert::SymCsrView &h,
                         std::span<const Index> reduced);

/// One column of M, in three calls. The run below forms its columns with them, so a
/// column that is formed for ReducedFactor or PartialCholesky alone has the same entries, if the
/// solves give the same answers. Nothing is proved by any of them: a bound needs
/// reduced_column_bound() and the columns before this one.
struct ReducedColumn {
    std::vector<double> z;              ///< by label (n + m)
    std::vector<double> h_z;            ///< H z as computed, by label; 0 for a slack
    std::vector<double> h_z_error;      ///< by structural
    std::vector<double> y;              ///< by row
    cert::DirectionResiduals residuals; ///< `entry`: the entries of M
};
/// z for the last label of `basis.reduced`, H z and its error: one solve with B and one product.
/// With them PartialCholesky has what it needs of a candidate: z'(H z) is the diagonal entry.
/// `began` holds the labels of `basis.basic`. Returns kNone, kSolveFailed, kBasisChanged or
/// kNotFinite. To be called under the same guard as the run, with views it would accept.
/// @throws std::invalid_argument without a label, or if `basis.unit` is not empty.
[[nodiscard]] ReducedReason start_reduced_column(const cert::ReducedBasis &basis,
                                                 cert::SymCsrView h, const BasicLabels &began,
                                                 BasisSolver &solver, ReducedColumn &column);
/// After it, for the same basis: y by one solve with B'. Returns kNone, kSolveFailed or
/// kBasisChanged.
[[nodiscard]] ReducedReason solve_reduced_column(const cert::ReducedBasis &basis,
                                                 const BasicLabels &began, BasisSolver &solver,
                                                 ReducedColumn &column);
/// After both, for the same last label: `residuals`. The entries are in the order of
/// `basis.reduced`; the labels before the last one can be others than in the first call. Returns
/// kNone, or kNotFinite for an entry of M.
/// @throws as cert::direction_residuals.
[[nodiscard]] ReducedReason finish_reduced_column(const cert::ReducedBasis &basis,
                                                  ReducedColumn &column);

/// The run. `a` and `h` are the stored matrix that the solver's basis belongs to and the stored
/// Hessian (n rows, also if H = 0; both triangles). No column of `a` stores a row twice, which is
/// not tested here; BasisFactor::reset() refuses such a matrix.
///
/// `reduced` must hold EVERY superbasic label (with rows, BasisLayer::superbasics() is their
/// number; without, the layer is not started and says nothing), those too that have no place in a
/// factor. The result is about the directions that move the labels handed over and hold all others.
/// With one missing it is still true of those, but it says NOTHING about the point, and a report
/// made of it can be false; nothing here can notice it. The matrix is in the order of `reduced`. A
/// label that is temporary does not belong there, and the result says nothing about directions that
/// move one.
///
/// Without a label: positive definite if sigma is usable, because no direction is left then, and
/// the solver is asked for sigma alone; it is a proof if that is certified, like any other.
/// Without rows the solver is not used at all. The run ends at the first column that has no
/// solution or a value that is not finite; a column without a bound does not end it, because the
/// matrix is still of use.
/// A solve that fails is a reason and no exception. Asking for a repaired basis again is a new run.
/// With `kept`, which must have seen no other `a` and `h`, columns are taken from there and left
/// there; the solves that this saves are credited to the solver.
/// @throws std::invalid_argument if a view is malformed, sizes do not fit, or a label of `reduced`
/// does not exist, is basic or is given twice. Whatever the solver throws passes.
[[nodiscard]] ReducedRun run_reduced_hessian(const cert::SparseColumns &a, cert::SymCsrView h,
                                             std::span<const Index> reduced, BasisSolver &solver,
                                             ReducedReuse *kept = nullptr);

/// The same for the question whether the last label may join the others: its column is formed
/// first. If the error of that alone already forbids a bound (own_column) the run ends there with
/// kErrorTooLarge, one column and two solves. Otherwise its numbers are used again after those of
/// the others, and if the solves give the same answers the result is that of the run above, bit for
/// bit.
/// @throws as run_reduced_hessian().
[[nodiscard]] ReducedRun try_last_label(const cert::SparseColumns &a, cert::SymCsrView h,
                                        std::span<const Index> reduced, BasisSolver &solver,
                                        ReducedReuse *kept = nullptr);

} // namespace hven::detail::kernel
