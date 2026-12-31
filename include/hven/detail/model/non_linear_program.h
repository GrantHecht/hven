// Derived from ASSET (AlabamaASRL/asset_asrl), https://github.com/AlabamaASRL/asset_asrl
// Copyright 2020-present The University of Alabama-Astrodynamics and Space Research Lab.
// Original developer: James B. Pezent. Licensed under the Apache License, Version 2.0
// (notices/asset-apache2.txt).
//
// Modified in hven. Copyright 2026-present Grant R. Hecht. Apache License, Version 2.0
// (see LICENSE).

// This file defines the default composite non-linear program class
// for interfacing with IpmSolver. This class is responsible for combining many different
// dense or sparse objective or constraints into a single optimization problem and
// manages all memory allocation, sparsity pattern computation, work partitioning, and function
// evaluation.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <Eigen/Sparse>
#include <fmt/format.h>

#include <hven/detail/barrier/bound_set.h>
#include <hven/detail/core/eigen_types.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/model/claim_restatement.h>
#include <hven/detail/model/fixed_variable_row.h>
#include <hven/detail/model/fixed_variable_treatment.h>
#include <hven/detail/util/thread_pool.h>
#include <hven/model/claim_stream_source.h>
#include <hven/model/constraint_function.h>
#include <hven/model/nlp_assembly.h>
#include <hven/model/objective_function.h>

namespace hven::detail {

class FeasiblePointJudge;

/// Smallest per-partition KKT element count worth dispatching for. Below it the
/// thread-dispatch overhead dominates the work, so the partition count is capped
/// at num_user_kkt_elems_ / this.
inline constexpr int kMinKktElementsPerPartition = 1000;

/// @brief The partitioned evaluation engine, and a Level 2 provider.
///
/// assemble() reaches the same per-shape passes the eval_ entry points do, call
/// for call, over the same machinery; the only step moved out to the consumer is
/// the solver-coefficient scatter the mapping table transfers.
///
/// The fill path has two halves, and the capability declaration turns on the
/// difference:
///
///   * The KKT fill is DIRECT. Each piece writes the consumer's value array in
///     place, at offsets its claim recorded, under the canonical-column lock
///     protocol. There is no provider-owned matrix and no copy.
///   * The RIGHT-HAND-SIDE fill goes through a provider-owned intermediate --
///     each piece accumulates into its own claim slots, and the fill_* entries
///     fold those slots into the consumer's vectors.
///
/// That intermediate is what makes the fill deterministic: the fold walks
/// contention-free claim slots in claim order, so the same problem produces
/// bit-identical right-hand sides at any evaluation-thread count.
///
/// Accumulation-value determinism is a property of this path, not a library
/// absolute. Layout determinism -- claim order, structural keys and location
/// tables -- holds on every path.
struct NonLinearProgram : public NlpAssembly {
    using VectorXi = Eigen::VectorXi;
    using VectorXd = Eigen::VectorXd;
    using MatrixXi = Eigen::MatrixXi;

    int num_partitions_ = 1;

    // The three master piece lists are public, and writing one is a structural
    // mutation: everything derived from them describes the lists as laid, so a
    // write here is declared by re-laying -- make_nlp(), or adopting a
    // declaration that carries the new pieces. Reading the declaration or the
    // structural key without one is refused by name, and the published claim
    // stream is rebuilt at the next lay whenever a piece is not one this layout
    // laid. Neither guard can see a master entry assigned from another laid
    // piece of the same problem.
    ///
    /// Objective functions that will be partitioned across work partitions
    /// (part_obj_).
    std::vector<ObjectiveFunction> objectives_;

    /// Equality constraint functions that will be partitioned across work
    /// partitions (part_eq_).
    std::vector<ConstraintFunction> equality_constraints_;

    /// Inequality constraint functions that will be partitioned across work
    /// partitions (part_iq_).
    std::vector<ConstraintFunction> inequality_constraints_;

    /// Per partition: the ObjectiveFunctions assigned to it.
    std::vector<std::vector<ObjectiveFunction>> part_obj_;

    /// Per partition: the equality_constraints_ assigned to it.
    std::vector<std::vector<ConstraintFunction>> part_eq_;

    /// Per partition: the inequality_constraints_ assigned to it.
    std::vector<std::vector<ConstraintFunction>> part_iq_;

    int primal_vars_ = 0; // Number of design variables
    int slack_vars_ = 0;  // Number of slack variables appended to problem. One for every inequalcon
    int equal_cons_ = 0;  // Number of equality constraints,
    int inequal_cons_ = 0; // Number of inequality constraints
    int kkt_dim_ = 0; // Edge dimension of KKT matrix: = primal_vars_ + slack_vars_ + equal_cons_ +
                      // inequal_cons_

    VectorXi kkt_coeff_rows_; // matched row indices
    VectorXi kkt_coeff_cols_; // matched col indices
    VectorXi kkt_coeff_part_ids_;
    VectorXi kkt_locations_;

    int num_user_kkt_elems_ = 0;
    int num_solver_kkt_elems_ = 0;
    int num_kkt_elems_ = 0;

    VectorXd solver_coeffs_;
    /// Start offset of the solver-supplied slack Jacobian data (usually ones).
    int slack_jac_data_start_;
    /// Start offset of the solver-supplied diagonal elements for inertia
    /// modification or least-norm solving.
    int primal_diags_data_start_;
    /// Start offset of the solver-supplied diagonals for the slack elements in
    /// the Hessian -- used by interior-point methods, zeros for SQP.
    int slack_diag_data_start_;
    /// Start offset of the solver-supplied equality pivots.
    int e_pivot_data_start_;
    /// Start offset of the solver-supplied inequality pivots.
    int i_pivot_data_start_;

    std::vector<std::mutex> kkt_locks_;
    int num_kkt_clashes_ = 0;

    /// [i] = -1 if no fill clash, [i] = mutex lock index otherwise
    VectorXi kkt_clashes_;

    VectorXd rhs_coeffs_;
    VectorXi rhs_coeff_rows_;

    int num_pgx_elems_ = 0;
    int num_agx_elems_ = 0;
    int num_icon_elems_ = 0;
    int num_econ_elems_ = 0;
    int num_rhs_elems_ = 0;

    int pgx_data_start_ = 0;
    int agx_data_start_ = 0;
    int econ_data_start_ = 0;
    int icon_data_start_ = 0;

    NonLinearProgram(int NumParts) { this->num_partitions_ = std::max(NumParts, 1); }
    NonLinearProgram(int PV, int EQ, int IQ, std::vector<ObjectiveFunction> &obj,
                     std::vector<ConstraintFunction> &eq, std::vector<ConstraintFunction> &ineq,
                     int NumParts) {
        this->num_partitions_ = std::max(NumParts, 1);

        this->objectives_ = obj;
        this->equality_constraints_ = eq;
        this->inequality_constraints_ = ineq;
        this->make_nlp(PV, EQ, IQ);
    }

    /// @brief Lays the whole problem out over PV primal variables, EQ equality
    ///        rows and IQ inequality rows, from the objective and constraint
    ///        lists as they stand.
    ///
    /// EQ is the count of equality rows the USER's own constraint functions
    /// address. The MakeConstraint fixed-variable treatment appends its internal
    /// fixing rows on top of that count, so equal_cons_ is EQ only while no such
    /// row is installed; a caller re-materializing an already configured NLP
    /// hands back user_equal_cons_ (which is EQ as passed here), not equal_cons_.
    /// This call drops any installed fixing row itself -- it re-materializes the
    /// bounds those rows were derived from, so the next configuration re-derives
    /// them.
    void make_nlp(int PV, int EQ, int IQ);

    /// @brief Adopts a declaration whose row counts are the row space AS LAID,
    ///        fixing rows included, and lays the problem out from it.
    ///
    /// equality_rows_ is the AS-LAID count, fixing rows included; this entry
    /// lifts the declared fixing rows off the equality tail, lays from the user
    /// count that leaves, and appends them again over the same chain the
    /// treatment that produced them uses.
    ///
    /// The order of operations, which is observable through the bound merge:
    ///   1. @p declaration.validate() -- nothing is touched until it passes.
    ///   2. the three piece lists move in, each piece taking its declared
    ///      thread mode.
    ///   3. the staged bounds are cleared, then the declared records are
    ///      replayed through set_variable_bound() in DECLARATION ORDER. A record
    ///      that is unbounded on both sides narrows nothing and is dropped
    ///      there, so the replayed list is the declared one less those; the
    ///      merged bounds, and therefore the key, are the same either way.
    ///   4. the partition count becomes the declared one -- a request the lay's
    ///      cap may reduce; declaration() reports the adopted count.
    ///   5. the layout runs, from the declared counts less
    ///      @p declaration.fixing_rows_.
    ///   6. the lifted fixing rows are appended again and the layout is re-laid
    ///      over them.
    ///
    /// Steps 5 and 6 are the history the source layout was laid by -- a
    /// user-row lay, then the internal rows -- which is what makes the round
    /// trip exact with fixing rows present: the claim stream, the row space and
    /// the adopting problem's own fixing-row count all come back the same.
    ///
    /// What does NOT come back is the CLASSIFICATION those rows were derived
    /// from: the adopting problem reports the fixing rows through
    /// internal_fixed_constraints() while fixed_variable_indices() is
    /// UNCHANGED -- empty on a target that never configured a treatment, and
    /// otherwise still whatever its last one recorded -- until the next
    /// configure_variable_treatment discards the rows and re-derives both from
    /// the replayed bounds.
    ///
    /// EVERY REFUSAL IS MADE BEFORE ANYTHING MOVES: a refused adoption leaves
    /// the problem on hand exactly as it was, down to its layout, its stored
    /// declaration and its structure epoch.
    ///
    /// @param declaration the pieces, thread modes, dimensions, bounds and
    ///                    requested partition count to lay from; moved out of.
    /// @throws std::invalid_argument through @p declaration.validate() -- a
    ///         non-positive partition count, negative dimensions, piece row
    ///         counts that do not sum to the declared row counts, a piece row
    ///         sum past INT_MAX, an out-of-range bound index, a NaN bound, an
    ///         inverted single record or an empty bound intersection; and a
    ///         fixing-row count the tail of the equality list does not have one
    ///         single-row piece each for.
    /// @throws std::invalid_argument from this entry itself if the declaration
    ///         carries no pieces but declares equality or inequality rows (this
    ///         entry lays a problem out of its pieces); if a declared internal
    ///         fixing row names other than exactly one constraint row; or if
    ///         one names an equality row outside the [declared equality rows
    ///         less the fixing-row count, declared equality rows) band.
    void adopt_declaration(AssemblyDeclaration declaration);

    /// One staged variable-bound declaration, as handed to set_variable_bound.
    /// Recorded verbatim (no merging at declaration time) so that repeated
    /// make_nlp calls re-derive the same tightest-wins result from the same
    /// history.
    struct VariableBoundStage {
        int index_;
        double lower_;
        double upper_;
    };

