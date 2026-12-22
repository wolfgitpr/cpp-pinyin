# 新语种拓展 playbook（可执行流程，**本仓只做中粤**）

> 本文是**流程与验收口径**，不是语种方案。本仓只发 `{mandarin, cantonese}`；新语种一律留在词典仓库 `pinyin-makedict`，且必须标明「实验版」。本文只回答"怎么把一个新语种从数据做到可报的准确率"。
> 文中路径按名字引用；行号会漂，引用前以当前树为准。未验证项不当现行结论。

## 0. 一句话流程

```
pinyin-makedict 产出 out/dict/<lang>/  ──►  cpp 侧【只读】指向该目录做评估  ──►  报 EXACT/SYLLABLE + 绝对数
        （唯一允许增语种的地方）                 （树外接入，不改本仓数据面）            （两套设置并列，见 §4）
```

## 1. 边界（硬规范，已被门禁强制）

1. **本仓只留中粤**：由门禁机械保证（`tests/data/dialect_set/`、`tools/check_bindings.py`、`python/tools/build_native.py` 的 `DIALECTS` 白名单）。
2. **新语种只在 `pinyin-makedict` 落地**并标明「实验版」；可用性、许可以及准确率数字只在那里记录（`docs/DIALECT_EXTENSION_RECORD.md`）。
3. **本仓不得出现其他语种的语料、词表、清单、统计或达标数字**；只保留方法与决策（本 playbook），且必须写明非规范、不代表本仓支持该语种。

| 事实 | 证据 |
|---|---|
| 新语种留在词典仓库，与本仓无写入关系 | `docs/DECISIONS.md` §2.1 D3 |
| 本仓目录集合恰好是 `{mandarin, cantonese}` | `tests/data/dialect_set/expected_dialects.txt`（两行） |
| 第一道门禁：目录名与运行时注册 id 双腿严格相等 | `tests/data/dialect_set/check_dialect_set.cmake`（含"多一个目录必红"的自证，合成 `synth/extra/teochew`）；接线 `tests/CMakeLists.txt` 的 `DialectSetGate` + `DialectSetGateSelfTest` |
| 第二道门禁：绑定侧白名单 | `tools/check_bindings.py` 的 `check_dialect_surface`，白名单权威 `python/tools/build_native.py` 的 `DIALECTS = ("mandarin", "cantonese")` |
| 第三方方言目录不得放进 `data/dialects/` | `DialectSetGate` 必红；门禁报错原文：`A third language must stay in the dictionary repository; adding it here needs an explicit decision` |

**⇒ 往 `data/dialects/` 加目录必红；把方言编进库或 `CApiSmoke` 也会让第二腿红。**

## 2. 新语种要产什么（数据契约）

目录形如 `data/dialects/<id>/`（树外评估可任意路径，`dictRoot` 由调用方给）；生成器产物在词典仓 `out/dict/<lang>/`。

| 文件 | 必需 | 说明 |
|---|---|---|
| `word.txt` | ✅ | 单字表，键是**单个 UTF-16 码元**；样例 `日:rì` |
| `phrases_dict.txt` | ✅ | 词组读音；样例 `一下儿:yī,xià,er` |
| `phrases_map.txt` | ✅ | 滑动窗口的闸门位图；样例 `下:234` |
| `trans_word.txt` | ✅ | **繁→简**单字映射；样例 `魚:鱼` |
| `user_dict.txt` | 可选 | 允许为空（粤语实测 0 字节）；**生成器不产出**，由本仓人工维护；走可选加载 `loadAdditionalDict` |
| `dialect.json` | 打包/门禁用 | 不是数据表，但引擎 `checkDictManifest` 会读 `min_library` 并决定是否 `DictIncompatible`；声明 `required_tables`/`optional_tables`/`assets`，由 `tools/check_bindings.py` 的 dialect-surface 检查核对 |
| `License.txt` | 建议 | 许可随数据走；`dialect.json` 把它列为 `assets`，也是本仓人工维护、生成器不产出 |

- **装载名单唯一权威**：`src/EngineImpl.cpp` 的四张表，按 `phrases_map` → `phrases_dict` → `word` → `trans_word` 顺序。
- **行语法**：`src/dict/DictUtil.cpp` 的 `splitLine` 去首尾空白后在 trim 区间找第一个分隔符。
  - 空行不是数据（可存在）。
  - **无分隔符或空键的非空行不再被静默丢弃**：计入 `skippedNonBlank`，使**整张表**装载失败。
  - 分隔符默认 `sep1=':'`、`sep2=','`（`src/dict/DictUtil.h`）。
