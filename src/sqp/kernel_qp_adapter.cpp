// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The active-set QP kernel as an engine for a QpProblem; see kernel_qp_adapter.h.

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/detail/core/finite_screen.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/qp/dual_factors.h>
#include <hven/detail/qp/kernel/dual_limits.h>
#include <hven/detail/qp/kernel/farkas_verifier.h>
#include <hven/detail/qp/kernel/fp_outward.h>
#include <hven/detail/qp/kernel/kernel_arithmetic.h>
#include <hven/detail/qp/kernel/optimality_phase.h>
#include <hven/detail/qp/second_order_report.h>
#include <hven/detail/qp/walk/exact_sum.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/kernel_qp_adapter_seam.h>

// For KernelQpAdapter::solve: it sets the floating-point mode and does no arithmetic itself,
// because the compiler could move it across the change. The work is in a second function, called
// out of line. The other functions with a guard are not built like this.
#if defined(__GNUC__) || defined(__clang__)
#define HVEN_ADAPTER_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define HVEN_ADAPTER_NOINLINE __declspec(noinline)
#else
#define HVEN_ADAPTER_NOINLINE
#endif

namespace hven::detail {

namespace {

using basis::LabelState;
using basis::NonbasicSide;
using kernel::KernelReason;
using kernel::KernelResult;
using kernel::KernelStart;
using kernel::KernelStatus;
using kernel::StartKind;
using KIndex = basis::Index;
using Refusal = KernelQpRefusal;

// The kernel reads no QP option: its constant spells the default of QpOptions::feasibility_tol.
static_assert(QpOptions{}.feasibility_tol == kernel::kTightTolerance);

constexpr double kInf = std::numeric_limits<double>::infinity();

std::size_t at(Index i) { return static_cast<std::size_t>(i); }
std::span<const double> view(const Vec &v) { return {v.data(), at(v.size())}; }
Vec to_vec(std::span<const double> v) {
    return Eigen::Map<const Vec>(v.data(), static_cast<Index>(v.size()));
}

struct Shape {
    Index n = 0;
    Index me = 0;
    Index mi = 0;
    bool operator==(const Shape &) const = default;
};
Shape shape_of(const QpProblem &qp) { return {qp.n(), qp.me(), qp.mi()}; }

cert::LowRankView low_rank_view(const LowRankHessian *low_rank) {
    if (low_rank == nullptr) {
        return {};
    }
    return {low_rank->vars,      low_rank->u->cols(),     low_rank->v->cols(),
            low_rank->u->data(), low_rank->theta->data(), low_rank->v->data()};
}

// The activity of a seed, without the point.
struct Activity {
    std::vector<BoundState> bound_state;
    std::vector<bool> ineq_active;
};

// The problem in the kernel's form. The rows of Ae come first, then those of Ai.
struct KernelData {
    // Of what was read before only the storage is used.
    void read(const QpProblem &qp) {
        n = qp.n();
        me = qp.me();
        rows = qp.me() + qp.mi();
        store_rows(qp);
        store_hessian(qp.H);
        row_lower.assign(at(rows), -kInf);
        std::copy_n(qp.be.data(), me, row_lower.begin());
        row_upper.assign(qp.be.data(), qp.be.data() + me);
        row_upper.insert(row_upper.end(), qp.bi.data(), qp.bi.data() + qp.bi.size());
        lower.clear();
        upper.clear();
        for (Index j = 0; j < n; ++j) {
            lower.push_back(normalize_bound(qp.lower(j), qp.infinite_bound));
            upper.push_back(normalize_bound(qp.upper(j), qp.infinite_bound));
        }
    }

    void read_price_caps(const KernelQpRequest &request) {
        price_cap.clear();
        if (!request.cap_prices || request.inexact == nullptr) {
            return;
        }
        const QpInexactBounds &b = *request.inexact;
        if (b.units.cols != nullptr && static_cast<Index>(b.units.cols->size()) != n) {
            throw std::invalid_argument(
                fmt::format("KernelQpAdapter::solve: the column units have {} entries, expected {}",
                            b.units.cols->size(), n));
        }
        price_cap.resize(at(n));
        for (Index j = 0; j < n; ++j) {
            const double obj = b.caller_units ? b.units.obj : 1.0;
            const double col = b.caller_units && b.units.cols != nullptr ? (*b.units.cols)(j) : 1.0;
            price_cap[at(j)] = cert::price_cap(b.dual_sign, obj, col);
            if (!(price_cap[at(j)] > 0.0)) {
                throw std::invalid_argument(fmt::format("KernelQpAdapter::solve: column {} has the "
                                                        "tolerance {} and the units {} and {}",
                                                        j, b.dual_sign, obj, col));
            }
        }
    }

    kernel::KernelInput input(const QpProblem &qp, const QpOptions &options, double radius,
                              double row_limit, const LowRankHessian *low_rank) const {
        kernel::KernelInput in;
        in.a = {rows, n, col_start, row_index, values};
        in.row_lower = row_lower;
        in.row_upper = row_upper;
        in.lower = lower;
        in.upper = upper;
        in.cost = view(qp.g);
        in.hessian = {n, h_outer.data(), h_inner.data(), h_values.data(), low_rank_view(low_rank)};
        in.trust_radius = radius;
        in.feasibility_tolerance = row_limit > 0.0 ? row_limit : options.feasibility_tol;
        in.optimality_tolerance = options.optimality_tol;
        in.price_cap = price_cap;
        // The absent bounds are infinite by now. The sides of the rows are finite, and
        // QpProblem::infinite_bound does not speak of them.
        in.infinite_bound = kInf;
        return in;
    }

    double side(Index label, NonbasicSide s) const {
        const bool low = s == NonbasicSide::kLower;
        return label < n ? (low ? lower : upper)[at(label)]
                         : (low ? row_lower : row_upper)[at(label - n)];
    }

    Index n = 0;
    Index me = 0;
    Index rows = 0;
    std::vector<KIndex> col_start; // by columns, the rows in order
    std::vector<KIndex> row_index;
    std::vector<double> values;
    std::vector<double> row_lower;
    std::vector<double> row_upper;
    std::vector<double> lower;
    std::vector<double> upper;
    std::vector<double> price_cap; // by column; empty: none
    std::vector<KIndex> h_outer;   // both triangles
    std::vector<KIndex> h_inner;
    std::vector<double> h_values;

  private:
    std::vector<KIndex> next_;

