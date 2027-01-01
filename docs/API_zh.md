# cpp-pinyin2 API 文档 (中文)

> 版本：唯一源是根 `CMakeLists.txt` 的 `project(... VERSION)`，本文件不复述数字 · C++17 · 零外部依赖

配套文档：[CONTRACT.md](CONTRACT.md)（规范契约）、[STABILITY.md](STABILITY.md)（兼容门禁与换代政策）、[Custom Chinese Dialect](Custom%20Chinese%20Dialect.md)（插件指南）。公开 C++ 声明位于 `include/cpp-pinyin2/` 下；精确签名、默认值与逐条说明一律以头文件为准。

## 公开面索引（自动核对）

`tools/check_public_surface.py` 要求每个在公共头里声明的类型在表中恰好有一行，表里的每个名字也必须在公共头中存在。**受众**：`consumer` = 第三方可直接使用；`plugin` = 方言作者需要；`internal` = 导出的脚手架，调用方不应在其上构建。

| 类型 | 受众 | 声明于 | 用途 |
|---|---|---|---|
| `Engine` | `consumer` | `core/Engine.h` | 查询门面：按注册 id 或按描述打开 |
| `Registry` | `consumer` | `ext/Registry.h` | 只读的 id → 构造器表，由调用方持有 |
| `Dialect` | `plugin` | `ext/Dialect.h` | 一个方言的完整描述 |
| `StyleDecl` | `plugin` | `core/Types.h` | 一种受支持风格：规范名 + 数值别名 + 默认标志 |
| `DisambiguationCallback` | `consumer` | `core/Types.h` | 多音字消歧回调：问调用方该字读什么，返回空串表示不表态；默认构造即「未安装」 |
| `ToneConverter` | `plugin` | `core/ToneConverter.h` | 自定义方言继承的基类 |
| `Syllable` | `consumer` | `core/Syllable.h` | 一条结构化读音：spelling 是身份，tone 是方言内编号 |
| `ToneKind` | `consumer` | `core/Syllable.h` | 读数来源 / 是否被规则改写过 |
| `ReadingSource` | `consumer` | `core/Syllable.h` | 读数从哪一层表读到的 |
| `Segment` | `consumer` | `core/Types.h` | 一个渲染位置：文本 + 选中读音 + 候选 |
| `Result` | `consumer` | `core/Types.h` | 一次查询的整体：分段 + 拼接后的渲染 |
| `Outcome` | `consumer` | `core/Types.h` | 值 **或** 错，不会同时；唯一错误通道 |
| `Error` | `consumer` | `core/Types.h` | code + detail |
| `ErrorException` | `consumer` | `core/Types.h` | value_or_throw() 抛出的东西；what() 即 detail |
| `Code` | `consumer` | `core/Types.h` | 错误码枚举 |
| `ErrorHandling` | `consumer` | `core/Types.h` | 转换失败时保留还是丢弃字符 |
| `EngineConfig` | `consumer` | `core/Types.h` | 单次调用选项（风格 / 是否带读音 / 成形） |
| `ToneSandhiOptions` | `consumer` | `core/ToneSandhi.h` | 普通话变调趟的选项 |
| `ToneSandhiPass` | `consumer` | `core/ToneSandhi.h` | 方言声明的是哪一趟变调（`None`/`Mandarin`）；`cppp2_apply_tone_sandhi` 据此决定能不能调 |
| `ManTone` | `internal` | `dialects/ManTone.h` | 内置普通话转换器（9 种风格）。已安装、已进入冻结的公共名面；受众为 `internal`：为兼容而导出，不推荐直接使用 |
| `CanTone` | `internal` | `dialects/CanTone.h` | 内置粤语转换器（3 种风格）。已安装、已进入冻结的公共名面，与 `ManTone` 同为 `internal` 定位 |
| `MandarinStyle` | `internal` | `core/Types.h` | 九个普通话风格编号（§3 有表） |
| `CantoneseStyle` | `internal` | `core/Types.h` | 三个粤语风格编号（§3 有表） |
| `Style` | `internal` | `core/Types.h` | 两个按方言枚举共用的数值风格编号 |

