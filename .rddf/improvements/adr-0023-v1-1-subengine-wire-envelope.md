---
revision_count: 1
last_feedback_id: feedback-20261229-001
last_feedback_at: '2026-12-29T09:02:22+00:00'
feedback_status: resolved
状态: "✅ **已完成并归档**（2026-12-30 归档）"
---

# adr-0023-v1-1-subengine-wire-envelope

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling-debt
**主题**: ADR-0023 v1.1 V1 子引擎内部工具失败 wire code 丢码修复 + 6 码全链断言（含实现修复）
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-30 归档：实现 commit `52aaeb49`；归档收尾 commit `c2d0e048`；验收 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md`；归档 `openspec/changes/archive/2026-12-30-adr-0023-v1-1-subengine-wire-envelope/`）

## metis 结论（2026-12-29 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真目标 = 给 `ExecutionResult` 边界补 **wire string 第二载体**（6 码字面只是样例）；并撞上三处隐藏冲突：① ADR-0094 D3 的允许面字面写「其余保持 nullopt」；② `is_retryable()` 会从 true 翻 false（`execution_result.h:31-35`）；③ ADR-0098 D2 消融判据要求拒绝路径仍走 `ToolCallDeniedError`。另有安全边界：**不得**为造 6 码给 `pdk_entry` 加测试探针缝或让子引擎转发父工具（撞 ADR-0097 D4） | P0-1/2/3/8（写死载体、通道、权威源、is_retryable 选 (b) 不改语义）；Out of Scope 明禁测试缝；P0-4 分层矩阵（不做桥接 6/6 声称） |
| 歧义（P0） | ① 两个同名 `ExecutionResult`（`src/core/types/execution_result.h:19-48` 与 `src/modules/scheduler/execution_session.h:92-100`）都要改且新字段须**追加末尾带默认值**（多处以聚合初始化构造，`topo_scheduler.cpp` 多处）；② 异常通道（裸 `runtime_error` → 须 typed 派生异常带 wire；禁嗅探 message；`[RETRY]`/`[ABORT]` 文本与 `Skip` 行为逐字保留）；③ 「wire 信封权威」精确含义（meta 胜 typed、typed fallback；控制流码 = `string_to_error_code(wire)`）；④ 「wire 非空」不得把 `"Unknown"` 当原文；⑤ 无码时 pdk_entry 仍输出 `"Unknown"`（兼容 examples 断言 `test_subengine_error_code_e2e.cpp:163`）；⑥ `error_code_normalized` 修前修后无差异（不应写成成就）；⑦ backend/no-backend 投影表（**无后端无 `tool.audit.completed`**）；⑧ **6 码 × 真桥接不可满足**（`pdk_entry` 工具集封闭：仅 `InvalidParams`（`:374`/`:549,:553`）与 `Cancelled`（`:579`）可达 wire 路径；`ProviderNotConfigured` 需 resolver 翻空或 pre-run guard；`ToolNotRegistered`/`PermissionDenied`/`BudgetExhausted` 只走既有窄路径） | 逐条落进「P0 设计裁定」8 条 + AC-2/3/4/5 |
| 歧义（P1） | ① `pdk_entry` 三处输出点实为 2 处实现（`child_result_error_code` `:194-199` 被 `:655-657`/`:1365-1367` 调用 + inline `:863-869`）；② 根 `tests/` 触达 `pdk_entry` 需 `dlopen libLoopAgent.so` + `-Wl,--export-dynamic`（`tests/CMakeLists.txt:326`）+ `LoopAgent` 构建依赖（先例 `test_loop_parent_policy_propagation.cpp:467-477`）；③ 既有断言是否允许改（4 个候选：`test_default_approval_surface.cpp:277-278`、`test_llm_tool_protocol.cpp:436`、`test_node_executor_caller_layer.cpp:209`、`test_execution_result_error_taxonomy.cpp:49-76`，预期保持不动） | 写进「边界与夹具约束」+ AC-4/AC-9/AC-11；既有断言改动一律列名附理由、禁止放宽 |
| AI slop 风险 | ① 窄路径冒充新路径（未注册工具/`llama-default` 缺元数据修复前已绿 ⇒ 须消融证明）；② 只测 5 个枚举码漏 `ProviderNotConfigured` 扩展码；③ `find(code)!=npos` 子串断言；④ 只测单层；⑤ 断言「非空/是字符串」放过 `"Unknown"`；⑥ 为绿改既有断言/打 `SKIP`/`[.]`/`[!shouldfail]`/`must_realllm`；⑦ 加枚举值绕过 wire 串；⑧ 加测试缝扩大生产面；⑨ no-backend 路硬写 audit 断言靠跳过变绿；⑩ 无消融/无 `ok=true` 负向行 | AC-1（枚举零新增）、AC-5（精确 parse 等值 + 禁止 substring + audit 计数显式 0）、AC-6（消融）、AC-11（无豁免标签）、AC-13（任意扩展码）、AC-5 末（`ok=true` 负向行） |
| 缺失的验收标准 | 缺：枚举零新增 / 载体与编译 / 权威源 4 测试 / `pdk_entry` 输出 5 点 / 分层矩阵 / 负向行 / 消融 / normalized 回归 / is_retryable 锁定 / 全量门禁 / 零触碰 / 默认门禁注册 / 加固行 / 不代勾 | 落为 **AC-1..AC-14**（逐条可机判） |
| 边界情况 | `Retry`/`Abort` 文本被 `topo_scheduler.cpp:287` `process_jump` 依赖；`Skip` 不产码不纳入 6 码；meta/typed 冲突与「typed nullopt 但 meta 有码」；`ok=true` 路径不得带码（`tool_result.h:446-453,544-549`）；`terminated_by_budget` 优先（`pdk_entry.cpp:854-865`）；`ToolCallDeniedError` 捕获顺序（`execution_session.cpp:364`）；预算准入分支不动；两处 `handle_tool_errors` 调用点（`:496` stream / `:562`）；**`execution.failed` 二次丢码**（`node_executor.cpp:1196-1199` 用 typed 重建）与 **`engine.cpp:645-656` `to_tool_result` 硬写 Unknown** ⇒ 列已知残余；`error_code_normalized`；异步 drain；多调用批次按 index；`audit.completed` 仅 backend；child 工具审批元数据须显式配 | 写进「边界与夹具约束」+「已知残余」 |
| 建议修改 | P0 8 条 / P1 7 条 / P2 3 条 | P0 全采纳（P0-4 用方案 A、P0-8 用 (b)，另两条替代需 architect）；P1 全采纳；P2-16（ADR-0094 兼容注记）留作后续 architect 侧，不属本切片 |

## architect 裁决映射（2026-12-29 · commit `d5163bd8`）

本轮按 architect 裁决 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md`（§一 Q1–Q4 / §四 / §六.1）同步本提案。
裁决来源 = planner 立项时 metis 1 轮列出的两处开放点（P0-4 / P0-8「须先得 architect 裁决」）。
裁决本身经 **metis → oracle（第 1 轮 REJECT → 重写 → 复审 APPROVE）→ critic（APPROVE_WITH_CONDITIONS / 0 BLOCKER）** 审。

| 本提案原表述 | 裁决后 | 依据 |
|---|---|---|
| P0-4 = 分层矩阵（层①/②/③ 各自证明）；层② 声明「其余 4 码不得写成桥接 wire 断言」 | **改为方案 A′**（无 seam 真桥接**单 run** 端到端矩阵：5 码 wire 路径 + 1 码预算入口 + 负向行 + 辅助行） | 裁决 §一 Q1 / §二 2.1（5 码 pre-fix 全 `Unknown` 实测） |
| P0-8 = (b)，但带「若改选 (a) ⇒ 须先得 architect 裁决」 | (b) **确认保留**（wire-only）；论证按 §一 Q2 **修正**；**移除**「须先得 architect 裁决」标注 | 裁决 §一 Q2（ADR-0094 `:57` 是当时「允许改动面」白名单、非永久契约；ADR-0098 D2 已写 typed） |
| 「6 码 × 真桥接不可满足」（Why 段） | **被实测推翻**：5 码可无 seam 构造；`BudgetExhausted` 例外（`extract_agenticdsl_block` 丢 `/__meta__`） | 裁决 §二 2.1 |
| 残余 = `execution.failed` + `to_tool_result` | 收敛为 **R1**（`to_tool_result`）+ **R2**（`is_retryable` 未修）；`emit_failed` **纳入**本切片 | 裁决 §一 Q3 |

**AC 集变化**：metis 立项时为 **AC-1..AC-14** ⇒ 同步后为 **AC-1..AC-19**（新增 AC-15 `emit_failed` / AC-16 fork /
AC-17 流路径两调用点 / AC-18 typed-only fallback 根树断言 / AC-19 ABI 判定文档 + 残余 R1/R2 列名）；AC-2/3/4/5/6/8/9/10/11/13
按裁决 §六.1 逐项改写。

