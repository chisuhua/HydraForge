# ADR-0023 v1.1 amendment：ToolResult 错误信封 lossless wire code 与字段优先级

**日期**: 2026-12-21
**状态**: ✅ Approved（2026-12-21 作者批准（用户裁决）；oracle + critic 审稿及对齐核对见 `.rddf/reviews/loop-decision-package-2026-12-21.md`）
⏳ tracking: shipped（wire-code 追溯 `19313ef9` + V1 补证切片 `openspec/changes/archive/2026-12-30-adr-0023-v1-1-subengine-wire-envelope/`）
**作者**: HydraForge Solo Dev（build agent 代拟）
**父决策**: [ADR-0023](adr-0023-tool-result-standard.md)（ToolResult 标准化）
**关联文档**: [loop-architecture-2026-12.md](../architecture/loop-architecture-2026-12.md)、[loop-cleanup-plan-2026-12.md](../architecture/loop-cleanup-plan-2026-12.md) `L-C3`、[loop-contracts-observability-2026-12.md](../architecture/loop-contracts-observability-2026-12.md) `L-I6`
**关联 change**: `.rddf/improvements/tool-error-envelope-wire-code.md`（✅ SHIPPED，2026-12-22 追溯记录；实现 commit `19313ef9`；轻量路径，无 openspec change）
**AC 映射**: 本 ADR Verification V1–V5 ↔ improvement `.rddf/improvements/tool-error-envelope-wire-code.md` 的追溯 AC-1..AC-12（本行 AC-x 均指该 improvement 的追溯记录判据，非本 ADR 自带 AC、亦非 openspec change AC）：V1 ↔ AC-4/AC-5/AC-6 + AC-8 + AC-12（追溯记录仅部分支撑；V1 补证与回填见具名切片 `adr-0023-v1-1-subengine-wire-envelope`，2026-12-31 已勾）｜V2 ↔ AC-4/AC-5/AC-6 + AC-7｜V3 ↔ AC-4/AC-5/AC-6｜V4 ↔ AC-4/AC-5/AC-6 + AC-8｜V5 ↔ AC-4/AC-5/AC-6｜AC-1/AC-2/AC-3/AC-10/AC-11 为追溯记录自证与回填判据（本回填文本来源 = AC-10；AC-11「docs 零改动」仅约束追溯记录提交 `22b5b080` 自身改动包，不约束本次 architect 后续回填）。**闭合口径**：improvement `✅ SHIPPED` 仅指 as-built 追溯记录于 2026-12-22 落盘，**≠ 本 ADR V1–V5 全过**，亦不改该 improvement 内 AC-1..AC-12 既有 `[ ]` 勾选标记（属其自身文件状态，本次范围外不代勾）；本 ADR 勾选以 §四各条括注证据为准 —— 当前 **V1–V5 已全勾（5/0）**；本 amendment 不再构成 objective `done-when #4`（含其「wire code 穿过 ADR-0096 与 ADR-0097 的子引擎/审批/审计边界」附加分句）的未勾阻塞项（该 done-when 整体是否达成以自身逐条核验为准，本行不越权宣告）；`.rddf/roadmap/objectives/objective-loop-runtime-hardening.md` §10 的「全部 5 条仍未勾（grep 0/5）」为回填前快照（其订正归 planner，不在本次改动面）。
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

