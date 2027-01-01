# Loop 架构结构性风险清理（P0 + P1 清理债）— 2026-12

**生成日期**: 2026-12-21
**最后验证**: 2026-12-21（验证命令见 §五）
**作者**: build agent（general 模式）/ Architecture Working Group
**状态**: 🔍 Proposed（清理建议；不含新决策）
**父文档**: [loop-architecture-2026-12.md](loop-architecture-2026-12.md)（三层 loop 体系与组合矩阵）
**相关决策**: [ADR-0090](../adr/adr-0090-turn-loop-ownership-cpp-harness.md)、[ADR-0094](../adr/adr-0094-meta-loop-harness-bridge.md)、[ADR-0089 v1.4](../adr/adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md)、[ADR-0023](../adr/adr-0023-tool-result-standard.md)

> **本文性质**：面向现有架构的**高优先级清理清单**。条目是建议，不是已批准决策；涉及默认行为、公开契约、权限与预算语义的条目必须先经 ADR / OpenSpec change 裁决。与 `docs/adr/` 冲突时以 ADR 为准。  
> 优先级口径：**P0 = 正确性 / 安全 / 契约破坏 / 严重歧义**；`L-C8` 为 **P1 清理债**（保留在本清单以便一起收口，实施排在 P0 后）；P1 能力建设见 [loop-contracts-observability-2026-12.md](loop-contracts-observability-2026-12.md)。  
> **事实口径**：ADRs/架构文档中的 Q1/Q5/Q6 仍属开放/待验证项；本文引用它们作为缺口，不表示已完成取证。`L-C3` 的现状按 2026-12-21 代码复核（见该条证据）描述，不再简单归因为 `ToolCoordinator` 单一位置。

---

## 一、范围与非目标

### 1.1 范围

本清单覆盖 [loop-architecture-2026-12.md](loop-architecture-2026-12.md) 中识别出的 9 个结构性风险（`L-C1`–`L-C9`）：

- 默认路径分裂；
- legacy `loop/run` 语义陷阱；
- 结构化错误码丢失 + 共享 `ErrorCode` 无法表达 `ProviderNotConfigured`；
- provider 传播依赖 thread_local + `ITurnProvider`/`ILLMProvider` 双接口；
- 预算/取消不贯通 + 用量多来源可能双计；
- 审批/暴露度/策略不穿透子引擎（工具面 vs 审批面需分开；无 `uncensored` 例外）；
- fork 分支动态图 / 并行语义（按入口取证，当前非契约）；
- deprecated C++ loop 清理与 manifest 漂移；
- `ChatSession::request_stop()` 与 harness `current_token_` 取消断链（默认翻转前必须修）。

### 1.2 非目标（本文不做）

- 不重新设计三层 loop 体系、不改变 ADR-0090 的循环归属决策；
- 不引入新 loop 类型；
- 不在本文直接改代码或写实现任务（实施由对应 OpenSpec change / improvement 承载）；
- 不把 `L-I*` 的 P1 能力建设混入本文（见契约与可观测性文档）。

### 1.3 路由约定

| 路由 | 含义 |
|---|---|
| **直接修复** | 不改变公开语义/权限，只修实现 bug 或补齐文档/测试 |
| **OpenSpec change** | 行为/契约改动，需 proposal/design/tasks + verifier 证据 |
| **ADR 修订/新 ADR** | 改变归属、默认语义、预算/权限/安全模型，先决策后实施 |
| **待决** | 需要架构组/用户裁决，先不做实现 |

---

## 二、清理项总表

| ID | 问题 | 优先级 | 建议路由 | 核心验收 |
|---|---|---|---|---|
| `L-C1` | `ChatSession` 双路径分流；默认 `enable_turn_loop=false`；`enable_turn_loop=true` 缺 provider 时静默回落 legacy | P0 | ADR-0095 + OpenSpec | 默认路径唯一明确；explicit true 缺配置 fail-fast；仅弃用 **ChatSession 隐式 3b fallback**（不弃用 direct `loop/run`） |
| `L-C2` | legacy `loop/run` mock fallback、假 usage、无观测；`max_steps` 残留说明 | P0 | OpenSpec（契约变更） | 无 provider fail-fast；usage 不再假值；测试覆盖；`max_steps` 仅作历史事实清理 |
| `L-C3` | 工具执行回路/Coordinator 信封吞 `error_code`（`meta.error_code` 变 `Unknown`；`data.error_code` 仍在）；`ErrorCode` 无 `ProviderNotConfigured` | P0 | 先做 **ADR-0023 amendment**（lossless wire code + 已知 typed enum）；再 OpenSpec | 结构化错误贯穿执行回路/Coordinator/harness/审计；旧 `data.error_code` 兼容；round-trip/投影测试 |
| `L-C4` | `tls_parent_provider` 在并行 worker 缺失；`ITurnProvider`/`ILLMProvider` 双接口缺显式 bundle | P0 | ADR-0096（provider resolver/bundle）+ OpenSpec | 并行批次调 `loop/meta_loop` 可用；无 TLS 依赖；L1/L3 能力明确 |
| `L-C5` | 预算/取消不贯通（Q6、`stop_token`、per-invocation 重置；多账本可能双计） | P0 | ADR-0096 + OpenSpec | run 级总预算/协作取消；单账本多投影；父子限额真值表 |
| `L-C6` | 审批/暴露度/策略不穿透子引擎（默认 auto-approve；工具面与审批面混用） | P0 | ADR-0097 + OpenSpec | 工具面默认 `isolated`；审批面按 ADR-0092 fail-closed；无 `uncensored` 例外 |
| `L-C7` | fork 分支内 `generate_subgraph` 重建不支持（M8；行为依赖路径/后续拓扑） | P0（取证+显式拒绝）/后续（重建） | OpenSpec（先补入口取证测试，再做确定性拒绝/文档；重建另立设计） | 分别覆盖串行 `execute()` 的后续节点触发与 `execute_parallel()` 无重建；不支持的区域确定性拒绝 |
| `L-C8` | deprecated C++ loop 清理未决；`loop_agent` manifest 与注册工具/字段漂移 | P1（清理债） | OpenSpec / 后续 ADR | 新代码无 deprecated 依赖；manifest 与注册一致（删除不存在的声明，不新增 `loop/plan_execute`/`loop/fork_join` 实现） |
| `L-C9` | `ChatSession::request_stop()` 停止 registry `stop_source`，harness 实际用未链接的 `current_token_`（无外部 token 时不可取消） | P0（**默认翻转前置**） | 直接修复/小 change + 回归测试 | 外部 token 与 `request_stop()` 都能在 provider/工具调用中停止 harness |

> `L-C8` 是结构性债而非运行事故，P0 表中保留是为了与其余清理项一起收口；实施可排在 `L-C1`–`L-C6` 后。

---

## 三、逐项详述

### L-C1 — `ChatSession` 双路径分流（harness vs legacy `loop/run`）

