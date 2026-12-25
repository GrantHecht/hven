// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// basis_factor.cpp -- the QP kernel's basis factorization (detail/qp/kernel/basis_factor.h) over
// the vendored sparse LU. Compiled under the target's ordinary flags: every number formed here is
// an estimate or a test quantity. Tests are written so that a NaN fails them, and finiteness is
// read from the bit pattern, so that no fast-math mode can fold the check away.

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <fmt/format.h>
#include <lusol/lusol.hpp>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/kernel/basis_certificate.h>
#include <hven/detail/qp/kernel/basis_factor.h>
#ifdef HVEN_TESTING
#include <hven/detail/qp/kernel/basis_factor_seam.h>
#endif

namespace hven::detail::basis {

// Labels, rows and column starts go to the certificates and to the LU library as they are.
static_assert(std::is_same_v<Index, cert::Index> && std::is_same_v<Index, std::int64_t>);

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kRankFactorTolerance = 2.5; // the published bound for rank-revealing use
constexpr double kUpdateTolerance = 3.99;

// Called on finite vectors only.
double norm_inf(std::span<const double> v) {
    double big = 0.0;
    for (const double x : v) {
        big = std::max(big, std::abs(x));
    }
    return big;
}

double norm_one(std::span<const double> v) {
    double sum = 0.0;
    for (const double x : v) {
        sum += std::abs(x);
    }
    return sum;
}

// ||r|| <= tol (||B|| ||x|| + ||b||). A non-finite residual fails. A norm of B that overflowed
// makes the right side infinite and the test vacuous.
bool residual_passes(std::span<const double> r, double tol, double norm_b, double norm_x,
                     double norm_rhs) {
    if (!all_finite(r)) {
        return false;
    }
    const double scale = (norm_x == 0.0 ? 0.0 : norm_b * norm_x) + norm_rhs;
    return norm_inf(r) <= tol * scale;
}

// A kernel defect: stops a Debug build; a Release build goes on to report it as a status.
void contract_violation() {
    assert(false && "basis factorization: the kernel broke the LU library's contract");
}

// False if `order` is no permutation of 0, 1, ..., order.size() - 1.
bool invert(std::span<const Index> order, std::vector<Index> &inverse) {
    inverse.assign(order.size(), -1);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const Index i = order[k];
        if (i < 0 || i >= static_cast<Index>(order.size()) ||
            inverse[static_cast<std::size_t>(i)] >= 0) {
            return false;
        }
        inverse[static_cast<std::size_t>(i)] = static_cast<Index>(k);
    }
    return true;
}

struct LadderEntry {
    lusol::Pivoting pivoting;
    double tolerance;
};
LadderEntry ladder(int entry) {
    const auto k = static_cast<std::size_t>(entry - 1);
    const std::size_t n = kLadderTolerances.size();
    constexpr std::array<lusol::Pivoting, 3> kModes{
        lusol::Pivoting::kPartial, lusol::Pivoting::kRook, lusol::Pivoting::kComplete};
    return {kModes[k / n], kLadderTolerances[k % n]};
}

constexpr std::uint32_t entry_bit(int entry) { return std::uint32_t{1} << (entry - 1); }

struct SmallestDiagonal {
    Index label = -1;
    Index row = -1;
};

enum class Factored : std::uint8_t {
    kOk,
    kSingular,
    kNonfinite,
    kOutOfStorage,
    kInternalError,
    kContractViolation,
};

BasisReason reason_of(Factored f) {
    switch (f) {
    case Factored::kOutOfStorage:
        return BasisReason::kLuOutOfStorage;
    case Factored::kInternalError:
        return BasisReason::kLuInternalError;
    case Factored::kContractViolation:
        return BasisReason::kLuContractViolation;
    case Factored::kOk:
    case Factored::kSingular:
    case Factored::kNonfinite:
        break;
    }
    return BasisReason::kNone;
}

// What is known about a basis MATRIX, whether or not its factors stand.
struct MatrixFacts {
    Index id = 0;                       // names the matrix; never used twice
    std::uint32_t accepted_entries = 0; // the ladder entries accepted on it
    bool factored = false;              // a working factorization of it gave factors
    LatchRecord latch;
    bool work_jumin_valid = false; // of its last kOk working factorization
    SmallestDiagonal work_jumin;
    RankEvidence evidence = RankEvidence::kNone;
    double sigma_ind = 0.0;
    double kappa_ind = kInf;
    CertifiedBound bound;
    int read_entry = 0;      // the ladder entry of fresh factors a certified reading was made with
    bool bound_lost = false; // the exchange that led to it could not take the old bound along
    bool norms_valid = false;
    double b_inf = 0.0;
    double b_one = 0.0;
};

} // namespace

std::string_view to_string(BasisReason reason) {
    switch (reason) {
    case BasisReason::kNone:
        return "none";
    case BasisReason::kLuLadderExhausted:
        return "lu_ladder_exhausted";
    case BasisReason::kLuNonfiniteFactors:
        return "lu_nonfinite_factors";
    case BasisReason::kNonfiniteSolve:
        return "nonfinite_solve";
    case BasisReason::kLuNonfiniteSpike:
        return "lu_nonfinite_spike";
    case BasisReason::kSolveResidual:
        return "solve_residual";
    case BasisReason::kRowResidual:
        return "row_residual";
    case BasisReason::kTerminalResidual:
        return "terminal_residual";
    case BasisReason::kLuOutOfStorage:
        return "lu_out_of_storage";
    case BasisReason::kLuInternalError:
        return "lu_internal_error";
    case BasisReason::kLuContractViolation:
        return "lu_contract_violation";
    case BasisReason::kRepairNsCap:
        return "repair_ns_cap";
    case BasisReason::kRepairNoEvidence:
        return "repair_no_evidence";
    case BasisReason::kRepairBarred:
        return "repair_barred";
    }
    throw std::invalid_argument(
        fmt::format("to_string(BasisReason): unrecognized value ({})", static_cast<int>(reason)));
}

struct BasisFactor::Impl : MatrixFacts {
    enum class Side : std::uint8_t { kForward, kTranspose };
    enum class Attempt : std::uint8_t { kPass, kFail, kNonfinite };
    enum class Scope : std::uint8_t { kOutside, kInside };
    // A solve whose residual test joins a ladder pass's stopping test.
    struct PendingSolve {
        Side side;
        std::span<const double> rhs;
        std::span<double> out;
    };

    explicit Impl(const BasisOptions &o) : opt(o) { set_options(o, work, rank); }
    // As new, but on the LU objects of another one. Each of their factorizations writes everything
    // that it or a later call reads, so all they bring along is storage (`usable` is false here, as
    // in a new object, until there is one).
    Impl(const BasisOptions &o, lusol::Factorization &&w, lusol::Factorization &&r) noexcept
        : opt(o), work(std::move(w)), rank(std::move(r)) {}

    // The storage of the vectors of `from`, which is not to be used any more.
    void take_storage(Impl &from) noexcept {
        for (const auto member : {&Impl::lab, &Impl::pos}) {
            (from.*member).clear();
            (this->*member).swap(from.*member);
        }
        for (const auto member : {&Impl::xw, &Impl::piw, &Impl::rw, &Impl::dw, &Impl::cw}) {
            (from.*member).clear();
            (this->*member).swap(from.*member);
        }
        tmp = std::move(from.tmp);
        tmp.spoil();
    }

    // Throws on options that the library refuses, before anything has changed: what differs between
    // the two objects are constants.
    static void set_options(const BasisOptions &o, lusol::Factorization &work,
                            lusol::Factorization &rank) {
        lusol::Options w;
        w.update_tolerance = kUpdateTolerance;
        w.density_dense = 0.6;
        w.storage.max_length = o.max_storage;
        w.refactorization.max_updates = o.max_updates;
        w.singularity_tolerance = o.tol.singularity;
        w.relative_singularity_tolerance = o.tol.singularity;
        w.factor_tolerance = kLadderTolerances[0];
        work.set_options(w);
        w.pivoting = lusol::Pivoting::kRook;
        w.factor_tolerance = kRankFactorTolerance;
        w.keep_factors = false;
        rank.set_options(w);
    }

    BasisOptions opt;
    MatrixView a;
    lusol::Factorization work;
    lusol::Factorization rank;
    std::vector<Index> lab; // position -> label
    std::vector<Index> pos; // label -> position, -1 if not basic

    bool usable = false;
    int entry = 0;           // the ladder entry of the standing factorization
    double theta_work = 0.0; // the singularity tolerance it was made at
    Index update_count = 0;
    bool after_unstable = false;
    double l_max = 0.0;
    double kappa_u = 0.0;
    bool kappa_defined = false;

    struct References {
        bool set = false;
        double x = 0.0;
        double pi = 0.0;
    } ref;

    struct Held { // what put_back() returns to
        std::vector<Index> labels;
        MatrixFacts facts;
        int entry = 0;
        References ref;
        BasisEndings endings;
    } held;

    // The bound of the basis that one exchange would make of the matrix `from`.
    struct Followed {
        Index from = 0;
        Index leaving = -1;
        Index entering = -1;
        CertifiedBound bound;
    } followed;

    struct Data { // a copy of a constraint matrix
        Index rows = 0;
        Index cols = 0;
        std::vector<Index> col_start;
        std::vector<Index> row_index;
        std::vector<double> values;
        [[nodiscard]] MatrixView view() const { return {rows, cols, col_start, row_index, values}; }
    };
    bool keep = false;
    Data own;      // the matrix of the last reset(), if `keep` was set then
    struct Prior { // the basis at the last reset
        Data data;
        std::vector<Index> labels;
        CertifiedBound bound;
    } prior;

    BasisCounters count;
    Index solves_before = 0; // the counters at the last reset(), for the work limit
    Index reading_solves_before = 0;
    Index matrices = 0; // ids given out
    std::vector<double> xw, piw, rw, dw, cw;

