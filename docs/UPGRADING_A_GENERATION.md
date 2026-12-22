# 跨大版本升级（N → N+1）

本文只覆盖相邻大版本的实际迁移动作。政策唯一权威是 `docs/STABILITY.md` §4.5（R1–R16）：每个版本只对
**前一个大版本**承诺名字与语义的迁移路径，变更以该版 `CHANGELOG.md` 的 **Breaking** 段为准（R2、R12）。
窗口外（含 1.x，它用 `Pinyin::`，与本政策的名字面没有交集）不在承诺内，不承诺与 2.x 或后续版本跨代兼容；同一大版本内（如 2.x 小版本）的规则见 `docs/CONTRACT.md` §1。

## 升级步骤

1. **先读 Breaking**：读目标版本的 `CHANGELOG.md`（Breaking、Removed、改名项）和 `docs/STABILITY.md` §4.5。只承诺上一代到这一代的迁移，不承诺更早版本；行为变更按 CHANGELOG 处理。
2. **C++ 头与命名空间**：`#include <cpp-pinyin{N}/...>` → `<cpp-pinyin{N+1}/...>`；`cpp_pinyin::vN::` 机械替换为 `cpp_pinyin::v{N+1}::`；不提供不限定的根名（R1、R3）。
   属于旧代的 `include/cpp-pinyin{N}/` 目录下的头路径布局也按当前公开清单同步。
3. **C++ 库、包与宏**：`find_package(cpp-pinyin{N})` / 目标别名 `cpp-pinyin{N}::cpp-pinyin{N}`、`-lcpp-pinyin{N}`、`cpp-pinyin{N}.pc`、导出宏 `CPP_PINYIN{N}_*` 全部换成 `N+1` 令牌；
   每个大版本一套安装面，可与旧代并装（R4、R5）。
4. **词典路径**：安装词典目录 `share/cpp-pinyin{N}/dict` 随代令牌更换；2.x 中词典根只作 `Engine` 构造参数（或 `Engine::open` 的 `dictRoot`）和 `cppp2_open(..., dict_dir, ...)` 入参，没有全局 setter（FR-4.5）。
   数据格式代 `format.txt` 与 `min_library` 规则见 R13；`min_library` 高于当前库时返回 `Code::DictIncompatible`。
5. **C ABI 消费方必须重编**：每个有链接性的 C 符号、结构体/typedef、枚举常量与宏都带代令牌（`cppp_open` → `cppp2_open` → `cppp3_open`；`cppp2_engine`、`CPPP2_OK` 等同样换令牌，R7）。
   旧二进制在新库上会在链接期/加载期失败，不会静默用到另一代；按目标头文件同步替换所有令牌并重新编译，符号清单以 `tests/abi/expected_c_api_symbols.txt` 为准。
6. **Python 消费方**：分发名与导入包都带代令牌（R15）。当前 v2 是分发名 `cpp-pinyin2`、导入包 `cpp_pinyin2`（`import cpp_pinyin2`）；升级到下一大版本时按目标版 CHANGELOG/STABILITY 同步更换这两处。
7. **C# 消费方**：`using` 命名空间与程序集名带代令牌（当前 v2 为 `CppPinyin2`）；升级时替换源码中的 `using` 与项目引用。
   NuGet `PackageId` 是 R15 的刻意例外：当前冻结值仍是 `CppPinyin`（`tools/check_bindings.py` 的 `CSHARP_IDENTITY`），不要按 `N+1` 模式猜包 id，以目标版该表和 CHANGELOG 为准。
8. **运行时确认**：库内无全局态，两代可同进程共存；唯一的运行时代际探针是 `cppp2_version()`（泛称 `cppp{N}_version()`，C ABI，C++ 亦可调用），返回值跟随根 `CMakeLists.txt` 的包版本（R1、R8）。
9. **重新验收**：按目标版 CHANGELOG、`docs/CONTRACT.md` §1 与 `docs/STABILITY.md` §0 跑对应门禁；兼容性测试以该代冻结清单与 ABI 基线为准。

## 2.x 内的点名迁移（2026-10-18）

- **默认风格改为单一权威**：`Dialect::defaultStyle` 字段已删除。删掉 `d.defaultStyle = N;`，改在 `d.styles` 里把对应的 `StyleDecl` 标成 `isDefault = true`；读取默认风格用 `cpp_pinyin::v2::defaultStyleOf`。内置两方言已按此写法。
- **变调成为方言属性**：`Dialect` 新增 `ToneSandhiPass toneSandhi = ToneSandhiPass::None`（普通话声明为 `Mandarin`，粤语为 `None`）。`cppp2_apply_tone_sandhi` 的第一个参数是 `const cppp2_engine *`：方言声明了变调才执行，未声明（如粤语）返回 `CPPP2_ERR_INVALID_ARG` 且不改动任何一行。C 调用方多传一个 engine；
  C++ 的 `applyMandarinToneSandhi` 与 Python/C# 壳的对外签名不变。将来新增方言变调趟走新枚举值 + 新符号 `cppp2_apply_<dialect>_sandhi`，不改已有签名。

维护者发布下一代时的改动项与门禁见 `docs/STABILITY.md` §4.5（手工执行、由令牌与冻结清单门禁兜底；
仓库不新增一次性换代工具）；冻结清单路径与重生成命令见 `docs/CONTRACT.md` §1。
