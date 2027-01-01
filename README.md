# cpp-pinyin2

A C++17 library for converting Chinese characters to Pinyin (Mandarin) and Jyutping (Cantonese). Zero external dependencies, fast, and accurate.

**Version: `project(... VERSION)` in the root `CMakeLists.txt` is the only copy** | **License: Apache-2.0 (code) · CC BY-SA (dictionary data, see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md))** | **C++17** | **CMake >= 3.17**

**What changed:** user-visible changes live in [CHANGELOG.md](CHANGELOG.md). **Measured numbers:** [docs/PERFORMANCE.md](docs/PERFORMANCE.md) is the single authority for performance figures, measurement protocols and their limits; this page only points there.

**New here?** [docs/QUICKSTART.md](docs/QUICKSTART.md) (bilingual) is the shortest path for C++, Python and C#: what to install, minimal code, expected output, and the traps people hit first.

## Features

- Mandarin Pinyin and Cantonese Jyutping conversion; Traditional-to-Simplified conversion.
- Polyphonic disambiguation via phrase dictionary (frozen sliding window, max length 4); custom user dictionaries and fan-jian (Traditional/Simplified) tables.
- Multiple tone styles (Unicode marks, numbered, plain) and initials (声母) / finals (韵母) styles aligned with python-pinyin.
  Cantonese declares three styles — `NORMAL` (0), `FIRST_LETTER` (3), `TONE3` (8) — and has no `INITIALS`/`FINALS` yet; Mandarin's style table is in `include/cpp-pinyin2/core/Types.h`.
- Optional Mandarin tone-sandhi post-pass (third-tone runs, 不, 一) for numeric styles such as `TONE3`. It is an explicit step (`applyMandarinToneSandhi` in C++, `cppp2_apply_tone_sandhi` in C, `tone_sandhi` / `ToneSandhi` in the shells), not a side effect of choosing a style.
- Custom dialects without touching the library: dictionary files + a `ToneConverter` subclass + one `Dialect` description, registered in a caller-owned `Registry` or passed directly to `Engine`.
- `isHanzi` covers `[0x3400, 0x4DBF]`, `[0x4E00, 0x9FFF]`, `[0xF900, 0xFAFF]`; the dictionary's own coverage is a separate fact (see `core/G2pglobal.h`).
- Accuracy and performance figures are deliberately not duplicated here: `docs/PERFORMANCE.md` owns measured values, `ctest` owns what is enforced on every build.

## Install and build

**Requirements.** C++17 compiler and CMake >= 3.17. The library itself needs no third-party runtime dependency. The checked-in `CMakePresets.json` uses preset schema 3 (CMake >= 3.21) with the Ninja generator. `CPP_PINYIN2_BUILD_TESTS=ON` also requires a Python 3 interpreter for the corpus gates. The Python shell requires Python >= 3.9 (`python/setup.py`); the C# projects target `net7.0` and `net10.0`.

### Build from source

```bash
# Plain CMake
cmake -S . -B build -DCPP_PINYIN2_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure

# Development preset: Release + Ninja + tests + install ON, tree under .tmp/build-default
cmake --preset default
cmake --build --preset default
ctest --preset default
```

> **Windows hosts:** some C++ tests write a scratch file under `std::filesystem::temp_directory_path()`. MinGW binaries on the development host could not create files under the default `%TEMP%`, which made three `test_user_dict.cpp` checks fail with `REQUIRE( out.is_open() )`. Point `TEMP`/`TMP` at a writable directory (the build tree works) before `ctest`; this is an environment fact, not a repository defect. See the [QUICKSTART troubleshooting table](docs/QUICKSTART.md).

**Python shell:**

```bash
python python/tools/build_native.py              # builds and stages the native library, dictionaries and _version.py
(cd python && python -m pytest tests -q)         # optional shell tests
python -m pip wheel python --no-build-isolation --no-deps -w python/dist
python -m pip install python/dist/<built-wheel>.whl
```

Prefer installing from source, release artifacts or the repository's release workflows; if installing through PyPI, confirm the available version against the release records. The distribution is named `cpp-pinyin2`, the import package is `cpp_pinyin2`.

**C# shell:**