**证据（as-built）**
- `pdk/chat_session/src/chat_session.cpp`：配置解析 `cfg.agent.enable_turn_loop = a.value("enable_turn_loop", false)`；`chat()` 中 `use_harness = impl_->agent_cfg.enable_turn_loop && impl_->turn_provider_ && impl_->harness_`；否则走 3b `registry->call_tool("loop/run", loop_args)`。
- `include/agenticdsl/pdk/chat_session.h`：`AgentConfig.enable_turn_loop = false` 默认。
- `examples/pdk_chat_demo/config.json`：未默认开启 turn loop（demo 注释确认默认 `false`）；`examples/turn_loop` 显式开启 `enable_turn_loop=true`。
- 两个分支的语义不同：3a 有 `harness.turn.*`/`harness.run.*` 事件、harness 侧审批/暴露度/扩展钩子、turn 级 `max_turns`/压缩钩子；3b 是 `loop/run` 单趟子引擎路径（无 `harness.*` 事件、受 legacy 语义约束）。

**风险 / 影响**
- 新用户与既有应用默认就走 legacy 路径，实际体验到的不是 ADR-0090 的核心架构；
- 同一 `ChatSession` 配置切换后，观测、错误码、预算、审批、mock 行为不一致，难以形成单一运行时语义；
- 文档和测试需要同时维护两条路径，后续改进容易只修一条。

**建议处置（需决策，不预设立场；建议按 oracle 方向收窄为默认 harness）**
- **推荐方向（需 ADR-0095/OpenSpec）**：
  - 默认配置走 harness（实现 = 把 `AgentConfig.enable_turn_loop` 默认值与 JSON 缺省解析翻为 `true`；现有 `bool` 无法区分“未设置”与“显式 false”，不引入 tri-state）；`enable_turn_loop=true` = **要求 harness**：缺 provider/缺 harness/能力位未知均 fail-fast（不得因 `use_harness = flag && provider && harness` 静默落回 legacy）；配置/C++ 显式 `false` = 显式 legacy。
  - **只弃用 ChatSession 隐式 3b fallback**；直接调用 `loop/run` 仍是 ADR-0090 支持的单 turn DSL API，不整项标 deprecated、不改描述性 `entry_tool`。
  - **默认 harness ≠ 默认暴露 `loop/meta_loop`**；两者迁移门槛分开；演示/推荐组合在未准备好前应显式 pin `false`（demo 当前默认暴露 `loop/meta_loop`，回归需单独处理）。
- **备选**：
  - 选项 B：保留默认 false，但要求两种模式必须显式声明（移除默认 legacy 的隐式行为），legacy 带可断言弃用信号；
  - 选项 C：长期默认 legacy（不推荐，继续架空 ADR-0090 的核心叙事）。
- 两种/三种选项都要更新：`pdk_chat_demo/config.json`、示例、测试夹具、文档（`chat_session.h` 注释 / README / 架构文档）。
- **默认切换的兼容语义（ADR 必须定义）**：
  - 有 provider 但未设置 `set_model_capabilities` 时：走 ADR-0091 已定义的 `CapabilityUnknown` fail-fast（不得静默选择自由文本/legacy）；
  - 仅 mock provider / provider 为空 / 先构造 `ChatSession` 后注入 provider 的行为矩阵；
  - 显式 `enable_turn_loop=false` 的兼容承诺、弃用信号的具体可观察形式（日志/配置警告/返回字段）与回滚方式；
  - 受影响调用点清单（demo config、示例、测试夹具、外部配置）与迁移说明；
  - **`L-C9` 取消断链先修**（`request_stop()` → 与 harness `current_token_` 同一取消域），否则默认翻转会导致取消能力回归。

**验收判据**
- [ ] 默认构造/默认配置的路径有唯一可判定结果；文档与代码一致（阶段 B 默认翻转待做）；
- [ ] 开关 × provider 缺失/L1/L3 × 能力位缺失/true/false × mock/real 的完整矩阵有 spy 断言实际走的路径（阶段 A 已覆盖显式 true 缺 provider；**完整矩阵骨架随 Gate 3 前切片落地**（缺省格期望由 `kExpectedDefaultTurnLoop` 驱动），阶段 B 翻转常量至 `true` 后完成 V1 整条闭合）；
- [ ] 显式 `enable_turn_loop=true` 缺 provider/harness 时 fail-fast，绝不调用 `loop/run`；显式 legacy 有可断言的弃用信号（阶段 A 已实现并回归 explicit true fail-fast；显式 false 弃用信号尚未实施）；
- [ ] `request_stop()` 与外部 token 在 provider 中/工具中均可停止 harness（`L-C9` 回归测试）；
- [ ] 两条路径各自有回归测试；`max_turns` 用尽仍非错误；native/free-text 选择服从 ADR-0091；`loop.*` 事件不复活；
- [ ] 有迁移说明、回滚路径与 PDK 独立仓构建验证；不改 ADR-0090 的归属语义（不引入第二个循环持有者）。

**进展（2026-12-21，ADR-0095 阶段 A）**
- `pdk/chat_session/src/chat_session.cpp`：显式 `enable_turn_loop=true` 但缺 `turn_provider_` 或 `harness_` 时 fail-fast（`success=false` + 可诊断 `error_message` + `harness.run.error` 事件 `ProviderNotConfigured`/`Unknown`），不再静默回落到 legacy `loop/run`；显式 `enable_turn_loop=false` 仍走 legacy（兼容）。
- 阶段 B（`AgentConfig.enable_turn_loop` 默认值翻为 `true`）**未实施**：按 ADR-0095 D4 需签批后 1 个 Sprint 且阶段 A 观察 ≥5 工作日；demo `config.json` 默认暴露 `loop/meta_loop` 的过渡期 pin 仍待处理。
- 回归测试：`examples/pdk_chat_demo/tests/test_agent_harness.cpp` 新增「显式 true 缺 provider fail-fast，不回落 legacy loop/run」用例（`test_agent_harness` 通过）。

**路由**：ADR-0090 修订或新 ADR（默认语义/迁移）+ OpenSpec change（实施与测试）。

---

### L-C2 — legacy `loop/run` 的 mock fallback / 死参数 / 假 usage

**证据（as-built）**
- `pdk/loop_agent/src/pdk_entry.cpp` 的 `loop/run` 实现在 `!tls_parent_provider || mock_fallback_mode` 时返回 mock 结果：`success=true`、`ok=true`、`steps=1`、`tokens_used=42`、`cost_usd=0.001`，`response` 为占位文本。
- 真实 DSL 路径返回 `tokens_used=0`、`cost_usd=0.0`（未接真实账本）；`steps` 取 `child->get_last_traces().size()`。
- `max_steps`：ADR-0090 §2.10 已决定废弃；当前 `chat_session.cpp` 构造 `loop_args` 已不再传该参数（oracle 2026-12-21 复核；`grep max_steps` 在 `chat_session.h/cpp`、`pdk_entry.cpp` 无命中）⇒ 仅保留**历史事实清理/文档残留核对**，不再列为“实现或删除”的新工作。
- legacy 路径不再发 `loop.*` 事件；`bus_ptr` 仍作为历史参数传递，但当前代码没有对应事件发射点。
- `ChatSession::chat()` 在 `provider == "mock"` 时显式传 `mock_fallback=true`；这使 mock 生产配置与“缺 provider 也假成功”混在一起。

