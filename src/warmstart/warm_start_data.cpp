// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// IMPLEMENTS hven/warmstart/warm_start.h -- the byte form of `WarmStart` (this file's name
// says what it holds; the header holds the currency).
//
// The warm-start currency's byte form: what the layout is, and why it is this
// one. The caller-facing contract is in hven/warmstart/warm_start.h.
//
// THE LAYOUT. All integers are fixed-width little-endian. All offsets below
// are byte offsets from the start of the encoding.
//
//   0   magic, 8 bytes: 'H' 'V' 'E' 'N' 'W' 'S' 'D' 0x00
//   8   version, u32          -- kWarmStartFormatVersion
//   12  primal_:       u64 count, then count doubles
//       eq_lmults_:    u64 count, then count doubles
//       iq_lmults_:    u64 count, then count doubles
//       bound_lmults_: u64 count, then count doubles
//       structure_key_: u64 declaration_digest_, u64 bound_digest_
//       extensions_:   u64 count, then per extension
//                        u64 tag length, tag bytes,
//                        u64 payload length, payload bytes
//
// This is the layout the frozen byte-layout pin in
// tests/warmstart/test_warm_start_data.cpp is stated by hand from.
//
// MAGIC AS WELL AS VERSION. A bare version number makes every short byte
// string a plausible payload -- an all-zero buffer reads as "version 0" and
// refuses only because 0 is not a version we write, which is luck rather than
// a check.
//
// DOUBLES AS EXPLICIT LITTLE-ENDIAN BIT PATTERNS, rather than a memcpy of the
// native object representation. A payload is a solver iterate, and an iterate
// that came back rounded is a different start point, so NaN payload, infinity
// and the sign of zero all have to survive. Going through the bit pattern also
// makes the encoding a property of the value alone rather than of the host
// that wrote it, which is what lets a frozen byte-layout pin mean anything. On
// a little-endian IEEE-754 host the emitted bytes are exactly the object
// representation, so this costs nothing measurable; the static_assert below is
// what stands between us and a host where "the bit pattern" is not a
// well-defined thing to write down.
//
// EVERY LENGTH IS CHECKED BEFORE IT IS USED: a declared length is
// attacker-or-corruption-controlled input, and this decoder must never read
// past its span. The check is written as a division -- `count > remaining /
// element_size` -- because `count * element_size` can wrap for a large
// declared count into a value that passes.
//
// TRAILING BYTES REFUSE. The encoding is self-delimiting, so a decode that
// ends before the input does means the caller handed us something other than
// one payload: a concatenation, a truncated-then-padded buffer, a framing bug.

#include <array>
#include <bit>
#include <cstring>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <fmt/format.h>

#include <hven/detail/model/problem_access.h>
#include <hven/detail/warmstart/warm_start_access.h>
#include <hven/model/problem.h>
#include <hven/warmstart/warm_start.h>

namespace hven {

namespace {

static_assert(std::numeric_limits<double>::is_iec559,
              "the warm-start byte form writes IEEE-754 double bit patterns");
static_assert(sizeof(double) == 8, "the warm-start byte form writes 8-byte doubles");
static_assert(sizeof(int) == 4, "the warm-start byte form writes the partition count as an i32");

constexpr std::size_t kMagicSize = 8;
constexpr std::array<unsigned char, kMagicSize> kMagic = {'H', 'V', 'E', 'N', 'W', 'S', 'D', 0x00};

/// The size in bytes of one element of each length-prefixed run, for the
/// bounds check on a declared length.
constexpr std::size_t kDoubleSize = 8;
constexpr std::size_t kByteSize = 1;

/// The fixed size of one extension's two length fields, used only to bound the
/// declared extension COUNT: an extension is at least its two u64 lengths, so a
/// count larger than remaining/16 cannot be honoured no matter what follows.
constexpr std::size_t kMinExtensionSize = 16;

void append_u32(std::vector<std::byte> &out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFU));
    }
}

void append_u64(std::vector<std::byte> &out, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) {
        out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFU));
    }
}