    void store_rows(const QpProblem &qp) {
        const auto each = [&qp](const auto &visit) {
            for (Index i = 0; i < qp.me(); ++i) {
                for (SpMatRM::InnerIterator it(qp.Ae, i); it; ++it) {
                    visit(i, it.col(), it.value());
                }
            }
            for (Index i = 0; i < qp.mi(); ++i) {
                for (SpMatRM::InnerIterator it(qp.Ai, i); it; ++it) {
                    visit(qp.me() + i, it.col(), it.value());
                }
            }
        };
        store(each, col_start, row_index, values);
    }
    void store_hessian(const SpMatRM &h) {
        // The rows of the upper triangle in order: each line gets its entries in increasing order,
        // those left of the diagonal from the earlier rows, then the others from its own.
        const auto each = [&h](const auto &visit) {
            for (Index i = 0; i < h.outerSize(); ++i) {
                for (SpMatRM::InnerIterator it(h, i); it; ++it) {
                    visit(it.col(), i, it.value());
                    if (it.col() != i) {
                        visit(i, it.col(), it.value());
                    }
                }
            }
        };
        store(each, h_outer, h_inner, h_values);
    }
    // `each` calls visit(index, line, value) for every entry, in the same order each time.
    template <class Each>
    void store(const Each &each, std::vector<KIndex> &start, std::vector<KIndex> &index,
               std::vector<double> &value) {
        start.assign(at(n) + 1, 0);
        each([&](Index, Index line, double) { ++start[at(line) + 1]; });
        for (std::size_t k = 0; k < at(n); ++k) {
            start[k + 1] += start[k];
        }
        index.resize(static_cast<std::size_t>(start.back()));
        value.resize(index.size());
        next_.assign(start.begin(), start.end() - 1);
        each([&](Index i, Index line, double v) {
            const auto to = static_cast<std::size_t>(next_[at(line)]++);
            index[to] = static_cast<KIndex>(i);
            value[to] = v;
        });
    }
};

bool is_point(KernelStatus s) { return s == KernelStatus::kOptimal || s == KernelStatus::kInexact; }

// Why an end of the kernel is no answer; kNone for a point and a proof, which are looked at
// further.
Refusal refusal_of(const KernelResult &r) {
    switch (r.status) {
    case KernelStatus::kOptimal:
    case KernelStatus::kInexact:
        return Refusal::kNone;
    case KernelStatus::kInfeasible:
        // Crossed bounds are settled before the kernel is asked, and no row of a QpProblem has two
        // sides that could cross.
        return r.reason == KernelReason::kFarkasCertificate ? Refusal::kNone
                                                            : Refusal::kKernelDefect;
    case KernelStatus::kSizeLimit:
        return Refusal::kSuperbasicLimit;
    case KernelStatus::kFeasible:
        return Refusal::kKernelDefect;
    case KernelStatus::kIterationLimit:
    case KernelStatus::kNumericalError:
    case KernelStatus::kNoVerdict:
        break;
    }
    switch (r.reason) {
    case KernelReason::kStopRequested:
        return Refusal::kStopped;
    case KernelReason::kTimeLimit:
        return Refusal::kTimeLimit;
    case KernelReason::kIterationCap:
    case KernelReason::kPhase1Budget:
        return Refusal::kIterationLimit;
    case KernelReason::kFeasibilityUncertified:
        return Refusal::kFeasibilityUncertified;
    case KernelReason::kInfeasibleUncertified:
        return Refusal::kInfeasibleUnproved;
    case KernelReason::kUnbounded:
    case KernelReason::kUnboundedUncertified:
        return Refusal::kUnbounded;
    case KernelReason::kBasis:
        return Refusal::kBasis;
    default:
        return Refusal::kKernelDefect;
    }
}

// The smallest double that is not below the sum; +inf if there is none, or a term was not finite.
// Nothing is rounded here but by the accumulator: with the flags of this file the compiler may drop
// a floating-point test of what a rounding has left out.
double round_up(ExactAccumulator &sum) {
    const double v = sum.value();
    if (!is_finite(v)) {
        return kInf;
    }
    sum.add_product({v}, /*negate=*/true);
    return sum.sign() == ExactSign::kPositive ? cert::succ(v) : v;
}

// The smallest double not below |sum|; +inf if the sum is not finite.
double abs_up(ExactAccumulator &sum) {
    const ExactSign sign = sum.sign();
    if (sign == ExactSign::kRefused) {
        return kInf;
    }
    if (sign == ExactSign::kZero) {
        return 0.0;
    }
    const double v = sum.value();
    if (!is_finite(v)) {
        return kInf;
    }
    sum.add_product({v}, /*negate=*/true);
    const ExactSign rest = sum.sign();
    const double mag = std::abs(v);
    if (rest == ExactSign::kZero || rest != sign) {
        return mag;
    }
    return cert::succ(mag);
}

// The largest double not above |sum|; NaN if the sum is not finite.
double abs_down(ExactAccumulator &sum) {
    const ExactSign sign = sum.sign();
    if (sign == ExactSign::kRefused) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    if (sign == ExactSign::kZero) {
        return 0.0;
    }
    const double v = sum.value();
    if (!is_finite(v)) {
        return std::numeric_limits<double>::max();
    }
    sum.add_product({v}, /*negate=*/true);
    const ExactSign rest = sum.sign();
    const double mag = std::abs(v);
    if (rest == ExactSign::kZero || rest == sign) {
        return mag;
    }
    return cert::pred(mag);
}

// With a low-rank part an upper bound of q(x); without one the smallest double not below it.
double model_above(const QpProblem &qp, const Vec &x, const LowRankHessian *low_rank) {
    ExactAccumulator twice; // x'Hx + 2 g'x; refuses what is not finite
    for (Index i = 0; i < qp.n(); ++i) {
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            const double both = 2.0 * it.value(); // the entry and its mirror image; exact
            if (it.col() != i && std::isfinite(both)) {
                twice.add_product({x(i), both, x(it.col())});
                continue;
            }
            twice.add_product({x(i), it.value(), x(it.col())});
            if (it.col() != i) {
                twice.add_product({x(i), it.value(), x(it.col())});
            }
        }
        twice.add_product({2.0, qp.g(i), x(i)});
    }
    if (low_rank != nullptr) {
        const Index nv = low_rank->vars;
        const Index p = low_rank->u->cols();
        const Index q = low_rank->v->cols();
        ExactAccumulator dot;
        if (p > 0) {
            const Mat &u = *low_rank->u;
            const Vec &theta = *low_rank->theta;
            for (Index k = 0; k < p; ++k) {
                set_inner_product(dot, u.col(k).data(), x.data(), nv);
                const double a = abs_up(dot);
                twice.add_product({theta(k), a, a});
            }
        }
        if (q > 0) {
            const Mat &v = *low_rank->v;
            for (Index j = 0; j < q; ++j) {
                set_inner_product(dot, v.col(j).data(), x.data(), nv);
                const double b = abs_down(dot);
                twice.add_product({b, b}, /*negate=*/true);
            }
        }
    }
    ExactAccumulator once;
    once.add_product({0.5, round_up(twice)}); // half of a subnormal double can be none
    return round_up(once);
}

} // namespace

const char *to_string(KernelQpRefusal r) noexcept {
    switch (r) {
    case Refusal::kNone:
        return "none";
    case Refusal::kStopped:
        return "stopped";
    case Refusal::kWindowElsewhere:
        return "window_elsewhere";
    case Refusal::kCrossedBounds:
        return "crossed_bounds";
    case Refusal::kInvalidInput:
        return "invalid_input";
    case Refusal::kIterationLimit:
        return "iteration_limit";
    case Refusal::kSuperbasicLimit:
        return "superbasic_limit";
    case Refusal::kFeasibilityUncertified:
        return "feasibility_uncertified";
    case Refusal::kInfeasibleUnproved:
        return "infeasible_unproved";
    case Refusal::kUnbounded:
        return "unbounded_or_uncertified";
    case Refusal::kBasis:
        return "basis";
    case Refusal::kKernelDefect:
        return "kernel_defect";
    case Refusal::kProofRejected:
        return "proof_rejected";
    case Refusal::kReading:
        return "reading";
    case Refusal::kInexactRefused:
        return "inexact_refused";
    case Refusal::kNotFinite:
        return "not_finite";
    case Refusal::kWorseThanZero:
        return "worse_than_zero";
    case Refusal::kTimeLimit:
        return "time_limit";
    case Refusal::kRepeatInfeasible:
        return "repeat_infeasible";
    case Refusal::kCount:
        break;
    }
    return "?";
}

