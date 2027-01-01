# 发布清单（发布一版的唯一落点）

**这是「要发一版时该做什么」的唯一落点**：它是**动作清单**（逐条勾选）；怎么执行命令见 [`RELEASE_RUNBOOK.md`](./RELEASE_RUNBOOK.md)。**发布动作永不自动化**（原 §6.7.12 裁定）：每条都有人真的做并留下读数。

### 6.7.11 发布清单（发布动作永不自动化）

**0. 前提与发布前状态**

- 外部三件事（dispatcher、仓库设置、商店账号）不是本项目能单方面完成的；需要人的动作。
- **套件链已有证据**：`test_runner.yml` 在 2026-10-23（`v2` 提交 `f5c44bd`，运行 `39877724768`）19 个 job 全部成功；job 清单与覆盖面只写在 [`STABILITY.md`](./STABILITY.md) §0.1。
- **0b. `release_prep` 不再是从未运行**：`2.0.0` 已发布（tag `v2.0.0`，见 `CHANGELOG.md`）。
  - `release_prep.yml` 已记录 2026-10-30 的两次 dispatch 运行 `40997899480`、`41000190476`；文件头据其记录了当时暴露的缺 pytest、缺生成文件 `version.props`、三机各自打包无法合池等问题及修复。
  - **这些记录不是一次全绿**。workflow 现行输入为 `tag`（必填）与 `pool`（默认开，同一 runner 重打三个 RID 再合池）。
  - 下一版必须在要打标签的**同一棵树**上重跑 `test_runner` 并 `workflow_dispatch` 一次 `release_prep`，把两个结论写回本节；**上一版全绿不覆盖要发的新树，也不臆测外部 Actions 当前状态**。
- **2027-01-01 `v2.0.1` 实测记录**（tag 指向 `7accc96`）：
  - `All tests` 在 `7accc96` 上两次 push 运行 `53121688448`、`53121744788` 全部成功，覆盖 Linux/macOS/Windows/MinGW/MinGW32、sanitizers、Python 3.9–3.13、C# 三腿与 Linux 两架构 wheel。
  - `Release prep` run `53121793229` 第 1 次尝试中 Windows wheel 的构建、成员核对、ABI、绑定与无索引装机冒烟全部成功，仅 `actions/upload-artifact` 网络超时；重试失败作业后第 2 次尝试整体成功。三架构单 RID/池化 nupkg 与三平台 wheel 均已产出并下载核对。
  - GitHub Release 已发布：<https://github.com/wolfgitpr/cpp-pinyin/releases/tag/v2.0.1>，附件为 CI 的池化 `CppPinyin.nupkg`、Windows wheel、Linux x86_64/aarch64 auditwheel repaired wheel；三份 wheel 的 `twine check` PASS且成员含两份许可证材料。
  - 本机发布前复验：规范默认配置 CTest 52/52、启用 examples 配置 53/53、Python 148 passed、C# 两 TFM 各 91、`run_all_gates.py --with-build` 22 gates PASS、Windows wheel 在无索引 venv `SMOKE OK`。失败教训：许可证 staging 只在 `bdist_wheel.finalize_options` 运行太晚，清洁 macOS runner 的 wheel 缺两份许可证；已移到 `setup.py` 真正作为 `__main__` 执行时、`setup()` 之前，并加隔离清洁树回归，CI 复跑转绿。
  - **注册表发布未完成**：`dotnet nuget push` 使用本机已存密钥收到 403（密钥无效、过期或无权限）；本机未配置 PyPI 上传凭据，未执行 `twine upload`。nuget.org 与 PyPI 仍只有 `2.0.0`，本版暂由 GitHub Release 附件分发，待发布负责人更新凭据后按 `RELEASE_RUNBOOK.md` 上传同一批已验证制品。
- **0c. 出厂测试语料许可仍是 `UNRESOLVED`**（2026-10-27 用户裁决：保留并显著标注）：
  - 四个准确率夹具 `tests/data/verified/{mandarin,cantonese}_{tone,untone}.txt` 的 `#!meta` 中 `license` 为 `UNRESOLVED (audit T-09)`。
  - 它们是测试数据，不进 wheel/nupkg；发版说明若引用准确率，应说明其底层数据许可未定。改变状态只能由人给出许可结论并写回 `#!meta`。

**1. 版本号与冻结投影**

**唯一真相源**：`CMakeLists.txt` 的 `project(cpp-pinyin2 VERSION x.y.z)`；七处投影必须一致：