## 1. 快速开始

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

示例为简洁直接用了 `.value()`；实际代码应先检查 `Outcome`（§3）。使用粤语时把方言 id 换成 `"cantonese"`，并选择它声明的风格（例如 `CantoneseStyle::TONE3`）。

## 2. 命名空间与兼容性

公开 C++ 接口位于 `namespace cpp_pinyin::v2`（外层是 `cpp_pinyin`）；头文件以 `<cpp-pinyin2/...>` 包含，每个头自包含。

- 内置方言是由 `Registry` 装配的**描述**，不再有各自的公开类；自定义方言是一个 `Dialect` 加一个 `ToneConverter`（§5、§6）。
- C ABI：2.x 内冻结的已发布契约（只追加符号与 `struct_size` 规则摘要见 §10）。C++：承诺源代码兼容，不承诺二进制兼容。
- 规范契约是 [CONTRACT.md](CONTRACT.md) §1；跨代政策（v2 / v3 / v4…）的唯一权威是 [STABILITY.md](STABILITY.md) §4.5。

## 3. 核心类型

### Segment 与 Result

- `Segment` (`core/Types.h`)：一个输入片段及结果，字段 `text`（UTF-8 输入片段）、`reading`（选中的结构化 `Syllable`）、`candidates`（该片段自身的全部读音，按词典行序，在转换后的字符串上去重并保留首次出现）、`failure_kind`（`Code`；`Ok` 表示成功产生读音）与 `rendered`（本行唯一渲染字符串；失败时等于 `text`）。
- **按需的 `reading`。** 仅当 `EngineConfig::includeReading` 为 `true`（默认 `false`）时填 `Segment::reading`；它描述上下文中选中的读音，不参与渲染。失败行或回调自行写了字符串的行可保持默认构造；普通话变调趟仍可能写入 `reading.tone`。
- **候选。** `includeCandidates=false` 时汉字行的 `candidates` 为空表，但失败行恒为 `{text}`。词组或用户词典命中行的选中读音可以不同于 `candidates[0]`（如 `银行` 读 `hang2`，候选首项是 `xing2`），甚至不在 `candidates` 内。
- `Result` (`core/Types.h`)：已转换好的查询结果，是一串 `Segment` 行（`value_type = Segment`，不是 `Syllable`）。用 `empty()`、`size()`、`begin()`/`end()`（以及 `cbegin()`/`cend()`）、`at()`（越界抛 `std::out_of_range`）或不做检查的 `operator[]` 读取；另有可写重载供后处理改写 `rendered`。
- `Result::join(delimiter = " ")` 用分隔符连接每行的 `rendered`；`toVector()` 把每行的 `rendered` 复制为 `std::string`。`Result` 没有 `readings()`；那个成员属于 `Engine`。

### Syllable、ToneKind、ReadingSource

- `Syllable` (`core/Syllable.h`)：结构化读音，字段 `initial`、`fin`、`spelling`、`tone`（默认 `0`）、`tone_kind`、`source`。`spelling` 是身份：词表原始拼写逐字节保留（含调号与末尾声调数字）。
- **投影与声调。** `initial`/`fin` 是它不可逆的有损投影（普通话 `hm`、`ǹ`、`ḿ`、`yo` 等拼不回去），需要再渲染请用 `spelling`。`tone` 是方言内调类（普通话 0..5、粤语 1..6），不得跨方言比较、排序或求平均；唯一权威来源是词典原始注音，禁止从渲染串解析，且 `NORMAL` 风格下也必须填。
- **规范措辞。** 四条契约的权威文本是 `core/Syllable.h` 中 `Syllable` 的注释，[CONTRACT.md](CONTRACT.md) §3 为其索引；本文不重复。
- `ToneKind` (`core/Syllable.h`)：`unspecified = 0`、`base = 1`、`sandhi = 2`（保留；本仓库目前没有任何数据会产生它）。它标注读到的表项本身，不描述渲染；数据无法标注时允许全为 `unspecified`，且 API 不得据此改变任何输出字节。
- `ReadingSource` (`core/Syllable.h`)：引擎按优先级实际查询的四个来源为 `dictionary = 0`、`phrase = 1`、`user_dict = 2`、`plugin = 3`。目前只有 `dictionary` 和 `phrase` 有生产者：词组层与用户词典在 `src/dict/PhraseLayers.cpp` 已合并成一张表，所以用户词典来的读音报成 `phrase`，`user_dict` 与 `plugin` 尚未实现。

