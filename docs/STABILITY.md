# 长期稳定性评估（sanitizer / 线程 / 多实例 / ABI）

> **这是什么**：给"要动这四个面的人"看的事实与规则清单——现在能不能验、靠什么装置验、改什么会破。不是方案、待办或路线图。
> **标记约定**：`[事实]` = 亲自读到的代码/实测；`[推断]` = 由事实推出；`[未证实]` = 仅有他人记录。未证实项不当既定事实。
> **旧台账**：`tests/data/testdata/` 的 31 个过程记录文件已于 2026-10-22 删除，可用 `git log --diff-filter=D -- tests/data/testdata/` 取回；它们只是过程记录，不是入库权威。

## 0. 总表：四对象 × 三问

| 对象 | ① 现在能不能验？ | ② 靠什么验？ | ③ 最脆弱点（改什么会破） |
|---|---|---|---|
| **sanitizer**（ASan/UBSan） | **本机能**（clang/MSVC 窄路，见 §1.1）；**板上不能**；CI 的 `linux-sanitizers` 已随 `test_runner` 运行成功（§0.1，2026-10-23 run `39877724768`） | `option(CPP_PINYIN2_SANITIZE)` + `check_cxx_source_compiles` 能力自检 + 聚合目标 `cpp-pinyin2_sanitizers`；执行者 `ci.yml` 的 `linux-sanitizers` job | ① 新增 C++ 目标忘链 `cpp-pinyin_dev_flags` ⇒ 静默失去插桩；② 触发链断了没人知道；③ 去掉 `-fno-sanitize-recover=all` ⇒ UBSan 只打印不判红 |
| **线程**（同一/不同 `Engine` 并发） | **能**（共享构建），但只覆盖**只读并发**这一半；写侧重叠按契约就是数据竞争，不验也不打算验 | CTest `ThreadSafety`（标签 `thread`，5 个 case）与 `InstanceIsolation`（1 个 case）；主套件 `CppPinyinTests` 之外的独立条目；用例分布在 `tests/cpp/test_c_api.cpp`、`test_bug_regression.cpp`、`test_comprehensive.cpp`、`test_engine_dialect.cpp` | ① 只读路径开始写共享状态（缓存/惰性索引）；② 契约文本与实现漂移（契约在 `Engine.h` THREADS 段与 `c_api.h` THREAD SAFETY 段）；③ 无 TSan，竞争本身不可判 |
| **多实例**（异方言/异词典/异配置） | **能**，且有正/负对照 | `CppPinyinTests` 的 `no shared state between instances…`、用户词典不串味、`registry semantics` 等用例；`HostOwnedRegistry` / `HostOwnedRegistryBare`；`DialectSetGate`；词典根是构造参数 | ① 任何全局默认词典路径/全局配置；② 注册表变回进程级可变状态；③ 未注册 id 也能 resolve（由 `HostOwnedRegistryBare` 把守） |
| **ABI 兼容** | **C ABI 自 v2.0.0 发布起生效，2.x 内二进制兼容**：已有符号/签名/语义冻结，只许追加符号；两个 `*_opts` 只按 `struct_size` 增长；五个输出结构 `result`/`segment`/`syllable`/`style`/`error` 在 2.x 永不增删重排字段。**C++ 只保证源代码兼容，不承诺二进制** | `AbiV2Compat`（旧/新头布局与清单）、`AbiV2Consumer`（v2.0.0 原头编的消费者链接并运行当前库）、`ExportGate`（仅共享构建）、`BindingGates`、`HeaderSelfCheck`、`CApiSmoke`；夹具 `tests/abi/compat/v2_0_0/`；权威契约 `docs/CONTRACT.md` §1、`c_api.h` 的 ABI STABILITY 段 | ① 改已有 C 符号签名或输出结构字段；② 在 `*_opts` 旧 `sizeof` 内插入字段；③ 共享构建增删 `cppp2_*` 或泄漏内部符号；④ 静态构建删 C ABI 定义；⑤ 改冻结清单却不同批提交 |

**计数口径**：

- 规范档（examples OFF）**注册用例数：52**，`-LE slow` 48 条，`slow` 标签 4 条；四套配置与标签分布的单一权威在 `docs/NEW_DIALECT_PLAYBOOK.md` §7。
- 冻结面口径：**15 公开头 + 23 C ABI + 18 插件面声明**（由 `tools/check_doc_claims.py` 逐轮核对）。
- `AbiV2Compat`、`AbiV2Consumer`（夹具 `tests/abi/compat/v2_0_0/`）已计入默认注册数，当前 `abi` 标签 10 条。
- 各工具 `--self-test` 条数与门禁总条数以工具实跑输出为准，本文不复述易漂数字。

**一句话总结**：四对象里"线程"与"多实例"在本机真能验（且分别在独立 CTest 条目里）；ABI 的 C 面已有 v2.0.0 原头对当前库的兼容门禁，但 C++ 只承诺源代码兼容；sanitizer 本机有手工窄路与一次观测，门禁化靠 CI 的 `linux-sanitizers`，板侧仍不覆盖 ⇒ 别读成"sanitizer 已全量覆盖"。

**工具索引**（`tools/` 下脚本均须在文档中可查）：`audit_doc_anchors.py`、`check_bindings.py`、`check_comment_language.py`、`check_conformance_provenance.py`、`check_csharp_shell.py`、`check_doc_claims.py`、`check_doc_code_tokens.py`、`check_doc_paths.py`、`check_doc_refs.py`、`check_format.py`、`check_gate_inventory.py`、`check_generation_compat.py`、`check_layers.py`、`check_links.py`、`check_parsable.py`、`check_public_names.py`、`check_public_surface.py`、`check_python_shell.py`、`check_root_names.py`、`check_source_list.py`、`check_version_tokens.py`、`embed_dialects.py`、`run_all_gates.py`、`verify_build_dependent.py`。

