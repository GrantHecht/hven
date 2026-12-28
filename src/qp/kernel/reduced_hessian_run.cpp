// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_hessian_run.cpp -- detail/qp/kernel/reduced_hessian_run.h. Ordinary flags: what is formed
// here are the right sides of solves, and a wrong solution shows in the residuals.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/basis_factor_seam.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
#include <hven/detail/qp/kernel/reduced_reuse.h>
#include <hven/detail/qp/kernel/reduced_reuse_seam.h>
#include <hven/detail/qp/kernel/reduced_unit_seam.h>

#include "build_mode.h"

namespace hven::detail::kernel {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }

bool usable(const BasisSigma &sigma) { return is_finite(sigma.value) && sigma.value > 0.0; }

ReducedReason reason_of(BasisSolver::Answer answer, const BasicLabels &began,
                        const BasisSolver &solver) {
    if (answer == BasisSolver::Answer::kBasisChanged || !began.same(solver.labels())) {
        return ReducedReason::kBasisChanged;
    }
    return answer == BasisSolver::Answer::kSolved ? ReducedReason::kNone
                                                  : ReducedReason::kSolveFailed;
}

} // namespace

// ---- the input ---------------------------------------------------------------------------------

void check_reduced_input(const cert::SparseColumns &a, const cert::SymCsrView &h,
                         std::span<const Index> reduced) {
    if (a.rows < 0 || a.start.empty() || a.start.front() != 0 ||
        !std::is_sorted(a.start.begin(), a.start.end()) || at(a.start.back()) != a.row.size() ||
        a.row.size() != a.value.size() ||
        std::any_of(a.row.begin(), a.row.end(), [&](Index i) { return i < 0 || i >= a.rows; })) {
        throw std::invalid_argument("reduced Hessian run: malformed matrix");
    }
    if (h.n != a.cols()) {
        throw std::invalid_argument(fmt::format(
            "reduced Hessian run: H has {} rows and the matrix {} columns", h.n, a.cols()));
    }
    if (h.n > 0) { // the starts first: the entries are found by them
        const auto bad_starts = [&] {
            return h.outer == nullptr || h.outer[0] != 0 ||
                   !std::is_sorted(h.outer, h.outer + h.n + 1);
        };
        if (bad_starts() ||
            (h.outer[h.n] > 0 && (h.inner == nullptr || h.values == nullptr ||
                                  std::any_of(h.inner, h.inner + h.outer[h.n],
                                              [&](auto i) { return i < 0 || i >= h.n; })))) {
            throw std::invalid_argument("reduced Hessian run: malformed H");
        }
    }
    std::vector<std::uint8_t> seen(at(a.cols() + a.rows), 0);
    for (const Index l : reduced) {
        if (at(l) >= seen.size() || seen[at(l)] != 0) { // a negative one is a large size
            throw std::invalid_argument(fmt::format(
                "reduced Hessian run: superbasic label {} does not exist or is given twice", l));
        }
        seen[at(l)] = 1;
    }
}

// ---- the basic labels --------------------------------------------------------------------------

bool BasicLabels::same(std::span<const Index> now) const {
    // No label is basic twice, so as many labels that were all basic before are the same ones.
    return now.size() == labels.size() && std::all_of(now.begin(), now.end(), [&](Index l) {
               return l >= 0 && at(l) < marks.size() && marks[at(l)] != 0;
           });
}

BasicLabels basic_labels(const cert::SparseColumns &a, std::span<const Index> reduced,
                         const BasisSolver &solver) {
    BasicLabels out;
    out.marks.assign(at(a.cols() + a.rows), 0);
    if (a.rows == 0) {
        return out;
    }
    const std::span<const Index> labels = solver.labels();
    out.labels.assign(labels.begin(), labels.end());
    if (out.labels.size() != at(a.rows)) {
        throw std::invalid_argument(fmt::format("reduced Hessian run: {} basic labels for {} rows",
                                                out.labels.size(), a.rows));
    }
    for (const Index l : out.labels) {
        if (l < 0 || at(l) >= out.marks.size() || out.marks[at(l)] != 0) {
            throw std::invalid_argument(fmt::format(
                "reduced Hessian run: basic label {} does not exist or is basic twice", l));
        }
        out.marks[at(l)] = 1;
    }
    for (const Index l : reduced) {
        if (out.marks[at(l)] != 0) {
            throw std::invalid_argument(
                fmt::format("reduced Hessian run: superbasic label {} is basic", l));
        }
    }
    return out;
}