### 错误模型：Outcome、Error、ErrorException、Code、ErrorHandling

- `Outcome<T>` (`core/Types.h`) 要么承载值、要么承载 `Error`，不会同时。读取值或错误前先检查 `has_value()`（或 `operator bool`）。失败时 `value()` 与 `value_or_throw()` 抛 `ErrorException`；对成功的 `Outcome<T>` 调 `error()` 是编程错误，抛 `std::bad_variant_access`。
- `Outcome<void>` (`core/Types.h`) 是没有 `value()` 的成败载体。成功时 `error()` 返回默认 `Error`（`Code::Ok`）；`value_or_throw()` 成功时无操作，失败时抛 `ErrorException`。
- `Error` (`core/Types.h`) 为 `{Code code = Code::Ok; std::string detail;}`：按 `code` 分支，`detail` 是给人看的上下文且可为空。`ErrorException` 继承 `std::runtime_error`；`error()` 返回该 `Error`，`what()` 即 `detail`。
- `Code` (`core/Types.h`) 只允许追加、永不重编号；`codeText(code)`（`core/Types.h`）是错误文案的唯一权威。C 面以 `CPPP2_*` 与 `cppp2_code_text` 镜像 `Code`。

| 值 | `Code` | 含义 |
|---|---|---|
| 0 | `Ok` | 无失败；已成功转换的 `Segment` |
| 1 | `InvalidArgument` | 参数不可用或音节畸形；目前也用于库无法读取的输入片段 |
| 2 | `NotReady` | 引擎或句柄不可用（移出态、描述未解析或引擎未就绪） |
| 3 | `Load` | 词典文件装载失败 |
| 4 | `Internal` | 未预期的失败，包括在边界捕获的异常 |
| 5 | `DictIncompatible` | 词典的 `min_library` 要求更新的库 |

- `Segment::failure_kind` 使用同一个 `Code` 域：成功转换的片段为 `Ok`，否则为失败码（目前库无法读取的片段为 `InvalidArgument`）。
- `ErrorHandling` (`core/Types.h`)：`Default = 0` 转换失败时保留原字符；`Drop = 1` 丢弃失败项（`cppp2_query_opts::on_error`：0 = Default，1 = Drop）。

### 风格与配置：Style、StyleDecl、MandarinStyle、CantoneseStyle、EngineConfig

- `Style` (`core/Types.h`) 是 `EngineConfig::style` 承载的风格值：`int alias = -1`，可从 `int`、`MandarinStyle`、`CantoneseStyle` 隐式构造。`Style{}`（`-1`）是「方言自己的默认」哨兵；显式值永远优先，包括显式 `0`（`NORMAL`）。
- `resolveStyle` (`core/Types.h`) 把哨兵解析为方言声明的默认（普通话 `TONE`、粤语 `TONE3`）；方言完全没声明风格时落回 `0`。
- `StyleDecl` (`core/Types.h`) 声明一种风格：规范小写、词间连字符的 `name`（如 `tone2`、`first-letter`），位于 `[0, ToneConverter::MAX_STYLE)` 的整数 `alias`，以及 `isDefault`。`findStyle(styles, name)` 按名查表，不存在返回 `nullptr`；`defaultStyleOf(styles)` 返回首个标为默认的别名，无则 `-1`。
- 方言的 `Dialect::styles` 是其受支持风格的唯一权威；`cppp2_style_list` 发布同样的 `name` / `alias` / `is_default` 数据，改字段名即改公开契约。

