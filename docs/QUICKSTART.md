# cpp-pinyin2 快速入门 / Quick Start

中文在前，English below；两半一一对应。**定位**：最短可用路径——从零构建、C++/Python/C# 最小示例与预期输出、最常踩的坑；更细的 API、契约与性能见文末。

## 0. 开始之前

- **三种形态共用一个引擎与同一份 C ABI**：C++ 库（CMake）、Python 包、C# 包；C 也可直接包含 `include/cpp-pinyin2/ext/c_api.h`。
- **平台**（详见 `docs/STABILITY.md` §0.1、`docs/RELEASE_CHECKLIST.md` §6）：Windows x64 已实测（含 wheel/nupkg，CI windows 腿运行 `InstallConsumerSmoke`）；Linux x86_64/aarch64 可构建且有 CI 构建与 `linux`/`linux-sanitizers` 腿；macOS 在 CI 构建轮子、做装机冒烟并跑全量 `ctest`（含 `python/tools/ci_macos_verify.sh`），但 `release_prep` 不产 macOS 轮子 ⇒ 别读成“有发布用 macOS 包”。
- **词典必须能被找到**：库本体**没有**默认词典路径，`Engine::open(registry, dictDir, id)` / `cppp2_open(..., dict_dir, ...)` 必须显式传目录。C++ `find_package` 导出 `CPP_PINYIN2_DICT_DIR`（`share/cpp-pinyin2/dict`）；源码构建显式给出词典目录；Python/C# 包装层默认用包内副本。`CPP_PINYIN2_DICT_DIR` 环境变量只被包装层与示例读取，且不预先校验——设错要让库报出“哪个目录、哪个文件”，不要静默回退。
- **单文件部署**：`-DCPP_PINYIN2_EMBED_DICTS=ON`（或 `=mandarin` 只嵌一个方言）让 `tools/embed_dialects.py` 把表编进库。必需表按缺失路径回退到内置副本；可选用户层只在整个方言目录不存在时才用内置副本。**真实磁盘方言目录是权威的**：目录存在但缺少 `user_dict.txt` 时就是空用户层，不混入出厂覆盖。直接链库、又没有 CMake 包/pc 文件的宿主还可调 `cppp2_dict_dir_candidate()`。

## 1. C++ / CMake

从零构建（仓库根目录；preset 需 CMake >= 3.21 + Ninja，库本体只需 CMake >= 3.17）：

```bash
cmake --preset default && cmake --build --preset default
ctest --preset default      # 可选；无 preset 可用 cmake -S . -B build -DCPP_PINYIN2_BUILD_TESTS=ON && cmake --build build
```

本仓不提供 vcpkg 端口（没有 portfile）。消费端用 `find_package(cpp-pinyin2 CONFIG REQUIRED)` 与 `target_link_libraries(你的目标 PRIVATE cpp-pinyin2::cpp-pinyin2)`，再把 `${CPP_PINYIN2_DICT_DIR}` 拷到 `$<TARGET_FILE_DIR:你的目标>/dict`（可直接抄 README 的 CMake 片段；本库不猜词典位置）。

最小可用代码（`"dict"` 是传给 `Engine::open` 的词典目录）：

```cpp
#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>
#include <iostream>
cpp_pinyin::v2::Registry registry;                         // 必须比引擎活得久
auto opened = cpp_pinyin::v2::Engine::open(registry, "dict", "mandarin");
cpp_pinyin::v2::EngineConfig cfg;
cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;          // 声调数字在末尾
std::cout << opened.value().query("中国人民", cfg).value().join() << "\n";   // zhong1 guo2 ren2 min2
```

预期输出：`zhong1 guo2 ren2 min2`。`open()` / `query()` 返回 `Outcome`（单错误通道），不要忽略：失败时里面没有值，`error().code` 与 `error().detail` 是唯一原因来源。粤语把 `"mandarin"` 换成 `"cantonese"`、风格换成 `CantoneseStyle::TONE3`（`zung1 gwok3 jan4 man4` 对应 `中國人民`）。完整示例：`examples/`（随门禁构建）与 `docs/API_en.md` / `docs/API_zh.md`。

## 2. Python

```bash
python python/tools/build_native.py                 # 写 _version.py、构建原生库、把词典与 _native 装配进包
(cd python && python -m pytest tests -q)            # 可选：壳测试
```

优先从源码、发布产物或仓库中的发行工作流安装；若通过 PyPI，按发布记录确认可用版本。源码出包实测配方：`python -m pip wheel python --no-build-isolation --no-deps -w python/dist`，再 `python -m pip install python/dist/<构建出的 wheel>.whl`（文件名带平台标签，看 `dist/` 实际名）。开发时也可把 `python/` 加进 `PYTHONPATH`（先跑 `build_native.py`）。发行名 `cpp-pinyin2` 与导入名 `cpp_pinyin2` 不同：