**metis 预算说明**：本 improvement 的 metis gap 分析预算为总计 1 轮（立项时已用尽）。本轮同步是
「architect 已裁决内容的确定性映射」，**不构成新一轮设计前 gap 分析** ⇒ 不再调 metis；裁决对原 metis 六面的
逐条处置见裁决记录 §七.1（P0-1..P2-13 全部并入 §一 Q1–Q4 / §四 / §六）。

⚠ **留档（裁决 §7.3 读法分歧）**：若后续认定 V1 ④ 括注「6 码工具信封来源」必须解释为 6/6 均源自子引擎内部
`handle_tool_errors` 内层信封 ⇒ A′ 不能闭合 V1 ⇒ 须走 **v1.2 amendment**（issue + 作者批准 + 24h cooling-off）。
本提案**不**预设该结论。

**`<change-base>` 定义** = **builder 开工基线** = **planner 本轮补段提交之后的 main `HEAD`**，由 builder 在 P0 重入时
以 `git rev-parse HEAD` 实测记录（**不得**在提交信息里写死自己的哈希 —— commit 无法含自身 SHA）。
基线须已包含 ADR `:90` 裁决追加注（该注已在 architect 裁决提交 `d5163bd8` 落盘，早于本基线）。
AC-1 / AC-10 的 `git diff <change-base>..HEAD` 一律以**文件级 pathspec**执行
（**禁** `:90-94` 之类假 pathspec ⇒ 恒空 ⇒ 假绿）。

## Why

**要解决什么问题**：ADR-0023 v1.1 amendment 的 **V1（端到端错误码）** 是 5 条验证判据里**唯一仍未勾选**的一条
（V2–V5 已于 `981a6f35` 勾 `[x]`，V1 保持 `[ ]`，见 `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90`）。
V1 ①② 两段已证，但 **③ 段（子引擎 → 桥接 → harness 端到端）未闭合且含真实丢码实现缺口**（非纯测试缺口）：
子引擎内部工具以错误信封返回失败码时，六码全部被洗成 `"Unknown"`。

**根因链（实测锚点，as-of `981a6f35`）**：
1. 子引擎内部工具失败时，wire 码在 **信封** `meta.error_code`（ADR-0023 v1.1 D2 canonical 源）；`ErrorCode` 枚举
   **不含** `ProviderNotConfigured`（扩展码，D1 禁止新增枚举值）。
2. `NodeExecutor::handle_tool_errors`（`src/modules/executor/node_executor.cpp:1187-1215`）**只读 typed 枚举**
   `result.error_code.value_or(ErrorCode::Unknown)`（`:1188`），**不读** `meta.error_code`；`:1203-1214`
   只特判 `Retry`/`Abort`/`Skip`，其余以裸 `std::runtime_error`（`"Tool '…' failed: …"`，`:1214`）抛出。
3. `ExecutionSession` catch（`src/modules/scheduler/execution_session.cpp:358-366`）：只对 `ToolCallDeniedError`
   走 `map_denial_to_error_code`（`:364-365`），裸 `std::runtime_error` ⇒ `error_code = nullopt`。
4. `ExecutionResult::error_code` 是 `std::optional<ErrorCode>`（`src/core/types/execution_result.h:24`）——
   **没有 wire 字符串载体**（`execution_session.h:92-100` 的同名结构亦然）。
5. `pdk/loop_agent/src/pdk_entry.cpp` 三处输出 `"Unknown"` 兜底：`child_result_error_code()`（`:194-199`，被
   `:655-657` 与 `:1365-1367` 调用）、桥接处 inline（`:863-869`）。
6. 下游 `extract_error_fields`（`src/core/types/tool_result.h:170-178`）读到非空 `"Unknown"` ⇒ 视为已有 wire code。

**为什么现在做**：ADR-0023 v1.1 已生效（2026-12-28），V1 是其最后一条未勾判据；objective
`objective-loop-runtime-hardening.md` 的 done-when #4「ADR-0023 v1.1 V1–V5 全部有证据」因此**仍未达成**。
性质 = **需实现修复 + 补测试**（非零生产改动），须按 Gate 5 立独立 improvement + openspec change。

**既有证据为何不推及 V1（窄路径）**：已证跨层样本均为窄路径 —— 外层 pre-run guard（`pdk_entry.cpp:812-815`）、
`deny_tool_call` typed `ToolCallDeniedError` 策略拒绝（`node_executor.cpp:1149-1184` → `execution_session.cpp:364-365`）、
预算准入特判（`execution_session.cpp:270-303`）；examples 树用例（`test_meta_loop_bridge.cpp:1132-1202`、
`test_subengine_error_code_e2e.cpp:255,264`）亦属此类且 **CI 默认 `AGENTICDSL_BUILD_EXAMPLES=OFF` 不构建**。

**可行性事实（2026-12-29 architect 裁决实测更新）**：原「6 码 × 真桥接不可满足」判断**已被 scratch 实测推翻**
—— `pdk_entry` 桥接工具集虽封闭（无探针注册缝），但**嵌套 `loop/execute_plan` 可无 seam 驱动 5 码 wire 路径**
（实测见裁决 §二 2.1，修复前 5 码全 `"Unknown"`）；`BudgetExhausted` 因 `extract_agenticdsl_block`
（`pdk_entry.cpp:486-505`）丢 `/__meta__` 而**不可**经 `loop/execute_plan` 构造，改走 `loop/run` + 模板预算
（pre-fix 已绿 ⇒ 非 wire 判别力）。⇒ 采用**方案 A′**（无 seam 真桥接单 run 端到端矩阵，见下 P0-4），
**不**加测试 seam（ADR-0097 D4）。

## What Changes

### P0 设计裁定（写死，防实现分叉）

1. **wire 载体**：**两个** `ExecutionResult`（`src/core/types/execution_result.h:19-48` 与
   `src/modules/scheduler/execution_session.h:92-100`）各在**成员末尾**追加带默认值的
   `std::optional<std::string> wire_error_code = std::nullopt;`（与 `ToolResult.meta.error_code` 对称）；
   `ExecutionSession::execute_node` 捕获路径与 `topo_scheduler.cpp:288-290` 的 `!success` 失败分支按 P0-9 **显式拷贝**；
   `terminated_by_budget` 分支（`:279-284`）与其它出口按 P0-9 一律 **`nullopt`**（预算码是 typed 入口，无 wire）；
   `ExecutionResult` 多处以聚合初始化构造（`topo_scheduler.cpp` 多处 + 其它）⇒ 新字段须带默认值且不改变既有
   成员顺序。成功结果恒 `nullopt`。
2. **异常通道**：`node_executor.h` 新增 `std::runtime_error` 派生的 typed 异常（携带 wire 串）；`handle_tool_errors`
   的 `default` 分支抛它；`ExecutionSession` 用 `dynamic_cast` 分类（**禁嗅探 message**，ADR-0094 D3），
   **catch 顺序**：`ToolCallDeniedError` 先判、新异常其次；`Retry`/`Abort` 的 `[RETRY]`/`[ABORT]` 文本与
   `Skip` 行为**逐字保留**（`topo_scheduler.cpp:287` 的 `process_jump(session_result.message, …)` 依赖 message 形状）。
3. **权威源与冲突**：wire 取 `result.meta["error_code"]`（或经 `extract_error_fields(result.to_json())` 按
   `tool_result.h:170-175` 顺序），typed 枚举作 **fallback**；冲突时 meta 胜（D2）；`switch` 的控制流码 =
   `string_to_error_code(wire)`（`Retry`/`Abort`/`Skip` 特判保持原样；`Skip` 不在 6 码内、不产码）；非特判码一律走
   「带 wire 的通用失败异常」。