`MandarinStyle`（`core/Types.h`）——编号是本库自己的，不是 pypinyin 的 `Style` 编号：

| 值 | 名称 | 示例 |
|---|---|---|
| 0 | `NORMAL` | `zhong guo`（无音调） |
| 1 | `TONE`（默认） | `zhōng guó`（Unicode 声调符号） |
| 2 | `TONE2` | `zho1ng guo2`（元音后数字） |
| 3 | `FIRST_LETTER` | `z g`（首字母） |
| 4 | `BOPOMOFO` | `ㄓㄨㄥ ㄍㄨㄛˊ`（注音符号） |
| 5 | `INITIALS` | `zh g`（零声母音节为空串） |
| 6 | `FINALS` | `ong uo`（`gui`→`uei`、`yu`→`v`） |
| 7 | `FINALS_TONE3` | `ong1 uo2`（韵母 + 末尾声调数字） |
| 8 | `TONE3` | `zhong1 guo2`（音节后数字） |

`CantoneseStyle`（`core/Types.h`）：

| 值 | 名称 | 示例 |
|---|---|---|
| 0 | `NORMAL` | `zung gwok`（无音调） |
| 3 | `FIRST_LETTER` | `z g` |
| 8 | `TONE3`（默认） | `zung1 gwok3` |

- `EngineConfig` (`core/Types.h`) 字段与默认值：`Style style`（哨兵 `-1`）、`ErrorHandling onError = ErrorHandling::Default`、`bool includeCandidates = true`、`bool includeReading = false`、`bool vToU = false`、`bool markNeutralAs5 = false`。
- `vToU` 与 `markNeutralAs5` 受 `Dialect::supportsVToU` / `Dialect::supportsNeutralTone5` 掩蔽：方言不支持时该开关被忽略，而不是被重新解释。

### DisambiguationCallback

- `DisambiguationCallback` (`core/Types.h`) 是多音字消歧回调类型，是定义在版本命名空间内的类（不是 `std::function` 别名，所以另一代的回调是不同类型）。可调用形状为 `std::string(std::string_view text, std::size_t position, std::string_view hanzi, const std::vector<std::string> &candidates)`：返回要采用的读音，返回 `""` 表示保留引擎自己的选择。
- `position` 是该字符在 `text` 中的 UTF-8 **字节**偏移；`candidates` 按方言顺序给出，所有视图仅在本次调用期间有效。默认构造的回调表示「未安装」，布尔测试为假；lambda、函数指针或 `std::function` 均可构造。
- 用 `Engine::setDisambiguationCallback` 安装或移除（传 `{}` 即移除）。回调在调用线程运行且不序列化（§11）。

## 4. 引擎 API：取方言与查询

`cpp_pinyin::v2::Engine` (`core/Engine.h`) 是唯一的公开查询门面；准确声明与逐条说明以头文件为准。