ZeroStepReading read_against_zero(const QpProblem &qp, const QpSolution &answer, double tolerance,
                                  const LowRankHessian *low_rank) {
    if (answer.x.size() != qp.n() || answer.lambda_e.size() != qp.me() ||
        answer.lambda_i.size() != qp.mi()) {
        throw std::invalid_argument(fmt::format("read_against_zero: x, lambda_e and lambda_i have "
                                                "the sizes {}, {} and {}, expected {}, "
                                                "{} and {}",
                                                answer.x.size(), answer.lambda_e.size(),
                                                answer.lambda_i.size(), qp.n(), qp.me(), qp.mi()));
    }
    const cert::FpEnvGuard guard;
    ZeroStepReading out;
    out.value_hi = model_above(qp, answer.x, low_rank);
    out.read = true;
    for (Index j = 0; j < qp.n(); ++j) {
        out.read = out.read && qp.lower(j) <= 0.0 && 0.0 <= qp.upper(j);
    }
    // The activity of a row at 0 is 0, so its right-hand side is what 0 misses, exactly.
    const auto row = [&](double b, bool missed, double lambda) {
        if (!missed) {
            return;
        }
        out.missed = std::max(out.missed, std::abs(b));
        // Closing the row costs something iff -lambda b > 0. A NaN adds nothing.
        if ((lambda > 0.0 && b < 0.0) || (lambda < 0.0 && b > 0.0)) {
            // At least 0: a tiny product is rounded down to below that.
            const double price = cert::mul_dn(std::abs(lambda), std::abs(b));
            out.allowance = std::max(out.allowance, cert::add_dn(out.allowance, price));
        }
    };
    for (Index i = 0; i < qp.me(); ++i) {
        row(qp.be(i), true, answer.lambda_e(i));
    }
    for (Index i = 0; i < qp.mi(); ++i) {
        row(qp.bi(i), qp.bi(i) < 0.0, answer.lambda_i(i));
    }
    out.read = out.read && out.missed <= tolerance;
    return out;
}

struct KernelQpAdapter::Impl {
    Impl(const QpOptions &o, KernelQpAdapterOptions kernel)
        : options(o), certifies(kernel.certify), threads(kernel.threads) {}

    [[nodiscard]] bool declares_convex(const KernelQpRequest &request) const noexcept {
        return options.hessian_known_convex && request.use_declaration;
    }

    // What the next start can go on from.
    struct Kept {
        kernel::StartingLabels labels;
        Activity activity;
    };
    // What the two solves of a call have in common.
    struct Call {
        const KernelQpRequest &request;
        const KernelData &data;
        kernel::KernelInput input;
        const Vec &lower; // the box with the window, as the kernel forms it
        const Vec &upper;
        KernelQpAnswer &answer;
        Index iterations = 0;
        Index factorizations = 0;
        Vec priced{}; // the bounds as the last reading of a kInexact priced them
    };

    QpOptions options;
    bool certifies; // KernelOptions::certify_second_order
    int threads;    // KernelOptions::threads
    KernelQpCounters count;
    Shape shape;
    std::optional<basis::BasisLayer> layer;
    bool layer_forgotten = false; // it is to be started anew before the next solve
    KIndex factorizations = 0;    // of the layer, up to the last solve
    Kept kept;
    bool has_kept = false;    // otherwise `kept` is storage only
    Kept offered;             // what the last solve started with (offered_labels)
    bool has_offered = false; // otherwise `offered` is storage only
    Kept aside;               // of set_labels_aside()
    Shape aside_shape;
    bool has_aside = false; // otherwise `aside` is storage only
    // Storage from call to call. Each call writes these anew before it reads them.
    std::optional<kernel::KernelWorkspace> workspace;
    KernelData data;
    Vec box_lower; // Call::lower and Call::upper
    Vec box_upper;
    QpProblem cut; // of read_once()
    WorkingSet working{0, 0};
    std::vector<BoundState> held;
    QpSolution given;  // of read()
    KernelStart first; // of first_start()

    static const kernel::StartingLabels *labels_for(bool has, const Kept &from,
                                                    const QpSolution &seed) noexcept {
        return has && from.activity.bound_state == seed.bound_state &&
                       from.activity.ineq_active == seed.ineq_active
                   ? &from.labels
                   : nullptr;
    }

    // Labels and factors. The storage stays, which no answer depends on.
    void forget() noexcept {
        has_kept = false;
        layer_forgotten = true;
        factorizations = 0;
    }
    // After an exception.
    void drop() noexcept {
        forget();
        layer.reset();
        workspace.reset();
    }

    // KernelQpAdapter::solve in the mode that it has set.
    HVEN_ADAPTER_NOINLINE KernelQpAnswer answer(const KernelQpRequest &request);
    Refusal solve(const KernelQpRequest &request, KernelQpAnswer &answer);
    // Written into `first`.
    void first_start(const Call &c);
    Refusal run(Call &c, const KernelStart &start, KernelResult &r, QpSolution &s);
    void compare(Call &c, const QpSolution &s) const;
    Refusal repeat(Call &c, KernelResult &r, QpSolution &s);
    Refusal prove(Call &c, const KernelResult &r, QpSolution &s) const;
    Refusal read(Call &c, const KernelResult &r, QpSolution &s);
    static double decrease_of(const Call &c);
    Refusal read_once(Call &c, const KernelResult &r, QpSolution &s,
                      const std::vector<Index> &freed);
    Refusal let_go_and_read(Call &c, const KernelResult &r, QpSolution &s, QpSolution given);
    void give(Call &c, const KernelResult &r, QpSolution &&s);
    void give_last_point(const Call &c, Refusal why, KernelResult &&r) const;
    bool in_box_and_on_rows(const Call &c, const QpSolution &s) const;
};