// ---- the basis layer as a solver ---------------------------------------------------------------

double estimated_sigma(const basis::BasisFactor &factor) {
    const double root = cert::sqrt_up(static_cast<double>(factor.rows()));
    return cert::mul_dn(factor.sigma_ind(), cert::div_dn(1.0, root));
}

BasisSigma basis_sigma(const basis::BasisFactor &factor) {
    if (factor.evidence() == basis::RankEvidence::kCertified) {
        return {cert::EvidenceClass::kCertified, factor.certified_bound().sigma_lo};
    }
    return {cert::EvidenceClass::kIndicated, estimated_sigma(factor)};
}

double estimated_condition(const basis::BasisFactor &factor) {
    const double estimate = factor.condition_estimate();
    double reading = 0.0;
    if (!factor.factor_condition(reading)) {
        reading = 0.0; // no structural pivot
    }
    return is_finite(estimate) && is_finite(reading) ? std::max(estimate, reading) : kInf;
}

LayerSolver::LayerSolver(basis::BasisLayer &layer, const basis::KernelPoint &point,
                         Index superbasic_limit)
    : layer_(layer), point_(point), limit_(superbasic_limit) {}

std::span<const Index> LayerSolver::labels() const { return layer_.labels(); }

BasisSigma LayerSolver::sigma() const { return basis_sigma(layer_.factor()); }

BasisSolver::Answer LayerSolver::note(basis::LayerOutcome outcome) {
    outcome_ = std::move(outcome);
    refactorized_ = refactorized_ || outcome_.refactorized || !outcome_.from_position.empty();
    switch (outcome_.event) {
    case basis::LayerEvent::kDone:
        return Answer::kSolved;
    case basis::LayerEvent::kRepaired:
        return Answer::kBasisChanged;
    case basis::LayerEvent::kStatus:
        break;
    }
    return Answer::kFailed;
}

BasisSolver::Answer LayerSolver::solve(std::span<const double> rhs, std::span<double> x) {
    by_position_.resize(layer_.labels().size());
    const Answer out = note(layer_.solve(point_, rhs, by_position_, limit_));
    if (out == Answer::kSolved) {
        const std::span<const Index> labels = layer_.labels(); // the call can change their order
        for (std::size_t k = 0; k < labels.size(); ++k) {
            x[at(labels[k])] = by_position_[k];
        }
    }
    return out;
}

BasisSolver::Answer LayerSolver::solve_transpose(std::span<const double> c, std::span<double> y) {
    by_position_.clear();
    for (const Index l : layer_.labels()) { // the layer reads them in the order before the call
        by_position_.push_back(c[at(l)]);
    }
    return note(layer_.solve_transpose(point_, by_position_, y, limit_));
}

std::optional<FactorState> LayerSolver::factors() const {
    const basis::BasisFactor &f = layer_.factor();
    return FactorState{f.counters().working_factorizations, f.updates()};
}

Index LayerSolver::solves_made() const { return layer_.factor().counters().solves; }

void LayerSolver::credit(Index solves) { layer_.credit(solves); }

// ---- what is kept while the factors stay -------------------------------------------------------

namespace {

// The numbers of one label.
std::size_t numbers_of(const cert::SparseColumns &a) { return 3 * at(a.cols()) + 2 * at(a.rows); }

} // namespace

bool ReducedReuse::current(Index rows, const BasisSolver &solver) {
    const Mark now = mark(rows, solver);
    if (!now || *now != at_) {
        kept_.clear();
        numbers_.clear();
        run_.clear();
        at_ = now.value_or(FactorState{});
    }
    return now.has_value();
}

std::size_t ReducedReuse::find(Index label) const {
    std::size_t k = 0;
    while (k < kept_.size() && kept_[k].label != label) {
        ++k;
    }
    return k;
}