    /// Staged variable-bound declarations, applied by make_nlp. Declaration
    /// may precede sizing (primal_vars_ is only known once make_nlp runs), so
    /// index-range validation and the tightest-wins merge both happen at
    /// materialization time, not here. Cleared only by clear_variable_bounds().
    std::vector<VariableBoundStage> staged_variable_bounds_;

    /// Dense per-primal-variable bounds materialized from
    /// staged_variable_bounds_ by make_nlp. Length primal_vars_ after
    /// make_nlp; -inf/+inf where no staged bound narrows the variable. Empty
    /// (size 0) before the first make_nlp call or after clear_variable_bounds().
    VectorXd x_lower_;
    VectorXd x_upper_;

    /// THE ABSENT-BOUND RULE'S THRESHOLD (CommonOptions::infinite_bound;
    /// detail/model/absent_bound.h). Every bound this program stages or adopts is
    /// read through it: a value at or beyond it is the infinity of its sign, so
    /// the staged records, x_lower_/x_upper_, the declaration and the bound digest
    /// all describe the bounds as the rule reads them. Fixed for the program's
    /// life once a bound is staged (set_infinite_bound); a Problem that solves
    /// under another threshold builds another program.
    double infinite_bound_ = detail::kDefaultInfiniteBound;

    /// How many sides of the MATERIALIZED box are absent because a declared
    /// finite value was read as an infinity: counted once per (variable, side),
    /// however many records declared that side, and only where the side is
    /// infinite after the tightest-wins merge (a side another record narrowed to
    /// a finite value is not absent). Written by materialize_variable_bounds()
    /// and update_variable_bound_values() (one declared pair per variable, so the
    /// same count); 0 before the first lay and after clear_variable_bounds().
    Index absent_bounds_ = 0;

    /// The staged records' absent sides, for absent_bounds_: (variable, sides),
    /// bit 0 the lower side and bit 1 the upper, one entry per staged
    /// declaration that read a finite value as an infinity. Cleared with the
    /// records.
    std::vector<std::pair<int, unsigned char>> staged_absent_sides_;

    /// How many finite bound values the program's SOURCE read as absent before
    /// handing its bounds here (an Nlp's NlpProblemModel, rows included). Set by
    /// make_nlp_program from its model and re-set by the Problem at each
    /// interior-point solve entry; reported with absent_bounds_ in the census
    /// and the solve-begin trace event.
    Index source_absent_bounds_ = 0;

    /// @brief Sets the absent-bound threshold before any bound is staged.
    /// @throws std::invalid_argument if @p infinite_bound is not > 0.
    /// @throws std::logic_error once a bound is staged or materialized.
    void set_infinite_bound(double infinite_bound) {
        if (!(infinite_bound > 0.0)) {
            throw std::invalid_argument(fmt::format(
                "NonLinearProgram: infinite_bound must be > 0 (kInfinity is legal), got {}",
                infinite_bound));
        }
        if (!this->staged_variable_bounds_.empty() || this->x_lower_.size() != 0) {
            throw std::logic_error(
                "NonLinearProgram::set_infinite_bound: bounds are already staged under the "
                "current threshold; build a new program to change it");
        }
        this->infinite_bound_ = infinite_bound;
    }

    /// @brief Stages a bound declaration for primal variable global_index.
    ///
    /// Repeated declarations on the same index are intersected (tightest wins)
    /// when make_nlp materializes x_lower_/x_upper_: l = max(l_prev, l_new),
    /// u = min(u_prev, u_new). A declaration with both bounds infinite leaves
    /// the variable unbounded and is a no-op. Each side is first read through the
    /// absent-bound rule (infinite_bound_).
    ///
    /// @throws std::invalid_argument on a NaN bound, since it cannot
    ///         participate in the max/min merge; and on a pair the rule makes
    ///         empty (a lower bound read as +inf, an upper read as -inf, or both
    ///         sides one infinity), naming the declared values and the threshold.
    void set_variable_bound(int global_index, double lower, double upper) {
        if (std::isnan(lower) || std::isnan(upper)) {
            throw std::invalid_argument(
                fmt::format("set_variable_bound: bound for index {0} is NaN (lower={1}, "
                            "upper={2})",
                            global_index, lower, upper));
        }
        const int absent = (detail::reads_as_absent(lower, this->infinite_bound_) ? 1 : 0) +
                           (detail::reads_as_absent(upper, this->infinite_bound_) ? 1 : 0);
        const double lo = detail::normalize_bound(lower, this->infinite_bound_);
        const double up = detail::normalize_bound(upper, this->infinite_bound_);
        if (absent > 0 && (lo > up || (lo == up && !std::isfinite(lo)))) {
            throw std::invalid_argument(fmt::format(
                "set_variable_bound: variable {0} has no interval (lower={1}, upper={2}){3}",
                global_index, lower, upper,
                detail::absent_bound_clause(lower, upper, this->infinite_bound_)));
        }
        if (absent > 0) {
            const auto sides = static_cast<unsigned char>(
                (detail::reads_as_absent(lower, this->infinite_bound_) ? 1U : 0U) |
                (detail::reads_as_absent(upper, this->infinite_bound_) ? 2U : 0U));
            this->staged_absent_sides_.emplace_back(global_index, sides);
        }
        constexpr double kInf = std::numeric_limits<double>::infinity();
        if (lo == -kInf && up == kInf) {
            return;
        }
        this->staged_variable_bounds_.push_back({global_index, lo, up});
    }

    /// Drops every staged declaration and the materialized x_lower_/x_upper_
    /// vectors. The next make_nlp call starts from an unbounded problem.
    void clear_variable_bounds() {
        this->staged_variable_bounds_.clear();
        this->staged_absent_sides_.clear();
        this->x_lower_.resize(0);
        this->x_upper_.resize(0);
        this->absent_bounds_ = 0;
        this->bounds_revision_++;
    }

    /// @brief Adopts new VALUES for the materialized variable bounds, keeping the
    ///        layout, the analysis it was laid for and the structural key.
    ///
    /// For a bound change that keeps every variable's bound STRUCTURE -- which
    /// sides are finite, and which variables are fixed -- the structures, the
    /// partitioning, the structure epoch and the bound digest (which digests
    /// only that structure) all stand. What moves:
    ///   - x_lower_/x_upper_, and the staged and laid bound records, rewritten
    ///     one record per bounded variable (the declaration's records are
    ///     re-materialized from them on their next read);
    ///   - when a classification is in force, the bound set's values, re-derived
    ///     with the configured relax factor, and the fixed values (under
    ///     MakeParameter, the values an eliminated variable is pinned at).
    /// bounds_revision_ is NOT bumped, so the next configure_variable_treatment
    /// with the same treatment and factor changes nothing.
    ///
    /// The one exception: under MakeConstraint, a fixed variable's VALUE is held
    /// by its internal fixing row, so a changed fixing value bumps
    /// bounds_revision_ and the next configuration re-installs those rows (a
    /// re-lay, which the interior-point engine counts as an analysis).
    ///
    /// PRECONDITION: the materialized bounds hold one record per bounded variable
    /// (as make_nlp produces them). The bound digest is taken before and after the
    /// update and a change in it throws std::logic_error.
    ///
    /// @param lower primal_vars_ entries. @param upper primal_vars_ entries.
    /// @return false exactly when the MakeConstraint exception applied.
    /// @throws std::logic_error if the bound digest moved across the update.
    /// @throws std::invalid_argument before anything is written: before the
    ///         first make_nlp, on a wrong length, on a NaN, inverted or
    ///         fixed-at-infinity pair, or on a variable whose bound structure
    ///         differs from the materialized one (naming it).
    bool update_variable_bound_values(ConstEigenRef<VectorXd> lower, ConstEigenRef<VectorXd> upper);

    /// True iff any primal variable has a finite lower or upper bound after
    /// materialization. False before the first make_nlp call.
    bool has_variable_bounds() const {
        if (this->x_lower_.size() == 0) {
            return false;
        }
        constexpr double kInf = std::numeric_limits<double>::infinity();
        return (this->x_lower_.array() > -kInf).any() || (this->x_upper_.array() < kInf).any();
    }

    // Bound-fixed variable treatment
    //
    // A variable declared with lower == upper carries no degree of freedom. Under
    // MakeParameter it is ELIMINATED: it does not appear in the solver's variable
    // space, and the factorized system is narrower by one row and column per
    // eliminated variable. The elimination splits each function's index map by
    // role -- the INPUT map is left alone, so a function still reads exactly the
    // variables it was declared over out of a full-space buffer, and only the
    // OUTPUT map is rewritten at configuration time from the pristine input map:
    // retained variables renumbered into the reduced space, eliminated ones
    // marked -1, and the location tables, sparsity pattern, clash marks and
    // solver-coefficient ranges rebuilt over it.
    //
    // Element CLAIMS stay exactly as they were -- same count, same contiguous
    // per-application ranges -- because the scatters walk their claims in lockstep
    // with the function's own loop bounds; a -1 element keeps its claim and names
    // no matrix entry.
    //
    // Identity fast path. With no fixed variables nothing is rewritten at all.
    // The other two treatments take that path throughout and differ only in what
    // classification records: MakeConstraint records no bound for the variable
    // and appends one internal equality row per fixed variable; RelaxBounds
    // records an ordinary relaxed bound pair, changing nothing structural.

    /// @brief Classifies every primal variable against the materialized
    ///        x_lower_/x_upper_ (free / lower-only / upper-only / two-sided /
    ///        fixed), records the finite bounds of everything the treatment
    ///        leaves bounded in variable_bound_set_, and then applies the
    ///        treatment to the fixed variables: under MakeParameter rewriting
    ///        every function's output map into the reduced space and rebuilding
    ///        the KKT/RHS structures over it, under MakeConstraint appending one
    ///        internal equality row per fixed variable and re-laying the layout
    ///        over the widened row space, and under RelaxBounds nothing
    ///        structural at all.
    ///
    /// Called once at solve setup. Idempotent and re-entrant: a call that
    /// repeats the same treatment, the same relax factor, and the same bound
    /// state returns immediately having changed nothing (another @p max_bound_shift alone
    /// rewrites the recorded bound values and nothing else); a call that changes the
    /// treatment, the factor, or arrives after the bounds were re-materialized
    /// (make_nlp / clear_variable_bounds) reclassifies from scratch. Every
    /// rewritten output map is regenerated from the pristine input map, which is
    /// never edited, and every internal fixing row is dropped before the new
    /// classification derives its own, so repeated configuration cannot compound.
    ///
    /// @param max_bound_shift The most any finite bound is moved, > 0: a bound b moves by
    ///        min(max_bound_shift, bound_relax_factor * max(1, |b|)), and by one unit in the last
    ///        place at least where the factor is positive.
    ///
    /// @return true iff this call rebuilt the KKT/RHS structures, in which case
    ///         the caller must re-read the dimensions and recompute the sparsity
    ///         pattern (IpmSolver does both at its solve entry). false
    ///         means nothing changed.
    ///
    /// @throws std::invalid_argument for an unrecognized treatment, for a
    ///         negative or non-finite relax factor, for a cap that is not > 0, for an infinite
    ///         fixing value, for a zero relax factor under RelaxBounds while a variable is fixed
    ///         (the pair would be pushed nowhere and the barrier would divide by zero), and, under
    ///         MakeParameter only, for a problem all of whose variables are fixed.
    bool configure_variable_treatment(IpmFixedVariableTreatment treatment,
                                      double bound_relax_factor,
                                      double max_bound_shift = kMaxBoundShift);