4. **端到端矩阵 = 方案 A′（无 seam 真桥接单 run 端到端矩阵）**（**废弃**原「分层矩阵」；亦**不做**测试 seam）：
   - **被测件** = `pdk_register_tools` 注册的真实 `loop/execute_plan` / `loop/run` 工具，跑在真实 `execute_tool_calls`
     下（no-backend 直连 + backend 用 `CoordinatorBackend` 包真实 `ToolCoordinator`），**同一次调用**自
     `execute_tool_calls` 的入参 `plan` / 工具标量，走完：外层 `pdk_entry` 桥接 → Child 1 `handle_tool_errors`
     （`meta.error_code` 权威）→ Child 1 `ExecutionSession`（只写 `wire_error_code`）→ Child 1 `topo_scheduler`/
     `DSLEngine::run` → `child_result_error_code` → 外层桥接 JSON → 外层 `execute_tool_calls`/`ToolCoordinator` →
     `tool message`（`meta.error_code`）+ `tool.execution.end` +（仅 backend）`tool.audit.completed`（data+meta）。
     **同一测试同时断言两端产出等值**（消除层间接缝盲区）。
   - **6 行矩阵（码 → 构造 → 修复前实测 → 性质）**（构造细节见裁决 §2.1，含嵌套两约束）：

     | 码 | 构造 | 修复前实测 | 性质 |
     |---|---|---|---|
     | `InvalidParams` | 外层 `plan` = 单节点 `tool_call loop/decide_react` 不带 `response`（`pdk_entry.cpp:374`） | `Unknown` | wire 路径（消融红点） |
     | `Cancelled` | 单节点 `loop/process_task`（带 `task_id`/`input`）+ Mock `generate` 返回 `LLMError::Code::Cancelled`（`:579`） | `Unknown` | wire 路径（消融红点） |
     | `ProviderNotConfigured` | 单节点 `loop/process_task` + **计数 resolver**（第 1 次外层 `:597` 返回 `&mock`、后续 `:555` 返回 `nullptr`）⇒ 命中 `:558` 内层信封（**不得**用「resolver 恒 nullptr 直接调外层桥接工具」——那是 `:600` pre-child guard，pre-fix 已绿） | `Unknown` | wire 路径（消融红点） |
     | `ToolNotRegistered` | 外层 `plan` 单节点调本地 `loop/execute_plan`，内层 `plan2` = `tool_call foo/not_registered`（嵌套信封转换） | `Unknown` | wire 路径（消融红点） |
     | `PermissionDenied` | 同上，内层 `plan2` = `tool_call llama-default`（missing_metadata 先例 `test_subengine_error_code_e2e.cpp:148`） | `Unknown` | wire 路径（消融红点） |
     | `BudgetExhausted` | **入口不同（实测）**：`loop/execute_plan` 的 `extract_agenticdsl_block` 只取首个 yaml 块重包为 `/main`（`pdk_entry.cpp:486-505`）⇒ `/__meta__` 预算经该入口不可达；改用 **`loop/run` + 临时 loop 目录模板 `/__meta__ execution_budget.max_nodes: 0`** | `BudgetExhausted`（pre-fix 已绿） | **非 wire 判别力**（预算 typed 入口） |

   - **`BudgetExhausted` 的诚实定位**：它**不是** wire 信封丢码路径（无子引擎工具返回该码；预算入口是 typed）⇒
     不计入「修复前必须红」的消融红点；其 V1 证据 = **预算入口经同一 harness 链「子引擎→工具（loop/run）→
     ToolCallExecutor/ToolCoordinator→harness→三投影」保留 `BudgetExhausted`**（pre-fix 已可，纳入断言防回归）。
     **必须如实写**：这不是 wire 修复的判别力测试。若要求「预算码也走子引擎内部工具信封」⇒ 需 seam（撞
     ADR-0097 D4）或 v1.2 amendment —— 本轮**不做**。
   - **辅助行（非 V1 必需，但用于锁 wire 载体/任意性）**：① 自建 `DSLEngine` + 子引擎 registry 探针工具
     返回信封失败 ⇒ `ExecutionResult.wire_error_code == code`（含 `BudgetExhausted` 等 6 码 + 任意非枚举扩展码）；
     ② 任意非枚举扩展码（如 `"VendorProprietaryCode"`）：自建 `DSLEngine` wire 载体 + 父侧探针工具经
     `execute_tool_calls` 三投影（真实桥接工具集封闭 ⇒ 扩展码只能以此证明「任意 wire 串无损」）。
   - **禁冒充 pre-child guard**：`pdk_entry` 桥接 handler **直接 pre-child 返回**的路径（`:600`、`:1104-1122`、
     `:1182-1193`、`:1215-1229`、`:812-815` 等子引擎未运行）**不得**冒充「子引擎内 `handle_tool_errors` wire 路径」；
     每个桥接用例须提供**子引擎确已运行证据**（修复前 `Unknown` 消融红点 + 错误文案含
     `Node execution failed: Tool '…' failed:` 形态）。
   - **不改 V1 判据句、不加测试 seam、不设 v1.2**（前提 = 上述 A′ 实证成立；若后续证伪则走 v1.2，见裁决 §三否决 C）。
5. **backend / no-backend 投影表**：**backend** = 注入 `IToolExecutionBackend`（`ToolCoordinator` 路径）⇒
   message + end + `tool.audit.completed`；**no-backend** = 直连 registry（`execute_tool_calls(..., nullptr)`）⇒
   message + end，且**显式断言 `tool.audit.completed` 计数 == 0**（`tool_call_executor.h:366` `emit_here` 语义 +
   audit 只在 `tool_coordinator.cpp:865-893` 发）。**删掉**「两路都断言 audit」的表述。
6. **断言来源与强弱**：tool message 必须从 `batch.tool_messages[i].content` 经 `nlohmann::json::parse` 后精确比对
   `["meta"]["error_code"]`（**禁** substring、**禁**手调 `make_tool_message` 代替链路）；end 取
   `ev.payload.data["error_code"]`；audit 取 `ev.payload.data["error_code"]` 与 `ev.payload.meta["error_code"]`；
   订阅后须 `bus->wait_for_drain()`；计数断言 == 1；每行 `INFO("row=" << code)` + `REQUIRE` 精确等值 +
   `REQUIRE(code != "Unknown")`。
7. **`error_code_normalized` 降级为回归断言**：读代码 `ensure_error_envelope` 只在 wire 为空时置位
   （`tool_result.h:551-562`），修复前 `"Unknown"` 是非空 wire ⇒ 不置位；修复后真实码 ⇒ 也不置位 ⇒ **两条路径结果相同，
   无观测差异**。⇒ 只断言「6 码失败结果 `meta` 不含 `error_code_normalized`」+ 既有 `tests/test_tool_result.cpp:394-400`
   仍绿；**不得**写成「修复后留痕恢复」。
8. **`is_retryable()` 决议 = (b) wire-only**（architect 裁决 §一 Q2 **已确认**；**无待裁决项**）：
   `ExecutionSession` 捕获新 typed 异常时**只写 `wire_error_code`**、**不写** typed `error_code`（保持 `nullopt`；
   除既有 `ToolCallDeniedError`/预算分支）⇒ `is_retryable()` 对子引擎信封失败**仍为 `true`**（与修复前裸异常一致）。
   `error_code.has_value() == false` 是**实现隔离断言**，**不是** V1 语义成就。
   **论证修正**（原论证失实，已改）：`adr-0094:57`「其余保持 `nullopt`」是 **ADR-0094 当时的「允许改动面」白名单**，
   不是永久全局契约；后续 ADR-0098 D2 已让 `ToolCallDeniedError` 经 `map_denial_to_error_code` 写 typed
   `PermissionDenied`/`InvalidParams`/`Cancelled`（`execution_session.cpp:364-365` → `tool_result.h:270-285`），
   `is_retryable` 翻转是 ADR-0098 D2 **显式批准的迁移**而非禁区。选 (b) 的理由 = **最小爆炸半径**：
   本切片只承诺「wire 字符串载体无损」，**不**修 `ExecutionResult` typed mirror 与 `is_retryable()` 语义；
   (a) 可选但须另做完整设计（含 `is_retryable` 期望表与既有断言迁移）⇒ 本轮不做。