    // The positions that the library gives for its last factorization, checked: they are used as
    // indices. A flagged column and its row are those of the orders at its position.
    struct Positions {
        std::span<const Index> row;    // of position k
        std::span<const Index> column; // of position k
        std::vector<Index> place;      // of a column: its position
        std::vector<Index> flagged;    // positions
        Index smallest = -1;           // the column of the smallest diagonal, -1 if none
#ifdef HVEN_TESTING
        testing::BasisFactorSeam::Positions altered; // holds what a test has put in their place
#endif
    };
    // B compressed by columns.
    struct Columns {
        std::vector<Index> start{0};
        std::vector<Index> row;
        std::vector<double> value;
        [[nodiscard]] cert::SparseColumns view() const {
            return {static_cast<Index>(start.size()) - 1, start, row, value};
        }
    };

    // Members only to keep their storage. The function that uses one writes all of it before it
    // reads any, and nothing is in them between two calls.
    struct Work {
        std::vector<Index> order;  // slack_first()
        std::vector<Index> before; // tracked()
        std::vector<Index> old_position;
        std::vector<char> seen;       // check_labels()
        std::vector<Index> column_of; // reset()
        Positions positions;          // of the factorization that was made last
        std::vector<Index> inverse;   // read_positions()
        std::vector<double> row_sum;  // compute_norms()
        std::vector<double> column;   // replace()
        lusol::LSolvedColumn spike;
        std::vector<double> v, x, xi, e; // inverse_norm()
        Nucleus nucleus;                 // read_bound()
        std::vector<Index> place;
        std::vector<double> y, z;
        cert::InverseRows reading;
        Columns basis; // follow_exchange()
        std::vector<Index> entering_row;
        std::vector<double> entering_value;
        std::vector<double> forward, transposed, image, rhs;

        // Where asserts are on, and in the seam tests, a value that was left shows itself.
        void spoil() {
#if defined(HVEN_TESTING) || !defined(NDEBUG)
            const auto numbers = [](auto &...v) {
                (std::fill(v.begin(), v.end(), std::numeric_limits<double>::quiet_NaN()), ...);
            };
            const auto indices = [](auto &...v) {
                (std::fill(v.begin(), v.end(), std::numeric_limits<Index>::min() / 16), ...);
            };
            numbers(row_sum, column, v, x, xi, e, y, z, entering_value, forward, transposed, image,
                    rhs, nucleus.value, nucleus.coupling, basis.value);
            indices(order, before, old_position, column_of, inverse, place, entering_row,
                    positions.place, positions.flagged, nucleus.rows, nucleus.positions,
                    nucleus.start, nucleus.row, basis.start, basis.row);
            std::fill(seen.begin(), seen.end(), char{1});
#endif
        }
    } tmp;

    [[nodiscard]] Index m() const { return a.rows; }

    // ---- the kernel's own B ----------------------------------------------------------------

    // f(row, value) for each entry of the column named by `label`.
    template <class F> void for_column(Index label, F &&f) const {
        for_column(a, label, std::forward<F>(f));
    }
    template <class F> static void for_column(const MatrixView &a, Index label, F &&f) {
        if (label >= a.cols) {
            f(label - a.cols, -1.0);
            return;
        }
        const auto j = static_cast<std::size_t>(label);
        for (Index t = a.col_start[j]; t < a.col_start[j + 1]; ++t) {
            f(a.row_index[static_cast<std::size_t>(t)], a.values[static_cast<std::size_t>(t)]);
        }
    }

    // r := rhs - B x, or rhs - B' x.
    void residual(Side side, std::span<const double> rhs, std::span<const double> x,
                  std::vector<double> &r) const {
        r.assign(rhs.begin(), rhs.end());
        for (std::size_t k = 0; k < lab.size(); ++k) {
            if (side == Side::kForward) {
                const double xk = x[k];
                for_column(lab[k], [&](Index i, double v) {
                    double &ri = r[static_cast<std::size_t>(i)];
                    ri = std::fma(-v, xk, ri);
                });
            } else {
                double s = r[k];
                for_column(lab[k], [&](Index i, double v) {
                    s = std::fma(-v, x[static_cast<std::size_t>(i)], s);
                });
                r[k] = s;
            }
        }
    }

    void compute_norms() {
        if (norms_valid) {
            return;
        }
        std::vector<double> &row_sum = tmp.row_sum;
        row_sum.assign(lab.size(), 0.0);
        b_one = 0.0;
        for (const Index label : lab) {
            double s = 0.0;
            for_column(label, [&](Index i, double v) {
                row_sum[static_cast<std::size_t>(i)] += std::abs(v);
                s += std::abs(v);
            });
            b_one = std::max(b_one, s);
        }
        b_inf = row_sum.empty() ? 0.0 : *std::max_element(row_sum.begin(), row_sum.end());
        norms_valid = true;
    }

    // ---- maps ------------------------------------------------------------------------------

    // In tmp.order.
    const std::vector<Index> &slack_first() {
        std::vector<Index> &order = tmp.order;
        order.clear();
        order.reserve(lab.size());
        for (const Index l : lab) {
            if (l >= a.cols) {
                order.push_back(l);
            }
        }
        std::sort(order.begin(), order.end());
        for (const Index l : lab) {
            if (l < a.cols) {
                order.push_back(l);
            }
        }
        return order;
    }

    [[nodiscard]] MatrixFacts &facts() { return *this; }
    // The label set (already the new one) or the data have changed. `known` is what was proved
    // about the new basis before. The slack basis needs no reading: -I has sigma_min = 1 and an
    // inverse of squared norm m.
    void basis_changed(const CertifiedBound &known = {}) {
        const bool had = bound.defined();
        facts() = MatrixFacts{};
        id = ++matrices;
        bound = known;
        if (std::all_of(lab.begin(), lab.end(), [&](Index l) { return l >= a.cols; })) {
            const auto size = static_cast<double>(m());
            bound = {BoundSource::kSlackBasis, 0, 0, 1.0, size, size};
        }
        bound_lost = had && !bound.defined();
    }

    // What follow_exchange() found, if that exchange is the one being made.
    [[nodiscard]] CertifiedBound followed_bound(Index leaving, Index entering) const {
        return followed.from == id && followed.leaving == leaving && followed.entering == entering
                   ? followed.bound
                   : CertifiedBound{};
    }

    // ---- the two LU objects ----------------------------------------------------------------

    static void set_tolerances(lusol::Factorization &f, double theta) {
        lusol::Options o = f.options();
        o.singularity_tolerance = theta;
        o.relative_singularity_tolerance = theta;
        f.set_options(o);
    }

    // False if one of them is out of range, or an order does not name each one once.
    bool read_positions(const lusol::Factorization &f, Index rows, Index cols, Positions &out) {
        out.row = f.row_order();
        out.column = f.column_order();
        out.smallest = f.statistics().min_diagonal_column;
#ifdef HVEN_TESTING
        using Seam = testing::BasisFactorSeam;
        const bool alters = static_cast<bool>(Seam::on_positions);
        if (alters) {
            Seam::Positions &seen = out.altered;
            seen = {f.options().keep_factors ? Seam::Object::kWorking : Seam::Object::kRank,
                    {out.row.begin(), out.row.end()},
                    {out.column.begin(), out.column.end()},
                    {},
                    out.smallest};
            for (const lusol::Singularity &s : f.singularities()) {
                seen.flagged.push_back(s.position);
            }
            Seam::on_positions(seen);
            out.row = seen.row;
            out.column = seen.column;
            out.smallest = seen.smallest;
        }
#endif
        out.flagged.clear();
        if (static_cast<Index>(out.row.size()) != rows ||
            static_cast<Index>(out.column.size()) != cols || out.smallest >= cols ||
            !invert(out.row, tmp.inverse) || !invert(out.column, out.place)) {
            return false;
        }
        for (const lusol::Singularity &s : f.singularities()) { // it reads the orders
            out.flagged.push_back(s.position);
        }
#ifdef HVEN_TESTING
        if (alters) {
            out.flagged = out.altered.flagged;
        }
#endif
        const Index positions = std::max(rows, cols);
        return std::all_of(out.flagged.begin(), out.flagged.end(),
                           [&](Index k) { return k >= 0 && k < positions; });
    }

    // One factorization of the current basis on `f`, in the order `order`; `flags` and `jumin`
    // are translated with that order, the map of the factorization that produced them.
    Factored run_library(lusol::Factorization &f, [[maybe_unused]] int seam_entry,
                         const std::vector<Index> &order, std::vector<Removal> &flags,
                         SmallestDiagonal &jumin) {
        flags.clear();
        jumin = SmallestDiagonal{};
        try {
#ifdef HVEN_TESTING
            using Seam = testing::BasisFactorSeam;
            if (Seam::on_factorize) {
                const lusol::Options &o = f.options();
                const Seam::Request request{&f == &work ? Seam::Object::kWorking
                                                        : Seam::Object::kRank,
                                            seam_entry,
                                            static_cast<int>(o.pivoting),
                                            o.factor_tolerance,
                                            o.singularity_tolerance,
                                            o.keep_factors};
                if (auto answer = Seam::on_factorize(request)) {
                    flags = std::move(answer->flags);
                    switch (answer->status) {
                    case Seam::Status::kSingular:
                        return Factored::kSingular;
                    case Seam::Status::kNonFinite:
                        return Factored::kNonfinite;
                    case Seam::Status::kOutOfStorage:
                        return Factored::kOutOfStorage;
                    case Seam::Status::kNonFiniteInput:
                    case Seam::Status::kNoDiagonalPivot:
                        contract_violation();
                        return Factored::kContractViolation;
                    }
                }
            }
#endif
            const lusol::CscView<Index> view{a.rows, a.cols, a.col_start, a.row_index, a.values};
            const lusol::ColumnSelection<Index> selection{order, -1.0};
#ifdef HVEN_TESTING
            if (Seam::before_factorization) {
                Seam::before_factorization(f);
            }
#endif
            const lusol::FactorStatus status = f.factorize(view, selection);
            const auto label = [&](Index column) {
                return order[static_cast<std::size_t>(column)];
            };
            switch (status) {
            case lusol::FactorStatus::kOk:
            case lusol::FactorStatus::kSingular: {
                Positions &at = tmp.positions;
                if (!read_positions(f, m(), m(), at)) {
                    contract_violation();
                    return Factored::kContractViolation;
                }
                if (status == lusol::FactorStatus::kSingular) {
                    for (const Index k : at.flagged) {
                        flags.push_back({label(at.column[static_cast<std::size_t>(k)]),
                                         at.row[static_cast<std::size_t>(k)]});
                    }
                    return Factored::kSingular;
                }
                if (at.smallest >= 0) {
                    const Index k = at.place[static_cast<std::size_t>(at.smallest)];
                    jumin = {label(at.smallest), at.row[static_cast<std::size_t>(k)]};
                }
                return Factored::kOk;
            }
            case lusol::FactorStatus::kNonFiniteFactors:
                return Factored::kNonfinite;
            case lusol::FactorStatus::kOutOfStorage:
                return Factored::kOutOfStorage;
            case lusol::FactorStatus::kNonFiniteInput:
            case lusol::FactorStatus::kNoDiagonalPivot:
                contract_violation();
                return Factored::kContractViolation;
            }
            contract_violation();
            return Factored::kContractViolation;
        } catch (const std::logic_error &) { // the library's misuse signals
            contract_violation();
            return Factored::kContractViolation;
        } catch (const std::runtime_error &) {
            return Factored::kInternalError;
        }
        // std::bad_alloc propagates: the labels are unchanged and `usable` is already false.
    }

