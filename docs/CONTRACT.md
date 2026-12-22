# The contract (2.x)

This file is the in-repo home of the rules the public headers cite. Decision rulings are registered in `docs/DECISIONS.md`; the cross-generation policy is `docs/STABILITY.md` §4.5. **Status markers:** `STATUS: live` means the rule was checked against this tree; `STATUS: planned` means it is a scheduled target and not a promise about the code you are reading.

## 1. Stability policy

- **The C ABI has been a released contract since v2.0.0 (`v2.0.0` tag) and only grows inside 2.x.** Existing symbols keep their names, parameter types, return types and meaning; new symbols may be appended. `cppp2_query_opts` and `cppp2_tone_sandhi_opts` are the only structs that may grow, and only through the documented `struct_size` rule: new fields append after the whole old `sizeof`, with `reserved_*` claiming trailing padding first (S9c). Only fields covered by the caller's declared size are read or written; `struct_size == 0` means this header's `sizeof`, and a NULL opts pointer selects defaults.
- **Output structs never change inside 2.x.** `cppp2_result`, `cppp2_segment`, `cppp2_syllable`, `cppp2_style` and `cppp2_error` carry no `struct_size`; they never gain, remove, reorder or resize a member, and field order, types, offsets, sizes, alignment and enum values are frozen for 2.x. Their `reserved_*` fields are not options and are never reused as fields inside 2.x. A new output field waits for 3.0 or arrives through a new function.
- **Source compatibility for C++ is the goal; binary compatibility for C++ is not promised.** API compatibility only: rebuild against the new headers.
- **Breaking changes happen only in a major version**, enforced by `write_basic_package_version_file(... COMPATIBILITY SameMajorVersion)` in the install section of root `CMakeLists.txt`: a 2.x install refuses `find_package(cpp-pinyin2 1.x)` instead of silently configuring and then failing to compile. One behaviour, one place that decides it.
- **The public surface is six frozen lists, and they are the only authority:** `tests/abi/expected_public_headers.txt`, `tests/abi/expected_c_api_symbols.txt`, `tests/abi/expected_plugin_surface.txt`, `tests/abi/expected_public_names.v2.txt` (C++ names of this generation), `tests/abi/expected_public_members.txt` (frozen member declarations, read by `tools/check_public_surface.py`) and `tests/abi/expected_c_api_signatures.v2.txt` (C ABI signature baseline, regenerated with `python tools/check_bindings.py --emit-signatures` in the same commit as any `c_api.h` declaration change). `docs/REQUIREMENTS.md` §5.3 row ① carries the human-readable count, machine-checked against those files. A change to any list is made in the same commit as the change it describes; there is no "list follows later".
- **Names containing `detail`, `impl` or `internal` are never part of the surface**, whichever header they live in.
- **Escape hatch:** pin a commit or a tag — what is supported for a consumer who cannot follow the 2.x line.

- **Naming:** declarations live in namespace `cpp_pinyin::v2` (`cpp_pinyin::v2::Engine` is the daily entry type; root `cpp_pinyin` carries no declarations). Public headers are included as `<cpp-pinyin2/...>` and each is self-contained; export macros use `CPP_PINYIN2_*`, C symbols use `cppp2_*`.

*STATUS: live.* The released v2.0.0 header and manifests are frozen under `tests/abi/compat/v2_0_0/`; `AbiV2Compat` compares compiled layout, symbols and signatures, and `AbiV2Consumer` compiles and runs a v2.0.0-header consumer against the current shared library. The package compatibility level is exercised by the install gate `tests/install/check_install_consumer.cmake`, which configures a 1.x probe and requires it to be refused. The six lists sit at the paths above.

## 2. Error model