namespace {

// The answer that an empty box has without a solve, as the walk gives it.
QpSolution empty_box(const QpProblem &qp) {
    QpSolution s;
    s.status = QpStatus::kInfeasible;
    s.x = Vec::Zero(qp.n()).cwiseMax(qp.lower).cwiseMin(qp.upper);
    s.lambda_e = Vec::Zero(qp.me());
    s.lambda_i = Vec::Zero(qp.mi());
    s.z = Vec::Zero(qp.n());
    s.bound_state.assign(at(qp.n()), BoundState::kFree);
    s.ineq_active.assign(at(qp.mi()), false);
    s.tr_active.assign(at(qp.n()), false);
    return s;
}

// The end of a solve, or the one it left, as a QpSolution: the point, the labels and the
// multipliers, which the kernel writes with g + H x = A'y + z. The sides of the window are in
// bound_state like bounds.
template <class End>
QpSolution solution_of(const KernelData &d, const Vec &lower, const Vec &upper, const End &r) {
    QpSolution s;
    const Index mi = d.rows - d.me;
    s.x = to_vec(r.x);
    s.z = to_vec(r.bound_multipliers);
    const Eigen::Map<const Vec> y(r.row_multipliers.data(),
                                  static_cast<Index>(r.row_multipliers.size()));
    s.lambda_e = -y.head(d.me);
    s.lambda_i = -y.tail(mi);
    s.bound_state.reserve(at(d.n));
    s.ineq_active.reserve(at(mi));
    const auto held = [&r](Index l) { return r.labels.state[at(l)] == LabelState::kNonbasic; };
    for (Index j = 0; j < d.n; ++j) {
        s.bound_state.push_back(lower(j) == upper(j) ? BoundState::kFixed
                                : !held(j)           ? BoundState::kFree
                                : r.labels.side[at(j)] == NonbasicSide::kLower
                                    ? BoundState::kAtLower
                                    : BoundState::kAtUpper);
    }
    for (Index i = 0; i < mi; ++i) {
        s.ineq_active.push_back(held(d.n + d.me + i));
    }
    s.tr_active.assign(at(d.n), false);
    return s;
}

// The kernel's kInexact in the reading: what failed there is marked as failed here too, although
// the reading itself may have passed it, because the kernel's limits can be the tighter ones (a
// price cap). The reason is again the first of all in the order in which a certificate names one.
// The numbers stay what the reading formed.
void lower_to(const KernelResult &r, TerminalCertificate &c) {
    using Failed = QpCertificateRefusal;
    const auto mark = [&c](Failed why) { c.failed |= 1U << static_cast<unsigned>(why); };
    const cert::CapSet caps = r.finished ? r.finished->caps.failed : cert::CapSet{};
    for (const auto &[cap, why] :
         {std::pair{cert::Cap::kRows, Failed::kRowGray}, std::pair{cert::Cap::kSign, Failed::kSign},
          std::pair{cert::Cap::kStationarity, Failed::kStationarity},
          std::pair{cert::Cap::kComplementarity, Failed::kComplementarity}}) {
        if (caps.contains(cap)) {
            mark(why);
        }
    }
    // With no limit of the finished point failed, either the last look at the rows has found one
    // missed beyond its tolerance, or the second order is what the kernel did not prove.
    if (caps.empty()) {
        mark(r.reason == KernelReason::kRowFeasibility ? Failed::kRowGray
                                                       : Failed::kSecondOrderUnverified);
    }
    for (const Failed why : {Failed::kRowStructural, Failed::kBound, Failed::kRowGray,
                             Failed::kRowAccuracyCap, Failed::kSign, Failed::kStationarity,
                             Failed::kComplementarity, Failed::kSecondOrderUnverified}) {
        if (c.fails(why)) {
            c.reason = why;
            break;
        }
    }
    c.holds = false;
}

// A side of the window is not reported as a bound (QpSolution::tr_active). Where it coincides with
// a bound of the caller, it is that bound.
void release_window(const KernelData &d, const Vec &lower, const Vec &upper, QpSolution &s) {
    for (Index j = 0; j < d.n; ++j) {
        BoundState &state = s.bound_state[at(j)];
        const bool low = lower(j) > d.lower[at(j)];
        const bool high = upper(j) < d.upper[at(j)];
        if ((state == BoundState::kAtLower && low) || (state == BoundState::kAtUpper && high) ||
            (state == BoundState::kFixed && (low || high))) {
            state = BoundState::kFree;
            s.z(j) = 0.0;
            s.tr_active[at(j)] = true;
        }
    }
}

// The reading that the caller's bounds judge: the certificate, with the signs in the caller's units
// if there are any, as in resolve_qp_inexact.
TerminalCertificate judged_reading(const QpInexactBounds &b, const QpSolution &s) {
    TerminalCertificate reading = s.certificate;
    if (b.caller_units) {
        reading.dual_sign = caller_dual_sign(b.units, s.lambda_i, s.z, s.bound_state);
    }
    return reading;
}

// The sides of variables whose multiplier has the wrong sign, for an answer that is refused for the
// absolute limit of the signs alone. The relative test of the signs holds there, so each of these
// multipliers is within the tolerance of the stationarity: without them that residual grows by no
// more. That needs `priced`, the multipliers as the reading formed them and not as the kernel gave
// them: there the one of a held side is all that the other terms leave over. The rows stay out of
// it: their multipliers go into the test of the nonlinear problem.
//
// That tolerance is relative, so with a large scale the multipliers can be large. `m` gets what the
// sides could still gain, for may_let_go. An infinite way to the other side is an infinite gain.
std::vector<Index> sides_to_free(const QpInexactBounds &b, const QpSolution &refused,
                                 const QpSolution &given, const Vec &priced, const Vec &lower,
                                 const Vec &upper, LetGoMeasure &m) {
    std::vector<Index> out;
    const TerminalCertificate reading = judged_reading(b, refused);
    if (reading.fails(QpCertificateRefusal::kSign) || !(reading.sign <= b.sign) ||
        !(reading.dual_sign > b.dual_sign)) {
        return out;
    }
    for (Index j = 0; j < priced.size(); ++j) {
        const BoundState state = given.bound_state[at(j)];
        if ((state == BoundState::kAtLower && priced(j) < 0.0) ||
            (state == BoundState::kAtUpper && priced(j) > 0.0)) {
            out.push_back(j);
        }
    }
    const cert::FpEnvGuard guard;
    for (const Index j : out) {
        const double wrong = std::abs(priced(j));
        m.multiplier = std::max(m.multiplier, wrong);
        m.gain = cert::add_up(m.gain, cert::mul_up(wrong, cert::sub_up(upper(j), lower(j))));
    }
    m.relative = m.multiplier / reading.data_scale;
    return out;
}

// Rounded against the answer. The gain is above 0, so without a decrease it is too large; and so it
// is if it is not finite, for the other side of the comparison always is or is below 0.
bool may_let_go(const LetGoMeasure &m) {
    const cert::FpEnvGuard guard;
    return m.gain <= cert::mul_dn(kLetGoShare, m.decrease);
}

// A refusal that says something about the data, about the call or about the kernel itself, and not
// that a proof was missing at the point where the kernel stood.
bool puts_point_in_doubt(Refusal why) {
    switch (why) {
    case Refusal::kNone:
    case Refusal::kStopped:
    case Refusal::kTimeLimit:
    case Refusal::kWindowElsewhere:
    case Refusal::kCrossedBounds:
    case Refusal::kInvalidInput:
    case Refusal::kUnbounded:
    case Refusal::kKernelDefect:
    case Refusal::kNotFinite:
    case Refusal::kCount:
        return true;
    case Refusal::kIterationLimit:
    case Refusal::kSuperbasicLimit:
    case Refusal::kFeasibilityUncertified:
    case Refusal::kInfeasibleUnproved:
    case Refusal::kBasis:
    case Refusal::kProofRejected:
    case Refusal::kReading:
    case Refusal::kInexactRefused:
    case Refusal::kWorseThanZero:
    case Refusal::kRepeatInfeasible:
        break;
    }
    return false;
}

// With a proof of infeasibility, the end that it is about: the point and the labels, moved out
// before the workspace takes the result back. A point that is not finite or has a wrong size
// gives none.
void move_infeasible_end(const KernelData &d, KernelResult &r, std::optional<KernelStart> &out) {
    const std::size_t labels = at(d.n + d.rows);
    if (r.x.size() != at(d.n) || r.labels.state.size() != labels ||
        r.labels.side.size() != labels || !all_finite(r.x.data(), r.x.size())) {
        return;
    }
    KernelStart start;
    start.kind = StartKind::kWarm;
    start.x = std::move(r.x);
    start.labels.state = std::move(r.labels.state);
    start.labels.side = std::move(r.labels.side);
    out = std::move(start);
}

// From x = 0, with the equality rows and those sides that held `r` and are 0 themselves.
KernelStart start_from_zero(const KernelData &d, const KernelResult &r) {
    KernelStart start;
    start.kind = StartKind::kSeeded;
    start.labels = r.labels;
    for (Index l = 0; l < d.n + d.rows; ++l) {
        LabelState &state = start.labels.state[at(l)];
        if (l >= d.n && l < d.n + d.me) {
            state = LabelState::kNonbasic;
        } else if (state != LabelState::kNonbasic || d.side(l, start.labels.side[at(l)]) != 0.0) {
            state = LabelState::kBasic; // not held
        }
    }
    return start;
}

} // namespace