```bash
python csharp/tools/emit_build_info.py --native <built cpp-pinyin2 library>   # writes version.props + BuildInfo.g.cs
python csharp/tools/run_tests.py --native-dir <directory holding the native library>
```

Neither generated file is tracked. `run_tests.py` drives xUnit's own engine (it has a `--self-test`); CI also runs `dotnet test`. The native library name differs by toolchain (MinGW `libcpp-pinyin2.dll`, MSVC `cpp-pinyin2.dll`), so it is recorded at build time instead of hardcoded.

### Consume with CMake

The installed package exports one target (`cpp-pinyin2::cpp-pinyin2`) and one variable (`CPP_PINYIN2_DICT_DIR`). **There is no implicit dictionary path** — `dict_dir` is always an explicit argument to `Engine::open` / `cppp2_open`; the variable only says where this install put the tables (`share/cpp-pinyin2/dict`). No vcpkg port is provided in this repository (there is no portfile).

```cmake
find_package(cpp-pinyin2 CONFIG REQUIRED)
target_link_libraries(your_app PRIVATE cpp-pinyin2::cpp-pinyin2)

# Copy the installed dictionaries next to your executable; the engine never guesses a location.
add_custom_command(TARGET your_app POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CPP_PINYIN2_DICT_DIR}" "$<TARGET_FILE_DIR:your_app>/dict")
```

`FetchContent` works too (for a source/FetchContent build `${CPP_PINYIN2_DICT_DIR}` points at `data/dialects`; copy it the same way):

```cmake
include(FetchContent)
FetchContent_Declare(
    cpp-pinyin2
    GIT_REPOSITORY https://github.com/wolfgitpr/cpp-pinyin.git
    GIT_TAG        <tag-or-commit>   # a release tag or a commit hash
)
FetchContent_MakeAvailable(cpp-pinyin2)
target_link_libraries(your_app PRIVATE cpp-pinyin2::cpp-pinyin2)
```

The package version file uses `COMPATIBILITY SameMajorVersion`, so a 1.x `find_package` request is refused by a 2.x install instead of failing later on missing headers.

For non-CMake consumers the install ships `lib/pkgconfig/cpp-pinyin2.pc`: `pkg-config --cflags --libs cpp-pinyin2`, `--variable=dictdir`, and `--variable=cxx_std`. `cxx_std` is a variable rather than a `Cflags` entry so a C++ standard option never leaks into C compilation or overrides a newer `-std=`; apply it yourself only if your compiler defaults below C++17. For static linking use `-DBUILD_SHARED_LIBS=OFF` (the exported target then defines `CPP_PINYIN2_STATIC` for consumers), or define `CPP_PINYIN2_STATIC` before including headers in a non-CMake project.

### Build options

| Option | Default | Description |
|---|---|---|
| `BUILD_SHARED_LIBS` | `ON` | Shared library; `OFF` builds a static library and exports `CPP_PINYIN2_STATIC` |
| `CPP_PINYIN2_BUILD_TESTS` | `OFF` | Build the C++ suite, tools and `Benchmark` (requires Python 3) |
| `CPP_PINYIN2_BUILD_EXAMPLES` | `OFF` | Build the example programs, including `examples/plugin-dialect` |
| `CPP_PINYIN2_INSTALL` | `ON` for a top-level build | Generate install targets |
| `CPP_PINYIN2_EMBED_DICTS` | `OFF` | `ON`, or a `;`-separated list of dialect names: embed tables via `tools/embed_dialects.py`. Required tables fall back per missing path; the optional user layer comes from the embedded copy only when the dialect directory itself is absent. A real on-disk dialect directory is authoritative, including an absent `user_dict.txt` meaning an empty user layer. |
| `CPP_PINYIN2_SANITIZE` | `OFF` | ASan + UBSan for GCC/Clang; configuration fails if the toolchain cannot link them |
| `CPP_PINYIN2_WERROR` | `OFF` | Promote warnings to errors for targets built here (CI enables it; never inherited by consumers) |

## Quick start

### C++

```cpp
#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>
#include <iostream>

cpp_pinyin::v2::Registry registry;                         // outlives the engine
auto opened = cpp_pinyin::v2::Engine::open(registry, "dict", "mandarin");
cpp_pinyin::v2::EngineConfig cfg;
cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;          // "zhong1 guo2 ren2 min2"
std::cout << opened.value().query("中国人民", cfg).value().join() << "\n";
```

