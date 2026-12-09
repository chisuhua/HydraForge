# tool-registry-read-safety

**优先级**: 🟠 P1（核心类潜在 UB + 解锁两项已登记缺口；**不是**在跑的 bug，故非 P0） | **来源**: Phase 4.1 实施增量 critic S4/S5 + 探针 P78 不可探（`.rddf/reviews/2026-12-04-phase4-mcp-client-arch-review.md` 遗留 7）
**阶段**: 工程债 / 并发契约 | **分类**: agent-runtime | **类型**: refactor（内部实现 + 契约文本）
**主题**: `ToolRegistry` 读路径无锁 ⇒ 每轮声明集构建与运行期增删工具冲突

## Status: ✅ SHIPPED（2026-12-07 归档；2026-12-09 验真订正 —— 原 `🔴 OPEN` 是状态漂移，非未实施）

## 落地记录（验真 2026-12-09）

**证据链**（逐条可 `git show` 复核）：

| 环节 | commit | 内容 |
|---|---|---|
| 立项 | `9176a1a3` (2026-12-05) | `openspec/changes/2026-12-05-tool-registry-read-safety/` 建立 |
| 并发证伪守卫 + 取证 | `ec23a450` (2026-12-05) | Phase 4.1 遗留 7 立项 T1 完成 |
| **COW 实现** | `212ae563` (2026-12-07) | `ToolRegistry` 函数工具面改 COW 不可变快照（Phase 2–5） |
| oracle→critic 审查落盘 | `5b536b87` (2026-12-07) | R-1 口径改写 / R-2 不采用裁定 / spec 基线缺口 |
| Pattern #15 沉淀 | `597edc53` (2026-12-07) | `AGENTS.md` 沉淀「COW 不可变快照 = 读多写少共享表的默认解法」 |
| 归档前 critic 增量审 | `65ea8e92` (2026-12-07) | design 同步偏差 + R3 声明的机械守卫 |
| **归档** | `5a8ea710` (2026-12-07) | 5 文件完整（`git ls-files` 可验），T6.3 收口 |

**归档 tasks 完成度**：24 个 `- [x]` + **1 个 `- [ ]`**（仅 `T6.6 commit 带 [Reverse Indicator] 五字段 ⇒ push 等作者确认` —— 该条是「等作者确认」的流程项，非未完成实现；对应 commit 已落地）。

**验收结果**（`AGENTS.md` §Recent Changes 2026-12-07 记录）：TSan **112 race → 0**、ASan `heap-use-after-free` → **0**、普通构建 7/24 SIGSEGV → 0；817 断言全过；**三个突变体全红**（M1 读侧不持锁 → 391 race / M2 写者就地改快照 → 64 race / M3 调用前释放快照引用 → ASan UAF）证明守卫非空断言。

⇒ **本提案无剩余工作**。剩余的两项「未纳入保证」是**显式边界**而非缺口：
`llm_tools_` / `cost_callback_` 不在函数工具面的并发保证内；`has_tool`→`call_tool` 不保证跨调用原子性
（以 `call_tool` 结果为准）—— 见 `src/common/tools/registry.h` 的边界说明。

## Why

`registry.h:90-92` 现写的是一条**假设**而不是保证：

> 读路径（has_tool/list_tools/call_tool/is_llm_tool/get_llm_params）不加锁，
> **假设写路径单线程或外部同步**。

这条假设今天没炸，是**运气**而非设计：

1. **读是热路径且读整张表**：`build_tool_declarations()` 每轮调 `list_metadata()`
   （`tool_declarations.h:69`），harness **每轮重算**（`agent_harness.cpp:315/420`）
   ⇒ 遍历 `unordered_map` 期间任何写入引发 rehash = 迭代器失效 = UB（不是"读到旧值"）。
2. **公开 ABI 已经允许运行期写**：`IExtensionRegistry::register_extension_tool`
   （`iextension_registry.h:298`）转发到宿主**同一个** `IToolRegistry`
   （`extension_registry.cpp:232` 注释：「写的是**同一份存储**」）
   ⇒ 契约上合法、实现上 UB。当前零调用方（实测 `grep -rn register_extension_tool src/ pdk/ examples/`
   只有声明）所以没触发。
3. **它正卡着 Phase 4.1 明确登记的两个缺口**：
   - MCP 的 `resync()` 机制与守卫都在，但**装配层不敢自动调**
     ⇒ demo 重握手后只能持**陈旧工具集**（`AGENTS.md` Phase 4.1 遗留 7）。
   - 探针 **P78 至今不可探**：「worker 线程注册」与「主线程注册」在现有测试与 TSan 下
     无法区分 ⇒ 那条并发形态只是**防御性偏好**，不是被测不变量。