- **按 id 打开。** `static Outcome<Engine> open(const Registry &registry, const std::filesystem::path &dictRoot, std::string_view dialectId)` 返回 `Outcome<Engine>`。未知 id → `Code::NotReady`；词典装载失败 → `Code::Load`；词典的 `dialect.json` 要求更新的 `min_library` → `Code::DictIncompatible`（该升级库，不是数据坏了）；`error().detail` 点明目录与文件。
- **按描述打开。** `Engine(const Dialect &dialect, const std::filesystem::path &dictDir)` 与 `Engine(const Dialect &dialect, const std::filesystem::path &dictDir, std::filesystem::path subdir)` 绕过注册表。它们没有 `Outcome` 可返回，所以不可用的引擎在 query/readings/toSimplified/load 等可失败调用时回 `Code::NotReady`，原因在 `detail`。`Engine` 只能移动；移出态引擎未就绪。
- **查询文本。** `Outcome<Result> query(std::string_view text, const EngineConfig &cfg = {}) const` 切分并转换文本。未就绪或移出态引擎回 `Code::NotReady`，绝不回空结果；单个片段的转换失败留在 `Segment::failure_kind`。
- **查询字符。** `Outcome<Result> query(const std::vector<std::string> &chars, const EngineConfig &cfg = {}) const` 把每个元素当作已切好的单个字符。两个重载的输入单位不同，所以 `query({"x"})` 在编译期**有意二义**；写成 `query("x")` 或 `query(std::vector<std::string>{"x"})`。
- **读音。** `Outcome<std::vector<std::string>> readings(std::string_view hanzi, const EngineConfig &cfg = {}) const` 按请求风格与选项返回该字的全部读音。空输入或非法 UTF-8 返回**成功的空 vector**；合法的 U+FFFD 原样回显；未就绪或移出态引擎回 `Code::NotReady`。
- **繁简转换。** `Outcome<std::string> toSimplified(std::string_view hanzi) const` 只转换首个字符（空输入是合法空串；未就绪 → `Code::NotReady`）。
- **多音谓词。** `bool isPolyphonic(std::string_view hanzi) const` 回答首字符是否被宽容的查询查找门标记为可能的词组起点（`builtinStart || userStart`；只看首字符，按原字符判断、不做繁简归一）。它不是精确的「开头有词组」判定，也不是读音数：单读音字也可能为 true，标记也可能没有对应词组。移出态引擎回 `false`。
- **装载。** `Outcome<void> loadUserDict(const std::filesystem::path &path, bool clear = true)` 与 `loadTraditionalDict(const std::filesystem::path &path, bool clear = true)` 在内置表之上装载；`clear=true` 替换之前装载的层，`clear=false` 合并。失败携带 `Code::NotReady` 或 `Code::Load`，并带库自己的 `detail`。
- **描述与回调。** `dialect()` 返回所使用的描述；`setDisambiguationCallback` 安装回调（§3）。两者的线程规则见 §11。
- **词典候选路径。** 自由函数 `std::string dictDirCandidate()` (`core/Engine.h`) 返回本次构建所装词典根的拷贝，由库自身模块位置推导。没有可用锚点（如静态构建）时为空串；它只是候选：`open` 仍要求词典根，库也不读取任何环境变量。

## 5. 方言描述与注册表（`Dialect` / `Registry`）

- `Dialect` (`ext/Dialect.h`) 是一个方言的惰性完整描述：`id`、`dictSubDir`（空表示用 `id`）、`tone`（按值持有的 `ToneConverter`；默认构造的转换器合法，所有读音原样通过）、`supportsVToU`、`supportsNeutralTone5`、`styles`（`std::vector<StyleDecl>`）、`toneSandhi`（`ToneSandhiPass`，默认 `None`）以及可选的 `postProcess`（`std::function<void(Result &)>`）。
- `Dialect` 不携带词典路径或已装载状态；词典根是 `Engine` 构造参数。它的默认风格是 `styles` 中 `isDefault` 的项；完全没有声明风格时解析为 `0`。
- `Dialect::postProcess` 只对返回 `Result` 的 `Engine::query` 运行，在调用线程原地执行且不序列化。
- `Registry` (`ext/Registry.h`) 是调用方持有的只读 id → 构造器表（`DialectCreator = std::function<std::shared_ptr<const Dialect>()>`）。其构造函数注册内置 `mandarin` 与 `cantonese`；不存在进程级注册表。
- `bool add(std::string id, DialectCreator creator, bool replace = false)` 在 id 已占用且 `replace` 为假时返回 `false`，在 `id` / `creator` 为空时也返回 `false`。
- `resolve(id)` 对未知 id 返回 `nullptr`；`ids()` 返回已注册 id，按字节序升序。
- 每次解析都会调用构造器并返回一份新的不可变描述；`Engine::open` 使用调用方传入的注册表。编写与注册方言见 [Custom Chinese Dialect](Custom%20Chinese%20Dialect.md)；`ToneConverter` 与内置转换器见 §6。