```python
from cpp_pinyin2 import Engine, Style, to_text
engine = Engine(dialect_id="mandarin")                  # dict_dir 默认用包内那份
print(to_text(engine.query("你好世界", style=Style.TONE3)))  # ni3 hao3 shi4 jie4
for span in engine.query("你好世界", style=Style.TONE3, include_candidates=True):
    print(span.text, span.rendered)                      # 依次输出: 你 ni3 / 好 hao3 / 世 shi4 / 界 jie4
```

**三个必须知道的坑**：① `close()` 之后不能再查询（抛 `ValueError`），长期复用别每次新建；② `span.text` 是“跨段”不是“字符”——连续 ASCII **字母**是一个 span、数字各自成段、空白不产出行，默认（保留失败行）拼接所有 `span.text` 等于去掉空白后的输入，`OnError.DROP` 丢弃失败段，逐字对齐需自行跳过空白；③ **失败看 `failure_kind` 而不是“`syllables` 空不空”**——它是 int，`0` = 成功（`code_text()` 给措辞），不请求结构时 `syllables` 本来就空。

**变调是显式一步**（不是风格副作用），只改写 TONE3 这类数字声调，返回仍是 `Segment` 列表：`to_text(engine.tone_sandhi("你好", style=Style.TONE3))` → `"ni2 hao3"`。C++ 侧 `cpp_pinyin::v2::applyMandarinToneSandhi(result, opts)`（`core/ToneSandhi.h`），C# 侧 `engine.ToneSandhi("你好", Style.Tone3).ToText()`；粤语无此规则。

## 3. C# / .NET

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPP_PINYIN2_BUILD_TESTS=OFF
cmake --build build
python csharp/tools/emit_build_info.py --native "$PWD/build/bin/libcpp-pinyin2.dll"   # MinGW 名；MSVC 为 cpp-pinyin2.dll；生成 version.props / BuildInfo.g.cs（不入库）
python csharp/tools/run_tests.py --native-dir "$PWD/build/bin"                       # 可选：壳测试；必须传绝对路径，不能写相对 build/bin
```

```csharp
using System;
using CppPinyin2;
using (var engine = new Engine("mandarin"))         // 包内自带词典；可传第二个参数覆盖
    Console.WriteLine(engine.Query("你好世界", Style.Tone3).ToText());   // ni3 hao3 shi4 jie4
