#include "Utf8Conv.h"
#include "c_api_internal.h"

#include <algorithm>

#include "Capabilities.h"
#include "toneUtil/ReadingCodec.h"

#include <cpp-pinyin2/core/U16Str.h>

using namespace cppp_detail;

// Query, result ownership, dictionary loaders, single-syllable rendering.
extern "C" {
int32_t cppp2_query(const cppp2_engine *engine, const char *text, const cppp2_query_opts *opts,
                    cppp2_result **out_result) {
    if (out_result == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    *out_result = nullptr;
    if (engine == nullptr || text == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        // Decode options once; includeReading is the caller's explicit switch.
        const cpp_pinyin::v2::EngineConfig cfg = config_of(opts);
        // Forward the engine's classification rather than inventing a code here.
        cpp_pinyin::v2::Outcome<cpp_pinyin::v2::Result> outcome = engine->engine.query(std::string_view(text), cfg);
        if (!outcome.has_value())
            return static_cast<int32_t>(outcome.error().code);
        cppp2_result *out = make_result(std::move(outcome).value(), cfg.includeReading);
        if (out == nullptr)
            return CPPP2_ERR_INTERNAL;
        *out_result = out;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

// One deletion releases the owner block (rows, segments, syllables and candidate arrays).
void cppp2_result_free(cppp2_result *result) {
    if (result == nullptr)
        return;
    delete cppp_detail::ownerOf(result);
}

// Render one structured syllable with the engine dialect's own style.
int32_t cppp2_render_syllable(const cppp2_engine *engine, const cppp2_syllable *syllable, const cppp2_query_opts *opts,
                              char **out_text) {
    if (out_text == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    *out_text = nullptr;
    if (engine == nullptr || syllable == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        if (syllable->initial == nullptr || syllable->fin == nullptr)
            return CPPP2_ERR_INVALID_ARG;
        // One syllable never carries a separator; check spelling as well as the two halves.
        if (hasSeparator(syllable->initial) || hasSeparator(syllable->fin) ||
            (syllable->spelling != nullptr && hasSeparator(syllable->spelling)))
            return CPPP2_ERR_INVALID_ARG;

        const cpp_pinyin::v2::EngineConfig cfg = config_of(opts);
        // Notation and converter come from the engine; the structure carries no dialect.
        const cpp_pinyin::v2::Dialect &dialect = engine->engine.dialect();
        // Use the same codec the engine resolved from its tables (identity + tone-marked plugins need this).
        // Re-deriving it from the converter alone split tone-marked readings as trailing-digit jyutping.
        const auto notation =
            static_cast<cpp_pinyin::v2::detail::ToneNotation>(cpp_pinyin::v2::detail::toneNotationForC(engine->engine));

        cpp_pinyin::v2::Syllable data;
        data.initial = syllable->initial;
        data.fin = syllable->fin;
        if (syllable->spelling != nullptr)
            data.spelling = syllable->spelling;
        data.tone = syllable->tone;
        data.tone_kind = static_cast<cpp_pinyin::v2::ToneKind>(syllable->tone_kind);
        data.source = static_cast<cpp_pinyin::v2::ReadingSource>(syllable->source);

        // Use spelling when present; otherwise rebuild from initial/fin and refuse an empty surface.
        const std::u16string spelling16 = cpp_pinyin::v2::toU16(data.spelling);
        const std::u16string surface =
            spelling16.empty() ? cpp_pinyin::v2::detail::surfaceOf(data, notation) : spelling16;
        if (surface.empty())
            return CPPP2_ERR_INVALID_ARG;

        // Same capability masking and style resolution as query().
        const cpp_pinyin::v2::detail::EffectiveCaps caps = cpp_pinyin::v2::detail::effectiveCaps(dialect, cfg);
        const std::u16string rendered = dialect.tone.convert(
            surface, cpp_pinyin::v2::resolveStyle(cfg.style, cpp_pinyin::v2::defaultStyleOf(dialect.styles)), caps.vToU,
            caps.neutralTone5);
        char *out = dup(cpp_pinyin::v2::toUtf8(rendered));
        if (out == nullptr)
            return CPPP2_ERR_INTERNAL;
        *out_text = out;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

int32_t cppp2_readings(const cppp2_engine *engine, const char *hanzi, const cppp2_query_opts *opts,
                       char ***out_readings, size_t *out_count) {
    if (out_readings != nullptr)
        *out_readings = nullptr;
    if (out_count != nullptr)
        *out_count = 0;
    if (out_readings == nullptr || out_count == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    if (engine == nullptr || hanzi == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        // Forward Engine::readings' outcome code instead of letting value() turn it into Internal.
        const cpp_pinyin::v2::Outcome<std::vector<std::string>> outcome =
            engine->engine.readings(std::string_view(hanzi), config_of(opts));
        if (!outcome.has_value())
            return static_cast<int32_t>(outcome.error().code);
        const std::vector<std::string> &items = outcome.value();
        // Empty result is NULL with count 0, never an allocated empty array.
        char **list = nullptr;
        if (!items.empty())
            list = dup_list(items, out_count);
        if (list == nullptr && !items.empty())
            return CPPP2_ERR_INTERNAL;
        *out_readings = list;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

int32_t cppp2_to_simplified(const cppp2_engine *engine, const char *text, char **out_text) {
    if (out_text == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    *out_text = nullptr;
    if (engine == nullptr || text == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        const auto converted = engine->engine.toSimplified(std::string_view(text));
        if (!converted.has_value())
            return static_cast<int32_t>(converted.error().code);
        char *out = dup(converted.value());
        if (out == nullptr)
            return CPPP2_ERR_INTERNAL;
        *out_text = out;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

int32_t cppp2_tone_convert(const cppp2_engine *engine, const char *reading, int32_t style, char **out_text) {
    if (out_text == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    *out_text = nullptr;
    if (engine == nullptr || reading == nullptr || reading[0] == '\0')
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        // One reading only; the dialect supplies normalization and conversion.
        if (hasSeparator(reading))
            return CPPP2_ERR_INVALID_ARG;
        const cpp_pinyin::v2::Dialect &dialect = engine->engine.dialect();
        // Validate the raw stored form before normalization: letters (ü included) plus one trailing tone digit.
        const std::u16string input = cpp_pinyin::v2::toU16(reading);
        // Any trailing digit is accepted; meaningful tone values are the dialect's business.
        if (input.size() < 2 || input.back() < u'0' || input.back() > u'9')
            return CPPP2_ERR_INVALID_ARG;
        for (std::size_t i = 0; i + 1 < input.size(); ++i) {
            const char16_t unit = input[i];
            const bool letter =
                (unit >= u'a' && unit <= u'z') || (unit >= u'A' && unit <= u'Z') || unit == 0x00FC || unit == 0x00DC;
            if (!letter)
                return CPPP2_ERR_INVALID_ARG;
        }
        const std::u16string internal = dialect.tone.normalizeReading(input);
        if (internal.empty())
            return CPPP2_ERR_INVALID_ARG;
        // Resolve -1 to the dialect default through the shared single authority.
        const int styleIndex = cpp_pinyin::v2::resolveStyle(style, cpp_pinyin::v2::defaultStyleOf(dialect.styles));
        // This entry converts styles only: v_to_u and neutral tone 5 stay off.
        const std::u16string rendered = dialect.tone.convert(internal, styleIndex, false, false);
        // An undeclared style returns the caller's original spelling unchanged, not the normalized pass-through.
        const bool declared =
            std::any_of(dialect.styles.begin(), dialect.styles.end(),
                        [styleIndex](const cpp_pinyin::v2::StyleDecl &decl) { return decl.alias == styleIndex; });
        const std::u16string answer = declared ? rendered : input;
        char *out = dup(cpp_pinyin::v2::toUtf8(answer));
        if (out == nullptr)
            return CPPP2_ERR_INTERNAL;
        *out_text = out;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

int32_t cppp2_is_polyphonic(const cppp2_engine *engine, const char *hanzi, int32_t *out_is_polyphonic) {
    if (out_is_polyphonic == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    *out_is_polyphonic = 0;
    if (engine == nullptr || hanzi == nullptr)
        return CPPP2_ERR_INVALID_ARG;
    try {
        if (!usable(engine))
            return CPPP2_ERR_NOT_READY;
        *out_is_polyphonic = engine->engine.isPolyphonic(std::string_view(hanzi)) ? 1 : 0;
        return CPPP2_OK;
    }
    catch (...) {
        return CPPP2_ERR_INTERNAL;
    }
}

// ---------------------------------------------------------------------- dictionaries ---

namespace
{
    /// Which table a load entry names; both entries share one body so with/without-err forms cannot drift.
    enum class LoadedTable { user, traditional };

    int32_t loadThrough(cppp2_engine *engine, const char *path, int32_t clear_existing, LoadedTable which,
                        cppp2_error *err) {
        if (err != nullptr) {
            err->code = CPPP2_OK;
            err->detail = nullptr;
        }
        // Fills the channel when there is one; the historical spelling passes NULL and only gets the code.
        const auto report = [err](const cpp_pinyin::v2::Error &error)
        {
            if (err != nullptr) {
                err->code = static_cast<int32_t>(error.code);
                err->detail = error.detail.empty() ? nullptr : dup(error.detail);
            }
            return static_cast<int32_t>(error.code);
        };
        if (engine == nullptr || path == nullptr)
            return report(cpp_pinyin::v2::Error{cpp_pinyin::v2::Code::InvalidArgument, "engine and path are required"});
        try {
            if (!usable(engine))
                return report(cpp_pinyin::v2::Error{cpp_pinyin::v2::Code::NotReady,
                                                    "the handle is not usable (a published handle never is)"});
            // Read the Outcome's code rather than boolean-converting it (which would collapse every error to Load).
            const auto loaded = which == LoadedTable::user
                ? engine->engine.loadUserDict(std::filesystem::u8path(path), clear_existing != 0)
                : engine->engine.loadTraditionalDict(std::filesystem::u8path(path), clear_existing != 0);
            if (!loaded.has_value())
                return report(loaded.error());
            return CPPP2_OK;
        }
        catch (...) {
            return report(cpp_pinyin::v2::Error{cpp_pinyin::v2::Code::Internal, {}});
        }
    }
}  // namespace

int32_t cppp2_load_user_dict(cppp2_engine *engine, const char *path, int32_t clear_existing) {
    return loadThrough(engine, path, clear_existing, LoadedTable::user, nullptr);
}

int32_t cppp2_load_traditional_dict(cppp2_engine *engine, const char *path, int32_t clear_existing) {
    return loadThrough(engine, path, clear_existing, LoadedTable::traditional, nullptr);
}

int32_t cppp2_load_user_dict_ex(cppp2_engine *engine, const char *path, int32_t clear_existing, cppp2_error *err) {
    return loadThrough(engine, path, clear_existing, LoadedTable::user, err);
}

int32_t cppp2_load_traditional_dict_ex(cppp2_engine *engine, const char *path, int32_t clear_existing,
                                       cppp2_error *err) {
    return loadThrough(engine, path, clear_existing, LoadedTable::traditional, err);
}

}  // extern "C"