    /// Width of the primal block of the KKT system the solver factorizes:
    /// primal_vars_ minus the eliminated variables. This is the size of every
    /// primal vector the solver works with, and the size gather_reduced_x
    /// compacts to and scatter_full_x expands from. Equal to primal_vars_ on the
    /// identity path.
    int reduced_primal_vars() const { return this->reduced_primal_vars_count_; }

    /// True iff at least one variable was eliminated by the configured
    /// treatment. The guard for every piece of reduction work outside the
    /// scatters (which carry their own, per-function): when it is false the
    /// solver runs exactly the code it ran before the treatment existed.
    bool is_reduced() const { return this->fixed_reduction_active_; }

    /// The finite bounds that survived classification (variables the treatment
    /// eliminated or handed to an internal equality row excluded), in REDUCED
    /// indices -- the same space every primal vector the solver holds is in --
    /// and relaxed by the configured factor. Empty before
    /// configure_variable_treatment has run.
    const BoundSet &variable_bound_set() const { return this->variable_bound_set_; }

    /// Indices of the variables the treatment acted on -- the ones whose declared
    /// bounds are equal -- in the FULL problem space, ascending. Empty when
    /// nothing is fixed, whatever the treatment.
    const VectorXi &fixed_variable_indices() const { return this->fixed_idx_; }

    /// Values those variables are fixed at, parallel to
    /// fixed_variable_indices(). Under MakeParameter they are pinned there
    /// exactly; under the other two treatments they are what the internal
    /// equality row, or the relaxed bound pair, holds the variable to.
    const VectorXd &fixed_variable_values() const { return this->fixed_vals_; }

    /// Number of internal equality rows the MakeConstraint treatment currently
    /// has installed: one per fixed variable, at the tail of
    /// equality_constraints_ and of the equality row space. Zero under every
    /// other treatment, and zero whenever nothing is fixed.
    int internal_fixed_constraints() const { return this->internal_fixed_cons_; }

    /// Full-space index -> reduced index, -1 for an eliminated variable. Empty
    /// on the identity path (where the map is the identity).
    const VectorXi &full_to_reduced() const { return this->full_to_reduced_; }

    /// Reduced index -> full-space index. Empty on the identity path.
    const VectorXi &reduced_to_full() const { return this->reduced_to_full_; }

    /// @brief Compacts a full-space primal vector into reduced_primal_vars()
    ///        entries, dropping the eliminated coordinates. Used at the solve
    ///        entry to turn a caller's initial guess into the solver's iterate.
    ///        Pass-through copy on the identity path.
    /// @throws std::invalid_argument on a size mismatch.
    void gather_reduced_x(ConstEigenRef<VectorXd> x_full, EigenRef<VectorXd> x_reduced) const;

    /// @brief Expands a reduced primal vector back to primal_vars_ entries,
    ///        writing each eliminated coordinate's pinned value.
    ///
    /// Two callers, and they are the whole reinsertion story: every evaluation
    /// builds the full-space buffer the functions read with it, and the solver
    /// uses it once at its return boundary to hand the solution back in the
    /// caller's own variable space. Pass-through copy on the identity path.
    ///
    /// @throws std::invalid_argument on a size mismatch.
    void scatter_full_x(ConstEigenRef<VectorXd> x_reduced, EigenRef<VectorXd> x_full) const;

    /// @brief The full-space primal vector the objective and constraint
    ///        functions must read, given the solver's reduced iterate.
    ///
    /// Returns a view of @p x itself on the identity path -- no buffer, no copy.
    /// Otherwise returns a view of an internal buffer, valid until the next
    /// call. Like vals_scratch_, that buffer is safe to share because a single
    /// NLP is inside at most one evaluation at a time; the parallelism inside an
    /// evaluation only reads it.
    Eigen::Ref<const VectorXd> primal_view(ConstEigenRef<VectorXd> x) {
        if (!this->fixed_reduction_active_) {
            return x;
        }
        this->full_x_scratch_.resize(this->primal_vars_);
        this->scatter_full_x(x, this->full_x_scratch_);
        return this->full_x_scratch_;
    }

  private:
    // Two of the four terms configure_variable_treatment's idempotence test
    // compares, and its only reader; the other two, fixed_treatment_valid_ and
    // configured_bounds_revision_, are public and declared below.
    //
    // Private because they describe what the last CONFIGURATION was told, which
    // may predate the caller's own solve. The treatment a SOLVE actually ran
    // under is reported per call as
    // IpmSolver::SolveResult::fixed_variable_treatment_.

    /// Selected treatment, as last configured.
    IpmFixedVariableTreatment variable_treatment_ = IpmFixedVariableTreatment::kMakeParameter;
    /// Relax factor, as last configured.
    double bound_relax_factor_ = 0.0;
    /// The cap on a bound's move, as last configured.
    double max_bound_shift_ = kMaxBoundShift;
    /// Rewrites the bound set's values from the declared bounds, the factor and the cap.
    void record_relaxed_bounds();

  public:
    /// Bumped whenever x_lower_/x_upper_ are (re)materialized or dropped, so
    /// configure_variable_treatment can tell a repeat call from a real change.
    /// Staging a declaration does NOT bump it: staged declarations only reach
    /// x_lower_/x_upper_ through make_nlp, which does.
    long bounds_revision_ = 0;

    /// True once a classification pass has produced structures consistent with
    /// the current bounds. make_nlp clears it: it rebuilds the whole layout from
    /// the pristine full space, so whatever the previous configuration derived
    /// is gone.
    bool fixed_treatment_valid_ = false;
    long configured_bounds_revision_ = -1;

    /// Cached is_reduced() answer -- the bool the evaluation-path guards outside
    /// the scatters read.
    bool fixed_reduction_active_ = false;
    int reduced_primal_vars_count_ = 0;

    VectorXi full_to_reduced_; ///< primal_vars_ entries, -1 where eliminated.
    VectorXi reduced_to_full_; ///< reduced_primal_vars_count_ entries.
    VectorXi fixed_idx_;       ///< Fixed variable indices, ascending.
    VectorXd fixed_vals_;      ///< The values they are fixed at.

    /// Equality-row count of the user's own constraint functions, as handed to
    /// make_nlp. equal_cons_ counts the internal fixing rows the MakeConstraint
    /// treatment installs on top of it, and this is the count the row space
    /// returns to when they are dropped.
    int user_equal_cons_ = 0;

    /// Internal fixing rows currently installed -- see
    /// internal_fixed_constraints(). They occupy the tail of
    /// equality_constraints_ and the tail of the equality row space, so dropping
    /// them is a truncation at both ends and no user row is ever renumbered.
    int internal_fixed_cons_ = 0;

    /// Full-space buffer the objective and constraint functions read while the
    /// solver iterates in the reduced space -- reduced values in their own
    /// coordinates plus the pinned ones. Empty and untouched on the identity
    /// path. See primal_view().
    VectorXd full_x_scratch_;

    BoundSet variable_bound_set_;

    void count_elems();

    void materialize_variable_bounds();

    void analyze_partitioning();

    void get_mat_space();

    /// Sets unique_constraints_ on every partition copy of a constraint
    /// function: false when one of its rows is also named by an application in
    /// another partition (a shared row two partitions write), true otherwise.
    /// The Jacobian scatter locks a contested column only for a function whose
    /// flag is false, so two partitions writing one Jacobian entry serialise.
    void mark_shared_constraint_rows();

    void get_rhs_space();

    void set_mat_dimensions();

    void set_rhs_dimensions();

    void finalize_data();

    /// The set_mat_dimensions -> finalize_data chain: everything whose layout
    /// depends on the width of the solver's primal block. Run once by make_nlp
    /// over the full space, and again by configure_variable_treatment whenever
    /// that width changes.
    void rebuild_structures();

    /// count_elems -> analyze_partitioning: the part of make_nlp's tail that
    /// depends on WHICH functions the problem has rather than on how wide its
    /// primal block is. Run whenever that set changes -- which is whenever the
    /// MakeConstraint treatment installs or drops its internal fixing rows -- and
    /// always followed by a map install-or-clear and rebuild_structures(), in
    /// that order, because re-partitioning hands out fresh copies of the master
    /// functions and those copies carry the pristine input map.
    ///
    /// make_nlp's partition CAP is deliberately not repeated: the only thing that
    /// reaches here adds work rather than removing it, so re-capping could only
    /// ever widen the partitioning, and holding it where the transcription left it
    /// keeps a treatment switch from silently re-partitioning the problem.
    void refresh_function_partitions();

    /// Appends one internal equality row per entry of fixed_idx_/fixed_vals_ and
    /// grows equal_cons_ by that many. The layout is NOT re-laid here; the caller
    /// owns that (see refresh_function_partitions).
    void install_fixed_variable_rows();

    /// @brief Splices already-built internal fixing rows onto the tail of the
    ///        equality list and records them.
    /// @param rows the rows to append, moved out of; one row each.
    ///
    /// The ONE place the internal_fixed_cons_ / equal_cons_ pair is written by
    /// an install, so the two callers that install rows -- the treatment, which
    /// builds its rows from the classification, and the adoption entry, which
    /// carries the declared ones across its lay -- cannot drift apart on the
    /// bookkeeping the make_nlp invariant checks. All or nothing: a throw
    /// part-way through leaves the list and the count agreeing.
    ///
    /// The layout is NOT re-laid here; the caller owns that.
    void splice_fixed_variable_rows(std::vector<ConstraintFunction> rows);

    /// Truncates the internal fixing rows off equality_constraints_ and returns
    /// equal_cons_ to user_equal_cons_. A no-op when none are installed. The
    /// layout is NOT re-laid here either: every caller either re-lays it or is
    /// about to overwrite the whole thing.
    void discard_fixed_variable_rows();

    /// Rewrites every partitioned function's output map into the reduced space
    /// from its pristine input map (-1 where the variable is eliminated).
    void install_function_output_maps();

    /// Puts every partitioned function back on its pristine input map.
    void clear_function_output_maps();