## 6. 声调转换器（`ToneConverter` / `ManTone` / `CanTone`）

- `ToneConverter` (`core/ToneConverter.h`) 是自定义方言继承的导出基类，`Dialect::tone` 按值保存它。公开面包括 `using ConvertFunc = std::u16string(const std::u16string &pinyin, bool v_to_u, bool neutral_tone_with_five);`、`using NormalizeFunc = std::u16string(const std::u16string &pinyin);`、`static constexpr int MAX_STYLE = 9`、`std::u16string convert(std::u16string str, int style, bool v_to_u = false, bool neutral_tone_with_five = false) const` 与 `std::u16string normalizeReading(const std::u16string &pinyin) const`。
- 子类填充受保护的 `m_converts` / `m_normalize` 槽位。未设置或超出 `[0, MAX_STYLE)` 的风格把输入原样返回；基类 `normalizeReading` 是恒等映射。`MAX_STYLE = 9` 表示一个方言最多声明九个风格槽。
- `NormalizeFunc` 有意是函数指针而非虚函数：引擎持有转换器的对象副本，值拷贝会切到基类子对象，虚函数会静默退回基类实现。
- `ManTone` (`dialects/ManTone.h`) 是内置普通话转换器，9 种风格，`using Style = MandarinStyle`。
- `CanTone` (`dialects/CanTone.h`) 是内置粤语转换器，3 种风格，`using Style = CantoneseStyle`。
- 两个内置类都已安装并属于冻结的公共名面，但受众是 `internal`：新代码应使用 `Engine` 或 `Dialect`，不要直接构造它们。

## 7. UTF 工具（`U16Str.h`）

`core/U16Str.h` 声明三个导出转换函数：

```cpp
std::string u16strToUtf8str(const char16_t &ch16);
std::string u16strToUtf8str(const std::u16string &u16);
std::u16string utf8strToU16str(const std::string &utf8);
```

`utf8strToU16str` 接受 1 到 4 字节 UTF-8，U+10000 及以上输出 UTF-16 代理对。非法 UTF-8 变成 U+FFFD，每个畸形码位恰好一个替换，从不抛异常。转换按设计是总函数：过去把异常当输入校验的调用方现在必须检查 U+FFFD。

## 8. 词典文件格式

每个语言目录（`mandarin/`、`cantonese/`）包含以下表。`dialect.json` 可声明 `min_library`；缺失 `min_library` 表示没有要求，要求的版本高于本库时 `open` 以 `Code::DictIncompatible` 失败（见 `src/dict/DictManifest.cpp`）。

| 文件 | 格式 | 用途 |
|---|---|---|
| `word.txt` | `字:拼音1,拼音2,...` | 单字拼音映射 |
| `phrases_map.txt` | `字:` | 标记多音字 |
| `phrases_dict.txt` | `词组:拼音1 拼音2 ...` | 多字词组消歧 |
| `user_dict.txt` | 同 `phrases_dict.txt` | 用户自定义词典 |
| `trans_word.txt` | `繁:简` | 繁简转换表 |

## 9. 普通话变调（`ToneSandhi.h`）

`core/ToneSandhi.h` 声明 `ToneSandhiPass`（`None`、`Mandarin`）、`ToneSandhiOptions` 与 `std::size_t applyMandarinToneSandhi(Result &result, const ToneSandhiOptions &options = {})`（返回被改写的行数）。

