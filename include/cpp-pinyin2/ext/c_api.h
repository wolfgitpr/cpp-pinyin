/*
 * cpp-pinyin2 C ABI: a flat extern "C" surface over cpp_pinyin::v2::Engine for C and FFI shells.
 *
 * Ownership: cppp2_engine is an opaque paired handle. UTF-8 goes in and out; every string, list or result
 * returned by this library is freed BY THIS LIBRARY (a different CRT's free() corrupts the heap on Windows).
 * No exception crosses the boundary; booleans use int32_t. cppp2_result is a snapshot and stays valid after
 * cppp2_destroy; strings borrowed from a handle do not.
 *
 * ABI STABILITY: the C ABI has been a released contract since v2.0.0. Inside 2.x existing symbols keep their
 * names, signatures and meaning; new symbols may be appended. Only cppp2_query_opts and cppp2_tone_sandhi_opts
 * grow, and only by the struct_size rule: new fields follow the whole old sizeof, never its padding.
 * Output structs (cppp2_result, cppp2_segment, cppp2_syllable, cppp2_style, cppp2_error) never gain, reorder,
 * resize or remove members in 2.x. Frozen baselines live under tests/abi/ and tests/abi/compat/v2_0_0/.
 * cppp2_version() reports PROJECT_VERSION, not an ABI version.
 *
 * THREADS: after cppp2_open, reads may run concurrently on one handle. cppp2_load_user_dict(_ex) and
 * cppp2_load_traditional_dict(_ex) mutate the engine and must NOT overlap a read on another thread.
 *
 * Deliberately absent: a C disambiguation callback (C++ std::function cannot be constructed from C) and C
 * dialect registration (a Dialect is built from C++ function pointers). See docs/CONTRACT.md for the full rules.
 */

/* Portable include guard: this is the one public header compiled as C and as C++. */
#ifndef CPP_PINYIN2_C_API_H
#define CPP_PINYIN2_C_API_H

#include <stddef.h>
#include <stdint.h>

#include <cpp-pinyin2/core/PinyinGlobal.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status codes, numerically identical to cpp_pinyin::v2::Code. Append only. */
enum {
    CPPP2_OK = 0,
    /* NULL required argument. Empty text is legal; only cppp2_open's dialect_id/dict_dir and
     * cppp2_tone_convert's reading reject empty strings. A failed span in a query also carries this code.
     * NULL handles are not uniform: cppp2_style_list answers CPPP2_ERR_NOT_READY, while query entries
     * answer CPPP2_ERR_INVALID_ARG. */
    CPPP2_ERR_INVALID_ARG = 1,
    /* Handle unusable, or cppp2_open did not find the requested dialect id in the registry (never resolved to
     * another dialect; err->detail names it). Successful opens never publish a not-ready handle. */
    CPPP2_ERR_NOT_READY = 2,
    /* Dictionary loading failed (missing/unreadable/invalid table), from cppp2_open or either loader. */
    CPPP2_ERR_LOAD = 3,
    /* Exception caught at the boundary or allocation failure while marshalling. */
    CPPP2_ERR_INTERNAL = 4,
    /* dialect.json declares a min_library newer than this library. Missing min_library means no requirement. */
    CPPP2_ERR_DICT_INCOMPATIBLE = 5
};

/* Text for a status code: static, never NULL, never freed, valid in any handle state. Values outside the
 * domain are reported as unknown rather than aborting. */
CPP_PINYIN2_EXPORT const char *cppp2_code_text(int32_t code);

/* Error channel of the entry points. code is a status value; detail belongs to the CALLER (free with
 * cppp2_string_free) and is NULL on success or when a failure has no detail. Functions taking cppp2_error*
 * write both fields before returning, so callers need not pre-initialise it. */
typedef struct cppp2_error {
    int32_t code;
    int32_t reserved_0; /* claims the hole after code; never an option or reused field */
    char *detail;
} cppp2_error;