9. **传播与真值表（写死，防分叉）**：
   - **显式拷贝硬约束**：`topo_scheduler.cpp:288-290` **显式**拷贝
     `r.wire_error_code = session_result.wire_error_code;`（四参聚合初始化 `r{false, …}` 后再赋 `error_code` 处；
     **编译通过不算数**）。
   - **`terminated_by_budget` 分支**（`topo_scheduler.cpp:279-284`：`success=true` + typed `BudgetExhausted`）
     ⇒ **`wire_error_code = nullopt`**；`dispatch_ready_nodes`/`finalize_execution`/其它 `ExecutionResult` 出口
     一律 `nullopt`（`topo_scheduler.cpp:743-746,753-756,777-778`）。`DSLEngine::run` 原样透传
     （`engine.cpp:469-473`，不改）为验收点。
   - **fork 分支丢码纳入本切片**（原 `execute_single_branch` `topo_scheduler.cpp:534-537` 对 `!session_result.success`
     抛裸 `std::runtime_error` ⇒ 丢 `wire_error_code`/`error_code`，一路逃出 `run_main_loop`/`execute` → pdk_entry
     catch ⇒ `Unknown`）：**要求**改为保留 wire 的 typed 异常（可复用 node_executor 新 typed 异常），并在
     `TopoScheduler` 入口转为 `ExecutionResult{success=false, message=…, wire_error_code=…}`。若与既有 fork 断言冲突
     ⇒ **回 architect 确认**（**不得静默改既有断言**）。
   - **`pdk_entry` 三入口真值表（写死）**：
     - `child_result_error_code(r)` 优先级 = **`wire_error_code`（has_value 且非空）→ `r.error_code`（typed fallback，
       `error_code_to_string`）→ `"Unknown"`**；**inline `:863-869` 改走同一 helper**（不得两处逻辑分叉）。
     - `run_execute_plan`（`:652-663`）：`ok = result.success`；`success = result.success`；
       `error_code = result.success ? null : child_result_error_code(result)`；
       `error` 仅 `!success && !message.empty()`（既有）。
     - `run_meta_loop`（`:853-871`）：`ok = result.success && !terminated`；`terminated ⇒ code="BudgetExhausted"`（既有）；
       其余 `!result.success ⇒ child_result_error_code(result)`（改：原为只读 typed）。
     - `loop/run`（`:1362-1368`）：`ok = success = result.success`；error_code 三元式同上；
       `error = result.success ? "" : message` **保留既有空串语义**（不得 blanket 要求「ok=true 无 error 键」）。
     - **`terminated_by_budget` 优先 `BudgetExhausted` 只在 `run_meta_loop` 一处成立**（其余两入口 `success=true`
       ⇒ `ok=true, error_code=null`，**不得**要求 `BudgetExhausted` 与 `ok=true` 同现）。
     - 三处 catch 块（`:664-666`、`:889-891`、`:1401-1407`）保持 `"Unknown"`；**非信封异常不伪造 wire**
       （保持 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:154-163` 语义）。
     - **沿用顶层 `error_code` 字段**（ADR-0023 v1.1 D3 允许 + D2 优先级 2 兼容位）；**不新增** `meta` 字段
       （显式决定：避免改 JSON 外形与既有断言；不假装已走 D1 canonical 写入）。
10. **`emit_failed` 纳入（定性 = 防御性加固）**：`node_executor.cpp:1191-1200`；**实现写死**：
    `auto tr = ToolResult::error(ctrl_code, err_msg, extras); tr.meta["error_code"] = wire;`（防 `tool_result.h:382`
    以枚举字符串覆写传入的 meta）；断言读 `ev.payload.meta.value("error_code")`（`BusEvent.payload` 即 `ToolResult`），
    测试须**显式注入 bus**（`DSLEngine` 无 bus 时不可观测）。**不**以本项充当 V1 外层审计证据（生产桥接子引擎无 bus）。
11. **已知残余（唯一一份，各处逐字一致）**：
    - **R1** `src/core/engine.cpp:645-656` 的 `to_tool_result`（`UserSession` 路径；不在 V1 枚举的
      `ToolCallExecutor/ToolCoordinator→harness` 链内）—— 本切片不做；报告须写明；
    - **R2** 既有 `is_retryable()` 语义未修（(b) 的已知代价，见 P0-8）。
    报告**不得**写「全链无损」，只写「V1 指定投影面（tool message/end/audit）经 A′ 矩阵闭合」。
12. **ABI = breaking**：向 `src/core/types/execution_result.h` 公开结构体末尾追加 `std::optional<std::string>` ⇒
    `sizeof` 变（源码兼容），**按 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` 体例产出 ABI 判定文档**
    （建议 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`）；验收要求 **clean 全量重编**（含所有 dlopen
    插件（`LoopAgent` 等）），禁止只增量编部分 target 就跑测试。

### In Scope（实现修复 + 补测试）

- 上述 **12** 条 P0 裁定的实现（wire 载体、异常通道、权威源、**A′ 端到端矩阵测试**、pdk_entry 三入口真值表改读 wire、
  `topo_scheduler` 显式拷贝 / terminated `nullopt` / 其它出口 `nullopt`、fork 分支保留 wire、`emit_failed` meta 覆写）。
- 根 `tests/` 新增测试（例：`tests/test_subengine_wire_envelope.cpp` 或并入既有文件；标签建议
  `[subengine][wire-envelope][e2e]`：**A′ 6 行矩阵**（5 码 wire 路径 + 1 码预算路径）**× 两路**
  （backend + no-backend）+ **1 行 `ok=true` 负向行** + **辅助行**（自建 `DSLEngine` wire 载体 6 码 + 任意扩展码 +
  扩展码经父侧探针三投影）+ **`emit_failed` 行**（注入 bus）+ **fork 行** + **流路径两调用点行**）。
- **顺带非阻塞加固行**：`tests/test_tool_result.cpp` 表驱动 +4 行（V3 优先级 2>3、3>4 两行；V5 去 `ok` 的
  `{"success": false}` 与 `{"error": "..."}` 两行）。
- **ABI 判定文档**（breaking）：`.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`（体例照
  `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`）。
- 新验收报告 + objective §11 台账登记；闭合后由 architect 复核把 ADR-0023 v1.1 V1 改 `[x]`（**本提案不代勾**）。

### Out of Scope（硬边界）

- **禁新增 `ErrorCode` 枚举值**（D1 不变）；不改 `meta.error_code` canonical 优先级顺序（D2）。
- **禁测试 seam**：不得为造 6 码给 `pdk_entry` 加探针注册缝、也不得让子引擎转发父 registry 工具（ADR-0097 D4）。
- **禁改 V1 判据句**（ADR-0023 v1.1 `:90` 一字不改）、**禁改 D1–D4**、**禁改 V2–V5**（已勾，不回改）、**禁设 v1.2**；
  不改 ADR-0095/0096/0097/0098/0094 正文（含 D3 字面）；不改 Gate 3 四条件。
- **禁改既有断言**（含既有 fork 断言、既有 `is_retryable` 断言）：冲突 ⇒ **回 architect 确认**，
  **不得静默放宽**。
- 不碰 T1/T2 / demo pin / 阶段 B 默认值翻转；不改 `IToolExecutionBackend` 签名；不动 `examples/` 既有断言；
  不把窄路径证据当 V1 全链证据。
- 禁 `SKIP` / `[.]` / `[!shouldfail]` / `[!mayfail]` / `KNOWN_DEFECT` / `must_realllm` 标签。
- **禁 `#define private public`**（`handle_tool_errors` 窄测试访问口走 `node_executor.h`，见 AC-3）。

### 已知残余（不在本切片，须在报告写明，禁声称「全链无损」）

- **R1 `DSLEngine::to_tool_result` 丢码**：`src/core/engine.cpp:645-656` 失败硬写 `ErrorCode::Unknown`
  （`UserSession` 路径消费者仍丢码；不在 V1 枚举的 `ToolCallExecutor/ToolCoordinator→harness` 链内）。
- **R2 `is_retryable()` 语义未修**：(b) 的已知代价（子引擎信封失败仍 `true`），见 P0-8。
- ⚠ 原「`execution.failed` 事件二次丢码」**已纳入本切片**（P0-10 的 `emit_failed` meta 覆写），**不再是残余**。

## 关键场景

  > 本段是**骨架索引**，断言细节以 `## What Changes` 的 P0-x 裁定与下方 AC-x 为准（避免同一断言多处副本漂移）。
  > 每行标注 `对应 AC-x`；无场景形态的判据见末尾「非场景 gate」。

- **S1 — A′ 端到端矩阵（5 码 wire 路径 · 同一 run 两端等值）｜对应 AC-5 / AC-6**

  - **构造**：`pdk_register_tools` 注册的真实 `loop/execute_plan` / `loop/run` 工具，跑在真实 `execute_tool_calls` 下；
    同一次调用自入参 `plan` 走完「外层 `pdk_entry` 桥接 → Child 1 `handle_tool_errors`（`meta.error_code` 权威）→
    Child 1 `ExecutionSession`（只写 `wire_error_code`）→ Child 1 `topo_scheduler`/`DSLEngine::run` →
    `child_result_error_code` → 外层桥接 JSON → 外层 `execute_tool_calls`/`ToolCoordinator` → `tool message` +
    `tool.execution.end` +（仅 backend 路）`tool.audit.completed`」。
    5 码 wire 路径 = `InvalidParams` / `Cancelled` / `ProviderNotConfigured` / `ToolNotRegistered` /
    `PermissionDenied`；逐码构造见 P0-4 表。
  - **「两端」指代**（消歧）：= 同 run 的**桥接产出端**（`child_result_error_code` 写入桥接 JSON 的顶层 `error_code`
    → 经外层 `extract_error_fields` 落入 `batch.outcomes[i].result.meta["error_code"]`）与**外层三投影端**
    （`tool message` 的 `meta.error_code` / `tool.execution.end` 的 `data.error_code` / backend 路
    `tool.audit.completed` 的 `data`+`meta.error_code`）。二者**同 run 同时断言等值** ⇒ 消除层间接缝盲区。
  - **断言**：
    - **桥接产出端**：`batch.outcomes[i].result.meta["error_code"] == code`（两路通用）；
    - **三投影端**：`tool message` 的 `["meta"]["error_code"] == code` 且 `["ok"] == false`；
      `tool.execution.end` 的 `payload.data["error_code"] == code`；backend 路 `tool.audit.completed` 的
      `data`/`meta` 双等值；no-backend 路 `tool.audit.completed` 计数 **== 0**；
      no-backend 路可另加 `tool message` 的 `["data"]["error_code"] == code`
      （**backend 路不适用** —— 该路 `data` 默认 `{}`）；
    - 子引擎 `ExecutionResult.wire_error_code` 字段本身指向 AC-5 辅助行 / AC-2（自建 `DSLEngine` 载体），
      **不在本场景直接观测**。
  - **硬条件**：① **子引擎确已运行证据** —— 错误文案含 `Node execution failed: Tool '…' failed:` 形态
    （pre-child 返回路径不得冒充，见 P0-4 末条）；② 按 **index** 断言 `batch.tool_messages[i]` /
    `batch.outcomes[i]`（同 index 对齐；不用 `outcomes.back()`）；③ 每行 `INFO("row=" << code)` + `REQUIRE`
    精确等值 + `REQUIRE(code != "Unknown")`；④ 订阅后 `wait_for_drain()`。
  - **判别力**：5 行 wire 用例**不引用 `wire_error_code` 字段** ⇒ 修复前可编译；依裁决 §2.1 的
    `ToolRegistry` 层 scratch 实测**预期**修复前 5 码全 `"Unknown"`，**最终以 AC-6 在修复前 commit 的实测为准**
    （本段不把预期写成已证）。