void append_double(std::vector<std::byte> &out, double value) {
    append_u64(out, std::bit_cast<std::uint64_t>(value));
}

void append_vector(std::vector<std::byte> &out, const Eigen::VectorXd &vector) {
    append_u64(out, static_cast<std::uint64_t>(vector.size()));
    for (Eigen::Index i = 0; i < vector.size(); ++i) {
        append_double(out, vector[i]);
    }
}

/// A one-pass cursor over the encoding that refuses, rather than reads, past
/// the end of its span. Every accessor names the offset it is at and what it
/// wanted there, so a refusal locates itself in the byte stream.
class Reader {
  public:
    explicit Reader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}

    std::size_t offset() const noexcept { return offset_; }
    std::size_t remaining() const noexcept { return bytes_.size() - offset_; }

    /// @throws std::invalid_argument if fewer than `count` bytes remain.
    std::span<const std::byte> take(std::size_t count, std::string_view what) {
        if (count > remaining()) {
            throw std::invalid_argument(fmt::format(
                "deserialize_warm_start: the input ends at byte {0}, but {1} byte(s) were "
                "expected at byte offset {2} for {3}",
                bytes_.size(), count, offset_, what));
        }
        const std::span<const std::byte> taken = bytes_.subspan(offset_, count);
        offset_ += count;
        return taken;
    }

    std::uint32_t read_u32(std::string_view what) {
        const std::span<const std::byte> raw = take(4, what);
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(std::to_integer<unsigned char>(raw[i])) << (8 * i);
        }
        return value;
    }

    std::uint64_t read_u64(std::string_view what) {
        const std::span<const std::byte> raw = take(8, what);
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(raw[i])) << (8 * i);
        }
        return value;
    }

    /// Reads a u64 count and refuses it here, at the length field's own offset,
    /// if the input cannot hold `count` elements of `element_size` bytes.
    ///
    /// @throws std::invalid_argument on a short read of the length itself, or
    ///         on a length the remaining input cannot hold.
    std::uint64_t read_length(std::string_view what, std::size_t element_size) {
        const std::size_t length_offset = offset_;
        const std::uint64_t count = read_u64(what);
        if (count > static_cast<std::uint64_t>(remaining() / element_size)) {
            throw std::invalid_argument(fmt::format(
                "deserialize_warm_start: the length field at byte offset {0} for {1} declares "
                "{2} element(s) of {3} byte(s), but only {4} byte(s) remain in a {5}-byte input",
                length_offset, what, count, element_size, remaining(), bytes_.size()));
        }
        return count;
    }

    Eigen::VectorXd read_vector(std::string_view what) {
        const std::uint64_t count = read_length(what, kDoubleSize);
        Eigen::VectorXd vector(static_cast<Eigen::Index>(count));
        for (std::uint64_t i = 0; i < count; ++i) {
            vector[static_cast<Eigen::Index>(i)] = std::bit_cast<double>(read_u64(what));
        }
        return vector;
    }

  private:
    std::span<const std::byte> bytes_;
    std::size_t offset_ = 0;
};

std::string hex_dump(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte byte : bytes) {
        fmt::format_to(std::back_inserter(text), "{}{:02x}", text.empty() ? "" : " ",
                       std::to_integer<unsigned char>(byte));
    }
    return text;
}

/// The encoding's exact length. A reserve hint only -- the writer below, not
/// this function, defines the layout, so a drift here costs a reallocation and
/// nothing else.
std::size_t encoded_size_hint(const WarmStart &data) {
    std::size_t size = kMagicSize + 4; // magic + version
    size += 4 * 8;                     // four block counts
    size += static_cast<std::size_t>(detail::WarmStartAccess::primal(data).size() +
                                     detail::WarmStartAccess::eq(data).size() +
                                     detail::WarmStartAccess::iq(data).size() +
                                     detail::WarmStartAccess::bound(data).size()) *
            kDoubleSize;
    size += 8 + 8; // the stamp's two conjuncts
    size += 8;     // the extension count
    for (const WarmExtension &extension : detail::WarmStartAccess::extensions(data)) {
        size += kMinExtensionSize + extension.tag.size() + extension.payload.size();
    }
    return size;
}

} // namespace

