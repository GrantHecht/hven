// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// second_order_certificate.cpp -- KernelOptions::certify_second_order: the answer of a solve that
// rests on a factorization in double precision is read once more, with an error bound for every
// number, in a solve object of its own (solve.h).
//
// The second object never iterates and shares nothing that it could change: it has its own copy of
// the problem, layer, factors, vectors, counters and floating-point guard, and no trace. Of the
// caller it reads the stop flag and the time limit, and gives up where one stands. It gives one bit
// back. So whatever happens in it, the answer, the labels and the factors that the next solve
// starts from are those of a solve without it, and the word is the stronger one or what it was.

#include <algorithm>
#include <cstddef>
#include <vector>

#include "solve.h"

namespace hven::detail::kernel {

void Solve::certify_answer() noexcept {
    // A label that is weakly held keeps the certificate away, whatever the curvature is.
    if (out_.status != KernelStatus::kOptimal || stop_cause() ||
        out_.finished->report != cert::SecondOrder::kIndicated ||
        !out_.finished->weakly_held.empty()) {
        return;
    }
    try {
        KernelProblem problem = p_;
        KernelOptions options;
        options.basis = options_.basis;
        options.basis.certify_always = true;
        options.superbasic_limit = options_.superbasic_limit;
        options.stop = options_.stop;
        options.deadline = options_.deadline;
        KernelResult result;
        basis::BasisLayer layer(options.basis);
        KernelWorkspace::Impl memory;
        cert::SolveFpGuard guard;
        if (Solve(problem, options, result, layer, guard, memory).certifies(*this) &&
            guard.holds()) {
            out_.finished->report = cert::SecondOrder::kCertified;
        }
    } catch (...) { // the word stays what it was
    }
}

bool Solve::certifies(const Solve &other) {
    x_ = other.x_;
    side_ = other.side_;
    shift_ = other.shift_;
    target_ = other.target_;
    layer_upper_ = other.layer_upper_;
    before_move_ = other.before_move_;
    tested_y_ = other.out_.row_multipliers;
    tested_z_ = other.out_.bound_multipliers;
    out_.finished = other.out_.finished;
    const std::vector<LabelState> labels(other.states().begin(), other.states().end());

    two_.on = true;
    activity_.assign(at(m_), 0.0);
    cost_.assign(at(total()), 0.0);
    rhs_.assign(at(m_), 0.0);
    pi_.assign(at(m_), 0.0);
    by_position_.assign(at(m_), 0.0);
    prepare_multipliers();
    refresh_activity();
    if (!read_gradient()) { // the costs that a factorization reads
        return false;
    }
    // No weakly held label: what is still temporary is a variable in no term, or a row with equal
    // sides. The layer begins with it as a free one.
    out_.labels.state = labels;
    std::replace(out_.labels.state.begin(), out_.labels.state.end(), LabelState::kTemporary,
                 LabelState::kSuperbasic);
    if (m_ > 0) {
        if (stop_cause()) {
            return false;
        }
        started_ = true;
        if (!absorb(layer_.start(p_.matrix(), layer_box(), out_.labels.state, point(),
                                 superbasic_limit(), basis::SeedOrigin::kNew))) {
            return false;
        }
    }
    for (Index l = 0; l < total(); ++l) {
        if (labels[at(l)] == LabelState::kTemporary && !relabel(l, LabelState::kTemporary)) {
            return false;
        }
    }
    if (!std::equal(labels.begin(), labels.end(), states().begin()) ||
        read_multipliers() != Work::kGoOn) {
        return false;
    }
    read_standing(before_);
    if (stop_cause()) {
        return false;
    }
    BasisReason unread = BasisReason::kNone;
    return read_second_order(before_, unread) == Work::kGoOn &&
           out_.finished->report == cert::SecondOrder::kCertified;
}

} // namespace hven::detail::kernel
