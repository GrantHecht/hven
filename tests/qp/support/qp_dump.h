// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// qp_dump.h -- the reader of QP dumps by version (docs/qp-dump-format.md): version 1 ("D4QP 1",
// frozen: the M7 W2 E2-D4 corpus, tests/qp/fixtures/e2-d4/FORMAT.txt, and every dump the
// version-1 writer wrote; its optional `infinite_bound` line absent, the library default holds)
// and version 2 ("D4QP 2", which records the effective experimental configuration by name). The
// full 32-dump corpus is under docs/notes/data/2026-09-m7-w2-e2-d4-feasible-qps/dumps/. A dump is
// one walk solve as a cell made it: the QP, the engine's QpOptions, the solve's QpSolveOverrides,
// and the warm seed. The in-cell outcome line is kept verbatim (`result`). Replaying a dump on a
// fresh QpEngine reproduced the in-cell status and minors on every dump (E2-D4 REPORT).
//
// Also here: the KKT residuals of a returned point, recomputed from the QP (not from the
// engine's counters), against the EFFECTIVE box -- the real bounds intersected with the
// l_inf trust region |x - x0| <= tr about x0 = clamp(seed_x or 0, lower, upper) -- in the
// engine's sign convention (z = Hx + g + Ae'le + Ai'li at pinned columns, z > 0 at a lower
// bound, z < 0 at an upper one; li >= 0). At an index QpSolution::tr_active flags, z is exported
// as 0 and the stationarity residual there is the internal TR dual: it is read as that index's
// bound multiplier (its complementarity checked against the effective box) instead.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/solver/experimental_options.h>