- Every fallible operation returns `Outcome<T>` (`include/cpp-pinyin2/core/Types.h`). There is exactly one error channel and no layer writes its own reason prose: `codeText()` is the single source of message text, mirrored by `cppp2_code_text` on the C face. `Outcome<void>` is the spelling for "succeeded, nothing to return" (no `value()`; `value_or_throw()` is the consumer).
- `Error` carries `{code, detail}`: `code` is the machine-readable classification, `detail` human context (may be empty). `Code` is one frozen domain `0..5` — `Ok`, `InvalidArgument`, `NotReady`, `Load`, `Internal`, `DictIncompatible` — append only, never renumber. It is the single failure value domain: `Outcome::error().code` and `Segment::failure_kind` share it (S7). The 1.x `Unsupported` value is deliberately gone (no producer, no consumer); a binding that still names it maps it to `Internal`, not to a code this library returns.
- The five fallible `Engine` members — `query` (both overloads), `readings`, `toSimplified`, `loadUserDict`, `loadTraditionalDict` — all return `Outcome` and carry a `Code`. Two spellings are not `Outcome` **on purpose**: `isPolyphonic` is a predicate (its only unusable state is a moved-from/not-ready engine, which `dialect().id.empty()` answers — the same test the C ABI applies), and `dialect()` is a reference accessor that cannot fail.
- **Exceptions.** A fallible call that fails throws nothing by itself — the failure is the returned `Outcome`. Asking for the wrong side is a caller bug, not a library outcome: `value()` or `value_or_throw()` on a failure throws `ErrorException` carrying the `Error`, and `error()` on a success throws `std::bad_variant_access`, as `std::variant`. `Outcome<void>` has no alternative to get wrong, so its `error()` returns a default `Error` (`Code::Ok`) on success instead of throwing. There is deliberately no `Code` for "wrong question".
- **Empty input and encoding.** Empty input is a legal empty result, not an error. A moved-from/unusable engine answers `Code::NotReady` on fallible calls; an unknown dialect id is `Code::NotReady` on `Engine::open`; a refused dictionary is `Code::Load` (or `Code::DictIncompatible` when `min_library` asks for a newer library), and a failed load leaves the previous layer intact. The C face documents the same statuses in `include/cpp-pinyin2/ext/c_api.h`. Decoding is total: malformed UTF-8 becomes exactly one U+FFFD per malformed code point and never throws; one input code point yields one result entry (a literal U+FFFD is an ordinary input code point). `readings` on empty input or malformed UTF-8 returns success with an empty vector — C face `CPPP2_OK` with `*out_readings == NULL` and `*out_count == 0`; only an unusable/moved-from engine is `Code::NotReady`.

*STATUS: live.*

## 3. Structured readings (the `Syllable` rules)

**The four rules are stated once, in `include/cpp-pinyin2/core/Syllable.h`** (the block introducing the structure), and `tests/cpp/test_syllable_contract.cpp` pins that wording. The header is normative; this list is an index, not a second copy:

1. `tone` comes from the word list's original annotation, never parsed out of a rendered string.
2. `tone_kind` describes the table entry and changes no output byte.
3. The two neutral-tone encodings are the same thing at this layer.
4. Dialect numbers are used as the data gives them (no private 7/8/9 renumbering).

`spelling` is the word list's original spelling, filled whenever readings or candidates were asked for. `candidates` stays a vector of strings, and its de-duplication key is fixed to the rendered string — changing that key would change `candidate_count` and the frozen summary.

*STATUS: live for rules 1–4 and for `spelling`; the wording of the four rules lives in the header block itself.*

## 4. Threading

