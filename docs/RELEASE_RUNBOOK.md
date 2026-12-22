# 发布执行手册（Runbook）—— 三个渠道，一步一条命令

**这份文件管"怎么发"，[`RELEASE_CHECKLIST.md`](./RELEASE_CHECKLIST.md) 管"发之前验收什么"。** 发布动作永不自动化。

**三条硬纪律**：

1. **发布动作永不自动化。** 没有 workflow 会 `twine upload` 或 `dotnet nuget push`；`release_prep.yml` 只构建、验收、上传 workflow artifact。上传、撤包与回滚都是人的动作。
2. **禁止 push 到远端仓库**；推 tag 由人执行，本手册不代劳，也不改写已发布 tag。
3. **版本号唯一真相源**是根 `CMakeLists.txt` 的 `project(cpp-pinyin2 VERSION ...)`；发版前先让 `python tools/check_version_tokens.py` PASS。

## 0. 三条渠道共用的前置

| 步骤 | 命令 | 判据 |
|---|---|---|
| 0.1 要发的这棵树跑过 CI | `test_runner` 全绿；在**同一棵树**上 `workflow_dispatch` 一次 `release_prep`（`tag` 必填，`pool` 默认开） | 两个工作流对**这棵树**都有结论，结果回填 `RELEASE_CHECKLIST.md` §0b。2026-10-30 的 dispatch 记录与未闭环项以清单为准，不沿用上一版结论 |
| 0.2 版本链一致 | `python tools/check_version_tokens.py` | PASS（0 finding） |
| 0.3 三腿构建与全量测试 | `cmake --preset default\|msvc\|clang` → `--build` → `ctest` | 各自全绿；用例数与配置相关，权威见 [`NEW_DIALECT_PLAYBOOK.md`](./NEW_DIALECT_PLAYBOOK.md) §7 |
| 0.4 门禁全家桶 | `python tools/run_all_gates.py --with-build` | 需要 `clang-format==22.*` 与 `pyyaml`；只认脚本输出 `all N gates pass` 且无 `SKIP` / `NOT MEASURED` 被静默算绿 |

**`release_prep` 当前输入与产物**：`tag`（2026-10-27 起必填，`v2.0.0` 与 `2.0.0` 都接受）；`pool`（2026-10-30 起默认开，`csharp_pool` 在同一 runner 重打三个 RID 再合池）。产物 artifact 名：`wheel-linux-x86_64` / `wheel-linux-aarch64`、`wheel-windows-win_amd64`、`nupkg-win-x64` / `nupkg-linux-x64` / `nupkg-osx-arm64`、`nupkg-pooled`。workflow 只读仓库且没有发布凭据。

## 1. PyPI

命令块与 `RELEASE_CHECKLIST.md` §2 **逐字相同**（本机实测过的版本；不另写变体）：

```bash
# cwd = 仓库根；每一行都从仓库根开始
python python/tools/build_native.py --build-dir build-python --config Release
python -m pytest python/tests -q
python -m pip wheel ./python --no-build-isolation --no-deps -w python/dist
python python/tools/check_wheel.py python/dist/*.whl
python tools/check_bindings.py --wheel python/dist/*.whl --tag "$TAG"
python python/tools/smoke_installed.py --wheel python/dist/*.whl
```

| 步骤 | 判据 |
|---|---|
| 装配 + 套件 | `pytest` 全绿 |
| 构建轮子 | 产出 `cpp_pinyin2-<ver>-py3-none-<platform>.whl` |
| 成员集、许可证材料与 Python 下限 | `check_wheel.py` PASS；含 `dist-info/LICENSE` 等许可证材料与 `Requires-Python: >=3.9` |
| 绑定面 | `check_bindings.py --wheel --tag "$TAG"` PASS |
| 干净装机 | `smoke_installed.py` 输出 SMOKE OK（`--no-index --no-deps` 的 venv） |
| Linux 两腿 | 在各自架构的 manylinux 容器内跑 `python/tools/ci_manylinux_aarch64.sh`（架构由 `uname -m` 自判，禁用 QEMU）；脚本同时留下自建 `linux_<arch>` 与 auditwheel 盖章的 `manylinux_2_28_<arch>` 两份 |
| 上架前自查（人） | `python -m twine check` 检查**将要上传的那一个文件**；Linux 用 `python/repaired/` 下盖章后的 wheel，Windows 用 `python/dist/` 下的 `win_amd64` wheel |
| **上传（人）** | **Linux/manylinux：只传盖章后的 wheel** `python -m twine upload python/repaired/*.whl`。**Windows：** `python -m twine upload python/dist/cpp_pinyin2-<ver>-py3-none-win_amd64.whl`。**不要**上传 Linux artifact 里的 `python/dist/*.whl` |

> **必须知道的两个 Linux 限制**：
> 1. **上传哪个轮子**：Linux artifact 里有 `python/dist/`（auditwheel 处理前，标签 `linux_aarch64` / `linux_x86_64`）和 `python/repaired/`（盖章后，`manylinux_2_28_*`）各一份。`linux_*` 不是 PyPI 接受的标签，**只传 `repaired/` 里的 wheel**；warning 不是建议，是硬边界。
> 2. **Linux 轮子不做 tag 核对**：`ci_manylinux_aarch64.sh` 不接收 `inputs.tag`，其 `check_bindings.py --wheel` 不带 `--tag`。版本链第 1b 位由 Windows 轮子与每个 nupkg 核对；同一次 dispatch 只有一个版本串，但别误以为 Linux 轮子也核过 tag。
>
> **macOS 轮子不是本渠道的发布物件**：`test_python.yml` 的 macos 腿会构建并做成员集/绑定/装机冒烟；`.github/workflows/ci.yml:250` 也已在 macos 腿调用 `ci_macos_verify.sh` 验证 Mach-O 面。但 `release_prep.yml` **故意不产出** macOS 轮子 ⇒ 别把 CI 工件当发布包，也别在发版当天现造。