- **S2 — `BudgetExhausted` 预算入口（诚实定位 · 非 wire 判别力）｜对应 AC-5 / AC-9**

  - **构造**：`loop/run` + 临时 loop 目录模板（环境变量 `HYDRAFORGE_LOOP_DIR` 指向该目录、模板 `react.agent.md`
    含 `/__meta__ execution_budget.max_nodes: 0`）。**注意**：这是 `max_nodes`（节点数）耗尽 ⇒
    `success=false` + `BudgetExhausted`；**不是** `terminated_by_budget` 路径。
  - **不可达的范围限定**：`/__meta__` 预算**经 `loop/execute_plan` 不可达** —— 依裁决 §2.1 的该构造实测
    （`extract_agenticdsl_block` 只取首个 yaml 块并重包为 `/main` ⇒ `Required /main subgraph not found`）；
    **不**推广为「所有入口都不可达」。
  - **本行性质**：裁决 §2.1 的实测层是 `ToolRegistry::call_tool_with_context`（**非** `execute_tool_calls` +
    `ToolCoordinator` 三投影层）⇒ 「修复前已绿」仅在实测层成立；**三投影层待 AC-5 实测确认**。本行是
    端到端断言（防回归），**不是** wire 修复的成就；报告须如实标注。
  - **旁支澄清**：`terminated_by_budget ⇒ BudgetExhausted` 的真值表分支属 `run_meta_loop`（外层工具 `loop/meta_loop`），
    **不在本场景**；它由 P0-9 / AC-4 覆盖（见末尾「非场景 gate」），不得因本行而视为已覆盖。

- **S3 — `ok=true` 负向行（清码点不回退）｜对应 AC-5**

  - **构造**：成功 run（无失败工具）走同一 A′ harness。
  - **断言（写死，无条件分支）**：① `tool.execution.end` 的 `payload.data["ok"] == true` 且 `payload.data`
    **无** `error_code` 键（事件 `payload.ok` 恒为 true，业务 `ok` 值在 `payload.data` 里）；
    ② `tool message` 的 `meta` **无** `error_code`；③ **backend 路**：`tool.audit.completed` 的
    `error_code == ""`；**no-backend 路**：`tool.audit.completed` 计数 **== 0**（该事件只在 backend 路产生）。

- **S4 — 任意自定义非枚举码无损（`VendorProprietaryCode`）｜对应 AC-13**

  - **论证（封闭字面集 · 不是「枚举封闭」）**：外层桥接工具集 = 宿主 registry 既有项 + `pdk_register_tools`
    注册的 9 个 `loop/*` 工具（清单见「边界与夹具约束」段）；其 handler 产出的是**封闭有限字面集**
    （`InvalidParams` / `Cancelled` / `PermissionDenied` / `ProviderNotConfigured` / `BudgetExhausted` /
    `Unknown` 及子引擎透传码）—— ⚠ 其中 **`ProviderNotConfigured` 本身就是非枚举扩展码**（D1：枚举零新增；
    它由 `pdk_entry.cpp` 的 handler 直接产出）⇒ 真桥接**能**产生非枚举码（已由 S1 第 3 行覆盖），
    但**不能**产生调用方传入的**任意自定义非枚举串**（如 `VendorProprietaryCode`）。
    ⚠ 锚点订正：`pdk_entry.cpp` 的 `clear_default_builtin_tools` 清的是**子引擎** registry 的 builtin
    （`web_search`/`get_weather`/`calculate`），**不是**外层桥接集合（子引擎集合见边界段）。
  - **因此**：`VendorProprietaryCode` 这类任意自定义串的无损性**只能**经「自建 `DSLEngine` 载体（子引擎 registry
    探针工具返回 `{"ok":false,"meta":{"error_code":<code>}}`）+ 父侧探针工具经 `execute_tool_calls` 三投影」证明。
  - **证伪条件（只针对任意自定义串）**：若实测发现真实桥接能原样产出**调用方传入的任意自定义非枚举串**
    （超出上述固定字面集）⇒ 回 architect 重评本场景构造。
  - **断言**：`ExecutionResult.wire_error_code == code` 且 `error_code.has_value() == false`；typed 视图
    `== ErrorCode::Unknown`；`ToolResult::to_json` 不写误导性顶层 `error_code` 键（沿用既有契约，见 AC-13）。

- **S5 — `emit_failed` 事件不丢码（防御性加固）｜对应 AC-15**

  - **构造**：注入 bus 的 `DSLEngine` + 扩展码失败（载体同 S4）。
  - **断言**：`execution.failed` 事件的 `payload.meta.value("error_code") == code`（**非** `"Unknown"`）；
    `Retry`/`Abort`/`Skip` 文案与行为**不变**（逐字，见 P0-2 / AC-3③）。
  - **实现口径**：见 P0-10（`emit_failed` 的 `meta` 覆写写法）；本段**不抄实现片段**。
  - **定性**：**不**以本项充当 V1 外层审计证据（生产桥接子引擎无 bus）。

- **S6 — fork 分支保留 wire（原先逃逸为裸 `runtime_error`）｜对应 AC-16**

  - **构造**：fork 分支内工具失败。
  - **断言**：`ExecutionResult.wire_error_code == code`（1 行）；既有 fork 测试全绿。
  - **冲突处置**：若与既有 fork 断言冲突 ⇒ **回 architect 确认**，**不得静默改既有断言**（见 P0-9 fork 条）。

- **S7 — 流路径两调用点 + typed-only fallback（窄路径不回归）｜对应 AC-17 / AC-18**

  - **构造与层级（消歧 · 两条构造互不相同）**：
    - **S7-a（AC-18 typed-only fallback · pre-fix 预期绿）**：**顶层** `execute_tool_calls → loop/execute_plan`，
      其 plan 内**只有一个** `foo/not_registered` 节点，**无外层再嵌套** ⇒ 工具未注册在 child 的
      `deny_tool_call` 处被拦 ⇒ typed `ToolNotRegistered` ⇒ 外层可观测投影（桥接 JSON 顶层 `error_code` /
      `batch.outcomes[i].result.meta["error_code"]` / `tool message` 的 `meta.error_code` /
      `tool.execution.end` 的 `data.error_code`）== `"ToolNotRegistered"`（内部走 typed fallback）。
      ⚠ 投影断言用**外层可观测面**，**不**直接链接 `pdk_entry.cpp` 的文件内 `inline` helper。
    - **S7-b（A′ 矩阵第 4 行 wire 判别行 · pre-fix 预期红）**：**嵌套** —— 外层 plan 的节点**再调**本地
      `loop/execute_plan`，其 `plan2` 内含 `foo/not_registered` ⇒ 走**内层信封**转换 ⇒ wire 路径
      （pre-fix 为 `"Unknown"`）。
    - ⚠ S7-a 与 S7-b **不可共用同一 fixture**：共用会使 A′ 判别行不红、或 fallback 断言不成立。
  - **流路径两调用点**：`handle_tool_errors` 的 stream 与非 stream 两调用点**各** ≥1 行断言 `wire_error_code`
    （须**实测覆盖**，不得仅注释声明 stream 复用；锚点见 AC-17）。

### 非场景 gate（无场景形态的判据 · 不得因无场景而漏做）

