# docs 索引 —— 先读哪一份，以及“哪个事实归谁管”

外部使用者从 §1 上手、§2 查承诺；§3 是维护者翻的台账，§4 是单一真相源地图。

## 1. 上手（第一次用本库）
- [`QUICKSTART.md`](./QUICKSTART.md)：**第一条**；三种壳（C++ / Python / C#）各自最短的可用路径、预期输出、常见坑。
- [`API_en.md`](./API_en.md) / [`API_zh.md`](./API_zh.md)：API 索引表与逐函数/字段的签名、默认值、失败语义。
- [`Custom Chinese Dialect.md`](./Custom%20Chinese%20Dialect.md)：要加一个本仓没有的方言。
- [`PERFORMANCE.md`](./PERFORMANCE.md)：性能数字（唯一真相源）、测量协议、准入判据。

## 2. 参考（用起来之后会回来查的承诺）
- [`CONTRACT.md`](./CONTRACT.md)：契约与不变量：对齐、失败码、线程安全边界、**C ABI 的增长规则**（§1–§8）。
- [`STABILITY.md`](./STABILITY.md)：**跨代兼容政策 §4.5（R1–R16 的唯一权威）**；§0 是**注册用例数的单一权威**；另有 sanitizer / 线程 / 多实例 / ABI 评估。
- [`UPGRADING_A_GENERATION.md`](./UPGRADING_A_GENERATION.md)：相邻大版本的升级步骤（C++、C ABI、Python、C#、词典路径）与 2.x 内点名迁移。

## 3. 内部台账（维护者用；读者不必从这里开始）
- [`DECISIONS.md`](./DECISIONS.md)：**决策号的唯一登记处 + 现行裁定**（live/retired、各系列含义、核心算法冻结区、验收线 AC、性能与测量纪律、明确不做）。
- [`RELEASE_CHECKLIST.md`](./RELEASE_CHECKLIST.md)（**发布一版的唯一落点**）与 [`RELEASE_RUNBOOK.md`](./RELEASE_RUNBOOK.md)（发版当天三渠道命令）。
- [`REQUIREMENTS.md`](./REQUIREMENTS.md)：需求契约：K1–K9 算法冻结、准确率与等价门禁、性能 P1–P6、FR 编号；§5.3 ① 是冻结面计数登记处。
- [`NEW_DIALECT_PLAYBOOK.md`](./NEW_DIALECT_PLAYBOOK.md)：新语种落地流程与四套配置计数/指纹权威。

## 4. 单一真相源地图（同一事实只允许一处权威）
- **版本与发布**：版本号权威是 `CMakeLists.txt` 的 `project(... VERSION ...)`；版本投影清单只在 [`RELEASE_CHECKLIST.md`](./RELEASE_CHECKLIST.md) §1；发布动作唯一落点是该清单。
- **跨代兼容与冻结面**：跨代承诺权威是 [`STABILITY.md`](./STABILITY.md) §4.5 R1–R16，[`CONTRACT.md`](./CONTRACT.md) §1 是同一政策的用户向摘要。C ABI 形状权威是 `include/cpp-pinyin2/ext/c_api.h` 与 `tests/abi/` 的六份冻结清单（公开头、C 符号、C ABI 签名基线、插件面、公共名、公共成员）；公开面计数登记在 [`REQUIREMENTS.md`](./REQUIREMENTS.md) §5.3 ①，由 `tools/check_doc_claims.py` 校验。
- **测试与配置**：注册用例数、标签数权威是 [`STABILITY.md`](./STABILITY.md) §0；四套配置计数与集合指纹权威是 [`NEW_DIALECT_PLAYBOOK.md`](./NEW_DIALECT_PLAYBOOK.md)。
- **性能、决策、许可**：性能数字权威是 [`PERFORMANCE.md`](./PERFORMANCE.md)（README/CHANGELOG 只写指针）；决策号唯一登记处是 [`DECISIONS.md`](./DECISIONS.md) §1（`tools/check_doc_refs.py` 按它判定，公共头只许引用 live）；数据与许可见根 `THIRD_PARTY_NOTICES.md`（词典产地是词典仓 `pinyin-makedict`）。

## 5. 不在本目录里的东西
- 文档里的 `.tmp/`、`<scratch>/...` 或「本地留档（未入库）」是开发期本机临时产物指针，不随库分发、不在仓库。
- 文档中的历史提交号（如 2026-09 至 10 中旬的 `d36f73a`、`1b76be2`、`8995a04`）命名当时那棵树，不在本 clone 历史中（v2 树于 2026-10-22 以单个导入提交落到 2024 年历史之上），不能当作可解析的链接。
- 退役台账、演练脚本与过程记录已删除，结论并入活文档；文档里的退役 `path:NN` 只按历史指针读，不是现行权威。