**风险 / 影响**
- 缺 provider 时返回 `ok=true` ⇒ 假成功、错误被静默掩盖；
- 用量账本（tokens/cost）失真，影响预算、观测、评估与反向指标；
- 死参数导致调用方以为有步数限制但实际没有；
- 与 `loop/meta_loop` 的 `ProviderNotConfigured` fail-fast 语义不一致。

**建议处置**
- 无 provider 时 fail-fast：返回 `ok=false` / `success=false` / `error_code="ProviderNotConfigured"`（与 ADR-0094 D3 对齐）；只有测试/显式 `mock_fallback=true` 时允许 mock，且应带清楚标记（例如仅测试夹具使用、或返回 `mock=true` 字段）。
- `max_steps` 按 ADR-0090 §2.10 保持退役：核对并清理文档/描述残留；**不要**重新实现或把旧参数加回公开契约。
- 接通真实 token/cost：从统一账本读取；若 provider 不返回 usage，明确 `usage_available=false` / `estimated=true`，不要编造 `42` / `0.001` 或静默 `0`。
- 移除/标明无用的 `bus_ptr` 参数和 legacy 事件语义；文档标注 `loop/run` 为 deprecated（与 `L-C1` 联动）。

**验收判据**
- [ ] 未设 parent provider 且非显式 mock 模式：`ok=false`、`error_code=ProviderNotConfigured`；不返回占位成功文本；
- [ ] 显式 mock 测试路径有可识别标记，生产路径无法误走；
- [ ] usage 字段为真实统计或明确不可用标记；单测覆盖；
- [ ] `max_steps` 不再作为公开/调用契约残留（仅历史文档注记）；不新增实现；
- [ ] legacy 路径有弃用/迁移说明（仅 ChatSession 隐式 fallback，direct `loop/run` 仍受支持）。

**进展（2026-12-21，L-C2a 已完成）**
- `pdk/loop_agent/src/pdk_entry.cpp`：parent provider 未设置且未显式 `mock_fallback=true` ⇒ 返回 `ok=false` / `success=false` / `error_code="ProviderNotConfigured"`（不再假成功）。
- 显式 `mock_fallback=true` 仅保留给 mock/测试装配，且 `tokens_used=0` / `cost_usd=0.0` / `usage_available=false`（不再伪造 `42` / `0.001`）；真实 DSL 与取消路径同样标 `usage_available=false`。
- 测试更新：`test_loop_agent_plugin`（缺 provider 失败 + 显式 mock 不伪造 usage）、`test_loop_agent_fork_join`（缺 provider 失败）、`test_e2e_mock`（mock 路径 tokens/cost 为 0）；`pdk/loop_agent/README.md` 输出契约表同步；相关测试已通过。
- 尚未完成：真实 token/cost 账本接通（随 E2 / 预算单账本）、`loop/run` 弃用/迁移说明的完整收口。

**路由**：OpenSpec change（行为/输出契约变更；涉及 `pdk/loop_agent`、测试、文档）。

---

### L-C3 — 工具执行回路 / Coordinator 信封吞结构化 `error_code`

**证据（as-built；2026-12-21 代码复核）**
- **harness 工具执行回路**：`include/agenticdsl/tools/tool_call_executor.h` 的 `execute_one_call` 在工具返回 raw JSON 含 `error` 或 `ok=false` 时，令 `outcome.result.ok=false` 并把 `outcome.result.error_code` / `meta.error_code` 写成 `ErrorCode::Unknown` / `"Unknown"`（约 `:425-437`）；`make_tool_message` 回填 `{ok, data, meta}`（约 `:278-287`）。即使 raw data 自带 `data.error_code`/`error_code`，`meta` 侧仍被覆盖为 `Unknown`。
- **Coordinator 原始结果归一**：`src/common/tools/tool_coordinator.cpp` 在 raw JSON 含字符串 `"error"` 或 `"success": false` 时返回 `ToolResult::error(ErrorCode::Unknown, ...)`（约 `:804-818`）；审计事件 `tool.audit.completed` 的错误码是 `"tool.error"`（约 `:858,866`），并非具体错误码。
- `turn-loop-example-2026-12.md` 观测基准明确要求“断言一律用 `data.error_code`，不断言 `meta.error_code`”；ADR-0094 D3/§六.7 也记录 envelope/错误码丢失风险（需与上述实际路径区分表述）。
- `ToolResult` 通过 `{ok, data, meta}` 回填 `role:"tool"` 消息；失败时调用方必须读 raw data 的 `data.error_code` 才拿得到具体码。
- **类型系统缺品**：共享 `ErrorCode` 枚举（`src/core/types/tool_result.h:40-76`）**没有 `ProviderNotConfigured`**；`string_to_error_code()` 对未知字符串返回 `ErrorCode::Unknown`（`:108-129`）；ADR-0094 D3 又明确禁止为该桥接码直接新增枚举值。⇒ 必须裁决“**已知值 typed enum + lossless wire string**”契约，而非只改两处赋值。
- **遗漏消费点**：`make_tool_message()` 只投影 `{ok,data,meta}`（`include/agenticdsl/tools/tool_call_executor.h:278-287`）；ToolCoordinator 的 `tool.execution.end` 仍固定传 `nullopt`（`src/common/tools/tool_coordinator.cpp:872-874`）；审计 `tool.audit.completed` 固定 `tool.error`（`:858,866`）。

**风险 / 影响**
- `BudgetExhausted`、`ToolNotRegistered`、`InvalidParams`、`ProviderNotConfigured` 等结构化错误在 harness 工具执行/Coordinator 消费层退化为 `Unknown`（或审计里只剩 `tool.error`）；
- 上层无法按错误类型决定重试/降级/终止；评估与观测无法可靠分类；
- 促成“字符串嗅探”而非类型化错误契约；扩展码无 lossless 表示。