### 0.1 CI 与门禁的接线现状

- **套件链已全绿**：`test_runner.yml` 由 push/PR/tag 触发并用 `uses: ./.github/workflows/ci.yml` 调 `ci.yml`；2026-10-23（`v2` 提交 `f5c44bd`，运行 `39877724768`）**19 个 job 全部成功**：linux、linux-sanitizers、macos、windows、mingw、mingw32、C# 三腿、Python 三腿、`python_versions` 的 3.9–3.13 五档、manylinux aarch64 轮子容器。其后 `ci.yml` 注释另记 2026-11-21 的 macOS 静态只构建腿在 run `44859037261` 绿灯。
- **`release_prep.yml`**：人工 `workflow_dispatch`；现行输入 `tag`（2026-10-27 起必填，版本链 1b）与 `pool`（2026-10-30 起默认开，单 runner 重打三个 RID 再合池）。2026-10-30 已有 dispatch 记录（run `40997899480`、`41000190476`），不再是"从未运行"；文件头记录的是这两次暴露的缺 pytest、缺少生成的 `version.props` 及跨机合池不可行等问题与修复，**不是全绿记录**。下一版必须在目标树重跑 `test_runner` 并 dispatch `release_prep`，把结论写回 `docs/RELEASE_CHECKLIST.md` §0b；本文不推断外部最新状态。
- **macOS 验证已接线**：`.github/workflows/ci.yml:250` 在 macos 腿把构建出的轮子交给 `python/tools/ci_macos_verify.sh`（Mach-O 面：`lipo`、`LC_LOAD_DYLIB` 禁 Homebrew/libstdc++、install name `@rpath`、成员集与无索引装机；`LC_RPATH` 只报告）。
- **门禁接线**：CTest 内直接跑 `LayerIncludes`（`check_layers.py`）、`BindingGates`（`check_bindings.py` 本体）、`DocClaimsSelfTest`（仅 `check_doc_claims.py --self-test`）；`test_python.yml` 跑 pytest/wheel/manylinux 容器，`test_csharp.yml` 跑 dotnet 测试与 nupkg 契约；CI 的 `linux` 腿经 `run_all_gates.py --with-build` 跑全量门禁（含 `check_gate_inventory.py` 与带真实文档的 `check_doc_claims.py --ctest-inventory`，清单在 `tools/run_all_gates.py` 的 `GATES`）。Windows 的 `InstallConsumerSmoke` 排除项已于 2026-10-27 撤除（`c3a728c`，判词见 `docs/DECISIONS.md` D45），回到正常 CTest 集合。

### 0.2 跨仓（词典仓）的门禁接线现状

出厂词典由**另一个仓库**（`pinyin-makedict`）生成，它的一致性由那边的工具守：

| 事项 | 实测 / 约束 |
|---|---|
| 本仓对 `.cpdict` **内容**的门禁 | **没有**。正确性由 ctest 让引擎真读那份 `.cpdict` 间接兜住，**同代性**没有断言 |
| 两仓对照的字节权威 | 词典仓 `tools/check_drift.ps1`：逐字节比对；方言/表**不写死**，由两棵树的目录与 `dialect.json` 的 `required_tables` 派生；两侧都没有方言目录时 `exit 4` 拒绝报绿 |
| 运行方式 | **人手运行**（目前未见自动 workflow）。本仓不该再写第二份"只比表名 + 行数"的近似检查 |
| 本仓侧把守 | `DialectSetGate` 比方言集合；`check_bindings.py` 的 dialect-surface 检查核对 `dialect.json` 与 loader 实际读的表名 |

## 1. sanitizer（ASan/UBSan）

### 1.1 ① 现在能不能验？—— 本机能（一条窄路，2026-10-06 实测）；板上不能

- **option 与自检**：`option(CPP_PINYIN2_SANITIZE ... OFF)`（`CMakeLists.txt`；开发机 MinGW 无 libasan）。配置期用 `check_cxx_source_compiles(... CPP_PINYIN_HAVE_SANITIZERS)`，并同时设 `CMAKE_REQUIRED_FLAGS` 与 `CMAKE_REQUIRED_LINK_OPTIONS`（`check_cxx_compiler_flag` 曾在 ubuntu+GCC 假阴性）；失败即 `FATAL_ERROR`。
- **flag 与覆盖**：`-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g` + 链接 `-fsanitize=address,undefined`；插桩覆盖 `cpp-pinyin_dev_flags = cpp-pinyin_warnings + cpp-pinyin_sanitizers`（库、工具、tests、examples）。C 目标 `CApiSmoke` 刻意只链 sanitizer 集，不链 C++ 警告集。
- **本机唯一复现配方**：clang++ 22.1.4（MSVC 目标）+ `-DCMAKE_BUILD_TYPE=RelWithDebInfo` + `-DCPP_PINYIN2_SANITIZE=ON` + 三个宏 `-D_DISABLE_VECTOR_ANNOTATION -D_DISABLE_STRING_ANNOTATION -D_DISABLE_OPTIONAL_ANNOTATION`（否则链接期找 `stl_asan.lib` 失败）。ASan 运行时 DLL 目录必须在 `PATH` 上，否则测试以 `0xc0000135` 起不来（环境问题，不是缺陷信号）。该工具链配置期自检通过；MinGW 被响亮拒绝。
- **结果**：当时快照 examples OFF 共 36 条（当前注册数看 §0/`NEW_DIALECT_PLAYBOOK.md` §7）；`-LE slow` 27/28，唯一红 `InstallConsumerSmoke` 是因为它用 MinGW g++ 链 MSVC ABI 安装树（交叉工具链不匹配，与 ASan 无关）。
- `-L slow` 4/4（`LoadCheck`、`LoadCheckSelfTest`、`DumpEquivalence`、`DumpEquivalenceSelfTest`）；ASan/UBSan 报告 **0** 条；`ExportGate|BindingGates` 复跑 4/4。
- **探针自证**：ASan 有牙由堆越界探针证明——正常 exit 0，越界报 `AddressSanitizer: heap-buffer-overflow` exit 1 且栈顶是项目帧。
- **板上不能**：3.8 GiB 板曾配置通过后 >17 min 未完成；按项目硬约束，板侧不做 sanitizer；内核 4.4 拿不到影子内存只是旧台账的推断。
- **其他边界**：MinGW g++ 与 clang `windows-gnu` 目标仍算不可用（转述未重测）；**不要用 Debug 档跑 ASan**（同 clang 三宏 28 条中 10 红，9 条报告栈全在系统 CRT，归因"ASan × debug-CRT 不匹配"只是推断）；Windows 没有 LeakSanitizer（泄漏检测只在 Linux CI 的 `detect_leaks=1`）；本机窄路替代不了 CI。