/* Opaque C++ host-owned registry. NULL means the library's built-in registry (mandarin, cantonese). */
typedef struct cppp2_registry cppp2_registry;

/* Opaque engine handle. */
typedef struct cppp2_engine cppp2_engine;

/* Library version (static, never freed). */
CPP_PINYIN2_EXPORT const char *cppp2_version(void);

/* UTF-8 dictionary root this build installed to (module-relative), or NULL when it has no anchor (static
 * build). Static, never freed. It is not a default and not an environment override: cppp2_open still
 * requires dict_dir. Paths on Windows are returned as UTF-8. */
CPP_PINYIN2_EXPORT const char *cppp2_dict_dir_candidate(void);

/* One row of the dialect's own style table. */
typedef struct cppp2_style {
    const char *name; /* dialect's name, e.g. "tone2" */
    int32_t alias; /* number carried in cppp2_query_opts::style */
    int32_t is_default; /* 1 for the dialect's default style, else 0 */
} cppp2_style;

/* Writes the engine dialect's style rows. Zero styles is success with *out_styles NULL and *out_count 0.
 * Free with cppp2_style_list_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_style_list(const cppp2_engine *engine, cppp2_style **out_styles, size_t *out_count);

CPP_PINYIN2_EXPORT void cppp2_style_list_free(cppp2_style *styles, size_t count);
/* Frees a string returned by this library. NULL is a no-op. */
CPP_PINYIN2_EXPORT void cppp2_string_free(char *s);
/* Frees the NULL-terminated pointer array returned by cppp2_dialect_ids / cppp2_readings, strings included. */
CPP_PINYIN2_EXPORT void cppp2_string_list_free(char **list, size_t count);

/* Opens an engine for dialect_id (a registry id, or a built-in when registry is NULL) over dict_dir. Both
 * strings are required; there is no implicit path. Returns NULL on failure:
 *   CPPP2_ERR_INVALID_ARG  missing argument
 *   CPPP2_ERR_NOT_READY    unknown dialect id (detail names it; never substituted)
 *   CPPP2_ERR_LOAD         dictionary refused (detail names the failing file)
 *   CPPP2_ERR_DICT_INCOMPATIBLE  dictionary requires a newer library
 *   CPPP2_ERR_INTERNAL     boundary exception/allocation failure
 * The registry is read only while opening. On success err is CPPP2_OK with detail NULL. */
CPP_PINYIN2_EXPORT cppp2_engine *cppp2_open(const cppp2_registry *registry, const char *dialect_id,
                                            const char *dict_dir, cppp2_error *err);

/* Destroys an engine; NULL is a no-op. Results and objects explicitly returned to the caller stay valid
 * until their matching free function is called. The handle and anything borrowed from it become invalid. */
CPP_PINYIN2_EXPORT void cppp2_destroy(cppp2_engine *engine);

/* Known dialect ids in ascending byte order; registry NULL reports the built-ins. On success *out_ids holds
 * *out_count strings (NULL/0 if empty); on error both outputs are cleared. Free with cppp2_string_list_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_dialect_ids(const cppp2_registry *registry, char ***out_ids, size_t *out_count);

/* -------------------------------------------------------------------- queries --- */

/* Caller-owned options for cppp2_query, cppp2_render_syllable and cppp2_readings. struct_size declares the
 * caller's struct size: only covered fields are read or written; 0 means "this header's struct". Passing NULL
 * to an entry means defaults. cppp2_query_opts_init also respects a smaller declared prefix. A future field is
 * appended only after the whole old sizeof; reserved_* fields claim padding first and are never options.
 * style is the dialect's numbering (0 = NORMAL is the only value every dialect shares); -1 means the dialect's
 * default, which is what cppp2_query_opts_init selects. Unsupported styles pass the input through unchanged. */
