// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// The exact reduced Hessian of a small basis, and the checks of a run's result against it. Shared
// by test_reduced_hessian_run.cpp and its seam tests.
//
// B^-1 is no matrix of doubles, so everything is multiplied by D = det B: the columns D Z are
// formed by Cramer's rule with integers times powers of two, and D^2 M from them.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <hven/detail/qp/kernel/reduced_hessian_run.h>

#include "qp/support/basis_layer_test_support.h"
#include "qp/support/basis_test_support.h"
#include "qp/support/cert_exact_oracle.h"

namespace hven::reduced_run_test {

using namespace detail::kernel;
using basis_test::Problem;
using cert_oracle::Dyadic;
using detail::kernel::Index; // and not hven::Index
using Values = std::vector<double>;
using Dense = std::vector<Values>;
using Exact = std::vector<Dyadic>;

inline std::size_t at(Index i) { return static_cast<std::size_t>(i); }

// The columns of [A  -I].
inline Dyadic entry(const Problem &p, Index row, Index label) {
    if (label >= p.n) {
        return cert_oracle::decode(label - p.n == row ? -1.0 : 0.0);
    }
    for (Index t = p.start[at(label)]; t < p.start[at(label) + 1]; ++t) {
        if (p.row[at(t)] == row) {
            return cert_oracle::decode(p.value[at(t)]);
        }
    }
    return cert_oracle::dy_zero();
}
// By expansion along the first row; for the few rows here that is no matter.
inline Dyadic determinant(const std::vector<Exact> &a) {
    if (a.empty()) {
        return cert_oracle::decode(1.0);
    }
    Dyadic out = cert_oracle::dy_zero();
    for (std::size_t c = 0; c < a.size(); ++c) {
        std::vector<Exact> rest;
        for (std::size_t i = 1; i < a.size(); ++i) {
            Exact row = a[i];
            row.erase(row.begin() + static_cast<std::ptrdiff_t>(c));
            rest.push_back(std::move(row));
        }
        const Dyadic term = cert_oracle::dy_mul(a[0][c], determinant(rest));
        out = c % 2 == 0 ? cert_oracle::dy_add(out, term) : cert_oracle::dy_sub(out, term);
    }
    return out;
}
// matrix - shift I is positive semidefinite.
inline bool eigenvalues_from(std::vector<Exact> matrix, const Dyadic &shift) {
    std::int64_t scale = 0;
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        matrix[i][i] = cert_oracle::dy_sub(matrix[i][i], shift);
        for (const Dyadic &v : matrix[i]) {
            scale = v.mant.is_zero() ? scale : std::min(scale, v.exp);
        }
    }
    cert_oracle::IntMatrix ints(matrix.size());
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        for (const Dyadic &v : matrix[i]) {
            ints[i].push_back(v.mant.is_zero() ? cert_oracle::BigInt() : v.mant.shl(v.exp - scale));
        }
    }
    return cert_oracle::is_psd(ints);
}

