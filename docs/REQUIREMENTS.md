# cpp-pinyin2 需求契约（跨轮硬约束）

> **定位**：只收敛**至今仍然生效**的硬约束，供新会话直接引用；已经失效的历史条目、过程记录与旧台账不再收进本文件。
> **数字/阈值/协议只允许一处权威**：权威不在本文件时不复写具体值，只写指针。文中 `<scratch>/...`、带 `.tmp` 前缀的路径或「本地留档（未入库）：...」均指开发期本机临时产物，不随库分发、不在仓库；随库分发内容以 `docs/` 与 `conformance/` 为准。

| 主题 | 权威 |
|---|---|
| 性能数字、测量协议、否决向量 | `docs/PERFORMANCE.md` |
| 现行决策登记与裁定（唯一决策登记） | `docs/DECISIONS.md` §1 / §2.1 / §3 |
| 验收线 AC-1..5 / AC-9（AC-6..8 在本仓没有任何记录；AC-10 见 `docs/NEW_DIALECT_PLAYBOOK.md` §5） | `docs/DECISIONS.md` |
| 测试集清单、判据、门禁与配置矩阵 | `docs/STABILITY.md` §0、`docs/NEW_DIALECT_PLAYBOOK.md` |
| 跨代兼容政策 R1–R16（唯一权威；用户向摘要见 `docs/CONTRACT.md` §1） | `docs/STABILITY.md` §4.5 |
| 未实现的功能需求（待排期）/ 明确不做 | `docs/DECISIONS.md` §8 |

## 0. 一句话

零外部依赖的 C++17 中文/粤语 G2P 库；多音字消歧靠**冻结的四方向滑动窗口算法**；所有重构必须过**等价性门禁**；所有优化必须过 **P1–P6**；准确率不得退步。

## 1. 算法不可变契约（FR-1，最高优先级）

多音字消歧的四方向滑动窗口**冻结**：任何改动必须先当作 bug 怀疑，而不是“新设计”。权威位置以符号名为准（下同）。

| 契约 | 内容 |
|---|---|
| **K1** 分词 | ASCII 字母连续串合并为一 token；假名 1–2 字符（后接“小假名”取 2）；其余非空白字符各成一 token；**空白被跳过**（实现认 ASCII 空格 + C0 控制字符 + Unicode Zs；公开谓词 `isSpace` 只认 U+0020）。实现：`EngineImpl::splitInput()`。 |
| **K2** 汉字定位与繁简 | 仅当 token 首字符**繁简转换后**能在 `word.txt` 查到读音，才进入“待注音”序列。实现：`EngineImpl::assemble()` 的 token 循环。 |
| **K3** 单字读音 | 取 `word.txt` 中**顺序第 0 个**为默认读音（无频率/权重）；候选去重保首次出现顺序；查不到则 `failure_kind != Ok`、`rendered == text`。实现：`EngineImpl::applyTone()`、`EngineImpl::defaultReadings()`。 |
| **K4** 多音字判定（宽词首查找闸门） | `isPolyphonic` 回答查询窗口的**宽松词首查找闸门**是否标记首字符：内置 `phrases_map.txt` 起点位图 OR 用户短语键起点位图。它**不是** `word.txt` 的读音数判定，也**不严格等于**“存在以该字开头的词组”（如 `银` 开 `银行` 但闸门为 false，`行` 为 true），且不做繁简归一（`發` false、`发` true）。回归见 `tests/cpp/test_engine_dialect.cpp` 的 n15 用例。 |
| **K5** 四方向滑动窗口 | 长度 4→2 递减；每轮依次试 ①②③④；任一命中即**停止整个窗口搜索**；命中后**覆盖** `offset..offset+len-1`（允许覆盖先前结论，**不得顺手修正**）。实现：`EngineImpl::queryRawInto()`、`EngineImpl::emitPhrase()`。 |
| **K6** 用户词典 | 用户词典优先级最高，命中即用；`clear=true` 先清空再加载；`loadUserDict(path, false)` 叠加时不得丢掉内置词组。实现：`EngineImpl::loadUserDict()` / `loadUserDictLayer()` / `replacePhrases()`、`detail::rebuildPhrases()`、`DictUtil::loadAdditionalDict()`。 |
| **K7** 样式转换 | 与 pypinyin 的 tone/tone2/tone3/bopomofo/first_letter 规则对齐。实现：`src/toneUtil/ManTone.cpp`、`src/toneUtil/CanTone.cpp`。 |
| **K8** 结果装配 | 输出项数 == 分词 token 数；无读音项保留原文并标 `failure_kind != Ok`。实现：`EngineImpl::assemble()`。 |
| **K9** 候选契约 | `candidates` = **该字自身**的全部读音（词典行序、转换后去重保首次）；词组/用户词典命中行的 `rendered` 可 ≠ `candidates[0]`、甚至不在其中；`includeCandidates=false` 清空**汉字行**，失败行恒为 `{character}`。实测钉住：`tests/cpp/test_candidates.cpp`。 |