typedef struct cppp2_query_opts {
    size_t struct_size;
    int32_t style;
    int32_t on_error; /* 0 = Default (mark failed spans), 1 = Drop */
    int32_t include_candidates; /* 0/1, default 1: build candidate strings */
    int32_t v_to_u; /* 0/1, where the dialect supports it */
    int32_t mark_neutral_as_5; /* 0/1, where the dialect supports it */
    /* RESERVED (S9c): never read, written or reused. Completes the 32-byte (LP64) / 28-byte (32-bit) prefix
     * ending before include_reading. */
    int32_t reserved_0;
    /* 0/1, default 0: include one cppp2_syllable per successful span. 0 means "not requested", not "no reading". */
    int32_t include_reading;
    /* RESERVED (S9c): claims trailing padding (offset 36 on LP64, 32 on 32-bit); never read/written/reused.
     * A future option appends after sizeof (40 on LP64, 36 on 32-bit). */
    int32_t reserved_1;
} cppp2_query_opts;

/* Initializes the fields covered by struct_size to the defaults in the table below. */
CPP_PINYIN2_EXPORT void cppp2_query_opts_init(cppp2_query_opts *opts);

/* Which entry reads which option (fields outside the caller's declared struct_size keep their defaults):
 * field               default  query  render_syllable  readings
 * style                 -1     yes         yes          yes
 * on_error               0     yes          no           no
 * include_candidates     1     yes          no           no
 * v_to_u                 0     yes         yes          yes
 * mark_neutral_as_5      0     yes         yes          yes
 * include_reading        0     yes          no           no
 */
enum { CPPP2_TONE_KIND_UNSPECIFIED = 0, CPPP2_TONE_KIND_BASE = 1, CPPP2_TONE_KIND_SANDHI = 2 };
enum { CPPP2_SOURCE_DICTIONARY = 0, CPPP2_SOURCE_PHRASE = 1, CPPP2_SOURCE_USER_DICT = 2, CPPP2_SOURCE_PLUGIN = 3 };

/* One structured syllable (frozen output layout; no struct_size). tone is a dialect-internal category
 * (Mandarin 0..5, Cantonese 1..6; never comparable across dialects) and is filled for every style. tone_kind
 * and source describe the table entry and never change rendered bytes. initial is "" for a zero initial; fin
 * is the canonical final; spelling is the table's verbatim reading and takes precedence when rendering.
 * Zero-initialise a cppp2_syllable before filling it: every pointer is read as a value. */
typedef struct cppp2_syllable {
    const char *initial;
    const char *fin;
    const char *spelling;
    int32_t tone;
    int32_t tone_kind; /* CPPP2_TONE_KIND_* */
    int32_t source; /* CPPP2_SOURCE_* */
    int32_t reserved_0; /* claims the trailing hole; never an option or reused field */
} cppp2_syllable;

/* One input span (the C face of Segment), element of cppp2_result. rendered is the single rendered string;
 * it equals text on a failed span, whose failure_kind is a CPPP2_ERR_* status. candidates are rendered strings:
 * NULL/0 when not requested, {text} for a failed span. syllables is NULL/0 when include_reading was 0 or the
 * span failed; otherwise it has exactly one syllable per non-failed span (one span is one syllable). */
typedef struct cppp2_segment {
    const char *text;
    const char *rendered;
    int32_t failure_kind;
    int32_t reserved_0; /* claims the hole before syllables; never an option or reused field */
    const cppp2_syllable *syllables;
    size_t syllable_count;
    size_t candidate_count;
    const char *const *candidates;
} cppp2_segment;

/* A whole conversion: count spans (not input characters), owning its rows and strings. Free with ONE
 * cppp2_result_free call; copy out what you need first because all view pointers die with it. A result stays
 * valid after cppp2_destroy. With on_error == 1 failed spans are dropped instead of marked. Non-const
 * segments lets cppp2_apply_tone_sandhi rewrite rendered in place without changing layout. A caller never
 * builds a cppp2_result by hand. */
