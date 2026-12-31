// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/sqp/curvature_excess.h>
#include <hven/detail/sqp/sqp_solver_impl.h>

namespace hven::detail {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
using Rows = Eigen::SparseMatrix<double, Eigen::RowMajor>;
using Columns = Eigen::SparseMatrix<double, Eigen::ColMajor>;

void check(Index found, Index expected, const char *what) {
    if (found != expected) {
        throw std::invalid_argument(
            fmt::format("curvature_excess: {} is {}, expected {}", what, found, expected));
    }
}

// Twice -q(d) - A(d). Every term of A is taken off as an exact product.
class Excess {
  public:
    explicit Excess(const EndStep &s) : s_(s), je_(s.ev.Je), ji_(s.ev.Ji) {}

    double lower_bound() {
        predicted_fall();
        residual_of_the_gradient();
        equality_rows();
        inequality_rows();
        const double twice = twice_.value();
        // Rounded to nearest, and halved: the next double below is not above the exact half.
        return is_finite(twice) ? std::nextafter(0.5 * twice, -kInf) : kNan;
    }

  private:
    void add(double a, double b, double c = 1.0) { twice_.add_product({2.0 * a, b, c}); }
    void take_off(double a, double b, double c = 1.0) { twice_.add_product({2.0 * a, b, c}, true); }

    void predicted_fall() {
        for (Index j = 0; j < s_.d.size(); ++j) {
            take_off(s_.ev.grad(j), s_.d(j));
            for (SpMatRM::InnerIterator it(s_.h, j); it; ++it) {
                // The upper triangle: an entry beside the diagonal stands for two.
                const double times = it.col() == j ? 1.0 : 2.0;
                twice_.add_product({times * it.value(), s_.d(j), s_.d(it.col())}, true);
            }
        }
    }

    // S |d|_1 + W.
    void residual_of_the_gradient() {
        const double length = s_.d.lpNorm<1>();
        double worst = 0.0;
        bool open = false; // a residual that is not 0, however small
        for (Index j = 0; j < s_.d.size(); ++j) {
            const double z = s_.z(j);
            const double side = z > 0.0 ? s_.lower(j) : s_.upper(j);
            const double other = z > 0.0 ? s_.upper(j) : s_.lower(j);
            const double distance = std::abs(s_.x(j) - side);
            const bool priced = z != 0.0 && is_finite(side) &&
                                (distance <= std::abs(other - s_.x(j)) || distance <= length);
            sum_.clear();
            sum_.add_product({s_.ev.grad(j)});
            add_column(je_, s_.lambda_e, j);
            add_column(ji_, s_.lambda_i, j);
            if (priced) {
                sum_.add_product({z}, true);
                price_of_a_bound(j, side);
            }
            const ExactSign sign = sum_.sign();
            if (sign == ExactSign::kRefused) {
                twice_.add_product({kNan});
                return;
            }
            open = open || sign != ExactSign::kZero;
            worst = std::max(worst, std::abs(sum_.value()));
        }
        const double s = open ? std::nextafter(worst, kInf) : 0.0;
        for (Index j = 0; j < s_.d.size(); ++j) {
            take_off(s, std::abs(s_.d(j)));
        }
    }
    void add_column(const Columns &rows, const Vec &lambda, Index j) {
        for (Columns::InnerIterator it(rows, j); it; ++it) {
            sum_.add_product({it.value(), lambda(it.row())});
        }
    }
    // |z| times the larger of the distance to the side, the step toward it, and 0.
    void price_of_a_bound(Index j, double side) {
        const double z = s_.z(j);
        const double toward = z > 0.0 ? -s_.d(j) : s_.d(j);
        beyond_.clear(); // the step toward the side less the distance to it
        beyond_.add_product({toward});
        beyond_.add_product({s_.x(j)}, z > 0.0);
        beyond_.add_product({side}, z < 0.0);
        if (beyond_.sign() == ExactSign::kPositive) {
            if (toward > 0.0) {
                take_off(std::abs(z), toward);
            }
        } else if (z > 0.0 ? s_.x(j) > side : s_.x(j) < side) {
            take_off(z, s_.x(j)); // |z| (x - side) = z x - z side for either sign
            add(z, side);
        }
    }

