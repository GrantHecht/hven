// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The iteration callback of one solver and the change that waits for it. A solve and the solves
// inside it read the same slot at each event.
#pragma once

#include <optional>
#include <utility>

#include <hven/solver/solve_result.h>

namespace hven::detail {

class IterationCallbackSlot {
  public:
    /// @brief Installs @p cb; an empty one removes the callback and resets payload and scope. In
    ///        the callback the change waits until that returns; elsewhere in a solve
    ///        (@p in_solve), until the next solve. The last call counts.
    void set(IterationCallback cb, IterationPayload payload, CallbackScope scope, bool in_solve) {
        Installed next;
        if (cb) {
            next = {std::move(cb), payload, scope};
        }
        if (running_ || in_solve) {
            waiting_ = std::move(next);
            waits_for_entry_ = !running_;
            return;
        }
        // A change can still wait after a callback that threw. It is older than this call.
        waiting_.reset();
        now_ = std::move(next);
    }

    IterationPayload payload() const noexcept { return now_.payload; }
    CallbackScope scope() const noexcept { return now_.scope; }

    /// @brief Whether there is a callback for the rows of this level.
    bool shows(bool in_restoration) const noexcept {
        return now_.callback &&
               (!in_restoration || now_.scope == CallbackScope::kIncludeRestoration);
    }
    bool wants(IterationPayload part, bool in_restoration) const noexcept {
        return shows(in_restoration) && payload_requests(now_.payload, part);
    }

    /// @brief Calls the callback and then makes the change that it asked for. After an exception
    ///        the change waits for the next solve.
    CallbackAction call(const IterationEvent &event) {
        CallbackAction action;
        {
            const Running running{running_};
            action = now_.callback(event);
        }
        if (!waits_for_entry_) {
            apply();
        }
        return action;
    }

    /// @brief Makes the waiting change. For the start of a solve of the solver that owns the slot.
    void begin_solve() { apply(); }

  private:
    struct Installed {
        IterationCallback callback;
        IterationPayload payload = kDefaultIterationPayload;
        CallbackScope scope = CallbackScope::kTopLevel;
    };
    struct Running {
        explicit Running(bool &flag) : flag_(flag) { flag_ = true; }
        ~Running() { flag_ = false; }
        Running(const Running &) = delete;
        Running &operator=(const Running &) = delete;
        bool &flag_;
    };

    void apply() {
        if (waiting_) {
            now_ = std::move(*waiting_);
            waiting_.reset();
            waits_for_entry_ = false;
        }
    }

    Installed now_;
    std::optional<Installed> waiting_;
    bool running_ = false;
    bool waits_for_entry_ = false;
};

} // namespace hven::detail