typedef struct cppp2_result {
    size_t count;
    cppp2_segment *segments;
} cppp2_result;

/* Options for cppp2_apply_tone_sandhi. struct_size follows the same rule as cppp2_query_opts; 0 means this
 * declaration's sizeof. NULL opts selects all three switches ON. reserved_0 claims trailing padding. */
typedef struct cppp2_tone_sandhi_opts {
    size_t struct_size;
    int32_t third_tone; /* 0/1: third-tone runs (你好 -> ni2 hao3) */
    int32_t bu; /* 0/1: 不 before a fourth tone (不是 -> bu2 shi4) */
    int32_t yi; /* 0/1: 一 before a fourth tone (一定 -> yi2 ding4) */
    int32_t reserved_0;
} cppp2_tone_sandhi_opts;

/* Post-processes a live result from cppp2_query in place, rewriting only each changed span's rendered string;
 * structured tone/spelling are left as query produced them. Rules live in core/ToneSandhi.h. Returns a status;
 * the number of rows changed goes to *out_changed (NULL allowed, reset to 0 on entry). NULL, or count != 0 with
 * NULL segments, returns CPPP2_ERR_INVALID_ARG. A zero-row {0, NULL} result is a successful no-op. The caller
 * must pass a result produced by cppp2_query on the same engine; caller-built non-empty results are unsupported.
 * `rendered` is library-owned: read it, but do not edit or replace it yourself; this entry is its only writer.
 * The owner keeps the original query rows, so repeating the same options is idempotent. Each call publishes
 * only newly enabled rewrites: out_changed counts rows changed by this call, all switches off is a no-op, and
 * enabling fewer rules never restores the lexical tones of earlier output.
 * A dialect without a sandhi pass (Cantonese) returns CPPP2_ERR_INVALID_ARG and changes nothing; an unusable
 * engine returns NOT_READY. */
CPP_PINYIN2_EXPORT int32_t cppp2_apply_tone_sandhi(const cppp2_engine *engine, cppp2_result *result,
                                                   const cppp2_tone_sandhi_opts *opts, size_t *out_changed);

/* Converts UTF-8 text to a newly allocated result; *out_result is NULL on failure. An unusable handle returns
 * CPPP2_ERR_NOT_READY rather than an empty result. Free with cppp2_result_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_query(const cppp2_engine *engine, const char *text, const cppp2_query_opts *opts,
                                       cppp2_result **out_result);
CPP_PINYIN2_EXPORT void cppp2_result_free(cppp2_result *result);

/* Renders one structured reading in opts' style using the dialect from engine (never a shell-side reimplementation).
 * A structure whose initial, fin or spelling contains a syllable separator (whitespace, ',', ':', '-', '\'', '/'),
 * or whose empty spelling requires a non-invertible projection, returns CPPP2_ERR_INVALID_ARG and *out_text NULL.
 * An unsupported style is not an error: the reading passes through unchanged. NULL args -> INVALID_ARG; unusable
 * handle -> NOT_READY; allocation/boundary failure -> INTERNAL. There is no input length cap. */
CPP_PINYIN2_EXPORT int32_t cppp2_render_syllable(const cppp2_engine *engine, const cppp2_syllable *syllable,
                                                 const cppp2_query_opts *opts, char **out_text);

/* Readings of the FIRST character of hanzi in opts' style, honouring v_to_u/mark_neutral_as_5. Order is the
 * dialect dictionary order and de-duplication uses the rendered string, keeping the first occurrence. Empty
 * input or malformed UTF-8 returns CPPP2_OK with *out_readings NULL and *out_count 0; any other non-empty
 * input yields at least one string (unknown characters answer with themselves). Free with cppp2_string_list_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_readings(const cppp2_engine *engine, const char *hanzi, const cppp2_query_opts *opts,
                                          char ***out_readings, size_t *out_count);

/* Traditional -> simplified for the FIRST character of text. Returns a status; the newly allocated answer is
 * *out_text and is freed with cppp2_string_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_to_simplified(const cppp2_engine *engine, const char *text, char **out_text);

/* Converts ONE reading in the stored form (letters, including the ü spelling, plus exactly one trailing tone
 * digit: "ni3", "hao3", "jyut6") to style. style uses cppp2_style_list numbering; a style the dialect does not
 * declare passes the reading through unchanged with CPPP2_OK. No v_to_u or neutral-5 rewriting here. NULL/empty
 * input, separators or any other shape returns CPPP2_ERR_INVALID_ARG; unusable handle NOT_READY. Answer in
 * *out_text, freed with cppp2_string_free. */