- **无场景形态的判据（不得因无场景而漏做）**：

  - **AC-1**：`ErrorCode` 枚举**零新增**（19→19）；`tool_result.h` 的 `enum class ErrorCode` 体内无新增行，
    且**不含** `ProviderNotConfigured`（它是**非枚举** wire 码，见 S4）。
  - **AC-2**：`terminated_by_budget` 分支 wire **== nullopt**；其它 `ExecutionResult` 出口 wire **== nullopt**；
    `ExecutionSession` 捕获新 typed 异常时 `error_code.has_value() == false`。
  - **AC-3**：`meta` 与 typed 冲突时 meta 胜；meta 缺而 typed 在 ⇒ 取 typed；`[RETRY]`/`[ABORT]` 文案逐字不变；
    `handle_tool_errors` 窄测试访问口走 `node_executor.h`（**禁** `#define private public`）。
  - **AC-4**：`pdk_entry` 三入口真值表（`run_execute_plan` / `run_meta_loop`（`loop/meta_loop`）/ `loop/run`）+
    inline 输出点改走同一 helper + 三处 catch 保持 `"Unknown"` + `loop/run` 的空串 `error` 语义保留。
  - **AC-7**：`error_code_normalized` 回归（6 码失败 `meta` 不含该键）；既有断言仍绿。
  - **AC-8**：`is_retryable()` 行为不变（(b) wire-only）；既有 taxonomy / approval-surface 断言全绿。
  - **AC-9**：默认门禁全绿 + **clean 全量重编**（ABI breaking）+ ABI 判定文档。
  - **AC-10**：`examples/` 与 `docs/adr/**` 零触碰（**文件级 pathspec**，禁 `:90-94` 假路径）。
  - **AC-11**：无豁免标签 + 默认门禁可见 + `tests/CMakeLists.txt` 的 dlopen 先例授权 + 新 `.cpp` 后重新 configure。
  - **AC-12**：`tests/test_tool_result.cpp` 表驱动 +4 行（仅追加）。
  - **AC-14**：**不代勾 V1**（ADR-0023 v1.1 的 V1 行保持 `- [ ]`，由 architect 在验收后回填）。
  - **AC-19**：ABI 判定文档（breaking）+ 残余 **R1**（`to_tool_result`）/ **R2**（`is_retryable`）逐字列出；
    报告**不得**写「全链无损」。

## Acceptance Criteria

- [ ] **AC-1（枚举零新增）**：`git diff <change-base>..HEAD -- src/core/types/tool_result.h` 在 `enum class ErrorCode`
  （`tool_result.h:41-77`）体内**无新增行**，枚举值计数 19→19；`grep -c "ProviderNotConfigured" src/core/types/tool_result.h`
  **== 0**；既有 `tests/test_tool_result.cpp:331` 仍断言扩展码 typed 视图 `== ErrorCode::Unknown`。
- [ ] **AC-2（wire 载体 + 编译 + 传播）**：两处 `ExecutionResult` 末尾均有带默认值的 `std::optional<std::string> wire_error_code`
  （`grep -c 'wire_error_code' src/core/types/execution_result.h src/modules/scheduler/execution_session.h` 各 ≥1）；
  字段在成员末尾（追加不改既有顺序）；`cmake --build build-test` 通过（聚合初始化未被破坏）；
  - `topo_scheduler.cpp:288-290` **显式**拷贝 wire（源码断言：`grep -n 'wire_error_code' src/modules/scheduler/topo_scheduler.cpp`
    命中该赋值语句；**编译通过不算数**）；
  - `topo_scheduler.cpp:279-284`（`terminated_by_budget`）分支 wire **== nullopt**；
  - 其它 `ExecutionResult` 出口（`dispatch_ready_nodes`/`finalize_execution`，`:743-746,753-756,777-778`）wire **== nullopt**；
  - `ExecutionSession` 捕获新 typed 异常时 `error_code.has_value() == false`（**实现隔离断言**，**不是** V1 语义成就）；
  - 新用例断言成功结果该字段为 `nullopt`、失败结果等于期望码。
- [ ] **AC-3（`handle_tool_errors` 权威源 + 窄测试访问口）**：新（根树）断言覆盖 ① meta 与 typed 冲突时 meta 胜；② meta 缺、typed 在 ⇒
  取 typed；③ `Retry`/`Abort`/`Skip` 行为与 `[RETRY]`/`[ABORT]` 文案**逐字不变**；④ `meta.error_code=ProviderNotConfigured`
  （typed=`Unknown`）⇒ 传出 wire 原文而非 `Unknown`；⑤ 经新 typed 异常传入 `ExecutionSession`（catch 顺序：`ToolCallDeniedError`
  先判；不退化为 message 嗅探）。
  - **允许 `node_executor.h` 窄测试访问口**（`handle_tool_errors` 是 private）：访问口须在 `node_executor.h` 内**显式声明**
    且不改变生产语义；**禁** `#define private public`（`grep -rn "#define private public" tests/ src/ pdk/ include/` 计数 **== 0**）。
- [ ] **AC-4（`pdk_entry` 三入口真值表）**：`child_result_error_code(r)` 为单一权威（`:194-199`；`:655-657`/`:1365-1367` 调用），
  **inline `:863-869` 改走同一 helper**（不得两处逻辑分叉）；优先级 = **wire（有值且非空）→ typed fallback
  （`error_code_to_string`）→ `"Unknown"`**；wire 非空 ⇒ 输出原文；wire 与 typed 均空 ⇒ 仍 `"Unknown"`
  （兼容 `test_subengine_error_code_e2e.cpp:163`）；
  - `run_execute_plan`（`:652-663`）：`ok = success = result.success`；`error_code` 三元式同上；
    `error` 仅 `!success && !message.empty()`（既有）；
  - `run_meta_loop`（`:853-871`）：`ok = success && !terminated`；`terminated ⇒ code="BudgetExhausted"`（既有）；
    其余 `!success ⇒ child_result_error_code(result)`；
  - `loop/run`（`:1362-1368`）：`ok = success = result.success`；`error = result.success ? "" : message`
    **保留既有空串语义**（**不得** blanket 要求「ok=true 无 error 键」）；
  - **`terminated_by_budget` 优先 `BudgetExhausted` 只在 `run_meta_loop` 一处成立**（其余两入口 `ok=true, error_code=null`；
    **不得**要求 `BudgetExhausted` 与 `ok=true` 同现）；
  - 三处 catch 块（`:664-666`、`:889-891`、`:1401-1407`）保持 `"Unknown"`；**非信封异常不伪造 wire**
    （保持 `test_subengine_error_code_e2e.cpp:154-163` 语义）；
  - `ok=true` ⇒ `error_code: null` 且**无**字符串 `error` 键。
- [ ] **AC-5（A′ 无 seam 真桥接单 run 端到端矩阵）**：根树新测试以 **A′ 矩阵**表驱动（构造按 P0-4 表），
  **同一测试同时断言两端产出等值**：
  - **6 行矩阵**（5 码 wire 路径 + 1 码预算路径）：
    - 5 行 wire 路径（`InvalidParams` / `Cancelled` / `ProviderNotConfigured` / `ToolNotRegistered` /
      `PermissionDenied`）：`batch.tool_messages[i]` 解析后 `["meta"]["error_code"] == code` 且 `["ok"] == false`；
      `tool.execution.end` `payload.data["error_code"] == code`；
      backend 路 `tool.audit.completed` `payload.data["error_code"] == code` 且 `payload.meta["error_code"] == code`；
      no-backend 路 `tool.audit.completed` 计数 **== 0**；均 `wait_for_drain()` 后计数 == 1；**禁** substring 断言；
      每行 `INFO("row=" << code)` + `REQUIRE` 精确等值 + `REQUIRE(code != "Unknown")`；
    - 1 行 `BudgetExhausted`（`loop/run` + 模板 `/__meta__ max_nodes: 0`）：同一组三投影断言，**且须注明本行
      非 wire 修复判别力行（pre-fix 已绿）**；
  - **1 行 `ok=true` 负向行**：end `ok==true` 且无 `error_code` 键；message `meta` 无 `error_code`；
    audit 如测 `error_code == ""`；
  - **辅助行（非 V1 必需）**：自建 `DSLEngine` + 子引擎 registry 探针工具返回 `{"ok":false,"meta":{"error_code":<code>}}`
    ⇒ `DSLEngine::run` 返回 `ExecutionResult.wire_error_code == code` 且 `error_code.has_value() == false`
    （6 码 + 任意非枚举扩展码 `VendorProprietaryCode` 各 1 行）；扩展码再经父侧探针 `execute_tool_calls` 三投影 1 行
    （**不经真桥接**——真实桥接工具集封闭）；
  - **backend 路构造写死**：`CoordinatorBackend` + 显式放行 gate/callback；父侧探针/外层桥接 `ToolMetadata` 显式
    `ReadOnly`（或 approval 三项 false）+ `min_layer`/`allowed_layers` 同步（默认 `Execute`+
    `requires_approval_in_agent=true` 会先被拒 ⇒ `PermissionDenied`，`coordinator_backend.cpp:71-77`）；
  - **子引擎确已运行证据**：每个桥接用例的错误文案含 `Node execution failed: Tool '…' failed:` 形态
    （**禁** pre-child guard 路径冒充：`:600`、`:1104-1122`、`:1182-1193`、`:1215-1229`、`:812-815`）。
