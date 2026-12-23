// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// reduced_hessian_run.cpp -- detail/qp/kernel/reduced_hessian_run.h. Ordinary flags: what is formed
// here are the right sides of solves, and a wrong solution shows in the residuals.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/reduced_hessian_run.h>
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
        error_.push_back(cert::reduced_column_error(basis, d, column.residuals, sigma_,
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
                                            cert::reduced_error_bound(error_), work)
                .bound.defined;
        testing::ReducedUnitSeam::lost += without && !in_units ? 1 : 0;
        testing::ReducedUnitSeam::won += in_units && !without ? 1 : 0;
    }

  private:
    double sigma_;
    double negative_curvature_;
    cert::ReducedColumnSums sums_;
    std::vector<cert::ColumnError> error_;
    std::vector<std::vector<double>> entries_;
    bool finite_ = true;
};
#endif

// What a run keeps of its columns for the error of the matrix, all in units.
struct SolvedColumns {
    std::vector<cert::ColumnError> error;
    std::vector<double> unit;
    std::vector<double> basic; // of z, by position: m numbers for each column

    void add(const cert::ReducedBasis &basis, const std::vector<double> &z, double of_column,
             const cert::ColumnError &e) {
        error.push_back(e);
        unit.push_back(of_column);
        for (const Index l : basis.basic) {
            basic.push_back(z[at(l)]);
        }
    }
};

// The error of the matrix once more, with bounds of the errors of the z_j that rest on the exact
// residuals of their solves. The labels of `basis` are those of `columns`. `enough` says whether an
// error is small enough: if one with no error of the z_j at all is not, nothing is tried, and the
// answer is +inf.
template <class Enough>
double error_with_exact_residuals(const cert::ReducedBasis &basis, const SolvedColumns &columns,
                                  double sigma, double negative_curvature, Enough &&enough,
                                  SharperErrorCounters &counters) {
    std::vector<double> t(columns.error.size(), 0.0);
    if (!enough(cert::reduced_error_bound(columns.error, t, negative_curvature))) {
        ++counters.hopeless;
        return kInf;
    }
    ++counters.exact;
    const cert::SparseColumns &a = basis.a;
    const std::size_t m = at(a.rows);
    const cert::BasisRows rows = cert::basis_rows(basis);
    std::vector<double> residual(m);
    for (std::size_t j = 0; j < t.size(); ++j) {
        std::vector<double> by_row(m, 0.0);
        const std::size_t label = at(basis.reduced[j]);
        if (label >= at(a.cols())) {
            by_row[label - at(a.cols())] = -1.0;
        } else {
            for (Index p = a.start[label]; p < a.start[label + 1]; ++p) {
                by_row[at(a.row[at(p)])] = a.value[at(p)];
            }
        }
        t[j] = std::min(columns.error[j].t,
                        cert::solution_error_bound(rows, std::span(columns.basic).subspan(j * m, m),
                                                   by_row, columns.unit[j], sigma, residual));
    }
    const double error = cert::reduced_error_bound(columns.error, t, negative_curvature);
    counters.exact_won += enough(error) ? 1 : 0;
    return error;
}