| # | 位置 | 守卫 |
|---|---|---|
| ① | `cppp2_version()`（C ABI 运行时） | `python/tests/test_contract.py::test_version_chain_three_of_six` 三方比对 |
| ② | 生成的 `python/cpp_pinyin2/_version.py`（不入库） | 同上；`python/tools/build_native.py` 从 CMakeLists 解析 |
| ③ | C# `version.props` | 同上门禁 + `tools/check_bindings.py` |
| ④ | wheel METADATA 的 `Version:` | `check_bindings.py --wheel`；`check_wheel.py` 另断言 `Requires-Python: >=3.9` |
| ⑤ | `nuspec` | `check_bindings.py --nupkg` |
| ⑥ | git tag | `check_bindings.py --tag <tag>`（裸 `x.y.z` 与 `vx.y.z` 都接受，不符即红） |
| ⑦ | `CHANGELOG.md` 的**最新** `##` 标题 | `tools/check_version_tokens.py` 只看第一个 `##` 标题 |

- **发布标题形态**：**打了 tag 后标题必须是已发布形态** `## [x.y.z] — YYYY-MM-DD`，不能再留 `[Unreleased] — x.y.z`。
- **C ABI 签名基线**：任何改动 `c_api.h` 声明的提交，同一提交必须跑 `python tools/check_bindings.py --emit-signatures` 重新生成基线；门禁按类型序列比对，改参数名不会红，改类型/顺序/个数会红。

**2. 发布前的构建与验收**

Python 本机验收命令（与 `RELEASE_RUNBOOK.md` §1 逐字相同）：

```bash
# cwd = 仓库根；每一行都从仓库根开始
python python/tools/build_native.py --build-dir build-python --config Release
python -m pytest python/tests -q
python -m pip wheel ./python --no-build-isolation --no-deps -w python/dist
python python/tools/check_wheel.py python/dist/*.whl
python tools/check_bindings.py --wheel python/dist/*.whl --tag "$TAG"
python python/tools/smoke_installed.py --wheel python/dist/*.whl
```

逐项验收（本机命令都在仓库根执行）：

- **C++/C ABI**：`ctest --preset default` 全绿。
  - 默认配置包含 `AbiV2Compat`、`AbiV2Consumer`（冻结的 v2.0.0 原头与清单在 `tests/abi/compat/v2_0_0/`）以及 `ExportGate`（仅共享构建）、`BindingGates`、`HeaderSelfCheck`、`CApiSmoke`。
  - 当前注册用例数、各标签数与四套配置指纹只认 [`NEW_DIALECT_PLAYBOOK.md`](./NEW_DIALECT_PLAYBOOK.md) §7；跑前把 `TEMP`/`TMP` 指到仓内可写目录（见 `STABILITY.md` §5）。
- **全量门禁**：`python tools/run_all_gates.py --with-build`。
  - 先装 `clang-format==22.*`（`check_format --require`）与 `pyyaml`（`check_parsable --require`，缺它 exit 2 而非跳过）。
  - `RESULT` 只认脚本输出 `all N gates pass`；出现 `SKIP` / `NOT MEASURED` 不算全绿（以脚本输出说明为准）。
- **C# 壳**：`python csharp/tools/run_tests.py --native-dir <刚构建的绝对路径 bin>`。
  - 不要直接 `dotnet test` 当成权威本机跑法：本机可能以 `Win32Exception (5): 拒绝访问 … SetParentProcessExitCallback` 启动中止；必须传绝对路径（相对路径本机实测假红）。
- **版本与冻结面**：`python tools/check_version_tokens.py` 0 finding；`python tools/check_bindings.py` 通过（公开头 / C ABI 符号 / 插件面声明三个冻结面及方言契约）。
- **Linux 两腿**：必须在各自架构的 manylinux 容器内跑同一条 `python/tools/ci_manylinux_aarch64.sh`（架构由 `uname -m` 自判，禁用 QEMU）。
  - 脚本留下 `python/dist/`（自建 `linux_<arch>`）与 `python/repaired/`（auditwheel 盖章 `manylinux_2_28_<arch>`）两份；**上传只传 `repaired/` 里的 wheel**，命令见 `RELEASE_RUNBOOK.md` §1。
  - Linux 轮子的 `check_bindings --wheel` 不带 `--tag`，tag 由 Windows 轮子与 nupkg 核对。
- **打包成员与装机**：`check_wheel.py` PASS（逐字节成员、许可证材料、Python 下限）；`smoke_installed.py` 在 `--no-index --no-deps` 的无编译器 venv 输出 SMOKE OK。
  - C# 单 RID 包用 `check_bindings.py --nupkg --rid <rid>`，池化包用不带 `--rid` 的同一门禁；`CppPinyinNativeDir` 必须传绝对路径。

**3. 可复现构建（发版前必做一次）**