    Factored factor_working(int e, double theta, std::vector<Removal> &flags) {
        usable = false;
        const LadderEntry step = ladder(e);
        lusol::Options o = work.options();
        const lusol::Options defaults = o;
        o.pivoting = step.pivoting;
        o.factor_tolerance = step.tolerance;
        o.singularity_tolerance = theta;
        o.relative_singularity_tolerance = theta;
        work.set_options(o);
        const std::vector<Index> &order = slack_first();
        ++count.working_factorizations;
        SmallestDiagonal jumin;
        Factored result = Factored::kOk;
        try {
            result = run_library(work, e, order, flags, jumin);
        } catch (...) {
            work.set_options(defaults);
            throw;
        }
        work.set_options(defaults); // an update reads the tolerances
        lab.swap(tmp.order);        // `order` is not read any more
        for (std::size_t k = 0; k < lab.size(); ++k) {
            pos[static_cast<std::size_t>(lab[k])] = static_cast<Index>(k);
        }
        entry = e;
        theta_work = theta;
        update_count = 0;
        factored = factored || result == Factored::kOk || result == Factored::kSingular;
        if (result == Factored::kOk) {
            work_jumin = jumin;
            work_jumin_valid = jumin.label >= 0;
        }
        return result;
    }

    // A rank-revealing factorization of the current basis. Sets the latch unless it flags.
    Factored factor_rank(double theta, std::vector<Removal> &flags) {
        set_tolerances(rank, theta);
        ++count.rank_factorizations;
        SmallestDiagonal jumin;
        const Factored result = run_library(rank, 0, slack_first(), flags, jumin);
        if (result == Factored::kOk || result == Factored::kNonfinite) {
            const bool answered = result == Factored::kOk;
            count.br_nonfinite += answered ? 0 : 1;
            latch = LatchRecord{true,
                                answered ? LatchRecord::Outcome::kNothingFlagged
                                         : LatchRecord::Outcome::kInconclusive,
                                jumin.label, jumin.row, theta};
        }
        return result;
    }

    PivotSelection select_pivots(const MatrixView &w, const std::span<const Index> *columns) {
        set_tolerances(rank, opt.tol.singularity);
        ++count.rank_factorizations;
        PivotSelection out;
        const auto status = [&]() -> Factored {
            try {
#ifdef HVEN_TESTING
                using Seam = testing::BasisFactorSeam;
                if (Seam::on_select) {
                    if (const auto answer = Seam::on_select()) {
                        return *answer == Seam::Status::kNonFinite ? Factored::kNonfinite
                                                                   : Factored::kOutOfStorage;
                    }
                }
                if (Seam::before_factorization) {
                    Seam::before_factorization(rank);
                }
#endif
                const lusol::CscView<Index> view{w.rows, w.cols, w.col_start, w.row_index,
                                                 w.values};
                switch (columns == nullptr
                            ? rank.factorize(view)
                            : rank.factorize(view, lusol::ColumnSelection<Index>{*columns, -1.0})) {
                case lusol::FactorStatus::kOk:
                    return Factored::kOk;
                case lusol::FactorStatus::kSingular:
                    return Factored::kSingular;
                case lusol::FactorStatus::kNonFiniteFactors:
                    return Factored::kNonfinite;
                case lusol::FactorStatus::kOutOfStorage:
                    return Factored::kOutOfStorage;
                case lusol::FactorStatus::kNonFiniteInput:
                case lusol::FactorStatus::kNoDiagonalPivot:
                    break;
                }
                contract_violation();
                return Factored::kContractViolation;
            } catch (const std::logic_error &) {
                contract_violation();
                return Factored::kContractViolation;
            } catch (const std::runtime_error &) {
                return Factored::kInternalError;
            }
        }();
        if (status == Factored::kNonfinite) {
            ++count.br_nonfinite;
            out.inconclusive = true;
            return out;
        }
        if (reason_of(status) != BasisReason::kNone) {
            out.reason = this->status(reason_of(status)).reason;
            return out;
        }
        Positions &at = tmp.positions;
        const Index cols = columns == nullptr ? w.cols : static_cast<Index>(columns->size());
        if (!read_positions(rank, w.rows, cols, at)) {
            contract_violation();
            out.reason = this->status(BasisReason::kLuContractViolation).reason;
            return out;
        }
        const std::span<const Index> p = at.row;
        const std::span<const Index> q = at.column;
        std::vector<char> bad(std::max(p.size(), q.size()), 0);
        for (const Index k : at.flagged) {
            bad[static_cast<std::size_t>(k)] = 1;
        }
        for (std::size_t k = 0; k < p.size(); ++k) {
            if (k >= q.size()) {
                out.rows_left.push_back(p[k]);
            } else if (bad[k] != 0) {
                out.deficient.push_back({p[k], q[k]});
            } else {
                out.pivoted.push_back({p[k], q[k]});
            }
        }
        return out;
    }

    // ---- outcomes --------------------------------------------------------------------------

    BasisOutcome status(BasisReason reason) {
        switch (reason) {
        case BasisReason::kLuLadderExhausted:
            ++count.lu_ladder_exhausted;
            break;
        case BasisReason::kLuNonfiniteFactors:
            ++count.lu_nonfinite_factors;
            break;
        case BasisReason::kNonfiniteSolve:
            ++count.nonfinite_solve;
            break;
        case BasisReason::kSolveResidual:
            ++count.solve_residual;
            break;
        case BasisReason::kLuOutOfStorage:
            ++count.lu_out_of_storage;
            break;
        case BasisReason::kLuInternalError:
            ++count.lu_internal_error;
            break;
        case BasisReason::kLuContractViolation:
            ++count.lu_contract_violation;
            break;
        case BasisReason::kRepairNoEvidence:
            ++count.repair_no_evidence;
            break;
        case BasisReason::kLuNonfiniteSpike:
            ++count.lu_nonfinite_spike;
            break;
        case BasisReason::kRowResidual:
            ++count.row_residual;
            break;
        case BasisReason::kTerminalResidual:
            ++count.terminal_residual;
            break;
        case BasisReason::kRepairNsCap:
            ++count.repair_ns_cap;
            break;
        case BasisReason::kRepairBarred:
            ++count.repair_barred;
            break;
        case BasisReason::kNone:
            break;
        }
        BasisOutcome out;
        out.event = BasisEvent::kStatus;
        out.reason = reason;
        return out;
    }

    BasisOutcome repair(RepairCause cause, std::vector<Removal> removal) {
        usable = false;
        BasisOutcome out;
        out.event = BasisEvent::kRepair;
        out.cause = cause;
        out.removal = std::move(removal);
        return out;
    }

    // The column a repair removes when nothing was flagged: the rank-revealing factorization's
    // smallest diagonal, or, when that factorization overflowed, the working one's.
    BasisOutcome remove_smallest_diagonal(RepairCause cause) {
        usable = false;
        SmallestDiagonal d;
        if (latch.set && latch.outcome == LatchRecord::Outcome::kNothingFlagged) {
            d = {latch.jumin_label, latch.jumin_row};
        } else if (work_jumin_valid) {
            d = work_jumin;
            ++count.repair_fallback_working_jumin;
        }
        if (d.label < 0) {
            return status(BasisReason::kRepairNoEvidence);
        }
        count.repair_ladder_exhausted += cause == RepairCause::kLadderExhausted ? 1 : 0;
        count.repair_nonfinite_removed += cause == RepairCause::kNonfiniteRecheck ? 1 : 0;
        return repair(cause, {{d.label, d.row}});
    }

    // Runs the rank-revealing factorization a trigger asks for, or reuses the latch record.
    // Returns true when `out` ends the event (flags or a status); false: nothing flagged.
    bool latched_rank_reading(BasisOutcome &out) {
        if (latch.set) {
            ++count.br_latch_reused;
            return false;
        }
        std::vector<Removal> flags;
        const Factored f = factor_rank(opt.tol.singularity, flags);
        if (f == Factored::kSingular) {
            evidence = RankEvidence::kRefuted;
            out = repair(RepairCause::kFlagged, std::move(flags));
            return true;
        }
        if (reason_of(f) != BasisReason::kNone) {
            usable = false;
            out = status(reason_of(f));
            return true;
        }
        return false;
    }