namespace hven::test_support {

/// One dump, as read. `experimental` is the dump's effective QP-layer experimental configuration:
/// version 2 records it on its `experimental` line; version 1 predates the line, so every live
/// QP-layer key takes its `absent` value. An external dump (`src=external`) is a problem, not a
/// recorded solve: it runs on default `QpOptions` and the default configuration, whatever its
/// `opts` line says, and `external` tells the replay so.
struct QpDump {
    int version = 0;
    bool external = false;
    hven::detail::QpProblem qp;
    hven::QpOptions opts;
    int threads = 0;
    hven::detail::QpSolveOverrides overrides;
    bool has_seed = false;
    hven::detail::QpSolution seed;
    std::string result; // the in-cell outcome line, verbatim
    hven::detail::QpExperimental experimental;
    Vec x_final; // the in-cell solve's final iterate
};

namespace qp_dump_detail {

[[noreturn]] inline void refuse(const std::string &origin, std::size_t line,
                                const std::string &why) {
    throw std::runtime_error("load_qp_dump: " + origin + ":" + std::to_string(line) + ": " + why);
}

inline std::vector<std::string> words(const std::string &line) {
    std::istringstream is(line);
    std::vector<std::string> out;
    std::string w;
    while (is >> w) {
        out.push_back(w);
    }
    return out;
}

// Whole-token numbers: a token with anything after the number refuses.
inline double real(const std::string &s, const std::string &origin, std::size_t line) {
    char *end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (s.empty() || end != s.c_str() + s.size()) {
        refuse(origin, line, "'" + s + "' is not a number");
    }
    return v;
}

inline long integer(const std::string &s, const std::string &origin, std::size_t line) {
    char *end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || end != s.c_str() + s.size()) {
        refuse(origin, line, "'" + s + "' is not an integer");
    }
    return v;
}

inline bool is_integer(const std::string &s) {
    std::size_t k = !s.empty() && s[0] == '-' ? 1 : 0;
    if (k == s.size()) {
        return false;
    }
    for (; k < s.size(); ++k) {
        if (s[k] < '0' || s[k] > '9') {
            return false;
        }
    }
    return true;
}

// ---- The `result` line ------------------------------------------------------------------------

// THE FROZEN VERSION-1 GRAMMAR (docs/qp-dump-format.md, "Version 1"), inventoried from the 88
// checked-in fixtures plus every token the version-1 writer can emit. Version 1 is never written
// again once the writer moves to version 2, so this set never grows.
inline const std::set<std::string> &v1_result_keys() {
    static const std::set<std::string> k = {
        // the writer's
        "status", "minors", "facts", "hkc", "maxiter", "tcr", "rk", "db", "rb", "eb", "pt", "cr",
        "src",
        // the producer note (src=external) and mm_convert.py's matrix name
        "mm",
        // the e2-d4 scratch instrumentation's
        "blk_term", "cert", "cert_rej", "zmcap", "zmexh", "retreats", "exch", "deferred", "undec",
        "site", "solve",
        // the platform-retake scratch dump's (e2-d4/SEQ4_LAKES_qp0.txt)
        "scaled", "matched", "retake_refusals"};
    return k;
}

// The one prose `result` line of the corpus (e2-d4/YRK_YORKNET_qp26_m42.txt), matched exactly.
inline constexpr const char *kV1ProseResult =
    "result derived from YRK_YORKNET_qp26.txt: warm seed = the walk state at the top of pass 42 "
    "under the sparse-equil-v2 matched arm M (trust region baked into the bounds)";

// Version 2's `result` keys: the outcome and information tokens and the producer notes. The
// switches (rk db rb eb pt cr src=1) moved to the `experimental` line.
inline const std::set<std::string> &v2_result_keys() {
    static const std::set<std::string> k = {"status",  "minors", "facts", "hkc",
                                            "maxiter", "tcr",    "src",   "mm"};
    return k;
}

// One `key=value` token of form 1 (both versions): the key in the version's closed set, the value
// of the key's spelling, no key twice. Returns (key, value).
inline std::pair<std::string, std::string>
result_token(const std::string &tok, const std::set<std::string> &keys, int version,
             std::set<std::string> &seen, const std::string &origin, std::size_t line) {
    const std::size_t eq = tok.find('=');
    if (eq == std::string::npos || eq == 0) {
        refuse(origin, line, "result: '" + tok + "' is not a key=value token");
    }
    const std::string key = tok.substr(0, eq);
    const std::string value = tok.substr(eq + 1);
    if (keys.count(key) == 0) {
        refuse(origin, line,
               "result: '" + key + "' is not a version-" + std::to_string(version) + " key");
    }
    if (!seen.insert(key).second) {
        refuse(origin, line, "result: '" + key + "' appears twice");
    }
    const bool is_switch =
        key == "rk" || key == "db" || key == "rb" || key == "eb" || key == "pt" || key == "cr";
    bool ok = true;
    if (key == "mm") {
        ok = !value.empty();
    } else if (key == "src") {
        ok = value == "external" || (version == 1 && value == "1");
    } else if (is_switch) {
        ok = value == "1"; // the version-1 writer writes a switch only when set
    } else if (key == "hkc") {
        ok = value == "0" || value == "1";
    } else {
        ok = is_integer(value);
    }
    if (!ok) {
        refuse(origin, line, "result: '" + tok + "' has a value outside its spelling");
    }
    return {key, value};
}

// ---- The `experimental` line (version 2) --------------------------------------------------------

/// The effective QP-layer configuration of a dump: `named` are the line's (name, value) pairs
/// (empty for version 1 and for an external dump). Every name must be a live QP-layer key of this
/// library (a removed one refuses with its tombstone, an unknown one refuses); a live key the dump
/// does not name takes its `absent` value, or the read refuses when it has none.
inline hven::detail::QpExperimental
effective_experimental(const std::vector<std::pair<std::string, std::string>> &named,
                       const std::vector<hven::detail::QpDumpKey> &keys, bool external,
                       const std::string &origin, std::size_t line) {
    hven::ExperimentalOptions c;
    std::set<std::string> seen;
    for (const auto &[name, value] : named) {
        if (!seen.insert(name).second) {
            refuse(origin, line, "experimental: '" + name + "' appears twice");
        }
        const bool qp_layer =
            std::any_of(keys.begin(), keys.end(), [&](const auto &k) { return k.name == name; });
        try {
            if (hven::experimental_key_state(name) != hven::ExperimentalKeyState::kLive) {
                (void)c.get(name); // throws the registry's message: the tombstone, or unknown
            }
            if (!qp_layer) {
                refuse(origin, line,
                       "experimental: '" + name + "' is not a QP-layer key (qp., ipqp., ssn.)");
            }
            c.set(name, std::string_view(value));
        } catch (const std::invalid_argument &e) {
            refuse(origin, line, std::string("experimental: ") + e.what());
        }
    }
    if (!external) {
        for (const hven::detail::QpDumpKey &k : keys) {
            if (seen.count(k.name) != 0) {
                continue;
            }
            if (!k.has_absent) {
                refuse(origin, line,
                       "the dump predates experimental option '" + k.name +
                           "', which has no value that reproduces the solver from before it "
                           "existed");
            }
            c.set(k.name, std::string_view(k.absent));
        }
    }
    return hven::detail::resolve_sqp_experimental(c).qp;
}

} // namespace qp_dump_detail

