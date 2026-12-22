/*
 * A consumer written against the frozen v2.0.0 header, compiled and linked against today's
 * shared library. It exercises all 23 v2.0.0 exports and checks that the data crossing the
 * boundary still has the meaning the old header promised.
 */
#include <cpp-pinyin2/ext/c_api.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "ABI v2.0.0 consumer failed at %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
            return 1;                                                                                                  \
        }                                                                                                              \
    }                                                                                                                  \
    while (0)

int main(int argc, char **argv) {
    CHECK(argc >= 2);
    const char *root = argv[1];
    char user_dict[1024];
    char traditional_dict[1024];
    CHECK(snprintf(user_dict, sizeof user_dict, "%s/mandarin/user_dict.txt", root) > 0);
    CHECK(snprintf(traditional_dict, sizeof traditional_dict, "%s/mandarin/trans_word.txt", root) > 0);

    CHECK(cppp2_version() != NULL);
    CHECK(cppp2_code_text(CPPP2_OK) != NULL);
    CHECK(cppp2_code_text(CPPP2_ERR_INVALID_ARG) != NULL);
    (void)cppp2_dict_dir_candidate();

    cppp2_query_opts opts;
    memset(&opts, 0xA5, sizeof opts);
    cppp2_query_opts_init(&opts);
    CHECK(opts.struct_size == sizeof opts);
    CHECK(opts.style == -1);
    CHECK(opts.on_error == 0);
    CHECK(opts.include_candidates == 1);
    CHECK(opts.v_to_u == 0);
    CHECK(opts.mark_neutral_as_5 == 0);
    CHECK(opts.include_reading == 0);
    opts.style = 8; /* Mandarin TONE3 */
    opts.include_reading = 1;

    cppp2_error err;
    memset(&err, 0xA5, sizeof err);
    cppp2_engine *engine = cppp2_open(NULL, "mandarin", root, &err);
    CHECK(engine != NULL);
    CHECK(err.code == CPPP2_OK);
    CHECK(err.detail == NULL);

    cppp2_result *result = NULL;
    CHECK(cppp2_query(engine, "\xE4\xBD\xA0\xE5\xA5\xBD", &opts, &result) == CPPP2_OK);
    CHECK(result != NULL);
    CHECK(result->count == 2);
    CHECK(result->segments != NULL);
    CHECK(result->segments[0].failure_kind == CPPP2_OK);
    CHECK(result->segments[0].text != NULL);
    CHECK(strcmp(result->segments[0].rendered, "ni3") == 0);
    CHECK(strcmp(result->segments[1].rendered, "hao3") == 0);
    CHECK(result->segments[0].candidates != NULL);
    CHECK(result->segments[0].candidate_count > 0);
    CHECK(result->segments[0].candidates[0] != NULL);
    CHECK(result->segments[0].syllable_count == 1);
    CHECK(result->segments[0].syllables != NULL);
    const cppp2_syllable *ni = &result->segments[0].syllables[0];
    CHECK(strcmp(ni->initial, "n") == 0);
    CHECK(strcmp(ni->fin, "i") == 0);
    CHECK(ni->tone == 3);
    CHECK(ni->tone_kind == CPPP2_TONE_KIND_BASE);
    CHECK(ni->source == CPPP2_SOURCE_DICTIONARY || ni->source == CPPP2_SOURCE_PHRASE ||
          ni->source == CPPP2_SOURCE_USER_DICT);

    char *rendered = NULL;
    CHECK(cppp2_render_syllable(engine, ni, &opts, &rendered) == CPPP2_OK);
    CHECK(rendered != NULL);
    CHECK(strcmp(rendered, "ni3") == 0);
    cppp2_string_free(rendered);
    cppp2_result_free(result);

    cppp2_result *sandhi = NULL;
    CHECK(cppp2_query(engine, "\xE4\xBD\xA0\xE5\xA5\xBD", &opts, &sandhi) == CPPP2_OK);
    size_t changed = 999;
    CHECK(cppp2_apply_tone_sandhi(engine, sandhi, NULL, &changed) == CPPP2_OK);
    CHECK(changed == 1);
    CHECK(strcmp(sandhi->segments[0].rendered, "ni2") == 0);
    CHECK(strcmp(sandhi->segments[1].rendered, "hao3") == 0);
    cppp2_result_free(sandhi);

    cppp2_query_opts readings_opts;
    memset(&readings_opts, 0xA5, sizeof readings_opts);
    cppp2_query_opts_init(&readings_opts);
    readings_opts.style = 8;
    char **readings = NULL;
    size_t reading_count = 0;
    CHECK(cppp2_readings(engine, "\xE8\xA1\x8C", &readings_opts, &readings, &reading_count) == CPPP2_OK);
    CHECK(readings != NULL);
    CHECK(reading_count >= 2);
    cppp2_string_list_free(readings, reading_count);

    char *simplified = NULL;
    CHECK(cppp2_to_simplified(engine, "\xE5\xAD\xB8", &simplified) == CPPP2_OK);
    CHECK(simplified != NULL);
    CHECK(strcmp(simplified, "\xE5\xAD\xA6") == 0);
    cppp2_string_free(simplified);

    char *converted = NULL;
    CHECK(cppp2_tone_convert(engine, "ni3", 1, &converted) == CPPP2_OK);
    CHECK(converted != NULL);
    CHECK(strcmp(converted, "n\xC7\x90") == 0);
    cppp2_string_free(converted);

    int32_t polyphonic = 0;
    CHECK(cppp2_is_polyphonic(engine, "\xE8\xA1\x8C", &polyphonic) == CPPP2_OK);
    CHECK(polyphonic == 1);

    cppp2_style *styles = NULL;
    size_t style_count = 0;
    CHECK(cppp2_style_list(engine, &styles, &style_count) == CPPP2_OK);
    CHECK(styles != NULL);
    CHECK(style_count >= 3);
    CHECK(styles[0].name != NULL);
    cppp2_style_list_free(styles, style_count);

    char **dialects = NULL;
    size_t dialect_count = 0;
    CHECK(cppp2_dialect_ids(NULL, &dialects, &dialect_count) == CPPP2_OK);
    CHECK(dialects != NULL);
    CHECK(dialect_count >= 2);
    cppp2_string_list_free(dialects, dialect_count);

    memset(&err, 0xA5, sizeof err);
    CHECK(cppp2_load_user_dict_ex(engine, user_dict, 1, &err) == CPPP2_OK);
    CHECK(err.code == CPPP2_OK);
    CHECK(err.detail == NULL);
    memset(&err, 0xA5, sizeof err);
    CHECK(cppp2_load_traditional_dict_ex(engine, traditional_dict, 0, &err) == CPPP2_OK);
    CHECK(err.code == CPPP2_OK);
    CHECK(err.detail == NULL);
    CHECK(cppp2_load_user_dict(engine, user_dict, 1) == CPPP2_OK);
    CHECK(cppp2_load_traditional_dict(engine, traditional_dict, 0) == CPPP2_OK);

    cppp2_destroy(engine);

    memset(&err, 0, sizeof err);
    CHECK(cppp2_open(NULL, "no-such-dialect", root, &err) == NULL);
    CHECK(err.code == CPPP2_ERR_NOT_READY);
    CHECK(err.detail != NULL);
    CHECK(strstr(err.detail, "no-such-dialect") != NULL);
    cppp2_string_free(err.detail);

    puts("ABI v2.0.0 consumer passed");
    return 0;
}