- 变调是可选的调用方后处理，绝不在 `query()` 内运行。它改写 `rendered`，并在 C++ 面把新声调写入 `Segment::reading.tone`（即使未请求结构化读音）。不改 `text`、`candidates`、`failure_kind`，也不改行数。
- `ToneSandhiOptions` (`core/ToneSandhi.h`) 有三个默认开启的开关：`thirdTone = true`（三声连读：除最后一个外都变二声）、`bu = true`（不 + 四声 → 二声）、`yi = true`（一 + 四声 → 二声；句末、数字前或后接「一」→ 一声；其余 → 四声）。
- 只有形如 `TONE3` / `FINALS_TONE3`（以声调数字结尾）的读音会被改写；其它风格原样返回。连读只发生在 `failure_kind == Ok` 的连续行内；失败行（标点、ASCII）是边界。
- `ToneSandhiPass` (`core/ToneSandhi.h`) 由 `Dialect::toneSandhi` 声明，默认 `None`；目前只有普通话声明 `Mandarin`，粤语保持 `None`。所以 `cppp2_apply_tone_sandhi(engine, result, opts, &changed)` 需要引擎：未声明变调的方言返回 `CPPP2_ERR_INVALID_ARG`，一行都不改，并在提供 `out_changed` 时写 `0`。将来新增方言的变调以新符号 `cppp2_apply_<dialect>_sandhi` 提供，绝不改现有签名。
- `applyMandarinToneSandhi` 仅适用于普通话结果：它接收的 `Result` 不带方言信息，直接应用普通话规则，调用方不得传入粤语或其它方言的结果。
- C++ 自由函数是单次原地改写：它没有私有词法基线，重复调用会把已改写的声调当成原调再处理。C 入口不同，其结果 owner 保留查询原始行：固定选项集重复调用幂等，`out_changed` 只统计本次新发布的改写，关闭或缩减规则不会撤销先前的输出。
- C 面该入口只刷新 `rendered`；`cppp2_syllable::tone` 保持词表原值，C 调用方从 `rendered` 读取新声调。`rendered` 归库所有：只读，不要自行改写或替换。
- 与 pypinyin 的 `tone_sandhi` 相比，本库按规则原文实现：pypinyin 的三声处理对 `老鼠` 不生效，且缺少「一 + 数字/一 → 一声」例外。

## 10. C ABI

`include/cpp-pinyin2/ext/c_api.h` 是 C 及其它非 C++ 宿主（含 Python 与 C# 绑定）的唯一入口：`extern "C"` 符号、不透明句柄 `cppp2_engine`、UTF-8 进出、库分配字符串由对应的 `cppp2_*_free` 释放。符号清单的唯一权威是 `tests/abi/expected_c_api_symbols.txt`；每个签名及每个入口读取哪些选项以头文件为准。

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