    void analyze_sparsity(Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);
    void make_compressed() {
        // The claim digest is taken over the two arrays this drops, and it is
        // deferred, so it is digested HERE before its source goes away -- the
        // one place a laid layout's claim stream stops being readable without
        // a re-lay having replaced it.
        (void)this->claim_digest();
        this->kkt_coeff_part_ids_.resize(0);
        this->kkt_coeff_rows_.resize(0);
        this->kkt_coeff_cols_.resize(0);
    }

    /// Views into the solver-coefficient block of solver_coeffs_, and the
    /// matching column/row index views into kkt_coeff_cols_/kkt_coeff_rows_.
    EigenRef<VectorXd> slack_coeffs() {
        return this->solver_coeffs_.segment(this->slack_jac_data_start_, this->slack_vars_);
    }
    EigenRef<VectorXd> primal_diag_coeffs() {
        return this->solver_coeffs_.segment(this->primal_diags_data_start_,
                                            this->reduced_primal_vars_count_);
    }
    EigenRef<VectorXd> slack_diag_coeffs() {
        return this->solver_coeffs_.segment(this->slack_diag_data_start_, this->slack_vars_);
    }
    EigenRef<VectorXd> e_pivot_coeffs() {
        return this->solver_coeffs_.segment(this->e_pivot_data_start_, this->equal_cons_);
    }
    EigenRef<VectorXd> i_pivot_coeffs() {
        return this->solver_coeffs_.segment(this->i_pivot_data_start_, this->inequal_cons_);
    }

    EigenRef<VectorXi> slack_coeff_cols() {
        return this->kkt_coeff_cols_.segment(
            this->slack_jac_data_start_ + this->num_user_kkt_elems_, this->slack_vars_);
    }
    EigenRef<VectorXi> primal_diag_coeff_cols() {
        return this->kkt_coeff_cols_.segment(this->primal_diags_data_start_ +
                                                 this->num_user_kkt_elems_,
                                             this->reduced_primal_vars_count_);
    }
    EigenRef<VectorXi> slack_diag_coeff_cols() {
        return this->kkt_coeff_cols_.segment(
            this->slack_diag_data_start_ + this->num_user_kkt_elems_, this->slack_vars_);
    }
    EigenRef<VectorXi> e_pivot_coeff_cols() {
        return this->kkt_coeff_cols_.segment(this->e_pivot_data_start_ + this->num_user_kkt_elems_,
                                             this->equal_cons_);
    }
    EigenRef<VectorXi> i_pivot_coeff_cols() {
        return this->kkt_coeff_cols_.segment(this->i_pivot_data_start_ + this->num_user_kkt_elems_,
                                             this->inequal_cons_);
    }

    EigenRef<VectorXi> slack_coeff_rows() {
        return this->kkt_coeff_rows_.segment(
            this->slack_jac_data_start_ + this->num_user_kkt_elems_, this->slack_vars_);
    }
    EigenRef<VectorXi> primal_diag_coeff_rows() {
        return this->kkt_coeff_rows_.segment(this->primal_diags_data_start_ +
                                                 this->num_user_kkt_elems_,
                                             this->reduced_primal_vars_count_);
    }
    EigenRef<VectorXi> slack_diag_coeff_rows() {
        return this->kkt_coeff_rows_.segment(
            this->slack_diag_data_start_ + this->num_user_kkt_elems_, this->slack_vars_);
    }
    EigenRef<VectorXi> e_pivot_coeff_rows() {
        return this->kkt_coeff_rows_.segment(this->e_pivot_data_start_ + this->num_user_kkt_elems_,
                                             this->equal_cons_);
    }
    EigenRef<VectorXi> i_pivot_coeff_rows() {
        return this->kkt_coeff_rows_.segment(this->i_pivot_data_start_ + this->num_user_kkt_elems_,
                                             this->inequal_cons_);
    }

    void set_primal_diags(const Eigen::VectorXd &pdiags) { this->primal_diag_coeffs() = pdiags; }
    void set_primal_diags(double val) { this->primal_diag_coeffs().setConstant(val); }
    void set_slack_diags(const Eigen::VectorXd &sdiags) { this->slack_diag_coeffs() = sdiags; }
    void set_slack_diags(double val) { this->slack_diag_coeffs().setConstant(val); }
    void set_e_pivots(const Eigen::VectorXd &epivs) { this->e_pivot_coeffs() = epivs; }
    void set_e_pivots(double val) { this->e_pivot_coeffs().setConstant(val); }
    void set_i_pivots(const Eigen::VectorXd &ipivs) { this->i_pivot_coeffs() = ipivs; }
    void set_i_pivots(double val) { this->i_pivot_coeffs().setConstant(val); }
    void set_slacks_ones() { this->slack_coeffs().setConstant(1.0); }

    void fill_solver_coeffs(Eigen::SparseMatrix<double, Eigen::RowMajor> &mat) {
        auto FillOp = [&](int start, int stop) {
            for (int i = start; i < stop; i++) {
                mat.valuePtr()[this->kkt_locations_.tail(this->num_solver_kkt_elems_)[i]] +=
                    this->solver_coeffs_[i];
            }
        };

        hven::detail::parallel_blocks(this->num_solver_kkt_elems_, FillOp, this->num_partitions_);
    }

    void assign_kkt_slack_hessian(const Eigen::Ref<const Eigen::VectorXd> &slhs,
                                  Eigen::SparseMatrix<double, Eigen::RowMajor> &mat) {
        int ofs = this->slack_diag_data_start_ + this->num_user_kkt_elems_;
        for (int i = 0; i < this->slack_vars_; i++) {
            mat.valuePtr()[this->kkt_locations_[ofs + i]] = slhs[i];
        }
    }
    void perturb_kkt_p_diags(double pert, Eigen::SparseMatrix<double, Eigen::RowMajor> &mat) {
        int ofs = this->primal_diags_data_start_ + this->num_user_kkt_elems_;
        for (int i = 0; i < this->reduced_primal_vars_count_; i++) {
            mat.valuePtr()[this->kkt_locations_[ofs + i]] += pert;
        }
    }
    // Post-assembly `+=` onto every constraint-row diagonal slot (the equality
    // and inequality pivot ranges), the mirror of perturb_kkt_p_diags over the
    // constraint block. The proximal primal-dual regularization mode applies
    // the dual shift (−δ_c) here as part of the base matrix, after the KKT
    // assembly and before the first factorization; the classic (default) mode
    // calls it on demand, at most once per phase, when a factorization reports
    // the singularity signal (see IpmSolver::factor_impl). Until either happens
    // these slots hold 0.0.
    void perturb_kkt_c_diags(double pert, Eigen::SparseMatrix<double, Eigen::RowMajor> &mat) {
        int eofs = this->e_pivot_data_start_ + this->num_user_kkt_elems_;
        for (int i = 0; i < this->equal_cons_; i++) {
            mat.valuePtr()[this->kkt_locations_[eofs + i]] += pert;
        }
        int iofs = this->i_pivot_data_start_ + this->num_user_kkt_elems_;
        for (int i = 0; i < this->inequal_cons_; i++) {
            mat.valuePtr()[this->kkt_locations_[iofs + i]] += pert;
        }
    }

    // Views into the right-hand-side coefficient arena of rhs_coeffs_.
    EigenRef<VectorXd> pgx_coeffs() {
        return this->rhs_coeffs_.segment(this->pgx_data_start_, this->num_pgx_elems_);
    }
    EigenRef<VectorXd> agx_coeffs() {
        return this->rhs_coeffs_.segment(this->agx_data_start_, this->num_agx_elems_);
    }
    EigenRef<VectorXd> econ_coeffs() {
        return this->rhs_coeffs_.segment(this->econ_data_start_, this->num_econ_elems_);
    }
    EigenRef<VectorXd> icon_coeffs() {
        return this->rhs_coeffs_.segment(this->icon_data_start_, this->num_icon_elems_);
    }

    EigenRef<VectorXi> pgx_coeff_rows() {
        return this->rhs_coeff_rows_.segment(this->pgx_data_start_, this->num_pgx_elems_);
    }
    EigenRef<VectorXi> agx_coeff_rows() {
        return this->rhs_coeff_rows_.segment(this->agx_data_start_, this->num_agx_elems_);
    }
    EigenRef<VectorXi> econ_coeff_rows() {
        return this->rhs_coeff_rows_.segment(this->econ_data_start_, this->num_econ_elems_);
    }
    EigenRef<VectorXi> icon_coeff_rows() {
        return this->rhs_coeff_rows_.segment(this->icon_data_start_, this->num_icon_elems_);
    }

    EigenRef<VectorXi> get_kkt_locations() {
        return this->kkt_locations_.head(this->num_user_kkt_elems_);
    }
    EigenRef<VectorXi> get_kkt_clashes() {
        return this->kkt_clashes_.head(this->reduced_primal_vars_count_);
    }

    void set_con_coeffs_zero() {
        this->econ_coeffs().setZero();
        this->icon_coeffs().setZero();
    }
    void set_pgx_coeffs_zero() { this->pgx_coeffs().setZero(); }
    void set_agx_coeffs_zero() { this->agx_coeffs().setZero(); }
    void set_rhs_coeffs_zero() {
        this->set_pgx_coeffs_zero();
        this->set_agx_coeffs_zero();
        this->set_con_coeffs_zero();
    }

    // Gradient rows for eliminated variables are marked -1 by get_gradient_space
    // (the claim keeps its size -- the function still writes a gradient value
    // per argument -- but that value has no row to be summed into). The skip is
    // hoisted to the call, so the unreduced fill loop is the original one and
    // the whole cost of the feature here is one branch per fill.
    void fill_pgx(EigenRef<VectorXd> PGX) {
        if (this->fixed_reduction_active_) {
            rhs_fill_op_reduced(PGX, this->pgx_coeffs(), this->pgx_coeff_rows());
        } else {
            rhs_fill_op(PGX, this->pgx_coeffs(), this->pgx_coeff_rows());
        }
    }
    void fill_agx(EigenRef<VectorXd> AGX) {
        if (this->fixed_reduction_active_) {
            rhs_fill_op_reduced(AGX, this->agx_coeffs(), this->agx_coeff_rows());
        } else {
            rhs_fill_op(AGX, this->agx_coeffs(), this->agx_coeff_rows());
        }
    }
    void fill_fxe(EigenRef<VectorXd> FXE) {
        this->rhs_fill_op(FXE, this->econ_coeffs(), this->econ_coeff_rows());
    }
    void fill_fxi(EigenRef<VectorXd> FXI) {
        this->rhs_fill_op(FXI, this->icon_coeffs(), this->icon_coeff_rows());
    }
    void fill_rhs(EigenRef<VectorXd> PGX, EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE,
                  EigenRef<VectorXd> FXI) {
        this->fill_pgx(PGX);
        this->fill_agx(AGX);
        this->fill_fxe(FXE);
        this->fill_fxi(FXI);
    }