void KernelQpAdapter::Impl::first_start(const Call &c) {
    KernelStart &start = first;
    start.kind = StartKind::kCold;
    start.x.clear();
    start.labels.state.clear();
    start.labels.side.clear();
    const KernelData &d = c.data;
    if (const KernelStart *offered = c.request.start; offered != nullptr) {
        const std::size_t labels = at(d.n + d.rows);
        const auto basic = static_cast<Index>(std::count(
            offered->labels.state.begin(), offered->labels.state.end(), LabelState::kBasic));
        if (offered->x.size() == at(d.n) && offered->labels.state.size() == labels &&
            offered->labels.side.size() == labels &&
            all_finite(offered->x.data(), offered->x.size()) && basic <= d.rows) {
            start.kind = StartKind::kWarm;
            start.x = offered->x;
            start.labels = offered->labels;
            return;
        }
        c.answer.start_refused = true;
    }
    const QpSolution *seed = c.request.seed;
    if (seed == nullptr) {
        return;
    }
    if (seed->x.size() == d.n) {
        start.x.assign(seed->x.data(), seed->x.data() + d.n);
    }
    if (c.request.start_x != nullptr) {
        start.x.assign(c.request.start_x->data(), c.request.start_x->data() + d.n);
    }
    const bool bounds = static_cast<Index>(seed->bound_state.size()) == d.n;
    const bool rows = static_cast<Index>(seed->ineq_active.size()) == d.rows - d.me;
    if (!bounds && !rows) {
        return;
    }
    if (const kernel::StartingLabels *labels =
            bounds && rows ? labels_for(has_offered, offered, *seed) : nullptr) {
        start.kind = StartKind::kWarm;
        start.labels = *labels;
        return;
    }
    start.kind = StartKind::kSeeded;
    start.labels.state.assign(at(d.n + d.rows), LabelState::kBasic);
    start.labels.side.assign(at(d.n + d.rows), NonbasicSide::kLower);
    const auto hold = [&start](Index label, NonbasicSide side) {
        start.labels.state[at(label)] = LabelState::kNonbasic;
        start.labels.side[at(label)] = side;
    };
    for (Index j = 0; bounds && j < d.n; ++j) {
        const BoundState state = seed->bound_state[at(j)];
        if (state == BoundState::kAtLower || state == BoundState::kAtUpper) {
            hold(j, state == BoundState::kAtLower ? NonbasicSide::kLower : NonbasicSide::kUpper);
        }
    }
    for (Index i = 0; i < d.me; ++i) {
        hold(d.n + i, NonbasicSide::kLower);
    }
    for (Index i = d.me; rows && i < d.rows; ++i) {
        if (seed->ineq_active[at(i - d.me)]) {
            hold(d.n + i, NonbasicSide::kUpper);
        }
    }
}

// One solve. kNone: `s` is a point with its multipliers, or an end with a proof.
Refusal KernelQpAdapter::Impl::run(Call &c, const KernelStart &start, KernelResult &r,
                                   QpSolution &s) {
    kernel::KernelOptions o;
    o.max_iterations = static_cast<KIndex>(options.max_iterations.value_or(0));
    o.stop = c.request.stop;
    o.deadline = c.request.deadline;
    // No trace: the kernel would call it in the mode of this file, not in that of the caller.
    o.leave_points = c.request.leave_points;
    o.certify_second_order = certifies;
    o.threads = threads;
#ifdef HVEN_TESTING
    if (testing::KernelQpAdapterSeam::on_options) {
        testing::KernelQpAdapterSeam::on_options(o);
    }
#endif
    if (!layer.has_value()) {
        layer.emplace(o.basis);
        factorizations = 0;
    } else if (layer_forgotten) {
        layer->restart(o.basis);
    }
    layer_forgotten = false;
    if (!workspace.has_value()) {
        workspace.emplace();
    }
    KernelQpAnswer &a = c.answer;
    ++a.solves;
    try {
#ifdef HVEN_TESTING
        if (testing::KernelQpAdapterSeam::on_input) {
            testing::KernelQpAdapterSeam::on_input(c.input);
        }
#endif
        r = kernel::minimize(c.input, start, o, *layer, *workspace);
#ifdef HVEN_TESTING
        if (testing::KernelQpAdapterSeam::on_result) {
            testing::KernelQpAdapterSeam::on_result(a.solves, r);
        }
#endif
    } catch (const std::invalid_argument &) {
        drop();
        r = {};
        return Refusal::kInvalidInput;
    }
    const KIndex made = r.factor.working_factorizations + r.factor.rank_factorizations;
    c.iterations += static_cast<Index>(r.iterations);
    c.factorizations += static_cast<Index>(made - factorizations);
    factorizations = made;

    const auto stopped_from = [](KernelReason why) {
        if (why == KernelReason::kStopRequested) {
            return Refusal::kStopped;
        }
        if (why == KernelReason::kTimeLimit) {
            return Refusal::kTimeLimit;
        }
        return Refusal::kNone;
    };
    a.status = r.status;
    a.reason = r.reason;
    a.stopped_by = stopped_from(r.reason);
    if (a.stopped_by == Refusal::kNone && r.replaced) {
        a.stopped_by = stopped_from(r.replaced->reason);
    }
    a.basis_reason = r.basis_reason;
    a.report = r.finished ? r.finished->report : cert::SecondOrder::kUnverified;
    a.columns_aside = r.finished ? static_cast<Index>(r.finished->evidence.columns_aside) : 0;
    a.superbasics = static_cast<Index>(r.superbasics);
    a.iterations = c.iterations;
    a.factorizations = c.factorizations;
    a.basic_structurals = 0;
    for (std::size_t j = 0; j < std::min(at(c.data.n), r.labels.state.size()); ++j) {
        a.basic_structurals += r.labels.state[j] == LabelState::kBasic ? 1 : 0;
    }
    a.searched = r.search;
    a.fall_since_left = r.fall_since_left;
    a.left_end.reset();
    if (r.left_end) {
        a.left_end = solution_of(c.data, c.lower, c.upper, *r.left_end);
        release_window(c.data, c.lower, c.upper, *a.left_end);
    }
    a.search = r.finished ? r.finished->search : kernel::DescentSearch::kNotAsked;
    if (r.status == KernelStatus::kNumericalError ||
        (r.replaced && r.replaced->status == KernelStatus::kNumericalError)) {
        forget(); // also where the error is not the end that is returned
    }
    if (const Refusal why = refusal_of(r); why != Refusal::kNone) {
        return why;
    }
    s = solution_of(c.data, c.lower, c.upper, r);
    return all_finite(s.x) && all_finite(s.lambda_e) && all_finite(s.lambda_i) && all_finite(s.z)
               ? Refusal::kNone
               : Refusal::kNotFinite;
}

void KernelQpAdapter::Impl::compare(Call &c, const QpSolution &s) const {
    c.answer.zero = read_against_zero(
        c.request.qp, s, std::max(options.feasibility_tol, c.request.nlp_feasibility_tol),
        c.request.low_rank);
    c.answer.zero.read = c.answer.zero.read && c.request.compare_with_zero;
}