**建议处置**
- **先定 ADR-0023 amendment 方向**（“lossless wire string + 已知值 typed enum”）：canonical wire 写入形式 = `meta.error_code`（无损字符串）+ `meta.error_message`；顶层 `error_code` 是已知值的 typed mirror（不承载扩展码）；`ToolResult.error_code` 枚举只表达已知 canonical 值，未知扩展不得反向覆盖原文；同时把 ADR-0023 §1.1 的 `error: {code,message}` 嵌套信封与 raw `error` 降为 legacy 读取路径，关闭已登记的文档-实现不一致（ADR-0023 §实施调整注记）。
- `ToolCallExecutor`/`ToolCoordinator` 不得将已知结构化错误覆盖为 `Unknown`；审计事件也应保留具体错误码；先识别结构化 envelope，再处理 legacy raw JSON；字符串 `error` 只能提供消息，不能降级已有错误码。
- 写死字段优先级/冲突失败规则：`meta.error_code`（canonical）→ 顶层 `error_code`（typed mirror）→ legacy `error.code`（ADR-0023 §1.1）→ legacy raw `data.error_code` → 字符串 `error`（仅消息）；保留旧读取路径双读兼容期；`ok=false ⇒ error_code`、`ok=true ⇒ 不带失败码`。
- 所有关键码（`BudgetExhausted`、`ToolNotRegistered`、`InvalidParams`、`ProviderNotConfigured`、`PermissionDenied`、`Cancelled`）增加从子引擎→工具→Coordinator→harness 的端到端测试；覆盖 backend/no-backend、`ToolResult::to_json/from_json` round-trip、`make_tool_message` 投影、`tool.execution.end`、`tool.audit.completed`，以及“raw data 带错误码但字符串 `error` 同时存在”的边界。

**验收判据**
- [x] ADR-0023 amendment 已裁决 lossless wire code / 字段优先级 / 兼容期；`ProviderNotConfigured` 等扩展码可无损保存与 round-trip；
- [x] 经 `CoordinatorBackend`/harness/审计/事件消费时，上述错误码不再变成 `"Unknown"` / `"tool.error"`；
- [x] `ok=false` 必有 `error_code`、`ok=true` 不携带失败码的不变量有表驱动测试；
- [x] 覆盖 `make_tool_message` 投影、`tool.execution.end`、`tool.audit.completed` 与旧 `data.error_code` 双读；regression 不依赖 message 文本嗅探。

**进展（2026-12-21，C3 核心实现完成；`test_tool_result`、`test_tool_event_payload_shape`、`test_tool_coordinator*`、`test_tool_execution_events`、`test_tool_cancel_semantics`、`test_tool_exposure_tiering`、`test_tool_parallel_execution` 均通过）**
- `src/core/types/tool_result.h`：新增 ADR-0023 v1.1 字段优先级读取（`meta.error_code` > 顶层 `error_code` > `error.code` > `data.error_code` > 字符串 `error` 仅消息）、冲突来源记录 `meta.error_code_conflict`、信封归一化（失败必有非空 canonical wire code；成功清除残留失败码）、round-trip 保留扩展 wire 原文且 `ErrorCode` 视图为 `Unknown`（未知扩展不写误导性顶层 mirror）。
- `include/agenticdsl/tools/tool_call_executor.h`：raw JSON 结果不再把结构化码覆盖成 `Unknown`；`make_tool_message` 投影 canonical `meta.error_code`/`meta.error_message`；`tool.execution.end` 改为携带具体 wire code（字符串），异常兜底用 `Unknown` 而非 `nullopt`。
- `src/common/tools/tool_coordinator.cpp`：raw JSON 归一使用同一优先级；所有返回经 `finish` 归一化并让 `tool.execution.end` 携带具体 code；`tool.audit.completed` 使用具体 wire code（不再固定 `tool.error`）；post-hook 拒绝审计保留扩展码。
- 新增/扩展测试：`tests/test_tool_result.cpp`（扩展码 round-trip、优先级/冲突、legacy 双读、`ok=false`/`ok=true` 不变量）、`tests/test_tool_event_payload_shape.cpp`（no-backend/backend 执行回路、tool message、`tool.execution.end`、`tool.audit.completed`、校验拒绝 `InvalidParams`）。
- 尚未完成：工具产出端（各 PDK 工具）逐个切换到 canonical 字段的审计、真实 LLM E2E 覆盖与独立 `hydraforge-pdk` 构建验证。

**路由**：先做 **ADR-0023 amendment**（契约裁决）；再 OpenSpec change（实施/测试）；作为 `L-C2`/`L-I2`/`L-I6` 的前置。

---

### L-C4 — `tls_parent_provider` 在并行 worker 线程失效

**证据（as-built）**
- `pdk/loop_agent/src/pdk_entry.cpp` 使用 `thread_local` 的 `tls_parent_provider`；装配期由 `loop/set_parent_provider` 设置。
- ADR-0094 D6 / `pdk/loop_agent/README.md` 明确：harness 默认并行执行同 turn 的多个 tool call，worker 线程上 TLS provider 为空 ⇒ `loop/meta_loop` 返回 `ProviderNotConfigured`；这是已知限制。
- **双接口缺口（oracle 2026-12-21 复核）**：harness 持有 `ITurnProvider`（`chat_session.cpp:244-249`），`set_provider()` 只接收 L3；meta-loop 子引擎需要 `ILLMProvider`（`pdk_entry.cpp:597-606`）；`set_llm_provider()` 会把 L1 适配为 L3（`chat_session.cpp:611-612`），但不保留可供子引擎解析的 L1 句柄。`ToolCallContext` 目前也没有 provider/budget/stop_token（`src/common/policy/execution_policy.h:233-268`）。
- `agent_harness.cpp` 通过 `execute_tool_calls` 执行工具批次；harness 的多工具并发语义是其特性而非异常。

**风险 / 影响**
- 模型在同一 turn 同时调用 `loop/meta_loop` 与普通工具时，meta-loop 随机失败（取决于并发调度）；
- thread_local 裸指针生命周期脆弱：宿主替换 provider、跨线程、子引擎重入都可能失效；
- 若简单往 `ToolCallContext` 塞裸 `ILLMProvider*`，会忽略 ITurnProvider/ILLMProvider 双接口与生命周期，形成第二次临时上下文设计；
- 该限制与“SOTA agent 并行工具调用”方向冲突。

**建议处置**
- 由 **ADR-0096** 先定执行作用域内的 provider 模型：显式 resolver/bundle，区分 L3 `ITurnProvider` 与 L1 `ILLMProvider`；建议 `set_llm_provider()` 同时满足两者（保留 L1 句柄或解析器），只 `set_provider(ITurnProvider)` 时 harness 可用但 meta-loop 必须明确返回 `ProviderNotConfigured`（不写反向适配器）。
- 将 provider 绑定改为 **显式 execution/tool-call context** 传递（作为 ADR-0096 的 E1 垂直切片），`loop_agent` 从上下文取 provider，不依赖 TLS 全局指针；不要先做临时 provider context 再在 `L-I1` 重建一次。
- 如果短期保留 TLS，只作为兼容过渡并写明；最终必须删除 TLS 权威路径。
- 补测：同一 turn 并发调用 `loop/meta_loop` + `calculate`（或两个 LLM 工具）、不同 run 不同 provider 重入、子引擎嵌套不串 provider；覆盖 L1/L3 两种装配来源。

**验收判据**
- [ ] 并行 tool-call 批次中的 `loop/meta_loop` 不再返回 `ProviderNotConfigured`；
- [ ] provider 生命周期由调用上下文/宿主明确持有，不靠裸 TLS 指针；
- [ ] 并发/重入回归测试覆盖。