```

预期输出 `ni3 hao3 shi4 jie4`。`Engine` 实现了 `IDisposable`，用 `using`；遍历结果用 `engine.Query("你好世界", Style.Tone3, includeCandidates: true)`，每个 span 有 `Text`/`Rendered`。原生库由包内 `runtimes/<rid>/native/` 或生成的 build info 决定，**不要硬编码库名**（MinGW `libcpp-pinyin2.dll`，MSVC `cpp-pinyin2.dll`）。

## 4. 常见问题 / Troubleshooting

| 症状 | 原因与处理 |
|---|---|
| C++ 测试 3 条红（`test_user_dict.cpp` 的 `REQUIRE( out.is_open() )`） | 环境事实不是仓库缺陷：MinGW 产物在默认 `%TEMP%` 下建不了文件。把 `TEMP`/`TMP` 指到可写目录（构建树即可）即绿 |
| `import cpp_pinyin2` 报 native library directory is missing | 包没被 `python/tools/build_native.py` 装配过；跑一次它（写出 `_native/` 与 `_version.py`，都不入库） |
| `cpp_pinyin2` 在 Python 3.8 上装不上？ | 有意的：声明下限 `>=3.9`（唯一权威 `python/setup.py`）；3.9–3.13 实测过，3.8 从未作为下限实测 |
| 想加方言 / 改读音 | 见 `docs/NEW_DIALECT_PLAYBOOK.md`；自定义词典用 `loadUserDict` / `load_user_dict`（**非线程安全，见函数文档**） |
| `query()` 候选顺序和 pypinyin 不一致 | 候选按词典顺序（本仓口径），pypinyin 另有一套；不承诺逐项等价 |

## 5. 接下来读什么 / Where next

逐字 API、错误处理、候选语义：`docs/API_zh.md` / `docs/API_en.md` · 契约与不变量（对齐、失败码、线程安全）：`docs/CONTRACT.md`、`docs/STABILITY.md` · 性能：`docs/PERFORMANCE.md` · 打包/发布：`docs/DECISIONS.md` §2.1、`docs/RELEASE_CHECKLIST.md` · 可跑示例：`examples/mandarin_example.cpp`、`examples/minimal_usage.cpp`。

# Quick Start (English)

Chinese above, English below; the two halves correspond one to one. **Scope:** the shortest usable path — build from scratch, minimal C++/Python/C# examples with expected output, and the traps people hit first; per-call API, contracts and performance are linked at the end.

## 0. Before you start

- **Three surfaces share one engine and one C ABI**: the C++ library (CMake), the Python package and the C# package; C can also include `include/cpp-pinyin2/ext/c_api.h` directly.
- **Platforms** (details in `docs/STABILITY.md` §0.1 and `docs/RELEASE_CHECKLIST.md` §6): Windows x64 is measured end to end (wheels / nupkg; the CI windows leg runs `InstallConsumerSmoke`); Linux x86_64/aarch64 builds and has CI build plus `linux` / `linux-sanitizers` legs; macOS builds its wheel, runs the install smoke and full `ctest` in CI (including `python/tools/ci_macos_verify.sh`), but `release_prep` produces no macOS wheel — do not read that as "a macOS package can be released".
- **Dictionaries must be findable**: the library has **no** implicit dictionary path; `Engine::open(registry, dictDir, id)` and `cppp2_open(..., dict_dir, ...)` always take one. `find_package` exports `CPP_PINYIN2_DICT_DIR` (`share/cpp-pinyin2/dict`); a source build is given the directory explicitly; the Python and C# packages carry a copy. The `CPP_PINYIN2_DICT_DIR` environment variable is read only by wrappers and examples and is not pre-validated — a wrong value must make the library name the directory/file that failed rather than fall back silently.
- **Single-file deployment**: `-DCPP_PINYIN2_EMBED_DICTS=ON` (or `=mandarin` for one dialect) lets `tools/embed_dialects.py` compile the tables into the library. Required tables fall back when their path is missing; the optional user layer uses the embedded copy only when the whole dialect directory is absent. **A real on-disk dialect directory is authoritative**: if it exists without `user_dict.txt`, the user layer is empty rather than mixed with the shipped overrides. A host linking the library directly without CMake/pc files can also call `cppp2_dict_dir_candidate()`.

## 1. C++ / CMake

Build from the repository root (presets need CMake >= 3.21 + Ninja; the library itself needs only CMake >= 3.17):

```bash
cmake --preset default && cmake --build --preset default
ctest --preset default      # optional; without presets: cmake -S . -B build -DCPP_PINYIN2_BUILD_TESTS=ON && cmake --build build
```

No vcpkg port is provided (there is no portfile). A consumer uses `find_package(cpp-pinyin2 CONFIG REQUIRED)` and `target_link_libraries(your_target PRIVATE cpp-pinyin2::cpp-pinyin2)`, then copies `${CPP_PINYIN2_DICT_DIR}` to `$<TARGET_FILE_DIR:your_target>/dict` (copy the CMake snippet from the README; the engine never guesses a dictionary location).

Minimal usable code (`"dict"` is the dictionary directory passed to `Engine::open`):

```cpp
#include <cpp-pinyin2/core/Engine.h>
#include <cpp-pinyin2/ext/Registry.h>
#include <iostream>
cpp_pinyin::v2::Registry registry;                         // outlives the engine
auto opened = cpp_pinyin::v2::Engine::open(registry, "dict", "mandarin");
cpp_pinyin::v2::EngineConfig cfg;
cfg.style = cpp_pinyin::v2::MandarinStyle::TONE3;          // tone digits at the end of each syllable
std::cout << opened.value().query("中国人民", cfg).value().join() << "\n";   // zhong1 guo2 ren2 min2
```

Expected output: `zhong1 guo2 ren2 min2`. `open()` and `query()` return an `Outcome` (the single error channel); do not ignore it — on failure it holds no value, and `error().code` / `error().detail` are the only account of why. For Cantonese pass `"cantonese"` and `CantoneseStyle::TONE3` (`zung1 gwok3 jan4 man4` for `中國人民`). Full examples: `examples/` (built by the gates) and `docs/API_en.md` / `docs/API_zh.md`.

## 2. Python

```bash
python python/tools/build_native.py                 # writes _version.py, builds the native library, stages dictionaries and _native into the package
(cd python && python -m pytest tests -q)            # optional shell tests
```

Prefer installing from source, release artifacts or the repository's release workflows; if installing through PyPI, confirm the available version against the release records. Source recipe measured in this repository: `python -m pip wheel python --no-build-isolation --no-deps -w python/dist`, then `python -m pip install python/dist/<built-wheel>.whl` (the file name carries the platform tag; use the actual name in `dist/`). For development, add `python/` to `PYTHONPATH` after running `build_native.py`. The distribution is `cpp-pinyin2` while the import name is `cpp_pinyin2`:

```python
from cpp_pinyin2 import Engine, Style, to_text
engine = Engine(dialect_id="mandarin")                  # dict_dir defaults to the copy staged in the package
print(to_text(engine.query("你好世界", style=Style.TONE3)))  # ni3 hao3 shi4 jie4
for span in engine.query("你好世界", style=Style.TONE3, include_candidates=True):
    print(span.text, span.rendered)                      # prints: 你 ni3 / 好 hao3 / 世 shi4 / 界 jie4
