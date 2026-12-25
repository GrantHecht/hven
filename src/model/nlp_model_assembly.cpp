// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The NlpModel bridge: its claim pass, its evaluation hooks, and the boundary
// checks a bridge owes on a model implementation it did not write.

#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/model/nlp_model_assembly.h>
#include <hven/model/claim_space.h>
#include <hven/model/structure_identity.h>

#include "bound_digest.h"

using namespace hven::detail;

namespace hven {

namespace {

/// Narrows one of the model's dimensions to the int the declaration carries.
int to_declared_count(Index value, const char *what) {
    if (value < 0 || value > static_cast<Index>(std::numeric_limits<int>::max())) {
        throw std::invalid_argument(
            fmt::format("NlpModelAssembly: the model reports {0} = {1}, which is not a count this "
                        "declaration can carry (0 to {2})",
                        what, value, std::numeric_limits<int>::max()));
    }
    return static_cast<int>(value);
}

/// Claims one KKT slot per stored element of @p matrix, at the space's current
/// row offset.
void claim_matrix(const SpMatRM &matrix, KktClaimSpace &space) {
    for (int outer = 0; outer < static_cast<int>(matrix.outerSize()); ++outer) {
        for (SpMatRM::InnerIterator it(matrix, outer); it; ++it) {
            space.rows[space.next_free] = space.constraint_row_offset + static_cast<int>(it.row());
            space.cols[space.next_free] = static_cast<int>(it.col());
            space.next_free++;
        }
    }
}

/// Rejects a Hessian return that is not the upper triangle the model's own
/// contract promises.
///
/// One comparison per stored element, at claim time only. The claims record the
/// triangle verbatim and the storage state is resolved once from it, so an entry
/// below the diagonal would put a claim in a triangle the assembled matrix does
/// not hold -- checked here rather than trusted.
void require_upper_triangle(const SpMatRM &hessian) {
    for (int outer = 0; outer < static_cast<int>(hessian.outerSize()); ++outer) {
        for (SpMatRM::InnerIterator it(hessian, outer); it; ++it) {
            if (it.row() > it.col()) {
                throw std::invalid_argument(fmt::format(
                    "NlpModelAssembly: eval_hess stored an entry at (row {0}, column {1}), below "
                    "the diagonal. nlp_model.h states the Hessian return as the upper triangle "
                    "only",
                    it.row(), it.col()));
            }
        }
    }
}

/// Claims one slot per row of an arena, in row order.
void claim_arena_rows(RhsClaimSpace &space, int rows) {
    for (int row = 0; row < rows; ++row) {
        space.rows[space.next_free] = row;
        space.next_free++;
    }
}

/// Rejects an arena view that does not describe the claims this provider laid.
///
/// The implementation half of the two-boundary split: an entry validates
/// contract-visible facts, and an implementation validates laid-width facts. Two
/// comparisons, the storage and the published table, both against the claim
/// count this bridge laid into that arena -- the fill walks the table and writes
/// target[row] per claim, so a view of any other length is addressed off its
/// end.
///
/// An arena with no claims is skipped: a model with no rows of one kind is
/// handed a legally default view for that block.
void require_arena(const RhsArenaView &view, int claims, const char *arena) {
    if (claims == 0) {
        return;
    }
    if (view.size != claims) {
        throw std::invalid_argument(
            fmt::format("assemble: the {0} arena's view is {1} rows, but this provider laid its "
                        "{0} over {2} rows",
                        arena, view.size, claims));
    }
    if (view.locations->size() != claims) {
        throw std::invalid_argument(
            fmt::format("assemble: the {0} arena's location table has {1} claim slots, but this "
                        "provider laid {2} claims into that arena",
                        arena, view.locations->size(), claims));
    }
}

/// Rejects a KKT view whose table does not cover this provider's claim stream.
void require_kkt_table(const KktScatterView &kkt, int claims) {
    if (kkt.locations->size() != claims) {
        throw std::invalid_argument(
            fmt::format("assemble: the KKT location table has {0} claim slots, but this provider "
                        "laid {1} claims",
                        kkt.locations->size(), claims));
    }
}

/// Rejects a sparse return whose nonzero count contradicts the claim pass.
///
/// A model owes an invariant sparsity pattern (nlp_model.h). This comparison
/// catches a pattern that collapsed or grew between the claim pass and this
/// call. It cannot see a same-count change -- a permutation of the same
/// entries, or one entry moved to a coordinate the claim pass never saw --
/// because a count says nothing about coordinates. scatter_matrix below checks
/// those, entry by entry, against the coordinates the claim pass recorded.
void require_claimed_nonzeros(const SpMatRM &matrix, int claims, const char *what) {
    if (static_cast<int>(matrix.nonZeros()) != claims) {
        throw std::invalid_argument(fmt::format(
            "NlpModelAssembly: the model returned {0} with {1} stored elements, but the claim "
            "pass laid {2} slots for it. This model's sparsity pattern is not invariant, which "
            "nlp_model.h requires of every implementer",
            what, matrix.nonZeros(), claims));
    }
}

/// Rejects a sparse return whose dimensions are not the ones the model declares.
///
/// The claim pass records each stored element at the coordinates its matrix
/// names, so a matrix wider or taller than the model says addresses rows or
/// columns the assembled space does not have -- claims laid out of bounds, and
/// then a scatter and an adjoint contraction indexing on them. Eigen's own
/// asserts are compiled out under NDEBUG, so this is the only thing standing
/// between a dimension-lying model and silent corruption.
///
/// Checked where the matrix is first read, at both boundaries that read one: the
/// claim pass, whose layout depends on it, and each per-call re-read, since the
/// model is free to return a different object every time.
void require_matrix_dimensions(const SpMatRM &matrix, int rows, int cols, const char *callback) {
    if (matrix.rows() != rows || matrix.cols() != cols) {
        throw std::invalid_argument(fmt::format(
            "NlpModelAssembly: {0} returned a {1} x {2} matrix, but this model declares that "
            "block as {3} x {4}. Claims name the coordinates the returned matrix carries, so a "
            "dimension the model does not declare lays claims outside the assembled space",
            callback, matrix.rows(), matrix.cols(), rows, cols));
    }
}

/// Rejects a value block the model sized differently from what it declares.
void require_block_size(Eigen::Index actual, int declared, const char *what) {
    if (actual != declared) {
        throw std::invalid_argument(
            fmt::format("NlpModelAssembly: the model returned {0} with {1} rows, but it declares "
                        "{2} of them",
                        what, actual, declared));
    }
}

/// Sums a matrix's stored values into the KKT destination through the claim
/// block laid for it, checking each entry against the coordinates its slot was
/// claimed at.
///
/// The pairing is positional: the nth stored element this return iterates goes
/// to the nth slot of the block, which is correct exactly while the return
/// presents the same coordinates in the same order the claim pass recorded.
/// Nothing else in this bridge establishes that -- a nonzero count cannot see a
/// reordering, nor one entry moved without a change in count, and either sums a
/// value into a location laid for a different coordinate.
///
/// The comparison is against the claim-time coordinates themselves, held per
/// slot in the claim stream this bridge already publishes, so it costs two
/// integer loads per entry and no new storage. It reports the first offending
/// entry and stops.
void scatter_matrix(const SpMatRM &matrix, const ClaimBlock &block, int row_offset,
                    const Eigen::VectorXi &claim_rows, const Eigen::VectorXi &claim_cols,
                    const char *callback, const KktScatterView &kkt) {
    int slot = block.start;
    for (int outer = 0; outer < static_cast<int>(matrix.outerSize()); ++outer) {
        for (SpMatRM::InnerIterator it(matrix, outer); it; ++it, ++slot) {
            const int claimed_row = claim_rows[slot] - row_offset;
            const int claimed_col = claim_cols[slot];
            if (static_cast<int>(it.row()) != claimed_row ||
                static_cast<int>(it.col()) != claimed_col) {
                throw std::invalid_argument(fmt::format(
                    "NlpModelAssembly: {0} presented ({1}, {2}) at claim slot {3}, which was "
                    "laid at ({4}, {5}). Stored elements are paired with claim slots in the order "
                    "the return presents them, so this value would be summed into a location laid "
                    "for another coordinate. Every evaluation must present the same stored "
                    "coordinates, in the same order, as the claim pass recorded",
                    callback, it.row(), it.col(), slot, claimed_row, claimed_col));
            }
            kkt.values[kkt.locations->location(slot)] += it.value();
        }
    }
}

/// Sums a vector into an arena through its published table. Claim slot k carries
/// row k, so the value for a slot is the vector's own entry at that index.
void scatter_arena(const RhsArenaView &view, const Vec &values) {
    for (int slot = 0; slot < view.locations->size(); ++slot) {
        const int row = view.locations->location(slot);
        if (row >= 0) {
            view.values[row] += values[slot];
        }
    }
}

/// Adds a Jacobian's adjoint contribution, J^T lambda, into @p out.
void accumulate_adjoint(const SpMatRM &jacobian, const Vec &multipliers, Vec &out) {
    for (int outer = 0; outer < static_cast<int>(jacobian.outerSize()); ++outer) {
        for (SpMatRM::InnerIterator it(jacobian, outer); it; ++it) {
            out[it.col()] += it.value() * multipliers[it.row()];
        }
    }
}

} // namespace

NlpModelAssembly::NlpModelAssembly(std::shared_ptr<const NlpModel> model, double infinite_bound,
                                   KnownPatterns known_patterns)
    : model_(std::move(model)), infinite_bound_(infinite_bound),
      known_patterns_(std::move(known_patterns)) {
    if (model_ == nullptr) {
        throw std::invalid_argument("NlpModelAssembly: the model is null");
    }
    if (!(infinite_bound_ > 0.0)) {
        throw std::invalid_argument(
            fmt::format("NlpModelAssembly: infinite_bound must be > 0 (kInfinity is legal), got {}",
                        infinite_bound_));
    }

    primal_vars_ = to_declared_count(model_->n(), "n()");
    equality_rows_ = to_declared_count(model_->me(), "me()");
    inequality_rows_ = to_declared_count(model_->mi(), "mi()");
    if (primal_vars_ < 1) {
        throw std::invalid_argument(fmt::format(
            "NlpModelAssembly: the model reports n() = {0}; an aggregate with no primal variables "
            "is not a problem",
            primal_vars_));
    }

    this->relay(1);
}

NlpModelAssembly::LaidStructures NlpModelAssembly::lay(int partition_count) const {
    LaidStructures laid;

    laid.declaration_.primal_vars = primal_vars_;
    laid.declaration_.equality_rows = equality_rows_;
    laid.declaration_.inequality_rows = inequality_rows_;
    laid.declaration_.partition_count = partition_count;

    // The model's bounds, one record per variable, read through the
    // absent-bound rule (absent_bound.h, CommonOptions::infinite_bound): a bound
    // at or beyond the threshold is laid as the infinity of its sign, so the seam
    // and every SQP test over this declaration see it absent. A pair the rule
    // reads as inverted or as fixed at an infinity describes no interval and is
    // refused by name; a NaN is left for validate() below, which names it.
    const Vec &lower = model_->lower();
    const Vec &upper = model_->upper();
    require_block_size(lower.size(), primal_vars_, "lower()");
    require_block_size(upper.size(), primal_vars_, "upper()");
    laid.declaration_.variable_bounds.reserve(static_cast<std::size_t>(primal_vars_));
    for (int index = 0; index < primal_vars_; ++index) {
        const double lo = detail::normalize_bound(lower[index], infinite_bound_);
        const double up = detail::normalize_bound(upper[index], infinite_bound_);
        const int absent = (detail::reads_as_absent(lower[index], infinite_bound_) ? 1 : 0) +
                           (detail::reads_as_absent(upper[index], infinite_bound_) ? 1 : 0);
        laid.absent_bounds_ += absent;
        // Only where the rule changed a value: a pair that was already empty as
        // declared is validate()'s to refuse, in its own words.
        if (absent > 0 && (lo > up || (lo == up && !std::isfinite(lo)))) {
            throw std::invalid_argument(fmt::format(
                "NlpModelAssembly: variable {0} has no interval (lower={1}, upper={2}){3}", index,
                lower[index], upper[index],
                detail::absent_bound_clause(lower[index], upper[index], infinite_bound_)));
        }
        laid.declaration_.variable_bounds.push_back(VariableBound{index, lo, up});
    }

    // Validated at the contract's own boundary before anything is laid over it,
    // exactly as every provider does. The bridge declares no pieces, so the
    // piece-sum conjunct is vacuous here and every other check applies.
    laid.declaration_.validate();

    // The patterns: as the model declares them, or, from a model that declares none, walked
    // once at its own start point. Which point is immaterial by the model's invariance
    // precondition; the start point is the one point every model is required to be able to
    // produce. A block with no rows is not evaluated, and its destination carries the empty
    // shape explicitly.
    const Vec x = model_->start_point();
    require_block_size(x.size(), primal_vars_, "start_point()");
    // A quasi-Newton-only model has no Hessian claim, and its eval_hess is not called
    // (nlp_model.h).
    SpMatRM hessian(primal_vars_, primal_vars_);
    SpMatRM equality_jacobian(0, primal_vars_);
    SpMatRM inequality_jacobian(0, primal_vars_);
    const bool declared =
        model_->declared_patterns(equality_jacobian, inequality_jacobian, hessian);
    if (!model_->has_hessian()) {
        hessian = SpMatRM(primal_vars_, primal_vars_);
    }
    if (!declared) {
        const Vec zero_equality = Vec::Zero(equality_rows_);
        const Vec zero_inequality = Vec::Zero(inequality_rows_);
        try {
            if (model_->has_hessian()) {
                model_->eval_hess_in_place(x, 1.0, zero_equality, zero_inequality, hessian);
            }
            if (equality_rows_ > 0) {
                model_->eval_jac_e_in_place(x, equality_jacobian);
            }
            if (inequality_rows_ > 0) {
                model_->eval_jac_i_in_place(x, inequality_jacobian);
            }
        } catch (const EvaluationError &) {
            // Only the patterns are wanted: a consumer that has them needs no evaluation.
            if (!known_patterns_) {
                throw;
            }
            known_patterns_(hessian, equality_jacobian, inequality_jacobian);
        }
    }

    // Dimensions before anything is read out of these three. Every claim below
    // takes its coordinates from the matrix it walks, so a block the model sized
    // differently from what it declares would lay claims outside the assembled
    // space -- and every later scatter and contraction would index on them.
    require_matrix_dimensions(hessian, primal_vars_, primal_vars_, "eval_hess");
    require_matrix_dimensions(equality_jacobian, equality_rows_, primal_vars_, "eval_jac_e");
    require_matrix_dimensions(inequality_jacobian, inequality_rows_, primal_vars_, "eval_jac_i");

    const int hessian_claims = static_cast<int>(hessian.nonZeros());
    const int equality_claims = static_cast<int>(equality_jacobian.nonZeros());
    const int inequality_claims = static_cast<int>(inequality_jacobian.nonZeros());
    const int total_claims = hessian_claims + equality_claims + inequality_claims;

    laid.kkt_dimension_ = primal_vars_ + equality_rows_ + inequality_rows_;
    laid.kkt_claim_rows_.setZero(total_claims);
    laid.kkt_claim_cols_.setZero(total_claims);

    // The claim seam in the contract's own spelling: one cursor, one row base
    // per kind, the domains being claimed, and the storage state the assembled
    // matrix is in. The model returns its Hessian as an upper triangle, so that
    // is the state resolved here and never branched on again.
    KktClaimSpace space{laid.kkt_claim_rows_, laid.kkt_claim_cols_,      0, 0,
                        ClaimDomainSet(),     KktStorage::kUpperTriangle};

    space.domains = ClaimDomain::kHessian;
    space.constraint_row_offset = 0;
    laid.hessian_ = ClaimBlock{space.next_free, hessian_claims};
    require_upper_triangle(hessian);
    claim_matrix(hessian, space);

    space.domains = ClaimDomain::kEqualityJacobian;
    space.constraint_row_offset = primal_vars_;
    laid.equality_jacobian_ = ClaimBlock{space.next_free, equality_claims};
    claim_matrix(equality_jacobian, space);

    space.domains = ClaimDomain::kInequalityJacobian;
    space.constraint_row_offset = primal_vars_ + equality_rows_;
    laid.inequality_jacobian_ = ClaimBlock{space.next_free, inequality_claims};
    claim_matrix(inequality_jacobian, space);

    // The four right-hand-side arenas. One serial piece claims each arena whole,
    // in row order, so a claim slot and its row are the same number -- there is
    // no elimination here and no partition order to interleave.
    laid.objective_gradient_rows_.setZero(primal_vars_);
    laid.adjoint_gradient_rows_.setZero(primal_vars_);
    laid.equality_residual_rows_.setZero(equality_rows_);
    laid.inequality_residual_rows_.setZero(inequality_rows_);

    RhsClaimSpace objective_gradient{laid.objective_gradient_rows_, 0,
                                     RhsArena::kObjectiveGradient};
    claim_arena_rows(objective_gradient, primal_vars_);
    RhsClaimSpace adjoint_gradient{laid.adjoint_gradient_rows_, 0,
                                   RhsArena::kConstraintAdjointGradient};
    claim_arena_rows(adjoint_gradient, primal_vars_);
    RhsClaimSpace equality_residuals{laid.equality_residual_rows_, 0, RhsArena::kEqualityResiduals};
    claim_arena_rows(equality_residuals, equality_rows_);
    RhsClaimSpace inequality_residuals{laid.inequality_residual_rows_, 0,
                                       RhsArena::kInequalityResiduals};
    claim_arena_rows(inequality_residuals, inequality_rows_);

    // Each conjunct through its one public builder. materialize_variable_bounds
    // runs inside the bound digest, so a bound history that does not describe a
    // problem fails here, before anything is committed.
    laid.key_.claim_digest =
        claim_stream_digest(laid.declaration_, laid.kkt_claim_rows_, laid.kkt_claim_cols_);
    laid.key_.partition_count = partition_count;
    laid.key_.bound_digest = library_bound_digest(laid.declaration_);

    return laid;
}

void NlpModelAssembly::relay(int partition_count) {
    // Built whole, then committed. A lay that throws -- a model that refuses to
    // evaluate, a bound history that intersects to nothing -- leaves the
    // structures on hand exactly as they were, so nothing was re-laid and there
    // is no structural event to report.
    LaidStructures built = this->lay(partition_count);
    laid_ = std::move(built);
    this->bump_structure_epoch();
}

int NlpModelAssembly::negotiate_partition_count(int requested) {
    if (requested < 1) {
        throw std::invalid_argument(fmt::format(
            "NlpModelAssembly: a partition count must be at least 1 (got {0})", requested));
    }
    // One serial piece is one partition's worth of work. The cap is reported
    // through the return value; the re-lay is unconditional because the contract
    // makes a renegotiation a structural event whether or not it moves a claim.
    const int adopted = 1;
    this->relay(adopted);
    return adopted;
}

void NlpModelAssembly::set_evaluation_threads(int n) {
    if (n < 1) {
        throw std::invalid_argument(fmt::format(
            "NlpModelAssembly: an evaluation thread count must be at least 1 (got {0})", n));
    }
}

const Vec &NlpModelAssembly::stage_point(const CandidatePoint &point, bool with_multipliers) {
    x_scratch_ = point.x;
    if (with_multipliers) {
        equality_multiplier_scratch_ = point.equality_multipliers;
        inequality_multiplier_scratch_ = point.inequality_multipliers;
    }
    return x_scratch_;
}

void NlpModelAssembly::evaluate_values(const Vec &x, double &objective) {
    model_->eval_values(x, objective, equality_residual_scratch_, inequality_residual_scratch_);
    require_block_size(equality_residual_scratch_.size(), equality_rows_, "eval_values' cE block");
    require_block_size(inequality_residual_scratch_.size(), inequality_rows_,
                       "eval_values' cI block");
}

void NlpModelAssembly::evaluate_constraint_values(const Vec &x) {
    // The same skip eval_values applies: a block the model declares no rows for
    // is not evaluated.
    if (equality_rows_ > 0) {
        model_->eval_ce_in_place(x, equality_residual_scratch_);
    } else {
        equality_residual_scratch_ = Vec(0);
    }
    if (inequality_rows_ > 0) {
        model_->eval_ci_in_place(x, inequality_residual_scratch_);
    } else {
        inequality_residual_scratch_ = Vec(0);
    }
    require_block_size(equality_residual_scratch_.size(), equality_rows_, "eval_ce");
    require_block_size(inequality_residual_scratch_.size(), inequality_rows_, "eval_ci");
}

void NlpModelAssembly::evaluate_jacobians(const Vec &x) {
    // Gated on the declared row counts, never on the claim counts. A constraint
    // block that has rows but whose Jacobian is all structural zeros -- a
    // constant constraint -- claims nothing, and gating on claims would silently
    // skip a callback the request named. The block is evaluated because it has
    // rows; the fill then writes nothing because it claimed nothing.
    //
    // Dimensions first, then the claim count: a matrix of the wrong shape is not
    // this model's block at all, and saying so names a plainer fault than a
    // nonzero count that happens to disagree.
    if (equality_rows_ > 0) {
        model_->eval_jac_e_in_place(x, equality_jacobian_scratch_);
        require_matrix_dimensions(equality_jacobian_scratch_, equality_rows_, primal_vars_,
                                  "eval_jac_e");
        require_claimed_nonzeros(equality_jacobian_scratch_, laid_.equality_jacobian_.count,
                                 "eval_jac_e");
    }
    if (inequality_rows_ > 0) {
        model_->eval_jac_i_in_place(x, inequality_jacobian_scratch_);
        require_matrix_dimensions(inequality_jacobian_scratch_, inequality_rows_, primal_vars_,
                                  "eval_jac_i");
        require_claimed_nonzeros(inequality_jacobian_scratch_, laid_.inequality_jacobian_.count,
                                 "eval_jac_i");
    }
}

void NlpModelAssembly::compose_adjoint_gradient() {
    adjoint_scratch_.setZero(primal_vars_);
    if (equality_rows_ > 0) {
        accumulate_adjoint(equality_jacobian_scratch_, equality_multiplier_scratch_,
                           adjoint_scratch_);
    }
    if (inequality_rows_ > 0) {
        accumulate_adjoint(inequality_jacobian_scratch_, inequality_multiplier_scratch_,
                           adjoint_scratch_);
    }
}

void NlpModelAssembly::assemble_impl(const CandidatePoint &point, EvalRequest request,
                                     KktScatterView kkt, RhsScatterView rhs) {
    const bool want_objective = has_request(request, EvalRequest::kObjectiveValue);
    const bool want_gradient = has_request(request, EvalRequest::kObjectiveGradient);
    const bool want_constraints = has_request(request, EvalRequest::kConstraintValues);
    const bool want_adjoint_gradient =
        has_request(request, EvalRequest::kConstraintAdjointGradient);
    const bool want_jacobian = has_request(request, EvalRequest::kConstraintJacobian);
    const bool want_objective_hessian = has_request(request, EvalRequest::kObjectiveHessian);
    constexpr EvalRequest kHessianBearing =
        EvalRequest::kObjectiveHessian | EvalRequest::kConstraintAdjointHessian;
    const bool want_hessian = (request & kHessianBearing) != EvalRequest::kNone;

    // The laid-width half of the destination checks, plus the table each named
    // arena is addressed through. The entry established presence and, where the
    // contract knows a length, that length; what it cannot see is whether a
    // table describes this provider's claims.
    if (want_gradient) {
        require_arena(rhs.objective_gradient, primal_vars_, "objective gradient");
    }
    if (want_adjoint_gradient) {
        require_arena(rhs.constraint_adjoint_gradient, primal_vars_, "constraint adjoint gradient");
    }
    if (want_constraints) {
        require_arena(rhs.equality_residuals, equality_rows_, "equality residual");
        require_arena(rhs.inequality_residuals, inequality_rows_, "inequality residual");
    }
    if (want_jacobian || want_hessian) {
        require_kkt_table(kkt, static_cast<int>(laid_.kkt_claim_rows_.size()));
    }

    const Vec &x = this->stage_point(point, want_adjoint_gradient || want_hessian);
    const double scale = point.objective_scale;

    // The model evaluators this request needs, and no others. The values half
    // splits three ways: both value kinds together go through eval_values, which
    // is the model's own one-call path for exactly that pair; either alone goes
    // through its own evaluator, because eval_values would compute the block the
    // request did not name.
    double objective = 0.0;
    if (want_objective && want_constraints) {
        this->evaluate_values(x, objective);
    } else if (want_objective) {
        objective = model_->eval_f(x);
    } else if (want_constraints) {
        this->evaluate_constraint_values(x);
    }
    if (want_gradient) {
        model_->eval_grad_in_place(x, gradient_scratch_);
        require_block_size(gradient_scratch_.size(), primal_vars_, "eval_grad");
    }
    if (want_jacobian || want_adjoint_gradient) {
        this->evaluate_jacobians(x);
    }
    if (want_hessian) {
        // One call serves both Hessian flags: the model's surface is the exact
        // Lagrangian Hessian, objective and constraint blocks composed. A shape
        // naming only the adjoint half asks for it at obj_scale 0, which
        // nlp_model.h defines as the objective block dropped to a structural
        // zero.
        model_->eval_hess_in_place(x, want_objective_hessian ? scale : 0.0,
                                   equality_multiplier_scratch_, inequality_multiplier_scratch_,
                                   hessian_scratch_);
        require_matrix_dimensions(hessian_scratch_, primal_vars_, primal_vars_, "eval_hess");
        require_claimed_nonzeros(hessian_scratch_, laid_.hessian_.count, "eval_hess");
    }

    // Accumulated into, never assigned: the consumer owns its storage and its
    // initial state.
    if (want_objective) {
        *rhs.objective += scale * objective;
    }
    if (want_gradient) {
        gradient_scratch_ *= scale;
        scatter_arena(rhs.objective_gradient, gradient_scratch_);
    }
    if (want_constraints) {
        if (equality_rows_ > 0) {
            scatter_arena(rhs.equality_residuals, equality_residual_scratch_);
        }
        if (inequality_rows_ > 0) {
            scatter_arena(rhs.inequality_residuals, inequality_residual_scratch_);
        }
    }
    if (want_adjoint_gradient) {
        this->compose_adjoint_gradient();
        scatter_arena(rhs.constraint_adjoint_gradient, adjoint_scratch_);
    }
    if (want_jacobian) {
        // Row-gated for the same reason the evaluation is: a block with rows and
        // no claims scatters nothing, and a scatter over its empty pattern is
        // the loop that writes nothing.
        if (equality_rows_ > 0) {
            scatter_matrix(equality_jacobian_scratch_, laid_.equality_jacobian_, primal_vars_,
                           laid_.kkt_claim_rows_, laid_.kkt_claim_cols_, "eval_jac_e", kkt);
        }
        if (inequality_rows_ > 0) {
            scatter_matrix(inequality_jacobian_scratch_, laid_.inequality_jacobian_,
                           primal_vars_ + equality_rows_, laid_.kkt_claim_rows_,
                           laid_.kkt_claim_cols_, "eval_jac_i", kkt);
        }
    }
    if (want_hessian) {
        scatter_matrix(hessian_scratch_, laid_.hessian_, 0, laid_.kkt_claim_rows_,
                       laid_.kkt_claim_cols_, "eval_hess", kkt);
    }
}

void NlpModelAssembly::evaluate_candidate_values_impl(const CandidatePoint &point,
                                                      CandidateValues out) {
    double objective = 0.0;
    this->evaluate_values(this->stage_point(point, false), objective);

    // Assigned, per the candidate surface's own discipline: a scorer holds a
    // scratch buffer and wants the values at a point, not a running sum.
    out.objective = point.objective_scale * objective;
    out.equality_residuals = equality_residual_scratch_;
    out.inequality_residuals = inequality_residual_scratch_;
}

void NlpModelAssembly::evaluate_candidate_first_order_impl(const CandidatePoint &point,
                                                           CandidateFirstOrder out) {
    const Vec &x = this->stage_point(point, true);

    double objective = 0.0;
    this->evaluate_values(x, objective);
    out.values.objective = point.objective_scale * objective;
    out.values.equality_residuals = equality_residual_scratch_;
    out.values.inequality_residuals = inequality_residual_scratch_;

    model_->eval_grad_in_place(x, gradient_scratch_);
    require_block_size(gradient_scratch_.size(), primal_vars_, "eval_grad");
    out.objective_gradient = point.objective_scale * gradient_scratch_;

    this->evaluate_jacobians(x);
    this->compose_adjoint_gradient();
    out.constraint_adjoint_gradient = adjoint_scratch_;
}

IdentityProbe NlpModelAssembly::probe_identity(ConstVecRef x) {
    probe_equality_scratch_.setZero(equality_rows_);
    probe_inequality_scratch_.setZero(inequality_rows_);

    double objective = 0.0;
    CandidateValues values{objective, probe_equality_scratch_, probe_inequality_scratch_};
    const Vec no_multipliers;
    this->evaluate_candidate_values(CandidatePoint{x, no_multipliers, no_multipliers}, values);

    return IdentityProbe{this->structure_epoch(), candidate_value_digest(values)};
}

} // namespace hven