**路由**：OpenSpec change；若改变 tool 执行上下文/公开接口，需与 ADR-0090/0094 边界对齐。

---

### L-C5 — 预算 / 取消不贯通

**证据（as-built）**
- harness 侧：`ChatSession` 通过 `llm_call_consumer_` 接 `DSLEngine::get_budget_controller().try_consume_llm_call()`，仅覆盖 harness 直连 provider 调用；`HarnessRunResult.tokens_used/cost_usd` 只累加 harness 自身 provider 响应（ADR-0094 D6）。
- 子引擎侧：`/__meta__` 的 `max_llm_calls: 6`、`max_nodes: 40`、`max_subgraph_depth: 3`、`max_duration_sec: 120` 是 **per-invocation**，每次 `loop/meta_loop` 新建子引擎即重置；父 `BudgetController` 对子引擎仅记账/不拦截（ADR-0094 D4）。
- 架构文档 Q6 记录：harness 与 `ExecutionSession` 两套 `BudgetController` 未打通；`/__meta__` 上限是否约束 harness turn 仍开放。
- 取消/超时：ADR-0094 D6 记录 `ToolFunc` 无 `stop_token`，`generate_subgraph` 直连 provider 用空 token；`max_duration_sec` 只在 `finalize_execution` / YIELD 检查，不能打断进行中的 provider 调用。
- 观测：ADR-0094 D6 记录 `HarnessRunResult` 用量不含 meta-loop token，而父 CostTracker 含 ⇒ 两套口径分裂。

**风险 / 影响**
- 总成本不可靠上限：`max_turns × per-invocation` 可能放大，父预算不能硬截断子引擎；
- 用户取消无法及时中止正在进行的 meta-loop/provider 调用；
- 成本/用量口径分裂影响可观测性、评测与计费。

**建议处置（由 ADR-0096 裁决“run 级执行作用域”为唯一跨层权威；分 E1/E2/E3 垂直切片）**
- **执行作用域**：每次 `chat()` 创建根 run scope；外部 token 与内部 `stop_source` 链接到同一取消域（含 `L-C9`），子调用继承；父 scope 活过所有已 join 子调用。
- **预算与超额语义**：
  - 保留 `max_turns` 的控制流语义（用尽非错误）；保留 `max_subgraph_depth` 优雅收尾、`max_llm_calls/max_nodes` 既有局部失败语义；
  - ADR 必须列“父 run 限额 vs 子 `/__meta__` 限额同时存在”的真值表：扣减顺序、取 min/预留方式、谁先耗尽、返回 `constraint_scope/constraint_kind`、局部优雅收尾 vs 全局失败如何区分；
  - `remaining_budget` 在 prompt 中只是快照，不能作为并发扣减权威；共享预算需原子 reservation；
  - `std::stop_token` 是**协作取消**，不承诺强杀不配合 provider；硬隔离超时另走进程隔离方案（不在 ADR-0096 虚称硬实时截断）。
- **用量总账（单账本多投影）**：
  - 每次真实 provider 响应只记一次；harness、子引擎、`generate_subgraph`、ProviderLLMTool 都写入同一 run ledger；（注：该句为**目标口径**；as-built 接线现状见 ADR-0096 D4 2027-01-01 现行口径订正 —— 已接面仅 harness 自身 `llm_call`；裁决 `.rddf/reviews/adr-0096-d4-ruling.md`）
  - `HarnessRunResult`、`ChatResult`、CostTracker 兼容视图、事件、ToolUsage 聚合都是该账本的**投影**；**禁止把 harness usage + CostTracker + ToolUsage + 事件用量相加**（会双计）；
  - usage 缺失/估算逐项标记（`estimated` / unavailable），不得用 0 或默认价格伪装精确值。
- **回滚**：以 additive context/adapter 保留旧签名；可退回“显式 provider + per-invocation 独立预算”，但不得退回 TLS；不长期双写两个权威账本。

**验收判据**
- [ ] 设定 run 级预算后，多轮 turn + 多次 meta 调用不能突破总上限；父子限额同时耗尽/同时存在有真值表与表驱动测试（含零/负/超大、恰好等于/超 1、重试、取消后释放）；
- [ ] 取消 token / `request_stop()` 能打断进行中的 provider/meta/工具/生成/fork 调用，返回 `Cancelled`；覆盖各时间点；有“不配合 provider”的边界测试与文档说明；
- [ ] 同一 turn 两个 meta 调用、meta 与普通工具并行、不同 run 不同 provider 重入均不串 provider、无 TLS、无悬垂；
- [ ] `sum(provider_usage) == run_ledger == HarnessRunResult/ChatResult`（同一账本投影）；含“工具再次携带 usage 不得双计”的反例；缺 usage 有明确标记；
- [ ] 表驱动测试覆盖：`max_subgraph_depth` 耗尽 = 优雅收尾；`max_llm_calls`/`max_nodes` 耗尽 = 硬失败；运行总预算耗尽；`/__meta__` 缺失/非法；多次 `loop/meta_loop` 是否重置预算。

**路由**：ADR（预算/取消语义）+ OpenSpec change（实施）；与 [loop-contracts-observability](loop-contracts-observability-2026-12.md) `L-I1` 联动。

---

### L-C6 — 审批 / 暴露度 / 策略不穿透子引擎

**证据（as-built）**
- harness 侧：`exposure_policy`、`skill_scope_resolver`、`approval_gate`、`tool_backend`、`extension_registry` 都在 `AgentHarness`/`ChatSession` 层生效。
- 子引擎侧：ADR-0094 D5 记录子 `DSLEngine` 的 `ApprovalHandler` 默认 auto-approve（`src/core/engine.cpp:109-113`）且无 bus；当前 `loop/meta_loop` 以白名单把宿主工具挡在外边，但这是“白名单隔离”而非通用策略继承。
- `loop/meta_loop` 不转发宿主工具（`fs/*`/`shell/*` 返回 `ToolNotRegistered`）；一旦未来开放宿主工具转发，审批/审计/权限是必须先解决的问题（ADR-0094 §六后续项 3）。
- `loop/run`、`loop/execute_plan` 创建子引擎时同样没有继承 harness 的暴露度策略与审批门。

**风险 / 影响**
- 组合深度增加时出现“父级拦截、子级放行”的策略漏洞；
- 生成图/子引擎内缺少统一审计事件，安全与治理无法追溯；
- 未来开放宿主工具转发会放大风险（子引擎默认 auto-approve）。

**建议处置（按 ADR-0097：工具面与审批面是两个轴，不能混成一个三态）**
- **工具面**：
  - `isolated`（**当前默认**）= 仅子引擎显式注册的本地工具；
  - `restricted` = 本地工具 + 显式宿主子集（**本轮不开放**）；
  - `inherit` = 继承宿主工具面（留待未来独立宿主转发 ADR）。