// The first point failed against 0. Each way out has its counter.
//
// Where 0 meets every row it is tried itself first, with the labels and the multipliers of that
// point. The value is 0 there, exactly, and everything else is asked of it that is asked of an
// answer: the tests of the kernel, the word on the second order and the reading, with the bounds of
// the caller where that makes it inexact. If one of them refuses it, the problem is solved again
// from 0, as it is where 0 misses a row.
Refusal KernelQpAdapter::Impl::repeat(Call &c, KernelResult &r, QpSolution &s) {
    ++count.zero_failed;
    c.answer.zero_first_excess = c.answer.zero.excess();
    if (c.answer.zero.missed == 0.0 && kernel::move_end_to_zero(c.input, r)) {
        c.answer.report = r.finished->report;
        s = solution_of(c.data, c.lower, c.upper, r);
        compare(c, s);
        if (read_once(c, r, s, {}) == Refusal::kNone) {
            ++count.zero_repaired;
            return Refusal::kNone;
        }
        c.answer.solution = {}; // the certificate of a refused reading
    }
    c.answer.zero = {};
    Refusal why = run(c, start_from_zero(c.data, r), r, s);
    if (why == Refusal::kNone && r.status == KernelStatus::kInfeasible) {
        ++count.zero_repeat_infeasible;
        return Refusal::kRepeatInfeasible;
    }
    if (!is_point(r.status)) {
        ++count.zero_repeat_no_point;
        return why;
    }
    bool holds = false;
    if (why == Refusal::kNone) {
        compare(c, s);
        holds = c.answer.zero.holds();
        if (!holds && c.answer.zero.missed == 0.0) {
            ++count.zero_failed_again;
            return Refusal::kWorseThanZero;
        }
        why = read(c, r, s);
    }
    ++(why != Refusal::kNone ? count.zero_repeat_refused
       : holds               ? count.zero_repaired
                             : count.zero_given_unproved);
    return why;
}

Refusal KernelQpAdapter::Impl::prove(Call &c, const KernelResult &r, QpSolution &s) const {
    const QpProblem &qp = c.request.qp;
    // The proof has signs of its own: y as it is, y >= 0 on the rows with an upper side only.
    const Vec y = to_vec(r.multipliers);
    Vec proof_e = y.head(qp.me());
    Vec proof_i = y.tail(qp.mi());
    cert::FarkasInput in;
    in.ae = cert::csr_view(qp.Ae);
    in.be = view(qp.be);
    in.ai = cert::csr_view(qp.Ai);
    in.bi = view(qp.bi);
    in.lower = view(c.lower);
    in.upper = view(c.upper);
    in.y_e = view(proof_e);
    in.y_i = view(proof_i);
    // The verifier would read a negative entry of y_i as 0, and this vector is given out.
    if (!(proof_i.array() >= 0.0).all() ||
        cert::verify_farkas_exact(in).verdict != cert::FarkasVerdict::kCertified) {
        return Refusal::kProofRejected;
    }
    in.lower = c.data.lower;
    in.upper = c.data.upper;
    c.answer.without_window =
        cert::verify_farkas_exact(in).verdict == cert::FarkasVerdict::kCertified;
    s.status = QpStatus::kInfeasible;
    s.lambda_e.setZero();
    s.lambda_i.setZero();
    s.z.setZero();
    release_window(c.data, c.lower, c.upper, s);
    c.answer.solution = std::move(s);
    c.answer.proof_e = std::move(proof_e);
    c.answer.proof_i = std::move(proof_i);
    return Refusal::kNone;
}

// One reading, with the sides in `freed` not held. A side of the window among them is still handed
// back as one, so that the caller sees that the step is at its limit.
Refusal KernelQpAdapter::Impl::read_once(Call &c, const KernelResult &r, QpSolution &s,
                                         const std::vector<Index> &freed) {
    cut = c.request.qp;
    cut.lower = c.lower;
    cut.upper = c.upper;
    WorkingSet &ws = working;
    ws.reset(c.data.n, c.request.qp.mi());
    ws.bound_state() = s.bound_state;
    for (const Index j : freed) {
        BoundState &state = s.bound_state[at(j)];
        const bool window = state == BoundState::kAtLower ? c.lower(j) > c.data.lower[at(j)]
                                                          : c.upper(j) < c.data.upper[at(j)];
        ws.bound_state()[at(j)] = BoundState::kFree;
        if (!window) {
            state = BoundState::kFree;
        }
    }
    held = s.bound_state;
    for (Index i = 0; i < c.request.qp.mi(); ++i) {
        if (s.ineq_active[at(i)]) {
            ws.add_ineq(i);
        }
    }
    const cert::SecondOrder report = c.answer.report;
    // The first two speak of H alone. The others speak of the sides that hold: with one let go
    // there are more directions than they have looked at, and at a point that fails a first-order
    // test they are not used either, whether a certificate was asked for or not.
    const bool of_the_sides =
        report == cert::SecondOrder::kCertified || report == cert::SecondOrder::kIndicated;
    const bool second_order = report == cert::SecondOrder::kConvex ||
                              report == cert::SecondOrder::kDeclared ||
                              (of_the_sides && r.status == KernelStatus::kOptimal && freed.empty());
    Vec z;
    QpOptions reading = options;
    reading.hessian_known_convex = c.input.convex_declared;
    s.certificate = terminal_certificate(cut, ws, s.x, s.lambda_e, s.lambda_i, s.z, reading, kInf,
                                         -1, second_order, &z, c.request.low_rank);
#ifdef HVEN_TESTING
    if (testing::KernelQpAdapterSeam::on_reading) {
        testing::KernelQpAdapterSeam::on_reading(!freed.empty(), s.certificate);
    }
#endif
    // The certificate divides by its scale and by the value, and an infinite divisor makes 0 of an
    // error of any size. The scale is infinite only if an entry of H x is, and then x'H x is not
    // finite either.
    const double value = cut.g.dot(s.x) + 0.5 * s.certificate.curvature;
    if (!is_finite(value)) {
        return Refusal::kNotFinite;
    }
    // kOptimal needs both: the strict tests of the kernel and this reading, which is rounded and in
    // some of its limits wider. It can lower what the kernel has said and never raise it.
    if (r.status == KernelStatus::kInexact) {
        count.inexact_read_optimal += freed.empty() && s.certificate.holds ? 1 : 0;
        lower_to(r, s.certificate);
    }
    const auto refuse = [&](Refusal why) {
        c.answer.solution.certificate = s.certificate;
        return why;
    };
    if (!s.certificate.holds && !certificate_reason_is_inexact(s.certificate.reason)) {
        return refuse(Refusal::kReading);
    }
    // To let a side go makes no condition better. If the reading says so all the same, it is not
    // kOptimal by that.
    if (s.certificate.holds && !freed.empty()) {
        return refuse(Refusal::kInexactRefused);
    }
    s.status = s.certificate.holds ? QpStatus::kOptimal : QpStatus::kInexact;
    if (s.status == QpStatus::kInexact) {
        // The caller judges it by the numbers of the reading, so it gets what was read: the bounds
        // as priced there, also of a variable on a bound at which the kernel does not hold it.
        if (!all_finite(z)) {
            return Refusal::kNotFinite;
        }
        c.priced = z;
        s.z = std::move(z);
        (void)certified_bound_export(cut, s.x, s.z, s.bound_state);
        for (Index j = 0; j < c.data.n; ++j) {
            if (s.bound_state[at(j)] != held[at(j)]) {
                s.bound_exports.push_back(j);
            }
        }
    }
    release_window(c.data, c.lower, c.upper, s);
    if (s.status == QpStatus::kInexact) {
        s.inexact_reason = public_inexact_reason(s.certificate.reason);
        if (const QpInexactBounds *b = c.request.inexact;
            b != nullptr &&
            qp_inexact_verdict(judged_reading(*b, s), *b) != QpInexactVerdict::kAccepted) {
            return refuse(Refusal::kInexactRefused);
        }
    }
    give(c, r, std::move(s));
    return Refusal::kNone;
}