### 1.2 ② 门禁化靠什么验？—— CI 的 `linux-sanitizers` job

- `ci.yml` 的 `linux-sanitizers` job（ubuntu-latest）：`ASAN_OPTIONS: detect_leaks=1`、`UBSAN_OPTIONS: print_stacktrace=1`、`RelWithDebInfo` + `-DCPP_PINYIN2_SANITIZE=ON`，跑与 `linux` 腿同一套 ctest。其他腿（`linux`、`windows`、`mingw`、`mingw32`、`macos`）不设 `CPP_PINYIN2_SANITIZE`，没有第二条 sanitizer 腿。
- `ci.yml` 只声明 `on: workflow_call:`；真正的触发器是 `test_runner.yml` 的 push/PR/tag 与 `uses:`。该 job 已随 2026-10-23 全绿运行实际执行并成功（§0.1）；本机手工窄路不算门禁化。

### 1.3 ③ 若改动什么会破？

1. 新增 C++ 目标却忘链聚合目标 `cpp-pinyin2_sanitizers` ⇒ 该目标静默不被插桩，其他门禁仍全绿。
2. 把 C 目标改链 `cpp-pinyin_dev_flags` ⇒ 吃进 C++ 专有 flag，编译期噪音甚至失败。
3. 删掉 `-fno-sanitize-recover=all` ⇒ UBSan 只打印不判红（"A gate that only prints is not a gate"）。
4. 把配置期自检换回 `check_cxx_compiler_flag` ⇒ 回到已实测的假阴性，在运行库齐备的 Linux 上拒绝可用工具链。
5. 删/改 `test_runner.yml` 的 `uses:` 或让它不被默认分支注册 ⇒ `ci.yml` 全族（含 sanitizer 腿）无触发器；历史绿灯只证明那一次，不替代接线回归。

## 2. 线程（多线程并发使用同一 / 不同 `Engine`）

### 2.1 ① 现在能不能验？—— 能，但只覆盖契约里被支持的那一半

- **契约**（唯一权威：`include/cpp-pinyin2/core/Engine.h` 的类注释 `THREADS:` 段；C 侧 `include/cpp-pinyin2/ext/c_api.h` 的 "THREAD SAFETY" 段有对应文本）：
  > THREADS: after construction completes, concurrent READ-only calls (`query` / `readings` / `toSimplified` / `isPolyphonic`) are safe on a shared instance; `loadUserDict` / `loadTraditionalDict` / `setDisambiguationCallback` MUTATE tables readers touch and must not overlap a read from another thread -- a data race today, measured (concurrent loading corrupts the heap).
- **可执行用例（三组独立 + 一组跨实例）**：
  - `tests/cpp/test_c_api.cpp`：`"C ABI: a shared handle survives concurrent readers"`——4 线程 × 40 轮，走 `cppp2_query`/`cppp2_readings` 的 marshalling 层。
  - `tests/cpp/test_bug_regression.cpp`：`"concurrent read-only calls on a shared engine agree with single-threaded results"`——4 线程 × 150 轮 × 5 个只读 API，普通话 + 粤语共享实例。
  - `tests/cpp/test_comprehensive.cpp`：`"Thread safety smoke test"`——4 线程 × 100 轮，轻量冒烟。
  - `tests/cpp/test_engine_dialect.cpp`：`"no shared state between instances, across threads"`（跨实例并发，见 §3）。
- **它不能证明什么**（测试文件自述）：不支持的那一半故意不测，故意 racing 的测试必然 flaky；**无 TSan 不能证明 race-free**，它抓的是"只读路径开始写共享状态（缓存/惰性索引）"这类现实回归。全仓没有 TSan 装置（grep 只命中该自述注释）。

### 2.2 ② 靠什么验？—— 点名装置

- 主套件 `CppPinyinTests` 的过滤串排除 `~[thread]~[thread_safety]~[concurrent]~[isolation]`；独立条目 `ThreadSafety`（`"[thread],[thread_safety],[concurrent]"`，实测选中 5 个 case）与 `InstanceIsolation`（`"[isolation]"`，1 个 case），两者都带 `thread` 标签 ⇒ `ctest -L thread` 选中 2 条全过；主套件排除同批标签，同一批 case 不会跑两遍。
- 所有线程用例都在 Catch2 二进制 `tests/cpp/*.cpp` 内；`tests/CMakeLists.txt` 显式 `find_package(Threads REQUIRED)`（glibc < 2.34 上 `pthread_create` 需显式链接）。
- `CppPinyinTests` 带 `~[corpus]`（语料在单独的 `CorpusAccuracy`），线程用例不受影响。注册名清单以 `tools/check_gate_inventory.py` 与 `ctest -N` 为准。

### 2.3 ③ 若改动什么会破？