- **审批面**：是否继承父 `IExecutionPolicy` 与交互 transport；**不能用工具面三态代替审批判据**。审批仍服从 ADR-0092：`IExecutionPolicy` + 注册表元数据 + 交互通道；无策略、无注册元数据或无可答复 transport ⇒ **fail-closed**。
- 生成图不得自签权限；审批元数据只能取自注册表；`exposure` 只负责可见性，不负责审批。禁止引入通用 `uncensored` 逃生口（现状代码不存在该开关）；既有 yolo 行为若保留，只能由父策略显式决定，不能由子引擎另开逃生口。
- 审批/审计/事件 sink 随上下文传入子引擎；无 bus 不等于免审计；`ToolCallContext` 缺 policy 时 fail-closed。
- 宿主工具转发**默认不开放**；真正开放时另立 ADR（能力授权、审批、审计、防递归、并发与生命周期）。

**验收判据**
- [ ] 工具面 × 审批面 × 元数据 × transport 的表驱动正反向测试；工具面精确默认 = `isolated`；
- [ ] 未允许但已注册的宿主工具返回 `PermissionDenied`；真正不存在的工具才返回 `ToolNotRegistered`；
- [ ] 父拒绝则子拒绝；需审批调用只询问一次、只审计一次；并行/嵌套审批无死锁；
- [ ] 非测试路径不得出现 `make_test_auto_callback(true)` 的继承（`src/core/engine.cpp:108-113`）；无 bus 不等于免审计；
- [ ] `fs/*`、`shell/*` 默认拒绝有负向测试，且错误码能穿透 ADR-0023 信封；无 `uncensored` 逃生口。

**路由**：ADR（安全/权限模型）+ OpenSpec change 实施。

---

### L-C7 — fork 分支内 `generate_subgraph` 不重建（M8）与 fork 串行语义

**证据（as-built）**
- `meta-loop-architecture-2026-12.md` M8：动态图重建只发生在主 `execute` 循环节点完成后；`FORK`/`JOIN` 在 `run_main_loop` 提前 `continue`，`execute_parallel`（taskflow 路径）无重建逻辑 ⇒ fork 分支内生成的图不会被展开（I7 文档约束，无代码强制）。
- 同文档 §七 失败模式表：`fork 分支内 / 并行路径生成` = “不重建（M8）”。
- `turn-loop-example-2026-12.md` D3 S4：当前 `execute_fork_branches` 串行；不断言并发；不把 `generate_subgraph` 放在 fork 分支内。
- `lib/loop/fork_join.agent.md` 的 3 个 task 通过 `loop/process_task` 分支执行；C++ `ForkJoinLoop` 则用 `DomainWorkerPool` 4 worker 真并行。

**风险 / 影响**
- 模型可能在生成图里把 `generate_subgraph` 放进 fork 分支（尤其递归分解）；当前行为**依赖执行路径/后续拓扑**：串行 `execute()` 中 fork 分支自身提前 `continue` 不触发重建，但后续普通节点完成后可能触发 `rebuild_dynamic_graph`；`execute_parallel()` 路径无重建逻辑 ⇒ 行为不确定、不是可依赖契约（不能写成“一概永不展开”）。
- “fork 并行”在 DSL 调度器与 C++ 原语之间语义不同，使用者容易误判性能与执行顺序；
- 无错误提示会让调试困难。

**建议处置**
- **先取证（P0）**：补两个入口测试锁定当前行为：① 串行 `execute()` 中“fork 内生成、后续普通节点触发重建”；② `execute_parallel()` 无重建路径。之后按入口写清“不支持”的准确含义。
- **再收口（推荐 P0）**：在解析/校验/生成阶段**确定性拒绝** `fork` 分支内使用 `generate_subgraph`，返回可诊断错误码（以现有 taxonomy 选定并登记）并有负向测试；文档写明“fork 分支当前串行、分支内生成不是受支持契约”。不保留“静默跳过”。
- **再议能力（P1/后续）**：如需要该组合，另立 OpenSpec/ADR 设计 fork/并行路径的动态图重建（涉及调度器并发与合并语义、ADR-0089 D8 与 benchmark）；不要在没有测试与语义定义的情况下暗开。
- 明确 DSL fork 的并发语义：文档写“当前串行”并配测试；若要改成真并发，另案评估与 C++ `ForkJoinLoop` 对齐（不得在未评审下改固定 4-worker 行为）。

**验收判据**
- [x] 两个入口测试（串行 `execute()` 后续节点触发重建；`execute_parallel()` 无重建）先有实测结果，文档按结果描述而非绝对化；
- [x] fork 分支内 `generate_subgraph` **必须被校验拒绝**并返回可诊断错误码（有负向测试）；不得静默跳过/不展开；
- [x] 校验拒绝发生在注册/执行前，错误可定位到 fork 分支/节点路径；
- [ ] DSL fork 串行/并行语义在文档与测试中固定，且与 C++ `ForkJoinLoop` 的区别写清（既有 `test_fork_join_dsl_real_parallel` / `turn-loop-example` D3 S4 已描述串行；本轮未改并发语义）；
- [ ] 若未来支持重建：另立设计/测试后才开放，本轮不做。

**进展（2026-12-21，L-C7 已完成拒绝与入口取证）**
- 解析层确定性拒绝：`src/modules/parser/markdown_parser.cpp::validate_no_generate_subgraph_in_fork()` 在 `parse_from_string()` 返回前遍历所有 fork 分支（遇 JOIN 为分支边界；嵌套 fork 也遍历），对分支内 `generate_subgraph` 抛 `InvalidParams: generate_subgraph is not supported inside a fork branch (fork: <path>, branch: <path>, node: <path>)`。
- 负向/边界测试：`tests/test_generate_subgraph_e2e.cpp` 新增 3 条（fork 分支内拒绝并定位路径；JOIN 之后的 `generate_subgraph` 允许；动态生成图内 fork 分支生成同样被拒绝）。`test_generate_subgraph_e2e` 通过。
- 入口取证：`tests/test_execute_parallel.cpp` 新增 2 条（串行 `execute()` 会重建执行节点期间 append 的动态图；`execute_parallel()` 不重建/不执行该动态图）。`test_execute_parallel` 通过。

**路由**：OpenSpec change（校验/错误码/文档/负向测试）；动态重建实现另立设计。

---

### L-C8 — deprecated C++ loop 清理与 manifest / registry 漂移

