#pragma once

// Shared C ABI marshalling helpers (namespace cppp_detail). struct cppp2_engine stays in the global namespace
// because c_api.h forward-declares it there. See c_api.h and docs/CONTRACT.md for the public contract.

#include <cpp-pinyin2/ext/c_api.h>

#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/core/Types.h>
#include <cpp-pinyin2/ext/Registry.h>

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Frozen output layouts: reserved_0 fields claim the compiler holes and are never reused in 2.x. Moving a field,
// changing a width or reordering a tail must fail the build rather than break existing binaries.
static_assert(offsetof(cppp2_error, detail) == 2 * sizeof(int32_t),
              "cppp2_error: `detail` must follow `code` + `reserved_0`");
static_assert(offsetof(cppp2_syllable, reserved_0) == 3 * sizeof(void *) + 3 * sizeof(int32_t),
              "cppp2_syllable: `reserved_0` must sit in the trailing hole");
static_assert(offsetof(cppp2_segment, syllables) == 2 * sizeof(void *) + 2 * sizeof(int32_t),
              "cppp2_segment: `reserved_0` must sit in the hole before `syllables`");
static_assert(sizeof(cppp2_segment) == 4 * sizeof(void *) + 2 * sizeof(int32_t) + 2 * sizeof(size_t),
              "cppp2_segment: the tail must have no unclaimed padding left");

#ifndef CPP_PINYIN2_VERSION_STRING
#define CPP_PINYIN2_VERSION_STRING "0.0.0-unknown"
#endif


namespace cppp_detail
{

    // Allocate strings crossing the boundary with this library's allocator; never throw from error paths (a
    // failed copy yields NULL).
    inline char *dup(const char *s) {
        if (s == nullptr)
            return nullptr;
        const std::size_t n = std::strlen(s);
        auto *p = new (std::nothrow) char[n + 1];
        if (p != nullptr)
            std::memcpy(p, s, n + 1);
        return p;
    }

    inline char *dup(const std::string &s) {
        auto *p = new (std::nothrow) char[s.size() + 1];
        if (p != nullptr)
            std::memcpy(p, s.c_str(), s.size() + 1);
        return p;
    }

    // struct_size == 0 means the caller's copy is exactly this header's declaration.
#define CPPP_DECLARED_SIZE(opts) ((opts)->struct_size == 0 ? sizeof(cppp2_query_opts) : (opts)->struct_size)

    // Reads only the fields the caller's `struct_size` says exist (rule 6).
#define CPPP_HAS_FIELD(opts, member)                                                                                   \
    (CPPP_DECLARED_SIZE(opts) >= offsetof(cppp2_query_opts, member) + sizeof((opts)->member))

    inline cpp_pinyin::v2::EngineConfig config_of(const cppp2_query_opts *opts) {
        cpp_pinyin::v2::EngineConfig cfg;
        if (opts == nullptr)
            return cfg;
        if (CPPP_HAS_FIELD(opts, style))
            cfg.style = opts->style;
        if (CPPP_HAS_FIELD(opts, on_error))
            cfg.onError =
                (opts->on_error == 1) ? cpp_pinyin::v2::ErrorHandling::Drop : cpp_pinyin::v2::ErrorHandling::Default;
        if (CPPP_HAS_FIELD(opts, include_candidates))
            cfg.includeCandidates = (opts->include_candidates != 0);
        if (CPPP_HAS_FIELD(opts, v_to_u))
            cfg.vToU = (opts->v_to_u != 0);
        if (CPPP_HAS_FIELD(opts, mark_neutral_as_5))
            cfg.markNeutralAs5 = (opts->mark_neutral_as_5 != 0);
        // A caller whose declared prefix ends before include_reading keeps the default (false).
        if (CPPP_HAS_FIELD(opts, include_reading))
            cfg.includeReading = (opts->include_reading != 0);
        return cfg;
    }

    // Syllable separators: whitespace, comma, colon, hyphen, apostrophe and slash. None can occur inside one
    // syllable's spelling, so their presence identifies a multi-syllable string for render_syllable to refuse.
    // "Whitespace" is the Unicode White_Space set, not only ASCII: a caller passing "ni3<U+3000>hao3" must
    // get INVALID_ARG just like the ASCII-space spelling instead of feeding two syllables to the converter.
    inline bool hasSeparator(const char *s) {
        if (s == nullptr)
            return false;
        const auto *bytes = reinterpret_cast<const unsigned char *>(s);
        for (size_t i = 0; bytes[i] != 0; ++i) {
            const unsigned char c = bytes[i];
            switch (c) {
            case ' ':
            case '\t':
            case '\r':
            case '\n':
            case '\v':
            case '\f':
            case ',':
            case ':':
            case '-':
            case '\'':
            case '/':
                return true;
            default:
                break;
            }
            // Multi-byte UTF-8 White_Space values. Checking the complete sequence here avoids allocating and
            // works on the NUL-terminated boundary strings the C ABI owns; a truncated sequence never matches.
            if (c == 0xC2 && (bytes[i + 1] == 0x85 || bytes[i + 1] == 0xA0))
                return true;  // U+0085 NEXT LINE, U+00A0 NO-BREAK SPACE
            if (c == 0xE1 && bytes[i + 1] == 0x9A && bytes[i + 2] == 0x80)
                return true;  // U+1680
            if (c == 0xE2 && bytes[i + 1] == 0x80 &&
                ((bytes[i + 2] >= 0x80 && bytes[i + 2] <= 0x8A) || bytes[i + 2] == 0xA8 || bytes[i + 2] == 0xA9 ||
                 bytes[i + 2] == 0xAF))
                return true;  // U+2000..200A, U+2028, U+2029, U+202F
            if (c == 0xE2 && bytes[i + 1] == 0x81 && bytes[i + 2] == 0x9F)
                return true;  // U+205F
            if (c == 0xE3 && bytes[i + 1] == 0x80 && bytes[i + 2] == 0x80)
                return true;  // U+3000 IDEOGRAPHIC SPACE
        }
        return false;
    }