### 1.1 K5 四方向守卫

四个方向 ① `rel=0` ② `rel=-1` ③ `rel=1-length` ④ `rel=2-length` 共用同一条统一守卫 `start >= 0 && start + length <= chars.size()`（`start = cursor + rel`），`PhraseGate` / `queryRawInto()` 中长度 4→2 × 四方向顺序不变，语义逐字未变。不得把任一方向“顺手收紧”到会拒绝合法读取的形式（尤其 ② 的句末两字词组匹配依赖 `chars[n-1]` 的合法读取）；任何守卫改动都必须重跑 full dump 等价门禁。

### 1.2 K9 候选语义

- **I1** 非失败行 `candidates == readings(text, cfg)`：契约，测试逐行回归。
- **I2** `rendered ∉ candidates` 是分层词典的固有结果：词组表/用户词典可收录字表没有的读音（如 `汤汤:shang1`）。
- **I3** `rendered != candidates[0]` 同为词组命中行的固有结果，与 pypinyin 的 phrase-dict-overrides-heteronym 语义一致。
- **I4** 失败行候选在 `includeCandidates=false` 下仍为 `{text}`：**有意保留**；仅当 dump 工具改为按 `includeCandidates` 打印或整体重冻时才可重议。I1–I3 是契约，任何改动先当 bug 怀疑。

## 2. 准确率约束（FR-2）

### 2.1 冻结数字与权威（**逐字不得退步**）

四条准确率基线的权威是 `docs/PERFORMANCE.md` §2.3，判据是四条数字逐字不变：

| 数据集 | 准确率 | 错/总 |
|---|---|---|
| 普通话 `cpp_dataset.txt` | **90.80%** | 7282 / 79117 |
| 普通话 `op_lab.txt` | **99.95%** | 104 / 192693 |
| 粤语 `jyutping_test.txt` | **94.94%** | 4725 / 93451 |
| 粤语无调 `jyutping_untone_test.txt` | **98.11%** | 1763 / 93451 |

另有一套**逐位置严格、双轮独立复核**的金标集 `tests/data/verified/`。每行状态与判据的**唯一冻结权威**是 `tests/cpp/test_accuracy_v2.cpp` 的 `kFrozen[]`，由测试实时判定；文档不得复制旧表或据其推算。`ENGINE_BUG` 是语料状态列的计数，`pass` 是运行时对引擎的实时判定，两者来自不同时刻/判据，不能互相推算。每条数字逐项精确冻结（不是阈值），改动只能朝“修好了”的方向并同步重新冻结；每次构建打印 `ENGINE_BUG/EXCLUDED` 明细，这两项只许减少（D16）。

**运行门禁**：测试/工具由 `-DCPP_PINYIN2_BUILD_TESTS=ON` 控制（默认 OFF，默认只构建库）；开启后 `ctest --test-dir <build> -j <n> --output-on-failure` 必须全绿。`CppPinyinTests` 的 CTest 条目带 `~[corpus]` 过滤；语料由 `CorpusAccuracy` 与 `CorpusGate_*`（`-L corpus`）负责。其余装置：`DumpEquivalence`（逐字节摘要权威为 `tools/CMakeLists.txt` 的 `CPP_PINYIN2_FROZEN_DUMP_SHA256` / `_ENTRIES` / `_BYTES`）、`LoadCheck` 及正/负自检（min-of-5 对阈值）、`BenchmarkSmoke`（只验证跑通，不断言时间）、`HeaderSelfCheck`（逐头编译自包含，含负例）、`CApiSmoke`、`AbiV2Compat`、`AbiV2Consumer`、`ThreadSafety`、`InstanceIsolation`。用例计数、标签与配置矩阵以 `docs/STABILITY.md` §0 与 `docs/NEW_DIALECT_PLAYBOOK.md` 为准。