1. 在只读路径引入写入（首次查询建缓存/惰性索引/懒加载）⇒ 静态检查不可见，`test_bug_regression.cpp` 是声明能抓这类的唯一用例。
2. 给 `load*` 与查询之间加锁并宣称"线程安全了" ⇒ 与 `Engine.h`/`c_api.h` 契约文本不一致；没有门禁比对契约文本与实现。
3. 改动 `Registry` 的加锁：`add` 取 `unique_lock`，`resolve`/`ids` 取 `shared_lock`，creator 在**锁外**调用（允许回调注册）；把 creator 挪进锁内会重入死锁。
4. 删 `find_package(Threads)` ⇒ glibc < 2.34 的 Linux 上测试二进制链接失败。

## 3. 多实例（同进程多个 `Engine`：异方言 / 异词典 / 异配置）

### 3.1 ① 现在能不能验？—— 能，而且有正负对照

- **形态（S3，2026-10-05 起）**：进程级单例与自注册宏都已删除。`cpp_pinyin::v2::Registry` 构造函数公开且构造即注册内置两方言（`include/cpp-pinyin2/ext/Registry.h`、`src/Engine.cpp`）；没有 `instance()`/`builtins()`/`Engine::find`。id 的唯一入口是 `Engine::open(registry, root, id)`，只查调用方传进来的那张表；解析失败是错误，**不得**回落普通话。`Registry` 只存 creator，不存词典路径、不存 `Engine`、不缓存已加载词典。
- **契约在类型层面**：`Engine` 的词典根是构造参数、没有 setter（`include/cpp-pinyin2/core/Engine.h`：两个不同 root 或不同方言的 `Engine` 可同进程共存互不干扰）。
- **用例 1 多实例 × 线程**：`tests/cpp/test_engine_dialect.cpp` 的 `"no shared state between instances, across threads"`（`[engine][thread]`），4 线程 × 40 轮，每线程自建 mandarin/cantonese/探针方言引擎，与单线程基线逐字节比对并检查长活实例未损；文件头明言 "Nothing is process-global."
- **用例 2 用户词典不串味**：同文件 `"instances do not share loaded user dictionaries"`（`[engine][isolation]`），`a` 载入用户词典后结果改变，`b` 结果不变。
- **用例 3 异方言 + 异配置隔离**：同文件能力位用例，用 `FlagTone` 回显开关是否到达转换器，并验证关掉能力位后配置无效。
- **用例 4 注册表语义**：`"registry semantics"`（`[engine][registry]`）：重复 `add` 无 `replace` 必须失败；已 resolve 的描述是快照，后续 `replace` 不改它；空 id / 空 creator 失败。
- **库不读环境变量**：src/include/tools/examples 中 `getenv|setenv|putenv` 0 命中；全仓命中只在 vendored Catch2 与测试侧。`ASAN_OPTIONS`/`UBSAN_OPTIONS` 由 sanitizer 运行库读取，不是本库。库内没有进程级可变文件对象；唯一的跨线程锁是调用方自持 `Registry` 的 `std::shared_mutex`。

### 3.2 ② 靠什么验？—— 装置清单 + 两条真约束的把守状态

| 装置 | 覆盖什么 | 条件 |
|---|---|---|
| CTest `CppPinyinTests` | §3.1 用例 1–4（同一二进制）；排除 `thread`/`thread_safety`/`concurrent`/`isolation` 四组标签，由下面两条独立条目选中 | `CPP_PINYIN2_BUILD_TESTS=ON` |
| CTest `ThreadSafety` | 只读并发契约：`[thread]`/`[thread_safety]`/`[concurrent]`，5 个 case | 同上，标签 `thread` |
| CTest `InstanceIsolation` | `[isolation]` ⇒ 实例间不共享已装载用户词典，1 个 case | 同上，标签 `thread` |
| CTest `HostOwnedRegistry` | **正向**：调用方把探针 id `add` 进自己的 `Registry` ⇒ 该 id 必须 resolve，`Engine::open` 给出可用引擎且 id 相符 | 标签 `registry`；`tests/registry/host_owned_registry_main.cpp` |
| CTest `HostOwnedRegistryBare` | **负对照**：同一二进制，只差"调用方没 add" ⇒ id 不可 resolve，`Engine::open` 必须失败且消息点名该 id | 同上 |
| CTest `DialectSetGate` | `data/dialects/` 目录集 == 运行时注册 id 集 == 冻结清单 | 标签 `dialect` |
| CTest `CApiSmoke` | C 侧 `cppp2_open(NULL, "no-such-dialect", …)` 失败、`code == CPPP2_ERR_NOT_READY`、detail 点名该 id | 标签 `abi` |
| 静/动态链接 | `BUILD_SHARED_LIBS=OFF` 定义 `CPP_PINYIN_STATIC` | — |

- **(a) "一个 id 只在调用方交进来的那张表里可达"**：覆盖且有负对照。正/负两侧同一份代码只差一次 `add`（`host_owned_registry_main.cpp`），负例自述"负对照坏了正向什么也证明不了"；`Engine::open` 正向要求可用且 id 相符，负向要求失败 + 有理由 + 理由含该 id。`Registry()`/`~Registry()` 进 `tests/abi/expected_plugin_surface.txt` 是因为调用方自持必须能外部构造析构。该程序**不装载**探针方言词典，证的是"id → 方言描述 → 引擎可用"；"第三方方言真能查到词"由 `examples/plugin-dialect` 在安装门禁 `InstallConsumerSmoke` 里真跑。
- **(b) 旧约束"静态库下注册 TU 可能不被链入 ⇒ id 不注册"**：随形态收敛整体消失。旧 `CPP_PINYIN_REGISTER_DIALECT` 静态初始化表已删，对应的 linked-in 探针也已删；今天注册只发生在运行时（`Registry` 构造注册内置两方言，第三方由调用方 `add`），新的对应约束是"未注册 id 不可达"，有上述负对照。

### 3.3 ③ 若改动什么会破？

