# ADR-0097: 子引擎工具面边界、审批传播与审计安全契约

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
⏳ tracking: pending（change 目录名不含 0097 ⇒ ADR-TRACKING-01 占位；归档后改 shipped）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0090](adr-0090-turn-loop-ownership-cpp-harness.md)（turn loop 归 harness）、[ADR-0092](adr-0092-external-tool-security-defaults.md)（外部工具安全/审批默认）、[ADR-0094](adr-0094-meta-loop-harness-bridge.md)（meta 桥接白名单；2026-12-21 as-built 签批）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C6`、[loop-contracts-observability-2026-12.md](../architecture/loop-contracts-observability-2026-12.md) `L-I3`
**关联 change**: `loop-subengine-policy-audit`（E3 change ✅ **change AC verdict 10/10 pass** 2026-12-24；**ADR V1–V6 按 Verification 标明范围闭合，见 Verification**；实现 commit `c0f525e6`，closeout/archive/收尾 `92f0e506` / `434c9469` / `3d2f0572`（已 push）；归档 `openspec/changes/archive/2026-12-24-loop-subengine-policy-audit/`；验收报告 `.rddf/reviews/loop-subengine-policy-audit-verify.md`，verdict `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit.json`，ABI `.rddf/reviews/loop-subengine-policy-audit-abi.md`；V2/V3/V4 残余由 improvement `loop-subengine-policy-audit-v2-v4-closure` 承接 —— 该 improvement 已于 2026-12-25 交付归档，见下条）｜ `loop-subengine-policy-audit-v2-v4-closure`（E3.5 ✅ 归档 2026-12-25；实现 `86896fd2`，合并/收尾 `1f96892a` / `9f8a85a6`；归档 `openspec/changes/archive/2026-12-25-loop-subengine-policy-audit-v2-v4-closure/`；验收 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-verify-r1.md`，verdict `.rddf/state/verifier/.ac-verdict-loop-subengine-policy-audit-v2-v4-closure.json`，ABI `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`=**breaking**；生效契约 `openspec/specs/loop-subengine-policy-audit-v2-v4-closure/spec.md`）
**AC 映射**: V1 ↔ AC-E3-1｜V2 ↔ AC-E3-2 + **AC-1**（E3.5）｜V3 ↔ AC-E3-3 + AC-E3-7 + **AC-2**（E3.5）｜V4 ↔ AC-E3-4 + AC-E3-8 + **AC-3**（E3.5）｜V5 ↔ AC-E3-5｜V6 ↔ AC-E3-6 + AC-E3-9｜AC-E3-10（治理回填，已回填 2026-12-24）｜E3.5 AC-4（D8 判别力实验，佐证 V2/V3/V4 的证据非假绿）｜E3.5 AC-5（本次 ADR 回填本身，见 `.rddf/reviews/adr-0097-e3-5-backfill-review.md`）。**状态**：V1–V6 按 Verification 标明范围闭合；V3 不含生产父策略接线，V4 不含全局默认 auto-approve，详见各条括注（V2 已于 2026-12-25 由补证闭合：两码四层全链断言）。
**审稿记录**: [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)｜E3 回填审稿：[.rddf/reviews/adr-0097-e3-backfill-review.md](../../.rddf/reviews/adr-0097-e3-backfill-review.md)｜E3.5 回填审稿：[.rddf/reviews/adr-0097-e3-5-backfill-review.md](../../.rddf/reviews/adr-0097-e3-5-backfill-review.md)（oracle 第 1 轮 REJECT → 修正 → critic 第 1 轮 APPROVE_WITH_CONDITIONS → V2 补证 2026-12-25 → oracle 复审 REJECT → 修正 → critic 复审；逐轮结论与处置同文）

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
- [x] **V2 错误码语义**（E3 AC-E3-2 已 pass；E3.5 AC-1 + **V2 补证**（commit `18f0f3d2`，2026-12-25）✅ 已闭合 ⇒ 验收与消融对照见 `.rddf/reviews/adr-0097-v2-evidence-verify.md`）：未允许但已注册的宿主工具返回 `PermissionDenied`；真正不存在的工具返回 `ToolNotRegistered`；错误码能穿透 ADR-0023 信封到达 harness/事件/审计 —— 语义直证 = 受控 registry 的 T7（未注册 ⇒ `ToolNotRegistered`）/ T8（已注册未允许 ⇒ `PermissionDenied` / `denied_by_tool_face`）逐行断言（`tests/test_subengine_policy_matrix.cpp:293-304`）；全链补证 = 两码各走完 harness 四层（`ToolResult.meta.error_code` / tool message / `tool.execution.end` args.error_code / `tool.audit.completed` args+meta.error_code；helper `check_harness_error_code_chain(tool_name, expected_code)`（`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:194-250`）⇒ `ToolNotRegistered`（`:255`）与 `PermissionDenied`（`:264`）各一）；`llama-default` 仅为 `missing_metadata ⇒ PermissionDenied`（ADR-0092 D1）的全链样本，**不构成宿主转发证据**（D4 转发面仍默认关闭）；`error_code==nullopt` 保留 `Unknown` 的负向用例保持（`:154-164`）。
- [x] **V3 审批传播**（E3.5 ✅ 按范围裁决 (a) 限定闭合 2026-12-25 ⇒ 验收报告 AC-2 + verdict `.ac-verdict-loop-subengine-policy-audit-v2-v4-closure.json`（`codebase_commit=86896fd2`、`failed_acs=[]`）；实现 `86896fd2`）：**限定闭合 = 仅证明显式继承（`inherit_parent_policy` + 共享 policy/transport/sink）时的契约层审批传播**；生产 `loop/meta_loop` / `loop/run` / `loop/execute_plan` 仍为 `policy=nullptr, transport=nullptr`（走 `deny_without_parent_policy` fail-closed，**父策略透传通道未建立**，不等于生产父策略传播已接线；D1–D5 未改，E3.5 范围裁决 (a) 明确不新增该通道，残余另立 ADR/change）：父拒绝则子拒绝 —— 真实父子 `DSLEngine` 嵌套链中父策略/共享 transport 对**子调用**作出拒绝 ⇒ 子内工具零执行、`asks==1`、审计 `caller_source` 逐层可辨（`loop/probe:parent` / `loop/run:nested-child`）；需审批调用只询问一次、只审计一次 —— 并发去重 `std::barrier{2}` + 200ms timeout ⇒ `asks==1`、审计 1 次；并行/嵌套审批无死锁 —— barrier + 总耗时 <5s 上限断言；无策略/无元数据/无可答复 transport 时 fail-closed —— 表驱动矩阵既有行（`tests/test_subengine_policy_matrix.cpp`）。
- [x] **V4 默认安全/无逃生口**（E3.5 ✅ 按范围限定闭合 2026-12-25 ⇒ 验收报告 AC-3 + verdict（同上）；实现 `86896fd2`）：非测试路径无 `make_test_auto_callback(true)` 继承（**限已注入契约的子引擎路径**）；生成图不能自签权限；不存在 `uncensored` 开关；无 bus 仍需审计（或有明确事件 sink 替代且可断言）—— 走 `IAuditSink` 备选（不依赖 bus，bus 只是 sink 的一种适配器，`src/common/policy/subengine_contract.h`）：父侧按 invocation 显式注入 `subengine_audit_sink` 时，实际 `loop/execute_plan` / `loop/run` 路径的审计记录对父侧可读（`loop/execute_plan` 五字段齐备：`caller_source` / `tool` / `policy_result` / `trace_id` / `tool_call_id`；`loop/run` 直接断言 `caller_source` / `tool` / `policy_result` 三项，其余两项由统一记录构造保证），模型可见 JSON 不含审计明细，`FailingSink` 证明写失败 fail-closed（`PermissionDenied`）；**未注入时仍是调用期内部 sink**（父侧不可读）；父侧 sink 通道 = 发布面 `ToolCallContext` 追加成员 ⇒ **ABI breaking**（`.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`）；**全局 `DSLEngine` 默认 auto-approve 仍在 `engine.cpp:113,471-476`，本 ADR 范围外**，不因本条闭合而视为已解决。
- [x] **V5 宿主工具默认关闭**（E3 ✅ 已闭合 2026-12-24 ⇒ AC-E3-5；`test_meta_loop_bridge.cpp` `fs/write`/`shell/exec`/`web_search`/`get_weather` ⇒ `ToolNotRegistered`、`calculate` 白名单保持；`loop/execute_plan` builtin 清理负向）：`fs/*`、`shell/*` 默认拒绝的负向测试；`loop/meta_loop` 白名单行为保持；若未来开放转发，必须另有 ADR 与测试（本轮不开放）。
- [x] **V6 迁移与兼容**（E3 ✅ 已闭合 2026-12-24 ⇒ AC-E3-6 + AC-E3-9；design D6 M1–M7 + §6 附录迁移批次清单；旧断言只增不减 `87/0`；ADR-0094 D5/V6：旧 `fs/read` SECTION 保留于 `test_meta_loop_bridge.cpp:711-724`，新增 `fs/write`/`shell/exec` 负向覆盖；contract 4/4、全量 ctest 396/396、独立仓本地构建/ctest/examples、ABI `compatible` `.rddf/reviews/loop-subengine-policy-audit-abi.md`）：子引擎创建路径（`loop/meta_loop`/`loop/run`/`loop/execute_plan`）的迁移清单；旧测试更新并保留回归覆盖；ADR-0094 D5/V6 旧断言迁移说明。

## 后续（不在本 ADR 内）

- 预算/provider/取消/用量 → ADR-0096；错误信封 wire code → ADR-0023 amendment；宿主工具转发 → 独立 ADR；
- 结构化并发/`DomainWorkerPool` 固定 worker 行为变更（若需要）→ 设计 + ADR-0089 D8/ADR-0087 benchmark 评估，不在本 ADR 夹带。