### 2.2 等价性门禁（P1）

任何改动必须满足其一：**强等价** —— 全语料输出**逐字节相同**；或**弱等价**（允许极少数差异时）—— 四条准确率数字**逐字未变** + 逐句差异**逐条给出并定性**。逐字节等价由 `DumpEquivalence` 或 `tools/dump_equivalence.cpp` 负责。

### 2.3 判分口径（金标集，逐位置严格）

- `tests/data/verified/*.txt` 每行 4 个 TAB 字段（句子 / 逐位置期望 / 状态 / 备注）；`tests/cpp/test_accuracy_v2.cpp` **逐位置严格比较**，`a/b` 按备选展开。粤语同样逐位置严格（旧宽松判据已退役）。
- 位置数不一致的行**不许**比较到 `min()` 就停，必须 `REQUIRE(status == "EXCLUDED")`。
- **缺失即 FAIL**（不是 WARN+return）：引擎对某汉字没有读音而回显原字符时该位置判错；只有标点/拉丁/数字等引擎本来原样透传的字符才按相等比较。
- 每条数字逐项精确冻结（`kFrozen[]`），只能朝修好方向并同步重新冻结。

## 3. 性能约束（FR-3）

### 3.1 测量协议 P1–P6（**不得绕过**）

| 阶段 | 要求 |
|---|---|
| **P1** | 等价性门禁：两侧准确率**逐字相同**（否则工作量不同，计时作废） |
| **P2** | 逐样本交错测量（A/B 奇偶轮换，消解漂移） |
| **P3** | **min 判优**（不是中位数） |
| **P4** | **≥7 轮** |
| **P5** | 收益 **≥1.10** 才接受 |
| **P6** | **独占机器**：A/B 期间不得并行跑构建/门禁/其他压测 |

**工具自证**：任何测量工具改动后必须做**零效应对照**（A=B 同一二进制）。单次读数不可用；判优时必须同时给出当次零效应对照的读数，否则无法判断收益是否超过本底。权威原文、噪声地板与全部读数见 `docs/PERFORMANCE.md`（§1、§2.0）。

### 3.2 禁止的测量方式

- ❌ 引用测试内打印的吞吐（`fmtRate` 仅 2 位有效数字）。
- ❌ 单次读数、中位数判优。
- ❌ 只报一侧：内置门禁与真实数据**必须双侧报数**，只说一侧会掩盖另一侧退步。
- ❌ 用 `-O2` 测量：库口径是 **`-O3 -DNDEBUG -std=gnu++17`**。

### 3.3 优化准入与丢弃规则

- **收益 <10% 一律丢弃**，并在代码/文档留「**已试过、无效、勿重试**」注释（含读数）（D7）。
- **先量基线收益再动手**：确认代码真在热路径被调用，并实测前后耗时；禁止凭代码气味推断。
- **单点增行 ≤15 行**；最小改动优先，不堆层次。
- **与编译器常见优化/标准库不得相抵触**。

### 3.4 已否决向量（**勿重试**）

已否决、已撤销或方向已关闭的向量（含 SIMD 向量化、`toneToTone3` 删 `reserve`、`convert` 改 `const&`、按窗口起点剪枝 lookback、词组表换容器、删结构性死格、`-flto`、单遍融合转换等）及其读数、重试门槛、失效条件**一律以 `docs/PERFORMANCE.md` 的最新裁定为准**，本文件不复抄。

## 4. 行为与接口约束（FR-4）