1. 引入任何"全局默认词典根/全局配置" ⇒ 打破 `Engine.h` 类型承诺与 §3.1 全部用例；`HostOwnedRegistryBare` 会把"未注册 id 却能用"判红且错误消息必须点名 id。
2. 把注册表从"只存 creator"扩成"也缓存词典/`Engine`" ⇒ 回归 `Registry.h` 的"无全局默认词典"。
3. 往 `data/dialects/` 加第三种语言目录 ⇒ `DialectSetGate` 必红（自证在 `tests/data/dialect_set/check_dialect_set.cmake`；检查器不读环境、不依赖 CWD）。
4. 给 `Registry` 加回进程级/默认语义（`instance()`/`builtins()`/静态注册/未注册回落内置）⇒ ① `HostOwnedRegistryBare` 红；② `Registry()`/`~Registry()`/`add(`/`resolve(`/`ids(` 按序冻结在 `tests/abi/expected_plugin_surface.txt`，与清单不同批提交破 `BindingGates`；③ `docs/REQUIREMENTS.md` §5.3 计数失真（`check_doc_claims.py` 校验）。
5. 删除测试按 CWD 找 `dict/` 的假设：多个用例用 `current_path() / "dict"`，CTest 靠 `WORKING_DIRECTORY` 兜住——这是残余隐式全局输入，换 CWD 会红。

## 4. ABI 兼容（C ABI 冻结面 + C++ 插件面 + 版本 / so-version 策略）

### 4.1 ① 怎么验？—— v2.0.0 原头对当前库的布局、符号、签名与实际运行

- **C ABI 政策（自 v2.0.0 发布起生效）**：2.x 内**二进制兼容**。已有符号名、签名与语义冻结，只许**追加**符号；`cppp2_query_opts` / `cppp2_tone_sandhi_opts` 只按 `struct_size` 规则增长；五个输出结构 `cppp2_result` / `cppp2_segment` / `cppp2_syllable` / `cppp2_style` / `cppp2_error` 在 2.x 内**永不增删重排字段**。
- **可执行证据**：`tests/abi/compat/v2_0_0/` 保存 v2.0.0 原版 `c_api.h` 及符号/签名/公开面清单。`AbiV2Compat` 用旧头与当前头分别编译布局探针，比较 `sizeof`/`offsetof`/`alignof`/字段类型/枚举值，并要求旧清单每一行仍存在于当前清单；`AbiV2Consumer` 用旧头编译、链接当前共享库并运行全部 23 个导出。另有 `AbiV2CompatSelfTest` 作为门禁自证。
- **C++ 面**：只承诺**源代码兼容**，不承诺二进制兼容；v2.0.0 的公开名与成员清单由 `BindingGates` 与 `tools/check_public_surface.py` 把守，升级 2.x 小版本需按新头重编。权威契约：`docs/CONTRACT.md` §1 与 `include/cpp-pinyin2/ext/c_api.h` 的 ABI STABILITY 段。

### 4.2 ② 靠什么验？—— 三个冻结面 + 版本策略

- **冻结面 1（公开头）**：清单 `tests/abi/expected_public_headers.txt` 的非注释行是头数唯一机器真值源（计数只认 §0 口径）。`BindingGates` 调 `tools/check_bindings.py` 的 `check_public_header_surface` 双向比对；`HeaderSelfCheck` 把每个 `include/cpp-pinyin2/**/*.h` 单独编译（只保证自包含，**不比对清单**）；`BindingGates` 需要 Python3，缺时 `FATAL_ERROR` 而非跳过。
- **冻结面 2（C ABI 符号）**：清单 `tests/abi/expected_c_api_symbols.txt` 文件头自述 "THE COUNT IS THESE LINES"（符号数量只认 §0 口径；已删旧 `cppp_is_ready`/`cppp_last_error`）。`ExportGate` 只在共享构建注册，双向比对并查内部符号泄漏，`ExportGateSelfTest` 用四种合成 dump 证明缺符号/多符号/泄漏都会红；静态构建下把守改到**链接期**——`tests/c_api_smoke.c` 引用冻结符号（如 `cppp_load_traditional_dict`），删实现即链接错误。
- **冻结面 3（C++ 插件面声明）**：清单 `tests/abi/expected_plugin_surface.txt` 的条数以非注释行为准，**顺序即布局**、必须按序比对；2026-10-05（S3）换过面（`instance()` 与注册宏出列，`Registry()`/`~Registry()` 入列，总数不变）⇒ 引用必须说明是哪一版。`BindingGates` 的 `check_plugin_surface` 仍拒绝"清单太短"。
- **版本 / so-version**：版本号唯一源 `CMakeLists.txt` 的 `project(cpp-pinyin2 VERSION ...)`；`CPP_PINYIN2_VERSION_STRING` → `cppp2_version()`。包兼容等级 `COMPATIBILITY SameMajorVersion` 表示"同 major 的包/API 请求算满足"并挡住跨 major（1.x 请求不被 2.0 满足）；它本身不是二进制兼容承诺，C ABI 兼容由 §4.1 的政策与门禁保障，C++ 不承诺。`SOVERSION 2` 仅共享构建（产物 `libcpp-pinyin2.so.2` 加无版本符号链接），由 `tests/abi/check_soname.cmake`、`AbiV2Compat`、`AbiV2Consumer` 把守；PE 产物无 soname（n/a）。版本分解宏 / `kVersion` **不落地**（已结案），树里只有构建期 `CPP_PINYIN2_VERSION_STRING`。`cppp2_version()` 的值另由 `tests/install/check_install_consumer.cmake` 校验安装树 `.pc`/`ConfigVersion`，`check_bindings.py` 的 `check_version_chain` 比对 CMake / `version.props` / wheel / nuspec / tag。

### 4.3 ③ 若改动什么会破？

