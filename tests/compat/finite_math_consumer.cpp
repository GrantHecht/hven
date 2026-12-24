// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A program that uses hven and is compiled with finite-math-only (-ffast-math, /fp:fast). hven's
// options and declared bounds have infinite defaults, and this program's compiler builds them.
// Under that flag clang may drop std::numeric_limits<double>::infinity(): the member is then not
// written. The test covers these defaults only: hven's headers have other infinite and NaN values
// that such a program can get wrong. Public headers only, no hven compile flags, no test framework.
// Exit code 0: every value has the bits that the header writes.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <new>

#include <hven/hven.h>

#if defined(__clang__) || defined(__GNUC__)
#if !defined(__FINITE_MATH_ONLY__) || __FINITE_MATH_ONLY__ != 1
#error "this program must be compiled with finite-math-only"
#endif
#endif

namespace {

constexpr std::uint64_t kPlusInfinityBits = 0x7FF0000000000000U;
constexpr std::uint64_t kMinusInfinityBits = 0xFFF0000000000000U;

int failures = 0;

// The bits, not the value: the compiler may assume that no double is infinite.
void check(const char *what, const double &value, std::uint64_t expected) {
    std::uint64_t bits = 0;
    static_assert(sizeof bits == sizeof value);
    std::memcpy(&bits, &value, sizeof bits);
    const bool ok = bits == expected;
    std::printf("%-60s %016llx %s\n", what, static_cast<unsigned long long>(bits),
                ok ? "ok" : "WRONG");
    failures += ok ? 0 : 1;
}

template <class T> void construct(void *memory) { ::new (memory) T; }
template <class T> void construct_value(void *memory) { ::new (memory) T(); }

// An object in memory that held something else before. It is built through a volatile pointer, so
// that the compiler does not see in the caller which member was left out.
template <class T> class Built {
  public:
    explicit Built(void (*construct_it)(void *)) {
        std::memset(memory_, 0x11, sizeof memory_);
        void (*volatile hidden)(void *) = construct_it;
        hidden(memory_);
    }
    ~Built() { get().~T(); }
    Built(const Built &) = delete;
    Built &operator=(const Built &) = delete;
    T &get() { return *std::launder(reinterpret_cast<T *>(memory_)); }

  private:
    alignas(T) std::byte memory_[sizeof(T)];
};

void set_radius(void *options) {
    static_cast<hven::QpOptions *>(options)->trust_region_radius = hven::kInfinity;
}

} // namespace

int main() {
    using hven::QpOptions;
    using hven::SqpOptions;
    using hven::VariableBound;

    Built<QpOptions> qp(construct<QpOptions>);
    check("QpOptions: trust_region_radius", qp.get().trust_region_radius, kPlusInfinityBits);
    Built<QpOptions> qp_value(construct_value<QpOptions>);
    check("QpOptions(): trust_region_radius", qp_value.get().trust_region_radius,
          kPlusInfinityBits);
    Built<SqpOptions> sqp(construct<SqpOptions>);
    check("SqpOptions: qp.trust_region_radius", sqp.get().qp.trust_region_radius,
          kPlusInfinityBits);
    Built<SqpOptions> sqp_value(construct_value<SqpOptions>);
    check("SqpOptions(): qp.trust_region_radius", sqp_value.get().qp.trust_region_radius,
          kPlusInfinityBits);

    Built<VariableBound> bound(construct<VariableBound>);
    check("VariableBound: lower", bound.get().lower, kMinusInfinityBits);
    check("VariableBound: upper", bound.get().upper, kPlusInfinityBits);

    // The assignment by hand.
    Built<QpOptions> assigned(construct<QpOptions>);
    assigned.get().trust_region_radius = 1.0;
    void (*volatile assign)(void *) = set_radius;
    assign(&assigned.get());
    check("trust_region_radius = kInfinity", assigned.get().trust_region_radius, kPlusInfinityBits);

    // The library reads the same object; it refuses a negative radius and a NaN.
    try {
        const hven::SqpSolver solver(sqp.get());
        std::printf("%-60s ok\n", "SqpSolver takes the default options");
    } catch (const std::exception &error) {
        std::printf("SqpSolver refuses the default options: %s\n", error.what());
        ++failures;
    }
    return failures == 0 ? 0 : 1;
}