| 编号 | 约束 | 依据 |
|---|---|---|
| FR-4.1 | **跨平台**：x86-64 基线 SSE2；ARM 需回退。若用 SIMD 必须**运行时探测 + 纯标量回退** | `docs/DECISIONS.md`（D14） |
| FR-4.2 | **不引入外部依赖**（新库/新工具），除非用户明确同意 | 工作区协议 |
| FR-4.3 | **破坏接口只在大版本发生**；2.x 内 C ABI 只追加符号、`*_opts` 只按 `struct_size` 增长、输出结构冻结；C++ 保证源代码兼容与迁移路径，不承诺二进制兼容 | `docs/CONTRACT.md` §1、`docs/DECISIONS.md`（D8） |
| FR-4.4 | **抛弃全部技术债/架构债**——不留过渡层 | `docs/DECISIONS.md`（D17） |
| FR-4.5 | 词典路径**只作为构造参数**，类型层面钉死，不依赖全局可变状态 | `docs/DECISIONS.md`（D12） |
| FR-4.6 | `isHanzi` 范围：`[0x3400,0x4DBF]` + `[0x4E00,0x9FFF]` + `[0xF900,0xFAFF]`（排除 U+4DC0–U+4DFF 非表意符号；引擎不依赖该谓词决定分支，它只服务公开 API） | D6 修正；实现 `src/G2pglobal.cpp` |

### 4.1 实例级并发边界（活约束）

一个已构造实例上**只读并发**（`query` / `readings` / `toSimplified` / `isPolyphonic`）安全且无锁；`loadUserDict` / `loadTraditionalDict` / `setDisambiguationCallback` 会改读者正在读的表，**不得与另一线程的读重叠**（数据竞争，实测可损坏堆）。回调在调用线程执行且不序列化。新 Python 句柄 lease 只让 `close()` 等待在途调用结束后再销毁，不放宽写读重叠禁令。完整规范见 `docs/CONTRACT.md` §4 与 `include/cpp-pinyin2/core/Engine.h` 的 THREADS 注释。

### 4.2 v2.4 接口扩展（仍生效）

- `MandarinStyle::INITIALS=5` / `FINALS=6` / `FINALS_TONE3=7` 为本库自有编号（**与 pypinyin 的 `Style` 数值不同**）；`ManTone::toneToInitials/toneToFinals/toneToFinals3` 提供对应转换；`Result::operator[]/at` 非 const 版本可写 `Syllable&`。
- `cpp_pinyin::v2::applyMandarinToneSandhi(Result&, const ToneSandhiOptions& = {})` 返回改写行数；是**可选后处理**，`query()` 内不调用；只改 `rendered` 并同步 `reading.tone`，行数/`text`/`candidates`/`failure_kind` 不变。声明见 `include/cpp-pinyin2/core/ToneSandhi.h`。
- 已记录差异（非 bug）：`vToU` 只影响写作 `ü` 本身的读音，带调 `ǖǘǚǜ` 一律归 `v`（既有契约，既有 golden 测试钉住）；pypinyin 的 `ê` 特判与部分 `tone_sandhi` 实现差异按规则本体与头文件说明处理。未采纳：slug/lazy 包装、`errors='replace'`、西里尔/威妥玛/盲文/GR 等风格、插件注册表、`pinyin(heteronym=True)` 投影、`convert_finals` 的公开暴露。详见 `CHANGELOG.md` 与相应公共头。

## 5. 仓库与流程纪律（FR-5）

| 编号 | 约束 |
|---|---|
| FR-5.1 | **禁止 push**，完全本地完成；fetch/pull/clone 需事先确认；禁止 `--force` 等破坏性选项 |
| FR-5.2 | **临时产物一律不入 git**；提交前核对 `git diff --cached --name-only` |
| FR-5.3 | **精确暂存**，禁止 `git add -A` / `git add .`；不提交用户刻意未跟踪的文件 |
| FR-5.4 | 每阶段**独立提交、可回滚** |
| FR-5.5 | 会改行为或改接口的方案，**须先出方案并经用户选项式确认** |
| FR-5.6 | 断言必须**回溯到代码/实测**；**推断与事实分开标注**；禁止凭记忆转抄 |
| FR-5.7 | 用户手改过的文件是**既定事实**，不覆盖、不回退 |
| FR-5.8 | 回复用中文；用户给编号意见时**逐条回应**；结论先行、证据（`file:line`）随后 |