std::optional<Index> ReducedReuse::start(const cert::SparseColumns &a, Index label,
                                         BasisSolver &solver, ReducedColumn &column) {
    if (!current(a.rows, solver)) {
        return std::nullopt;
    }
    const std::size_t k = find(label);
    if (k == kept_.size()) {
        return std::nullopt;
    }
    const std::size_t n = at(a.cols());
    const std::size_t m = at(a.rows);
    const double *from = numbers_.data() + k * numbers_of(a);
    column.z.assign(from, from + n + m);
    from += n + m;
    column.h_z.assign(n + m, 0.0);
    std::copy_n(from, n, column.h_z.begin());
    column.h_z_error.assign(from + n, from + 2 * n);
    solver.credit(kept_[k].solves);
    return kept_[k].solves;
}

std::optional<Index> ReducedReuse::finish(const cert::SparseColumns &a, Index label,
                                          BasisSolver &solver, ReducedColumn &column) {
    if (!current(a.rows, solver)) {
        return std::nullopt;
    }
    const std::size_t k = find(label);
    if (k == kept_.size() || kept_[k].solves_y < 0) {
        return std::nullopt;
    }
    const double *from = numbers_.data() + (k + 1) * numbers_of(a) - at(a.rows);
    column.y.assign(from, from + at(a.rows));
    solver.credit(kept_[k].solves_y);
    return kept_[k].solves_y;
}

void ReducedReuse::keep_start(const cert::SparseColumns &a, Index label, const BasisSolver &solver,
                              const Mark &before, Index solves, const ReducedColumn &column) {
    if (!current(a.rows, solver) || before != Mark(at_) || find(label) != kept_.size() ||
        (kept_.size() + 1) * numbers_of(a) > kMostNumbers) {
        return;
    }
    numbers_.resize((kept_.size() + 1) * numbers_of(a));
    double *to = numbers_.data() + kept_.size() * numbers_of(a);
    to = std::copy(column.z.begin(), column.z.end(), to);
    to = std::copy_n(column.h_z.begin(), at(a.cols()), to);
    std::copy(column.h_z_error.begin(), column.h_z_error.end(), to);
    kept_.push_back({label, solves, -1});
}

void ReducedReuse::keep_finish(const cert::SparseColumns &a, Index label, const BasisSolver &solver,
                               Index solves, const ReducedColumn &column) {
    if (!current(a.rows, solver)) {
        return;
    }
    const std::size_t k = find(label);
    if (k != kept_.size()) {
        std::copy(column.y.begin(), column.y.end(),
                  numbers_.data() + (k + 1) * numbers_of(a) - at(a.rows));
        kept_[k].solves_y = solves;
    }
}

void ReducedReuse::Run::clear() { // the storage stays
    labels.clear();
    unit.clear();
    refused.clear();
    solves.clear();
    bound.clear();
    has_before = false;
}

ReducedReuse::Run ReducedReuse::take_run(Index rows, std::span<const Index> reduced,
                                         std::size_t most, const BasisSigma &sigma,
                                         const BasisSolver &solver) {
    const bool known = current(rows, solver);
    Run out = std::exchange(run_, {});
    const std::size_t size = out.labels.size();
    std::size_t same = 0;
    if (known && out.sigma.evidence == sigma.evidence && out.sigma.value == sigma.value) {
        const std::size_t end = std::min({size, reduced.size(), most});
        while (same < end && out.labels[same] == reduced[same]) {
            ++same;
        }
    }
    if (same < size) {
        if (same + 1 == size && out.has_before) {
            out.labels.pop_back();
            out.unit.pop_back();
            out.refused.pop_back();
            out.solves.pop_back();
            out.bound.pop_back();
            std::swap(out.sums, out.before);
            out.has_before = false;
        } else {
            out.clear();
        }
    }
    out.sigma = sigma;
    return out;
}

void ReducedReuse::put_back(Index rows, Run &&run, const Mark &before, const BasisSolver &solver) {
    if (current(rows, solver) && before == Mark(at_)) {
        run_ = std::move(run);
    }
}

// ---- the run -----------------------------------------------------------------------------------