1. 共享构建增删 `cppp_*` 符号 ⇒ `ExportGate` 双向红。
2. 静态构建删某个 C ABI 函数定义 ⇒ 只有 `CApiSmoke` 链接期能抓；新增函数若没被任何测试引用，这个洞重新打开。
3. 公开头加新 helper 却忘 `CPP_PINYIN_EXPORT` ⇒ 因 `-fvisibility=hidden` 变内部符号；`ExportGate` 的泄漏检测只查 `EngineImpl`/`PhraseGate`，不一定报。
4. 改 `include/cpp-pinyin2/core/PinyinGlobal.h` 的导出方案：MinGW 曾被放到 `__declspec(dllexport)` 分支，原因与后果是 GNU ld 默认导出全部全局符号曾泄漏 250+ 内部符号；移回 `__attribute__((visibility))` 会重演（ExportGate 只在共享构建抓）。
5. `Dialect` 聚合体加成员或换序 ⇒ `BindingGates` 按序比对红。
6. 改 `cppp2_query_opts`（或 `cppp2_tone_sandhi_opts`）字段布局，或把新选项放进旧尾部 padding ⇒ `struct_size` 前缀守卫**静默失灵**。规则在 `c_api.h` 的 "THE GROWTH RULE"：新选项 **APPENDED 在整个旧 `sizeof` 之后**，绝不落在旧声明 padding 里；`reserved_0` 认领 28..31。可执行证据：`tests/cpp/test_c_api.cpp` 的 `OldQueryOptsV1`（`static_assert(sizeof(OldQueryOptsV1) == 32)` + `CHECK(offsetof(cppp2_query_opts, include_reading) >= 32)`）与 `tests/c_api_smoke.c` 哨兵值块。引用"结构体怎么长"必须指规则段（名字锚点），只写"追加在末尾即可"是错的。
7. 把 `BUILD_SHARED_LIBS` 默认值改成 OFF ⇒ `ExportGate` 静默不注册，C ABI 面只剩链接期把守；默认共享是 `CMakeLists.txt` 的前提。
8. 改 `COMPATIBILITY`：改成 `ExactVersion` 而不配 `SOVERSION`/ABI 版本入口按 `docs/DECISIONS.md` §2.1 属"做半套"；安装消费自证的负例须用比装机版更新的版本号（如 `999.0.0` 级）才有效。

### 4.4 C4/N27（2026-10-06）的两处破坏与裁定

C4/N27 同时做了一件**源级破坏**与一件**行为破坏**，都归在"同一句查询四层得到不同字节"名下：
1. **源级**：`MandarinConfig` 与 `CantoneseConfig` 删除，三配置合一为 `EngineConfig`（`include/cpp-pinyin2/core/Types.h`）；`style` 改为值类型 `Style`，旧的 `MandarinStyle::TONE3` 靠隐式转换仍可编译。门面类随后也已删除。
2. **行为**：`style` 默认从 `0`（NORMAL）变为哨兵 `-1`＝"方言自己的默认"（普通话 TONE、粤语 TONE3），在 C++/C/Python/C# 四层同时生效；"空配置"四处同义。**升级后不显式指定 style 会看到声调符号，这是修复本身不是副作用。**
3. **裁定**：当时没有外部消费者，不做冗余兼容层；`-1` 永不会当风格使用，`resolveStyle` 对未声明任何风格的方言落回 `0`，自定义方言行为不变。
4. **判据**：`tests/cpp/test_default_style.cpp`、`tests/c_api_smoke.c`、`python/tests/test_shell.py::test_the_default_style_is_the_dialects_own`、`python/tests/test_contract.py`（两壳 `DEFAULT` ↔ `Types.h` 的 `int alias = -1;`）。

### 4.5 大版本演进政策（v2 / v3 / v4…；本节是这一主题的唯一权威）

**适用范围**：`cpp-pinyin` 2.0 起（1.x 不适用：它使用 `Pinyin::` 命名空间，与本政策名字面无交集）。**网络口径**：每个大版本只承诺向下兼容**前一个大版本**；公开名带版本命名空间，"用错代"永远是编译错误。下表是全部条文。