同一提交、两个不同目录构建出的静态库 SHA-256 必须相同：

```powershell
foreach ($d in @('.tmp\repro-a', '.tmp\repro-b')) {
  cmake -S . -B $d -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF `
        -DCPP_PINYIN2_BUILD_TESTS=OFF -DCPP_PINYIN2_INSTALL=OFF
  cmake --build $d --target cpp-pinyin2
}
(Get-FileHash .tmp\repro-a\lib\libcpp-pinyin2.a).Hash -eq (Get-FileHash .tmp\repro-b\lib\libcpp-pinyin2.a).Hash
```

该性质不是自动的：`CMakeLists.txt` 的「Reproducible artefacts」用 `-ffile-prefix-map`、`ar qcD`/`ranlib -D`、`--no-insert-timestamp`（MSVC `/Brepro`）消掉打包层时间戳；没有 `SOURCE_DATE_EPOCH` 依赖。它不进 ctest（要两次完整 configure+build，只在发版时才有意义）。

**4. C# / NuGet 发布要点**

- `test_csharp.yml` 有 `win-x64`/`linux-x64`/`osx-arm64` 三平台矩阵；`release_prep.yml` 的 `csharp` 逐腿打单 RID 包并各自过门禁，`csharp_pool`（默认开）在同一 runner 重打三腿再合池。
- `CppPinyinRid` 故意无默认值，一个包只带一个 RID 是设计；池化包是唯一必须不给 `--rid` 的情形。
- `csharp/tools/merge_nupkgs.py` 只搬字节，拒绝共享成员不一致、缺原生树、重复 RID、已存在输出（除非 `--force`）；**不得跨机器拼包**（共享成员行尾/编译器/MVID 不同会被正确拒绝）。
- **许可证文件**：自 2026-10-30 起 csproj 用 `<PackageLicenseFile>` 指向随包的 `THIRD_PARTY_NOTICES.md`（nuget.org 拒收含 `CC-BY-SA-3.0` 的表达式）；`check_bindings.py` 的 `check_package_licence` 断言该文件写明 Apache-2.0 与随包词典声明的每个 CC 版本。

**6. 跨平台发布状态与边界（当前）**

| 面 | 现状与边界 |
|---|---|
| Windows x64 wheel | `release_prep.yml` 的 `windows` job 负责构建、pytest、`check_wheel`、`check_bindings --wheel --tag`、无索引 venv 冒烟并上传 artifact；实际结果写回 §0b |
| Linux x86_64 / aarch64 | 同一条 manylinux 容器脚本；`release_prep` 已有 2026-10-30 dispatch 记录（见 §0b，不是全绿记录）；上传只取 `repaired/` |
| macOS | `test_python.yml` macos 腿每轮构建轮子、成员集、绑定契约、无索引装机冒烟；`ci.yml` macos 腿跑全量 ctest、静态只构建地板腿，并已在 `.github/workflows/ci.yml:250` 调用 `python/tools/ci_macos_verify.sh` 验证 Mach-O 面（架构/lipo、`LC_LOAD_DYLIB` 禁 Homebrew 与 libstdc++、install name `@rpath`、成员集与装机；`LC_RPATH` 只报告）。`check_wheel.py` 不解析 Mach-O；`release_prep` 故意不产 macOS 轮子 ⇒ macOS 轮子只是 CI 工件，不是发布物件 |
| Python 多版本 | 一个 `py3-none-<platform>` 轮子供 cp39–cp313；下限 `Requires-Python: >=3.9` 的唯一真相源是 `python/setup.py` 的 `python_requires`，`check_wheel.py` 解析并比对 METADATA；`test_python.yml` 的 `python_versions` 逐个解释器装机冒烟 |
| pkg-config / CMake 消费面 | 随 `cmake --install` 落地；`InstallConsumerSmoke` 每次构建验 `.pc` 与安装消费；`Cflags` 不含 `-std=`，C++17 要求由 `--variable=cxx_std` 给出，静态面由 manylinux 脚本 `pkg-config --static` 探针覆盖；命令见 `RELEASE_RUNBOOK.md` §4 |
| 明确不做 / 不在范围 | musllinux（2026-10-02 裁定）；macOS universal2 不构建；vcpkg 不是渠道（仓库不提供端口，见 runbook §3）；未知外部商店状态不作推断 |

三个渠道的发版命令与回滚、凭据禁区统一在 [`RELEASE_RUNBOOK.md`](./RELEASE_RUNBOOK.md)；本清单管"发之前验收什么"，那份管"发布当天怎么敲"。**发布动作永不自动化，版本号唯一真相源是 `CMakeLists.txt`。**