```

**Three traps**: (1) never query after `close()` (raises `ValueError`); reuse one engine instead of creating one per call; (2) `span.text` is a span, not a character — a run of ASCII **letters** is one span, digits are separate spans and whitespace produces no row; with the default (failed rows kept) concatenating all `span.text` gives the input minus whitespace, `OnError.DROP` drops failed rows, so skip whitespace yourself for character alignment; (3) test failure with `failure_kind`, not with "`syllables` is empty" — it is an int, `0` = OK (`code_text()` is the wording authority), and `syllables` is legitimately empty when structure was not requested.

**Tone sandhi is an explicit step**, not a side effect of a style; it rewrites only numeric tone styles such as TONE3 and still returns `Segment` rows: `to_text(engine.tone_sandhi("你好", style=Style.TONE3))` → `"ni2 hao3"`. In C++ use `cpp_pinyin::v2::applyMandarinToneSandhi(result, opts)` (`core/ToneSandhi.h`); in C# use `engine.ToneSandhi("你好", Style.Tone3).ToText()`. Cantonese has no such rules.

## 3. C# / .NET

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPP_PINYIN2_BUILD_TESTS=OFF
cmake --build build
python csharp/tools/emit_build_info.py --native "$PWD/build/bin/libcpp-pinyin2.dll"   # MinGW name; MSVC uses cpp-pinyin2.dll; writes version.props / BuildInfo.g.cs (untracked)
python csharp/tools/run_tests.py --native-dir "$PWD/build/bin"                       # optional shell tests; pass an absolute path, not relative build/bin
```

```csharp
using System;
using CppPinyin2;
using (var engine = new Engine("mandarin"))         // package carries dictionaries; optional second argument overrides
    Console.WriteLine(engine.Query("你好世界", Style.Tone3).ToText());   // ni3 hao3 shi4 jie4
```

Expected output: `ni3 hao3 shi4 jie4`. `Engine` is `IDisposable`, so use `using`; iterate with `engine.Query("你好世界", Style.Tone3, includeCandidates: true)` — each span has `Text` / `Rendered`. The native library comes from the package's `runtimes/<rid>/native/` assets or the generated build info, so **never hardcode its name** (MinGW produces `libcpp-pinyin2.dll`, MSVC produces `cpp-pinyin2.dll`).

## 4. Troubleshooting

| Symptom | Cause and fix |
|---|---|
| Three C++ tests red (`REQUIRE( out.is_open() )` in `test_user_dict.cpp`) | Environment, not repository: MinGW binaries cannot create files under the default `%TEMP%`. Point `TEMP`/`TMP` at a writable directory (the build tree works) and the suite is green |
| `import cpp_pinyin2` says the native library directory is missing | The package was never assembled by `python/tools/build_native.py`; run it (it writes `_native/` and `_version.py`, neither tracked) |
| `cpp_pinyin2` will not install on Python 3.8 | Deliberate: the floor is `>=3.9` (single authority `python/setup.py`); 3.9–3.13 were measured, 3.8 never was |
| Adding a dialect or overriding readings | `docs/NEW_DIALECT_PLAYBOOK.md`; custom dictionaries use `loadUserDict` / `load_user_dict` (**not thread safe — see the function docs**) |
| Candidate order differs from pypinyin | Order follows this library's dictionary (our definition); pypinyin has its own — no item-by-item equivalence is promised |

## 5. Where next

Per-call API, error handling, candidate semantics: `docs/API_en.md` / `docs/API_zh.md` · contracts and invariants (alignment, failure codes, thread safety): `docs/CONTRACT.md`, `docs/STABILITY.md` · performance: `docs/PERFORMANCE.md` · packaging/release: `docs/DECISIONS.md` §2.1, `docs/RELEASE_CHECKLIST.md` · runnable examples: `examples/mandarin_example.cpp`, `examples/minimal_usage.cpp`.