- **错误语义（现行 `Outcome` / `Error`）**：
  - 公开加载入口返回 `Outcome<void>`；失败时 `error()` 给出 `Error{code, detail}`，`detail` 点名出错文件。
  - `Engine::open` 失败同样返回 `Outcome` 的 `Error`，不会发布 not-ready 句柄；C ABI 对应 `cppp2_error{code, detail}`。
  - `isReady()` / `lastError()` 已删除，不要再写。
  - **用户词典例外**：`user_dict.txt` 走 `loadAdditionalDict`，其内容级零校验，坏行既不计数也不报行号；文件打不开时经 `loadUserDict` 的 `Outcome<void>` 报错。
- **归一化函数必传**：`normalizeReading` 是 `MANDATORY`；新语种必须自带归一化，不能继承普通话的函数（曾把粤语 `jyut6` 静默改写成 `jyu6t6`）。
- **单张表一条 entry 都没有 = 装载失败**——空表不是"合法的空方言"。

## 3. 接入方式

### 3.1 树外接入（本仓路线的**唯一**形态，评估就用这个）

- 现行入口是 `cpp_pinyin::v2::Engine` 与 `Registry`。
- `Dialect`（`include/cpp-pinyin2/ext/Dialect.h`）是描述方言的聚合类型，字段与语义以该头为准：`id`、`dictSubDir`、`tone`、`styles`、能力开关（`supportsVToU` / `supportsNeutralTone5`）、`toneSandhi`、`postProcess`。
- `Dialect` 不携带词典路径、不携带已加载状态；`resolve` 失败**不得**回落普通话。
- 直接构造：`Engine(dialect, dictRoot)`。
- 按 id 解析：调用方自持注册表 `cpp_pinyin::v2::Registry registry;`（构造即含两个内置方言）→ `registry.add(id, creator)`（creator 类型 `DialectCreator`）→ `Engine::open(registry, dictRoot, id)`；示例见 `include/cpp-pinyin2/core/Engine.h` 的 `open` 注释。
- **没有自注册宏，也没有进程级注册表**；`postProcess` 的消歧窗口冻结，不要在 `postProcess` 里重造引擎。
- **C ABI 没有注册入口**（`include/cpp-pinyin2/ext/c_api.h` 末段 `DELIBERATELY NOT HERE`）：C 无法构造 `ToneConverter`，C#/Python 壳只能使用内置方言（或 C++ 宿主交出句柄前已注册的方言）。要发布新方言走 C++ 插件路径：`docs/Custom Chinese Dialect.md`。

### 3.2 树内收编（**不在本仓路线内**）

真要做必须同步改四处：`tests/data/dialect_set/expected_dialects.txt`、`python/tools/build_native.py` 的 `DIALECTS`、`src/Engine.cpp` 的内置注册、`data/dialects/<id>/`。门禁要求这是**显式决定**，不是顺手加目录；**用户口径：不做。**

## 4. 验收口径（本文核心）

**门槛：≥3000 个整句字位、字级对齐的金标。单位是整句，单字测试集一律不看。**

1. **指标锁定**：`POLYPHONE` = 引擎 `readings()` 报出 >1 个读音的字；`EXACT` = 引擎读音等于金标任一项；`SYLLABLE` = 去掉末尾声调数字/变音符后相等。**中粤分开、永不合并；两个强度都要报；必须同时报绝对数**（防止"分母缩水而百分比上升"）。

2. **循环验证禁令**：词典与测试集**不得建自同一批语料**。同源构造的 100% 什么也不证明，只说明格式能往返；每个数字都要能回答"循环验证还是留出测试"。

3. **换算规则必须公开**：语料与词典若属两套正字法，只允许用**已公开发布**的对照规则转换；**禁止从被测语料里学对应关系**（"对应关系越加越多本身就是危险信号"）。

4. **两种设置并列报出**：字形一致口径与"承认方言字对应"口径**都要报**，并写清差异来源。

5. **达标线逐语种单独定**：不设全局固定阈值；首次报数逐例给定，写清**分母与依据**；若存在**算术上限**必须给出证明。具体语种数值只在词典仓记录，本仓不复述。