std::vector<std::byte> serialize_warm_start(const WarmStart &data) {
    std::vector<std::byte> out;
    out.reserve(encoded_size_hint(data));
    for (const unsigned char byte : kMagic) {
        out.push_back(static_cast<std::byte>(byte));
    }
    append_u32(out, kWarmStartFormatVersion);

    append_vector(out, detail::WarmStartAccess::primal(data));
    append_vector(out, detail::WarmStartAccess::eq(data));
    append_vector(out, detail::WarmStartAccess::iq(data));
    append_vector(out, detail::WarmStartAccess::bound(data));

    append_u64(out, detail::WarmStartAccess::key(data).declaration_digest);
    append_u64(out, detail::WarmStartAccess::key(data).bound_digest);

    append_u64(out, static_cast<std::uint64_t>(detail::WarmStartAccess::extensions(data).size()));
    for (const WarmExtension &extension : detail::WarmStartAccess::extensions(data)) {
        append_u64(out, static_cast<std::uint64_t>(extension.tag.size()));
        for (const char character : extension.tag) {
            out.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
        }
        append_u64(out, static_cast<std::uint64_t>(extension.payload.size()));
        out.insert(out.end(), extension.payload.begin(), extension.payload.end());
    }
    return out;
}

WarmStart deserialize_warm_start(std::span<const std::byte> bytes) {
    Reader reader(bytes);

    const std::span<const std::byte> magic = reader.take(kMagicSize, "the format magic");
    for (std::size_t i = 0; i < kMagicSize; ++i) {
        if (std::to_integer<unsigned char>(magic[i]) != kMagic[i]) {
            throw std::invalid_argument(fmt::format(
                "deserialize_warm_start: expected the 8-byte format magic 48 56 45 4e 57 53 "
                "44 00 (\"HVENWSD\\0\") at byte offset 0, found {0}",
                hex_dump(magic)));
        }
    }

    const std::uint32_t version = reader.read_u32("the format version");
    if (version != kWarmStartFormatVersion) {
        // NAMING BOTH VERSIONS, always, and the note that follows is GATED
        // ON THE VERSION IT IS ABOUT, because the three cases are three
        // different problems. v1 is the one format this project wrote whose
        // key slot was a three-conjunct LAYOUT key where this build's is a
        // two-conjunct DECLARATION key, and converting one into the other
        // would mean inventing a declaration digest out of a claim digest --
        // so: re-export, do not convert. A version ABOVE ours is the opposite
        // problem, the payload is fine and this build is the old one, and the
        // v1 story would send that reader to a format-change explanation instead of to their
        // toolchain. Anything else gets the two numbers and no story.
        const char *note = "";
        if (version == 1) {
            note = " A version 1 payload carries the pre-ruling layout stamp, which cannot be "
                   "converted -- re-export it from the engine that produced it.";
        } else if (version > kWarmStartFormatVersion) {
            note = " That is a NEWER format than this build reads: the payload is fine and this "
                   "build is the old one -- read it with a build that writes its version.";
        }
        throw std::invalid_argument(
            fmt::format("deserialize_warm_start: the format version at byte offset {0} is {1}, "
                        "which this build does not read; it writes and reads version {2}.{3}",
                        kMagicSize, version, kWarmStartFormatVersion, note));
    }

    WarmStart data;
    detail::WarmStartAccess::primal(data) = reader.read_vector("the primal block");
    detail::WarmStartAccess::eq(data) = reader.read_vector("the equality-multiplier block");
    detail::WarmStartAccess::iq(data) = reader.read_vector("the inequality-multiplier block");
    detail::WarmStartAccess::bound(data) = reader.read_vector("the bound-multiplier block");

    detail::WarmStartAccess::key(data).declaration_digest =
        reader.read_u64("the stamp's declaration digest");
    detail::WarmStartAccess::key(data).bound_digest = reader.read_u64("the stamp's bound digest");

    const std::uint64_t extension_count =
        reader.read_length("the extension list", kMinExtensionSize);
    detail::WarmStartAccess::extensions(data).reserve(static_cast<std::size_t>(extension_count));
    for (std::uint64_t i = 0; i < extension_count; ++i) {
        WarmExtension extension;
        const std::uint64_t tag_size = reader.read_length("an extension tag", kByteSize);
        const std::span<const std::byte> tag =
            reader.take(static_cast<std::size_t>(tag_size), "an extension tag");
        extension.tag.resize(static_cast<std::size_t>(tag_size));
        if (tag_size > 0) {
            std::memcpy(extension.tag.data(), tag.data(), static_cast<std::size_t>(tag_size));
        }
        const std::uint64_t payload_size = reader.read_length("an extension payload", kByteSize);
        const std::span<const std::byte> payload =
            reader.take(static_cast<std::size_t>(payload_size), "an extension payload");
        extension.payload.assign(payload.begin(), payload.end());
        detail::WarmStartAccess::extensions(data).push_back(std::move(extension));
    }

    if (reader.remaining() != 0) {
        throw std::invalid_argument(
            fmt::format("deserialize_warm_start: the payload ends at byte offset {0}, but the "
                        "input carries {1} trailing byte(s) after it",
                        reader.offset(), reader.remaining()));
    }
    return data;
}

