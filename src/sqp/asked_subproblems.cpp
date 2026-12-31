// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// asked_subproblems.cpp -- remembers which subproblems have been asked. It builds none: that is
// sqp/driver/sqp_subproblem.cpp.

#include <bit>
#include <cstring>
#include <utility>

#include <hven/detail/sqp/asked_subproblems.h>

namespace hven::detail {
namespace {

// FNV-1a over 64-bit words, the high half folded down after each word. A filter: keys are compared
// where two checksums agree.
struct Checksum {
    std::uint64_t value = 0xcbf29ce484222325ULL;
    void word(std::uint64_t w) noexcept {
        value = (value ^ w) * 0x100000001b3ULL;
        // The multiplication carries nothing downwards: without this a change of the top bit
        // stays there, and two changes of sign cancel.
        value ^= value >> 32;
    }
    void index(Index i) noexcept { word(static_cast<std::uint64_t>(i)); }
    void real(double d) noexcept { word(std::bit_cast<std::uint64_t>(d)); }
    void reals(const double *p, Index n) noexcept {
        index(n);
        for (Index i = 0; i < n; ++i) {
            real(p[i]);
        }
    }
    void vec(const Vec &v) noexcept { reals(v.data(), v.size()); }
    template <class Sparse> void sparse(const Sparse &m) {
        index(m.rows());
        index(m.cols());
        for (Index k = 0; k < m.outerSize(); ++k) {
            for (typename Sparse::InnerIterator it(m, k); it; ++it) {
                index(it.row());
                index(it.col());
                real(it.value());
            }
        }
    }
};

bool same_reals(const double *a, const double *b, Index n) noexcept {
    return n == 0 || std::memcmp(a, b, static_cast<std::size_t>(n) * sizeof(double)) == 0;
}

template <class Dense> bool same_dense(const Dense &a, const Dense &b) noexcept {
    return a.rows() == b.rows() && a.cols() == b.cols() && same_reals(a.data(), b.data(), a.size());
}

template <class Sparse> bool same_sparse(const Sparse &a, const Sparse &b) {
    if (a.rows() != b.rows() || a.cols() != b.cols() || a.nonZeros() != b.nonZeros()) {
        return false;
    }
    for (Index k = 0; k < a.outerSize(); ++k) {
        typename Sparse::InnerIterator ia(a, k);
        typename Sparse::InnerIterator ib(b, k);
        for (; ia && ib; ++ia, ++ib) {
            const double va = ia.value();
            const double vb = ib.value();
            if (ia.index() != ib.index() || !same_reals(&va, &vb, 1)) {
                return false;
            }
        }
        if (ia || ib) {
            return false;
        }
    }
    return true;
}

bool same_lift(const MixedLiftData &a, const MixedLiftData &b) {
    return same_reals(&a.sigma, &b.sigma, 1) && same_dense(a.diag, b.diag) &&
           same_sparse(a.base, b.base) && a.support == b.support &&
           same_dense(a.u_plus, b.u_plus) && same_dense(a.theta_plus, b.theta_plus) &&
           same_dense(a.v, b.v);
}

bool same_split_data(const RowSplit &a, const std::vector<Index> &dropped,
                     const Eigen::SparseMatrix<double> &C) {
    return a.dropped == dropped && same_sparse(a.C, C);
}

} // namespace

std::shared_ptr<const RowSplit> hold_row_split(std::shared_ptr<const RowSplit> held,
                                               const std::vector<Index> &dropped,
                                               const Eigen::SparseMatrix<double> &C) {
    if (held && same_split_data(*held, dropped, C)) {
        return held;
    }
    return std::make_shared<const RowSplit>(RowSplit{dropped, C});
}

bool same_bits(const Vec &a, const Vec &b) {
    return a.size() == b.size() && same_reals(a.data(), b.data(), a.size());
}

bool same_subproblem_key(const SubproblemKey &a, const SubproblemKey &b) {
    const auto same = [](double x, double y) { return same_reals(&x, &y, 1); };
    // Named one by one, so that a new override does not compile until it is compared.
    const auto &[radius_a, primal_a, dual_a, cap_a, cap_rows_a] = a.overrides;
    const auto &[radius_b, primal_b, dual_b, cap_b, cap_rows_b] = b.overrides;
    return same_bits(a.x, b.x) && same_bits(a.lambda_e, b.lambda_e) &&
           same_bits(a.lambda_i, b.lambda_i) && same(radius_a, radius_b) &&
           same(primal_a, primal_b) && same(dual_a, dual_b) && same(cap_a, cap_b) &&
           cap_rows_a == cap_rows_b && same(a.feasibility_limit, b.feasibility_limit) &&
           same(a.optimality_limit, b.optimality_limit) &&
           (a.split == b.split ||
            (a.split && b.split && same_split_data(*a.split, b.split->dropped, b.split->C))) &&
           a.rung == b.rung && a.seeded == b.seeded && same_bits(a.seed_x, b.seed_x) &&
           a.seed_bounds == b.seed_bounds && a.seed_rows == b.seed_rows && a.labels == b.labels &&
           a.leave_points == b.leave_points &&
           (a.lift == b.lift || (a.lift && b.lift && same_lift(*a.lift, *b.lift)));
}

std::uint64_t subproblem_checksum(const QpProblem &qp, const SubproblemKey &key) {
    Checksum h;
    h.sparse(qp.H);
    h.vec(qp.g);
    h.sparse(qp.Ae);
    h.vec(qp.be);
    h.sparse(qp.Ai);
    h.vec(qp.bi);
    h.vec(qp.lower);
    h.vec(qp.upper);
    h.vec(key.x);
    h.vec(key.lambda_e);
    h.vec(key.lambda_i);
    h.real(key.overrides.trust_region_radius);
    h.real(key.overrides.primal_regularization);
    h.real(key.overrides.dual_regularization);
    h.real(key.overrides.row_accuracy_cap);
    h.index(key.overrides.row_accuracy_eq_rows);
    h.real(key.feasibility_limit);
    h.real(key.optimality_limit);
    if (key.split) {
        h.index(static_cast<Index>(key.split->dropped.size()));
        for (const Index row : key.split->dropped) {
            h.index(row);
        }
        h.sparse(key.split->C);
    }
    h.index(key.rung);
    h.index(key.seeded ? 1 : 0);
    h.vec(key.seed_x);
    h.index(static_cast<Index>(key.seed_bounds.size()));
    for (const BoundState s : key.seed_bounds) {
        h.index(static_cast<Index>(s));
    }
    h.index(static_cast<Index>(key.seed_rows.size()));
    for (const bool r : key.seed_rows) {
        h.index(r ? 1 : 0);
    }
    h.index(static_cast<Index>(key.labels.size()));
    for (const std::uint8_t l : key.labels) {
        h.index(l);
    }
    h.index(key.leave_points ? 1 : 0);
    if (key.lift) {
        const MixedLiftData &m = *key.lift;
        h.real(m.sigma);
        h.reals(m.diag.data(), m.diag.size());
        h.sparse(m.base);
        h.reals(m.u_plus.data(), m.u_plus.size());
        h.reals(m.theta_plus.data(), m.theta_plus.size());
        h.reals(m.v.data(), m.v.size());
    }
    return h.value;
}

std::shared_ptr<const MixedLiftData> AskedSubproblems::hold(const MixedLiftData &now) const {
    if (!entries_.empty()) {
        const std::shared_ptr<const MixedLiftData> &last = entries_.back().key.lift;
        if (last && same_lift(*last, now)) {
            return last;
        }
    }
    return std::make_shared<const MixedLiftData>(now);
}

bool AskedSubproblems::holds(std::uint64_t checksum, const SubproblemKey &key) const {
    for (const Entry &e : entries_) {
        if (e.checksum == checksum && same_subproblem_key(e.key, key)) {
            return true;
        }
    }
    return false;
}

void AskedSubproblems::remember(std::uint64_t checksum, SubproblemKey key) {
    entries_.push_back({checksum, std::move(key)});
}

} // namespace hven::detail
