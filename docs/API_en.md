# cpp-pinyin2 API Reference (English)

> Version: the single source is `project(... VERSION)` in the root `CMakeLists.txt`; this document repeats no number. C++17, zero external dependencies.

Companion documents: [CONTRACT.md](CONTRACT.md) (normative contract), [STABILITY.md](STABILITY.md) (compatibility gates and generation policy), [Custom Chinese Dialect](Custom%20Chinese%20Dialect.md) (plugin guide). Public C++ declarations live under `include/cpp-pinyin2/`; the header is always the authority for an exact signature, default value or per-entry detail.

## Public surface index (automatic check)

`tools/check_public_surface.py` requires every type declared in a public header to have one row here, and every name here to exist in a public header. **Audience**: `consumer` = a third party can use it directly; `plugin` = a dialect author needs it; `internal` = exported scaffolding callers should not build on.

| Type | Audience | Declared in | Purpose |
|---|---|---|---|
| `Engine` | `consumer` | `core/Engine.h` | the query facade: open by registry id or by description |
| `Registry` | `consumer` | `ext/Registry.h` | read-only id -> creator table, held by the caller |
| `Dialect` | `plugin` | `ext/Dialect.h` | a complete description of one dialect |
| `StyleDecl` | `plugin` | `core/Types.h` | one supported style: canonical name + numeric alias + default flag |
| `DisambiguationCallback` | `consumer` | `core/Types.h` | the polyphone callback: asks the caller which reading to use, empty string means "no opinion"; default-constructed means "none installed" |
| `ToneConverter` | `plugin` | `core/ToneConverter.h` | the base class a custom dialect derives from |
| `Syllable` | `consumer` | `core/Syllable.h` | one structured reading: spelling is the identity, tone is dialect-internal |
| `ToneKind` | `consumer` | `core/Syllable.h` | where the reading came from / whether a rule rewrote it |
| `ReadingSource` | `consumer` | `core/Syllable.h` | which table layer the reading was read from |
| `Segment` | `consumer` | `core/Types.h` | one rendered position: text + selected reading + candidates |
| `Result` | `consumer` | `core/Types.h` | a whole query: the segments plus the joined rendering |
| `Outcome` | `consumer` | `core/Types.h` | a value OR an error, never both; the single error channel |
| `Error` | `consumer` | `core/Types.h` | code + detail |
| `ErrorException` | `consumer` | `core/Types.h` | what value_or_throw() throws; what() is the detail |
| `Code` | `consumer` | `core/Types.h` | the error-code enumeration |
| `ErrorHandling` | `consumer` | `core/Types.h` | keep or drop characters that fail to convert |
| `EngineConfig` | `consumer` | `core/Types.h` | per-call options (style / reading / shaping) |
| `ToneSandhiOptions` | `consumer` | `core/ToneSandhi.h` | options for the Mandarin tone-sandhi pass |
| `ToneSandhiPass` | `consumer` | `core/ToneSandhi.h` | which tone-sandhi pass a dialect declares (`None`/`Mandarin`); `cppp2_apply_tone_sandhi` asks it before doing anything |
| `ManTone` | `internal` | `dialects/ManTone.h` | the built-in Mandarin converter (9 styles). Installed and part of the frozen public name surface; its audience is `internal`: exported for compatibility, not recommended for direct use |
| `CanTone` | `internal` | `dialects/CanTone.h` | the built-in Cantonese converter (3 styles). Installed and part of the frozen public name surface, with the same `internal` standing as `ManTone` |
| `MandarinStyle` | `internal` | `core/Types.h` | the nine Mandarin style ids (table in §3) |
| `CantoneseStyle` | `internal` | `core/Types.h` | the three Cantonese style ids (table in §3) |
| `Style` | `internal` | `core/Types.h` | the numeric style id both per-dialect enums alias |

## 1. Quick start

