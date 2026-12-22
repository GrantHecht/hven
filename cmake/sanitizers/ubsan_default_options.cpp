// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The UndefinedBehaviorSanitizer options of an HVEN_ENABLE_SANITIZERS build
// (cmake/hven_sanitizers.cmake links this file into every executable of the project). The runtime
// calls this function when the program starts and reads UBSAN_OPTIONS from the environment after
// it, so an option set there wins over the same option here.
extern "C" __attribute__((used, visibility("default"))) const char *__ubsan_default_options() {
    return "halt_on_error=1:print_stacktrace=1";
}