| 规则 | 内容 |
|---|---|
| R1 | 公开名的唯一写法是 `cpp_pinyin::v{N}::…`，N = 包主版本（唯一真相源：根 `CMakeLists.txt`）。**不提供任何不限定的根名**：`cpp_pinyin` 只装载版本命名空间，自身不含任何声明。**主版本号 = 代号**。库内**无全局态**（无单例、无进程级注册表、不读环境变量 ⇒ 两代可同进程共存）；**唯一**的运行时代际探针是 `cppp2_version()`（泛称 `cppp{N}_version()`），消费者拿到已加载库只能靠它确认代际。 |
| R2 | 每版只承诺向下兼容**前一个大版本**的名字与语义（除该版 CHANGELOG 列出的变更）。窗口外版本（含 1.x）不在承诺内。 |
| R3 | 兼容是可机检的：把 `cpp_pinyin::vN::` 机械替换成 `cpp_pinyin::v{N+1}::` 即可编译。 |
| R4 | 每版一套安装面：头目录 `include/cpp-pinyin{N}/`、库名 `libcpp-pinyin{N}`、CMake 包与别名 `cpp-pinyin{N}[::cpp-pinyin{N}]`、`cpp-pinyin{N}.pc`、词典目录 `share/cpp-pinyin{N}/dict`。并发安装不得有同名文件（vcpkg 硬规则）。 |
| R5 | 每版一套导出宏前缀 `CPP_PINYIN{N}_*`；预处理层无命名空间，前缀是唯一手段。 |
| R6 | 版本命名空间**永不内联**（`inline namespace` 会把成员再导出到 `cpp_pinyin`，等于偷造根名；实测两代内联同时可见报 `call of overloaded … is ambiguous`）。 |
| R7 | **C ABI 每个有链接性的函数符号都带代令牌**（条数以 `tests/abi/expected_c_api_symbols.txt` 为准；`cppp_open` → `cppp2_open`，v3 是 `cppp3_open`），符号面唯一权威是该清单，改名与清单更新必须同一提交。**C 面上凡能产生名字的东西都带令牌**：函数、结构体/typedef（`cppp2_engine` 等）、枚举常量与宏（`CPPP2_OK`、`CPPP2_ERR_*`、`CPPP2_SOURCE_*`、`CPPP2_TONE_KIND_*`）；不带时两代 `ext/c_api.h` 同 TU 会报 7 个结构体重定义 + 15 个枚举冲突，而政策承诺两代头可同时 include。消费者须知：① **v2 的 C 消费方在 v3 必须重编**，旧二进制在链接期/加载期失败，不会静默用错代；② 两代 C 库可同进程共存各调各的；③ 托管面仍有擦除风险，见 R15。 |
| R8 | C++ 侧两代可同进程共存（命名空间不同、类型不同、库内无全局状态）；C++ 只承诺源代码兼容，跨代不承诺二进制。 |
| R9 | **设 `SOVERSION`，取包主版本**（`CMakeLists.txt`，仅共享构建）：产物 `libcpp-pinyin2.so.${PROJECT_VERSION_MAJOR}` 加无版本符号链接。同一代内 **C ABI 二进制兼容**（`docs/CONTRACT.md` §1；`AbiV2Compat` + `AbiV2Consumer` 以 v2.0.0 原头验证）；C++ 只承诺源代码兼容，升 2.x 小版本仍需按新头重编。跨大版本由 soname 与代令牌换代；soname 必须与头目录/宏前缀/库名/命名空间令牌/C 符号令牌**同批**变化（R4/R5/R7），由 `tools/check_version_tokens.py` 与 `tests/abi/check_soname.cmake` 双向把守；Windows PE 无 soname（n/a）。 |
| R10 | 仓库内部（`src/**` 与公共头内部）不得出现根名写法；版本命名空间内部直接用同命名空间的名字。 |
| R11 | 仓库内测试与示例一律写全限定名，不得依赖便捷别名。 |
| R12 | 文档、示例与迁移指南只承诺 R2 窗口，不得出现更早版本的兼容承诺。 |
| R13 | **数据/词典格式自报家门**：每个方言目录一行 `format.txt`（内容 = 数据格式代；2.0 线写 `2`），引擎在**读任何表之前**校验。判定：存在且等于支持值 ⇒ 加载；缺失 ⇒ 按 v1 遗产纯文本接受（用户自建目录不必改）；大于支持值或非数字 ⇒ 响亮失败（`Code::Load`，消息含目录、发现值与支持上限）；有 `dialect.json`（安装树标志）却缺 `format.txt` ⇒ 也响亮失败。`user_dict.txt` **不加版本头**（格式冻结；库侧刻意容忍，见 `src/dict/DictUtil.cpp`），不兼容变化只能走新 API 或新文件名。未来二进制表**不得复用文本表名**（`*.cpdict` 用不同文件名 ⇒ 纯文本引擎报表缺失而非半读）。格式代唯一权威是引擎侧 `kSupportedDictFormat`。 |
| R14 | **公开头禁止 `using namespace cpp_pinyin::vN;`**：它把一代名字再导出到包含者 TU，等于根名以第三方头复活且门禁扫不到下游。文档只推荐 TU 局部别名 `namespace cp = cpp_pinyin::vN;`；`using namespace` 仅限 `.cpp`。 |
| R15 | **托管面也带代令牌**：Python 导入名 `cpp_pinyin{N}`、分发名 `cpp-pinyin{N}`；C# `AssemblyName`/`RootNamespace` 为 `CppPinyin{N}`。现状 v2：Python 分发 `cpp-pinyin2`、导入 `cpp_pinyin2`；C# `AssemblyName`/`RootNamespace` = `CppPinyin2`。**`PackageId=CppPinyin` 是刻意冻结的例外**（保留 2.0 前的包 id 以免破坏既有 NuGet 引用，不是待补缺口）；`tools/check_bindings.py` 的 `check_csharp_identity` 冻结三属性（唯一带 `<PackageId>` 的 csproj 必须等于 `CppPinyin` / `CppPinyin2` / `CppPinyin2`），改值须同批更新冻结表并留评审记录。两代若共用同一 PackageId 会被 NuGet 静默合一，**不要同时引用两代**；下一代不要按 `N+1` 猜包 id。 |
| R16 | **公开的别名/回调类型必须带代身份**：`using X = std::function<…>` 这类 RHS 只含标准库类型的公开名在两代间是同一类型（`is_same_v` 为真），"写错代"不报错。这类别名必须改成版本命名空间内定义的类型（构造成员保留 lambda 可直传）；G3 的逐名字跨代不同类型探针负责量出。 |

**升级一个版本时调用方要做的**：

1. include 从 `cpp-pinyin{N}/…` 改成 `cpp-pinyin{N+1}/…`；
2. `cpp_pinyin::vN::` 机械替换为 `cpp_pinyin::v{N+1}::`；
3. `find_package`/`-lcpp-pinyin{N}`/`CPP_PINYIN{N}_*` 宏/词典目录同步换代令牌；
4. 读 CHANGELOG Breaking 段（R2 只覆盖名字与语义，行为变更以 CHANGELOG 为准）；
5. **C ABI 消费方必须重编**（R7：所有函数符号、类型、枚举常量、宏带令牌；旧二进制在链接期/加载期失败）；
6. **Python**：`import cpp_pinyin2` → `import cpp_pinyin3`、`pip install cpp-pinyin2` → `pip install cpp-pinyin3`，两个 distribution 可共存但会覆盖同一导入目录里各自的文件；
7. **C#**：`CppPinyin2`→`CppPinyin3`，两个同 id 包会被 NuGet 静默合一，**不要**同时引用两代；
8. 1.x 用户不适用本政策（它用 `Pinyin::`）。