- [ ] **AC-6（消融 / 判别力）**：A′ 的 **5 行 wire 用例**（**不引用 `wire_error_code` 字段**，以保证修复前可编译）在
  **修复前 commit** 上须**编译通过**并运行期 **5/5 全红**（修复前实测 5 码全 `"Unknown"`，裁决 §2.1）；
  或采用「保留头字段、仅回退实现逻辑」法（此时亦须 5/5 全红）。验收报告记录修复前的失败输出片段
  （**5/5 全红**、含 `ProviderNotConfigured` 与 `InvalidParams`）；修复后
  `ctest --test-dir build-test -R <新用例名> --output-on-failure` **rc=0**。
  **不得**要求引用新字段的断言在修复前编译。
- [ ] **AC-7（`error_code_normalized` 回归）**：新用例断言 6 码失败结果的 `meta` **不含** `error_code_normalized`；
  既有 `tests/test_tool_result.cpp:394-400` 仍绿；提案/报告**不得**把 normalized 写成「修复成就」或桥接可观测证据。
- [ ] **AC-8（`is_retryable` 决议锁定 = (b) wire-only）**：按 P0-8 的 **(b)**：`ExecutionSession` 捕获新 typed 异常时
  **只写** `wire_error_code`、typed `error_code` 保持 `nullopt` ⇒ `is_retryable()` 行为不变；
  既有 `test_execution_result_error_taxonomy`、`test_default_approval_surface.cpp:277-278` 全绿。
  （(b) 已由 architect 裁决确认 —— 裁决记录 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md` §一 Q2；
   本 AC **不再**以「缺裁决记录」为失败条件。）
- [ ] **AC-9（默认门禁全绿 + clean 全量重编 + ABI 判定文档）**：`ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"`
  **rc=0**；点名 `test_tool_result` / `test_tool_event_payload_shape` / `test_tool_execution_scope` /
  `test_subengine_policy_matrix` / `test_subengine_security_defaults` / `test_loop_parent_policy_propagation` /
  `test_llm_tool_protocol` / `test_node_executor_caller_layer` 全绿；`ctest -N` 计数 = 基线 + 新增用例数；
  **ABI = breaking**（`execution_result.h` 公开结构体末尾追加 `std::optional<std::string>` ⇒ `sizeof` 变，源码兼容）⇒
  须产出 ABI 判定文档 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`
  （体例照 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`），并完成 **clean 全量重编**
  （含所有 dlopen 插件如 `LoopAgent`；**禁**只增量编部分 target 就跑测试）。
- [ ] **AC-10（examples / ADR 文本零触碰）**：`git diff --stat -- examples/` 为空；
  `git diff --name-only <change-base>..HEAD -- docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` **为空**
  （builder 不改 ADR；`:90` 裁决追加注已在 `d5163bd8` 落盘，早于 change-base）；
  `git diff --name-only <change-base>..HEAD -- docs/adr/adr-0094* docs/adr/adr-0095* docs/adr/adr-0096* docs/adr/adr-0097* docs/adr/adr-0098*`
  **为空**；且 `grep -c '^- \[x\] \*\*V1' docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` **== 0**。
  ⚠ **禁用 `:90-94` 之类假 pathspec**（恒空 ⇒ 假绿）：路径必须落到文件级。
- [ ] **AC-11（无豁免标签 · 默认门禁注册 · 构建约束）**：新测试文件 `grep -nE "SKIP|\[\.\]|\[!shouldfail\]|must_realllm|KNOWN_DEFECT"`
  计数 **== 0**；`AGENTICDSL_BUILD_EXAMPLES=OFF`（`cmake -LA -N build-test | grep AGENTICDSL_BUILD_EXAMPLES` == OFF）下
  `ctest --test-dir build-test -N -R <新用例名>` 可列出；
  若用 `dlopen libLoopAgent.so` ⇒ `tests/CMakeLists.txt` 含 `-Wl,--export-dynamic`（先例 `:326`）与
  `add_dependencies(<新测试目标> LoopAgent)`（先例 `test_loop_parent_policy_propagation.cpp:467-477`），
  且新增 `.cpp` 后须**重新 configure**（`tests/CMakeLists.txt:305` `file(GLOB)`）；
  ⚠ `#define private public` 计数 **== 0**（AC-3）。
- [ ] **AC-12（非阻塞加固行）**：`tests/test_tool_result.cpp` 表驱动 +4 行（V3 相邻优先级 2>3、3>4 两行；V5 去 `ok` 的
  `{"success": false}` 与 `{"error": "..."}` 两行）；`ctest --test-dir build-test -R test_tool_result` 绿；
  该文件 diff **仅追加**（删除行 0）。
- [ ] **AC-13（任意扩展码无损）**：新用例含一条非枚举扩展码（如 `"VendorProprietaryCode"`）：
  ① **自建 `DSLEngine` 载体**（子引擎 registry 探针工具返回信封失败）⇒ `ExecutionResult.wire_error_code == code`
  且 `error_code.has_value() == false`；② **父侧探针**经 `execute_tool_calls` 三投影等值（**不经真桥接**——
  真实桥接工具集封闭，扩展码只能以此证明「任意 wire 串无损」）；
  其 typed 视图 `== ErrorCode::Unknown` 且 `ToolResult::to_json` 不写误导性顶层 `error_code` 键
  （沿用 `test_tool_result.cpp:313-339` 既有契约）。
- [ ] **AC-14（不代勾 V1）**：`docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90` 的 V1 行保持 `- [ ]`，
  `grep -c '^- \[x\] \*\*V1' docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` **== 0**；
  报告/提交说明明写「V1 勾选由 architect 在验收后执行」。
- [ ] **AC-15（`emit_failed` 事件 wire 不丢）**：注入 bus 的 `DSLEngine` 上，扩展码失败 ⇒ `execution.failed` 事件
  `payload.meta.value("error_code") == code`（**非** `"Unknown"`）；`Retry`/`Abort`/`Skip` 文案/行为不变。
  实现写死 `auto tr = ToolResult::error(ctrl_code, err_msg, extras); tr.meta["error_code"] = wire;`
  （防 `tool_result.h:382` 以枚举字符串覆写传入的 meta）。测试须**显式注入 bus**（`DSLEngine` 无 bus 时不可观测）；
  **不得**以本项充当 V1 外层审计证据（生产桥接子引擎无 bus）。
- [ ] **AC-16（fork 分支保留 wire）**：fork 分支内工具失败 ⇒ `ExecutionResult.wire_error_code == code`（1 行）；
  既有 fork 测试全绿；若与既有 fork 断言冲突 ⇒ **回 architect 确认**，**不得静默改既有断言**。
- [ ] **AC-17（流路径两调用点）**：`node_executor.cpp:496`（stream）与 `:562`（非 stream）两调用点
  各 ≥1 行断言 `wire_error_code`（stream 路径复用同一 `handle_tool_errors`，须**实测覆盖**而非仅注释声明）。
- [ ] **AC-18（typed-only fallback 根树断言）**：typed 有值而 wire 为空时走 typed fallback
  （`error_code_to_string`）⇒ `child_result_error_code` 输出 typed 码（如 `loop/execute_plan` + `foo/not_registered`
  ⇒ `ToolNotRegistered`，防默认门禁漏掉 examples 回归）；wire 有值时 wire 胜 typed（AC-3①）。
- [ ] **AC-19（ABI 判定文档 + 残余列名）**：产出 ABI 判定文档
  `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`（体例照
  `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md`；结论 = **breaking**、`sizeof` 变、源码兼容）；
  验收报告**逐字列出残余 R1（`to_tool_result`）/ R2（`is_retryable`）**且**不得**写「全链无损」
  （只写「V1 指定投影面（tool message/end/audit）经 A′ 矩阵闭合」）。

## 边界与夹具约束（必须遵守）

- **`Retry`/`Abort`/`Skip`**：`[RETRY]`/`[ABORT]` 文本与 `Skip`（返回 `false`、不产码、不抛）不变；`Skip` 不在 6 码内。
- **meta vs typed**：直接构造的 `ToolResult` 不经 `ensure_error_envelope`（typed 可能 `nullopt` 或 `Unknown`）⇒ 实现以
  meta 为准；「有码」判据是 wire 串非空，**不是** `error_code.has_value()` / `!= Unknown`。
- **`ok=true` 不得带码**：沿用既有清码点（`tool_result.h:446-453,544-549`、`tool_call_executor.h:293-296`）+
  `pdk_entry.cpp:856-861` 成功路径不输出字符串 `error` 键（否则 `raw_json_is_failure` 误判，`tool_result.h:205-213`）。
- **`terminated_by_budget` 优先**（`pdk_entry.cpp:854-865`）；**但「优先 `BudgetExhausted`」只在 `run_meta_loop` 一处成立**
  （其余两入口 `success=true` ⇒ `ok=true, error_code=null`）。