### 5.1 待用户确认的未决项

- **`C-15` 繁简读音**（`toSimp` 的调用点）：**留 v2**，不擅自改；关键反例是「魏徵」的 `zhēng`，现有改写反而正确。
- **`M3` / `C3` 数据修正**：已延后。**儿化 `r5` 4 行**：标 `UNREVIEWED`。
- **417 个 `u:`/`ü`/`v` 记法统一**：原则同意，**未落盘**。
- **`user_dict.txt` 8 条「都」-名 `dou1` 应为 `du1`**：属数据修复，未动。
- **失败行候选（K9 / I4）**：`includeCandidates=false` 时失败行仍带 `{text}`，**有意保留**（改动会改变冻结 dump 口径且收益 <10%，D7）。
- **`vToU` 对带调 `ǖǘǚǜ` 无效**：既有契约，**留待用户裁决**；改它属行为变更。

### 5.3 稳定版契约：四套门禁 + 文档事实

“稳定版”由下面四面（加文档事实共五面）可机器核验的门禁定义：只要仍全绿，就没有破坏稳定性；任何改动动了其中任一面，就必须**在同一次改动里**更新它的权威值并说明理由。

| 契约面 | 权威在哪（单一真相源） | 判据 |
|---|---|---|
| ① 接口冻结 | `tools/CMakeLists.txt` 与各公共头 | 15 公开头 + 23 C ABI + 18 插件面声明（本行由 `tools/check_doc_claims.py` **机器校验**） |
| ② 全量行为等价 | `tools/CMakeLists.txt` 的 `CPP_PINYIN2_FROZEN_DUMP_SHA256` / `_ENTRIES` / `_BYTES` | 全量 dump 字节流 SHA256 与条数/字节（权威值只在该文件） |
| ③ 出厂数据一致 | 词典仓 `tools/check_drift.ps1`（**字节权威**） | 本仓 `data/dialects` **逐字节**等于词典仓生成物 ⇒ `0 drift` |
| ④ 配置矩阵 | `docs/NEW_DIALECT_PLAYBOOK.md`（计数与**指纹算法**） | 四套配置的条目计数 + 集合指纹；只允许按已记录方式变化并同步文档 |
| ⑤ 文档事实 | `tools/check_doc_claims.py` / `tools/audit_doc_anchors.py` | 0 不一致；锚点分类不漂 |

**必过面**：①–⑤ 的默认运行。当前默认配置的注册用例数：52（含 `slow` 4 条）；完整用例清单、四套配置指纹与本机夹具命令以 `docs/STABILITY.md` §0 与 `docs/NEW_DIALECT_PLAYBOOK.md` 为准（本机夹具不入库；词典仓逐字节核对用其 `tools/check_drift.ps1`，期望 `0 drift`）。

**明示的可选项**（已裁定；缺席不是缺陷，细则见 `docs/STABILITY.md`）：词典仓二进制词表工作流不进 CTest；sanitizer 由 CI 的 `linux-sanitizers` job 门禁（配置与运行记录见 `docs/STABILITY.md` §0.1）；板上复验只在改动**构建 / 门禁 / 数据 / 历史形状**时是必须的，纯文档或纯工具改动用本机清单即可。

**跨仓口径分层（别混用）**：本仓 `data/dialects` 与词典仓生成物的“逐字节”判定**只在** `tools/check_drift.ps1`；归因（内容 vs 顺序）在词典仓 `tools/compare_dict_dirs.py`；职责边界见两脚本的文件头/模块注释。

## 6. 本文件的维护规则

1. 本文件**只写仍然生效的约束**；已失效的历史条目、过程记录与退役台账索引一律不收录。
2. 涉及数字/阈值/协议细节时**只写指针**，不复制权威内容；确需登记的本文件数字必须能被 `tools/check_doc_claims.py` 校验。
3. 函数与实现一律按符号名定位；不写易漂移的 `file:line` 锚点；若确需行号，引用前必须复核。
