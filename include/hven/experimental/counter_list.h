// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The experimental counters' identities: one X-macro row per live counter.
///
/// EXPERIMENTAL SURFACE: every counter listed here may change or be removed in any release, a
/// patch included (docs/stability.md). This header defines nothing but the macro, so library code
/// can expand it without defining a tag type; callers name counters through
/// <hven/experimental/counters.h>. Each counter's contract is in docs/counters-reference.md.
///
/// `X(Tag, id, "name")`. Ids are append-only and never reused; a counter's name carries its owner
/// option's layer prefix (`qp.`). A removed counter's row is deleted here and its id moves to the
/// library's tombstone table. Tag names are never reused.

// clang-format off
#define HVEN_EXPERIMENTAL_COUNTER_KEYS(X) /* empty at v0.2.0's step 8: counters arrive in step 9 */
// clang-format on