// --- The row-space face (WarmStart::lambda, WarmStart::seed) ---------------
//
// The stored blocks are the engine split; these two map them to and from the
// problem's row space (the space SolveResult::lambda reports), through the
// same per-problem map the result's own lambda is built with.

Vec WarmStart::lambda(const Problem &problem) const {
    const DeclarationKey live = detail::ProblemAccess::declaration_key(problem);
    if (!(structure_key_ == live)) {
        throw std::invalid_argument(
            fmt::format("WarmStart::lambda: this warm start was taken under declaration key {0:#x} "
                        "but the problem's declaration keys {1:#x}; it describes a different "
                        "problem",
                        structure_key_.digest(), live.digest()));
    }
    Index me = 0;
    Index mi = 0;
    detail::ProblemAccess::row_counts(problem, me, mi);
    if (eq_lmults_.size() != me || iq_lmults_.size() != mi) {
        throw std::invalid_argument(
            fmt::format("WarmStart::lambda: the multiplier blocks hold {0} equality and {1} "
                        "inequality entries, but the problem has {2} equality and {3} inequality "
                        "rows",
                        eq_lmults_.size(), iq_lmults_.size(), me, mi));
    }
    return detail::ProblemAccess::compose_rows(problem, eq_lmults_, iq_lmults_);
}

WarmStart WarmStart::seed(const Problem &problem, ConstVecRef x, ConstVecRef lambda,
                          ConstVecRef z) {
    const Index n = problem.num_variables();
    const Index m = problem.num_constraints();
    if (lambda.size() != m) {
        throw std::invalid_argument(fmt::format(
            "WarmStart::seed: lambda holds {0} entries but the problem has {1} rows; one "
            "multiplier per row of the problem's row space is required",
            lambda.size(), m));
    }
    if (x.size() == 0) {
        if (z.size() != 0) {
            throw std::invalid_argument(fmt::format(
                "WarmStart::seed: x is empty (the multipliers-only form) but z holds {0} "
                "entries; z travels only with a primal point",
                z.size()));
        }
    } else {
        if (x.size() != n) {
            throw std::invalid_argument(
                fmt::format("WarmStart::seed: x holds {0} entries but the problem has {1} "
                            "variables",
                            x.size(), n));
        }
        if (z.size() != n) {
            throw std::invalid_argument(fmt::format(
                "WarmStart::seed: z holds {0} entries but the problem has {1} variables; a "
                "seed with a primal point carries one bound multiplier per variable",
                z.size(), n));
        }
    }

    WarmStart out;
    const Vec lambda_row = lambda;
    detail::ProblemAccess::split_rows(problem, lambda_row, out.eq_lmults_, out.iq_lmults_);
    out.primal_ = x;
    out.bound_lmults_ = z;
    out.structure_key_ = detail::ProblemAccess::declaration_key(problem);
    return out;
}

} // namespace hven