ReducedRun run(const cert::SparseColumns &a, cert::SymCsrView h, std::span<const Index> reduced,
               BasisSolver &solver, bool last_first) {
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
    // Both solutions and the product for the last label of `basis`, and then its unit: from there
    // on everything of this column is in units.
    const auto solve_column = [&](const cert::ReducedBasis &basis, ReducedColumn &column,
                                  double &unit) {
        if (const ReducedReason why = start_reduced_column(basis, h, began, solver, column);
            why != ReducedReason::kNone) {
            return why;
        }
        const ReducedReason why = solve_reduced_column(basis, began, solver, column);
        if (why != ReducedReason::kNone) {
            return why;
        }
        ++out.columns;
        const Index label = basis.reduced.back();
        const cert::ColumnUnit chosen = in_units(a, label, column);
        unit = chosen.unit;
        out.units.columns += unit != 1.0 ? 1 : 0;
        out.units.slacks += unit != 1.0 && at(label) >= n ? 1 : 0;
        out.units.refused += chosen.refused ? 1 : 0;
        out.units.exponent_max =
            std::max<Index>(out.units.exponent_max, std::abs(std::ilogb(unit)));
        return ReducedReason::kNone;
    };
    std::vector<double> units; // of the columns so far
    double unit = 1.0;
    cert::ReducedColumnSums sums;
    ReducedColumn last; // if it comes first
    double unit_of_last = 1.0;
    if (last_first) {
        cert::ReducedBasis alone{a, began.labels, is_basic, reduced.last(1), {}};
        if (const ReducedReason why = solve_column(alone, last, unit_of_last);
            why != ReducedReason::kNone) {
            return ended(why, reduced.back());
        }
        alone.unit = std::span(&unit_of_last, 1);
        if (const ReducedReason why = finish_reduced_column(alone, last);
            why != ReducedReason::kNone) {
            return ended(why, reduced.back());
        }
        sums.reset(a.rows);
        const cert::ReducedDirection d{last.z, std::span<const double>(last.h_z).first(n),
                                       last.h_z_error, last.y};
        SolvedColumns own;
        own.add(alone, last.z, unit_of_last,
                cert::reduced_column_error(alone, d, last.residuals, out.sigma.value,
                                           negative_curvature, sums));
        const auto below_the_entry = [&](double e) { return e < last.residuals.entry[0]; };
        // Without a usable sigma no column has a bound, and that says nothing of this one.
        if (!sigma_fails && !below_the_entry(cert::reduced_error_bound(own.error)) &&
            (m == 0 ||
             !below_the_entry(error_with_exact_residuals(
                 alone, own, out.sigma.value, negative_curvature, below_the_entry, out.sharper)))) {
            out.own_column = true;
            return ended(ReducedReason::kErrorTooLarge, reduced.back());
        }
    }
    sums.reset(a.rows);
    std::vector<double> matrix(count * count);
    SolvedColumns columns;
    ReducedColumn column;
#ifdef HVEN_TESTING
    WithoutUnits without(a.rows, m == 0 ? 1.0 : out.sigma.value, negative_curvature);
#endif
    for (std::size_t j = 0; j < count; ++j) {
        cert::ReducedBasis basis = up_to(j + 1);
        if (last_first && j + 1 == count) {
            column = std::move(last); // its solves and its unit do not depend on the others
            unit = unit_of_last;
        } else if (const ReducedReason why = solve_column(basis, column, unit);
                   why != ReducedReason::kNone) {
            return ended(why, reduced[j]);
        }
        units.push_back(unit);
        basis.unit = units;
        if (const ReducedReason why = finish_reduced_column(basis, column);
            why != ReducedReason::kNone) {
            return ended(why, reduced[j]);
        }
#ifdef HVEN_TESTING
        if (testing::ReducedUnitSeam::compares) {
            without.add(up_to(j + 1), column, unit);
        }
#endif
        for (std::size_t i = 0; i <= j; ++i) {
            matrix[i + j * count] = matrix[j + i * count] = column.residuals.entry[i];
        }
        const cert::ReducedDirection d{column.z, std::span<const double>(column.h_z).first(n),
                                       column.h_z_error, column.y};
        columns.add(basis, column.z, unit,
                    cert::reduced_column_error(basis, d, column.residuals, out.sigma.value,
                                               negative_curvature, sums));
    }

    ReducedInUnits &found = out.in_units;
    found.matrix = std::move(matrix);
    found.unit = std::move(units);
    found.error = cert::reduced_error_bound(columns.error);
    if (sigma_fails) {
        return ended(ReducedReason::kSigma);
    }
    if (!is_finite(found.error)) {
        const auto bad =
            std::find_if(columns.error.begin(), columns.error.end(),
                         [](const cert::ColumnError &e) { return !is_finite(e.bound); });
        return ended(ReducedReason::kColumnBound,
                     bad == columns.error.end() ? -1 : reduced[at(bad - columns.error.begin())]);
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
    found.lambda = smallest.bound;
    if (!found.lambda.defined && smallest.shift > 0.0 && m > 0) {
        const auto left = [&](double e) { return cert::shift_less_error(smallest.shift, e); };
        found.error =
            std::min(found.error, error_with_exact_residuals(
                                      up_to(count), columns, out.sigma.value, negative_curvature,
                                      [&](double e) { return left(e).defined; }, out.sharper));
        found.lambda = left(found.error);
    }
    if (!found.lambda.defined) {
        return ended(smallest.estimate > 0.0 ? ReducedReason::kErrorTooLarge
                                             : ReducedReason::kNotFactorized);
    }
    out.positive_definite = true;
    return out;
}

} // namespace

ReducedRun run_reduced_hessian(const cert::SparseColumns &a, cert::SymCsrView h,
                               std::span<const Index> reduced, BasisSolver &solver) {
    return run(a, h, reduced, solver, false);
}

ReducedRun try_last_label(const cert::SparseColumns &a, cert::SymCsrView h,
                          std::span<const Index> reduced, BasisSolver &solver) {
    return run(a, h, reduced, solver, !reduced.empty());
}

} // namespace hven::detail::kernel
