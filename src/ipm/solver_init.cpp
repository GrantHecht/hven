// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <mutex>

#include <hven/detail/ipm/solver_init.h>
#include <hven/detail/linear/factor_session.h>
#include <hven/detail/util/timer.h>
#include <hven/ipm/ipm_options.h> // HVEN_DEFAULT_IPM_THREADS

namespace hven {

double detail::ensure_solver_initialized() {
    return ensure_solver_initialized(hven::linear::detail::platform_backend());
}

double detail::ensure_solver_initialized(const hven::linear::detail::FactorBackend &backend) {
    double first_init_ms = 0.0;
    std::call_once(backend.start_up_once, [&]() {
        hven::detail::Timer t;
        t.start();
        backend.start_up(HVEN_DEFAULT_IPM_THREADS);
        t.stop();
        first_init_ms = double(t.count<std::chrono::microseconds>()) / 1000.0;
    });
    return first_init_ms;
}

} // namespace hven