`Engine::open` and `query` return an `Outcome` (single error channel): check it before calling `value()`; `error().code` / `error().detail` say why on failure. For Cantonese use dialect id `"cantonese"` and `CantoneseStyle::TONE3` (for example `zung1 gwok3 jan4 man4` for `中國人民`). Full runnable examples: `examples/mandarin_example.cpp`, `examples/minimal_usage.cpp`, and the per-call reference in [docs/API_en.md](docs/API_en.md) / [docs/API_zh.md](docs/API_zh.md).

### C

The flat C ABI lives in `include/cpp-pinyin2/ext/c_api.h`; the library allocates every returned string/result and the matching `cppp2_*_free` must release it. This is a complete program (UTF-8 dictionaries in `dict/`):

```c
#include <cpp-pinyin2/ext/c_api.h>
#include <stdio.h>

int main(void) {
    cppp2_error err;
    cppp2_engine *eng = cppp2_open(NULL, "mandarin", "dict", &err);   /* NULL registry = built-ins */
    cppp2_result *res = NULL;
    if (eng && cppp2_query(eng, "中国人民", NULL, &res) == CPPP2_OK) { /* NULL opts = defaults */
        for (size_t i = 0; i < res->count; ++i)
            printf("%s%s", i ? " " : "", res->segments[i].rendered);
        puts("");
        cppp2_result_free(res);
    }
    cppp2_destroy(eng);   /* NULL is a no-op */
    return eng ? 0 : 1;
}
```

Use `cppp2_query_opts_init(&opts)` and `opts.style` to pick a style; see `docs/API_en.md` / `docs/API_zh.md` for options, ownership and error details. C cannot register dialects or disambiguation callbacks; use the C++ plugin surface for that.

### Python

```python
from cpp_pinyin2 import Engine, Style, to_text

engine = Engine(dialect_id="mandarin")                        # dict_dir defaults to the copy staged in the package
print(to_text(engine.query("你好世界", style=Style.TONE3)))     # ni3 hao3 shi4 jie4
```

`engine.query(...)` returns spans, not one row per character: a run of ASCII letters is one span, digits are separate spans and whitespace produces no row. Test failures with `failure_kind` (`0` = OK), not with an empty `syllables` list; do not query after `close()`. For development without installing, put the checkout's `python/` directory on `PYTHONPATH` after running `build_native.py`.

### C#

```csharp
using System;
using CppPinyin2;

using (var engine = new Engine("mandarin"))   // package carries dictionaries; optional second argument overrides
    Console.WriteLine(engine.Query("你好世界", Style.Tone3).ToText());   // ni3 hao3 shi4 jie4
```

`Engine` is `IDisposable`. The native library is resolved from the package's `runtimes/<rid>/native/` asset (or the build info emitted for local runs); never hardcode its file name.

## Platforms, threading and ABI

- **Platform status and stability:** [docs/STABILITY.md](docs/STABILITY.md) §0.1 records the CI and gate wiring per platform; §4.5 is the single authority for the cross-generation policy (R1–R16); §0 owns the registered test count.
- **Contracts:** [docs/CONTRACT.md](docs/CONTRACT.md) is the user-facing contract for alignment, failure values, thread-safety boundaries and C ABI growth rules; headers are the signature authority.
- **Threading (C ABI header):** after `cppp2_open`, reads may run concurrently on one handle; `cppp2_load_user_dict(_ex)` and `cppp2_load_traditional_dict(_ex)` mutate the engine and must not overlap a read on another thread. The same split applies to the C++/shell loaders; see `CONTRACT.md` and the function docs.
- **ABI:** inside 2.x the C ABI keeps existing symbol names/signatures, appends new symbols, grows `*_opts` only by `struct_size` (after the old whole `sizeof`) and freezes output structs. C++ source compatibility is kept within a major generation; binary compatibility across compilers/toolchains is not promised — recompile. A cross-major `find_package` is refused on purpose.
- **Shells share one engine and one C ABI**, so registry/open/config/query vocabulary is the same on every surface. Python and C# carry dictionaries inside their packages; C and C++ source builds must be told where the tables are.

## Dictionaries and custom dialects