- Concurrent reads (`query`, `readings`, `toSimplified`, `isPolyphonic`) on one constructed instance are safe — they take no lock, because nothing they read is mutated by them.
- Loading **is** a mutable entry point: `Engine::loadUserDict` / `loadTraditionalDict` / `setDisambiguationCallback` (and the C, Python and C# counterparts of the loaders) mutate tables readers touch. A load must not overlap a read on another thread — that overlap is a data race, observed to corrupt the heap. Loading at construction time stays the recommended shape; a failed load leaves the previous layer intact.
- **Callbacks run on the calling thread and are never serialised.** The disambiguation callback and `Dialect::postProcess` are invoked in place, so when an instance is shared across threads the callback must be thread-safe itself and must not capture mutable state. The normative wording lives with the declarations (`Engine::setDisambiguationCallback`, `Dialect::postProcess`); this bullet is a summary.
- **Python lease:** each Python engine counts in-flight native calls; `close()` waits for them to leave before `cppp2_destroy` and is idempotent. This governs handle lifetime only — it does not make a load/read overlap legal.

*STATUS: live for all four bullets.*

## 5. Style identity

- A style's **identity is its name, scoped by dialect**; the small integer is an **alias**, and the index of a style in a list is not a number at all (sparse aliases, such as Cantonese's 0/3/8, are therefore expressible). Name resolution happens once, at an entry point, never in the hot path: the C face accepts numbers only; the C++ facade accepts typed enumerations.
- The C face mirrors the style list as data (`cppp2_style_list` / `cppp2_style_list_free`) so a binding can present the same names without a private table. **`Dialect::styles` is the single authority, and it is per dialect** — there is no global alias table. Mandarin and Cantonese agree on 0/3/8 because each declares it; the dialect headers are aliases of that one authority, not second definitions. There is no normalization of style names anywhere (`tolower`/`toupper` have 0 hits under `src/` and `include/`). Normalizing a dialect's **external readings** is a different thing and does exist (`ToneConverter::normalizeReading`).
- **A default-constructed `ToneConverter` is legal**, and an empty style slot is a documented pass-through, not an inconsistency (`include/cpp-pinyin2/ext/Dialect.h`). A dialect that declares three styles and fills three slots is well formed even though the shared number domain is larger.

*STATUS: live.* Verified in tree: `cppp2_style_list` / `cppp2_style_list_free` exist, and the three frozen surfaces measure **15 公开头 + 23 C ABI + 18 插件面声明** (machine-checked every round by `tools/check_doc_claims.py`; human-readable registry `docs/REQUIREMENTS.md` §5.3 row ①; machine truth the three list files under `tests/abi/`: `expected_public_headers.txt`, `expected_c_api_symbols.txt`, `expected_plugin_surface.txt`). `StyleDecl` lives in `include/cpp-pinyin2/core/Types.h`.

## 6. The dialect contract

- A dialect is opened over a **dictionary directory**; `cppp2_open` takes that path and a dialect id, and nothing else.
- The tables are `word.txt`, `phrases_dict.txt`, `phrases_map.txt`, `trans_word.txt`, plus an optional `user_dict.txt`, alongside a `dialect.json` that declares the dialect.
- Row syntax is `key:value`, with `:` and `,` as separators; the format is the same for C, C++ and both binding faces because there is one loader. A dialect must supply its reading normaliser (`normalizeReading`); it is never optional.
- An empty **required core table** is a load failure; the optional `user_dict.txt` may be empty or absent (an empty user layer is legal, and a shipped dialect may carry a zero-byte one).

*STATUS: live (one loader; the C face reaches it through `cppp2_open`).*

## 7. What each face can actually do

- **C++**: the full surface — dialects, styles by name or alias, readings with `spelling`, structured results, derivation, callbacks.
- **C ABI**: the exported surface is the single list in `include/cpp-pinyin2/ext/c_api.h` (mirrored by `tests/abi/expected_c_api_symbols.txt`): queries with optional structured `cppp2_syllable` / `cppp2_segment` views, tone sandhi and conversion, syllable rendering, readings, simplified/polyphonic helpers, dialect/style discovery and dictionary loading including the `_ex` error-detail entry points. C++ value types are not exposed directly; the C face mirrors what it needs.
- **Python**: one-to-one with the C ABI, plus the conveniences the package documents.
- **C#**: one-to-one with the C ABI; the suite runs net7.0 and net10.0, and `test_csharp.yml` runs both in CI as part of the `test_runner` chain.
- **No input-length cap, and the cost is the caller's business.** A query materialises one `Segment` per character; the C face presents a parallel `cppp2_result` view over those rows and their strings instead of copying every string a second time. A 1 MiB input still produces a correspondingly large result. The decision not to impose a cap is recorded in `include/cpp-pinyin2/ext/c_api.h`.
- **A third-party dialect cannot be registered from C, Python or C#.** Registration is a C++ facility (`include/cpp-pinyin2/ext/Registry.h`); the bindings can only use dialects the library already knows. This is a hard fact of the current design, not an oversight.

