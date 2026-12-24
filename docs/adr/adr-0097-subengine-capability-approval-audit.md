# ADR-0097: 子引擎工具面边界、审批传播与审计安全契约

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）、[ADR-0092](adr-0092-external-tool-security-defaults.md)（外部工具安全/审批默认）、[ADR-0094](adr-0094-meta-loop-harness-bridge.md)（meta 桥接白名单；2026-12-21 as-built 签批）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C6`、[loop-contracts-observability-2026-12.md](../architecture/loop-contracts-observability-2026-12.md) `L-I3`
**关联 change**: `loop-subengine-policy-audit`（E3 change ✅ **change AC verdict 10/10 pass** 2026-12-24；**ADR V1–V6 仅部分闭合，见 Verification**；实现 commit `c0f525e6`，closeout/archive/收尾 `92f0e506` / `434c9469` / `3d2f0572`（main 本地，push 待用户确认）；归档 `openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/`；验收报告 `.rddf/reviews/loop-subengine-policy-audit-verify.md`，verdict `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`，ABI `.rddf/reviews/loop-subengine-policy-audit-abi.md`；V2/V3/V4 残余由 improvement `loop-subengine-policy-audit-v2-v4-closure` 承接）
**AC 映射**: V1 ↔ AC-E3-1｜V2 ↔ AC-E3-2｜V3 ↔ AC-E3-3 + AC-E3-7｜V4 ↔ AC-E3-4 + AC-E3-8｜V5 ↔ AC-E3-5｜V6 ↔ AC-E3-6 + AC-E3-9｜AC-E3-10（治理回填：ADR 指针/AC 映射 + objective §11 归档条目 + ship commit `[Reverse Indicator]` 段，已回填 2026-12-24）。**状态**：V1/V5/V6 已闭合；V2/V3/V4 未闭合（缺口与证据指针见 Verification 括注）。
**审稿记录**: [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)｜E3 回填审稿：[.rddf/reviews/adr-0097-e3-backfill-review.md](../../.rddf/reviews/adr-0097-e3-backfill-review.md)

---

## 背景与问题

- 所有会创建子 `DSLEngine` 的路径（`loop/meta_loop`、`loop/run`、`loop/execute_plan`）目前只有 `loop/meta_loop` 的白名单隔离；子引擎的 `ApprovalHandler` 默认使用 `make_test_auto_callback(true)`（`src/core/engine.cpp:108-113`）且无 bus。白名单是“工具面隔离”，不是通用策略/审批继承。
- harness 侧的 `exposure_policy`、`approval_gate`、`tool_backend`、`extension_registry` 只在 harness 层生效；子引擎/生成图内没有统一审批/审计。`loop/meta_loop` 当前不转发宿主工具（`fs/*`/`shell/*` 返回 `ToolNotRegistered`），未来若开放转发，审批/审计/权限边界必须先定。
- 设计上的风险：把“工具可见性/工具面三态”与“审批判据”混为一谈会产生假安全；给子引擎留 `uncensored` 逃生口会削弱 ADR-0092 的 fail-closed 边界。生成图也不能自签权限（其 `permissions` 仅 `tool:` 前缀校验，M3 只是命名空间隔离）。
- 需要裁决的是：**子引擎的工具能力边界、审批传播与审计安全契约**；不是决定预算/provider 传播（ADR-0096），也不立即开放宿主工具转发。

## 决策

### D1 — 两条轴分开：工具面 vs 审批面

**轴 1：工具面（child 可看到/可调用哪些工具）**

| 模式 | 语义 | 本轮状态 |
|---|---|---|
| `isolated` | 仅子引擎显式注册的本地工具（当前 `loop/meta_loop` 白名单形式） | ✅ **当前默认** |
| `restricted` | 本地工具 + 显式宿主子集（需 capability/白名单声明） | 定义语义，**本轮不开放** |
| `inherit` | 继承宿主工具面 | 留待未来独立宿主转发 ADR |

**轴 2：审批面（是否继承父审批策略与交互 transport）**

- 独立于工具面，不能用工具面三态代替；由宿主/上下文显式声明是否继承父 `IExecutionPolicy` 与交互 transport。
- 审批一律服从 ADR-0092：`IExecutionPolicy` + 工具注册表元数据 + 交互 transport；**无策略、无注册元数据、无可答复 transport ⇒ fail-closed**。
- `exposure` 只负责可见性，不负责审批；不得把 exposure 当审批开关。

### D2 — 生成图不得自签权限

- 生成图节点自声明的 `permissions` 不产生能力授权；权限/审批元数据只能取自注册表（`ToolMetadata.approval` 等）与父策略。
- 生成图内工具调用与子引擎直接调用走同一策略检查；`/dynamic/**` 命名空间隔离不等于安全沙箱。

### D3 — 默认安全、无 `uncensored` 例外

- 默认工具面 = `isolated`，默认审批 = 按 ADR-0092 fail-closed；旧测试夹具的 `make_test_auto_callback(true)` 不得被非测试路径继承。
- **禁止引入通用的 `uncensored` 逃生口**（现状代码中不存在该开关；以 grep/负向测试确保不引入）；既有 yolo 行为若保留，只能由父策略显式决定，不能由子引擎另开例外。
- 无 bus 不等于免审计；子引擎危险调用必须产生审批/审计事件（可断言字段至少含：调用方/来源、工具名、策略结果、`trace_id`、`tool_call_id`/request id 等）。

### D4 — 宿主工具转发默认关闭；开放另立 ADR

- 本轮重申并保持**宿主工具转发默认关闭**（`loop/meta_loop` 仍为本地白名单；`fs/*`/`shell/*` 等默认拒绝有负向测试）。
- 未来如需开放宿主工具转发，必须另立 ADR 处理：能力授权模型、审批/审计归属、防递归/深度限制、并发与生命周期、`PermissionDenied` vs `ToolNotRegistered` 的语义区分。
- 未允许但已注册的宿主工具返回 `PermissionDenied`；真正不存在的工具才返回 `ToolNotRegistered`（错误码需能穿透 ADR-0023 amendment 的信封；见 ADR-0023 amendment）。

### D5 — 范围与回滚

- 适用范围：所有被 loop 工具/子图创建的子 `DSLEngine`（`loop/meta_loop`、`loop/run`、`loop/execute_plan` 及后续子引擎路径）。显式 legacy 路径的旧行为如需过渡保留，必须登记为受期限的例外，默认仍取安全侧。
- 回滚**只能退到更严格的 `isolated`/fail-closed**，不得回滚到 inherit/auto-approve/uncensored。
- 与 ADR-0094 D5 的关系：保持“不转发宿主工具”；本 ADR 把该临时白名单边界升级为通用策略/审批契约，并在后续宿主转发 ADR 中再扩展。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 工具面 `isolated` 默认 + 独立审批面（ADR-0092 fail-closed）+ 审计 + 宿主转发默认关闭** | ✅ 采纳 | 安全默认；两轴清晰；与 ADR-0092/0094 一致可测 |
| B. 单一 `inherit/restricted/isolated` 三态同时充当工具面与审批判据 | ❌ 否决 | 会产生“工具可见=已审批”的假安全；审批还依赖元数据/transport/策略 |
| C. 子引擎默认 `inherit` + auto-approve（沿用当前测试回调） | ❌ 否决 | 与 ADR-0092 fail-closed 冲突；深组合下父拦子放 |
| D. 保留通用 `uncensored` 逃生口 | ❌ 否决 | 绕过父策略与审计；不可审计/不可治理 |
| E. 本轮直接开放宿主工具转发 | ❌ 否决 | 能力授权/审批/审计/防递归/并发/生命周期未裁决；扩大攻击面 |
| F. 声明生成图 permissions 自签即可授权 | ❌ 否决 | 生成图不可信输入；审批元数据只能来自注册表/父策略 |

## 后果 / 代价

**正面**
- 子引擎/生成图有明确安全默认与可测边界；父策略拒绝可传播到子调用；
- 审批/审计可追溯（策略结果、工具、trace）；错误语义可区分权限拒绝与工具不存在；
- 为未来开放宿主工具提供清晰的前置决策清单。

**负面 / 风险**
- 隔离默认会限制 meta-loop 在真实任务中的能力（宿主工具不可用）——这是阶段性的安全取舍；
- 需要迁移旧子引擎测试/示例（尤其依赖 auto-approve 或默认工具面的路径）；
- 审批面与 transport 组合状态多，必须表驱动测试防漏；并行/嵌套审批需防死锁；
- 若旧 legacy 路径保留过渡例外，需登记期限与审计，避免长期后门。

**回滚**
- 仅回退到更严格（`isolated`/fail-closed）；不恢复 auto-approve/uncensored；不通过放宽策略解决兼容。

## Verification（可勾选验收判据）

- [x] **V1 两轴表驱动测试**（E3 ✅ 已闭合 2026-12-24 ⇒ `.rddf/reviews/loop-subengine-policy-audit-verify.md` AC-E3-1；design §4 规范真值表 T1–T26，26 行 ≥20；`tests/test_subengine_policy_matrix.cpp` 表驱动逐行断言行 id）：工具面（isolated/restricted/inherit；本轮 isolated 为默认）× 审批面（继承/不继承/缺失策略/无 transport）× 元数据（有/无审批要求）× transport（可答复/不可答复）的正反向矩阵。
- [ ] **V2 错误码语义**（change AC-E3-2 已 pass；**ADR V2 未闭合**：`loop/execute_plan` / `loop/run` 子引擎失败仍折叠为 `Unknown`（`pdk_entry.cpp:552-554,1240-1244`）；矩阵测试用单点映射函数自造观测码，缺 `PermissionDenied`/`ToolNotRegistered` 经 harness tool message / `tool.execution.end` / `tool.audit.completed` 的三端点 E2E 断言）：未允许但已注册的宿主工具返回 `PermissionDenied`；真正不存在的工具返回 `ToolNotRegistered`；错误码能穿透 ADR-0023 信封到达 harness/事件/审计。
- [ ] **V3 审批传播**（change AC-E3-3 + AC-E3-7 已 pass；**ADR V3 未闭合**：T16/T19 仅单 `NodeExecutor` 设 origin 标签、未构造真实父子嵌套调用链；T18 为四独立 executor + `join()`、无确定性 barrier/超时；三条 loop 创建路径统一 `policy=nullptr,transport=nullptr`，缺真实父策略传播 E2E）：父拒绝则子拒绝；需审批调用只询问一次、只审计一次；并行/嵌套审批无死锁；无策略/无元数据/无可答复 transport 时 fail-closed。
- [ ] **V4 默认安全/无逃生口**（change AC-E3-4 + AC-E3-8 已 pass；**ADR V4 未闭合**：实际 loop 创建路径的 `InMemoryAuditSink` 由 `pdk_entry.cpp:245` 临时创建、父侧无可读引用/事件导出 ⇒「无 bus 仍审计且可断言」仅有手工注入 seam 的单测证据；全局 `DSLEngine` 默认 auto-approve 仍在 `engine.cpp:471-476`，本切片范围外）：非测试路径无 `make_test_auto_callback(true)` 继承（**限已注入契约的子引擎路径**）；生成图不能自签权限；不存在 `uncensored` 开关；无 bus 仍需审计（或有明确事件 sink 替代且可断言）。
- [x] **V5 宿主工具默认关闭**（E3 ✅ 已闭合 2026-12-24 ⇒ AC-E3-5；`test_meta_loop_bridge.cpp` `fs/write`/`shell/exec`/`web_search`/`get_weather` ⇒ `ToolNotRegistered`、`calculate` 白名单保持；`loop/execute_plan` builtin 清理负向）：`fs/*`、`shell/*` 默认拒绝的负向测试；`loop/meta_loop` 白名单行为保持；若未来开放转发，必须另有 ADR 与测试（本轮不开放）。
- [x] **V6 迁移与兼容**（E3 ✅ 已闭合 2026-12-24 ⇒ AC-E3-6 + AC-E3-9；design D6 M1–M7 + §6 附录迁移批次清单；旧断言只增不减 `87/0`；ADR-0094 D5/V6：旧 `fs/read` SECTION 保留于 `test_meta_loop_bridge.cpp:711-724`，新增 `fs/write`/`shell/exec` 负向覆盖；contract 4/4、全量 ctest 396/396、独立仓本地构建/ctest/examples、ABI `compatible` `.rddf/reviews/loop-subengine-policy-audit-abi.md`）：子引擎创建路径（`loop/meta_loop`/`loop/run`/`loop/execute_plan`）的迁移清单；旧测试更新并保留回归覆盖；ADR-0094 D5/V6 旧断言迁移说明。

## 后续（不在本 ADR 内）

- 预算/provider/取消/用量 → ADR-0096；错误信封 wire code → ADR-0023 amendment；宿主工具转发 → 独立 ADR；
- 结构化并发/`DomainWorkerPool` 固定 worker 行为变更（若需要）→ 设计 + ADR-0089 D8/ADR-0087 benchmark 评估，不在本 ADR 夹带。