/// Reads one dump from @p in (@p origin names it in a refusal). The header line selects the
/// version's parser: `D4QP 1` (frozen: the 88 checked-in fixtures and every dump the version-1
/// writer wrote) or `D4QP 2`. Anything outside the version's grammar refuses (std::runtime_error):
/// nothing in a dump is skipped unread. @p keys is the library's live QP-layer key list
/// (`detail::qp_dump_keys()`); a test passes another to reach the `kNoAbsent` rule.
inline QpDump parse_qp_dump(std::istream &in, const std::string &origin,
                            const std::vector<hven::detail::QpDumpKey> &keys) {
    using SpRM = Eigen::SparseMatrix<double, Eigen::RowMajor>;
    using qp_dump_detail::integer;
    using qp_dump_detail::real;
    using qp_dump_detail::refuse;
    std::vector<std::string> lines;
    for (std::string l; std::getline(in, l);) {
        lines.push_back(l);
    }
    if (lines.empty()) {
        refuse(origin, 1, "empty file");
    }
    QpDump d;
    if (lines[0] == "D4QP 1") {
        d.version = 1;
    } else if (lines[0] == "D4QP 2") {
        d.version = 2;
    } else {
        refuse(origin, 1, "the header '" + lines[0] + "' is not 'D4QP 1' or 'D4QP 2'");
    }
    const int ver = d.version;
    // The header lines, in order; `infinite_bound` optional in version 1 (absent: the library
    // default), required in version 2; `experimental` version 2 only, right after `result`.
    std::size_t i = 1;
    const auto next = [&](const char *key) -> std::vector<std::string> {
        if (i >= lines.size()) {
            refuse(origin, i + 1, std::string("missing the '") + key + "' line");
        }
        std::vector<std::string> w = qp_dump_detail::words(lines[i]);
        if (w.empty() || w[0] != key) {
            refuse(origin, i + 1, std::string("expected the '") + key + "' line");
        }
        ++i;
        return w;
    };
    Index n = 0, me = 0, mi = 0;
    {
        const auto w = next("dims");
        if (w.size() != 4) {
            refuse(origin, i, "dims takes 3 integers");
        }
        n = integer(w[1], origin, i);
        me = integer(w[2], origin, i);
        mi = integer(w[3], origin, i);
    }
    if (ver == 2 || (i < lines.size() && lines[i].rfind("infinite_bound ", 0) == 0)) {
        const auto w = next("infinite_bound");
        if (w.size() != 2) {
            refuse(origin, i, "infinite_bound takes 1 number");
        }
        d.qp.infinite_bound = real(w[1], origin, i);
    }
    {
        const auto t = next("opts");
        if (t.size() != 12) {
            refuse(origin, i, "opts takes 11 values");
        }
        d.opts.primal_regularization = real(t[1], origin, i);
        d.opts.dual_regularization = real(t[2], origin, i);
        d.opts.feasibility_tol = real(t[3], origin, i);
        d.opts.optimality_tol = real(t[4], origin, i);
        // The dump records the derived cap as 0 (or less): that is "empty" now.
        if (const long cap = integer(t[5], origin, i); cap > 0) {
            d.opts.max_iterations = cap;
        }
        d.opts.max_schur_border_dimension = integer(t[6], origin, i);
        d.opts.schur_condition_max = real(t[7], origin, i);
        const long wsa = integer(t[8], origin, i);
        if (wsa != 0 && wsa != 1) {
            refuse(origin, i, "opts: ws_algebra is 0 or 1");
        }
        d.opts.working_set_algebra = wsa == 0 ? hven::QpWorkingSetAlgebra::kRefactorize
                                              : hven::QpWorkingSetAlgebra::kSchurBorder;
        d.opts.trust_region_radius = real(t[9], origin, i);
        d.opts.independent_working_set = integer(t[10], origin, i) != 0;
        d.threads = static_cast<int>(integer(t[11], origin, i));
    }
    {
        const auto t = next("overrides");
        if (t.size() != 4 && t.size() != 6) {
            refuse(origin, i, "overrides takes 3 values, or 5 with the row-accuracy cap");
        }
        d.overrides.trust_region_radius = real(t[1], origin, i);
        d.overrides.primal_regularization = real(t[2], origin, i);
        d.overrides.dual_regularization = real(t[3], origin, i);
        // row-accuracy: the cap and its equality-row count, written only when set (absent: no
        // cap, the default overrides -- every dump written before the field loads so).
        if (t.size() == 6) {
            d.overrides.row_accuracy_cap = real(t[4], origin, i);
            d.overrides.row_accuracy_eq_rows = integer(t[5], origin, i);
        }
    }
    {
        const auto t = next("warm");
        if (t.size() != 8 || t[2] != "seed" || t[4] != "hot" || t[6] != "k0_reused") {
            refuse(origin, i, "warm reads 'warm W seed S hot H k0_reused K'");
        }
        (void)integer(t[1], origin, i);
        d.has_seed = integer(t[3], origin, i) != 0;
        (void)integer(t[5], origin, i);
        (void)integer(t[7], origin, i);
    }
    std::vector<std::pair<std::string, std::string>> named;
    // Version 1's walk-degen switch tokens (absent: false), applied to the experimental
    // configuration once it is resolved below: `cr=1` is qp.converged_refinement, `src=1`
    // qp.strict_row_certificate.
    bool v1_cr = false;
    bool v1_src = false;
    {
        const auto t = next("result");
        d.result = lines[i - 1];
        std::set<std::string> seen;
        if (ver == 1 && d.result == qp_dump_detail::kV1ProseResult) {
            // version-1 form 3: the one prose line, nothing to read from it
        } else if (ver == 1 && t.size() == 3 && t[1] == "entry" && t[2].rfind("solve=", 0) == 0 &&
                   qp_dump_detail::is_integer(t[2].substr(6))) {
            // version-1 form 2: `result entry solve=<integer>`
        } else {
            const auto &keys_v =
                ver == 1 ? qp_dump_detail::v1_result_keys() : qp_dump_detail::v2_result_keys();
            for (std::size_t k = 1; k < t.size(); ++k) {
                const auto [key, value] =
                    qp_dump_detail::result_token(t[k], keys_v, ver, seen, origin, i);
                if (key == "hkc") {
                    d.opts.hessian_known_convex = value == "1";
                } else if (key == "src" && value == "external") {
                    d.external = true;
                } else if (key == "rk" || key == "db" || key == "rb" || key == "eb" ||
                           key == "pt") {
                    // The QPD switches (version 1): the dump recorded a solve under an arm that no
                    // longer exists, so it cannot replay what it recorded.
                    refuse(origin, i,
                           "result token '" + t[k] +
                               "' names a QPD degeneracy arm; the degeneracy arms were removed "
                               "in 0.2.0 (the walk now always runs the default path)");
                } else if (key == "cr") { // walk-degen's switches (version 1; absent: false)
                    v1_cr = true;
                } else if (key == "src") {
                    v1_src = true;
                }
            }
        }
        if (ver == 2) {
            if (d.external) {
                if (i < lines.size() && lines[i].rfind("experimental", 0) == 0) {
                    refuse(origin, i + 1, "an external dump carries no experimental line");
                }
            } else {
                const auto e = next("experimental");
                for (std::size_t k = 1; k < e.size(); ++k) {
                    const std::size_t eq = e[k].find('=');
                    if (eq == std::string::npos || eq == 0 || eq + 1 == e[k].size()) {
                        refuse(origin, i, "experimental: '" + e[k] + "' is not a name=value token");
                    }
                    named.emplace_back(e[k].substr(0, eq), e[k].substr(eq + 1));
                }
            }
        }
        d.experimental = qp_dump_detail::effective_experimental(named, keys, d.external, origin, i);
    }
    if (v1_cr) {
        d.experimental.converged_refinement = true;
    }
    if (v1_src) {
        d.experimental.strict_row_certificate = true;
    }
    // The data sections: each "<name> <count>" (vector, integer vector) or "<name> rows cols nnz"
    // (matrix) line is followed by exactly its data lines. Version 1 also carries the e2-d4 scratch
    // instrumentation's final_bound_state / final_active_ineq, read and not used.
    const std::set<std::string> vec_keys = {"g", "be", "bi", "lower", "upper", "seed_x", "x_final"};
    const std::set<std::string> mat_keys = {"H", "Ae", "Ai"};
    std::set<std::string> int_keys = {"seed_bound_state", "seed_ineq_active"};
    if (ver == 1) {
        int_keys.insert({"final_bound_state", "final_active_ineq"});
    }
    std::map<std::string, Vec> vec;
    std::map<std::string, SpRM> mat;
    std::map<std::string, std::vector<long>> ivec;
    std::set<std::string> sections;
    const auto data_line = [&](std::size_t k) -> const std::string & {
        if (i >= lines.size()) {
            refuse(origin, i + 1, "the section ends early (" + std::to_string(k) + " lines short)");
        }
        return lines[i++];
    };
    while (i < lines.size()) {
        const std::size_t at = i + 1;
        const std::vector<std::string> w = qp_dump_detail::words(lines[i++]);
        if (w.empty()) {
            if (i == lines.size()) {
                break; // a final empty line
            }
            refuse(origin, at, "an empty line inside the dump");
        }
        const std::string &key = w[0];
        if (!sections.insert(key).second) {
            refuse(origin, at, "the section '" + key + "' appears twice");
        }
        if (mat_keys.count(key) != 0) {
            if (w.size() != 4) {
                refuse(origin, at, key + " takes rows cols nnz");
            }
            const long rows = integer(w[1], origin, at), cols = integer(w[2], origin, at),
                       nnz = integer(w[3], origin, at);
            std::vector<Eigen::Triplet<double>> trip;
            trip.reserve(static_cast<std::size_t>(std::max(0L, nnz)));
            for (long k = 0; k < nnz; ++k) {
                const std::vector<std::string> e = qp_dump_detail::words(data_line(nnz - k));
                if (e.size() != 3) {
                    refuse(origin, i, key + ": an entry reads 'i j v'");
                }
                trip.emplace_back(static_cast<int>(integer(e[0], origin, i)),
                                  static_cast<int>(integer(e[1], origin, i)),
                                  real(e[2], origin, i));
            }
            SpRM A(rows, cols);
            A.setFromTriplets(trip.begin(), trip.end());
            mat[key] = std::move(A);
        } else if (vec_keys.count(key) != 0 || int_keys.count(key) != 0) {
            if (w.size() != 2) {
                refuse(origin, at, key + " takes a count");
            }
            const long cnt = integer(w[1], origin, at);
            const bool ints = int_keys.count(key) != 0;
            Vec x(ints ? 0 : cnt);
            std::vector<long> iv;
            for (long k = 0; k < cnt; ++k) {
                const std::vector<std::string> e = qp_dump_detail::words(data_line(cnt - k));
                if (e.size() != 1) {
                    refuse(origin, i, key + ": one value per line");
                }
                if (ints) {
                    iv.push_back(integer(e[0], origin, i));
                } else {
                    x(k) = real(e[0], origin, i);
                }
            }
            if (ints) {
                ivec[key] = std::move(iv);
            } else {
                vec[key] = std::move(x);
            }
        } else {
            refuse(origin, at,
                   "'" + key + "' is not a version-" + std::to_string(ver) + " section");
        }
    }
    for (const char *req : {"H", "g", "Ae", "be", "Ai", "bi", "lower", "upper", "x_final"}) {
        if (sections.count(req) == 0) {
            refuse(origin, lines.size(), std::string("missing the '") + req + "' section");
        }
    }
    for (const char *s : {"seed_x", "seed_bound_state", "seed_ineq_active"}) {
        if ((sections.count(s) != 0) != d.has_seed) {
            refuse(origin, lines.size(),
                   std::string("the '") + s + "' section and the warm line's seed flag disagree");
        }
    }
    d.qp.H = mat["H"];
    d.qp.g = vec["g"];
    d.qp.Ae = mat["Ae"];
    d.qp.be = vec["be"];
    d.qp.Ai = mat["Ai"];
    d.qp.bi = vec["bi"];
    d.qp.lower = vec["lower"];
    d.qp.upper = vec["upper"];
    d.x_final = vec["x_final"];
    if (d.qp.Ae.rows() != me) {
        d.qp.Ae.resize(me, n);
    }
    if (d.qp.Ai.rows() != mi) {
        d.qp.Ai.resize(mi, n);
    }
    if (d.qp.n() != n || d.qp.g.size() != n || d.qp.be.size() != me || d.qp.bi.size() != mi) {
        refuse(origin, lines.size(), "inconsistent dimensions");
    }
    if (d.has_seed) {
        d.seed.x = vec["seed_x"];
        for (const long b : ivec["seed_bound_state"]) {
            d.seed.bound_state.push_back(static_cast<hven::BoundState>(b));
        }
        for (const long a : ivec["seed_ineq_active"]) {
            d.seed.ineq_active.push_back(a != 0);
        }
    }
    return d;
}