class ExactReduced {
  public:
    ExactReduced(const Problem &p, const Dense &h, const std::vector<Index> &basic,
                 const std::vector<Index> &reduced) {
        const auto with = [&](std::size_t column, Index label) { // B with another column
            std::vector<Exact> b(basic.size());
            for (std::size_t i = 0; i < basic.size(); ++i) {
                for (std::size_t k = 0; k < basic.size(); ++k) {
                    b[i].push_back(entry(p, static_cast<Index>(i), k == column ? label : basic[k]));
                }
            }
            return determinant(b);
        };
        const Dyadic d = with(basic.size(), 0);
        EXPECT_NE(cert_oracle::dy_sign(d), 0);
        square_ = cert_oracle::dy_mul(d, d);
        std::vector<Exact> z; // D z by structural
        for (const Index l : reduced) {
            Exact &column = z.emplace_back(at(p.n), cert_oracle::dy_zero());
            for (std::size_t k = 0; k < basic.size(); ++k) {
                if (basic[k] < p.n) {
                    column[at(basic[k])] = cert_oracle::dy_neg(with(k, l));
                }
            }
            if (l < p.n) {
                column[at(l)] = d;
            }
        }
        m_.assign(z.size(), Exact(z.size(), cert_oracle::dy_zero()));
        for (std::size_t i = 0; i < z.size(); ++i) {
            for (std::size_t j = 0; j < z.size(); ++j) {
                for (std::size_t r = 0; r < h.size(); ++r) {
                    for (std::size_t c = 0; c < h.size(); ++c) {
                        if (h[r][c] != 0.0) {
                            m_[i][j] = cert_oracle::dy_add(
                                m_[i][j],
                                cert_oracle::dy_mul(cert_oracle::decode(h[r][c]),
                                                    cert_oracle::dy_mul(z[i][r], z[j][c])));
                        }
                    }
                }
            }
        }
    }
    // The bound of a record holds: Phi M Phi - lambda I is positive semidefinite, with Phi the
    // units of the record. They are not chosen again here: a bound speaks of those that it came
    // with.
    [[nodiscard]] bool at_least(const ReducedInUnits &r) const {
        return eigenvalues_from(in_units(r.unit),
                                cert_oracle::dy_mul(square_, cert_oracle::decode(r.lambda.value)));
    }
    // Every eigenvalue is above 2^-900: none is 0 for the numbers of these tests.
    [[nodiscard]] bool positive_definite() const {
        return eigenvalues_from(m_, cert_oracle::dy_mul(square_, cert_oracle::decode(0x1p-900)));
    }
    // Of the record, in its units: Phi M Phi - matrix + error I is positive semidefinite. How far
    // Phi M Phi is above the matrix is not said.
    [[nodiscard]] bool within(const ReducedRun &run) const {
        if (!(run.in_units.error >= 0.0) || std::isinf(run.in_units.error)) {
            return run.in_units.error > 0.0;
        }
        const std::vector<Exact> exact = in_units(run.in_units.unit);
        std::vector<Exact> wrong = exact;
        for (std::size_t i = 0; i < m_.size(); ++i) {
            for (std::size_t j = 0; j < m_.size(); ++j) {
                const Dyadic v = cert_oracle::decode(run.in_units.matrix.at(i + j * m_.size()));
                wrong[i][j] = cert_oracle::dy_sub(exact[i][j], cert_oracle::dy_mul(square_, v));
            }
        }
        const Dyadic lowest =
            cert_oracle::dy_mul(square_, cert_oracle::decode(-run.in_units.error));
        return eigenvalues_from(wrong, lowest);
    }

  private:
    [[nodiscard]] std::vector<Exact> in_units(const Values &unit) const {
        std::vector<Exact> out = m_;
        for (std::size_t i = 0; i < m_.size(); ++i) {
            for (std::size_t j = 0; j < m_.size(); ++j) {
                out[i][j] = cert_oracle::dy_mul(
                    out[i][j], cert_oracle::dy_mul(cert_oracle::decode(unit.at(i)),
                                                   cert_oracle::decode(unit.at(j))));
            }
        }
        return out;
    }
    Dyadic square_;        // D^2
    std::vector<Exact> m_; // D^2 M
};

// H compressed by rows, without zeros.
struct Hessian {
    explicit Hessian(const Dense &h) {
        for (const Values &row : h) {
            for (std::size_t k = 0; k < row.size(); ++k) {
                if (row[k] != 0.0) {
                    inner.push_back(static_cast<Index>(k));
                    values.push_back(row[k]);
                }
            }
            outer.push_back(static_cast<Index>(values.size()));
        }
    }
    [[nodiscard]] detail::cert::SymCsrView view() const {
        return {static_cast<Index>(outer.size()) - 1, outer.data(), inner.data(), values.data()};
    }
    std::vector<Index> outer{0};
    std::vector<Index> inner;
    Values values;
};

inline ReducedRun run_on(const Problem &p, const Dense &h, const std::vector<Index> &reduced,
                         BasisSolver &solver) {
    const Hessian stored(h);
    const detail::cert::CheckedHessian checked(stored.view());
    return run_reduced_hessian({p.m, p.start, p.row, p.value}, checked, reduced, solver);
}

// The matrix of a run without its units: entry i, j divided by both.
inline Values stored_matrix(const ReducedInUnits &m) {
    Values out = m.matrix;
    const std::size_t n = m.unit.size();
    for (std::size_t k = 0; k < out.size(); ++k) {
        out[k] = out[k] / m.unit[k % n] / m.unit[k / n];
    }
    return out;
}

// Another solver with something done after each call, counted from 0: the result can be changed, or
// another answer given.
class Hooked final : public BasisSolver {
  public:
    using After = std::function<std::optional<Answer>(int call, std::span<double> result)>;
    Hooked(BasisSolver &inner, After after) : inner_(inner), after_(std::move(after)) {}
    std::optional<BasisSigma> given;