*STATUS: live.*

## 8. Per-entry defaults

Every layer uses the same sentinel for "no style was asked for": `-1`, resolved in exactly one place, `resolveStyle` (`include/cpp-pinyin2/core/Types.h`), which returns the dialect's own default (the `styles[].isDefault` entry, read by `defaultStyleOf`) and falls back to `0` when a dialect declares no styles at all.

| Entry | `style` when unspecified | `include_candidates` |
|---|---|---|
| C++ `EngineConfig` | `Style{}` = `-1` (`include/cpp-pinyin2/core/Types.h`) | `true` (`include/cpp-pinyin2/core/Types.h`) |
| C ABI `cppp2_query_opts_init` | `-1` (`src/c_api_lifecycle.cpp`) | `1` = true (`src/c_api_lifecycle.cpp`) |
| Python shell, all four entries | `Style.DEFAULT` = `-1` (`python/cpp_pinyin2/__init__.py`) | `False` (`_make_opts`; `query` spells the same default) |
| C# shell, all four entries | `Style.Default` = `-1` (`csharp/CppPinyin/Style.cs`) | `false` (`csharp/CppPinyin/Engine.cs`) |

Two statements are load-bearing and pinned by tests, not trusted: **the sentinel reaches the dialect default** — Python pins `to_text(engine.query(...))` (`python/tests/test_shell.py`) and `readings`; C# pins `Readings` (`csharp/CppPinyin.Tests/DefaultStyleTests.cs`); both assert equality with the dialect's own style and inequality with `NORMAL`, because a shell quietly passing `0` would still render something plausible. **The sentinel is not a style number** — `int(Style.DEFAULT) == -1` is asserted directly.

**The one deliberate divergence** is `include_candidates`: `true` on the library side, `false` in both shells. It is not an oversight to tidy away: frozen conformance fixtures count candidates, so changing either side moves bytes under the fingerprint gate; unifying them is its own item with its own re-pin, and until then this table records the difference.

*STATUS: live for the defaults table and the divergence note.*

### 8.1 Traps: a style the dialect does not declare

The library **passes an unknown style through** (`include/cpp-pinyin2/core/Types.h`, `include/cpp-pinyin2/ext/c_api.h`, `src/ToneConverter.cpp`): a style a dialect cannot apply comes back unchanged. That is right for a C caller holding a number it owns and wrong as a shell default, so N20=A puts the refusal in the shells:

| Layer | Behaviour for a style the dialect does not declare |
|---|---|
| Library (C++, C ABI) | pass-through: applied where it can be, otherwise unchanged |
| Python shell | `InvalidArgumentError`, naming the value, the dialect and the styles it declares |
| C# shell | `CppPinyinInvalidArgumentException`, same wording |

**The C face cannot fail on a style number at all** — structural, not a promise: `include/cpp-pinyin2/ext/c_api.h` has no name parameter anywhere on its surface, so a name conflict is not expressible there. The only implementation that could produce one is one that looked names up on behalf of C numbers, which the refusal rule forbids the library to do and the shells do instead against the dialect's own table.

Both shells read the dialect's **own** table (`cppp2_style_list`) instead of hardcoding a copy. The built-in tables are immutable, so each shell caches the validated aliases after the first explicit-style query; invalid values still take the same refusal path and message. `-1` remains legal everywhere. Measured tables (`cppp2_style_list`, this tree):

    mandarin  : 0 normal, 1 tone (default), 2 tone2, 3 first-letter, 4 bopomofo, 5 initials,
                6 finals, 7 finals-tone3, 8 tone3
    cantonese : 0 normal, 3 first-letter, 8 tone3 (default)

Read that table before assuming a number is a defect: Cantonese declares first-letter itself, so `cantonese + 3` is legitimate and pinned as a case that must keep working in both shells. Numbering that belongs to another library is not this library's numbering either: pypinyin's `INITIALS = 3` is this tree's `first-letter = 3`, and pypinyin's `FINALS_TONE3 = 9` is out of range here.

*STATUS: live.*
