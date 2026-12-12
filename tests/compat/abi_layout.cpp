// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// abi_layout.cpp -- the layout half of the ABI manifest (scripts/abi_manifest.sh compiles it
// against a build's headers and runs it). It prints, for the stable surface plus the fixed
// experimental containers only:
//   layout sizeof <type> <n> / layout alignof <type> <n>   for every hand-listed type below;
//   layout offsetof <Options>::<dotted.option.name> <n>   for every option of IpmOptions and
//                                                          SqpOptions, from the field tables.
// Excluded by design: everything in a `detail` namespace, the per-key experimental tags, and
// experimental enums (a patch may retire them). The counters contribute size and alignment, and
//   layout offsetof <Counters>::<field> <n>   for every entry of every counters field table (core
//   and
//                                              diagnostics; nested groups by their member offset).
// A patch release must reproduce every line exactly (docs/stability.md).

#include <cstddef>
#include <cstdio>
#include <string>

#include <hven/detail/ipm/ipm_options_fields.h>
#include <hven/detail/sqp/sqp_options_fields.h>
#include <hven/hven.h>

namespace {

template <class T> void size_line(const char *name) {
    std::printf("layout sizeof %s %zu\nlayout alignof %s %zu\n", name, sizeof(T), name, alignof(T));
}

template <class O> void offsets(const char *owner) {
    const O o{};
    const char *base = reinterpret_cast<const char *>(&o);
    hven::detail::for_each_option(o, [&](const hven::detail::OptionMeta &m, const auto &v) {
        const std::string name = std::string(m.prefix) + std::string(m.member);
        std::printf("layout offsetof %s::%s %td\n", owner, name.c_str(),
                    reinterpret_cast<const char *>(&v) - base);
    });
}

} // namespace