// The reading `s`, as the answer of the call.
void KernelQpAdapter::Impl::give(Call &c, const KernelResult &r, QpSolution &&s) {
    const bool whole = c.request.low_rank == nullptr; // else qp.H is only a part of the Hessian
    s.second_order = make_second_order_report(
        whole ? qp_convexity_basis(c.request.qp) : std::nullopt, std::nullopt,
        s.certificate.weakly_active, c.input.convex_declared);
    count.optimal_read_inexact +=
        r.status == KernelStatus::kOptimal && s.status == QpStatus::kInexact ? 1 : 0;
    kept.labels = r.labels;
    // A side of the window is no bound: such a variable starts free in the next call.
    for (Index j = 0; j < c.data.n; ++j) {
        LabelState &state = kept.labels.state[at(j)];
        if (s.tr_active[at(j)] && state == LabelState::kNonbasic) {
            state = LabelState::kSuperbasic;
        }
    }
    kept.activity.bound_state = s.bound_state;
    kept.activity.ineq_active = s.ineq_active;
    has_kept = true;
    c.answer.solution = std::move(s);
}

// The decrease of the model that the step of a main subproblem promises: from the value 0 at x = 0
// to that of the point last compared with 0, rounded down.
//
// Where the caller says that 0 is no reference, the value at x is no measure of the step: in an
// elastic problem it contains the cost of the slacks and is above 0 for good steps too, because 0
// misses the rows that the slacks are there for. The price of closing these rows is added then, to
// first order and rounded down (ZeroStepReading::allowance). It is at most what the slacks that
// close them at x = 0 would cost as long as no multiplier is larger than the weight of the slacks.
// If one is, the sum can be more than the step has gained, and too few answers are refused here.
// For an answer that stands the test can only refuse. A refused rung is taken by it
// (take_lower_step), and there a multiplier above the weight can show a gain that is none.
double KernelQpAdapter::Impl::decrease_of(const Call &c) {
    const cert::FpEnvGuard guard;
    const ZeroStepReading &zero = c.answer.zero;
    return cert::sub_dn(c.request.compare_with_zero ? 0.0 : zero.allowance, zero.value_hi);
}

Refusal KernelQpAdapter::Impl::read(Call &c, const KernelResult &r, QpSolution &s) {
    const QpInexactBounds *b = c.request.inexact;
    if (b != nullptr) {
        given = s;
    }
    Refusal why = read_once(c, r, s, {});
    if (why != Refusal::kInexactRefused) {
        return why;
    }
    why = let_go_and_read(c, r, s, std::move(given));
    // Without compare_with_zero the slacks are there to be paid for, and a step that is lower by
    // the estimate of decrease_of is of use however far it is from a minimizer.
    if (why != Refusal::kNone && c.request.take_lower_step && !c.request.compare_with_zero &&
        decrease_of(c) > 0.0) {
        c.answer.taken_refused = true;
        give(c, r, std::move(s));
        return Refusal::kNone;
    }
    return why;
}

// The reading `s` was refused as inexact: once more from `given`, with sides let go.
Refusal KernelQpAdapter::Impl::let_go_and_read(Call &c, const KernelResult &r, QpSolution &s,
                                               QpSolution given) {
    const QpInexactBounds *b = c.request.inexact;
    const Refusal why = Refusal::kInexactRefused;
    LetGoMeasure measure;
    std::vector<Index> freed = sides_to_free(*b, s, given, c.priced, c.lower, c.upper, measure);
    if (freed.empty()) {
        return why;
    }
    measure.decrease = decrease_of(c);
    c.answer.let_go = measure;
    if (!may_let_go(measure)) {
        ++count.signs_too_dear;
        return why;
    }
    // Off its side by whatever amount, the variable has an error of the complementarity that would
    // be gone with the multiplier. The kernel puts a held variable on its side exactly.
    if (!std::all_of(freed.begin(), freed.end(), [&](Index j) {
            const bool low = given.bound_state[at(j)] == BoundState::kAtLower;
            return given.x(j) == (low ? c.lower : c.upper)(j);
        })) {
        ++count.signs_off_side;
        return why;
    }
    const Refusal again = read_once(c, r, given, freed);
    if (again == Refusal::kNone) {
        ++count.signs_freed;
        c.answer.sides_let_go = std::move(freed);
    }
    return again;
}

Refusal KernelQpAdapter::Impl::solve(const KernelQpRequest &request, KernelQpAnswer &answer) {
    const QpProblem &qp = request.qp;
    if (shape != shape_of(qp)) {
        forget();
        shape = shape_of(qp);
    }
    // `kept` is set anew by an answer; what it held is what this solve is offered.
    std::swap(kept, offered);
    has_offered = std::exchange(has_kept, false);
    // The walk's rule for an empty box, decided exactly.
    bool near = false;
    for (Index j = 0; j < qp.n(); ++j) {
        switch (cert::read_pair(qp.lower(j), qp.upper(j), options.feasibility_tol)) {
        case cert::PairOrder::kCrossed:
            answer.solution = empty_box(qp);
            answer.without_window = true;
            return Refusal::kNone;
        case cert::PairOrder::kNear:
            near = true;
            break;
        case cert::PairOrder::kOrdered:
            break;
        }
    }
    if (near) {
        return Refusal::kCrossedBounds;
    }

    data.read(qp);
    data.read_price_caps(request);
    box_lower.resize(data.n);
    box_upper.resize(data.n);
    Call c{request,
           data,
           data.input(qp, options, request.radius, request.row_limit, request.low_rank),
           box_lower,
           box_upper,
           answer};
    c.input.convex_declared = declares_convex(request);
    const bool window = is_finite(request.radius);
    const Vec *centre = window && request.seed != nullptr ? &request.seed->x : nullptr;
    for (Index j = 0; j < data.n; ++j) {
        const double lower = data.lower[at(j)];
        const double upper = data.upper[at(j)];
        if (centre != nullptr && centre->size() == data.n &&
            !(std::clamp((*centre)(j), lower, upper) == std::clamp(0.0, lower, upper))) {
            return Refusal::kWindowElsewhere;
        }
        const cert::Window w = window ? cert::window_around_origin(lower, upper, request.radius)
                                      : cert::Window{lower, upper};
        box_lower(j) = w.lower;
        box_upper(j) = w.upper;
        answer.window_cuts = answer.window_cuts || w.lower > lower || w.upper < upper;
    }

    first_start(c);
    const KernelStart &start = first;
#ifdef HVEN_TESTING
    if (testing::KernelQpAdapterSeam::on_start) {
        testing::KernelQpAdapterSeam::on_start(start);
    }
#endif
    answer.start = start.kind;
    ++(start.kind == StartKind::kCold     ? count.cold
       : start.kind == StartKind::kSeeded ? count.seeded
                                          : count.warm);
    KernelResult r;
    QpSolution s;
    Refusal why = run(c, start, r, s);
    if (why == Refusal::kNone) {
        if (r.status == KernelStatus::kInfeasible) {
            why = prove(c, r, s);
            if (why == Refusal::kNone) {
                move_infeasible_end(c.data, r, answer.infeasible_end);
            }
        } else {
            compare(c, s);
            count.zero_read += answer.zero.read ? 1 : 0;
            why = !answer.zero.read || answer.zero.holds() ? read(c, r, s) : repeat(c, r, s);
        }
    }
    if (why == Refusal::kNone) {
        answer.solution.counters.minor_iters = c.iterations;
        answer.solution.counters.factorizations = c.factorizations;
    } else if (request.give_last_point) {
        give_last_point(c, why, std::move(r));
    }
    // After the last reading of the result.
    if (workspace.has_value()) {
        workspace->take_back(std::move(r));
    }
    return why;
}