    static void rhs_fill_op(EigenRef<VectorXd> target, EigenRef<VectorXd> source,
                            EigenRef<VectorXi> sourcelocs) {
        for (int i = 0; i < source.size(); i++) {
            target[sourcelocs[i]] += source[i];
        }
    }

    /// rhs_fill_op over a location table that may carry -1 for the gradient rows
    /// of eliminated variables. Those rows are dropped: an eliminated variable's
    /// stationarity row is not part of the reduced problem's residual, and its
    /// value at a solution is the bound multiplier that holds the variable at
    /// its bound. Reached only under is_reduced().
    static void rhs_fill_op_reduced(EigenRef<VectorXd> target, EigenRef<VectorXd> source,
                                    EigenRef<VectorXi> sourcelocs) {
        for (int i = 0; i < source.size(); i++) {
            const int row = sourcelocs[i];
            if (row >= 0) {
                target[row] += source[i];
            }
        }
    }

    /// Per-partition objective/value accumulator scratch, shared across
    /// eval_rhs/eval_ogc/eval_occ/eval_obj/eval_kkt/eval_aug. Each of those
    /// entry points is only ever invoked serially on this NLP instance -- a
    /// single NLP is inside at most one alg_impl call at a time (the outer
    /// control loop is single-threaded; the only concurrency is the
    /// parallel_sequence dispatch *within* one call, which writes disjoint
    /// vals_scratch_[thrnum] entries). Resized in place (assign() re-zeros
    /// without a realloc once sized to num_partitions_).
    std::vector<double> vals_scratch_;

    /// The judge every assemble() that forms the rows shows them to; null: none. Not owned:
    /// ProblemAccess::show_rows_to sets it for one solve, on a Problem of pieces or a program.
    FeasiblePointJudge *judge_ = nullptr;

    /// Evaluation passes run on this program, by the quantities each pass forms.
    /// Counted at the top of every pass, so the eval_ entry points, assemble() and
    /// the candidate evaluations are all covered. Read and reset through
    /// detail::ProblemAccess (SolveResult::work). The mapping, pass by pass:
    ///   objective_pass                      f
    ///   objective_constraints_pass          f, g
    ///   objective_gradient_constraints_pass f, grad f, g
    ///   first_order_rhs_pass                f, grad f, g, Jacobian (as J^T lambda)
    ///   first_order_kkt_pass                f, grad f, g, Jacobian
    ///   constraint_jacobian_pass            g, Jacobian
    ///   constraint_kkt_pass                 g, Jacobian, Hessian (constraint terms)
    ///   full_kkt_pass                       f, grad f, g, Jacobian, Hessian
    struct EvaluationTally {
        Index objective = 0;
        Index gradient = 0;
        Index constraints = 0;
        Index jacobian = 0;
        Index hessian = 0;
    };
    EvaluationTally evaluation_tally_;

    void eval_rhs(double ObjScale, ConstEigenRef<VectorXd> X, ConstEigenRef<VectorXd> LE,
                  ConstEigenRef<VectorXd> LI, double &val, EigenRef<VectorXd> PGX,
                  EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI);

    void eval_ogc(double ObjScale, ConstEigenRef<VectorXd> X, double &val, EigenRef<VectorXd> PGX,
                  EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI);

    void eval_occ(double ObjScale, ConstEigenRef<VectorXd> X, double &val, EigenRef<VectorXd> FXE,
                  EigenRef<VectorXd> FXI);

    void eval_obj(double ObjScale, ConstEigenRef<VectorXd> X, double &val);

    void eval_kkt(double ObjScale, ConstEigenRef<VectorXd> X, ConstEigenRef<VectorXd> LE,
                  ConstEigenRef<VectorXd> LI, double &val, EigenRef<VectorXd> PGX,
                  EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI,
                  Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);

    void eval_kkt_no(double ObjScale, ConstEigenRef<VectorXd> X, ConstEigenRef<VectorXd> LE,
                     ConstEigenRef<VectorXd> LI, double &val, EigenRef<VectorXd> PGX,
                     EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI,
                     Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);

    void eval_soe(double ObjScale, ConstEigenRef<VectorXd> X, ConstEigenRef<VectorXd> LE,
                  ConstEigenRef<VectorXd> LI, double &val, EigenRef<VectorXd> PGX,
                  EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI,
                  Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);

    void eval_aug(double ObjScale, ConstEigenRef<VectorXd> X, ConstEigenRef<VectorXd> LE,
                  ConstEigenRef<VectorXd> LI, double &val, EigenRef<VectorXd> PGX,
                  EigenRef<VectorXd> AGX, EigenRef<VectorXd> FXE, EigenRef<VectorXd> FXI,
                  Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);

    static void nlp_test(const Eigen::VectorXd &x, int n, std::shared_ptr<NonLinearProgram> nlp1,
                         std::shared_ptr<NonLinearProgram> nlp2);

    /// The declaration as of the last lay, and deliberately not as of now.
    ///
    /// Stored state, refreshed by rebuild_structures() and by nothing else, so
    /// it describes the structures actually on hand. Staging a bound
    /// declaration does not touch it -- staged declarations only reach the
    /// layout through make_nlp -- which is exactly what "unchanging except
    /// across a structural mutation" asks for, and what keeps the structural
    /// key from moving under a consumer between two evaluations of one layout.
    ///
    /// THE ROW SPACE IS THE ROW SPACE AS LAID. The MakeConstraint treatment
    /// installs one internal equality row per fixed variable, and those rows are
    /// APPENDED AFTER EVERY ROW THE TRANSCRIPTION DECLARED. No row a
    /// transcription named is ever renumbered, every declared global row
    /// identity survives a treatment change, and the row space grows only at its
    /// tail.
    ///
    /// TREATMENT CONFIGURATION IS A STRUCTURAL MUTATION and is treated as one
    /// throughout: visible through declaration(), through model_structure_key()
    /// and through structure_epoch(), exactly as any other structural mutation
    /// is. What it is NOT is visible in vector INDEXING -- nothing a consumer
    /// addresses by declared identity moves under it.
    ///
    /// MATERIALIZED ON FIRST READ AFTER A LAY, then held. The reference is to
    /// stored state and stays valid and unchanging until the next structural
    /// mutation; a re-lay leaves behind the OBLIGATION to refill the piece lists
    /// and bound records, which the first read after it discharges once. A
    /// consumer that never reads the declaration never pays for one, and no
    /// consumer pays per call.
    ///
    /// A REFERENCE DOES NOT SURVIVE A LAY: a re-lay empties this object's piece
    /// lists before it writes anything else, so a reference held across one
    /// reads as empty UNTIL the next read refills the same stored object --
    /// after which it reads the new layout. Neither state is the old
    /// declaration; emptiness is a courtesy in the window before the refill,
    /// not a guarantee that outlives it.
    ///
    /// Not reentrant against itself: the first read after a lay writes the
    /// stored state, so two threads reading a freshly laid declaration
    /// concurrently race. The contract forbids overlapping operations on one
    /// aggregate (see the threading sentence on NlpAssembly), so this asks for
    /// nothing new -- one thread drives the provider, and its fan-out is
    /// internal.
    ///
    /// @return The declaration the current layout was laid from.
    /// @throws std::invalid_argument if the master piece lists have been
    ///         mutated since the last lay -- see
    ///         require_master_lists_unmoved().
    /// @throws std::bad_alloc from the first read after a lay, which allocates:
    ///         it is the read that takes the deferred piece and bound copies.
    ///         Worth naming because assemble() calls this on every evaluation
    ///         and so inherits it, where an eager copy put the allocation in
    ///         make_nlp instead. The materializers are restartable -- each
    ///         clears its pending flag only after it has finished -- so a throw
    ///         here leaves the state owing and the next read re-derives it.
    /// @throws std::invalid_argument from the first read after a lay if a
    ///         block's pieces claim fewer rows in total than the row space
    ///         that block was laid over -- see shared_row_overcount(), which
    ///         materialize_declaration_pieces() calls per block. Rows laid
    ///         with no piece to claim them are a shape validate() tolerates
    ///         when a declaration carries no pieces at all, but this read
    ///         refuses it once pieces are read, because nothing on the
    ///         evaluation path below can evaluate a row no piece names. Only a
    ///         hand-laid layout can reach this; adopt_declaration() refuses
    ///         rows-without-pieces before a lay is ever attempted.
    const AssemblyDeclaration &declaration() const override {
        this->require_master_lists_unmoved();
        this->materialize_declaration_bounds();
        this->materialize_declaration_pieces();
        return this->declaration_;
    }

    /// Adopts a partition count, re-lays over it, and returns what was ADOPTED.
    ///
    /// The request is capped the same way a transcription's is: below
    /// kMinKktElementsPerPartition elements per partition there is not enough
    /// work to offset dispatch, so the count comes down. A caller that assumed
    /// its request was honoured would mis-key the structural key, whose
    /// partition conjunct is this return value.
    ///
    /// A non-positive request is REFUSED, naming the value, rather than clamped
    /// to one. Capping a request the work cannot support is this method's job
    /// and is reported honestly through the return value; a request for zero or
    /// fewer partitions is not a request this can serve at all, and silently
    /// serving something else would hand the caller a count it never asked for.
    ///
    /// Re-lays unconditionally, including when the adopted count is the one
    /// already in force: re-partitioning hands the claims out in a different
    /// order even when the claim STRUCTURE is identical, so any consumer state
    /// indexed by claim slot is stale and the epoch must say so.
    int negotiate_partition_count(int requested) override;

    /// The evaluation thread budget, which in this provider is the shared pool
    /// its partition fan-out dispatches to -- and that pool is PROCESS-GLOBAL.
    /// Setting it through one aggregate sets it for every aggregate in the
    /// process. Said plainly here because an aggregate-scoped setter otherwise
    /// implies a per-aggregate budget this provider does not have.
    int evaluation_threads() const override { return hven::detail::get_num_threads(); }
    void set_evaluation_threads(int n) override { hven::detail::set_num_threads(n); }

    /// @brief The three conjuncts of the LAST LAY: the claim digest, the
    ///        adopted partition count, and the bound digest.
    /// @return The structural key of the layout on hand.
    /// @throws std::invalid_argument if the master piece lists have been
    ///         mutated since the last lay -- the same guard declaration()
    ///         carries, for the same reason.
    ///
    /// Both digests are taken on FIRST READ after a lay and then held -- see
    /// claim_digest() and bound_digest() for what each is taken over, and
    /// materialize_declaration_bounds() for the one piece of declaration state
    /// a key read needs.
    ///
    /// Deferred rather than taken during the lay because both digests are
    /// O(claims) and O(variables) work that a consumer which never asks about
    /// structural identity has no use for -- and every consumer pays a layout,
    /// while only some ask. A consumer that does ask pays once per lay.
    ModelStructureKey model_structure_key() const override {
        this->require_master_lists_unmoved();
        return ModelStructureKey{this->claim_digest(), this->laid_partition_count_,
                                 this->bound_digest()};
    }