4. **来源不是本会话臆造**：`harness-rsi-remove-governance` design D3（commit `714764d4`）
   当时为 G1 单用例选了「写加锁 / 读不加锁 + 文档化约束」的最小并发面。
   本批是**扩展**该决定，不是掩盖它 —— design.md 顶部已写明 supersede 关系。

## What Changes

1. `tools_` / `tool_metadata_`（函数工具面）改为 **COW 不可变快照 + 短锁发布**：
   读者拷一个 `shared_ptr<const Snapshot>` 后**无锁**读；写者「拷 → 改 → 发布」。
2. 顺带消除 `shared_mutex` 方案解决不了的问题：`call_tool` 拿到 handler 后并发 `unregister`
   会析构它 ⇒ COW 下旧快照连同 handler 一起存活，进行中的调用天然安全。
3. 头文件契约文本重写：**明确区分**有保证 / 无保证两组方法，并声明跨调用不原子（TOCTOU）。
4. 新增并发守卫 + **负向对照**（改回旧实现必须报 race）。
5. 落地后回填 Phase 4.1：`mcp_manager.h` 表述订正 + **P78 转可探** + 遗留 7 标解除。

**明确不做**（`design.md` D1/D8）：
`llm_tools_` 面（`get_llm_params` 返回 `const LLMParams&` ⇒ 引用逃逸，修它要动
**那 17 个 contract 头之一** ⇒ 契约变更 + 双仓发布，属停下交回项）·
`has_tool`→`call_tool` 的原子性（需新增 API，同样动 contract）·
MCP 自动 resync 的实际接线（本批只解除阻塞）· 分桶锁/并发哈希（N<100 属过度工程）。

## Acceptance

- [ ] 并发压测（≥4 写 × ≥4 读，混合四种读法）TSan **0 warning**、无崩溃、终态可复算。
- [ ] **负向对照**：读路径改回裸容器访问的突变体 ⇒ 同一用例 MUST 报 race
      （否则守卫无效；本仓已 3 次交出假绿守卫，见 `AGENTS.md` §2026-12-05）。
- [ ] 进行中的 `call_tool` 被并发 `unregister` 时**不打断**，ASan 0 报错
      （`nm | grep -c __asan` > 0 为前置校验）。
- [ ] `register_tool_function` 四项策略校验逐项仍生效（含危险类别 + 免审批 ⇒ 抛）。
- [ ] `ToolRegistry` 仍可移动（`static_assert` + 按值返回用例）。
- [ ] 既有 `test_tool_registry*` / `test_secure_tool_registry` / `test_tool_coordinator*` /
      `test_tool_exposure_*` 零回归；`list_metadata()` 前后耗时给出可复算对照数字。
- [ ] 头文件保证声明区分「有/无保证」两组，且**不出现**「本类是线程安全的」这种无限定表述。
- [ ] **contract 头仍 17**（`git diff -- include/agenticdsl/contract/` 为空 +
      `test_sync_pdk_contract.sh` 0 错误）⇒ 未触发停下交回项、无需 PDK 同步。
- [ ] P78 变为可探并补进 `test_mcp_startup_concurrency`；Phase 4.1 遗留 7 标解除。
- [ ] 全量门禁零回归（基线：根 323/323、examples 47/47）。

## Capabilities

- 核心工具表具备**运行期安全增删**，且每轮声明集构建不再与之冲突。
- 把一个「只存在于注释里的假设」升级为**被测不变量**（正向 + 负向双向）。
- 解锁：MCP 运行中 resync 接线、插件运行期注册工具、后续热重载类需求。

## Impact

- **改动面**：`src/common/tools/registry.{h,cpp}` + 新 `tests/test_tool_registry_concurrency.cpp`
  + 既有 registry 测试补断言 + Phase 4.1 侧注释与 P78 守卫 + `AGENTS.md` 并发契约一句。
- **关联 OpenSpec change**：`openspec/changes/2026-12-05-tool-registry-read-safety/`
  （proposal / design / tasks / specs 已建，`openspec validate --strict` exit 0）。
- **与既有决策的关系**：**扩展** `harness-rsi-remove-governance` design D3，
  须替换其「读路径不加锁」那句文档化约束 —— 不是静默违反。
- **风险**：TOCTOU（`has_tool`→`call_tool` 跨快照）不修只声明；写放大 O(N)（N<100 可接受）；
  新成员不得破坏可移动性（用 `unique_ptr<std::mutex>`）。
- **估时**：1.5 天（含 TSan + ASan 双跑与负向对照）。
- **依赖**：无。不依赖 D4 签批、不依赖 4.3/4.4。