    // E and the equality rows of M.
    void equality_rows() {
        for (Index i = 0; i < s_.lambda_e.size(); ++i) {
            const double price = std::abs(s_.lambda_e(i));
            take_off(price, std::abs(s_.ev.ce(i)));
            const ExactSign after = row_after(s_.ev.Je, s_.ev.ce, i);
            if (after != ExactSign::kZero) {
                take_off_row(s_.ev.Je, s_.ev.ce, i, after == ExactSign::kPositive ? price : -price);
            }
        }
    }

    // C, N |d|_1 and the inequality rows of M.
    void inequality_rows() {
        for (Index i = 0; i < s_.lambda_i.size(); ++i) {
            const double price = s_.lambda_i(i);
            if (price < 0.0) {
                double largest = 0.0;
                for (Rows::InnerIterator it(s_.ev.Ji, i); it; ++it) {
                    largest = std::max(largest, std::abs(it.value()));
                }
                for (Index j = 0; j < s_.d.size(); ++j) {
                    take_off(-price, largest, std::abs(s_.d(j)));
                }
                continue;
            }
            if (s_.ev.ci(i) < 0.0) {
                take_off(price, -s_.ev.ci(i));
            }
            if (row_after(s_.ev.Ji, s_.ev.ci, i) == ExactSign::kPositive) {
                take_off_row(s_.ev.Ji, s_.ev.ci, i, price);
            }
        }
    }

    // The sign of c + a'd.
    ExactSign row_after(const Rows &rows, const Vec &c, Index i) {
        sum_.clear();
        sum_.add_product({c(i)});
        for (Rows::InnerIterator it(rows, i); it; ++it) {
            sum_.add_product({it.value(), s_.d(it.col())});
        }
        return sum_.sign();
    }
    void take_off_row(const Rows &rows, const Vec &c, Index i, double price) {
        take_off(price, c(i));
        for (Rows::InnerIterator it(rows, i); it; ++it) {
            take_off(price, it.value(), s_.d(it.col()));
        }
    }

    const EndStep &s_;
    Columns je_, ji_;
    ExactAccumulator twice_, sum_, beyond_;
};

} // namespace

double curvature_excess(const EndStep &s) {
    const Index n = s.ev.grad.size();
    const Index me = s.ev.ce.size();
    const Index mi = s.ev.ci.size();
    check(s.h.rows(), n, "the number of rows of the Hessian");
    check(s.h.cols(), n, "the number of columns of the Hessian");
    check(s.ev.Je.rows(), me, "the number of rows of Je");
    check(s.ev.Ji.rows(), mi, "the number of rows of Ji");
    check(s.ev.Je.cols(), n, "the number of columns of Je");
    check(s.ev.Ji.cols(), n, "the number of columns of Ji");
    check(s.lambda_e.size(), me, "the size of lambda_e");
    check(s.lambda_i.size(), mi, "the size of lambda_i");
    check(s.x.size(), n, "the size of x");
    check(s.z.size(), n, "the size of z");
    check(s.lower.size(), n, "the size of the lower bounds");
    check(s.upper.size(), n, "the size of the upper bounds");
    check(s.d.size(), n, "the size of the step");
    // The sums refuse a factor that is not finite. These numbers are also compared, or multiplied
    // by an entry that is not stored.
    for (const Vec *v : {&s.d, &s.x, &s.z, &s.lambda_e, &s.lambda_i, &s.ev.ce, &s.ev.ci}) {
        for (Index i = 0; i < v->size(); ++i) {
            if (!is_finite((*v)(i))) {
                return kNan;
            }
        }
    }
    return Excess(s).lower_bound();
}

bool falls_by_curvature(double excess, double f) {
    return is_finite(excess) && is_finite(f) && !trust_region_floor_exit_applies(true, f, excess);
}

} // namespace hven::detail