CPP_PINYIN2_EXPORT int32_t cppp2_tone_convert(const cppp2_engine *engine, const char *reading, int32_t style,
                                              char **out_text);

/* Writes 1 if the FIRST character of hanzi is marked as a possible phrase start by the dialect's lookup
 * gate (built-in phrase-map bits OR user phrase-key starts), else 0, to *out_is_polyphonic. This forwards
 * Engine::isPolyphonic: a permissive query-window gate, not an exact "opens a phrase" test and not a
 * reading count. The character is tested as given. Returns a status. */
CPP_PINYIN2_EXPORT int32_t cppp2_is_polyphonic(const cppp2_engine *engine, const char *hanzi,
                                               int32_t *out_is_polyphonic);

/* ----------------------------------------------------------------- dictionaries --- */

/* Loads a user dictionary or traditional-to-simplified table into an existing engine. clear_existing != 0
 * replaces the previous layer; 0 merges. MUTATES the handle: must not overlap a read on another thread. On
 * failure the previous layer is left intact. These two original entries return a status only; the _ex forms
 * below add the error channel. A refused table returns CPPP2_ERR_LOAD; an unusable handle NOT_READY. */
CPP_PINYIN2_EXPORT int32_t cppp2_load_user_dict(cppp2_engine *engine, const char *path, int32_t clear_existing);
CPP_PINYIN2_EXPORT int32_t cppp2_load_traditional_dict(cppp2_engine *engine, const char *path, int32_t clear_existing);

/* Same loads with err {code, detail}. detail is a fresh caller-owned string (free with cppp2_string_free), NULL
 * on success or when no detail exists. Both forms share the same decisions and codes, and a failure always
 * leaves the live tables unchanged. The two tables do NOT share one content policy:
 *   - user table: I/O failure is CPPP2_ERR_LOAD; content is deliberately lenient. A zero-byte file, malformed
 *     rows and rows with an empty reading are accepted/skipped, an empty file replaces the user layer with an
 *     empty one when clear_existing != 0. Keys longer than four UTF-16 code units cannot be indexed and are
 *     skipped rather than truncated.
 *   - traditional table: an unreadable path, an empty table, a malformed non-blank row or an empty value is
 *     CPPP2_ERR_LOAD. It indexes by the FIRST UTF-16 code unit of each side only; extra units in a multi-unit
 *     key/value are ignored, not rejected (the generated table format is one code unit -> one code unit). */
CPP_PINYIN2_EXPORT int32_t cppp2_load_user_dict_ex(cppp2_engine *engine, const char *path, int32_t clear_existing,
                                                   cppp2_error *err);
CPP_PINYIN2_EXPORT int32_t cppp2_load_traditional_dict_ex(cppp2_engine *engine, const char *path,
                                                          int32_t clear_existing, cppp2_error *err);

/* -------------------------------------------------------------------- plugins --- */

/* No C dialect registration: a Dialect is defined by C++ ToneConverter callbacks and postProcess, which C cannot
 * construct. A C++ host can pass its own Registry* to cppp2_open / cppp2_dialect_ids; a C-only caller passes
 * NULL and reaches the two built-ins. A new dialect uses the C++ plugin path in docs/Custom Chinese Dialect.md. */

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CPP_PINYIN2_C_API_H */