inline QpDump load_qp_dump(const std::string &path) {
    std::ifstream f(path);
    if (!f) {
        throw std::runtime_error("load_qp_dump: cannot open " + path);
    }
    return parse_qp_dump(f, path, hven::detail::qp_dump_keys());
}

/// Re-solve the dump on a fresh engine, with the dumped options except those the caller changed,
/// and the dump's experimental configuration (an external dump: the default one).
/// Solves the dump under `opts` and the experimental configuration `experimental`.
inline hven::detail::QpSolution solve_qp_dump(const QpDump &d, const hven::QpOptions &opts,
                                              const hven::detail::QpExperimental &experimental) {
    const hven::detail::QpEngine engine(opts, d.threads, hven::linear::DensePolicy::kNever,
                                        experimental);
    return d.has_seed ? engine.solve(d.qp, d.seed, d.overrides) : engine.solve(d.qp, d.overrides);
}

/// Solves the dump under `opts` and the dump's own experimental configuration (none for an
/// external dump).
inline hven::detail::QpSolution solve_qp_dump(const QpDump &d, const hven::QpOptions &opts) {
    return solve_qp_dump(d, opts, d.external ? hven::detail::QpExperimental{} : d.experimental);
}

inline double qp_dump_objective(const QpDump &d, const Vec &x) {
    return d.qp.g.dot(x) + 0.5 * x.dot(d.qp.H.selfadjointView<Eigen::Upper>() * x);
}