const char *to_string(ReducedReason reason) {
    switch (reason) {
    case ReducedReason::kNone:
        return "none";
    case ReducedReason::kUnsupported:
        return "unsupported";
    case ReducedReason::kSolveFailed:
        return "solve_failed";
    case ReducedReason::kBasisChanged:
        return "basis_changed";
    case ReducedReason::kNotFinite:
        return "not_finite";
    case ReducedReason::kSigma:
        return "sigma";
    case ReducedReason::kColumnBound:
        return "column_bound";
    case ReducedReason::kNotFactorized:
        return "not_factorized";
    case ReducedReason::kErrorTooLarge:
        return "error_too_large";
    }
    return "?";
}

ReducedReason start_reduced_column(const cert::ReducedBasis &basis, cert::SymCsrView h,
                                   const BasicLabels &began, BasisSolver &solver,
                                   ReducedColumn &column) {
    const cert::SparseColumns &a = basis.a;
    const std::size_t n = at(a.cols());
    const std::size_t m = at(a.rows);
    if (basis.reduced.empty() || !basis.unit.empty()) {
        throw std::invalid_argument("reduced column: no label, or units that are not all 1");
    }
    const Index label = basis.reduced.back();
    column.z.assign(n + m, 0.0);
    if (m > 0) {
        std::vector<double> rhs(m, 0.0); // less the column of the label
        if (at(label) >= n) {
            rhs[at(label) - n] = 1.0;
        } else {
            for (Index t = a.start[at(label)]; t < a.start[at(label) + 1]; ++t) {
                rhs[at(a.row[at(t)])] = -a.value[at(t)];
            }
        }
        if (const ReducedReason why = reason_of(solver.solve(rhs, column.z), began, solver);
            why != ReducedReason::kNone) {
            return why;
        }
    }
    column.z[at(label)] = 1.0;
    column.h_z.assign(n + m, 0.0);
    column.h_z_error.resize(n);
    return cert::hessian_product_with_bound(h, std::span<const double>(column.z).first(n),
                                            std::span(column.h_z).first(n), column.h_z_error)
               ? ReducedReason::kNone
               : ReducedReason::kNotFinite;
}

ReducedReason solve_reduced_column(const cert::ReducedBasis &basis, const BasicLabels &began,
                                   BasisSolver &solver, ReducedColumn &column) {
    column.y.resize(at(basis.a.rows));
    return basis.a.rows > 0 ? reason_of(solver.solve_transpose(column.h_z, column.y), began, solver)
                            : ReducedReason::kNone;
}

ReducedReason finish_reduced_column(const cert::ReducedBasis &basis, ReducedColumn &column) {
    const cert::ReducedDirection d{column.z,
                                   std::span<const double>(column.h_z).first(at(basis.a.cols())),
                                   column.h_z_error, column.y};
    cert::direction_residuals(basis, d, column.residuals);
    return all_finite(column.residuals.entry) ? ReducedReason::kNone : ReducedReason::kNotFinite;
}

namespace {

// `take`, or `solve` and then `keep`.
template <class Take, class Solve, class Keep>
ReducedReason kept_or_solved(Index rows, const BasisSolver &solver, ColumnCost &cost, Take &&take,
                             Solve &&solve, Keep &&keep) {
    if (const std::optional<Index> solves = take()) {
        cost.solves += *solves;
        return ReducedReason::kNone;
    }
    cost.made = true;
    const ReducedReuse::Mark before = ReducedReuse::mark(rows, solver);
    const Index made = rows > 0 ? solver.solves_made() : 0;
    const ReducedReason why = solve();
    if (why == ReducedReason::kNone) {
        const Index solves = rows > 0 ? solver.solves_made() - made : 0;
        cost.solves += solves;
        keep(before, solves);
    }
    return why;
}

} // namespace

ReducedReason start_kept_column(const cert::ReducedBasis &basis, cert::SymCsrView h,
                                const BasicLabels &began, BasisSolver &solver, ReducedReuse *kept,
                                ReducedColumn &column, ColumnCost &cost) {
    const auto solve = [&] { return start_reduced_column(basis, h, began, solver, column); };
    if (kept == nullptr) {
        cost.made = true;
        return solve();
    }
    const Index label = basis.reduced.back();
    return kept_or_solved(
        basis.a.rows, solver, cost, [&] { return kept->start(basis.a, label, solver, column); },
        solve,
        [&](const ReducedReuse::Mark &before, Index solves) {
            kept->keep_start(basis.a, label, solver, before, solves, column);
        });
}