    /// kValuesFastPath, and only that.
    ///
    /// The values path is genuine: evaluate_candidate_values runs the objective
    /// and constraint VALUE evaluators and touches no derivative anywhere, so a
    /// consumer pricing a probe at values cost is pricing it correctly.
    ///
    /// kDirectScatter is NOT declared: the declaration is the weakest claim over
    /// the whole provider, so the right-hand-side fill path holding an
    /// intermediate (by design -- see the determinism argument at the top of
    /// this class) settles it for all of them.
    AssemblyCapability capabilities() const override { return AssemblyCapability::kValuesFastPath; }

    /// The KKT value array this provider's location tables are bound to.
    ///
    /// kkt_locations_ holds offsets into ONE matrix's value array -- the one
    /// analyze_sparsity walked -- so the tables are meaningful for that array
    /// and no other. Recorded there, cleared by every re-lay (which resets
    /// kkt_locations_ to -1 and so requires a fresh analysis anyway), and
    /// checked at the assemble entry.
    ///
    /// A CAPTURED VALUE. This returns the address recorded at analysis time and
    /// touches no matrix to produce it; re-reading valuePtr() from the analysed
    /// matrix would make the check vacuous against a resize and unsafe against
    /// destruction (see validate_bound_destination in model/nlp_assembly.h).
    const double *bound_kkt_destination() const override { return this->analyzed_kkt_values_; }

    /// @brief The process-unique id of the solver whose analysis this
    ///        program's location tables were last laid for; 0 when none.
    ///
    /// A LIFETIME-SAFE IDENTITY TOKEN. Compared, never
    /// dereferenced, and cleared by every re-lay beside
    /// @ref bound_kkt_destination's own capture. An ADDRESS cannot answer "did
    /// THAT solver lay this" once the solver is gone -- a later one may be
    /// allocated at the same place and its buffer on the same allocation --
    /// while an id that is never reused can.
    std::uint64_t analyzed_owner_id() const noexcept { return this->analyzed_owner_id_; }

    /// @brief Records the id of the solver that just laid this program's
    ///        location tables. Called by that solver, at the analysis.
    /// @param id The solver's process-unique, never-reused id.
    void set_analyzed_owner_id(std::uint64_t id) noexcept { this->analyzed_owner_id_ = id; }

    IdentityProbe probe_identity(ConstVecRef x) override;

    /// The published claim tables: the same arrays every scatter already
    /// addresses, in the contract's own spelling. Views, not copies -- they
    /// stop being valid at the next re-lay, which republishes them.
    const KktLocationTable &kkt_location_table() const { return this->kkt_table_; }
    const RhsLocationTable &objective_gradient_table() const { return this->pgx_table_; }
    const RhsLocationTable &constraint_adjoint_gradient_table() const { return this->agx_table_; }
    const RhsLocationTable &equality_residual_table() const { return this->econ_table_; }
    const RhsLocationTable &inequality_residual_table() const { return this->icon_table_; }

    // =======================================================================
    // The published claim stream -- the same laid slots the arrays above carry,
    // restated into the claim convention a claim-stream consumer reads.
    //
    // The raw arrays are laid partition-major, in the square space the solver
    // factorizes, with Hessian pairs in the walk order the piece claimed them in.
    // The claim-stream contract states its claims in the declaration's square
    // space -- no slack block, Hessian upper triangle -- and wants one contiguous
    // run per domain. The layout builds those once at the lay and publishes views.
    //
    // The views are valid under claim_stream_epoch(), which is not the structure
    // epoch. Nothing here owns storage; every accessor is a view into one arena.
    //
    // This is a surface beside the raw one, not over it: nothing here renumbers a
    // raw slot, moves the emission order, or is fed to claim_digest().
    // =======================================================================

    /// @brief The epoch these published claims are valid under.
    ///
    /// Moves when the published stream is REBUILT, and when it is DROPPED
    /// because the layout on hand can no longer be described in declaration
    /// space. It does NOT move on a re-lay that leaves the declared claim
    /// structure standing -- an elimination-only re-lay, which is exactly the
    /// case a consumer's held view is meant to survive.
    ///
    /// Never throws: an epoch read is how a consumer learns that what it holds
    /// has been superseded, and a reader that has just been told so has to be
    /// able to hear it. The accessors below are the ones that refuse.
    StructureEpoch claim_stream_epoch() const { return this->claim_stream_epoch_.current(); }

    /// @brief The DECLARATION dimensions the published stream was built
    ///        against, which are NOT always the ones this program reports now.
    /// @throws std::invalid_argument if no claim stream is published -- see
    ///         require_claim_stream().
    ///
    /// Valid under claim_stream_epoch(), exactly like the views below, and that
    /// is the whole of its use. A re-lay captures its new dimensions BEFORE it
    /// restates the claim stream, so a re-lay the restatement REFUSES leaves
    /// this program reporting the new declaration's widths while the retained
    /// stream -- still published, under an unmoved claim-stream epoch -- names
    /// coordinates in the OLD one. A consumer sizing an assembled destination
    /// from this program's own primal_vars_/equal_cons_/inequal_cons_ and
    /// scattering through the published claims would
    /// then be mixing two declarations; sized from these, it is not, and a
    /// disagreement between the two is the signal that the last re-lay failed.
    ///
    /// ADDITIVE: no accessor, view, layout or epoch above or below
    /// changes, and an elimination-only re-lay -- which retains the stream by
    /// design -- leaves these unmoved, because the declared widths it is stated
    /// in did not move either.
    ClaimStreamDimensions claim_stream_dimensions() const;

    /// @brief Claim slot to assembled KKT row, in claim order.
    /// @throws std::invalid_argument if no claim stream is published -- see
    ///         require_claim_stream().
    Eigen::Ref<const Eigen::VectorXi> kkt_claim_rows() const;

    /// @brief Claim slot to assembled KKT column, in claim order.
    /// @throws std::invalid_argument as kkt_claim_rows().
    Eigen::Ref<const Eigen::VectorXi> kkt_claim_cols() const;

    /// @brief Claim slot to row of the objective-gradient arena, in claim
    ///        order, in DECLARATION space.
    /// @throws std::invalid_argument as kkt_claim_rows().
    ///
    /// Retained rather than aliased onto rhs_coeff_rows_: at an unreduced lay
    /// the two agree element for element, but the point of the retention is the
    /// lay that does NOT -- an eliminated variable's gradient row is emitted as
    /// -1, and a declaration-space consumer needs the row the declaration named.
    Eigen::Ref<const Eigen::VectorXi> objective_gradient_claim_rows() const;

    /// @brief The claim slots the Lagrangian Hessian scatters through.
    /// @throws std::invalid_argument as kkt_claim_rows().
    ClaimBlock hessian_claims() const;

    /// @brief The claim slots the equality Jacobian scatters through.
    /// @throws std::invalid_argument as kkt_claim_rows().
    ClaimBlock equality_jacobian_claims() const;

    /// @brief The claim slots the inequality Jacobian scatters through.
    /// @throws std::invalid_argument as kkt_claim_rows().
    ClaimBlock inequality_jacobian_claims() const;

    /// @brief Where each partition's run sits inside the Hessian domain's own
    ///        claim block: entries [p] .. [p + 1], relative to that block's
    ///        start_, num_partitions + 1 long.
    /// @throws std::invalid_argument as kkt_claim_rows().
    ///
    /// This is the whole per-slot partition attribution, losslessly: each
    /// domain's run is partition-major by construction, so a table of run
    /// boundaries says everything a per-slot partition array would, in
    /// O(partitions) rather than O(slots). An empty partition gives equal
    /// adjacent entries.
    Eigen::Ref<const Eigen::VectorXi> hessian_claim_partition_offsets() const;

    /// @brief The same table for the equality Jacobian domain.
    /// @throws std::invalid_argument as kkt_claim_rows().
    Eigen::Ref<const Eigen::VectorXi> equality_jacobian_claim_partition_offsets() const;

    /// @brief The same table for the inequality Jacobian domain.
    /// @throws std::invalid_argument as kkt_claim_rows().
    Eigen::Ref<const Eigen::VectorXi> inequality_jacobian_claim_partition_offsets() const;

  protected:
    // WHAT THIS PROVIDER'S FIRST-ORDER CANDIDATE SURFACE DOES AND DOES NOT
    // GIVE YOU. Two facts, both easy to read past and either one silently
    // corrupting a residual score:
    //
    // 1. THE GRADIENT ROWS OF ELIMINATED COORDINATES ARE NOT PARTIAL
    //    DERIVATIVES. They read ZERO. Under the MakeParameter treatment a
    //    bound-fixed variable is removed from the solved system, and its
    //    gradient row is marked -1 at claim time -- the layout's own way of
    //    saying the row is not part of the reduced problem's residual -- so no
    //    destination for it survives and this surface reports zero at that
    //    declared coordinate. Zero is not the derivative there; it is the
    //    absence of one.
    //
    // 2. THE FIRST-ORDER SURFACE DIFFERS BETWEEN THE TREATMENTS at exactly
    //    those coordinates. MakeParameter eliminates the variable and yields
    //    the zero above. MakeConstraint and RelaxBounds keep it in the solved
    //    system, so its row carries a real value -- the objective's own partial
    //    plus, under MakeConstraint, the internal fixing row's adjoint
    //    contribution. Same declaration, same point, different rows: the
    //    difference is the treatment, not the mathematics.
    //
    // THE CONSUMER-SIDE RULE that makes both facts harmless: a correct scorer
    // EXCLUDES declared-fixed coordinates -- those whose materialized bound
    // record has lower == upper -- from stationarity scoring, per
    // evaluate_candidate_first_order in model/nlp_assembly.h. A scorer that
    // does so never reads either row and is insensitive to which treatment is
    // configured.

    void assemble_impl(const CandidatePoint &point, EvalRequest request, KktScatterView kkt,
                       RhsScatterView rhs) override;
    void assemble_unscaled(const CandidatePoint &point, EvalRequest request, KktScatterView kkt,
                           RhsScatterView rhs);
    void evaluate_candidate_values_impl(const CandidatePoint &point, CandidateValues out) override;
    void evaluate_candidate_first_order_impl(const CandidatePoint &point,
                                             CandidateFirstOrder out) override;

  public:
    // The eight evaluation shapes, factored.
    //
    // Each eval_ entry above is a pass plus its fills; assemble() runs one of
    // these shapes and then fills DIFFERENT destinations -- omitting the fills
    // for arenas its request does not name, and omitting the solver-coefficient
    // scatter, which the contract transfers to the consumer.
    //
    // Xf is the full-space primal buffer the pieces read, computed by the
    // caller: primal_view() for an eval_ entry (whose X is the solver's reduced
    // iterate) and declaration_view() for assemble (whose point is in
    // declaration space).