/// The KKT residuals of `s` on the dump's QP, recomputed. Primal terms are absolute (the
/// largest violation); `stationarity` is ||Hx + g + Ae'le + Ai'li - z||_inf over the largest
/// term in it (scale >= 1); `sign` is the largest wrong-signed multiplier and `complementarity`
/// the largest |multiplier * slack| on a constraint the point is not on, over the same scale.
///
/// `stationarity_beyond_rounding` is the same residual with each component's ROUNDING FLOOR taken
/// out first: component i is a sum of c_i terms (g_i, z_i and the nonzeros of column i of H, Ae and
/// Ai) whose magnitudes add to m_i, so evaluating it in double -- and rounding the multipliers it
/// is formed from -- can leave c_i * u * m_i even at an exact KKT point (Higham, the gamma_n dot
/// product bound, unit roundoff u = eps / 2). It reads max_i max(0, |r_i| - c_i * u * m_i) /
/// scale. Where the terms do not cancel it equals `stationarity` to within c_i * u; where huge
/// terms cancel to a small sum the normwise figure can sit below what double precision can resolve
/// (C11 SAWPATH: terms of 2.4e13 cancelling to 3.6e2), and only this one is a check a correct
/// answer passes on every build.
struct QpDumpKkt {
    double eq = 0.0;
    double ineq = 0.0;
    double box = 0.0;
    double stationarity = 0.0;
    double stationarity_beyond_rounding = 0.0;
    double sign = 0.0;
    double complementarity = 0.0;
    double scale = 1.0;
};