- [x] **V1 端到端错误码**（**2026-12-31 architect 终态回填**（oracle 2026-12-30 裁决「选项 1 + 条件 C」）：③ 段实现缺口已由具名补证切片 `adr-0023-v1-1-subengine-wire-envelope` 闭合 —— **5 码内层 `handle_tool_errors` 信封 + 1 码 `BudgetExhausted` 预算准入 typed 码经 `loop/run` 桥接信封 = 6 码工具信封经 tool message/end/audit 三投影**；闭合证据 = 验收报告 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md`（AC-1..AC-19 全过；根树 `tests/test_subengine_wire_envelope.cpp` 12 cases / 324 assertions；`ctest -LE must_realllm` 402/402）+ 实现 commit `ab456b08` + 归档 `openspec/changes/archive/2026-12-30-adr-0023-v1-1-subengine-wire-envelope/` + ABI 判定 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`（breaking；PDK 发布面零影响）；残余 R1/R2 见 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md` §一 Q3（不称「全链无损」）。以下为 2026-12-29 architect 复核记录（行号 as-of HEAD `c5fb7a3e`）：① envelope 层已证 ⇒ `tests/test_tool_result.cpp:313-339`（`ProviderNotConfigured` 二次 round-trip 保留原文）、同文件 `:430-460` 表行（`ToolNotRegistered`/`PermissionDenied`/`BudgetExhausted` 失败保留 wire）、`:389`（`InvalidParams` 入 `meta.error_code`）、`:368`（`Cancelled` 经 legacy `error.code` 入 `meta.error_code`；非 6 码各自 canonical 输入 round-trip 全矩阵）；② executor/coordinator → tool message/end/audit 层机制已证 ⇒ `tests/test_tool_event_payload_shape.cpp:181-219`（`ProviderNotConfigured` 入 result+message+end）、`:221-269`（result+end+audit completed）、`:271-301`（backend `BudgetExhausted`）、`:303-334`（`InvalidParams`），另有根树 `tests/test_tool_exposure_tiering.cpp:114-129,199-218`（`ToolNotRegistered`/`PermissionDenied`）与 `tests/test_tool_cancel_semantics.cpp:70-95`（`Cancelled` end）分散佐证，非 6 码统一矩阵；③ 子引擎→桥接→harness 端到端段**未闭合且含实现折叠缺口（非纯测试缺口）**：已证跨层样本均属窄路径——`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1132-1202` 的 `ProviderNotConfigured` 来自外层 pre-run guard（`pdk/loop_agent/src/pdk_entry.cpp:812-815`，子引擎未运行，且 examples 树 CI 默认 `AGENTICDSL_BUILD_EXAMPLES=OFF` 不构建），`examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:255,264`（见 `docs/adr/adr-0097-subengine-capability-approval-audit.md:93`）的 `ToolNotRegistered`/`PermissionDenied` 走 `deny_tool_call` typed `ToolCallDeniedError` 策略拒绝路径（`src/modules/executor/node_executor.cpp:1149-1184` → `src/modules/scheduler/execution_session.cpp:364-365`），`BudgetExhausted` 穿透为预算准入特判（`execution_session.cpp:270-303`），窄路径证据不推及全 V1、亦不否定其窄路径自身已证；反之子引擎内部工具以信封返回失败码时，六码全部经 `handle_tool_errors`（`node_executor.cpp:1188` 读 typed `error_code` 而非 `meta.error_code`，`:1203-1214` 仅特判 `Retry`/`Abort`/`Skip`）抛裸 `std::runtime_error` → `execution_session.cpp:358-366` `error_code=nullopt` → `ExecutionResult.error_code`（`src/core/types/execution_result.h:24` 为 `optional<ErrorCode>` 无 wire 串字段）→ `pdk_entry.cpp:194-199,863-869,1365-1367` 输出 `"Unknown"`，且该非空 `"Unknown"` 经下游 `extract_error_fields`（`src/core/types/tool_result.h:170-178,551-562`）不触发 `error_code_normalized` 留痕 ⇒ 外层 lossless 只能透传已被洗掉的 `Unknown`（improvement AC-12「不得写 6 码全链路逐层实证」仍成立，其「只断 JSON 键」仅为 as-of `19313ef9` 快照；根树 `tests/test_subengine_policy_matrix.cpp:594-666` 亦只断 `ok=false`/审计 `policy_result` 未断 wire code）；④ 归属与闭合时点 ⇒ 具名切片 `adr-0023-v1-1-subengine-wire-envelope`（性质 = **需实现修复 + 补测试**，非零生产改动；须按 Gate 5 立独立 improvement + openspec change，承接子引擎失败 wire string 透传载体与 `handle_tool_errors`/桥接读取修复〔不得新增 `ErrorCode` 枚举值，D1 不变〕+ 根 `tests/` 默认门禁 6 码工具信封来源 × backend/no-backend → tool message/end/audit 全链断言，禁 `SKIP`/`[.]`/`[!shouldfail]`/`must_realllm`），闭合时点 = **在 objective `done-when #4` 评审前**完成切片立项批准、实施与验收全绿后由 architect 复核改 `[x]`，此前保持 `[ ]`）：`BudgetExhausted`、`ToolNotRegistered`、`InvalidParams`、`ProviderNotConfigured`、`PermissionDenied`、`Cancelled` 经子引擎→工具→`ToolCallExecutor`/`ToolCoordinator`→harness→tool message→审计/事件，均保留 wire code（含 backend/no-backend 路径）。（**2026-12-29 architect 裁决**：③ 段证据口径 = **无 seam 真桥接单 run 端到端矩阵**（5 码 wire 路径 + `BudgetExhausted` 预算入口）；`ExecutionResult.wire_error_code` 载体、typed 维持（ADR-0094 D3 允许面内、非其强制）、不新增 `ErrorCode` 枚举值；见 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md`；补证切片 `adr-0023-v1-1-subengine-wire-envelope`（已完成并于 2026-12-30 归档）；V1 已按 oracle「选项 1 + 条件 C」裁决于 2026-12-31 回填 `[x]`）
- [x] **V2 类型/序列化**（2026-12-29 已证 ⇒ `tests/test_tool_result.cpp:313-339`（`TEST_CASE("ADR-0023 v1.1: extension wire code round-trips without enum inflation")`：`meta.error_code=ProviderNotConfigured` 二次往返保留原文、`rt.error_code.value() == ErrorCode::Unknown`、扩展码 `to_json` 不写顶层 `error_code` 键）+ `src/core/types/tool_result.h:428-445`（`to_json` 保留 `meta.error_code`、扩展码擦除误导性 typed mirror）与 `:520-535`（`from_json` 以 `meta.error_code` 为权威且不覆盖）；「未新增 `ErrorCode` 枚举值」由 improvement AC-7 的 commit 锚定负向 diff 判据锁定（as-of `19313ef9`））：`ToolResult::to_json/from_json` round-trip 保留 wire 原文；未知扩展码的 `ErrorCode` 视图为 `Unknown` 且不覆盖 `meta.error_code`。
- [x] **V3 优先级/冲突**（2026-12-29 已证 ⇒ `tests/test_tool_result.cpp:341-360`（4 结构化源同场 `meta.error_code` 胜出 + `meta.error_code_conflict` 逐源记录 4 键）+ 同文件 `:364-371`（`error.code` 读取）、`:373-382`（`data.error_code` 胜字符串 `error` 且无假冲突）、`:384-392`（顶层 `error_code` 胜字符串 `error`，`error` 字符串仅入 `error_message`）+ `src/core/types/tool_result.h:170-178`（`extract_error_fields` 按 `meta.error_code`→`error_code`→`error.code`→`data.error_code` 固定顺序取首非空值；中间相邻优先级 2>3、3>4 由该固定顺序代码保证，未做两两单独隔离断言，可随 V1 切片顺带补表行加固）：canonical `meta.error_code` > 顶层 `error_code` > legacy `error.code` > legacy `data.error_code` > 字符串 `error`（仅消息）；冲突有确定性处理与留痕；`error` 字符串不降级已有码。
- [x] **V4 信封/投影/事件**（2026-12-29 已证 ⇒ `tests/test_tool_event_payload_shape.cpp:181-219`（`make_tool_message` content `meta.error_code` 与 `tool.execution.end` `error_code` 均为 `ProviderNotConfigured`）+ `:221-269`（`tool.audit.completed` data/meta `error_code` 与 end 均为 `ProviderNotConfigured` 而非 `tool.error`/`Unknown`/`nullopt`）+ `:271-301`（backend 失败 `BudgetExhausted` 入 tool message）+ `:303-334`（`InvalidParams` 入 end）+ 生产落点 `include/agenticdsl/tools/tool_call_executor.h:287-310`（`make_tool_message`）、`:108-109`（end 事件字符串 `error_code`）与 `src/common/tools/tool_coordinator.cpp:876-892`（audit.completed `wire_code` 入 data 与 meta）；范围注：本条证三个指定投影/事件函数对已携带 wire code 的失败 `ToolResult` 不再固定降级，上游子引擎内部失败在到达本层前已被折成 `Unknown` 的缺口归 V1（未闭合），不得据本条反推子引擎端到端已证）：`make_tool_message()`、`tool.execution.end`、`tool.audit.completed` 在失败时携带具体 code，不再固定 `Unknown`/`tool.error`/`nullopt`。
- [x] **V5 不变量与兼容**（2026-12-29 已证 ⇒ `tests/test_tool_result.cpp:418-462`（7 行表驱动：`ok=false` 必有非空 `meta.error_code`、`ok=true` 清顶层与 `meta` 失败码）+ 同文件 `:364-382`（旧 `error.code`/`data.error_code` 读取）+ `:373-392`、`:442-444` 与 `:394-400`（字符串 `error` 不产出/不覆盖结构化码，message-only 时归一 `Unknown` 并置 `error_code_normalized` ⇒ 无 message 文本嗅探，代码见 `src/core/types/tool_result.h:170-175,191-201`）+ raw 失败识别经 `raw_json_is_failure`（`tool_result.h:205-213`）统一接线于 `include/agenticdsl/tools/tool_call_executor.h:467` 与 `src/common/tools/tool_coordinator.cpp:824`（`tests/test_tool_event_payload_shape.cpp:186-205,226-256` 的 `success:false`/`error` 载荷与 `test_tool_result.cpp:265-282` 均判失败，`tests/test_tool_coordinator.cpp:108-110` 无 `error` 的裸 JSON 仍判成功）；边界注：现有含 `error`/`success:false` 的失败载荷同时带 `ok:false`，无 `ok` 键时 `raw_json_is_failure:208-212` 单独分支由代码接线直证，可在 V1 切片顺带补去 `ok` 表行加固）：`ok=false` 必有非空 code、`ok=true` 不带失败码有表驱动测试；旧 `data.error_code` / `error.code` 读取仍通过；raw `{"error": ...}` / `{"success": false}` 仍被识别失败；无 message 字符串嗅探依赖。

## 与主 ADR 的关系

- 本 amendment 是 **规范性 v1.1 修订**：保留 ADR-0023 的 `ToolResult` 结构与既有字段；明确 canonical wire 写入形式（`meta.error_code` + 顶层 typed mirror），把 §1.1 的 `error: {code, message}` 与 raw `error` 降为 legacy 读取路径（关闭已登记的「§1.1 信封与实现不一致」），并补充 lossless wire code、字段优先级、兼容规则与消费点覆盖。
- 与 ADR-0094 D3 一致：不为 `ProviderNotConfigured` 新增枚举值；与 ADR-0096/0097 联动：错误码需穿透子引擎/审批/审计边界。