**证据（as-built）**
- ADR-0089 v1.4：`ReactLoop` / `PlanExecuteLoop` / `DEFINE_AGENT` 生成类 `[[deprecated]]`；`ForkJoinLoop` 不弃用；观察期 ≥1–2 月后由用户决策是否启动 `delete-deprecated-cpp-loops`。
- `include/agenticdsl/pdk/agent_loops/react_loop.h`、`plan_execute_loop.h`、`agent_macros.h` 可见 deprecated 标记/注释；`pdk/g1_coding_assistant/src/g1_agent.cpp` 仍使用 `DEFINE_AGENT(CodingAssistant, ::hydraforge::pdk::AgentLoopType::React)`。
- `pdk/loop_agent/pdk_manifest.json` 的 `provided_tools` 为 `["loop/run", "loop/plan_execute", "loop/fork_join", "loop/meta_loop"]`；但 `pdk_entry.cpp` 实际注册的工具为 9 个 loop 工具（`loop/run`、`loop/decide_react`、`loop/execute_plan`、`loop/meta_loop`、`loop/process_task`、`loop/set_capture_mode`、`loop/set_parent_provider`、`loop/run_plan`、`loop/run_verify`），其中 `loop/plan_execute` / `loop/fork_join` 未注册；manifest 的 `capabilities` / `output_schema` 等字段也需同批核对（以 grep/脚本输出为准）。

**风险 / 影响**
- 新读者仍可能在 C++ 旧原语、DSL 模板、harness 之间做错误选择；编译 warning 与历史文档形成认知负担；
- `g1_coding_assistant` 对 deprecated 宏的编译依赖让“删除”无法彻底执行；
- manifest 与注册表漂移会误导插件发现/测试/文档。

**建议处置**
- 按 ADR-0089 v1.4 观察期结论执行：要么删除 `ReactLoop`/`PlanExecuteLoop`/`DEFINE_AGENT`（并迁移 `g1_coding_assistant` 到非 deprecated 路径），要么迁到 `legacy/` 命名空间并只保留兼容入口；结论需 ADR/负责人确认，不能在清理文档中单方面决定。
- 保留 `ForkJoinLoop` 的定位说明：库级并行原语（默认 handler 仅回显参数），不是 LLM agent loop。
- 先定 manifest 方向：**按实际注册工具对齐，删除不存在的 `loop/plan_execute`/`loop/fork_join` 声明，不新增实现**；同时核对 `capabilities`/`output_schema` 等字段；再修正 `pdk_manifest.json` 并增加 `pdk_entry` 注册表与 manifest 的一致性守卫测试。

**验收判据**
- [ ] 代码库中新代码不引入已 deprecated 的 loop 类/宏（或仅剩登记的 legacy 过渡点并有 ADR 依据）；
- [ ] `pdk/g1_coding_assistant` 编译不再依赖 deprecated React 宏（或明确豁免记录）；
- [ ] manifest `provided_tools`/`capabilities`/`output_schema` 与 `pdk_entry.cpp` 实际注册/行为一致，并有守卫测试/命令可核对。

**路由**：OpenSpec change（清理/manifest 更新）；删除 deprecated 类按 ADR-0089 v1.4 既有 trackers 走独立变更。**进展（2026-12-21）**：`pdk_manifest.json::provided_tools` 已按实际注册表对齐（9 个 loop 工具，删除不存在的 `loop/plan_execute`/`loop/fork_join` 声明）；一致性守卫与 deprecated 删除仍待后续 change。

---

### L-C9 — `ChatSession::request_stop()` 与 harness `current_token_` 取消断链

**证据（as-built；oracle 2026-12-21 复核）**
- `ChatSession::request_stop()`（`pdk/chat_session/src/chat_session.cpp:640-650`）停止的是 `CancellationRegistry` 中 `resolve_source(cancellation_id)` 的 `stop_source`。
- `chat()` 在每次调用总是 register `std::make_shared<std::stop_source>()`（`:748-756`），但只在外部 `token.stop_possible()` 时把外部 token 赋给 `current_token_`；**从未**把 `source->get_token()` 写入 `current_token_`。
- harness 路径实际把 `current_token_` 传给 `AgentHarness::run()`（`:802-808`）；legacy `loop/run` 则使用 `cancellation_id` 从 registry 解析 token（旧路径可被 `request_stop()` 取消）。⇒ 切到 harness 后 `request_stop()` 可能不再能取消在途 run（取消能力回归）。

**风险 / 影响**
- 默认路径从 legacy 切到 harness 时，`request_stop()`/`dispose()` 的取消语义静默丢失；用户取消可能无法中止 provider/工具调用；
- 这是 `L-C1` 默认翻转的普遍前置（不只是 `L-C5` 的 meta-loop 增强）。

**建议处置**
- 将内部 `stop_source->get_token()` 与外部 token 链接到同一取消域（或等价组合 token），使 `current_token_` 能被 `request_stop()` 触发；确保 `dispose()` 也生效；清理/注销时机保持正确。
- 不恢复 legacy `loop.*` 事件、不改变 `max_turns` 语义。
- 增加 harness 取消回归测试（provider 中、工具执行中、生成中、取消前/后）；覆盖外部 token 与 `request_stop()` 两条路径。

**验收判据**
- [ ] harness 路径中 `request_stop()` 能在 provider 调用中与工具执行中停止 run（返回 cancelled 语义），且 dispose 同样生效；
- [ ] 外部 `chat(token)` 的取消仍工作；取消后无残留 token/注册项；
- [ ] 测试覆盖取消时间点与重复取消；该测试先于默认路径翻转合入。

**路由**：直接修复/小 change + 回归测试；作为 `L-C1` 的前置。

**进展（2026-12-21）**：`pdk/chat_session/src/chat_session.cpp` 已把 `current_token_` 绑定到 registry 注册的 `stop_source`，外部 `chat(token)` 经 `stop_callback` 桥接到同一 source；`examples/pdk_chat_demo/tests/test_agent_harness.cpp` 新增 `request_stop()` 与外部 token 两条 harness provider 取消回归（`test_agent_harness` 187 assertions / 29 cases PASS；cancellation/meta_loop 回归 5/5 PASS）。工具中/生成中/dispose/重复取消的独立回归仍按上方验收判据后续补测。

---

## 四、建议实施顺序与依赖

> 顺序按 oracle 复核建议重排：**先决策包 → 独立正确性小改 → 错误契约 → E1/E2/E3 垂直切片 → 默认翻转两阶段 → 后续能力**；不要把多个依赖项捆成一个“小 change”。

1. **决策包已签批（2026-12-21 作者裁决）**：ADR-0095（默认路径）、ADR-0096（run 级执行作用域：provider/取消/预算/用量）、ADR-0097（子引擎工具面/审批/审计）、ADR-0023 v1.1 amendment（lossless wire code）；ADR-0094 按 as-built 签批（D4/D6/V7 限制保留，待 ADR-0096 实施同步）。
2. **独立正确性小改（不依赖默认翻转）**：
   - **先修 `L-C9`**：`request_stop()` token 链接 + harness 取消回归测试（默认翻转前置）；
   - `L-C7`：先补两个入口取证测试，再做 fork 内 `generate_subgraph` 确定性拒绝 + 负向测试 + 文档；
   - `L-C8` manifest 对齐（删除 `loop/plan_execute`/`loop/fork_join` 声明，**不新增实现**）+ 一致性守卫；deprecated 删除另排；
   - `L-C2a`：去除缺 provider 假成功及伪造 usage（usage 暂不能归因就明确 unavailable）。