## 2. NuGet

| 步骤 | 命令 | 判据 |
|---|---|---|
| 2.1 原生库 + 版本信息 | `python csharp/tools/emit_build_info.py --native <built lib> --commit <sha>` | 写出 `version.props` / `BuildInfo.g.cs`（生成物，不入库） |
| 2.2 单 RID 打包 | `dotnet pack csharp/CppPinyin/CppPinyin.csproj -c Release -p:CppPinyinNativeDir=<绝对路径> -p:CppPinyinRid=win-x64 -o dist/win-x64` | 产出 `CppPinyin.<ver>.nupkg`；`CppPinyinNativeDir` 必须是绝对路径 |
| 2.3 逐腿验收 | `python tools/check_bindings.py --nupkg dist/win-x64/*.nupkg --tag v<ver> --rid win-x64` | PASS（含 `lib/`+`ref/`、词典、`THIRD_PARTY_NOTICES.md`） |
| 2.4 合池 | `python csharp/tools/merge_nupkgs.py --self-test` → `merge_nupkgs.py --expect-rids win-x64,linux-x64,osx-arm64 -o dist/pooled/CppPinyin.nupkg …` → `check_bindings.py --nupkg dist/pooled/CppPinyin.nupkg`（**不带 `--rid`**） | PASS；输入共享成员必须逐字节相同，否则工具拒绝 |
| 2.5 上传（人） | `dotnet nuget push dist/pooled/CppPinyin.<ver>.nupkg --source https://api.nuget.org/v3/index.json --api-key <key>` | 发布默认池化包（三个 RID 合一），人的动作 |

> 三个 RID 的合池包由 `release_prep.yml` 的 `csharp` 矩阵 + `csharp_pool` 生产：**不得把三台机器各自打的包直接合并**（2026-10-30 实测共享成员因行尾/编译器/程序集 MVID 不一致；工具会正确拒绝）。现行 workflow 在同一 runner 重打三腿再合池。本机只有 Windows 腿的实测；跨机 CI 实际结果以运行记录为准。

## 3. vcpkg（**不是渠道**，本节为空，保留编号以免下游引用错位）

仓库不提供 vcpkg 端口，发版当天没有 vcpkg 动作；将来若恢复，是新决定，不是把旧步骤抄回来。

## 4. pkg-config / CMake 消费面

随 `cmake --install` 一起落地，没有独立的发布动作：

| 步骤 | 命令 | 判据 |
|---|---|---|
| 4.1 安装到临时前缀 | `cmake --install .tmp/build-default --prefix .tmp/prefix` | 生成 `lib/pkgconfig/cpp-pinyin2.pc` |
| 4.2 读 `.pc` | `$env:PKG_CONFIG_PATH=".tmp/prefix/lib/pkgconfig"; pkg-config --cflags --libs cpp-pinyin2` | 含 `-I…/include`、`-L…/lib`、`-lcpp-pinyin2`，且 `Cflags` 不得出现 `-std=` |
| 4.2b 读语言模式要求 | `pkg-config --variable=cxx_std cpp-pinyin2` | 输出 `-std=c++17`（C++17 要求不进 `Cflags`：pkg-config 无按语言通道，且会覆盖消费方自己的 `-std=`） |
| 4.3 消费者冒烟 | `ctest --preset default -R InstallConsumerSmoke` | PASS；静态链接面另由 manylinux 脚本步骤 10 的 `pkg-config --static` 探针覆盖 |

## 5. 发版之后（回填）

| 步骤 | 说明 |
|---|---|
| 5.1 `CHANGELOG.md` 发布标题 | 已打 tag 后，第一个 `##` 标题必须是已发布形态 `## [x.y.z] — YYYY-MM-DD`（`check_version_tokens` 第 11 轴；三种横线 `—`/`–`/`-` 都收） |
| 5.2 实测读数与台账 | 把本轮 CI / 发布实际结果按日期写回 `RELEASE_CHECKLIST.md`（追加，不覆盖旧读数）；失败也照实记 |

## 6. 回滚与凭据禁区（人工）

- **回滚/撤回**：本手册没有自动回滚命令。发现错包、错版本或漏验时，立刻停止其余渠道的人工上传，由发布负责人按目标渠道的人工流程处置，并把处置结果回填到 `RELEASE_CHECKLIST.md`；不得改写已发布 tag 或强推。
- **凭据禁区**：PyPI token、NuGet API key 等只作为人工上传时的本地秘密输入（命令里的 `<key>` 占位），**不得写入仓库、文档、日志或 workflow**。`release_prep.yml` 权限只有 `contents: read`，不得加入 registry 凭据、`id-token: write` 或自动上传步骤。
- **完整性**：上传前只对已过门禁的明确文件执行 `twine check`；Linux 必须传 `python/repaired/*.whl`。任何"绕过门禁先传再修"的做法都不属于本流程。