// KernelQpAnswer::last_point. The multipliers are left out of the reading as they are left out of
// the result: only its tests of the rows and the bounds are asked, those that an answer has to
// pass.
void KernelQpAdapter::Impl::give_last_point(const Call &c, Refusal why, KernelResult &&r) const {
    const KernelData &d = c.data;
    const std::size_t labels = at(d.n + d.rows);
    if (r.labels.state.size() != labels || r.labels.side.size() != labels) {
        return;
    }
    const bool whole = r.x.size() == at(d.n);
    r.x.resize(at(d.n));
    r.row_multipliers.assign(at(d.rows), 0.0);
    r.bound_multipliers.assign(at(d.n), 0.0);
    QpSolution s = solution_of(d, c.lower, c.upper, r);
    if (!whole || puts_point_in_doubt(why) || !all_finite(s.x) || !in_box_and_on_rows(c, s)) {
        s.x.setZero();
        s.x_stands_in = true;
    }
    release_window(d, c.lower, c.upper, s);
    s.status = QpStatus::kNumericalError;
    c.answer.last_point = std::move(s);
}

bool KernelQpAdapter::Impl::in_box_and_on_rows(const Call &c, const QpSolution &s) const {
    QpProblem cut = c.request.qp;
    cut.lower = c.lower;
    cut.upper = c.upper;
    const TerminalCertificate reading = terminal_certificate(
        cut, WorkingSet(c.data.n, cut.mi()), s.x, s.lambda_e, s.lambda_i, s.z, options, kInf, -1,
        /*inertia_trusted=*/false, nullptr, c.request.low_rank);
    return is_finite(cut.g.dot(s.x) + 0.5 * reading.curvature) &&
           !reading.fails(QpCertificateRefusal::kRowStructural) &&
           !reading.fails(QpCertificateRefusal::kRowGray) &&
           !reading.fails(QpCertificateRefusal::kBound);
}

KernelQpAdapter::KernelQpAdapter(const QpOptions &options, KernelQpAdapterOptions kernel) {
    const auto positive = [](double v) { return is_finite(v) && v > 0.0; };
    if (!positive(options.feasibility_tol) || !positive(options.optimality_tol)) {
        throw std::invalid_argument(
            fmt::format("KernelQpAdapter: the tolerances must be finite and > 0, got {} and {}",
                        options.feasibility_tol, options.optimality_tol));
    }
    if (options.max_iterations.has_value() && *options.max_iterations < 1) {
        throw std::invalid_argument(fmt::format(
            "KernelQpAdapter: max_iterations must be >= 1, got {}", *options.max_iterations));
    }
    impl_ = std::make_unique<Impl>(options, kernel);
}
KernelQpAdapter::~KernelQpAdapter() = default;
KernelQpAdapter::KernelQpAdapter(KernelQpAdapter &&) noexcept = default;
KernelQpAdapter &KernelQpAdapter::operator=(KernelQpAdapter &&) noexcept = default;

KernelQpAnswer KernelQpAdapter::Impl::answer(const KernelQpRequest &request) {
    has_offered = false; // a call that throws before solve() offers no labels
    if (!(request.radius >= 0.0)) {
        throw std::invalid_argument(
            fmt::format("KernelQpAdapter::solve: the radius must be >= 0, got {}", request.radius));
    }
    if (!(request.nlp_feasibility_tol >= 0.0) || !is_finite(request.nlp_feasibility_tol)) {
        throw std::invalid_argument(fmt::format(
            "KernelQpAdapter::solve: nlp_feasibility_tol must be finite and >= 0, got {}",
            request.nlp_feasibility_tol));
    }
    if (!(request.row_limit >= 0.0) || !is_finite(request.row_limit)) {
        throw std::invalid_argument(
            fmt::format("KernelQpAdapter::solve: row_limit must be finite and >= 0, got {}",
                        request.row_limit));
    }
    request.qp.validate();
    request.qp.validate_values("KernelQpAdapter::solve");
    if (request.low_rank != nullptr) {
        (void)check_low_rank_hessian(*request.low_rank);
        if (request.low_rank->vars > request.qp.n()) {
            throw std::invalid_argument(
                fmt::format("KernelQpAdapter::solve: low_rank vars = {} exceeds qp.n() = {}",
                            request.low_rank->vars, request.qp.n()));
        }
    }
    if (request.seed != nullptr) {
        validate_bound_states(request.seed->bound_state, "KernelQpAdapter::solve: the seed");
    }
    if (request.start_x != nullptr) {
        if (request.seed == nullptr) {
            throw std::invalid_argument("KernelQpAdapter::solve: start_x requires a seed");
        }
        if (request.start != nullptr) {
            throw std::invalid_argument(
                "KernelQpAdapter::solve: start_x cannot be combined with request.start");
        }
        if (request.start_x->size() != request.qp.n() || !all_finite(*request.start_x)) {
            throw std::invalid_argument(
                "KernelQpAdapter::solve: start_x must have n finite entries");
        }
    }

    KernelQpAnswer answer;
    const KernelQpCounters before = count;
    try {
        answer.refusal = solve(request, answer);
    } catch (...) {
        drop();
        count = before;
        throw;
    }
    if (!answer.usable()) { // the limit is no arithmetic failure
        answer.solution.status = answer.refusal == Refusal::kIterationLimit
                                     ? QpStatus::kIterationLimit
                                     : QpStatus::kNumericalError;
    } else if (answer.zero.read) {
        answer.against_zero =
            answer.zero.holds() ? ZeroComparison::kHolds : ZeroComparison::kUnproved;
    }
    ++count.asked;
    if (!answer.usable()) {
        ++count.refused[static_cast<std::size_t>(answer.refusal)];
    } else {
        ++(answer.solution.status == QpStatus::kOptimal   ? count.optimal
           : answer.solution.status == QpStatus::kInexact ? count.inexact
                                                          : count.infeasible);
    }
    return answer;
}

KernelQpAnswer KernelQpAdapter::solve(const KernelQpRequest &request) {
    const cert::SolveFpGuard guard;
    return impl_->answer(request);
}

bool KernelQpAdapter::declares_convex(const KernelQpRequest &request) const noexcept {
    return impl_->declares_convex(request);
}

void KernelQpAdapter::set_labels_aside() {
    impl_->has_aside = impl_->has_kept;
    if (impl_->has_kept) {
        impl_->aside = impl_->kept;
        impl_->aside_shape = impl_->shape;
    }
}
void KernelQpAdapter::put_back_labels() noexcept {
    std::swap(impl_->kept, impl_->aside);
    impl_->has_kept = std::exchange(impl_->has_aside, false) && impl_->aside_shape == impl_->shape;
}

const KernelQpCounters &KernelQpAdapter::counters() const noexcept { return impl_->count; }
const kernel::StartingLabels *KernelQpAdapter::warm_labels(const QpSolution &seed) const noexcept {
    return Impl::labels_for(impl_->has_kept, impl_->kept, seed);
}

const kernel::StartingLabels *
KernelQpAdapter::offered_labels(const QpSolution &seed) const noexcept {
    return Impl::labels_for(impl_->has_offered, impl_->offered, seed);
}

void KernelQpAdapter::forget() noexcept { impl_->forget(); }

bool KernelQpAdapter::keeps_labels() const noexcept { return impl_->has_kept; }

} // namespace hven::detail

#ifdef HVEN_TESTING
namespace hven::detail::testing {
thread_local decltype(KernelQpAdapterSeam::on_result) KernelQpAdapterSeam::on_result{};
thread_local decltype(KernelQpAdapterSeam::on_reading) KernelQpAdapterSeam::on_reading{};
thread_local decltype(KernelQpAdapterSeam::on_start) KernelQpAdapterSeam::on_start{};
thread_local decltype(KernelQpAdapterSeam::on_input) KernelQpAdapterSeam::on_input{};
thread_local decltype(KernelQpAdapterSeam::on_options) KernelQpAdapterSeam::on_options{};
} // namespace hven::detail::testing
#endif