    // A singular working factorization outside a repair: partial pivoting does not reveal rank,
    // so the rank-revealing factorization's flags are preferred when it has any.
    BasisOutcome singular_outside(std::vector<Removal> flags) {
        evidence = RankEvidence::kRefuted;
        if (latch.set) {
            ++count.br_latch_reused;
            return repair(RepairCause::kSingular, std::move(flags));
        }
        std::vector<Removal> rank_flags;
        const Factored f = factor_rank(opt.tol.singularity, rank_flags);
        if (reason_of(f) != BasisReason::kNone) {
            return status(reason_of(f));
        }
        return repair(RepairCause::kSingular,
                      f == Factored::kSingular ? std::move(rank_flags) : std::move(flags));
    }

    // ---- solves ----------------------------------------------------------------------------

    // One solve with the working factors. False: a non-finite output.
    bool raw_solve(Side side, std::span<const double> rhs, std::span<double> out) {
        ++count.solves;
        return library_solve(side, rhs, out);
    }

    bool library_solve(Side side, std::span<const double> rhs, std::span<double> out) {
        if (side == Side::kForward) {
            (void)work.solve(rhs, out);
        } else {
            (void)work.solve_transpose(rhs, out);
        }
#ifdef HVEN_TESTING
        using Seam = testing::BasisFactorSeam;
        if (Seam::on_solve) {
            Seam::on_solve(side == Side::kForward ? Seam::Solve::kForward : Seam::Solve::kTranspose,
                           out);
        }
#endif
        return all_finite(out);
    }

    // A solve, its residual test, and one step of iterative refinement if that fails.
    Attempt attempt(const PendingSolve &s) {
        if (!raw_solve(s.side, s.rhs, s.out)) {
            return Attempt::kNonfinite;
        }
        compute_norms();
        const double norm_b = s.side == Side::kForward ? b_inf : b_one;
        const double norm_rhs = norm_inf(s.rhs);
        const auto passes = [&] {
            residual(s.side, s.rhs, s.out, rw);
            return residual_passes(rw, opt.tol.solve_residual, norm_b, norm_inf(s.out), norm_rhs);
        };
        if (passes()) {
            return Attempt::kPass;
        }
        if (!all_finite(rw)) {
            return Attempt::kFail;
        }
        ++count.refinements;
        dw.resize(lab.size());
        if (!raw_solve(s.side, rw, dw)) {
            return Attempt::kNonfinite;
        }
        for (std::size_t k = 0; k < dw.size(); ++k) {
            s.out[k] += dw[k];
        }
        if (!all_finite(s.out)) {
            return Attempt::kNonfinite;
        }
        return passes() ? Attempt::kPass : Attempt::kFail;
    }

    // ---- the input of a certified reading --------------------------------------------------

    // `place` is work space.
    void nucleus(Nucleus &out, std::vector<Index> &place) const {
        for (std::vector<Index> *v : {&out.rows, &out.positions, &out.start, &out.row}) {
            v->clear();
        }
        out.value.clear();
        out.coupling.clear();
        out.slacks = 0;
        place.assign(lab.size(), 0); // row -> nucleus row, -1 where a slack is basic
        for (const Index l : lab) {
            if (l >= a.cols) {
                place[static_cast<std::size_t>(l - a.cols)] = -1;
                ++out.slacks;
            }
        }
        for (std::size_t i = 0; i < place.size(); ++i) {
            if (place[i] == 0) {
                place[i] = static_cast<Index>(out.rows.size());
                out.rows.push_back(static_cast<Index>(i));
            }
        }
        out.start.push_back(0);
        for (std::size_t k = 0; k < lab.size(); ++k) {
            if (lab[k] >= a.cols) {
                continue;
            }
            out.positions.push_back(static_cast<Index>(k));
            for_column(lab[k], [&](Index i, double v) {
                const Index r = place[static_cast<std::size_t>(i)];
                if (r < 0) {
                    out.coupling.push_back(v);
                } else {
                    out.row.push_back(r);
                    out.value.push_back(v);
                }
            });
            out.start.push_back(static_cast<Index>(out.row.size()));
        }
    }

    bool bound_solve(Side side, std::span<const double> rhs, std::span<double> out) {
        ++count.reading_solves;
        return library_solve(side, rhs, out);
    }

    bool reading_solve(Index position, std::span<double> y) {
        if (!usable) {
            contract_violation();
            ++count.lu_contract_violation;
            return false;
        }
        cw.assign(lab.size(), 0.0);
        cw[static_cast<std::size_t>(position)] = 1.0;
        return bound_solve(Side::kTranspose, cw, y);
    }

    [[nodiscard]] Index other_solves() const { return count.solves + count.solves_saved; }
    [[nodiscard]] bool affordable(Index solves) const {
        const auto read = static_cast<double>(count.reading_solves - reading_solves_before);
        const auto others = static_cast<double>(other_solves() - solves_before);
        return opt.certify_always || read + static_cast<double>(solves) <=
                                         std::fma(opt.reading_fraction, others,
                                                  static_cast<double>(opt.reading_allowance));
    }

    // ---- certified bounds ------------------------------------------------------------------
    // The arithmetic is in basis_certificate.h; here are only its input and what becomes of it.

    void columns_of(const MatrixView &matrix, Columns &out) const {
        out.start.assign(1, 0);
        out.row.clear();
        out.value.clear();
        for (const Index l : lab) {
            for_column(matrix, l, [&](Index i, double v) {
                out.row.push_back(i);
                out.value.push_back(v);
            });
            out.start.push_back(static_cast<Index>(out.row.size()));
        }
    }

    BoundReading read_bound() {
        if (!usable) {
            contract_violation();
            ++count.lu_contract_violation;
            return BoundReading::kSkipped;
        }
        const Index k = std::count_if(lab.begin(), lab.end(), [&](Index l) { return l < a.cols; });
        const bool fresh = update_count == 0;
        if (k == 0 || bound.source == BoundSource::kReading || (fresh && read_entry == entry)) {
            return BoundReading::kSkipped;
        }
        if (!affordable(k)) {
            ++count.readings_unaffordable;
            return BoundReading::kSkipped;
        }
        read_entry = fresh ? entry : read_entry;
        // What the bound has lost so far stays lost, whether or not the reading helps.
        bound.phi_estimate = bound.phi_hi;
        bound_lost = false;
#ifdef HVEN_TESTING
        if (testing::BasisFactorSeam::refutes && testing::BasisFactorSeam::refutes()) {
            ++count.readings_refuted;
            return BoundReading::kRefuted;
        }
#endif
        nucleus(tmp.nucleus, tmp.place);
        const Nucleus &n = tmp.nucleus;
        cert::InverseRows &rows = tmp.reading;
        rows.restart({k, n.start, n.row, n.value});
        std::vector<double> &y = tmp.y;
        std::vector<double> &z = tmp.z;
        y.assign(lab.size(), 0.0);
        z.assign(n.rows.size(), 0.0);
        for (const Index position : n.positions) {
            const bool solved = reading_solve(position, y);
            std::transform(n.rows.begin(), n.rows.end(), z.begin(),
                           [&](Index i) { return y[static_cast<std::size_t>(i)]; });
            if (!solved || !rows.add_row(z)) {
                ++count.readings_unresolved;
                return BoundReading::kUnresolved;
            }
            if (rows.sigma_up() < opt.tol.refuted) { // the rest cannot change that
                ++count.readings_refuted;
                return BoundReading::kRefuted;
            }
        }
        const cert::InverseBound b = cert::basis_bound(rows.finish(), k, n.coupling, n.slacks);
        if (!b.defined) {
            ++count.readings_unresolved;
            return BoundReading::kUnresolved;
        }
        ++count.certified_readings;
        if (b.sigma_lo > bound.sigma_lo) {
            bound = {
                BoundSource::kReading, count.certified_readings, 0, b.sigma_lo, b.phi_hi, b.phi_hi};
        }
        return BoundReading::kBound;
    }

    void follow_exchange(Index leaving, Index entering, std::span<const double> column,
                         std::span<const double> row) {
        followed = {id, leaving, entering, {}};
        if (!bound.defined() || !usable) {
            return;
        }
        if (!affordable(1 + (column.empty() ? 1 : 0) + (row.empty() ? 1 : 0))) {
            ++count.bounds_unaffordable;
            return;
        }
        const Index position = pos[static_cast<std::size_t>(leaving)];
        std::vector<Index> &a_row = tmp.entering_row;
        std::vector<double> &a_value = tmp.entering_value;
        a_row.clear();
        a_value.clear();
        for_column(entering, [&](Index i, double v) {
            a_row.push_back(i);
            a_value.push_back(v);
        });
        std::vector<double> &x = tmp.forward;
        std::vector<double> &z = tmp.transposed;
        std::vector<double> &u = tmp.image;
        x.assign(column.begin(), column.end());
        z.assign(row.begin(), row.end());
        u.assign(lab.size(), 0.0);
        bool ok = true;
        if (column.empty()) {
            std::vector<double> &rhs = tmp.rhs;
            rhs.assign(lab.size(), 0.0);
            for (std::size_t t = 0; t < a_row.size(); ++t) {
                rhs[static_cast<std::size_t>(a_row[t])] = a_value[t];
            }
            x.resize(lab.size());
            ok = bound_solve(Side::kForward, rhs, x);
        }
        if (ok && row.empty()) {
            z.resize(lab.size());
            ok = reading_solve(position, z);
        }
        ok = ok && all_finite(x) && all_finite(z) && bound_solve(Side::kForward, z, u);
        if (ok) {
            columns_of(a, tmp.basis);
            const cert::ExchangedBound next =
                cert::exchanged_bound(tmp.basis.view(), bound.phi_hi, bound.phi_estimate,
                                      {position, a_row, a_value, x, z, u});
            if (next.bound.defined) {
                followed.bound = {BoundSource::kExchange, bound.reading,     bound.steps + 1,
                                  next.bound.sigma_lo,    next.bound.phi_hi, next.estimate};
            }
        }
        ++(followed.bound.defined() ? count.bounds_followed : count.bounds_lost);
    }

    [[nodiscard]] bool bound_reading_due() const {
        if (bound_lost) {
            return true;
        }
        if (!bound.defined()) {
            return false;
        }
        const double estimate = bound.phi_estimate;
        return !is_finite(estimate) || !(estimate > 0.0) || bound.phi_hi - estimate > estimate;
    }