**维护者加一代时要改什么**：

- 必改：安装面令牌、宏前缀、命名空间 token、托管面令牌（R15）、迁移指南（只写 N-1→N）。
- 数据面新增/换代时再改数据格式代（R13：`format.txt` 与 `kSupportedDictFormat` 同批）。
- **不要**动旧代命名空间体（永远是 `vN`）；**不要**为旧代补同名兼容名（R12）；**不要**在公共头写 `using namespace cpp_pinyin::vN;`（R14）；**不要**新增 RHS 只含标准库类型的公开别名（R16）。

**数据侧第二个版本号 `min_library`**：`data/dialects/*/dialect.json` 的 `min_library` 是词典仓产地的手写第二份库版本，本仓只消费。

- 不得超过包版本（`min_library ≤ project(... VERSION ...)`，由 `tools/check_version_tokens.py` 逐轮核对）。
- **只在数据真的需要更新库时才抬**：抬它 = 承诺低于此版本的库拒绝加载，运行期表现 `Code::DictIncompatible`；这是人的规则，机器只记录不校验。换代（N→N+1）默认不动 `min_library`，只有新数据确实用到新库能力才抬，并在该版 CHANGELOG Breaking 段写明旧库会被 `DictIncompatible` 拒绝。
- `min_library` 与 `format.txt` 是两件事，不要一起改：`format.txt` 说数据格式代，`min_library` 说库版本要求。

## 5. 横向观察（不能靠"文档写了"成立）

- **`TEMP`/`TMP` 必须先指到仓内可写目录再跑 `ctest`**：默认系统临时目录下 C++ 子进程写不进去，`CppPinyinTests`、`ThreadSafety`、`InstanceIsolation` 会因夹具建不起来报 `REQUIRE(out.is_open())`/`Permission denied`/`std::get: wrong index for variant`；同一棵树只改 `TEMP`/`TMP` 立即全绿。`tools/run_all_gates.py` 两种设置都可（2026-10-27 实测全绿），它的自检不受此影响。不必改测试代码。
- **"能不能验"取决于配置**：`ExportGate` 只在共享构建注册；`InstallConsumerSmoke` 需要 `CPP_PINYIN2_INSTALL`；`BindingGates`/`LayerIncludes`/`DocClaimsSelfTest` 需要 Python3（缺则 `FATAL_ERROR`，非跳过）；`MinimalUsage` 只在 examples 打开时存在。引用"某门禁在"必须说清哪套配置。
- **守卫必须留负对照（2026-10-27 升为规定）**：任何新增或修复的拒绝型分支（`return false`、`Code::Load`/`NotReady`/`Internal`、边界与上界检查）必须同时留下"删掉守卫或改回旧值，某个测试必须变红"的可复现证据，写进提交信息或紧邻注释。可接受形态：①临时改坏守卫跑红再还原；②新增专用自检条目用不同输入打靶；③两侧边界都进测试（如 255 过、加一个必拒，否则提前拒绝也会"通过"）。理由：审计发现多处"守卫在、证据无"，"修过"与"钉住"是两件事。
- **断言开启的 Debug 套件（补充，不替代 Release）**：已有门禁全在 Release 下跑，`NDEBUG` 会编掉 `assert`，不变量类缺陷对它们隐形。换 `CMAKE_BUILD_TYPE=Debug` 重跑（**必须显式给**，仓库无默认值）：
  ```bash
  cmake -S . -B <builddir> -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCPP_PINYIN2_BUILD_TESTS=ON
  cmake --build <builddir>
  ctest --test-dir <builddir> -LE slow
  ```
  它替代不了 Release 口径（性能数字与只在共享构建注册的 `ExportGate` 等仍按 Release 取）；它不是新注册的 CTest 用例，而是文档化配方。
- **C# 绑定侧权威跑法**（本机直接 `dotnet test` 可能在启动阶段以 `Win32Exception (5): 拒绝访问 … SetParentProcessExitCallback` 中止，反向证据是 CI runner 能过）：用仓库 runner `python csharp/tools/run_tests.py --native-dir <build树>/bin`，**传绝对路径**（相对路径本机实测假红）。测试工程缺原生库时故意失败而非跳过，没有"没库也能绿"的路；起因与自证登记在 `docs/DECISIONS.md` §2.1 的 V30/V43。
- **过程记录不当权威**：旧台账（L1–L6、D2/D3 决策、AC 逐条核验）已于 2026-10-22 删除，引用须写明来源是过程记录，不能当入库权威；当前结论以本文、`docs/CONTRACT.md`、`docs/DECISIONS.md` 与可执行门禁为准。

## 6. 仍未核实 / 留给下一个人的事

1. **板侧 ASan 失败的确切原因**未实测：旧台账只把"内核 4.4 拿不到影子内存预留"标为推断；板侧 sanitizer 按项目硬约束不做，本机窄路与 CI 腿都不证明板侧可跑。
2. **Debug 档 ASan 10 红的机制**只记为推断（"ASan × debug-CRT 不匹配"），未证实；Windows 上没有 LeakSanitizer 这一维。
3. **`release_prep` 下一版的真实结果**未知：2026-10-30 的两次 dispatch 记录是失败→修复的证据（§0.1），不是全绿；发版时按 `docs/RELEASE_CHECKLIST.md` §0b 在目标树重跑并写回，本文不推断外部 Actions 最新状态。
4. **verification 状态依配置与平台而定**：macOS 上 `ci_macos_verify.sh` 的首次真实结果以 CI 记录为准，本机无法验证 Mach-O；板上 Linux 全量套件的历史过程记录已删，现行读数以当次运行输出为准。
