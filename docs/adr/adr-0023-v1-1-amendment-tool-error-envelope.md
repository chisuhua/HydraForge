# ADR-0023 v1.1 amendment：ToolResult 错误信封 lossless wire code 与字段优先级

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
⏳ tracking: pending（change 目录名不含 0023 ⇒ ADR-TRACKING-01 占位；归档后改 shipped）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0023](adr-0023-tool-result-standard.md)（ToolResult 标准化）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C3`、[loop-contracts-observability-2026-12.md](../architecture/loop-contracts-observability-2026-12.md) `L-I6`
**关联 change**: `backlog: tool-error-envelope-wire-code`（待 planner 立项）
**AC 映射**: 本文 Verification V1–V5 ↔ 实施 change AC（立项后回填）
**审稿记录**: [.rddf/reviews/loop-decision-package-2026-12-21.md](../../.rddf/reviews/loop-decision-package-2026-12-21.md)

---

## 背景与问题

- 当前工具执行/协调信封在失败时会把结构化错误码降级为 `Unknown`：
  - `ToolCallExecutor::execute_one_call` 在 raw JSON 含 `error` 或 `ok=false` 时，将 `outcome.result.error_code` 设为 `ErrorCode::Unknown`、`meta.error_code` 设为 `"Unknown"`（`include/agenticdsl/tools/tool_call_executor.h:425-437`）；`make_tool_message()` 只投影 `{ok,data,meta}`（`:278-287`）。
  - `ToolCoordinator` 对 raw `{"error": ...}` / `{"success": false, ...}` 返回 `ToolResult::error(ErrorCode::Unknown, ...)`（`src/common/tools/tool_coordinator.cpp:804-818`）；审计事件 `tool.audit.completed` 固定使用 `tool.error`（`:858,866`）；`tool.execution.end` 仍传 `nullopt`（`:872-874`）。
- 共享 `ErrorCode` 枚举（`src/core/types/tool_result.h:40-76`）**没有 `ProviderNotConfigured`**；`string_to_error_code()` 对未知字符串返回 `ErrorCode::Unknown`（`:108-129`）。ADR-0094 D3 又明确禁止为该桥接字符串码直接新增枚举值。
- 这使子引擎/工具的结构化错误（`BudgetExhausted`、`ToolNotRegistered`、`InvalidParams`、`ProviderNotConfigured`、`PermissionDenied`、`Cancelled` 等）在消费层不可靠；上层无法按错误分类决策。需要在 **不扩成无穷枚举** 的前提下，保证扩展码可无损传递。

## 决策

### D1 — lossless wire string + 已知值 typed enum

- **canonical wire 字段的写入形式**：失败信封的权威错误码为 **`meta.error_code`（无损字符串）**，配套消息为 `meta.error_message`；`ok=false` 时 `meta.error_code` 必填非空，`ok=true` 时不得携带失败码。这是 `make_tool_message()`（只投影 `{ok,data,meta}`）与子引擎/事件/审计共用的可读投影字段。
- **顶层 `error_code` 是已知值的 typed mirror**：`ToolResult::to_json()` 保留 `ok/data/meta` 与既有可选顶层字段；若存在顶层 `error_code`（来自 `std::optional<ErrorCode>`），它只表达已知 canonical 值，**不承担扩展码的无损表示**，也不得覆盖/丢失 `meta.error_code` 原文。未知/扩展 wire code 在枚举视图中映射为 `ErrorCode::Unknown`（不新增枚举值）。
- **修正既有登记的不一致**：ADR-0023 附录/§实施调整已登记「§1.1 的 `error: {code, message}` 嵌套信封与实现（扁平 `error_code` + meta）不一致」。本 amendment 把 `error: {code, message}`（及 raw 字符串 `error`）定义为 **legacy 读取形式**；新写入 canonical 为 `{ok, data, meta}` + `meta.error_code`（已知值可同时写顶层 typed `error_code` mirror）。`error.code` 不再作为新写入的权威来源。
- `ProviderNotConfigured` 等扩展码按字符串保留；`ToolResult::to_json/from_json` 必须 round-trip 保留 wire 原文（`from_json` 以 `meta.error_code` 为权威、未知扩展→`ErrorCode::Unknown`，不得丢原文）。
- **`ToolResult.error_code`（枚举）只表达已知 canonical 值**，作为可选类型化视图；不新增 `ErrorCode` 枚举值；若未来确需提升某扩展码为枚举，按 ADR 流程另行裁决。

### D2 — 字段优先级与冲突规则

失败判定的读取优先级（高 → 低）：

1. **canonical envelope**：`meta.error_code`（无损字符串；`ToolResult` 以它为准）；
2. **结构化顶层 `error_code`**（字符串/枚举名；现有 `ToolResult::to_json` 的 typed mirror 形式）；
3. **legacy 嵌套 `error.code`**（ADR-0023 §1.1 原文档形式；只读兼容）；
4. **legacy raw `data.error_code` / raw payload 内 `error_code`**（双读兼容期）；
5. **字符串 `error`**：只作消息来源，不产生/不覆盖错误码。

冲突规则：
- 高优先级字段存在非空 wire code 时，低优先级字段不得将其降级/覆盖；
- 多个不同 wire code 同时存在时，以 `meta.error_code` 为权威；记录/审计冲突（可加 `meta.error_code_conflict` 或等价审计字段），不静默取 `Unknown`；
- `ok=false` 必须带非空 wire code（生产者未提供时规范化为 `Unknown` 并留痕；已知错误不得降级）；
- `ok=true` 不得携带失败 error code；进入信封时归一化清除/忽略冲突码。

### D3 — 生产者/消费者归一化

- 工具生产 raw JSON 时：优先返回结构化错误码（`meta.error_code` 或顶层 `error_code`）；若只能提供字符串 `error`，必须配可机读 `error_code`（或明确落 `Unknown` 并留痕）。
- `ToolCallExecutor`/`ToolCoordinator`：先识别结构化 envelope（`ToolResult` 的 `meta.error_code`、raw `meta.error_code`、顶层 `error_code`、结构化 `error.code`），再处理 legacy raw JSON；不得因 `error`/`success=false` 字符串嗅探把已有结构化码写成 `Unknown`/`tool.error`。
- `make_tool_message()`：把权威 wire code（`meta.error_code`）与消息/数据一起投影给模型；`tool.execution.end`、`tool.audit.completed` 等事件/审计必须携带具体 wire code（失败时不得固定 `nullopt`/`tool.error`）。
- 兼容期：旧消费者读 `data.error_code` 与 `error.code` 仍可用；旧生产者的 `{"error": "..."}` 仍可被识别为失败并给 `Unknown`（但若同时有结构化码，优先结构化码）。

### D4 — 范围与兼容

- 适用范围：`ToolResult`/`{ok,data,meta}` 信封、工具执行回路、Coordinator 审计/事件、harness 工具回填、子引擎桥接返回。
- 旧 `data.error_code` / `error.code` / `meta.error_code` 双读兼容期：**至少覆盖 1 个 Sprint / 下一个小版本**（新写入立即走 canonical，旧读取路径保留；不破坏既有字段位置与读取路径）。
- 若实现新增 `meta.schema_version` 等 additive 字段，不改变上述优先级；不在本轮要求强制新顶层版本字段。

## 选项对比

| 选项 | 结论 | 理由 |
|---|---|---|
| **A. 已知值 typed enum + 扩展码 lossless wire string（`meta.error_code` 权威）** | ✅ 采纳 | 不扩大封闭枚举；扩展码可无损穿过信封/事件/审计；与 ADR-0094 禁止新增枚举值一致；同时把 ADR-0023 §1.1 的 `error: {code,message}` 降为 legacy 读取形式，关闭已登记的文档-实现不一致 |
| B. 为每个扩展码新增 `ErrorCode` 枚举值 | ❌ 否决 | 与 ADR-0094 D3 冲突；跨模块枚举闭合成本高；扩展面不可控 |
| C. 只保留 raw `data.error_code`，继续读它 | ❌ 否决 | 信封/消息/事件/审计/子引擎消费层仍丢失；无法统一分类 |
| D. 完全 string-only、废弃 typed enum | ❌ 否决 | 丢失现有 `ErrorCode` 兼容与编译期类型检查；破坏既有消费者 |
| E. 在 `ToolCallExecutor`/`ToolCoordinator` 局部补丁（不改契约） | ❌ 否决 | 遗漏 `make_tool_message`/`tool.execution.end`/`tool.audit.completed`/round-trip；字段优先级不清 |

## 后果 / 代价

**正面**
- 扩展错误码可端到端无损（含 `ProviderNotConfigured`）；
- 上层可按错误分类做重试/降级/审计；旧 `data.error_code` 调用方兼容；
- 无需修改封闭枚举即可继续演进错误码。

**负面 / 风险**
- 两套表示（typed enum + wire string）需明确优先级并做冲突测试，否则可能漂移；
- `Unknown` 枚举视图可能仍让旧代码误以为无信息，消费方需改为优先读取 wire code；
- 兼容期存在多字段并存/冲突的迁移成本（`error.code` / 顶层 `error_code` / `meta.error_code` / `data.error_code`）；
- 审计/事件 payload 扩展需按 ADR-0068 登记/守卫，避免绕过事件契约。

**回滚**
- 可回退消费者优先读旧 `data.error_code` / `error.code` 与旧 `Unknown` 行为；但不得回退为“覆盖已知结构化码”。已写入的 wire code 字段不删除。

## Verification（可勾选验收判据）

- [ ] **V1 端到端错误码**：`BudgetExhausted`、`ToolNotRegistered`、`InvalidParams`、`ProviderNotConfigured`、`PermissionDenied`、`Cancelled` 经子引擎→工具→`ToolCallExecutor`/`ToolCoordinator`→harness→tool message→审计/事件，均保留 wire code（含 backend/no-backend 路径）。
- [ ] **V2 类型/序列化**：`ToolResult::to_json/from_json` round-trip 保留 wire 原文；未知扩展码的 `ErrorCode` 视图为 `Unknown` 且不覆盖 `meta.error_code`。
- [ ] **V3 优先级/冲突**：canonical `meta.error_code` > 顶层 `error_code` > legacy `error.code` > legacy `data.error_code` > 字符串 `error`（仅消息）；冲突有确定性处理与留痕；`error` 字符串不降级已有码。
- [ ] **V4 信封/投影/事件**：`make_tool_message()`、`tool.execution.end`、`tool.audit.completed` 在失败时携带具体 code，不再固定 `Unknown`/`tool.error`/`nullopt`。
- [ ] **V5 不变量与兼容**：`ok=false` 必有非空 code、`ok=true` 不带失败码有表驱动测试；旧 `data.error_code` / `error.code` 读取仍通过；raw `{"error": ...}` / `{"success": false}` 仍被识别失败；无 message 字符串嗅探依赖。

## 与主 ADR 的关系

- 本 amendment 是 **规范性 v1.1 修订**：保留 ADR-0023 的 `ToolResult` 结构与既有字段；明确 canonical wire 写入形式（`meta.error_code` + 顶层 typed mirror），把 §1.1 的 `error: {code, message}` 与 raw `error` 降为 legacy 读取路径（关闭已登记的「§1.1 信封与实现不一致」），并补充 lossless wire code、字段优先级、兼容规则与消费点覆盖。
- 与 ADR-0094 D3 一致：不为 `ProviderNotConfigured` 新增枚举值；与 ADR-0096/0097 联动：错误码需穿透子引擎/审批/审计边界。