6. **盲测下限对照**：低于"随机选一读"的下限时**不得报为准确率**——那说明表与语料不适配，而不是"引擎差"。

## 5. 与 `pinyin-makedict` 的联动（已实测机制）

1. **先立基线**：原始生成器必须能**逐字节复现**冻结的短语表（`phrases_dict.txt` 完全一致），再动任何东西。
2. **短语表会爆炸**：改动默认首位会翻转 `clip_long_phrase()` 的冗余判定（用 `default_pinyin[text][0]` 比较），实测曾把 `phrases_dict.txt` 从 6,026 行撑到 93,066 行（15 倍），且新增 87,040 条中 85,380 条不含被改字 ⇒ 传播路径**尚未查明**，不要猜。
3. **规避法（已验证）**：`word.txt` 用生成器产出，**其余词典文件用冻结版**；评分与手工补丁逐项一致。把两张表一起重新生成的分数不可归因，不要引用。
4. **规范化自己定义**：`tone_to_tone3` 对中性调不收敛，`tone3_to_tone` 不幂等（`me` → `me,me`）；生成器侧用 `canon_reading()` 并显式验证幂等。
5. **版本钉死**：`pypinyin==0.54.0`。0.55.0 的差异是已记录的 5 个字 + `U+9FA6..9FFF` 新增 23 行；要与冻结表逐字节一致必须装回 0.54.0。
6. **两仓数据契约（可执行判据）**：
   - 生成器（`mandarin.py` / `cantonese.py`）只写 `word.txt` / `phrases_dict.txt` / `phrases_map.txt` / `trans_word.txt` 四张表到 `out/dict/<lang>/`。
   - `user_dict.txt` / `License.txt` / `dialect.json` 由本仓人工维护，生成器不产出。

   | `data/dialects/<id>/` 里的文件 | 来源 | 证据 |
   |---|---|---|
   | `word.txt` / `phrases_dict.txt` / `phrases_map.txt` / `trans_word.txt` | makedict 生成 | 两个生成器逐个 `open(f"{self.out_path}/…", "w")`；`out/dict/mandarin` 实测四表齐备 |
   | `user_dict.txt` | 本仓人工维护 | 生成器全文无写入点；允许为空 |
   | `License.txt` | 本仓人工维护 | `dialect.json` 将其列为 `assets` 而非 `required_tables` |
   | `dialect.json` | 本仓维护的清单 | 声明 `required_tables`/`optional_tables`/`assets`，由 `tools/check_bindings.py` 的 dialect-surface 检查核对 |

   - 判据 ① `DialectSetGate`：`data/dialects/` 目录集合 == 运行期注册表 == `tests/data/dialect_set/expected_dialects.txt`（两腿，自证多/少一个目录必须红）。
   - 判据 ② `tools/check_bindings.py` 的 dialect 检查：每份 `dialect.json` 与目录内容一致，表名与 loader 实际读的名字一致。
   - 判据 ③ `BindingGates` 与 `LayerIncludes` 把 ①② 拉进本机门禁（`ctest -LE slow`）。
   - **两仓对照只有一处权威**：词典仓 `tools/check_drift.ps1`（逐字节，`-CppPinyinRoot` 指向本仓），方言集合从两棵树的目录与 `dialect.json` 派生。本仓不自带第二份近似检查；不要用"删行"凑消费者可见的读数。
7. **在词典仓新增一个语种（可执行步骤）**：
   - 入口是每语种一个脚本：`python mandarin.py` / `python cantonese.py`，须在该仓根目录跑，模块级执行。
   - 数据落点 `data/<lang>_sanitized.txt`（`词\t读音`）；无 G2P 库时再给 `data/<lang>_origin_vocab.txt`（`字#r1|r2`）。
   - 建空 `data/<lang>_overrides.py`；写 `<lang>.py` 子类实现 `load_dict` / `fill_unicode_pinyin` / `make_dict`。
   - 非普通话音位用构造参数 `MakeDict(..., preserve_e_hat=True)`（模块级全局 `common.PRESERVE_E_HAT` 已删除）。
   - `tools/check_drift.ps1` 不需改（从目录名派生方言集合）⇒ **不改本仓**。
   - 完整粤语生成还依赖该仓 `rime-cantonese-upstream` 子模块，未初始化时无法全量产出。`.cpdict` 虽可由生成器产出，本仓加载器不读二进制词典，评估只走文本表。

## 6. 其他语种去哪里看