    void objective_pass(double ObjScale, ConstEigenRef<VectorXd> Xf, double &val);
    void objective_constraints_pass(double ObjScale, ConstEigenRef<VectorXd> Xf, double &val);
    void objective_gradient_constraints_pass(double ObjScale, ConstEigenRef<VectorXd> Xf,
                                             double &val);
    void first_order_rhs_pass(double ObjScale, ConstEigenRef<VectorXd> Xf,
                              ConstEigenRef<VectorXd> LE, ConstEigenRef<VectorXd> LI, double &val);
    void constraint_jacobian_pass(ConstEigenRef<VectorXd> Xf,
                                  Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);
    void first_order_kkt_pass(double ObjScale, ConstEigenRef<VectorXd> Xf,
                              ConstEigenRef<VectorXd> LE, ConstEigenRef<VectorXd> LI, double &val,
                              Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);
    void constraint_kkt_pass(ConstEigenRef<VectorXd> Xf, ConstEigenRef<VectorXd> LE,
                             ConstEigenRef<VectorXd> LI,
                             Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);
    void full_kkt_pass(double ObjScale, ConstEigenRef<VectorXd> Xf, ConstEigenRef<VectorXd> LE,
                       ConstEigenRef<VectorXd> LI, double &val,
                       Eigen::SparseMatrix<double, Eigen::RowMajor> &KKTmat);

    /// The full-space primal buffer for a point already in DECLARATION space.
    ///
    /// The counterpart of primal_view(), which starts from the solver's reduced
    /// iterate. Here the caller's vector already has one entry per declared
    /// variable, so on the identity path it IS the buffer and no copy happens.
    /// Once variables are eliminated the eliminated coordinates are pinned at
    /// their declared values rather than trusted from the caller -- the same
    /// values scatter_full_x would have written, so the two entry paths hand
    /// the pieces identical buffers.
    Eigen::Ref<const VectorXd> declaration_view(ConstEigenRef<VectorXd> x);

    /// Republishes the five location tables over the arrays as they now stand.
    void publish_location_tables();

    /// The bound records the current layout was materialized from: a copy taken
    /// by materialize_variable_bounds() at the point where those records have
    /// just been range-checked and intersected successfully.
    ///
    /// The snapshot, rather than reading staged_variable_bounds_ when the
    /// declaration is refreshed, keeps two promises. It keeps the structural key
    /// describing the bounds AS LAID: a record staged after the layout has no
    /// business moving the key of the structures on hand, and a later re-lay for
    /// some unrelated reason must not quietly fold it in. And it keeps the bound
    /// digest from ever throwing part-way through a re-lay: the records here have
    /// already passed materialization, so the digest cannot be the thing that
    /// fails after the structures have been re-laid but before the epoch has been
    /// bumped, which would leave the old epoch standing over new tables.
    std::vector<VariableBoundStage> laid_variable_bounds_;

    /// The partition count the structures were laid at -- the ADOPTED count,
    /// captured for the same reason: num_partitions_ is a public member and a
    /// consumer writing it directly changes nothing structural until the next
    /// lay.
    int laid_partition_count_ = 0;

    /// The VALUE of the value-array address analyze_sparsity last laid the
    /// location table against. An identity token and nothing else: it is
    /// compared, never dereferenced, and never re-derived. Cleared by every
    /// re-lay. See bound_kkt_destination().
    const double *analyzed_kkt_values_ = nullptr;

    /// The OWNER of that analysis: the process-unique id of the solver that
    /// laid the location tables. 0 when no solver has. See
    /// analyzed_owner_id().
    std::uint64_t analyzed_owner_id_ = 0;

    /// The matrix object analyze_sparsity last walked, kept for one purpose:
    /// the piece surface takes a matrix reference, so a KKT-bearing assemble
    /// has to hand the pieces one.
    ///
    /// Dereferenced ONLY on that path, and only after the entry has established
    /// that the caller's scatter view names analyzed_kkt_values_ -- which is to
    /// say only when the consumer is, at that moment, presenting the very array
    /// this was analysed against. The identity check above deliberately does not
    /// go through here, because the whole point of holding the address as a
    /// value is that reading it back out of this object would be both vacuous
    /// (a resize moves both sides together) and unsafe (a destroyed matrix
    /// cannot be read).
    Eigen::SparseMatrix<double, Eigen::RowMajor> *analyzed_kkt_matrix_ = nullptr;

  public:
    /// @brief Row scaling of the constraint blocks, applied by assemble() only (the interior-point
    /// engine's experimental `ipm.gradient_scaling`): the engine solves with rows s_j c_j(x), so
    /// assemble() reads the engine's multipliers lambda~ and evaluates the provider at s o lambda~
    /// (the Lagrangian's adjoint gradient and Hessian are then those of the scaled rows), and
    /// multiplies the residual blocks and the Jacobian's KKT entries by s afterwards. Empty
    /// vectors (the default) switch it off; the evaluate_candidate_* entries never apply it.
    /// @throws std::invalid_argument if a non-empty block's size is not the row count.
    void set_row_scaling(const VectorXd &eq_rows, const VectorXd &iq_rows);
    bool row_scaling_active() const noexcept { return row_scaling_active_; }
    /// @brief Relaxation of the inequality rows (the interior-point engine's experimental
    /// `ipm.relax_inequality_rows`, W&B 2006 (35) on the rows): the engine solves
    /// c_I,j(x) <= eps_j, so assemble() subtracts @p eps from the inequality residual block
    /// (before the row factor). Empty (the default) switches it off; the evaluate_candidate_*
    /// entries never apply it.
    /// @throws std::invalid_argument if @p eps is neither empty nor one entry per inequality
    ///         row, or holds a negative or non-finite entry.
    void set_inequality_relaxation(const VectorXd &eps);
    bool inequality_relaxed() const noexcept { return iq_relaxation_.size() != 0; }
    const VectorXd &inequality_relaxation() const noexcept { return iq_relaxation_; }
    /// The declared bound each inequality row was formed against
    /// (NlpProblemModel::inequality_row_bounds), for `ipm.relax_inequality_rows`'s
    /// max(1, |bound|): set by make_nlp_program from an Nlp's model and re-set by the Problem at
    /// each interior-point solve entry. Empty for a model or pieces that state c_I(x) <= 0 rows
    /// directly (their bound is 0).
    VectorXd source_iq_bounds_;

  private:
    bool row_scaling_active_ = false;
    VectorXd iq_relaxation_;
    VectorXd eq_row_scaling_, iq_row_scaling_;
    VectorXd scaled_eq_mults_scratch_, scaled_iq_mults_scratch_;

    KktLocationTable kkt_table_;
    RhsLocationTable pgx_table_;
    RhsLocationTable agx_table_;
    RhsLocationTable econ_table_;
    RhsLocationTable icon_table_;

    /// Scratch for the candidate surface, which is off the hot path and must
    /// hand back DECLARATION-space vectors: the gradient fills land in the
    /// solver's own (possibly narrower) space first and are expanded from here.
    VectorXd candidate_gradient_scratch_;
    /// Residual scratch for probe_identity, which needs storage that outlives
    /// the CandidateValues view it builds.
    VectorXd probe_equality_scratch_;
    VectorXd probe_inequality_scratch_;

  private:
    // The deferred half of the laid state, and the only paths that read it.
    //
    // PRIVATE, and that is the point rather than tidiness: between a lay and
    // the first read of each part, this state is HALF-DERIVED -- the scalar
    // conjuncts are written, the piece lists and the digests are not -- and a
    // half-derived declaration is not a declaration. The accessors above are
    // the only read path, and each one returns whole state or throws.

    /// @brief Freezes the thread modes of every piece in @p pieces.
    /// @tparam Pieces a range of ObjectiveFunction or ConstraintFunction.
    /// @param pieces the pieces to freeze.
    ///
    /// A member of this class because the piece entry it calls is private to
    /// the piece types and reachable only from here -- which is what keeps a
    /// laid piece's mode from being moved without a re-lay.
    template <class Pieces> static void freeze_thread_modes(Pieces &pieces) {
        for (auto &piece : pieces) {
            piece.mark_thread_mode_laid();
        }
    }

    /// @brief Thaws the thread modes of every piece in @p pieces.
    /// @tparam Pieces a range of ObjectiveFunction or ConstraintFunction.
    /// @param pieces the pieces to thaw.
    ///
    /// For the copies handed out as declaration data, and for nothing else.
    template <class Pieces> static void thaw_thread_modes(Pieces &pieces) {
        for (auto &piece : pieces) {
            piece.clear_thread_mode_laid();
        }
    }

    /// @brief How many rows @p pieces claim in excess of @p declared_rows,
    ///        because they share rows with one another.
    /// @param pieces        one constraint block's pieces.
    /// @param declared_rows the row space that block was laid over.
    /// @param which         the block's name, for the refusal message.
    /// @return the excess, zero when the pieces claim disjoint rows.
    /// @throws std::invalid_argument if the summed claim is past INT_MAX.
    ///
    /// DERIVED, NEVER CARRIED. A piece reports how many rows it claims, not
    /// which ones, so a provider whose pieces accumulate into shared rows
    /// hands out more claimed rows than the space it was laid over. The
    /// difference is not recoverable from the scalars alone -- but it IS
    /// recoverable right here, where the pieces and the laid row space are
    /// both in hand, which is why an emitted declaration states a count this
    /// layout computes rather than one it was told and kept.
    static int shared_row_overcount(const std::vector<ConstraintFunction> &pieces,
                                    int declared_rows, const char *which);

    /// @brief Freezes the thread mode of every piece THIS LAYOUT HOLDS: the
    ///        three master lists and the partition copies taken from them.
    ///
    /// Every piece a laid layout holds carries the same marker, master and
    /// partition copy alike.
    void freeze_laid_thread_modes();

    /// @brief Writes the laid DIMENSIONS into the stored declaration -- the
    ///        three declared sizes, the adopted partition count and the three
    ///        piece counts the size guard checks against -- and freezes the
    ///        laid thread modes with them.
    /// @throws std::invalid_argument if a master piece list holds more pieces
    ///         than an int can index.
    ///
    /// Eager, while the piece lists and the bound records are not: three of
    /// these scalars are read on EVERY evaluation, and the partition count has
    /// to be captured because num_partitions_ is a public member a consumer may
    /// write, which changes nothing structural until the next lay.
    ///
    /// Called by rebuild_structures(), AFTER invalidate_laid_state() and never
    /// before it.
    void capture_laid_dimensions();