```cpp
#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>
#include <iostream>

cpp_pinyin::v2::Registry registry;
auto engine = cpp_pinyin::v2::Engine::open(registry, "path/to/dict", "mandarin").value();
cpp_pinyin::v2::EngineConfig cfg;
cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;
auto result = engine.query("你好世界", cfg);
std::cout << result.value().join() << '\n'; // ni3 hao3 shi4 jie4
```

The sample uses `.value()` for brevity; real code should inspect the `Outcome` first (§3). To use Cantonese, open with `"cantonese"` and select a declared style such as `CantoneseStyle::TONE3`.

## 2. Namespace and compatibility

Public C++ interfaces live in `namespace cpp_pinyin::v2` (inside `cpp_pinyin`); headers are included as `<cpp-pinyin2/...>` and each is self-contained.

- The built-in dialects are descriptions assembled through `Registry`, not separate public classes. A custom dialect is a `Dialect` with a `ToneConverter` (§5, §6).
- C ABI: a released contract frozen inside 2.x (append-only symbols and the `struct_size` rules are summarized in §10). C++: source compatibility is promised; binary compatibility is not.
- The normative contract is [CONTRACT.md](CONTRACT.md) §1; cross-generation policy (v2 / v3 / v4...) is owned by [STABILITY.md](STABILITY.md) §4.5.

## 3. Core types

### Segment and Result