ReducedReason solve_kept_column(const cert::ReducedBasis &basis, const BasicLabels &began,
                                BasisSolver &solver, ReducedReuse *kept, ReducedColumn &column,
                                ColumnCost &cost) {
    const auto solve = [&] { return solve_reduced_column(basis, began, solver, column); };
    if (kept == nullptr) {
        cost.made = true;
        return solve();
    }
    const Index label = basis.reduced.back();
    return kept_or_solved(
        basis.a.rows, solver, cost, [&] { return kept->finish(basis.a, label, solver, column); },
        solve,
        [&](const ReducedReuse::Mark & /*before*/, Index solves) {
            kept->keep_finish(basis.a, label, solver, solves, column);
        });
}

std::vector<double> stored_matrix(const ReducedInUnits &m) {
    std::vector<double> out = m.matrix;
    const std::size_t count = m.unit.size();
    if (out.size() != count * count) {
        throw std::invalid_argument(fmt::format(
            "reduced Hessian run: {} units for a matrix of {} entries", count, out.size()));
    }
    for (std::size_t j = 0; j < count; ++j) {
        for (std::size_t i = 0; i < count; ++i) {
            out[i + j * count] /= m.unit[i] * m.unit[j];
        }
    }
    return out;
}

namespace {

cert::ColumnUnit in_units(const cert::SparseColumns &a, Index label, ReducedColumn &column) {
#ifdef HVEN_TESTING
    if (testing::ReducedUnitSeam::every_unit_is_one) {
        return {};
    }
#endif
    return cert::put_in_units(a, label, column.z, std::span(column.h_z).first(at(a.cols())),
                              column.h_z_error, column.y);
}

#ifdef HVEN_TESTING
// The bound of the same run without units. The solutions are divided by theirs, which is exact but
// for y and the error of H z where these become subnormal.
class WithoutUnits {
  public:
    WithoutUnits(Index rows, double sigma, double negative_curvature)
        : sigma_(sigma), negative_curvature_(negative_curvature) {
        sums_.reset(rows);
    }
    void add(cert::ReducedBasis basis, ReducedColumn column, double unit) {
        for (std::vector<double> *v : {&column.z, &column.h_z, &column.h_z_error, &column.y}) {
            for (double &t : *v) {
                t /= unit;
            }
        }
        basis.unit = {};
        finite_ = finish_reduced_column(basis, column) == ReducedReason::kNone && finite_;
        const cert::ReducedDirection d{
            column.z, std::span<const double>(column.h_z).first(at(basis.a.cols())),
            column.h_z_error, column.y};
        bound_.push_back(cert::reduced_column_bound(basis, d, column.residuals, sigma_,
                                                    negative_curvature_, sums_));
        entries_.push_back(column.residuals.entry);
    }
    void compare(bool in_units) const {
        const std::size_t count = entries_.size();
        std::vector<double> matrix(count * count);
        for (std::size_t j = 0; j < count; ++j) {
            for (std::size_t i = 0; i <= j; ++i) {
                matrix[i + j * count] = matrix[j + i * count] = entries_[j][i];
            }
        }
        std::vector<double> work(count * (count + 1));
        const bool without =
            finite_ && usable({cert::EvidenceClass::kIndicated, sigma_}) &&
            cert::bound_smallest_eigenvalue(matrix, static_cast<Index>(count),
                                            cert::reduced_error_bound(bound_), work)
                .bound.defined;
        testing::ReducedUnitSeam::lost += without && !in_units ? 1 : 0;
        testing::ReducedUnitSeam::won += in_units && !without ? 1 : 0;
    }