3. **C3 错误信封**：先落 ADR-0023 amendment；再 OpenSpec 独立覆盖 Coordinator 与 harness 两条路径。
4. **E1/E2/E3 垂直切片（由 ADR-0096/0097 派生，每片独立 OpenSpec）**：
   - E1：显式 provider 模型 + run scope/取消链接（`L-C4` 的 provider bundle 部分 + `L-C5` 取消）；
   - E2：分层预算 + 单账本多投影（`L-C5`）+ `L-I1` 最小贯穿；
   - E3：子引擎工具面/审批/审计（`L-C6` + `L-I3` 最小部分）。
5. **默认路径分两阶段**：
   - 阶段 A：显式 `enable_turn_loop=true` 但 provider/harness/能力位不完整时 fail-fast（不静默落回 legacy）；
   - 阶段 B：harness-only 默认翻转在 `L-C9` 修复、兼容矩阵、E1/E2 通过后进行；
   - **默认 harness ≠ 默认暴露 `loop/meta_loop`**：demo 若默认暴露 meta-loop，须再等 E1/E2、ADR-0097 最小安全闭环（ADR-0094 已 as-built 签批）；过渡期 demo config 显式 pin `enable_turn_loop=false`，不被动滑入未准备好的组合。
6. **观测与后续**：`L-I6` 在 `L-C3` 后单独做；`L-I2` 拆 I2a（主题登记/最小事件/usage）与 I2b（Replay/完整账本），在 `L-I1` 最小贯穿后做；`L-I4` 校验/repair 在 I2a 与上下文后单独开；`L-I5`/`L-I7`/`L-I8` 分拆为多个 change/设计（`evolution` 拆 trace 导出 / eval harness / 工具治理 / 离线流水线 / 版本发布回滚），不作为一个大 change；不把 I2/I4/I5 各写成新 ADR（除非触发既有 ADR 变更条件）。
7. **最后清债**：`L-C8` deprecated 删除按 ADR-0089 v1.4 观察期与用户裁决单独立项。

依赖图（文字）：
- `L-C9` 是 `L-C1` 默认翻转的**硬前置**；`L-C1` 影响 `L-C2`（legacy 是否还作为默认路径）与 `L-C6`（harness 策略是否成为默认门面）；
- **库默认 harness 翻转**不必然依赖 meta provider 传播/完整分层预算；只有 demo/配置默认暴露 `loop/meta_loop` 时，E1/E2 + ADR-0097 最小闭环才成为前置（两者分开排期；ADR-0094 已 as-built 签批）；
- `L-C3` 是 `L-C2`（`ProviderNotConfigured` 等错误穿透）与 `L-I2`/`L-I6`（观测）的前置；其公共契约变更先由 ADR-0023 amendment 裁决；
- `L-C4`/`L-C5` 同属 ADR-0096 执行作用域，先做 E1 取消/provider，再做 E2 预算/账本；不要再做一次临时 provider context；
- `L-C7` 取证与拒绝独立，可并行；`L-C8` manifest 守卫不依赖 `L-C3`，可提前。

---

## 五、验证命令（可复现）

```bash
# L-C1 双路径 / 默认开关
grep -n "enable_turn_loop\|use_harness" pdk/chat_session/src/chat_session.cpp include/agenticdsl/pdk/chat_session.h
grep -n "enable_turn_loop" examples/pdk_chat_demo/config.json examples/turn_loop/turn_loop.cpp

# L-C2 legacy loop/run 语义
grep -n "mock_fallback\|tokens_used\|cost_usd\|max_steps" pdk/loop_agent/src/pdk_entry.cpp pdk/chat_session/src/chat_session.cpp | head -60
grep -n "ProviderNotConfigured\|run_meta_loop\|apply_meta_loop_tool_whitelist" pdk/loop_agent/src/pdk_entry.cpp

# L-C3 错误信封 / error_code（实际路径：ToolCallExecutor + ToolCoordinator）
sed -n '410,470p' include/agenticdsl/tools/tool_call_executor.h
sed -n '278,300p' include/agenticdsl/tools/tool_call_executor.h
sed -n '800,875p' src/common/tools/tool_coordinator.cpp
sed -n '40,135p' src/core/types/tool_result.h        # ErrorCode 枚举 / string_to_error_code 映射
grep -n "data.error_code\|meta.error_code" docs/architecture/turn-loop-example-2026-12.md docs/adr/adr-0094-meta-loop-harness-bridge.md

# L-C4 双接口 / L-C9 取消断链 / L-C5 用量来源
grep -n "set_provider\|set_llm_provider\|turn_provider_\|ITurnProvider\|ILLMProvider" pdk/chat_session/src/chat_session.cpp include/agenticdsl/pdk/chat_session.h | head -60
sed -n '630,660p' pdk/chat_session/src/chat_session.cpp
sed -n '742,812p' pdk/chat_session/src/chat_session.cpp
grep -n "struct ToolCallContext" -A 40 src/common/policy/execution_policy.h
sed -n '475,500p' include/agenticdsl/tools/tool_call_executor.h

# L-C4 thread_local provider
grep -n "thread_local\|tls_parent_provider\|set_parent_provider" pdk/loop_agent/src/pdk_entry.cpp
grep -n "execute_tool_calls" pdk/chat_session/src/agent_harness.cpp

# L-C5 预算 / 取消
grep -n "try_consume_llm_call\|llm_call_consumer\|max_subgraph_depth\|max_llm_calls\|terminated_by_budget" pdk/chat_session/src/chat_session.cpp pdk/chat_session/src/agent_harness.cpp src/modules/scheduler/execution_session.cpp src/modules/executor/node_executor.cpp
grep -n "stop_token" src/modules/executor/node_executor.cpp pdk/loop_agent/src/pdk_entry.cpp

# L-C6 子引擎审批 / 策略
grep -n "ApprovalHandler\|auto.approve\|auto-approve" src/core/engine.cpp docs/adr/adr-0094-meta-loop-harness-bridge.md
grep -n "exposure_policy\|approval_gate" pdk/chat_session/src/agent_harness.h

# L-C7 M8 / fork 语义
grep -n "execute_fork_branches\|rebuild_dynamic_graph\|pending_dynamic" src/modules/scheduler/topo_scheduler.cpp
grep -n "M8\|fork" docs/architecture/meta-loop-architecture-2026-12.md | head -40

# L-C8 deprecated / manifest 漂移
grep -rn "\[\[deprecated\|DEFINE_AGENT" include/agenticdsl/pdk/agent_loops include/agenticdsl/pdk/agent_macros.h pdk/g1_coding_assistant/src/g1_agent.cpp
python3 -c "import json;print(json.load(open('pdk/loop_agent/pdk_manifest.json'))['provided_tools'])"
grep -n '"loop/[a-z_]*"' pdk/loop_agent/src/pdk_entry.cpp | sort -u
```

> 以上命令是证据定位命令；状态与行号以执行时输出为准。本文不维护计数副本。