- **状态码。** 返回 `int32_t` 的入口使用 `CPPP2_OK = 0` 与 `CPPP2_ERR_INVALID_ARG = 1`、`CPPP2_ERR_NOT_READY = 2`、`CPPP2_ERR_LOAD = 3`、`CPPP2_ERR_INTERNAL = 4`、`CPPP2_ERR_DICT_INCOMPATIBLE = 5`；与 `Code` 数值同一域。`cppp2_code_text(code)` 返回永不需要释放的静态字符串。
- **返回形态。** 并非所有入口都返回状态：`cppp2_open` 返回句柄，数据访问函数返回指针，释放/生命周期入口返回 `void`。
- **错误通道与所有权。** `cppp2_open` 通过可选的 `cppp2_error *err` 报告失败，字段为 `code`、`reserved_0`、`detail`；只关心状态时 `err` 可传 NULL。`detail` 是调用方持有的新分配字符串，用 `cppp2_string_free` 释放；成功或只能给出分类时 `detail` 为 NULL。`cppp2_load_user_dict` 与 `cppp2_load_traditional_dict` 是旧的无错误详情入口；`cppp2_load_user_dict_ex` 与 `cppp2_load_traditional_dict_ex` 同时填写 `cppp2_error`。异常不跨越边界。
- **发现与转换入口。** `cppp2_dialect_ids` 与 `cppp2_style_list` 暴露已注册方言和引擎自己的风格表。`cppp2_query`、`cppp2_readings`、`cppp2_render_syllable` 接收 `const cppp2_query_opts *`，NULL 表示默认值，调用方持有的结构可用 `cppp2_query_opts_init` 初始化。`cppp2_tone_convert` 接收显式的 `int32_t style` 和一条存储形态的读音，不接收选项结构。`cppp2_to_simplified` 与 `cppp2_is_polyphonic` 只检查首字符。
- **结果模型。** `cppp2_result` 是快照，`cppp2_destroy(h)` 之后仍有效，用 `cppp2_result_free` 释放。`cppp2_syllable` 是一条结构化读音（`initial`、`fin`、`spelling`、`tone`、`tone_kind`、`source`、`reserved_0`）；`cppp2_segment` 暴露 `text`、`rendered`、`failure_kind`、可选的 `syllables` 与 `candidates`，以及 `reserved_0`。词典装载会修改句柄，不得与读取重叠（§11）；`cppp2_apply_tone_sandhi` 需要引擎，语义见 §9。
- **版本。** `cppp2_version()` 返回包版本（根 `CMakeLists.txt` 的 `project(... VERSION)`）；它不是 ABI 版本，C++ 面有意不提供版本访问函数。
- **词典位置。** `cppp2_dict_dir_candidate()` 返回静态字符串，由库自身模块目录推导（`<模块目录>/../<datadir>/cpp-pinyin2/dict`）；本次构建没有锚点（如静态构建）时为 NULL。它不是默认路径（`cppp2_open` 仍要求 `dict_dir`）、不读环境变量、也不做正确性校验。C++ 对应函数 `cpp_pinyin::v2::dictDirCandidate()` 返回拷贝，无锚点时为空串。
- **选项结构。** `cppp2_query_opts` 与 `cppp2_tone_sandhi_opts` 是调用方持有的选项结构，首字段为 `struct_size`；只读写该大小覆盖的字段，`0` 表示「本头文件的完整结构」，NULL 表示默认值。新选项只追加在完整旧 `sizeof` 之后，绝不进入旧声明的尾部 padding；`reserved_*` 字段先占用 padding，不是选项。
- **输出结构。** `cppp2_result`、`cppp2_segment`、`cppp2_syllable`、`cppp2_style`、`cppp2_error` 不带 `struct_size`，在 2.x 内永不增删、重排或改变大小；它们的 `reserved_*` 字段永不作为选项，也永不复用。
- **冻结符号与语义。** C ABI 自 2.0 首个正式发布（`v2.0.0` 标签；见 `tests/abi/compat/v2_0_0/`）起就是已发布契约。2.x 内已有符号名、签名与语义冻结，只能追加新符号。C++ 承诺源代码兼容，不承诺二进制兼容：升级时须用新头文件重新编译 C++ 消费者。规范契约见 [CONTRACT.md](CONTRACT.md) §1，跨代政策见 [STABILITY.md](STABILITY.md) §4.5。 <!-- doc-claims: historical -->

## 11. 线程、回调与绑定

- 构造完成后，同一 `Engine` 上的并发只读调用（`query`、`readings`、`toSimplified`、`isPolyphonic`）是安全的。
- 修改调用 `loadUserDict` / `loadTraditionalDict`（及 C、Python、C# 的对应入口）与 `setDisambiguationCallback` 会触碰读者读取的状态，**不得与另一线程的读取重叠**；在构造阶段完成装载是推荐做法。
- 回调（`DisambiguationCallback` 与 `Dialect::postProcess`）在**调用线程**原地运行，且**不序列化**：共享同一引擎的两个并发查询可能同时处于回调内。
- 因此跨线程共享的回调自身必须线程安全，且不得捕获并发查询会共同修改的可变状态。
- **Python 绑定。** Python 包是基于 C ABI 的 ctypes 绑定，不是第二套实现；每个 `Engine` 拥有一个原生句柄，并以每引擎 lease 统计在途原生调用。
- `close()` 会等待这些调用结束后才销毁句柄（且幂等）；关闭后查询/装载调用抛消息含 `"closed"` 的 `ValueError`；再次 `close()` 是无操作。同一引擎的读方法可并发；装载不得与读取重叠。