- **嵌套 plan 两夹具约束（实测踩到，写死）**：
  - 外层 YAML 须把 `#` 写成 `\x23`（否则 `extract_pathed_blocks` 的 C++ `find("# --- END AgenticDSL ---")`
    先命中内层截断 ⇒ YAML `illegal EOF in scalar`）；
  - 内层 markdown heading 用**单 `#`**（`###` 会撞 Inja line_statement 前缀 `##` ⇒ `Template render error`，
    `template_renderer.cpp:17`）。
- **`extract_agenticdsl_block` 只取首个 yaml 块并重包为 `/main`**（`pdk_entry.cpp:486-505`）⇒ `/__meta__` 预算
  经 `loop/execute_plan` **不可达** ⇒ `BudgetExhausted` 行必须走 `loop/run` + 临时 loop 目录模板
  （`HYDRAFORGE_LOOP_DIR`）。
- **backend 路 metadata 写死**：`CoordinatorBackend` + 显式放行 gate/callback；父侧探针/外层桥接 `ToolMetadata` 显式
  `ReadOnly`（或 approval 三项 false）+ `min_layer`/`allowed_layers` 同步（默认 `Execute`+
  `requires_approval_in_agent=true` 会先被拒 ⇒ `PermissionDenied`，`coordinator_backend.cpp:71-77`）。
- **禁 pre-child guard 冒充**：桥接用例须给出「子引擎确已运行」证据（错误文案含
  `Node execution failed: Tool '…' failed:` 形态）；`:600`/`:1104-1122`/`:1182-1193`/`:1215-1229`/`:812-815`
  等 pre-child 返回路径**不算**。
- **禁 `#define private public`**：`handle_tool_errors` 窄测试访问口走 `node_executor.h` 显式声明。
- **子引擎工具集 ≠ 外层桥接工具集（锚点订正）**：原表述误把**子引擎**工具清单标为「真实桥接（外层）工具集」。
  - **子引擎 registry 集合** = 清 `clear_default_builtin_tools`（`pdk_entry.cpp:340-346` 清 `web_search`/`get_weather`/
    `calculate`）后子引擎本地注册的 4 个 `loop/*`（`loop/decide_react` / `loop/process_task` / `loop/execute_plan`）
    + `finish` + `llama-default`；
  - **外层桥接集合** = 宿主 registry 既有项 + `pdk_register_tools` 注册的 9 个 `loop/*`（`loop/decide_react` /
    `loop/execute_plan` / `loop/meta_loop` / `loop/process_task` / `loop/run` / `loop/run_plan` / `loop/run_verify` /
    `loop/set_capture_mode` / `loop/set_parent_provider`）；
  - **码面**：二者产出的码均为**封闭有限字面集**（含**非枚举**码 `ProviderNotConfigured`），**不含**
    `VendorProprietaryCode` 这类调用方传入的任意自定义非枚举串 ⇒ 任意自定义串的无损性只能经「自建 `DSLEngine`
    载体 + 父侧探针」证明，不得经真桥接（见「关键场景」S4）。
  - **订正注**：architect 裁决 §二 2.2 首行「**子引擎**工具集封闭」的 6 个锚点对**子引擎**集合本身准确；裁决 Q1 /
    §四.3 的「真实桥接工具集封闭」简称按本条理解。裁决记录由 architect 后续顺手加注，**不阻塞**本切片。
- **`ToolCallDeniedError` 窄路径**：`ToolNotRegisteredError` 派生自 `ToolCallDeniedError`（`node_executor.cpp:1152-1155`）；
  新异常捕获顺序不得破坏 `test_subengine_policy_matrix` / `test_tool_exposure_tiering` 既有语义。
- **预算准入分支**（`execution_session.cpp:270-303`）与 `topo_scheduler.cpp:753-756` 不动。
- **两处 `handle_tool_errors` 调用点**（`node_executor.cpp:496` stream 与 `:562`）：stream 路径复用同一函数，
  两调用点**各须 ≥1 行断言**（AC-17；实测覆盖，不得仅注释声明 stream 复用）。
- **child 工具审批元数据**：`loop/decide_react`/`loop/process_task` 的 `approval` 与 `deny_without_parent_policy`
  默认下须显式配 `parent_approval` 策略/transport，否则先被拒成 `PermissionDenied` 而非走目标路径。
- **异步事件**：`tool.execution.end` 由 `EndEmitGuard` 析构发；订阅后 `wait_for_drain()`；回调加锁
  （模式见 `test_tool_event_payload_shape.cpp:193-201`）。
- **多调用批次**：按 index 断言（别用 `outcomes.back()`）；`all_ok()` 对失败批为 false。
- **报告须列既有断言核对清单**（4 个候选：`test_default_approval_surface.cpp:277-278`、`test_llm_tool_protocol.cpp:436`、
  `test_node_executor_caller_layer.cpp:209`、`test_execution_result_error_taxonomy.cpp:49-76`）—— 预期保持不动；
  任何改动须逐条列名 + 理由，**禁止放宽断言**；既有 fork 断言同此（AC-16）。
- **用例命名/标签**：`[subengine][wire-envelope][e2e]`；文件名不与 examples 冲突（CMP0002 风险见 `tests/AGENTS.md` §4）。

## Capabilities

- **子引擎内部工具失败的 wire code 从「被洗成 `Unknown`」变为「原文穿透到 `ExecutionResult.wire_error_code` → 桥接输出 → tool message / end / 审计」**：这是 ADR-0023 v1.1 D1「lossless wire string」在子引擎路径上首次落地的载体。
- **ADR-0023 v1.1 V1 的 ③ 段从「未闭合（实现缺口）」变为「A′ 单 run 端到端可机判」**（5 码 wire 路径 + 1 码预算路径 × 两路 + 负向行 + 辅助行；**同一测试同时断言两端产出等值**）⇒ objective done-when #4 的最后一块证据可闭合。
- **任意 wire 串（含非枚举扩展码）在子引擎边界无损**：不再被 `optional<ErrorCode>` 的封闭枚举压回 `Unknown`。
- **fork 分支与 `execution.failed` 事件的丢码一并闭合**（原属「已知残余」，本轮纳入实现范围）。

## Impact

- **改动面**：`src/core/types/execution_result.h`（+ 末尾字段）、`src/modules/scheduler/execution_session.h`（+ 字段 +
  捕获写入 wire）、`src/modules/executor/node_executor.h`/`node_executor.cpp`（新 typed 异常 + `handle_tool_errors` 读 wire
  + `emit_failed` meta 覆写）、`src/modules/scheduler/topo_scheduler.cpp`（显式拷贝 / terminated `nullopt` /
  **fork 分支保留 wire**）、`pdk/loop_agent/src/pdk_entry.cpp`（三入口真值表改读 wire）、根 `tests/` 新用例
  （**A′ 矩阵**）、`tests/test_tool_result.cpp`（+4 加固行）、`tests/CMakeLists.txt`（若需 dlopen 先例授权）、
  ABI 判定文档 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`、验收报告与 objective §11 台账。
- **风险**：① 异常捕获顺序破坏 `ToolCallDeniedError` 语义；
  ② 聚合初始化被新字段破坏（须带默认值 + 末尾追加；build 即验）；
  ③ `topo_scheduler` 出口漏拷贝 ⇒ 只在某路径丢码（**编译通过不算数**，须源码断言）；
  ④ 既有断言对 `nullopt`/`"Unknown"` 的依赖（4 候选清单见边界段）；
  ⑤ fork 断言冲突 ⇒ 回 architect（不得静默改）；
  ⑥ **R1（`to_tool_result`）/ R2（`is_retryable`）残余**未覆盖 ⇒ 不得声称「全链无损」；
  ⑦ ABI breaking（`sizeof` 变）⇒ 须 clean 全量重编 + ABI 判定文档。
- **估时**：2–3 人日（实现改动 8 处 + A′ 矩阵测试 + 消融取证（5/5 全红）+ clean 全量重编 + ABI 文档 + 门禁实测 +
  验收报告）。
- **依赖**：ADR-0023 v1.1 amendment 已生效（`7ff31330`）；`tool-error-envelope-wire-code` 已 SHIPPED（`19313ef9`）；
  V1 判据原文 `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90`；ADR-0094 D3（`is_retryable` / typed 语义）；
  ADR-0097 D4（禁测试 seam）；**architect 裁决 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md`
  （`d5163bd8`）**；metis 报告见「metis 结论」段（预算 1 轮已用尽，见「architect 裁决映射」段）。
  **闭合时点**：objective done-when #4 评审前；闭合后由 architect 回填 V1 勾选（不由本提案代勾）。

## Feedback

### feedback-20261229-001

- **source**: rdd-builder
- **kind**: needs-revision
- **created_at**: 2026-12-29T09:02:22+00:00
- **resolution**: resolved

#### Body
- **resolved_at**: 2026-12-29T10:01:39+00:00
- **resolved_by**: human