int main() {
#define HVEN_ABI_TYPE(T) size_line<hven::T>("hven::" #T);
    // options
    HVEN_ABI_TYPE(CommonOptions)
    HVEN_ABI_TYPE(IpmOptions)
    HVEN_ABI_TYPE(IpmLinearOptions)
    HVEN_ABI_TYPE(IpmTerminationOptions)
    HVEN_ABI_TYPE(IpmAdvancedOptions)
    HVEN_ABI_TYPE(IpmCrossoverOptions)
    HVEN_ABI_TYPE(SqpOptions)
    HVEN_ABI_TYPE(SqpLinearOptions)
    HVEN_ABI_TYPE(SqpTerminationOptions)
    HVEN_ABI_TYPE(SqpAdvancedOptions)
    HVEN_ABI_TYPE(QpOptions)
    HVEN_ABI_TYPE(IpqpOptions)
    // the fixed experimental containers
    HVEN_ABI_TYPE(ExperimentalOptions)
    HVEN_ABI_TYPE(ExperimentalValue)
    HVEN_ABI_TYPE(ExperimentalType)
    HVEN_ABI_TYPE(ExperimentalKeyState)
    HVEN_ABI_TYPE(ExperimentalCounters)
    // counters
    HVEN_ABI_TYPE(IpmCounters)
    HVEN_ABI_TYPE(SqpCounters)
    HVEN_ABI_TYPE(QpCounters)
    HVEN_ABI_TYPE(SqpDiagnosticCounters)
    HVEN_ABI_TYPE(QpDiagnosticCounters)
    HVEN_ABI_TYPE(IpmDiagnosticCounters)
    HVEN_ABI_TYPE(IpqpCounters)
    HVEN_ABI_TYPE(SsnCounters)
    HVEN_ABI_TYPE(WorkCounters)
    // results and records
    HVEN_ABI_TYPE(SolveResult)
    HVEN_ABI_TYPE(IpmResult)
    HVEN_ABI_TYPE(SqpResult)
    HVEN_ABI_TYPE(IpmConvergence)
    HVEN_ABI_TYPE(SqpConvergence)
    HVEN_ABI_TYPE(IpmTiming)
    HVEN_ABI_TYPE(SqpTiming)
    HVEN_ABI_TYPE(IpmIterationInfo)
    HVEN_ABI_TYPE(SqpIterationInfo)
    HVEN_ABI_TYPE(IterationRecord)
    HVEN_ABI_TYPE(SolveRecord)
    HVEN_ABI_TYPE(IpmSolveRecord)
    HVEN_ABI_TYPE(SqpSolveRecord)
    HVEN_ABI_TYPE(WarmStart)
    HVEN_ABI_TYPE(SqpWarmStart)
    HVEN_ABI_TYPE(OptionInfo)
    HVEN_ABI_TYPE(RemovedExperimentalOption)
#undef HVEN_ABI_TYPE
    offsets<hven::IpmOptions>("hven::IpmOptions");
    offsets<hven::SqpOptions>("hven::SqpOptions");
#define HVEN_ABI_OFFSET(T, f)                                                                      \
    std::printf("layout offsetof hven::" #T "::" #f " %zu\n", offsetof(hven::T, f));
#define HVEN_ABI_SQP(f, absent, doc) HVEN_ABI_OFFSET(SqpCounters, f)
#define HVEN_ABI_SQP_DIAG(f, absent, doc) HVEN_ABI_OFFSET(SqpDiagnosticCounters, f)
#define HVEN_ABI_QP(f, absent, doc) HVEN_ABI_OFFSET(QpCounters, f)
#define HVEN_ABI_QP_DIAG(f, absent, doc) HVEN_ABI_OFFSET(QpDiagnosticCounters, f)
#define HVEN_ABI_IPM(f, absent, doc) HVEN_ABI_OFFSET(IpmCounters, f)
#define HVEN_ABI_SSN(f, absent, doc) HVEN_ABI_OFFSET(SsnCounters, f)
#define HVEN_ABI_IPQP(f, absent, doc) HVEN_ABI_OFFSET(IpqpCounters, f)
#define HVEN_ABI_QPD(f, absent, doc) HVEN_ABI_OFFSET(QpdCounters, f)
#define HVEN_ABI_WITNESS(f, absent, doc) HVEN_ABI_OFFSET(StationarityWitnessCounters, f)
#define HVEN_ABI_CERT(f, absent, doc) HVEN_ABI_OFFSET(TerminalCertificateCounters, f)
    HVEN_SQP_COUNTERS_FIELDS(HVEN_ABI_SQP)
    HVEN_ABI_OFFSET(SqpCounters, diagnostics)
    HVEN_SQP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_ABI_SQP_DIAG)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, ssn)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, ipqp)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, qpd)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, witness)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, terminal_certificate)
    HVEN_ABI_OFFSET(SqpDiagnosticCounters, experimental)
    HVEN_QP_COUNTERS_FIELDS(HVEN_ABI_QP)
    HVEN_ABI_OFFSET(QpCounters, diagnostics)
    HVEN_QP_DIAGNOSTIC_COUNTERS_FIELDS(HVEN_ABI_QP_DIAG)
    HVEN_ABI_OFFSET(QpDiagnosticCounters, terminal_certificate)
    HVEN_ABI_OFFSET(QpDiagnosticCounters, witness)
    HVEN_ABI_OFFSET(QpDiagnosticCounters, experimental)
    HVEN_IPM_COUNTERS_FIELDS(HVEN_ABI_IPM)
    HVEN_ABI_OFFSET(IpmCounters, diagnostics)
    HVEN_ABI_OFFSET(IpmDiagnosticCounters, experimental)
    HVEN_SSN_COUNTERS_FIELDS(HVEN_ABI_SSN)
    HVEN_IPQP_COUNTERS_FIELDS(HVEN_ABI_IPQP)
    HVEN_QPD_COUNTERS_FIELDS(HVEN_ABI_QPD)
    HVEN_WITNESS_COUNTERS_FIELDS(HVEN_ABI_WITNESS)
    HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS(HVEN_ABI_CERT)
#undef HVEN_ABI_CERT
#undef HVEN_ABI_WITNESS
#undef HVEN_ABI_QPD
#undef HVEN_ABI_IPQP
#undef HVEN_ABI_SSN
#undef HVEN_ABI_IPM
#undef HVEN_ABI_QP_DIAG
#undef HVEN_ABI_QP
#undef HVEN_ABI_SQP_DIAG
#undef HVEN_ABI_SQP
#undef HVEN_ABI_OFFSET
    return 0;
}