    static Data copy(const MatrixView &from) {
        const Index entries = from.col_start.back();
        return {from.rows,
                from.cols,
                {from.col_start.begin(), from.col_start.end()},
                {from.row_index.begin(), from.row_index.begin() + entries},
                {from.values.begin(), from.values.begin() + entries}};
    }

    bool carry_bound() {
        const Prior old = std::exchange(prior, {});
        if (!old.bound.defined() || old.data.rows != a.rows || old.data.cols != a.cols ||
            std::any_of(old.labels.begin(), old.labels.end(),
                        [&](Index l) { return pos[static_cast<std::size_t>(l)] < 0; })) {
            return false;
        }
        // The rescaling of a row shows in its largest entry; a wrong guess only loses the bound.
        std::vector<double> before(lab.size(), 0.0);
        std::vector<double> after(lab.size(), 0.0);
        for (const Index l : lab) {
            if (l < a.cols) {
                const auto larger = [](std::vector<double> &big) {
                    return [&big](Index i, double v) {
                        double &b = big[static_cast<std::size_t>(i)];
                        b = std::max(b, std::abs(v));
                    };
                };
                for_column(old.data.view(), l, larger(before));
                for_column(a, l, larger(after));
            }
        }
        std::vector<int> row_exponent(lab.size(), 0);
        for (std::size_t i = 0; i < lab.size(); ++i) {
            const double ratio = after[i] / before[i];
            if (before[i] > 0.0 && ratio > 0.0 && is_finite(ratio)) {
                row_exponent[i] = std::ilogb(ratio * 1.4142135623730951); // the nearest one
            }
        }
        // A slack column is -e_i in both bases, whatever the scale of its row.
        std::vector<int> column_exponent(lab.size(), 0);
        for (std::size_t k = 0; k < lab.size(); ++k) {
            if (lab[k] >= a.cols) {
                column_exponent[k] = -row_exponent[static_cast<std::size_t>(lab[k] - a.cols)];
            }
        }
        Columns from;
        Columns to;
        columns_of(old.data.view(), from);
        columns_of(a, to);
        const cert::InverseBound next =
            cert::carried_bound({true, old.bound.sigma_lo, old.bound.phi_hi}, from.view(),
                                to.view(), row_exponent, column_exponent);
        if (!next.defined) {
            return false;
        }
        ++count.bounds_carried;
        if (next.sigma_lo > bound.sigma_lo) {
            bound = {BoundSource::kNewData, old.bound.reading, old.bound.steps + 1,
                     next.sigma_lo,         next.phi_hi,       next.phi_hi};
        }
        return true;
    }

    // A decision's solve overflowed on fresh factors: refactorizing would repeat it bit for bit.
    BasisOutcome nonfinite_decision() {
        BasisOutcome out;
        if (latched_rank_reading(out)) {
            return out;
        }
        return status(BasisReason::kNonfiniteSolve);
    }

    BasisOutcome read_refuted() {
        usable = false;
        BasisOutcome out;
        if (!latched_rank_reading(out)) {
            out = remove_smallest_diagonal(RepairCause::kRefuted);
        }
        evidence = RankEvidence::kRefuted;
        return out;
    }

    BasisOutcome accept_slack_basis(const Recomputation &data) {
        if (std::any_of(lab.begin(), lab.end(), [&](Index l) { return l < a.cols; })) {
            contract_violation();
            return status(BasisReason::kLuContractViolation);
        }
        std::vector<Removal> flags;
        const Factored f = factor_working(1, opt.tol.singularity, flags);
        double norm_x = 0.0;
        double norm_pi = 0.0;
        if (f == Factored::kOk) {
            const Attempt s = stability(data, norm_x, norm_pi);
            if (s == Attempt::kPass) {
                ref = {true, norm_x, norm_pi};
                sigma_ind = 1.0;
                kappa_ind = 1.0;
                evidence = RankEvidence::kIndicated;
                accepted_entries |= entry_bit(entry);
                usable = true;
                return {};
            }
            if (s == Attempt::kNonfinite) {
                return status(BasisReason::kNonfiniteSolve);
            }
        }
        if (reason_of(f) != BasisReason::kNone) {
            return status(reason_of(f));
        }
        contract_violation(); // -I has no elimination: nothing can flag, overflow or be unstable
        return status(BasisReason::kLuContractViolation);
    }

    // ---- the inverse-norm estimate ---------------------------------------------------------