  private:
    double sigma_;
    double negative_curvature_;
    cert::ReducedColumnSums sums_;
    std::vector<double> bound_;
    std::vector<std::vector<double>> entries_;
    bool finite_ = true;
};
#endif

ReducedRun run(const cert::SparseColumns &a, cert::SymCsrView h, std::span<const Index> reduced,
               BasisSolver &solver, bool last_first, ReducedReuse *kept) {
    check_reduced_input(a, h, reduced);
    const std::size_t n = at(a.cols());
    const std::size_t m = at(a.rows);
    const std::size_t count = reduced.size();
    ReducedRun out;
    out.sigma = m == 0 ? BasisSigma{cert::EvidenceClass::kCertified, kInf} : solver.sigma();
    const auto ended = [&](ReducedReason reason, Index label = -1) {
        out.reason = reason;
        out.label = label;
        return out;
    };
    const bool sigma_fails = m > 0 && !usable(out.sigma);
    if (count == 0) {
        out.in_units.error = 0.0;
        if (sigma_fails) { // B can be singular, and then a direction is left
            return ended(ReducedReason::kSigma);
        }
        out.positive_definite = true;
        return out;
    }
    if (!cert::FpEnvGuard::supported()) {
        return ended(ReducedReason::kUnsupported);
    }
    out.runs = 1;

    const BasicLabels began = basic_labels(a, reduced, solver);
    const std::span<const std::uint8_t> is_basic = std::span(began.marks).first(n);
    const auto up_to = [&](std::size_t columns) {
        return cert::ReducedBasis{a, began.labels, is_basic, reduced.first(columns), {}};
    };
    const double negative_curvature = cert::basic_negative_curvature(up_to(count), h);
    const auto count_column = [&](Index label, const cert::ColumnUnit &chosen) {
        ++out.columns;
        out.units.columns += chosen.unit != 1.0 ? 1 : 0;
        out.units.slacks += chosen.unit != 1.0 && at(label) >= n ? 1 : 0;
        out.units.refused += chosen.refused ? 1 : 0;
        out.units.exponent_max =
            std::max<Index>(out.units.exponent_max, std::abs(std::ilogb(chosen.unit)));
    };
    // Both solutions and the product for the last label of `basis`, and then its unit: from there
    // on everything of this column is in units.
    const auto solve_column = [&](const cert::ReducedBasis &basis, ReducedColumn &column,
                                  cert::ColumnUnit &unit, Index &solves) {
        ColumnCost cost;
        if (const ReducedReason why =
                start_kept_column(basis, h, began, solver, kept, column, cost);
            why != ReducedReason::kNone) {
            return why;
        }
        const ReducedReason why = solve_kept_column(basis, began, solver, kept, column, cost);
        if (why != ReducedReason::kNone) {
            return why;
        }
        out.formed += cost.made ? 1 : 0;
        solves = cost.solves;
        unit = in_units(a, basis.reduced.back(), column);
        count_column(basis.reduced.back(), unit);
        return ReducedReason::kNone;
    };
    cert::ColumnUnit unit;
    Index solves = 0;
    ReducedColumn last; // if it comes first
    cert::ColumnUnit unit_of_last;
    Index solves_of_last = 0;
    const bool keeps = kept != nullptr && count >= ReducedReuse::kLeastLabels;
    const ReducedReuse::Mark before = keeps ? ReducedReuse::mark(a.rows, solver) : std::nullopt;
    ReducedReuse::Run so_far; // the columns so far
    if (last_first) {
        cert::ReducedBasis alone{a, began.labels, is_basic, reduced.last(1), {}};
        if (const ReducedReason why = solve_column(alone, last, unit_of_last, solves_of_last);
            why != ReducedReason::kNone) {
            return ended(why, reduced.back());
        }
        alone.unit = std::span(&unit_of_last.unit, 1);
        if (const ReducedReason why = finish_reduced_column(alone, last);
            why != ReducedReason::kNone) {
            return ended(why, reduced.back());
        }
        so_far.sums.reset(a.rows); // for this column alone
        const cert::ReducedDirection d{last.z, std::span<const double>(last.h_z).first(n),
                                       last.h_z_error, last.y};
        const std::vector<double> own{cert::reduced_column_bound(
            alone, d, last.residuals, out.sigma.value, negative_curvature, so_far.sums)};
        // Without a usable sigma no column has a bound, and that says nothing of this one.
        if (!sigma_fails && !(cert::reduced_error_bound(own) < last.residuals.entry[0])) {
            out.own_column = true;
            return ended(ReducedReason::kErrorTooLarge, reduced.back());
        }
    }
    // The columns that are kept come first. The last label is not among them if its column has been
    // formed already.
    std::size_t most = last_first ? count - 1 : count;
#ifdef HVEN_TESTING
    most = testing::ReducedUnitSeam::compares ? 0 : most; // reads the solutions of every column
#endif
    if (keeps) {
        so_far = kept->take_run(a.rows, reduced, most, out.sigma, solver);
    }
    const std::size_t first = so_far.labels.size();
    if (first == 0) {
        so_far.sums.reset(a.rows);
    }
    std::vector<double> matrix(count * count);
    for (std::size_t j = 0; j < first; ++j) {
        count_column(reduced[j], {so_far.unit[j], so_far.refused[j] != 0});
        ++out.kept;
        solver.credit(so_far.solves[j]);
        for (std::size_t i = 0; i <= j; ++i) {
            matrix[i + j * count] = matrix[j + i * count] = so_far.matrix[i + j * so_far.stride];
        }
    }
    ReducedColumn column;
#ifdef HVEN_TESTING
    WithoutUnits without(a.rows, m == 0 ? 1.0 : out.sigma.value, negative_curvature);
#endif
    for (std::size_t j = first; j < count; ++j) {
        cert::ReducedBasis basis = up_to(j + 1);
        if (last_first && j + 1 == count) {
            column = std::move(last); // its solves and its unit do not depend on the others
            unit = unit_of_last;
            solves = solves_of_last;
            if (keeps) {
                so_far.before = so_far.sums;
                so_far.has_before = true;
            }
        } else if (const ReducedReason why = solve_column(basis, column, unit, solves);
                   why != ReducedReason::kNone) {
            return ended(why, reduced[j]);
        }
        so_far.unit.push_back(unit.unit);
        basis.unit = so_far.unit;
        if (const ReducedReason why = finish_reduced_column(basis, column);
            why != ReducedReason::kNone) {
            return ended(why, reduced[j]);
        }
#ifdef HVEN_TESTING
        if (testing::ReducedUnitSeam::compares) {
            without.add(up_to(j + 1), column, unit.unit);
        }
#endif
        for (std::size_t i = 0; i <= j; ++i) {
            matrix[i + j * count] = matrix[j + i * count] = column.residuals.entry[i];
        }
        const cert::ReducedDirection d{column.z, std::span<const double>(column.h_z).first(n),
                                       column.h_z_error, column.y};
        so_far.bound.push_back(cert::reduced_column_bound(
            basis, d, column.residuals, out.sigma.value, negative_curvature, so_far.sums));
        if (keeps) {
            so_far.has_before = last_first && j + 1 == count;
            so_far.labels.push_back(reduced[j]);
            so_far.refused.push_back(unit.refused ? 1 : 0);
            so_far.solves.push_back(solves);
        }
    }

    ReducedInUnits &found = out.in_units;
    found.matrix = std::move(matrix);
    found.error = cert::reduced_error_bound(so_far.bound);
    Index bad = -1; // the first column without a bound, if there is one
    if (!sigma_fails && !is_finite(found.error)) {
        const auto at_bad = std::find_if(so_far.bound.begin(), so_far.bound.end(),
                                         [](double e) { return !is_finite(e); });
        bad = at_bad == so_far.bound.end() ? -1 : reduced[at(at_bad - so_far.bound.begin())];
    }
    if (keeps) {
        found.unit = so_far.unit;
        if (first < count) { // otherwise its matrix is this one
            so_far.matrix = found.matrix;
            so_far.stride = count;
        }
        kept->put_back(a.rows, std::move(so_far), before, solver);
    } else {
        found.unit = std::move(so_far.unit);
    }
    if (sigma_fails) {
        return ended(ReducedReason::kSigma);
    }
    if (!is_finite(found.error)) {
        return ended(ReducedReason::kColumnBound, bad);
    }
    std::vector<double> work(count * (count + 1));
    const cert::EigenvalueBound smallest =
        cert::bound_smallest_eigenvalue(found.matrix, static_cast<Index>(count), found.error, work);
    out.factorizations = smallest.factorizations;
#ifdef HVEN_TESTING
    if (testing::ReducedUnitSeam::compares) {
        without.compare(smallest.bound.defined);
    }
#endif
    if (!smallest.bound.defined) {
        return ended(smallest.estimate > 0.0 ? ReducedReason::kErrorTooLarge
                                             : ReducedReason::kNotFactorized);
    }
    found.lambda = smallest.bound;
    out.positive_definite = true;
    return out;
}

#ifdef HVEN_TESTING
bool same_bits(std::span<const double> a, std::span<const double> b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](double x, double y) {
               return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y);
           });
}
bool same_run(const ReducedRun &a, const ReducedRun &b) {
    const auto numbers = [](const ReducedRun &r) {
        return std::array{r.sigma.value, r.in_units.error, r.in_units.lambda.value};
    };
    const auto counts = [](const ReducedRun &r) {
        return std::array{r.label,
                          r.runs,
                          r.columns,
                          r.units.columns,
                          r.units.slacks,
                          r.units.refused,
                          r.units.exponent_max,
                          static_cast<Index>(r.factorizations)};
    };
    return a.positive_definite == b.positive_definite && a.sigma.evidence == b.sigma.evidence &&
           a.reason == b.reason && a.own_column == b.own_column &&
           a.in_units.lambda.defined == b.in_units.lambda.defined &&
           same_bits(numbers(a), numbers(b)) && counts(a) == counts(b) &&
           same_bits(a.in_units.unit, b.in_units.unit) &&
           same_bits(a.in_units.matrix, b.in_units.matrix);
}
// Not after a run whose solves have ended it or changed the factors: the second one would begin
// where this one has ended.
void compare_with_full_run(const cert::SparseColumns &a, cert::SymCsrView h,
                           std::span<const Index> reduced, BasisSolver &solver, bool last_first,
                           const ReducedReuse::Mark &before, const ReducedRun &found) {
    using Seam = testing::ReducedReuseSeam;
    if (!Seam::compares || testing::BasisFactorSeam::on_solve || !before ||
        before != ReducedReuse::mark(a.rows, solver) || found.formed == found.columns ||
        found.reason == ReducedReason::kSolveFailed ||
        found.reason == ReducedReason::kBasisChanged) {
        return;
    }
    const bool units = std::exchange(testing::ReducedUnitSeam::compares, false);
    const Index made = a.rows > 0 ? solver.solves_made() : 0;
    const ReducedRun full = run(a, h, reduced, solver, last_first, nullptr);
    if (a.rows > 0) {
        solver.credit(made - solver.solves_made());
    }
    testing::ReducedUnitSeam::compares = units;
    ++Seam::compared;
    if (!same_run(found, full)) {
        throw std::logic_error("reduced Hessian run: what was kept gives another result");
    }
}
#endif