- `Segment` (`core/Types.h`): one rendered input span with fields `text` (UTF-8 input span), `reading` (selected structured `Syllable`), `candidates` (every reading of this span in dictionary order, de-duplicated on the converted string keeping the first), `failure_kind` (`Code`; `Ok` means a reading was produced) and `rendered` (the row's one rendered string; equals `text` when the span failed).
- **Opt-in reading.** `Segment::reading` is filled only when `EngineConfig::includeReading` is `true` (default `false`); it describes the reading selected in context, not the rendering. A failed row or a callback-supplied row can stay default-constructed; the Mandarin sandhi pass may still write `reading.tone`.
- **Candidates.** `includeCandidates=false` yields an empty list for Han rows, but failed rows always carry `{text}`. A phrase or user-dictionary hit may select a reading different from `candidates[0]` (for example `银行` reads `hang2` while the first candidate is `xing2`), or a reading absent from `candidates`.
- `Result` (`core/Types.h`): an already-converted query result, a sequence of `Segment` rows (`value_type = Segment`, not `Syllable`). Read it with `empty()`, `size()`, `begin()`/`end()` (also `cbegin()`/`cend()`), `at()` (throws `std::out_of_range`) or unchecked `operator[]`; mutable overloads exist for post-passes that rewrite `rendered`.
- `Result::join(delimiter = " ")` joins each row's `rendered` with the delimiter; `toVector()` copies each `rendered` into a `std::string`. `Result` has no `readings()`; that member belongs to `Engine`.

### Syllable, ToneKind and ReadingSource

- `Syllable` (`core/Syllable.h`): a structured reading with `initial`, `fin`, `spelling`, `tone` (default `0`), `tone_kind` and `source`. `spelling` is the identity: the table's original spelling verbatim (tone marks and trailing digits included).
- **Projection and tone.** `initial`/`fin` are a lossy, non-invertible projection (Mandarin `hm`, `ǹ`, `ḿ`, `yo` and similar cases cannot be reconstructed), so render from `spelling`. `tone` is a dialect-internal category (Mandarin 0..5, Cantonese 1..6), never comparable, ordered or averaged across dialects; it comes from the dictionary's original notation, never from a rendered string, and must be filled even in `NORMAL` style.
- **Normative wording.** The four-clause contract is stated in the comment on `Syllable` in `core/Syllable.h` and indexed by [CONTRACT.md](CONTRACT.md) §3; it is not duplicated here.
- `ToneKind` (`core/Syllable.h`): `unspecified = 0`, `base = 1`, `sandhi = 2` (reserved; nothing in this repository produces it). It annotates the table entry that was read, not the rendering; when a reading cannot be annotated all values may be `unspecified`, and the API must not change any output byte because of `tone_kind`.
- `ReadingSource` (`core/Syllable.h`): the four sources the engine consults in priority order: `dictionary = 0`, `phrase = 1`, `user_dict = 2`, `plugin = 3`. Only `dictionary` and `phrase` have producers today: the phrase and user-dictionary layers are merged in `src/dict/PhraseLayers.cpp`, so a user-dictionary reading is reported as `phrase`, while `user_dict` and `plugin` are not implemented.

### Error model: Outcome, Error, ErrorException, Code, ErrorHandling

- `Outcome<T>` (`core/Types.h`) carries a value OR an `Error`, never both. Test `has_value()` (or `operator bool`) before reading the value or error. On failure `value()` and `value_or_throw()` throw `ErrorException`; asking `error()` on a successful `Outcome<T>` is a programming error and throws `std::bad_variant_access`.
- `Outcome<void>` (`core/Types.h`) is the success-or-error form with no `value()`. Its `error()` on success returns a default `Error` (`Code::Ok`), and its `value_or_throw()` is a no-op on success and throws `ErrorException` on failure.
- `Error` (`core/Types.h`) is `{Code code = Code::Ok; std::string detail;}`: branch on `code`; `detail` is human-readable context and may be empty. `ErrorException` derives from `std::runtime_error`; `error()` returns the `Error` and `what()` is its `detail`.
- `Code` (`core/Types.h`) is append-only and never renumbered; `codeText(code)` (`core/Types.h`) is the single authority for the wording. The C face mirrors `Code` as `CPPP2_*` and `cppp2_code_text`.

| Value | `Code` | Meaning |
|---|---|---|
| 0 | `Ok` | no failure; a converted `Segment` |
| 1 | `InvalidArgument` | unusable argument or malformed syllable; currently also a span the library cannot read |
| 2 | `NotReady` | the engine or handle is not usable (moved-from, unresolved description or not-ready engine) |
| 3 | `Load` | dictionary files failed to load |
| 4 | `Internal` | unexpected failure, including an exception caught at the boundary |
| 5 | `DictIncompatible` | the dictionary's `min_library` requires a newer library |

- `Segment::failure_kind` uses the same `Code` domain: `Ok` for a converted span, a failure code otherwise (`InvalidArgument` for a span the library cannot read today).
- `ErrorHandling` (`core/Types.h`): `Default = 0` keeps the original characters when conversion fails; `Drop = 1` drops failed entries (`cppp2_query_opts::on_error`: 0 = Default, 1 = Drop).

### Styles and configuration: Style, StyleDecl, MandarinStyle, CantoneseStyle, EngineConfig

- `Style` (`core/Types.h`) is the style value carried by `EngineConfig::style`: `int alias = -1`, implicitly constructible from `int`, `MandarinStyle` and `CantoneseStyle`. `Style{}` (`-1`) is the sentinel "the dialect's own default"; an explicit value, including `0` (`NORMAL`), always wins.
- `resolveStyle` (`core/Types.h`) turns the sentinel into the dialect's declared default (Mandarin `TONE`, Cantonese `TONE3`), or `0` when a dialect declares no styles.
- `StyleDecl` (`core/Types.h`) declares one style: canonical lower-case hyphenated `name` (for example `tone2`, `first-letter`), integer `alias` in `[0, ToneConverter::MAX_STYLE)` and `isDefault`. `findStyle(styles, name)` looks up by name and returns `nullptr` when absent; `defaultStyleOf(styles)` returns the first entry marked default, or `-1` when none is marked.
- A dialect's `Dialect::styles` table is the single authority for its supported styles; `cppp2_style_list` publishes the same `name` / `alias` / `is_default` data, and renaming a field is a public-contract change.

`MandarinStyle` (`core/Types.h`) — the numbering is this library's own, not pypinyin's `Style` numbering:

| Value | Name | Example |
|---|---|---|
| 0 | `NORMAL` | `zhong guo` (no tone) |
| 1 | `TONE` (default) | `zhōng guó` (Unicode diacritics) |
| 2 | `TONE2` | `zho1ng guo2` (digit after vowel) |
| 3 | `FIRST_LETTER` | `z g` (first letter only) |
| 4 | `BOPOMOFO` | `ㄓㄨㄥ ㄍㄨㄛˊ` (Zhuyin) |
| 5 | `INITIALS` | `zh g` (empty for zero-initial syllables) |
| 6 | `FINALS` | `ong uo` (`gui`→`uei`, `yu`→`v`) |
| 7 | `FINALS_TONE3` | `ong1 uo2` (final + trailing tone digit) |
| 8 | `TONE3` | `zhong1 guo2` (digit after syllable) |

`CantoneseStyle` (`core/Types.h`):

| Value | Name | Example |
|---|---|---|
| 0 | `NORMAL` | `zung gwok` (no tone) |
| 3 | `FIRST_LETTER` | `z g` |
| 8 | `TONE3` (default) | `zung1 gwok3` |

- `EngineConfig` (`core/Types.h`) fields and defaults: `Style style` (sentinel `-1`), `ErrorHandling onError = ErrorHandling::Default`, `bool includeCandidates = true`, `bool includeReading = false`, `bool vToU = false`, `bool markNeutralAs5 = false`.
- `vToU` and `markNeutralAs5` are masked by `Dialect::supportsVToU` / `Dialect::supportsNeutralTone5`: an unsupported switch is ignored, never reinterpreted.

### DisambiguationCallback

- `DisambiguationCallback` (`core/Types.h`) is the polyphone callback type, a class defined inside the version namespace (not a `std::function` alias, so a callback from another generation is a distinct type). Its callable shape is `std::string(std::string_view text, std::size_t position, std::string_view hanzi, const std::vector<std::string> &candidates)`: return the reading to use, or `""` to keep the engine's own choice.
- `position` is the character's UTF-8 byte offset in `text`; `candidates` are in the dialect's order and all views live only for the call. A default-constructed callback means "not installed" and is false in a boolean test; a lambda, function pointer or `std::function` constructs one.
- Install or remove it with `Engine::setDisambiguationCallback` (passing `{}` removes it). The callback runs on the calling thread and is not serialised (§11).

## 4. Engine API: obtaining a dialect and querying

`cpp_pinyin::v2::Engine` (`core/Engine.h`) is the only public query facade; exact declarations and per-entry comments in the header are authoritative.

- **Open by id.** `static Outcome<Engine> open(const Registry &registry, const std::filesystem::path &dictRoot, std::string_view dialectId)` returns `Outcome<Engine>`. Unknown id → `Code::NotReady`; dictionary load failure → `Code::Load`; a dictionary whose `dialect.json` requires a newer `min_library` → `Code::DictIncompatible` (upgrade the library, not the data); `error().detail` names the directory and files.
- **Open from a description.** `Engine(const Dialect &dialect, const std::filesystem::path &dictDir)` and `Engine(const Dialect &dialect, const std::filesystem::path &dictDir, std::filesystem::path subdir)` bypass the registry. They cannot return an `Outcome`, so an unusable engine answers `Code::NotReady` on the fallible query/readings/toSimplified/load calls with the reason in `detail`. `Engine` is move-only; a moved-from engine is not ready.
- **Query text.** `Outcome<Result> query(std::string_view text, const EngineConfig &cfg = {}) const` segments and converts text. A not-ready or moved-from engine answers `Code::NotReady`, never an empty result; per-span conversion failures stay in `Segment::failure_kind`.
- **Query characters.** `Outcome<Result> query(const std::vector<std::string> &chars, const EngineConfig &cfg = {}) const` treats every element as an already-split single character. Because the two overloads use different input units, `query({"x"})` is deliberately ambiguous at compile time; write `query("x")` or `query(std::vector<std::string>{"x"})`.
- **Readings.** `Outcome<std::vector<std::string>> readings(std::string_view hanzi, const EngineConfig &cfg = {}) const` returns every reading of the character in the requested style/options. Empty input or invalid UTF-8 returns a **successful empty vector**; a valid U+FFFD is echoed as-is; a not-ready or moved-from engine answers `Code::NotReady`.
- **Traditional conversion.** `Outcome<std::string> toSimplified(std::string_view hanzi) const` converts only the first character (empty input is a legal empty string; not ready → `Code::NotReady`).
- **Polyphony predicate.** `bool isPolyphonic(std::string_view hanzi) const` answers whether the first character is marked as a possible phrase start by the permissive lookup gate (`builtinStart || userStart`; only the first character, tested as given without simplification, is examined). It is not an exact "opens a phrase" test and not a reading count: a mark can be true for a single-reading character or without a real phrase. A moved-from engine answers `false`.
- **Loading.** `Outcome<void> loadUserDict(const std::filesystem::path &path, bool clear = true)` and `loadTraditionalDict(const std::filesystem::path &path, bool clear = true)` load over the built-in tables; `clear=true` replaces the previously loaded layer, `clear=false` merges it. Failures carry `Code::NotReady` or `Code::Load` with the library's `detail`.
- **Description and callback.** `dialect()` returns the description used; `setDisambiguationCallback` installs a callback (§3). Both are described above with their threading rules (§11).
- **Dictionary candidate.** The free function `std::string dictDirCandidate()` (`core/Engine.h`) returns a copy of the dictionary root this build installed to, derived from the library's module location. It is empty when there is no usable anchor (for example a static build), and it is only a candidate: `open` still requires a dictionary root, and no environment variable is read by the library.

## 5. Dialect descriptions and registry (`Dialect` / `Registry`)

- `Dialect` (`ext/Dialect.h`) is an inert complete description of one dialect: `id`, `dictSubDir` (empty means use `id`), `tone` (a `ToneConverter` held by value; a default-constructed converter is legal and passes every reading through), `supportsVToU`, `supportsNeutralTone5`, `styles` (`std::vector<StyleDecl>`), `toneSandhi` (`ToneSandhiPass`, default `None`) and optional `postProcess` (`std::function<void(Result &)>`).
- A `Dialect` carries no dictionary path and no loaded state; the dictionary root is an `Engine` constructor argument. Its default style is the `styles` entry with `isDefault`; a description that declares no styles resolves to `0`.
- `Dialect::postProcess` runs only for the result-returning `Engine::query`, on the calling thread and without serialisation.
- `Registry` (`ext/Registry.h`) is a caller-owned read-only id → creator table (`DialectCreator = std::function<std::shared_ptr<const Dialect>()>`). Its constructor registers the built-ins `mandarin` and `cantonese`; there is no process-global registry.
- `bool add(std::string id, DialectCreator creator, bool replace = false)` returns `false` when the id is taken and `replace` is false, or when `id` / `creator` is empty.
- `resolve(id)` returns `nullptr` for an unknown id; `ids()` returns registered ids in ascending byte order.
- A creator is called on each resolution and returns a fresh immutable description; `Engine::open` uses the caller's registry. See [Custom Chinese Dialect](Custom%20Chinese%20Dialect.md) for writing and registering a dialect; `ToneConverter` and the built-in converters are in §6.

## 6. Tone Converters (`ToneConverter` / `ManTone` / `CanTone`)

- `ToneConverter` (`core/ToneConverter.h`) is the exported base class a custom dialect derives from, and `Dialect::tone` stores it by value. Its public surface includes `using ConvertFunc = std::u16string(const std::u16string &pinyin, bool v_to_u, bool neutral_tone_with_five);`, `using NormalizeFunc = std::u16string(const std::u16string &pinyin);`, `static constexpr int MAX_STYLE = 9`, `std::u16string convert(std::u16string str, int style, bool v_to_u = false, bool neutral_tone_with_five = false) const`, and `std::u16string normalizeReading(const std::u16string &pinyin) const`.
- A subclass fills the protected `m_converts` / `m_normalize` slots. An unset style slot or a style outside `[0, MAX_STYLE)` returns the input unchanged; the base `normalizeReading` is the identity map. `MAX_STYLE = 9` means a dialect may declare at most nine style slots.
- `NormalizeFunc` is deliberately a function pointer rather than a virtual: the engine keeps an object copy of the converter, and a value copy slices to the base subobject, so a virtual would silently fall back to the base implementation.
- `ManTone` (`dialects/ManTone.h`) is the built-in Mandarin converter with 9 styles and `using Style = MandarinStyle`.
- `CanTone` (`dialects/CanTone.h`) is the built-in Cantonese converter with 3 styles and `using Style = CantoneseStyle`.
- Both built-ins are installed and part of the frozen public name surface, but their audience is `internal`: use `Engine` or `Dialect` rather than constructing them directly in new code.

## 7. UTF Utilities (`U16Str.h`)

`core/U16Str.h` declares three exported conversion functions:

```cpp
std::string u16strToUtf8str(const char16_t &ch16);
std::string u16strToUtf8str(const std::u16string &u16);
std::u16string utf8strToU16str(const std::string &utf8);
```

`utf8strToU16str` accepts 1-to-4-byte UTF-8 and emits UTF-16 surrogate pairs for U+10000 and above. Malformed UTF-8 becomes U+FFFD, one replacement per malformed code point, and never throws. The conversion is total by design: callers that checked for an exception as input validation must check for U+FFFD instead.

## 8. Dictionary File Format

Each language directory (`mandarin/`, `cantonese/`) contains the following tables. `dialect.json` may declare `min_library`; a missing `min_library` means no requirement, and a requirement newer than the library makes `open` fail with `Code::DictIncompatible` (see `src/dict/DictManifest.cpp`).

| File | Format | Purpose |
|---|---|---|
| `word.txt` | `char:reading1,reading2,...` | Single-character reading mapping |
| `phrases_map.txt` | `char:` | Polyphonic character marker |
| `phrases_dict.txt` | `phrase:rd1 rd2 rd3 rd4` | Multi-character disambiguation |
| `user_dict.txt` | Same as `phrases_dict.txt` | Custom user entries |
| `trans_word.txt` | `trad:sim` | Traditional-to-Simplified map |

## 9. Mandarin Tone Sandhi (`ToneSandhi.h`)

`core/ToneSandhi.h` declares `ToneSandhiPass` (`None`, `Mandarin`), `ToneSandhiOptions`, and `std::size_t applyMandarinToneSandhi(Result &result, const ToneSandhiOptions &options = {})`, which returns the number of rows rewritten.

- Tone sandhi is an optional caller-side post-pass, never run inside `query()`. It rewrites `rendered` and, on the C++ face, writes the new tone into `Segment::reading.tone` (even when structured readings were not requested). It does not change `text`, `candidates`, `failure_kind` or the row count.
- `ToneSandhiOptions` (`core/ToneSandhi.h`) has three default-on switches: `thirdTone = true` (a run of third tones: all but the last become second tone), `bu = true` (不 + fourth tone → second tone), `yi = true` (一 + fourth tone → second tone; at the end, before a numeral, or followed by 一 → first tone; otherwise → fourth tone).
- Only readings shaped like `TONE3` / `FINALS_TONE3` (ending in a tone digit) are rewritten; other styles are returned unchanged. Runs are consecutive rows with `failure_kind == Ok`; failed rows (punctuation, ASCII) are boundaries.
- `ToneSandhiPass` (`core/ToneSandhi.h`) is declared by `Dialect::toneSandhi`, which defaults to `None`; only Mandarin declares `Mandarin`, and Cantonese stays `None`. `cppp2_apply_tone_sandhi(engine, result, opts, &changed)` therefore requires the engine: a dialect with no pass returns `CPPP2_ERR_INVALID_ARG`, leaves every row untouched and sets `out_changed` (when provided) to `0`. A future dialect pass arrives as a new symbol `cppp2_apply_<dialect>_sandhi`, never as a changed signature.
- `applyMandarinToneSandhi` is Mandarin-only: it takes a `Result` (which carries no dialect) and applies the Mandarin rules, so callers must not pass a Cantonese or other dialect result.
- The C++ free function is single-pass: it mutates `rendered` in place and has no private lexical baseline, so calling it twice reprocesses already changed tones. The C entry differs because its result owner keeps the original query rows: repeating a fixed option set is idempotent, `out_changed` counts only newly published rewrites, and disabling or shrinking rules never restores earlier output.
- On the C face the entry refreshes `rendered` only; `cppp2_syllable::tone` stays the table value, so C callers read the new tone from `rendered`. `rendered` is library-owned: read it, do not edit or replace it yourself.
- Compared with pypinyin's `tone_sandhi`, this library implements the rules as stated: pypinyin's third-tone pass leaves `老鼠` alone, and pypinyin lacks the "一 + numeral/一 → first tone" exception.

## 10. C ABI

`include/cpp-pinyin2/ext/c_api.h` is the single entry point for C and other non-C++ hosts (including the Python and C# bindings): `extern "C"` symbols, the opaque `cppp2_engine` handle, UTF-8 in and out, and library-allocated strings freed by the matching `cppp2_*_free` function. The authoritative symbol list is `tests/abi/expected_c_api_symbols.txt`; the header is the authority for every signature and for which options each entry honours.

```c
#include <cpp-pinyin2/ext/c_api.h>
#include <stdio.h>

cppp2_error err;
cppp2_engine *h = cppp2_open(NULL, "mandarin", "/path/to/dict", &err);
if (h == NULL) {
    fprintf(stderr, "%s\n", err.detail ? err.detail : cppp2_code_text(err.code));
    cppp2_string_free(err.detail);
    return 1;
}
cppp2_query_opts opts;
cppp2_query_opts_init(&opts);
opts.style = 1;
cppp2_result *res = NULL;
if (cppp2_query(h, "中国银行", &opts, &res) == CPPP2_OK) {
    for (size_t i = 0; i < res->count; ++i)
        printf("%s %s\n", res->segments[i].text, res->segments[i].rendered);
    cppp2_result_free(res);
}
cppp2_destroy(h);
```

- **Statuses.** `int32_t`-returning entries use `CPPP2_OK = 0` and `CPPP2_ERR_INVALID_ARG = 1`, `CPPP2_ERR_NOT_READY = 2`, `CPPP2_ERR_LOAD = 3`, `CPPP2_ERR_INTERNAL = 4`, `CPPP2_ERR_DICT_INCOMPATIBLE = 5`; this is numerically the same domain as `Code`. `cppp2_code_text(code)` returns a static string that is never freed.
- **Return shapes.** Not every entry returns a status: `cppp2_open` returns a handle, data accessors return pointers, and frees/lifecycle entries return `void`.
- **Error channel and ownership.** `cppp2_open` reports failure through the optional `cppp2_error *err` with fields `code`, `reserved_0` and `detail`; `err` may be NULL when only the status matters. `detail` is a fresh allocation owned by the caller, freed with `cppp2_string_free`, and is NULL on success or when only a code is available. `cppp2_load_user_dict` and `cppp2_load_traditional_dict` are the legacy status-only entries; `cppp2_load_user_dict_ex` and `cppp2_load_traditional_dict_ex` also fill `cppp2_error`. No exception crosses the boundary.
- **Discovery and conversion entries.** `cppp2_dialect_ids` and `cppp2_style_list` expose registered dialects and the engine's own style table. `cppp2_query`, `cppp2_readings` and `cppp2_render_syllable` take `const cppp2_query_opts *`, where NULL means defaults and `cppp2_query_opts_init` initializes a caller-owned struct. `cppp2_tone_convert` takes an explicit `int32_t style` and one stored reading, not an options struct. `cppp2_to_simplified` and `cppp2_is_polyphonic` examine only the first character.
- **Result model.** `cppp2_result` is a snapshot that stays valid after `cppp2_destroy(h)` and is released with `cppp2_result_free`. `cppp2_syllable` is a structured reading (`initial`, `fin`, `spelling`, `tone`, `tone_kind`, `source`, `reserved_0`); `cppp2_segment` exposes `text`, `rendered`, `failure_kind`, optional `syllables` and `candidates`, and `reserved_0`. Dictionary loads mutate the handle and must not overlap reads (§11); `cppp2_apply_tone_sandhi` requires the engine and is described in §9.
- **Version.** `cppp2_version()` returns the package version (the root `CMakeLists.txt`'s `project(... VERSION)`); it is not an ABI version, and the C++ face has no version accessor on purpose.
- **Dictionary location.** `cppp2_dict_dir_candidate()` returns a static string derived from the library's own module directory (`<module dir>/../<datadir>/cpp-pinyin2/dict`), or NULL when this build has no anchor (for example a static build). It is not a default (`cppp2_open` still requires `dict_dir`), not an environment override and not a correctness check. The C++ counterpart is `cpp_pinyin::v2::dictDirCandidate()`, which returns a copy and is empty without an anchor.
- **Option structs.** `cppp2_query_opts` and `cppp2_tone_sandhi_opts` are caller-owned option structs that begin with `struct_size`; only fields covered by that size are read or written, `0` means "this header's struct", and NULL means defaults. New options are appended only after the whole previous `sizeof`, never into an older declaration's trailing padding; `reserved_*` fields claim padding first and are not options.
- **Output structs.** `cppp2_result`, `cppp2_segment`, `cppp2_syllable`, `cppp2_style` and `cppp2_error` carry no `struct_size` and never gain, remove, reorder or resize members in 2.x; their `reserved_*` fields are never options and are never reused.
- **Frozen symbols and semantics.** The C ABI has been a released contract since the first 2.0 release (`v2.0.0` tag; see `tests/abi/compat/v2_0_0/`). Inside 2.x, existing symbol names, signatures and semantics are frozen; new symbols may only be appended. C++ promises source compatibility, not binary compatibility: rebuild C++ consumers against the new headers when upgrading. The normative contract is [CONTRACT.md](CONTRACT.md) §1 and cross-generation policy is [STABILITY.md](STABILITY.md) §4.5. <!-- doc-claims: historical -->

## 11. Threading, callbacks, and bindings

- After construction, concurrent read-only calls on one shared `Engine` (`query`, `readings`, `toSimplified`, `isPolyphonic`) are safe.
- The mutating calls `loadUserDict` / `loadTraditionalDict` (and their C, Python and C# counterparts) and `setDisambiguationCallback` touch state readers use and **must not overlap a read on another thread**; loading during construction is the recommended shape.
- Callbacks (`DisambiguationCallback` and `Dialect::postProcess`) run in place on the **calling thread** and are **never serialised**: two concurrent queries on one shared engine may be inside a callback at the same time.
- A callback shared across threads must therefore be thread-safe itself and must not capture mutable state that the concurrent queries touch.
- **Python binding.** The Python package is a ctypes binding over the C ABI, not a second implementation; each `Engine` owns one native handle with a per-engine lease counting in-flight native calls.
- `close()` waits for those calls to finish before destroying the handle (and is idempotent); after close, query/load calls raise `ValueError` with "closed" in the message, and calling `close()` again is a no-op. Read methods may run concurrently on one engine; loads must not overlap reads.