Shipped dictionaries live in `data/dialects/mandarin/` and `data/dialects/cantonese/`. Each directory has a `dialect.json` stating the role of every file it ships (required tables, optional tables, assets), the tables themselves (`word.txt`, `phrases_map.txt`, `phrases_dict.txt`, `user_dict.txt`, `trans_word.txt`) and `License.txt`. A missing required table is an error, not a partially loaded dictionary. CI fails if a third shipped dialect appears; a custom dialect's dictionaries live outside this repository in a directory you pass to the engine.

Custom user dictionaries load through `loadUserDict` / `load_user_dict` and fan-jian tables through `loadTraditionalDict` / `load_traditional_dict`; loaders mutate the engine and are not thread-safe (see their function docs). Adding a whole dialect needs no core edit: see [docs/Custom%20Chinese%20Dialect.md](docs/Custom%20Chinese%20Dialect.md) and the built-and-gated example [`examples/plugin-dialect/plugin_dialect.cpp`](examples/plugin-dialect/plugin_dialect.cpp). [pinyin-makedict](https://github.com/wolfgitpr/pinyin-makedict) is the companion tool for building dialect dictionaries.

## Documentation

[`docs/README.md`](docs/README.md) is the full index and says which document owns which fact.

- **Start here:** [docs/QUICKSTART.md](docs/QUICKSTART.md) · [docs/API_en.md](docs/API_en.md) · [docs/API_zh.md](docs/API_zh.md) · [docs/Custom Chinese Dialect.md](docs/Custom%20Chinese%20Dialect.md) · [docs/PERFORMANCE.md](docs/PERFORMANCE.md)
- **Reference:** [docs/CONTRACT.md](docs/CONTRACT.md) (contracts and invariants) · [docs/STABILITY.md](docs/STABILITY.md) (platform/CI status, cross-generation policy R1–R16, registered counts) · [docs/UPGRADING_A_GENERATION.md](docs/UPGRADING_A_GENERATION.md) (generation migration checklists) · [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) (requirement contract index)
- **Maintainer ledgers:** [docs/DECISIONS.md](docs/DECISIONS.md) (decision registry and current rulings) · [docs/NEW_DIALECT_PLAYBOOK.md](docs/NEW_DIALECT_PLAYBOOK.md) · [docs/RELEASE_CHECKLIST.md](docs/RELEASE_CHECKLIST.md) and [docs/RELEASE_RUNBOOK.md](docs/RELEASE_RUNBOOK.md) · [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md)

Upgrading from 1.x or an earlier 2.x revision: the public surface was rewritten (namespaces, headers, `Outcome`, C `cppp2_*` tokens, shell identities, default-style resolution and more). Read the **Breaking** and **Fixed** items in [CHANGELOG.md](CHANGELOG.md) and the [generation upgrade guide](docs/UPGRADING_A_GENERATION.md) before porting call sites.

## Open-source references

Upstream data and inspiration: [zh_CN](https://github.com/ZiQiangWang/zh_CN) (core algorithm origin, later tailored to this project's dictionaries) · [opencpop](http://wenet.org.cn/opencpop/) and [M4Singer](https://github.com/M4Singer/M4Singer) (test data) · [cc-edict](https://cc-cedict.org/wiki/) (dictionary source) · [kfcd/pinyin](https://github.com/kfcd/pinyin) (fan-jian source) · [cpp_dataset](https://github.com/kakaobrain/g2pm/tree/master/data). Related projects: [hotoo/pinyin](https://github.com/hotoo/pinyin), [python-pinyin](https://github.com/mozillazg/python-pinyin), [go-pinyin](https://github.com/mozillazg/go-pinyin), [rust-pinyin](https://github.com/mozillazg/rust-pinyin), [csharp-pinyin](https://github.com/wolfgitpr/csharp-pinyin).

## License

**The code is Apache-2.0** — see [LICENSE](LICENSE).

**The dictionary tables are not code-licensed:** Mandarin ships under **CC BY-SA 4.0**, Cantonese under **CC BY-SA 3.0**, and vendored Catch2 (tests only, never installed) under **BSL-1.0**. Every package carries the per-directory `License.txt` files next to the tables; [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) is the one-page summary of what is under which license, where it ends up and what a redistributor must keep. If your product embeds this library, the share-alike obligation applies to the dictionary data, not to your own source code.
