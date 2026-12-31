// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The control and status bits of the floating-point environment on AArch64 in the layout of
/// x86-64's MXCSR, under the names of the x86-64 intrinsics, so that one test text serves both.
/// FPCR has one bit for flushing in both directions: it is read as FTZ and DAZ together, and either
/// of the two sets it. A trap enable bit is the inverse of an exception mask.

#include <array>
#include <cstddef>
#include <cstdint>

namespace hven::fp_control {

inline std::uint64_t read_fpcr() {
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v) : : "memory");
    return v;
}
inline std::uint64_t read_fpsr() {
    std::uint64_t v = 0;
    __asm__ __volatile__("mrs %0, fpsr" : "=r"(v) : : "memory");
    return v;
}
inline void write_fpcr(std::uint64_t v) {
    __asm__ __volatile__("msr fpcr, %0" : : "r"(v) : "memory");
}
inline void write_fpsr(std::uint64_t v) {
    __asm__ __volatile__("msr fpsr, %0" : : "r"(v) : "memory");
}
// Invalid, denormal, divide by zero, overflow, underflow, inexact (the order of MXCSR): the bit of
// FPSR. The trap enable bit of FPCR is 8 higher.
inline constexpr std::array<unsigned, 6> kException = {0, 7, 1, 2, 3, 4};
// The rounding fields 01 and 10 (down, up in MXCSR; up, down in FPCR) are exchanged.
inline constexpr std::array<std::uint64_t, 4> kRounding = {0, 2, 1, 3};
inline constexpr std::uint64_t kFlags = 0x9F;
inline constexpr std::uint64_t kControl =
    (std::uint64_t{0x9F} << 8) | (std::uint64_t{3} << 22) | (std::uint64_t{1} << 24);

} // namespace hven::fp_control

inline unsigned _mm_getcsr() {
    using namespace hven::fp_control;
    const std::uint64_t control = read_fpcr();
    const std::uint64_t status = read_fpsr();
    std::uint64_t v = ((control >> 24) & 1) != 0 ? 0x8040U : 0U;
    for (std::size_t i = 0; i < kException.size(); ++i) {
        v |= ((status >> kException[i]) & 1) << i;
        v |= (((control >> (kException[i] + 8)) & 1) ^ 1) << (i + 7);
    }
    v |= kRounding[(control >> 22) & 3] << 13;
    return static_cast<unsigned>(v);
}

inline void _mm_setcsr(unsigned word) {
    using namespace hven::fp_control;
    const std::uint64_t v = word;
    std::uint64_t control = read_fpcr() & ~kControl;
    std::uint64_t status = read_fpsr() & ~kFlags;
    control |= std::uint64_t{(v & 0x8040U) != 0 ? 1U : 0U} << 24;
    for (std::size_t i = 0; i < kException.size(); ++i) {
        status |= ((v >> i) & 1) << kException[i];
        control |= (((v >> (i + 7)) & 1) ^ 1) << (kException[i] + 8);
    }
    control |= kRounding[(v >> 13) & 3] << 22;
    write_fpsr(status);
    write_fpcr(control);
}