inline QpDumpKkt qp_dump_kkt(const QpDump &d, const hven::detail::QpSolution &s) {
    const hven::detail::QpProblem &qp = d.qp;
    const Index n = qp.n();
    QpDumpKkt k;
    Vec lo = qp.lower;
    Vec up = qp.upper;
    const double tr = std::isfinite(d.overrides.trust_region_radius)
                          ? d.overrides.trust_region_radius
                          : d.opts.trust_region_radius;
    if (std::isfinite(tr)) {
        Vec x0 = d.has_seed ? d.seed.x : Vec::Zero(n);
        for (Index i = 0; i < n; ++i) {
            x0(i) = std::clamp(x0(i), qp.lower(i), qp.upper(i));
            lo(i) = std::max(lo(i), x0(i) - tr);
            up(i) = std::min(up(i), x0(i) + tr);
        }
    }
    if (qp.me() > 0) {
        k.eq = (qp.Ae * s.x - qp.be).lpNorm<Eigen::Infinity>();
    }
    Vec slack = Vec::Zero(qp.mi());
    if (qp.mi() > 0) {
        slack = qp.bi - qp.Ai * s.x;
        k.ineq = std::max(0.0, -slack.minCoeff());
    }
    for (Index i = 0; i < n; ++i) {
        k.box = std::max({k.box, lo(i) - s.x(i), s.x(i) - up(i)});
    }
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * s.x;
    Vec r = hx + qp.g - s.z;
    k.scale = std::max({1.0, hx.lpNorm<Eigen::Infinity>(), qp.g.lpNorm<Eigen::Infinity>(),
                        s.z.lpNorm<Eigen::Infinity>()});
    if (qp.me() > 0 && s.lambda_e.size() == qp.me()) {
        const Vec t = qp.Ae.transpose() * s.lambda_e;
        r += t;
        k.scale = std::max(k.scale, t.lpNorm<Eigen::Infinity>());
    }
    if (qp.mi() > 0 && s.lambda_i.size() == qp.mi()) {
        const Vec t = qp.Ai.transpose() * s.lambda_i;
        r += t;
        k.scale = std::max(k.scale, t.lpNorm<Eigen::Infinity>());
        for (Index j = 0; j < qp.mi(); ++j) {
            k.sign = std::max(k.sign, -s.lambda_i(j));
            k.complementarity = std::max(k.complementarity, std::abs(s.lambda_i(j) * slack(j)));
        }
    }
    // At a TR-held index z(i) is exported as 0 (QpSolution::tr_active): the residual there IS
    // the internal TR dual, so it is read as the bound multiplier and taken out of r.
    const auto tr_held = [&](Index i) {
        return static_cast<std::size_t>(i) < s.tr_active.size() &&
               s.tr_active[static_cast<std::size_t>(i)];
    };
    for (Index i = 0; i < n; ++i) {
        if (tr_held(i)) {
            const double zi = r(i);
            r(i) = 0.0;
            k.complementarity =
                std::max(k.complementarity,
                         zi > 0.0 ? zi * std::abs(s.x(i) - lo(i)) : -zi * std::abs(up(i) - s.x(i)));
        }
    }
    k.stationarity = r.lpNorm<Eigen::Infinity>() / k.scale;
    {
        // The rounding floor of each component of r (see QpDumpKkt): term magnitudes m and term
        // counts c, column by column.
        const SpMatRM h_abs = qp.H.cwiseAbs();
        const SpMatRM h_pat = h_abs.cwiseSign();
        const Vec ones_n = Vec::Ones(n);
        Vec m = h_abs.selfadjointView<Eigen::Upper>() * s.x.cwiseAbs() + qp.g.cwiseAbs() +
                s.z.cwiseAbs();
        Vec c = h_pat.selfadjointView<Eigen::Upper>() * ones_n + Vec::Constant(n, 2.0);
        if (qp.me() > 0 && s.lambda_e.size() == qp.me()) {
            const SpMatRM a_abs = qp.Ae.cwiseAbs();
            m += a_abs.transpose() * s.lambda_e.cwiseAbs();
            c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(qp.me());
        }
        if (qp.mi() > 0 && s.lambda_i.size() == qp.mi()) {
            const SpMatRM a_abs = qp.Ai.cwiseAbs();
            m += a_abs.transpose() * s.lambda_i.cwiseAbs();
            c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(qp.mi());
        }
        constexpr double kUnitRoundoff = 0.5 * std::numeric_limits<double>::epsilon();
        double beyond = 0.0;
        for (Index i = 0; i < n; ++i) {
            const double excess = std::abs(r(i)) - c(i) * kUnitRoundoff * m(i);
            // NaN-sticky: a NaN residual is never "within rounding".
            if (std::isnan(excess)) {
                beyond = excess;
                break;
            }
            beyond = std::max(beyond, excess);
        }
        k.stationarity_beyond_rounding = beyond / k.scale;
    }
    for (Index i = 0; i < n; ++i) {
        const double zi = s.z(i);
        // z > 0 belongs at the lower bound, z < 0 at the upper one.
        if (zi > 0.0) {
            k.complementarity = std::max(k.complementarity, zi * std::abs(s.x(i) - lo(i)));
        } else if (zi < 0.0) {
            k.complementarity = std::max(k.complementarity, -zi * std::abs(up(i) - s.x(i)));
        }
    }
    k.sign /= k.scale;
    k.complementarity /= k.scale;
    return k;
}

} // namespace hven::test_support