本仓只做中粤。其他语种的可用性、许可红线、成熟度、准确率与结案结论只由词典仓 `docs/DIALECT_EXTENSION_RECORD.md` 一处说了算；本文件只保留方法与判据，不复述台账数字。

## 7. 四套构建配置的注册用例数与指纹

同一份源码在不同配置下注册**不同**的 CTest 条目，"多少个用例"必须带配置说。下表由 `tools/check_doc_claims.py` 的 `measured_fingerprint()` 实测：条目名排序后取 `sha256` 前 16 位（**计数相同不等于集合相同**）。

| 配置 | 注册用例 | `-LE slow` | 条目集合指纹 |
|---|---|---|---|
| 默认 | **52** | **48** | `cece9717ce6f9955` |
| + `-DCPP_PINYIN2_BUILD_EXAMPLES=ON` | **53** | **49** | `ca5a6ae8e8f6db98` |
| + `-DBUILD_SHARED_LIBS=OFF` | **51** | **47** | `9c58112735833131` |
| + 两者同时 | **52** | **48** | `e1c867d7057b764a` |

**复核说明**：`tools/check_doc_claims.py` 的 `check_config_fingerprints` 重算每一行并与表比对，读四个固定目录：`.tmp/mk-default`（默认：Release / Ninja / 共享 / tests ON / examples OFF）、`.tmp/mk-examples`（+ examples）、`.tmp/mk-static`（+ 静态，`BUILD_SHARED_LIBS=OFF`）、`.tmp/mk-min`（两者同时；名字是历史遗留，即"静态 + examples"）。某目录不存在时该行报 *unverified*（不是通过）；四棵齐备且实测一致才全绿。文档里单独出现的用例数一律指默认配置；`tools/check_doc_claims.py` 以 `.tmp/mk-default` 为规范配置（`CPP_PINYIN2_CANONICAL_BUILD` 可覆盖），被测配置另由 `--ctest-inventory` 传入。`tools/check_gate_inventory.py` 独立重述必注册条目与标签规则并自检，仓库存在 `.tmp/mk-default-inventory.json` 时还会与真实清单交叉核对（用法见其 `--help`）。本机不可验 `-DCPP_PINYIN2_SANITIZE=ON`（MinGW 无 sanitizer 运行库、Windows clang 缺 `stl_asan.lib`，属 Linux CI 路径）；探针必须实例化 STL 类型（如 `std::string`），否则 Windows clang 配置期误过、链接期才炸。

### 7.1 按标签选跑（2026-12-23 默认配置实测分布）

标签由注册表自动发现，不是硬编码。默认配置当前实测分布：

- `abi` 10 条
- `docs` 11 条
- `corpus` 7 条
- `generation` 5 条
- `slow` 4 条
- `install` 3 条
- `dialect` 2 条
- `registry` 2 条
- `thread` 2 条
- `ac3` 1 条
- `ac4` 1 条
- `doc` 1 条

`slow` 只报告不重跑（全量清单已经跑过）。

### 7.2 五条 generation 门禁

默认配置与三套变体都注册这五条（`tests/CMakeLists.txt` 的 `foreach` 内），守"名字与记号在换代时一起变"：

- `GenerationGate_check_version_tokens` → `tools/check_version_tokens.py`
- `GenerationGate_check_public_names` → `tools/check_public_names.py`
- `GenerationGate_check_root_names` → `tools/check_root_names.py`
- `GenerationGate_check_generation_compat` → `tools/check_generation_compat.py`
- `GenerationGate_check_doc_code_tokens` → `tools/check_doc_code_tokens.py`

跨语言夹具的取值范围另由 `tools/check_conformance_provenance.py` 守。

## 新增方言时"必须改的第二处"

除 `data/dialects/<id>/` 与 `dialect.json` 外，代码里可能有**隐式清单**，漏改不会报错而是**静默变窄**。本仓实测一处：`dialect.json` 的 `required_tables` 与 `MANIFEST.sha256` 各自列一遍表名，两份权威可静默漂移；现在由词典仓 `check_drift.ps1` 逐字节比对、本仓 `DialectSetGate` 比方言集合。

**两条规矩**：能从树或 manifest 派生的一律**派生**；不能派生的（如写进 header 的槽位号）必须**响亮自检**（点名 + 非零退出）。完整版（三条规矩、判断标准、词典仓两处同类坑）见词典仓 `TOOLING.md` §7，本页不复述。
