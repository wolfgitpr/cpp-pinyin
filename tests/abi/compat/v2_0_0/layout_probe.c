/*
 * Compiles once against the frozen v2.0.0 header and once against the current header.
 * check_compat.cmake compares the two outputs: a changed size, offset, alignment, field
 * type or enum value fails the ABI gate.
 */
#include <cpp-pinyin2/ext/c_api.h>

#include <stddef.h>
#include <stdio.h>

#if defined(_MSC_VER) && !defined(__clang__)
#define TYPE_TAG(x) "type-not-probed-by-msvc-c"
#else
#define TYPE_TAG(x)                                                                                                    \
    _Generic((x),                                                                                                      \
        int32_t: "int32_t",                                                                                            \
        size_t: "size_t",                                                                                              \
        char *: "char*",                                                                                               \
        const char *: "const char*",                                                                                   \
        const char *const *: "const char*const*",                                                                      \
        const cppp2_syllable *: "const cppp2_syllable*",                                                               \
        cppp2_engine *: "cppp2_engine*",                                                                               \
        cppp2_registry *: "cppp2_registry*",                                                                           \
        cppp2_error *: "cppp2_error*",                                                                                 \
        cppp2_style *: "cppp2_style*",                                                                                 \
        cppp2_segment *: "cppp2_segment*",                                                                             \
        default: "UNEXPECTED_TYPE")
#endif

#if defined(_MSC_VER)
#define ABI_ALIGNOF(T) __alignof(T)
#else
#define ABI_ALIGNOF(T) __alignof__(T)
#endif

#define REPORT_STRUCT(T) printf("struct %s size=%zu align=%zu\n", #T, sizeof(T), ABI_ALIGNOF(T))
#define REPORT_FIELD(T, F)                                                                                             \
    printf("field %s.%s offset=%zu size=%zu type=%s\n", #T, #F, offsetof(T, F), sizeof(((T *)0)->F),                   \
           TYPE_TAG(((T *)0)->F))
#define REPORT_ENUM(NAME, VALUE) printf("enum %s value=%d\n", #NAME, (int)(VALUE))

int main(void) {
    REPORT_STRUCT(cppp2_error);
    REPORT_FIELD(cppp2_error, code);
    REPORT_FIELD(cppp2_error, reserved_0);
    REPORT_FIELD(cppp2_error, detail);

    REPORT_STRUCT(cppp2_style);
    REPORT_FIELD(cppp2_style, name);
    REPORT_FIELD(cppp2_style, alias);
    REPORT_FIELD(cppp2_style, is_default);

    REPORT_STRUCT(cppp2_query_opts);
    REPORT_FIELD(cppp2_query_opts, struct_size);
    REPORT_FIELD(cppp2_query_opts, style);
    REPORT_FIELD(cppp2_query_opts, on_error);
    REPORT_FIELD(cppp2_query_opts, include_candidates);
    REPORT_FIELD(cppp2_query_opts, v_to_u);
    REPORT_FIELD(cppp2_query_opts, mark_neutral_as_5);
    REPORT_FIELD(cppp2_query_opts, reserved_0);
    REPORT_FIELD(cppp2_query_opts, include_reading);
    REPORT_FIELD(cppp2_query_opts, reserved_1);

    REPORT_STRUCT(cppp2_syllable);
    REPORT_FIELD(cppp2_syllable, initial);
    REPORT_FIELD(cppp2_syllable, fin);
    REPORT_FIELD(cppp2_syllable, spelling);
    REPORT_FIELD(cppp2_syllable, tone);
    REPORT_FIELD(cppp2_syllable, tone_kind);
    REPORT_FIELD(cppp2_syllable, source);
    REPORT_FIELD(cppp2_syllable, reserved_0);

    REPORT_STRUCT(cppp2_segment);
    REPORT_FIELD(cppp2_segment, text);
    REPORT_FIELD(cppp2_segment, rendered);
    REPORT_FIELD(cppp2_segment, failure_kind);
    REPORT_FIELD(cppp2_segment, reserved_0);
    REPORT_FIELD(cppp2_segment, syllables);
    REPORT_FIELD(cppp2_segment, syllable_count);
    REPORT_FIELD(cppp2_segment, candidate_count);
    REPORT_FIELD(cppp2_segment, candidates);

    REPORT_STRUCT(cppp2_result);
    REPORT_FIELD(cppp2_result, count);
    REPORT_FIELD(cppp2_result, segments);

    REPORT_STRUCT(cppp2_tone_sandhi_opts);
    REPORT_FIELD(cppp2_tone_sandhi_opts, struct_size);
    REPORT_FIELD(cppp2_tone_sandhi_opts, third_tone);
    REPORT_FIELD(cppp2_tone_sandhi_opts, bu);
    REPORT_FIELD(cppp2_tone_sandhi_opts, yi);
    REPORT_FIELD(cppp2_tone_sandhi_opts, reserved_0);

    REPORT_ENUM(CPPP2_OK, CPPP2_OK);
    REPORT_ENUM(CPPP2_ERR_INVALID_ARG, CPPP2_ERR_INVALID_ARG);
    REPORT_ENUM(CPPP2_ERR_NOT_READY, CPPP2_ERR_NOT_READY);
    REPORT_ENUM(CPPP2_ERR_LOAD, CPPP2_ERR_LOAD);
    REPORT_ENUM(CPPP2_ERR_INTERNAL, CPPP2_ERR_INTERNAL);
    REPORT_ENUM(CPPP2_ERR_DICT_INCOMPATIBLE, CPPP2_ERR_DICT_INCOMPATIBLE);
    REPORT_ENUM(CPPP2_TONE_KIND_UNSPECIFIED, CPPP2_TONE_KIND_UNSPECIFIED);
    REPORT_ENUM(CPPP2_TONE_KIND_BASE, CPPP2_TONE_KIND_BASE);
    REPORT_ENUM(CPPP2_TONE_KIND_SANDHI, CPPP2_TONE_KIND_SANDHI);
    REPORT_ENUM(CPPP2_SOURCE_DICTIONARY, CPPP2_SOURCE_DICTIONARY);
    REPORT_ENUM(CPPP2_SOURCE_PHRASE, CPPP2_SOURCE_PHRASE);
    REPORT_ENUM(CPPP2_SOURCE_USER_DICT, CPPP2_SOURCE_USER_DICT);
    REPORT_ENUM(CPPP2_SOURCE_PLUGIN, CPPP2_SOURCE_PLUGIN);
    return 0;
}