    std::span<const Index> labels() const override { return inner_.labels(); }
    BasisSigma sigma() const override { return given ? *given : inner_.sigma(); }
    Answer solve(std::span<const double> rhs, std::span<double> x) override {
        const Answer a = inner_.solve(rhs, x);
        return after_(calls_++, x).value_or(a);
    }
    Answer solve_transpose(std::span<const double> c, std::span<double> y) override {
        const Answer a = inner_.solve_transpose(c, y);
        return after_(calls_++, y).value_or(a);
    }

  private:
    BasisSolver &inner_;
    After after_;
    int calls_ = 0;
};

// What holds for every result. A caller that reads `positive_definite` alone is never misled.
inline void expect_consistent(const ReducedRun &run, std::size_t labels) {
    using R = ReducedReason;
    EXPECT_EQ(run.positive_definite, run.reason == R::kNone);
    EXPECT_EQ(run.in_units.lambda.defined, run.positive_definite && labels > 0);
    if (run.in_units.lambda.defined) {
        EXPECT_GT(run.in_units.lambda.value, 0.0);
        EXPECT_TRUE(std::isfinite(run.in_units.lambda.value));
    }
    const bool none = run.reason == R::kUnsupported || run.reason == R::kSolveFailed ||
                      run.reason == R::kBasisChanged || run.reason == R::kNotFinite;
    EXPECT_EQ(run.in_units.matrix.size(), none ? 0 : labels * labels);
    EXPECT_EQ(run.in_units.unit.size(), none ? 0 : labels);
    for (std::size_t j = 0; j < run.in_units.unit.size(); ++j) {
        const double unit = run.in_units.unit[j];
        const double diagonal = run.in_units.matrix[j + j * labels];
        int exponent = 0;
        EXPECT_EQ(std::frexp(unit, &exponent), 0.5); // a power of two
        if (diagonal > 0.0 && run.units.refused == 0 && run.units.exponent_max < 256) {
            EXPECT_GE(diagonal, 0.5);
            EXPECT_LT(diagonal, 2.0);
        }
    }
    if (none) {
        EXPECT_EQ(run.in_units.error, std::numeric_limits<double>::infinity());
    }
    for (std::size_t i = 0; !none && i < labels; ++i) {
        for (std::size_t j = 0; j < labels; ++j) {
            EXPECT_TRUE(std::isfinite(run.in_units.matrix[i + j * labels]));
            EXPECT_EQ(run.in_units.matrix[i + j * labels], run.in_units.matrix[j + i * labels]);
        }
    }
    EXPECT_EQ(run.runs, labels == 0 ? 0 : 1);
    EXPECT_LE(run.columns, static_cast<Index>(labels));
    EXPECT_LE(run.factorizations, 4);
}

// The entry of the direction B^-1 a_entering at `leaving`, but for its sign: the ratio of two
// determinants, in double. 0 if the basis is singular.
inline double entry_of(const Problem &p, std::span<const Index> basic, Index leaving,
                       Index entering) {
    const auto rounded = [&](Index in_place) {
        std::vector<Exact> b(basic.size());
        for (std::size_t i = 0; i < basic.size(); ++i) {
            for (const Index l : basic) {
                b[i].push_back(entry(p, static_cast<Index>(i), l == leaving ? in_place : l));
            }
        }
        const Dyadic d = determinant(b);
        if (cert_oracle::dy_sign(d) == 0) {
            return 0.0;
        }
        return std::ldexp(static_cast<double>(cert_oracle::dy_sign(d)),
                          static_cast<int>(cert_oracle::dy_log2_floor(cert_oracle::dy_abs(d))));
    };
    const double d = rounded(leaving);
    return d == 0.0 ? 0.0 : rounded(entering) / d;
}

// Tenths of small whole numbers: a square, a square less a multiple of the unit matrix, or
// anything.
inline Dense random_hessian(basis_test::Draw &draw, std::size_t n) {
    Dense g(n, Values(n, 0.0));
    for (Values &row : g) {
        for (double &v : row) {
            v = static_cast<double>(draw.below(5) - 2);
        }
    }
    const Index kind = draw.below(4);
    Dense h(n, Values(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            double s = kind == 3 ? g[std::min(i, j)][std::max(i, j)] : 0.0;
            for (std::size_t k = 0; kind != 3 && k < n; ++k) {
                s += g[k][i] * g[k][j];
            }
            h[i][j] = 0.1 * (s + (i == j ? (kind == 0 ? 1.0 : kind == 1 ? -2.0 : 0.0) : 0.0));
        }
    }
    return h;
}

} // namespace hven::reduced_run_test