    /// @brief Fills the stored declaration's bound records from the laid bound
    ///        snapshot, if a lay has left that owing.
    ///
    /// Idempotent, and a no-op once discharged. Taken from the LAID snapshot
    /// and never from the live staging state: a record staged since the last
    /// materialization describes a problem these structures were not laid for.
    void materialize_declaration_bounds() const;

    /// @brief Fills the stored declaration's three piece lists from the master
    ///        lists, if a lay has left that owing.
    ///
    /// Idempotent, and a no-op once discharged. The lists are COPIES rather
    /// than views over the master lists; what is deferred is WHEN the copy is
    /// taken, not that it is taken -- once per lay, on the first read that
    /// needs it.
    ///
    /// The mutated-master-list case is refused before this runs -- see
    /// require_master_lists_unmoved(), which both public readers call first.
    void materialize_declaration_pieces() const;

    /// @brief Refuses a read whose master piece lists are no longer the lists
    ///        the layout was laid over.
    /// @throws std::invalid_argument if any of the three master lists has a
    ///         different size from the count captured at the last lay, naming
    ///         the list, both counts and the remedy.
    ///
    /// MUTATING THE MASTER LISTS AFTER A LAY, WITHOUT RE-LAYING, IS A CONTRACT
    /// VIOLATION.
    ///
    /// CALLED ON EVERY READ of declaration() and model_structure_key(),
    /// independently of whether the deferred copy is still owing, so the answer
    /// does not depend on whether the caller has read since the lay. Three
    /// integer compares.
    ///
    /// Catches a SIZE change and nothing finer: a list mutated in place at
    /// constant length is not detectable here and remains the caller's
    /// obligation. An aggregate that has never been laid is not checked -- there
    /// is no layout for the lists to disagree with.
    void require_master_lists_unmoved() const;

    /// @brief Drops every deferred part of the laid state: the cached piece
    ///        copies and bound records, both digests, and the four flags that
    ///        say they are owing.
    ///
    /// RUNS FIRST, at the top of make_nlp() and at the top of
    /// rebuild_structures(), before any master list is touched and before any
    /// eager scalar is written; between it and the epoch bump the declaration's
    /// piece lists are EMPTY. Idempotent.
    void invalidate_laid_state();

    /// @brief The claim-structure conjunct of the structural key, digested on
    ///        first read after a lay and then held.
    /// @return The digest of the claim slots as the pieces handed them out.
    ///
    /// Taken over the two RAW index arrays in EMISSION order,
    /// UN-CANONICALIZED, and over nothing else. The restated, domain-contiguous
    /// claim stream this layout also publishes is NEVER hashed here: it is a
    /// second sequence over the same slots, and digesting it would key one
    /// layout twice.
    /// analyze_sparsity derives the canonical endpoint ordering it needs per
    /// element as it goes and leaves these arrays alone, which is what keeps
    /// the stream readable for as long as the layout stands -- and therefore
    /// what lets this be deferred at all.
    std::uint64_t claim_digest() const;

    /// @brief The bound-structure conjunct of the structural key, digested on
    ///        the same terms.
    /// @return The digest of the materialized bound structure AS LAID.
    ///
    /// Taken over the stored declaration, whose bound records are themselves a
    /// snapshot (laid_variable_bounds_), so the digest describes the bounds the
    /// structures were LAID WITH and never the staging state as it stands now.
    std::uint64_t bound_digest() const;

    // =======================================================================
    // THE CLAIM STREAM'S OWN STATE, and the one question it turns on: does the
    // published stream still describe the layout on hand?
    //
    // NOT A DIRTY FLAG SET AT MUTATION SITES. No such set is complete here:
    // make_nlp() may be re-run at new dimensions, adopt_declaration() with
    // fixing rows lays TWICE, and configure_variable_treatment() discards and
    // installs internal rows on paths that also eliminate. Any list of "the
    // places that invalidate" would be a list someone later adds a path beside.
    //
    // INSTEAD, A STAMP the built stream carries and rebuild_structures COMPARES
    // -- computed after the raw rebuild, when the counts it names are the counts
    // just laid. Equal means the stream still describes this layout and is
    // RETAINED, whatever route got here; unequal means it does not.
    // =======================================================================

    /// @brief What a published claim stream was last built against.
    ///
    /// Four numbers, and the first is the load-bearing one: two declarations can
    /// agree on every dimension and every claim COUNT and still lay different
    /// SPARSITY, and only a generation counter bumped where the master piece
    /// lists are replaced separates them. A dimension digest would not: it
    /// hashes dimensions alone, so an equal-count piece swap collides on it and
    /// the stream would go quietly stale.
    struct ClaimStamp {
        std::uint64_t declaration_generation_ = 0;
        int user_kkt_elems_ = 0;
        int pgx_elems_ = 0;
        int partitions_ = 0;

        friend bool operator==(const ClaimStamp &, const ClaimStamp &) = default;
    };

    /// Why nothing is published, for the one accessor that has to say so. Three
    /// states rather than two, because "never laid" and "the lay that would have
    /// published one was refused" are different facts about the same problem and
    /// only one of them is about elimination.
    enum class ClaimStreamAbsence { kNeverLaid, kRestatementRefused, kReducedAndRestructured };

    /// The stamp as the layout stands NOW -- read after the raw rebuild, where
    /// count_elems() and get_mat_space() have already set the counts it names.
    ClaimStamp current_claim_stamp() const;

    /// Whether any master piece is one this layout did not lay -- a piece a
    /// caller wrote into one of the three public lists since the last lay. Sizes
    /// cannot see that (require_master_lists_unmoved() catches a piece added or
    /// dropped, never one written over), and a stream built against the pieces
    /// that WERE laid does not describe one that was not. O(pieces).
    bool master_lists_hold_an_unlaid_piece() const;

    /// Retains, rebuilds, or drops the published stream, per the stamp compare.
    /// Called from rebuild_structures() and nowhere else.
    void maintain_claim_stream();

    /// Restates the laid slots into the SPARE arena and COMMITS it by swapping
    /// spare and live. Nothing is written to the live arena at any point, so a
    /// throw part-way leaves the previously published views valid under the
    /// epoch they were read at -- which is the whole of the exception-safety
    /// term. The swap is also the recycle: what was live becomes the next
    /// rebuild's spare, so a rebuild at an unchanged claim width allocates
    /// nothing.
    void restate_claim_stream();

    /// Releases the published stream and bumps its epoch. Reached where the
    /// layout on hand cannot be restated into declaration space at all: a
    /// REDUCED layout whose stamp has moved, where a rebuild would have to name
    /// coordinates the reduced system does not have. The accessors then refuse,
    /// which is the honest answer -- and the epoch bump is what stops a consumer
    /// polling only the epoch from holding a view of a layout that is gone.
    void drop_claim_stream();

    /// @throws std::invalid_argument naming which case applies, when no claim
    ///         stream is published: never laid, the first lay's restatement
    ///         refused, or dropped by the paragraph above. Three reasons, and
    ///         the middle one exists because a message about elimination is a
    ///         confident lie on a layout that eliminates nothing.
    void require_claim_stream() const;

    /// Bumped wherever the master piece lists are REPLACED, which is four sites
    /// and not two: make_nlp(), adopt_declaration(), and the
    /// splice_fixed_variable_rows / discard_fixed_variable_rows pair that a
    /// fixed-variable treatment installs and drops its internal rows through.
    /// rebuild_structures() bumps it as well whenever it finds a master piece
    /// this layout did not lay -- the public-member route, which none of the
    /// four covers. Any future path that replaces or reorders the master pieces
    /// must bump it, or a stream built against the old pieces is retained over
    /// the new ones.
    std::uint64_t declaration_generation_ = 0;

    /// The published stream and the stamp it was built against.
    /// `claim_stream_valid_` records the DECISION and the arena records the
    /// STORAGE; the accessor guard reads both, because a state where they
    /// disagree is not one to serve views out of.
    ///
    /// TWO BUFFERS, LIVE AND SPARE. A rebuild writes the spare and swaps, so the
    /// buffer that was live becomes the next rebuild's spare instead of being
    /// freed -- which makes a re-lay at the same claim structure allocate
    /// NOTHING, and makes a refusal part-way through leave the live one
    /// untouched. At 22528 claims the arena is 196 KB, past glibc's mmap
    /// threshold, so the allocation this avoids is an mmap/munmap pair and the
    /// page faults behind it, not a free-list pop.
    detail::ClaimArena claim_arena_;
    detail::ClaimArena claim_arena_spare_;
    ClaimStamp claim_built_against_{};
    bool claim_stream_valid_ = false;
    ClaimStreamAbsence claim_absence_ = ClaimStreamAbsence::kNeverLaid;
    StructureEpochCounter claim_stream_epoch_;

    /// The intra-partition raw-slot cursor marks get_mat_space() records as it
    /// lays: 3 * num_partitions_ + 1 entries, delimiting each partition's
    /// objective / equality / inequality segments. Written at every lay because
    /// writing them costs a handful of integer stores and deciding at the lay
    /// whether a restatement will want them does not.
    VectorXi claim_segment_marks_;

    /// The per-domain split of num_user_kkt_elems_, from the same count_elems()
    /// pass that produces it: num_kkt_elements is additive in its two flags at
    /// every implementer, so the split costs no new traversal. It is the
    /// restatement's SIZING input and also what its own classification is
    /// checked against, so a piece that breaks that additivity is caught rather
    /// than trusted.
    detail::ClaimDomainCounts claim_domain_counts_{};

    /// The declaration as of the last lay -- see declaration().
    mutable AssemblyDeclaration declaration_;

    /// What the last lay left owing. Each is set by invalidate_laid_state() and
    /// cleared by the one read that discharges it; all four start FALSE, so an
    /// aggregate that has NEVER BEEN LAID reports the default-constructed
    /// declaration and the zero key rather than digesting a layout that does
    /// not exist. That is the prior behaviour and is deliberate: there is no
    /// layout to describe, and refusing would give a caller no more than the
    /// empty answer already tells it.
    mutable bool declaration_bounds_pending_ = false;
    mutable bool declaration_pieces_pending_ = false;
    mutable bool claim_digest_pending_ = false;
    mutable bool bound_digest_pending_ = false;

    mutable std::uint64_t claim_digest_ = 0;
    mutable std::uint64_t bound_digest_ = 0;

    /// The sizes of the three master piece lists as of the last lay, which is
    /// what every read is checked against. See require_master_lists_unmoved().
    int laid_objective_pieces_ = 0;
    int laid_equality_pieces_ = 0;
    int laid_inequality_pieces_ = 0;

    /// Whether a layout exists at all. False until the first lay, and what
    /// keeps the size guard off an aggregate whose pieces have been pushed but
    /// which has never been laid: there is no layout for the lists to disagree
    /// with, and declaration() correctly reports the empty declaration there.
    bool ever_laid_ = false;
};

} // namespace hven::detail