    // Hager's method with Higham's modifications for ||B^-1||_1 (Higham, Accuracy and Stability
    // of Numerical Algorithms, 2nd ed., Algorithm 15.4): at most 11 solves. False if any value it
    // forms is non-finite; a partial estimate is never used.
    bool inverse_norm(double &gamma) {
        const std::size_t n = lab.size();
        std::vector<double> &v = tmp.v;
        std::vector<double> &x = tmp.x;
        std::vector<double> &xi = tmp.xi;
        std::vector<double> &e = tmp.e;
        v.assign(n, 0.0);
        x.assign(n, 1.0 / static_cast<double>(n));
        xi.assign(n, 0.0);
        e.assign(n, 0.0);
        const auto sum_ok = [](std::span<const double> w, double &s) {
            s = norm_one(w);
            return is_finite(s);
        };
        if (!raw_solve(Side::kForward, x, v) || !sum_ok(v, gamma)) {
            return false;
        }
        if (n == 1) {
            return true;
        }
        const auto sign = [](double t) { return t >= 0.0 ? 1.0 : -1.0; };
        std::transform(v.begin(), v.end(), xi.begin(), sign);
        if (!raw_solve(Side::kTranspose, xi, x)) {
            return false;
        }
        const auto largest = [&] {
            std::size_t j = 0;
            for (std::size_t i = 1; i < n; ++i) {
                if (std::abs(x[i]) > std::abs(x[j])) {
                    j = i;
                }
            }
            return j;
        };
        for (int k = 2; k <= 5; ++k) {
            const std::size_t j = largest();
            std::fill(e.begin(), e.end(), 0.0);
            e[j] = 1.0;
            if (!raw_solve(Side::kForward, e, v)) {
                return false;
            }
            const double previous = gamma;
            double now = 0.0;
            if (!sum_ok(v, now)) {
                return false;
            }
            // The estimate never decreases (LAPACK keeps the larger as well).
            gamma = std::max(previous, now);
            bool same_sign = true;
            for (std::size_t i = 0; i < n; ++i) {
                same_sign = same_sign && sign(v[i]) == xi[i];
            }
            if (same_sign || now <= previous) {
                break;
            }
            std::transform(v.begin(), v.end(), xi.begin(), sign);
            if (!raw_solve(Side::kTranspose, xi, x)) {
                return false;
            }
            if (std::abs(x[j]) == std::abs(x[largest()])) {
                break;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            const double t = 1.0 + static_cast<double>(i) / static_cast<double>(n - 1);
            e[i] = i % 2 == 0 ? t : -t;
        }
        double s = 0.0;
        if (!raw_solve(Side::kForward, e, v) || !sum_ok(v, s)) {
            return false;
        }
        const double alternative = 2.0 * (s / (3.0 * static_cast<double>(n)));
        gamma = std::max(gamma, alternative);
        return is_finite(gamma);
    }

    // ---- the evaluation of a fresh factorization -------------------------------------------

    void read_statistics() {
        const lusol::Statistics s = work.statistics();
        l_max = s.l_max;
        kappa_defined = s.min_diagonal_column >= 0;
        kappa_u = kappa_defined ? std::max(s.a_max, s.u_max) / s.u_diagonal_min : 0.0;
    }

    // The stability test: finite statistics, bounded element growth, and small backward errors
    // of the two recomputations. Growth of x_B or pi is not instability and is not read here.
    Attempt stability(const Recomputation &data, double &norm_x, double &norm_pi) {
        const lusol::Statistics s = work.statistics();
        const std::array<double, 7> stats{s.a_max,          s.ak_max,         s.growth, s.l_max,
                                          s.u_diagonal_max, s.u_diagonal_min, s.u_max};
        assert(all_finite(stats) && "a non-finite factorization is a status of its own");
        read_statistics();
        if (!all_finite(stats) || !(s.growth <= opt.tol.element_growth)) {
            return Attempt::kFail;
        }
        gather_costs(data);
        xw.resize(lab.size());
        piw.resize(lab.size());
        if (!raw_solve(Side::kForward, data.rhs, xw) || !raw_solve(Side::kTranspose, cw, piw)) {
            return Attempt::kNonfinite;
        }
        norm_x = norm_inf(xw);
        norm_pi = norm_inf(piw);
        compute_norms();
        residual(Side::kForward, data.rhs, xw, rw);
        if (!residual_passes(rw, opt.tol.backward_error, b_inf, norm_x, norm_inf(data.rhs))) {
            return Attempt::kFail;
        }
        residual(Side::kTranspose, cw, piw, rw);
        return residual_passes(rw, opt.tol.backward_error, b_one, norm_pi, norm_inf(cw))
                   ? Attempt::kPass
                   : Attempt::kFail;
    }

    void gather_costs(const Recomputation &data) {
        cw.resize(lab.size());
        for (std::size_t k = 0; k < lab.size(); ++k) {
            cw[k] = data.cost[static_cast<std::size_t>(lab[k])];
        }
    }

    // The factorization passed the stability test: the growth and condition triggers, the
    // estimate, at most one rank-revealing factorization, and the reference norms.
    BasisOutcome accept(const Recomputation &data, double norm_x, double norm_pi) {
        if (!ref.set) {
            ref = {true, norm_inf(data.rhs), norm_inf(cw)};
        }
        const bool grew = !(norm_x <= opt.tol.growth * std::max(1.0, ref.x)) ||
                          !(norm_pi <= opt.tol.growth * std::max(1.0, ref.pi));
        const bool ill = kappa_defined && !(kappa_u <= opt.tol.condition);
        double gamma = 0.0;
        const bool estimated = inverse_norm(gamma);
        if (grew || ill || !estimated) {
            BasisOutcome out;
            if (latched_rank_reading(out)) {
                return out;
            }
        }
        sigma_ind = estimated ? 1.0 / gamma : 0.0;
        kappa_ind = estimated ? b_one * gamma : kInf;
        ref = {true, norm_x, norm_pi};
        evidence = RankEvidence::kIndicated;
        accepted_entries |= entry_bit(entry);
        usable = true;
        return {};
    }

    // Factorizes the basis on the working object at ladder entries first, first + 1, ... until
    // one is stable (and `pending`, if any, passes its residual test on it).
    BasisOutcome climb(const Recomputation &data, Scope scope, double theta, int first,
                       const PendingSolve *pending) {
        // A pass that a residual started had finite factors before it.
        bool only_overflows = pending == nullptr;
        for (int e = first; e <= kLadderEntries; ++e) {
            count.ladder_steps += e > 1 ? 1 : 0;
            std::vector<Removal> flags;
            const Factored f = factor_working(e, theta, flags);
            if (f == Factored::kNonfinite) {
                continue;
            }
            if (f == Factored::kSingular) {
                if (scope == Scope::kOutside) {
                    return singular_outside(std::move(flags));
                }
                evidence = RankEvidence::kRefuted;
                return repair(RepairCause::kFlagged, std::move(flags));
            }
            if (f != Factored::kOk) {
                return status(reason_of(f));
            }
            only_overflows = false;
            double norm_x = 0.0;
            double norm_pi = 0.0;
            const Attempt s = stability(data, norm_x, norm_pi);
            if (s == Attempt::kNonfinite) {
                BasisOutcome out;
                if (latched_rank_reading(out)) {
                    return out;
                }
                return remove_smallest_diagonal(RepairCause::kNonfiniteRecheck);
            }
            if (s == Attempt::kFail) {
                continue;
            }
            if (pending != nullptr) {
                const Attempt p = attempt(*pending);
                if (p == Attempt::kNonfinite) {
                    return nonfinite_decision();
                }
                if (p == Attempt::kFail) {
                    continue;
                }
            }
            return accept(data, norm_x, norm_pi);
        }
        if (scope == Scope::kInside) {
            return remove_smallest_diagonal(RepairCause::kLadderExhausted);
        }
        usable = false;
        if (pending != nullptr) {
            return status(BasisReason::kSolveResidual);
        }
        return status(only_overflows ? BasisReason::kLuNonfiniteFactors
                                     : BasisReason::kLuLadderExhausted);
    }

    BasisOutcome remake(int e) {
        if ((accepted_entries & entry_bit(e)) == 0) {
            contract_violation();
            return status(BasisReason::kLuContractViolation);
        }
        std::vector<Removal> flags;
        const Factored f = factor_working(e, opt.tol.singularity, flags);
        if (f == Factored::kSingular) {
            return singular_outside(std::move(flags));
        }
        if (f != Factored::kOk) {
            return status(f == Factored::kNonfinite ? BasisReason::kLuNonfiniteFactors
                                                    : reason_of(f));
        }
        read_statistics();
        usable = true;
        return {};
    }

    BasisOutcome reading(const Recomputation &data, double theta) {
        if (latch.set && latch.theta >= theta) {
            ++count.br_latch_reused;
        } else {
            std::vector<Removal> flags;
            const Factored f = factor_rank(theta, flags);
            if (f == Factored::kSingular) {
                evidence = RankEvidence::kRefuted;
                return repair(RepairCause::kFlagged, std::move(flags));
            }
            if (reason_of(f) != BasisReason::kNone) {
                usable = false;
                return status(reason_of(f));
            }
        }
        if (usable && update_count == 0 && theta_work == theta) {
            return {};
        }
        return climb(data, Scope::kInside, theta, 1, nullptr);
    }

    // `rhs` is by position on the transpose side, in the order before the call.
    BasisOutcome checked_solve(const RecomputationSource &source, Side side,
                               std::span<const double> rhs, std::span<double> out) {
        if (!usable || !all_finite(rhs)) {
            contract_violation();
            return status(BasisReason::kLuContractViolation);
        }
        const Attempt first = attempt({side, rhs, out});
        if (first == Attempt::kPass) {
            return {};
        }
        if (update_count == 0 && first == Attempt::kNonfinite) {
            return nonfinite_decision();
        }
        Recomputation data;
        if (!source(data)) {
            usable = false;
            return status(BasisReason::kNonfiniteSolve);
        }
        check_data(data);
        std::vector<double> moved(rhs.begin(), rhs.end());
        Attempt now = first;
        if (update_count > 0) {
            ++count.demand_refactorizations;
            std::vector<Index> before = lab;
            BasisOutcome fresh = climb(data, Scope::kOutside, opt.tol.singularity, 1, nullptr);
            if (fresh.event != BasisEvent::kAccepted) {
                return fresh;
            }
            if (side == Side::kTranspose && before != lab) {
                for (std::size_t k = 0; k < before.size(); ++k) {
                    moved[static_cast<std::size_t>(pos[static_cast<std::size_t>(before[k])])] =
                        rhs[k];
                }
            }
            now = attempt({side, moved, out});
            if (now == Attempt::kPass) {
                return {};
            }
        }
        if (now == Attempt::kNonfinite) {
            return nonfinite_decision();
        }
        const PendingSolve pending{side, moved, out};
        return climb(data, Scope::kOutside, opt.tol.singularity, entry + 1, &pending);
    }

    void check_data(const Recomputation &data) const {
        if (data.rhs.size() != lab.size() || data.cost.size() != pos.size()) {
            throw std::invalid_argument(fmt::format(
                "BasisFactor: the recomputation has {} right-hand side and {} cost entries; {} "
                "rows and {} labels are needed",
                data.rhs.size(), data.cost.size(), lab.size(), pos.size()));
        }
    }

    template <class F> BasisOutcome tracked(const Recomputation &data, F &&f) {
        check_data(data);
        return tracked(std::forward<F>(f));
    }

    // Runs `f` and records how it reordered the basis.
    template <class F> BasisOutcome tracked(F &&f) {
        std::vector<Index> &before = tmp.before; // `f` does not come back here
        before.assign(lab.begin(), lab.end());
        BasisOutcome out = f();
        if (before != lab) {
            std::vector<Index> &old = tmp.old_position;
            old.assign(pos.size(), -1);
            for (std::size_t k = 0; k < before.size(); ++k) {
                old[static_cast<std::size_t>(before[k])] = static_cast<Index>(k);
            }
            out.from_position.reserve(lab.size());
            for (const Index l : lab) {
                out.from_position.push_back(old[static_cast<std::size_t>(l)]);
            }
        }
        return out;
    }

    void check_labels(std::span<const Index> labels, Index rows, Index cols) {
        if (static_cast<Index>(labels.size()) != rows) {
            throw std::invalid_argument(
                fmt::format("BasisFactor: {} labels for {} rows", labels.size(), rows));
        }
        std::vector<char> &seen = tmp.seen;
        seen.assign(static_cast<std::size_t>(rows + cols), 0);
        for (const Index l : labels) {
            if (l < 0 || l >= rows + cols || seen[static_cast<std::size_t>(l)] != 0) {
                throw std::invalid_argument(
                    fmt::format("BasisFactor: label {} is out of range or repeated", l));
            }
            seen[static_cast<std::size_t>(l)] = 1;
        }
    }

    void assign_labels(std::span<const Index> labels) {
        lab.assign(labels.begin(), labels.end());
        std::fill(pos.begin(), pos.end(), Index{-1});
        for (std::size_t k = 0; k < lab.size(); ++k) {
            pos[static_cast<std::size_t>(lab[k])] = static_cast<Index>(k);
        }
        usable = false;
        update_count = 0;
    }

    UpdateReport replace(Index leaving, Index entering) {
        const auto valid = [&](Index l) { return l >= 0 && l < static_cast<Index>(pos.size()); };
        // The library's update of a rank-deficient factorization can lose U's pivot structure
        // (UpdateStatus::kRefactorize). A deficient basis is repaired, never updated.
        if (!usable || !valid(leaving) || !valid(entering) ||
            pos[static_cast<std::size_t>(leaving)] < 0 ||
            pos[static_cast<std::size_t>(entering)] >= 0 || work.rank() != m()) {
            contract_violation();
            ++count.lu_contract_violation;
            return {UpdateOutcome::kContractViolation, 0.0, 0.0};
        }
        const Index j = pos[static_cast<std::size_t>(leaving)];
        std::vector<double> &column = tmp.column;
        column.assign(lab.size(), 0.0);
        for_column(entering, [&](Index i, double v) { column[static_cast<std::size_t>(i)] += v; });

        UpdateReport report;
        try {
            lusol::LSolvedColumn &spike = tmp.spike;
            ++count.solves;
            work.solve_l(column, spike);
            bool spike_finite = all_finite(spike.values());
#ifdef HVEN_TESTING
            using Seam = testing::BasisFactorSeam;
            if (Seam::on_solve) {
                std::vector<double> seen(spike.values().begin(), spike.values().end());
                Seam::on_solve(Seam::Solve::kSpike, seen);
                spike_finite = all_finite(seen);
            }
#endif
            if (!spike_finite) {
                return {UpdateOutcome::kNonfiniteSpike, 0.0, 0.0};
            }
            const lusol::UpdateResult r = work.replace_column(j, spike);
            report = {outcome_of(r.status), r.diagonal, r.norm};
        } catch (const std::logic_error &) {
            contract_violation();
            ++count.lu_contract_violation;
            return {UpdateOutcome::kContractViolation, 0.0, 0.0};
        } catch (const std::runtime_error &) {
            usable = false;
            ++count.lu_internal_error;
            return {UpdateOutcome::kInternalError, 0.0, 0.0};
        } catch (...) { // std::bad_alloc: the library dropped the factors
            usable = usable && work.has_factors();
            throw;
        }
#ifdef HVEN_TESTING
        using Seam = testing::BasisFactorSeam;
        if (Seam::on_update) {
            Seam::Update u{report.outcome, report.diagonal, report.norm};
            Seam::on_update(u);
            report = {u.outcome, u.diagonal, u.norm};
        }
#endif
        if (report.outcome == UpdateOutcome::kOk &&
            (!is_finite(report.diagonal) || !is_finite(report.norm))) {
            assert(false && "the LU library reports an overflowing update as a status");
            report.outcome = UpdateOutcome::kNonfiniteDiagonal;
        }
        commit(report, j, leaving, entering);
        return report;
    }

    static UpdateOutcome outcome_of(lusol::UpdateStatus status) {
        switch (status) {
        case lusol::UpdateStatus::kOk:
            return UpdateOutcome::kOk;
        case lusol::UpdateStatus::kUnstable:
            return UpdateOutcome::kUnstable;
        case lusol::UpdateStatus::kSingular:
            return UpdateOutcome::kSingular;
        case lusol::UpdateStatus::kOutOfStorage:
            return UpdateOutcome::kOutOfStorage;
        case lusol::UpdateStatus::kNonFiniteInput:
            return UpdateOutcome::kRejectedSpike;
        case lusol::UpdateStatus::kNonFiniteFactors:
            return UpdateOutcome::kNoFactors;
        case lusol::UpdateStatus::kRefactorize:
            break;
        }
        // kRefactorize needs deficient factors, which replace() refuses to update. Like an
        // overflow it leaves no factors: the new basis is to be factorized.
        contract_violation();
        return UpdateOutcome::kNoFactors;
    }

    // The labels follow the factors: they move exactly when the library moved its factors.
    void commit(const UpdateReport &report, Index j, Index leaving, Index entering) {
        switch (report.outcome) {
        case UpdateOutcome::kRejectedSpike:
            contract_violation();
            return;
        case UpdateOutcome::kNonfiniteSpike:
        case UpdateOutcome::kContractViolation:
            return;
        case UpdateOutcome::kInternalError:
            usable = false;
            return;
        case UpdateOutcome::kNoFactors:
            ++count.lu_nonfinite_update;
            usable = false;
            return;
        case UpdateOutcome::kOutOfStorage:
            usable = false;
            return;
        case UpdateOutcome::kOk:
        case UpdateOutcome::kUnstable:
        case UpdateOutcome::kSingular:
        case UpdateOutcome::kNonfiniteDiagonal:
            break;
        }
        const double sigma_before = sigma_ind;
        const double kappa_before = kappa_ind;
        const CertifiedBound known = followed_bound(leaving, entering);
        lab[static_cast<std::size_t>(j)] = entering;
        pos[static_cast<std::size_t>(entering)] = j;
        pos[static_cast<std::size_t>(leaving)] = -1;
        basis_changed(known);
        ++update_count;
        if (report.outcome == UpdateOutcome::kOk) {
            after_unstable = false;
            evidence = RankEvidence::kIndicated;
            sigma_ind = std::min(sigma_before, std::abs(report.diagonal) / std::max(1.0, l_max));
            kappa_ind = kappa_before;
            return;
        }
        usable = false;
        if (report.outcome == UpdateOutcome::kSingular) {
            evidence = RankEvidence::kRefuted;
        }
        if (report.outcome == UpdateOutcome::kUnstable) {
            count.unstable_repeat += after_unstable && update_count == 1 ? 1 : 0;
            after_unstable = true;
        }
    }
};

BasisFactor::BasisFactor(const BasisOptions &options) : impl_(std::make_unique<Impl>(options)) {}
BasisFactor::~BasisFactor() = default;
BasisFactor::BasisFactor(BasisFactor &&) noexcept = default;
BasisFactor &BasisFactor::operator=(BasisFactor &&) noexcept = default;

void BasisFactor::restart(const BasisOptions &options) {
    Impl::set_options(options, impl_->work, impl_->rank);
    Impl fresh(options, std::move(impl_->work), std::move(impl_->rank));
    fresh.take_storage(*impl_);
    *impl_ = std::move(fresh);
}

void BasisFactor::reset(const MatrixView &a, std::span<const Index> labels) {
    if (a.rows < 1 || a.cols < 0 || static_cast<Index>(a.col_start.size()) != a.cols + 1 ||
        a.col_start.front() != 0 || !std::is_sorted(a.col_start.begin(), a.col_start.end()) ||
        a.col_start.back() > static_cast<Index>(a.row_index.size()) ||
        a.col_start.back() > static_cast<Index>(a.values.size())) {
        throw std::invalid_argument(
            fmt::format("BasisFactor::reset: inconsistent {} x {} matrix view", a.rows, a.cols));
    }
    for (std::size_t t = 0; t < static_cast<std::size_t>(a.col_start.back()); ++t) {
        if (a.row_index[t] < 0 || a.row_index[t] >= a.rows || !is_finite(a.values[t])) {
            throw std::invalid_argument(fmt::format(
                "BasisFactor::reset: entry {} has a row out of range or a non-finite value", t));
        }
    }
    // The library refuses a repeated entry too, but only once its column enters the basis, and a
    // certified bound would count it as two.
    Impl &s = *impl_;
    s.tmp.spoil();
    std::vector<Index> &column_of = s.tmp.column_of;
    column_of.assign(static_cast<std::size_t>(a.rows), -1);
    for (Index j = 0; j < a.cols; ++j) {
        const auto c = static_cast<std::size_t>(j);
        for (Index t = a.col_start[c]; t < a.col_start[c + 1]; ++t) {
            const Index i = a.row_index[static_cast<std::size_t>(t)];
            if (std::exchange(column_of[static_cast<std::size_t>(i)], j) == j) {
                throw std::invalid_argument(fmt::format(
                    "BasisFactor::reset: column {} has more than one entry in row {}", j, i));
            }
        }
    }
    s.check_labels(labels, a.rows, a.cols);
    // Everything that can fail to be stored comes before the first change.
    Impl::Data data = s.keep ? Impl::copy(a) : Impl::Data{};
    Impl::Prior prior;
    if (s.keep && s.bound.defined()) {
        prior.labels = s.lab;
        prior.bound = s.bound;
        prior.data = std::move(s.own);
    }
    s.prior = std::move(prior);
    s.own = std::move(data);
    s.a = a;
    s.pos.assign(static_cast<std::size_t>(a.rows + a.cols), -1);
    s.assign_labels(labels);
    s.basis_changed();
    s.bound_lost = false;
    s.ref = {};
    s.after_unstable = false;
    s.entry = 0;
    s.solves_before = s.other_solves();
    s.reading_solves_before = s.count.reading_solves;
}

void BasisFactor::set_basis(std::span<const Index> labels) {
    Impl &s = *impl_;
    s.check_labels(labels, s.a.rows, s.a.cols);
    const auto missing = [&](Index l) { return s.pos[static_cast<std::size_t>(l)] < 0; };
    const Index added = std::count_if(labels.begin(), labels.end(), missing);
    CertifiedBound known;
    if (added == 1 && std::find(labels.begin(), labels.end(), s.followed.leaving) == labels.end()) {
        known = s.followed_bound(s.followed.leaving,
                                 *std::find_if(labels.begin(), labels.end(), missing));
    }
    s.assign_labels(labels);
    if (added != 0) {
        s.basis_changed(known);
    }
}

void BasisFactor::try_basis(std::span<const Index> labels) {
    Impl &s = *impl_;
    s.held = {s.lab, s.facts(), s.entry, s.ref, s.count};
    set_basis(labels);
}

void BasisFactor::put_back(bool uncounted) {
    Impl &s = *impl_;
    if (s.held.labels.empty()) {
        throw std::logic_error("BasisFactor::put_back: no basis was held by try_basis");
    }
    s.assign_labels(s.held.labels);
    s.facts() = s.held.facts;
    s.entry = s.held.entry;
    s.ref = s.held.ref;
    if (uncounted) {
        static_cast<BasisEndings &>(s.count) = s.held.endings;
    }
}

namespace {
void check_entry(int entry) {
    if (entry < 1 || entry > kLadderEntries) {
        throw std::invalid_argument(
            fmt::format("BasisFactor: ladder entry {} is out of range", entry));
    }
}
} // namespace

BasisOutcome BasisFactor::remake(int entry) {
    check_entry(entry);
    Impl &s = *impl_;
    return s.tracked([&] { return s.remake(entry); });
}

BasisOutcome BasisFactor::factorize(const Recomputation &data, int entry) {
    check_entry(entry);
    Impl &s = *impl_;
    return s.tracked(data, [&] {
        return s.climb(data, Impl::Scope::kOutside, s.opt.tol.singularity, entry, nullptr);
    });
}

BasisOutcome BasisFactor::accept_slack_basis(const Recomputation &data) {
    Impl &s = *impl_;
    return s.tracked(data, [&] { return s.accept_slack_basis(data); });
}

BasisOutcome BasisFactor::read_after_overflow() { return impl_->nonfinite_decision(); }
BasisOutcome BasisFactor::read_refuted() { return impl_->read_refuted(); }

PivotSelection BasisFactor::select_pivots(std::span<const Index> columns) {
    return impl_->select_pivots(impl_->a, &columns);
}
PivotSelection BasisFactor::select_pivots(const MatrixView &w) {
    return impl_->select_pivots(w, nullptr);
}

BasisOutcome BasisFactor::end(BasisReason reason, bool keep_factors) {
    impl_->usable = impl_->usable && keep_factors;
    return impl_->status(reason);
}

BasisOutcome BasisFactor::reading(const Recomputation &data, double theta) {
    Impl &s = *impl_;
    return s.tracked(data, [&] { return s.reading(data, theta); });
}

namespace {
void check_vectors(Index m, std::size_t in, std::size_t out) {
    if (static_cast<Index>(in) != m || static_cast<Index>(out) != m) {
        throw std::invalid_argument(fmt::format(
            "BasisFactor: a solve needs vectors of {} entries, got {} and {}", m, in, out));
    }
}
} // namespace

BasisOutcome BasisFactor::solve(const RecomputationSource &source, std::span<const double> b,
                                std::span<double> x) {
    Impl &s = *impl_;
    check_vectors(s.m(), b.size(), x.size());
    return s.tracked([&] { return s.checked_solve(source, Impl::Side::kForward, b, x); });
}

BasisOutcome BasisFactor::solve_transpose(const RecomputationSource &source,
                                          std::span<const double> c, std::span<double> y) {
    Impl &s = *impl_;
    check_vectors(s.m(), c.size(), y.size());
    return s.tracked([&] { return s.checked_solve(source, Impl::Side::kTranspose, c, y); });
}

namespace {
RecomputationSource given(const Recomputation &data) {
    return [&data](Recomputation &out) {
        out = data;
        return true;
    };
}
} // namespace

BasisOutcome BasisFactor::solve(const Recomputation &data, std::span<const double> b,
                                std::span<double> x) {
    impl_->check_data(data);
    return solve(given(data), b, x);
}

BasisOutcome BasisFactor::solve_transpose(const Recomputation &data, std::span<const double> c,
                                          std::span<double> y) {
    impl_->check_data(data);
    return solve_transpose(given(data), c, y);
}

UpdateReport BasisFactor::replace(Index leaving, Index entering) {
    return impl_->replace(leaving, entering);
}

Nucleus BasisFactor::nucleus() const {
    Nucleus out;
    std::vector<Index> place;
    impl_->nucleus(out, place);
    return out;
}
bool BasisFactor::reading_solve(Index position, std::span<double> y) {
    check_vectors(impl_->m(), impl_->lab.size(), y.size());
    if (position < 0 || position >= impl_->m()) {
        throw std::invalid_argument(
            fmt::format("BasisFactor::reading_solve: position {} is out of range", position));
    }
    return impl_->reading_solve(position, y);
}
void BasisFactor::credit(Index solves) { impl_->count.solves_saved += solves; }
bool BasisFactor::reading_affordable(Index solves) const { return impl_->affordable(solves); }
BoundReading BasisFactor::read_bound() { return impl_->read_bound(); }
void BasisFactor::follow_exchange(Index leaving, Index entering, std::span<const double> column,
                                  std::span<const double> row) {
    const std::size_t m = impl_->lab.size();
    if (position(leaving) < 0 || position(entering) >= 0 ||
        (!column.empty() && column.size() != m) || (!row.empty() && row.size() != m)) {
        throw std::invalid_argument(
            fmt::format("BasisFactor::follow_exchange: label {} for label {}, vectors of {} and {} "
                        "entries for {} rows",
                        entering, leaving, column.size(), row.size(), m));
    }
    impl_->follow_exchange(leaving, entering, column, row);
}
bool BasisFactor::bound_reading_due() const { return impl_->bound_reading_due(); }
bool BasisFactor::carry_bound() { return impl_->carry_bound(); }
void BasisFactor::keep_data(bool on) {
    impl_->keep = on;
    if (!on) {
        impl_->own = {};
        impl_->prior = {};
    }
}
const CertifiedBound &BasisFactor::certified_bound() const { return impl_->bound; }

Index BasisFactor::rows() const { return impl_->m(); }
std::span<const Index> BasisFactor::labels() const { return impl_->lab; }
Index BasisFactor::position(Index label) const {
    if (label < 0 || label >= static_cast<Index>(impl_->pos.size())) {
        throw std::invalid_argument(
            fmt::format("BasisFactor::position: label {} is out of range", label));
    }
    return impl_->pos[static_cast<std::size_t>(label)];
}
bool BasisFactor::usable() const { return impl_->usable; }
Index BasisFactor::updates() const { return impl_->update_count; }
bool BasisFactor::factored() const { return impl_->factored; }
bool BasisFactor::refactorization_due() const {
    return !impl_->usable || impl_->work.refactorization_advice().due();
}
int BasisFactor::ladder_entry() const { return impl_->entry; }
RankEvidence BasisFactor::evidence() const {
    const Impl &s = *impl_;
    return s.bound.defined() && s.evidence != RankEvidence::kRefuted ? RankEvidence::kCertified
                                                                     : s.evidence;
}
double BasisFactor::sigma_ind() const { return impl_->sigma_ind; }
double BasisFactor::condition_estimate() const { return impl_->kappa_ind; }
bool BasisFactor::factor_condition(double &kappa) const {
    kappa = impl_->kappa_u;
#ifdef HVEN_TESTING
    if (impl_->kappa_defined && testing::BasisFactorSeam::on_condition) {
        testing::BasisFactorSeam::on_condition(kappa);
    }
#endif
    return impl_->kappa_defined;
}
const LatchRecord &BasisFactor::latch() const { return impl_->latch; }
double BasisFactor::reference_x() const { return impl_->ref.x; }
double BasisFactor::reference_pi() const { return impl_->ref.pi; }
const BasisCounters &BasisFactor::counters() const { return impl_->count; }

FactorExport BasisFactor::export_factors() const {
    const Impl &s = *impl_;
    if (!s.usable || s.update_count != 0 || s.work.l_size() != s.work.l_initial_size()) {
        return {};
    }
    RawFactors raw;
    raw.row_order.assign(s.work.row_order().begin(), s.work.row_order().end());
    raw.column_order.assign(s.work.column_order().begin(), s.work.column_order().end());
    raw.ops.reserve(static_cast<std::size_t>(s.work.l_size()));
    for (Index t = 0; t < s.work.l_size(); ++t) {
        const lusol::LEntry e = s.work.l_entry(t);
        raw.ops.push_back({e.row, e.pivot_row, e.value});
    }
    raw.upper_start.push_back(0);
    for (Index k = 0; k < s.m(); ++k) {
        const lusol::URow u = s.work.u_row(k);
        raw.upper_column.push_back(u.column);
        raw.upper_value.push_back(u.diagonal);
        raw.upper_column.insert(raw.upper_column.end(), u.columns.begin(), u.columns.end());
        raw.upper_value.insert(raw.upper_value.end(), u.values.begin(), u.values.end());
        raw.upper_start.push_back(static_cast<Index>(raw.upper_column.size()));
    }
    return build_export(raw);
}

// ---- the checked export ------------------------------------------------------------------------

namespace {

using Row = std::vector<std::pair<Index, double>>;

// Sorts each row by column and sums the entries at one place.
TriangularRows compress(std::vector<Row> &rows) {
    TriangularRows out;
    out.start.push_back(0);
    for (Row &row : rows) {
        std::stable_sort(row.begin(), row.end(),
                         [](const auto &x, const auto &y) { return x.first < y.first; });
        for (std::size_t t = 0; t < row.size(); ++t) {
            if (t > 0 && row[t].first == row[t - 1].first) {
                out.value.back() += row[t].second;
            } else {
                out.column.push_back(row[t].first);
                out.value.push_back(row[t].second);
            }
        }
        out.start.push_back(static_cast<Index>(out.column.size()));
    }
    return out;
}

} // namespace

FactorExport build_export(const RawFactors &raw) {
    FactorExport out;
    const auto fail = [&](ExportStatus status) {
        FactorExport none;
        none.status = status;
        return none;
    };
    const std::size_t m = raw.row_order.size();
    std::vector<Index> pinv;
    std::vector<Index> qinv;
    if (raw.column_order.size() != m || !invert(raw.row_order, pinv) ||
        !invert(raw.column_order, qinv)) {
        return fail(ExportStatus::kNotPermutation);
    }
    const auto in_range = [&](Index i) { return i >= 0 && i < static_cast<Index>(m); };
    if (raw.upper_start.size() != m + 1 || raw.upper_start.front() != 0 ||
        raw.upper_start.back() != static_cast<Index>(raw.upper_column.size()) ||
        raw.upper_column.size() != raw.upper_value.size()) {
        return fail(ExportStatus::kNotTriangular);
    }

    std::vector<Row> lower(m);
    Index last_pivot = 0;
    for (const RawFactors::Operation &op : raw.ops) {
        if (!in_range(op.row) || !in_range(op.pivot_row)) {
            return fail(ExportStatus::kNotTriangular);
        }
        const Index i = pinv[static_cast<std::size_t>(op.row)];
        const Index k = pinv[static_cast<std::size_t>(op.pivot_row)];
        if (i <= k) {
            return fail(ExportStatus::kNotTriangular);
        }
        if (k < last_pivot) { // an earlier operation would have to act on this one's result
            return fail(ExportStatus::kOperationOrder);
        }
        last_pivot = k;
        lower[static_cast<std::size_t>(i)].emplace_back(k, -op.value);
    }
    std::vector<Row> upper(m);
    for (std::size_t k = 0; k < m; ++k) {
        const Index begin = raw.upper_start[k];
        const Index end = raw.upper_start[k + 1];
        if (begin >= end) {
            return fail(ExportStatus::kNotTriangular);
        }
        for (Index t = begin; t < end; ++t) {
            const Index c = raw.upper_column[static_cast<std::size_t>(t)];
            const Index col = in_range(c) ? qinv[static_cast<std::size_t>(c)] : Index{-1};
            // The first entry is the diagonal, every other lies to its right.
            if (t == begin ? col != static_cast<Index>(k) : col <= static_cast<Index>(k)) {
                return fail(ExportStatus::kNotTriangular);
            }
            upper[k].emplace_back(col, raw.upper_value[static_cast<std::size_t>(t)]);
        }
    }
    out.lower = compress(lower);
    out.upper = compress(upper);
    if (!all_finite(out.lower.value) || !all_finite(out.upper.value)) {
        return fail(ExportStatus::kNonfinite);
    }
    for (std::size_t k = 0; k < m; ++k) {
        if (out.upper.value[static_cast<std::size_t>(out.upper.start[k])] == 0.0) {
            return fail(ExportStatus::kNotTriangular);
        }
    }
    out.row_order = raw.row_order;
    out.column_order = raw.column_order;
    out.status = ExportStatus::kOk;
    return out;
}

} // namespace hven::detail::basis