ReducedRun run_with(const cert::SparseColumns &a, cert::SymCsrView h,
                    std::span<const Index> reduced, BasisSolver &solver, bool last_first,
                    ReducedReuse *kept) {
#ifdef HVEN_TESTING
    if (testing::ReducedReuseSeam::off) {
        kept = nullptr;
    }
    const ReducedReuse::Mark before =
        kept != nullptr ? ReducedReuse::mark(a.rows, solver) : std::nullopt;
    ReducedRun out = run(a, h, reduced, solver, last_first, kept);
    compare_with_full_run(a, h, reduced, solver, last_first, before, out);
    return out;
#else
    return run(a, h, reduced, solver, last_first, kept);
#endif
}

} // namespace

ReducedRun run_reduced_hessian(const cert::SparseColumns &a, cert::SymCsrView h,
                               std::span<const Index> reduced, BasisSolver &solver,
                               ReducedReuse *kept) {
    return run_with(a, h, reduced, solver, false, kept);
}

ReducedRun try_last_label(const cert::SparseColumns &a, cert::SymCsrView h,
                          std::span<const Index> reduced, BasisSolver &solver, ReducedReuse *kept) {
    return run_with(a, h, reduced, solver, !reduced.empty(), kept);
}

} // namespace hven::detail::kernel