    // One owner block per result. Public char pointers are views into moved rows or auxiliary arrays and are
    // all released by one deletion. pub must remain first (checked below) so its address recovers the owner.
    //
    struct ResultOwner {
        // `pub` is FIRST: the pointer handed to C is this block's address, so the releaser recovers the owner
        // with one reinterpret_cast. The static_assert below pins the order -- it is load-bearing, not style.
        cppp2_result pub{};
        // The engine's rows are moved into the owner and kept alive there; every public char pointer
        // views a string inside one of these rows (or an override below), so nothing is copied twice.
        cpp_pinyin::v2::Result rows;
        std::vector<cppp2_segment> segments;
        std::vector<cppp2_syllable> syllables;
        std::vector<const char *> candidatePtrs;
        std::vector<std::string> renderedOverrides;
        explicit ResultOwner(cpp_pinyin::v2::Result &&input) : rows(std::move(input)) {}
    };

    /// The owner block a public result pointer addresses (its FIRST member). One function, so the invariant is
    /// stated once: `cppp2_result_free` and the tone-sandhi entry both recover through here.
    inline ResultOwner *ownerOf(cppp2_result *result) noexcept { return reinterpret_cast<ResultOwner *>(result); }
    static_assert(offsetof(ResultOwner, pub) == 0, "cppp2_result_free recovers the owner by address");

    inline cppp2_result *make_result(cpp_pinyin::v2::Result &&r, bool includeReading) {
        // includeReading is the caller's switch, never inferred from empty data. A non-failed span gets one
        // syllable when requested; a failed span never does. Moved rows keep their string buffers stable.
        auto ownerHolder = std::unique_ptr<ResultOwner>(new (std::nothrow) ResultOwner(std::move(r)));
        ResultOwner *owner = ownerHolder.get();
        if (owner == nullptr)
            return nullptr;
        const size_t count = owner->rows.size();
        owner->segments.resize(count);
        size_t candidateTotal = 0;
        for (const auto &row : owner->rows)
            candidateTotal += row.candidates.size();
        owner->candidatePtrs.reserve(candidateTotal);
        owner->pub.count = count;
        owner->pub.segments = owner->segments.empty() ? nullptr : owner->segments.data();

        for (size_t i = 0; i < count; ++i) {
            cpp_pinyin::v2::Segment &s = owner->rows[i];
            cppp2_segment &slot = owner->segments[i];
            slot.text = s.text.c_str();
            slot.rendered = s.rendered.c_str();
            slot.failure_kind = static_cast<int32_t>(s.failure_kind);

            if (includeReading && s.failure_kind == cpp_pinyin::v2::Code::Ok) {
                if (owner->syllables.empty())
                    owner->syllables.resize(count);
                cppp2_syllable &data = owner->syllables[i];
                data.initial = s.reading.initial.c_str();
                data.fin = s.reading.fin.c_str();
                data.spelling = s.reading.spelling.c_str();
                data.tone = s.reading.tone;
                data.tone_kind = static_cast<int32_t>(s.reading.tone_kind);
                data.source = static_cast<int32_t>(s.reading.source);
                slot.syllables = &data;
                slot.syllable_count = 1;
            }

            if (s.candidates.empty())
                continue;
            const size_t first = owner->candidatePtrs.size();
            for (const auto &candidate : s.candidates)
                owner->candidatePtrs.push_back(candidate.c_str());
            slot.candidates = owner->candidatePtrs.data() + first;
            slot.candidate_count = s.candidates.size();
        }
        return &ownerHolder.release()->pub;
    }

    // Shared by cppp2_dialect_ids and cppp2_readings: a NULL-terminated-free array of owned strings.
    inline char **dup_list(const std::vector<std::string> &items, size_t *out_count) {
        auto **list = new (std::nothrow) char *[(items.empty() ? 1 : items.size())]();
        if (list == nullptr)
            return nullptr;
        for (size_t i = 0; i < items.size(); ++i) {
            list[i] = dup(items[i]);
            if (list[i] == nullptr) {
                for (size_t j = 0; j < i; ++j)
                    delete[] list[j];
                delete[] list;
                return nullptr;
            }
        }
        *out_count = items.size();
        return list;
    }

    inline void free_list(char **list, size_t count) {
        if (list == nullptr)
            return;
        for (size_t i = 0; i < count; ++i)
            delete[] list[i];
        delete[] list;
    }

}  // namespace cppp_detail

// ---------------------------------------------------------------------------- handle ---

// A published handle owns exactly one engine; open failures are reported through err and publish no handle.
struct cppp2_engine {
    cpp_pinyin::v2::Engine engine;
};

// Usability guard: published handles are never unusable, but a resolve yielding an empty id must still answer
// CPPP2_ERR_NOT_READY rather than run a query.
inline bool usable(const cppp2_engine *handle) { return handle != nullptr && !handle->engine.dialect().id.empty(); }
