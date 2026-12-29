# adr-0023-v1-1-subengine-wire-envelope

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling-debt
**主题**: ADR-0023 v1.1 V1 子引擎内部工具失败 wire code 丢码修复 + 6 码全链断言（含实现修复）
**Baseline items**: （无）

<!-- ledger-required -->

## Status: 🔴 OPEN（2026-12-29 立项；metis 1 轮 gap 分析已落「metis 结论」段）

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

**metis 发现的可行性事实**：`pdk_entry` 桥接的三个工具集封闭（清掉 builtin 后只有 `llama-default` +
`loop/decide_react` + `finish` + `loop/process_task` + `loop/execute_plan`），**没有**给测试注册探针工具的缝
⇒ 若坚持「6 码 × 真桥接」字面口径，**不可满足**（除非加测试 seam ⇒ 撞 ADR-0097 D4）。⇒ 采用**分层矩阵**（见下 P0-4）。

## What Changes

### P0 设计裁定（写死，防实现分叉）

1. **wire 载体**：**两个** `ExecutionResult`（`src/core/types/execution_result.h:19-48` 与
   `src/modules/scheduler/execution_session.h:92-100`）各在**成员末尾**追加带默认值的
   `std::optional<std::string> wire_error_code = std::nullopt;`（与 `ToolResult.meta.error_code` 对称）；
   `ExecutionSession::execute_node` 与 `topo_scheduler.cpp:279-291` 两条失败分支（`terminated_by_budget` / `!success`）
   全程拷贝；`ExecutionResult` 多处以聚合初始化构造（`topo_scheduler.cpp` 多处 + 其它）⇒ 新字段须带默认值且不改变既有
   成员顺序。成功结果恒 `nullopt`。
2. **异常通道**：`node_executor.h` 新增 `std::runtime_error` 派生的 typed 异常（携带 wire 串）；`handle_tool_errors`
   的 `default` 分支抛它；`ExecutionSession` 用 `dynamic_cast` 分类（**禁嗅探 message**，ADR-0094 D3），
   **catch 顺序**：`ToolCallDeniedError` 先判、新异常其次；`Retry`/`Abort` 的 `[RETRY]`/`[ABORT]` 文本与
   `Skip` 行为**逐字保留**（`topo_scheduler.cpp:287` 的 `process_jump(session_result.message, …)` 依赖 message 形状）。
3. **权威源与冲突**：wire 取 `result.meta["error_code"]`（或经 `extract_error_fields(result.to_json())` 按
   `tool_result.h:170-175` 顺序），typed 枚举作 **fallback**；冲突时 meta 胜（D2）；`switch` 的控制流码 =
   `string_to_error_code(wire)`（`Retry`/`Abort`/`Skip` 特判保持原样；`Skip` 不在 6 码内、不产码）；非特判码一律走
   「带 wire 的通用失败异常」。
4. **6 码 × 真桥接可行性 ⇒ 分层矩阵（方案 A）**（**不做**「桥接 6/6」声称；亦不做测试 seam）：
   - **层 ① 子引擎 wire 路径（6/6）**：根树自建 `DSLEngine` + 注册探针工具返回 `{"ok":false,"meta":{"error_code":<code>}}`
     ⇒ `ExecutionResult.wire_error_code == code`（6 行表驱动）。
   - **层 ② 真 `pdk_entry` 桥接（可达子集 2/2）**：`InvalidParams`（`loop/decide_react` 缺 `response`，`:374`；或
     `loop/process_task` 缺参 `:549,:553`）与 `Cancelled`（`loop/process_task` + `MockLLMProvider` 返回
     `LLMError::Code::Cancelled`，`:579`）。其余 4 码（`ProviderNotConfigured` / `ToolNotRegistered` /
     `PermissionDenied` / `BudgetExhausted`）**不得**写成桥接 wire 路径断言 —— 它们在桥接侧仍是既有窄路径已证。
   - **层 ③ harness 三投影矩阵（6/6）**：父侧注册探针工具（返回失败信封），经真实 `execute_tool_calls` 批次断言
     tool message / `tool.execution.end` /（仅 backend 路）`tool.audit.completed`。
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
8. **`is_retryable()` 决议**：选 **(b) 只加 wire、typed 维持 ADR-0094 D3 既有语义**（除既有预算/未注册类外 nullopt）
   ⇒ `is_retryable()` 行为**不变**，不撞 ADR-0094 D3 字面。⚠ 若改选 (a)（typed mirror 由 wire 回填 ⇒ 扩展码得
   `Unknown` ⇒ `is_retryable()` true→false 翻转 + 撞 ADR-0094 D3「其余保持 nullopt」字面）⇒ **须先得 architect 裁决**，
   本提案不默认采用。

### In Scope（实现修复 + 补测试）

- 上述 8 条 P0 裁定的实现（wire 载体、异常通道、权威源、分层矩阵测试、pdk_entry 三输出点改读 wire）。
- 根 `tests/` 新增测试（例：`tests/test_subengine_wire_envelope.cpp` 或并入既有文件；标签建议
  `[subengine][wire-envelope][e2e]`：层 ① 6 行 + 层 ② 2 行 + 层 ③ 6 行 × 两路 + 任意扩展码行 + `ok=true` 负向行。
- **顺带非阻塞加固行**：`tests/test_tool_result.cpp` 表驱动 +4 行（V3 优先级 2>3、3>4 两行；V5 去 `ok` 的
  `{"success": false}` 与 `{"error": "..."}` 两行）。
- 新验收报告 + objective §11 台账登记；闭合后由 architect 复核把 ADR-0023 v1.1 V1 改 `[x]`。

### Out of Scope（硬边界）

- **禁新增 `ErrorCode` 枚举值**（D1 不变）；不改 `meta.error_code` canonical 优先级顺序（D2）。
- **禁测试 seam**：不得为造 6 码给 `pdk_entry` 加探针注册缝、也不得让子引擎转发父 registry 工具（ADR-0097 D4）。
- 不改 ADR-0023 v1.1 的 V2–V5 判据文本与既有勾选；不改 ADR-0095/0096/0097/0098/0094 正文（含 D3 字面）；
  不改 Gate 3 四条件。
- 不碰 T1/T2 / demo pin / 阶段 B 默认值翻转；不改 `IToolExecutionBackend` 签名；不动 `examples/` 既有断言；
  不把窄路径证据当 V1 全链证据。
- 禁 `SKIP` / `[.]` / `[!shouldfail]` / `[!mayfail]` / `KNOWN_DEFECT` / `must_realllm` 标签。

### 已知残余（不在本切片，须在报告写明，禁声称「全链无损」）

- **`execution.failed` 事件二次丢码**：`handle_tool_errors` 的 `emit_failed` 用 typed `code` 重建
  `ToolResult::error(code, …)`（`node_executor.cpp:1196-1199`）⇒ 扩展码在该事件上仍为 `Unknown`。
- **`DSLEngine::to_tool_result` 丢码**：`src/core/engine.cpp:645-656` 失败硬写 `ErrorCode::Unknown`
  （`UserSession` 路径消费者仍丢码）。

## Acceptance Criteria

- [ ] **AC-1（枚举零新增）**：`git diff <change-base>..HEAD -- src/core/types/tool_result.h` 在 `enum class ErrorCode`
  （`tool_result.h:41-77`）体内**无新增行**，枚举值计数 19→19；`grep -c "ProviderNotConfigured" src/core/types/tool_result.h`
  **== 0**；既有 `tests/test_tool_result.cpp:331` 仍断言扩展码 typed 视图 `== ErrorCode::Unknown`。
- [ ] **AC-2（wire 载体 + 编译 + 传播）**：两处 `ExecutionResult` 末尾均有带默认值的 `std::optional<std::string> wire_error_code`
  （`grep -c 'wire_error_code' src/core/types/execution_result.h src/modules/scheduler/execution_session.h` 各 ≥1）；
  字段在成员末尾（追加不改既有顺序）；`cmake --build build-test` 通过（聚合初始化未被破坏）；
  `topo_scheduler.cpp:279-291` 两条失败分支拷贝 wire；新用例断言成功结果该字段为 `nullopt`、失败结果等于期望码。
- [ ] **AC-3（`handle_tool_errors` 权威源）**：新（根树）断言覆盖 ① meta 与 typed 冲突时 meta 胜；② meta 缺、typed 在 ⇒
  取 typed；③ `Retry`/`Abort`/`Skip` 行为与 `[RETRY]`/`[ABORT]` 文案**逐字不变**；④ `meta.error_code=ProviderNotConfigured`
  （typed=`Unknown`）⇒ 传出 wire 原文而非 `Unknown`；⑤ 经新 typed 异常传入 `ExecutionSession`（catch 顺序：`ToolCallDeniedError`
  先判；不退化为 message 嗅探）。
- [ ] **AC-4（`pdk_entry` 三输出点）**：`child_result_error_code` 为单一权威（`:194-199`；`:655-657`/`:1365-1367` 调用），
  inline `:863-869` 改走同一逻辑；wire 非空 ⇒ 输出原文；`ok=true` ⇒ `error_code: null` 且**无**字符串 `error` 键；
  `terminated_by_budget` 仍优先输出 `BudgetExhausted`（`pdk_entry.cpp:854-865`）；wire 与 typed 均空 ⇒ 仍 `"Unknown"`
  （兼容 `test_subengine_error_code_e2e.cpp:163`）；catch 块（`:664-666`/`:889-891`）保持 `Unknown`。
- [ ] **AC-5（分层矩阵 · 方案 A）**：根树新测试含表驱动：
  **层① 6/6**（自建 `DSLEngine` + 探针工具信封失败 ⇒ `wire_error_code == code`，每行 `INFO`）；
  **层② 2/2**（真 `pdk_entry`：`InvalidParams` 与 `Cancelled` 输出 == 期望码；其余 4 码**不得**写成桥接 wire 断言，
  提案/报告写明其桥接证据仍是窄路径）；
  **层③ 6/6 × 两路**（父侧探针工具 + 真实 `execute_tool_calls` 批次）：`batch.tool_messages[i]` 解析后
  `["meta"]["error_code"] == code` 且 `["ok"] == false`；`tool.execution.end` `payload.data["error_code"] == code`；
  backend 路 `tool.audit.completed` `payload.data["error_code"] == code` 且 `payload.meta["error_code"] == code`；
  no-backend 路 `tool.audit.completed` 计数 **== 0**；均 `wait_for_drain()` 后计数 == 1；**禁** substring 断言；
  每行 `INFO` + `REQUIRE` 精确等值 + `!= "Unknown"`；另含**一条 `ok=true` 负向行**（end `ok==true` 且无 error_code）。
- [ ] **AC-6（消融 / 判别力）**：验收报告记录新用例在**修复前 commit**（`981a6f35` 或本 change 父 commit）上的失败输出片段
  （≥2 个红点、实际 `"Unknown"`，含 `ProviderNotConfigured` 与 `InvalidParams`）；修复后
  `ctest --test-dir build-test -R <新用例名> --output-on-failure` **rc=0**。
- [ ] **AC-7（`error_code_normalized` 回归）**：新用例断言 6 码失败结果的 `meta` **不含** `error_code_normalized`；
  既有 `tests/test_tool_result.cpp:394-400` 仍绿；提案/报告**不得**把 normalized 写成「修复成就」或桥接可观测证据。
- [ ] **AC-8（`is_retryable` 决议锁定）**：按 P0-8 的 **(b)**：wire 走新字段、typed `error_code` 维持 ADR-0094 D3 既有语义
  ⇒ `is_retryable()` 行为不变；既有 `test_execution_result_error_taxonomy`、`test_default_approval_surface.cpp:277-278`
  全绿。若改选 (a) ⇒ 须先有 architect 裁决记录，否则本 AC 视为不通过。
- [ ] **AC-9（默认门禁全绿）**：`ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"`
  **rc=0**；点名 `test_tool_result` / `test_tool_event_payload_shape` / `test_tool_execution_scope` /
  `test_subengine_policy_matrix` / `test_subengine_security_defaults` / `test_loop_parent_policy_propagation` /
  `test_llm_tool_protocol` / `test_node_executor_caller_layer` 全绿；`ctest -N` 计数 = 基线 + 新增用例数。
- [ ] **AC-10（examples / ADR 文本零触碰）**：`git diff --stat -- examples/` 为空；`git diff` 对
  `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90-94`、`docs/adr/adr-0094*`、`docs/adr/adr-0095*`、
  `docs/adr/adr-0096*`、`docs/adr/adr-0097*`、`docs/adr/adr-0098*` 均空。
- [ ] **AC-11（无豁免标签 · 默认门禁注册 · 构建约束）**：新测试文件 `grep -nE "SKIP|\[\.\]|\[!shouldfail\]|must_realllm|KNOWN_DEFECT"`
  计数 **== 0**；`AGENTICDSL_BUILD_EXAMPLES=OFF`（`cmake -LA -N build-test | grep AGENTICDSL_BUILD_EXAMPLES` == OFF）下
  `ctest --test-dir build-test -N -R <新用例名>` 可列出；若用 `dlopen libLoopAgent.so` ⇒ `tests/CMakeLists.txt` 含
  `-Wl,--export-dynamic`（先例 `:326`）与 `LoopAgent` 构建依赖（先例 `test_loop_parent_policy_propagation.cpp:467-477`）。
- [ ] **AC-12（非阻塞加固行）**：`tests/test_tool_result.cpp` 表驱动 +4 行（V3 相邻优先级 2>3、3>4 两行；V5 去 `ok` 的
  `{"success": false}` 与 `{"error": "..."}` 两行）；`ctest --test-dir build-test -R test_tool_result` 绿；
  该文件 diff **仅追加**（删除行 0）。
- [ ] **AC-13（任意扩展码无损）**：新用例含一条非枚举扩展码（如 `"VendorProprietaryCode"`）在层①→层③ 全程等值；
  其 typed 视图 `== ErrorCode::Unknown` 且 `ToolResult::to_json` 不写误导性顶层 `error_code` 键
  （沿用 `test_tool_result.cpp:313-339` 既有契约）。
- [ ] **AC-14（不代勾 V1）**：`docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90` 的 V1 行保持 `- [ ]`，
  `grep -c '^- \[x\] \*\*V1' docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` **== 0**；
  报告/提交说明明写「V1 勾选由 architect 在验收后执行」。

## 边界与夹具约束（必须遵守）

- **`Retry`/`Abort`/`Skip`**：`[RETRY]`/`[ABORT]` 文本与 `Skip`（返回 `false`、不产码、不抛）不变；`Skip` 不在 6 码内。
- **meta vs typed**：直接构造的 `ToolResult` 不经 `ensure_error_envelope`（typed 可能 `nullopt` 或 `Unknown`）⇒ 实现以
  meta 为准；「有码」判据是 wire 串非空，**不是** `error_code.has_value()` / `!= Unknown`。
- **`ok=true` 不得带码**：沿用既有清码点（`tool_result.h:446-453,544-549`、`tool_call_executor.h:293-296`）+
  `pdk_entry.cpp:856-861` 成功路径不输出字符串 `error` 键（否则 `raw_json_is_failure` 误判，`tool_result.h:205-213`）。
- **`terminated_by_budget` 优先**（`pdk_entry.cpp:854-865`）。
- **`ToolCallDeniedError` 窄路径**：`ToolNotRegisteredError` 派生自 `ToolCallDeniedError`（`node_executor.cpp:1152-1155`）；
  新异常捕获顺序不得破坏 `test_subengine_policy_matrix` / `test_tool_exposure_tiering` 既有语义。
- **预算准入分支**（`execution_session.cpp:270-303`）与 `topo_scheduler.cpp:753-756` 不动。
- **两处 `handle_tool_errors` 调用点**（`node_executor.cpp:496` stream 与 `:562`）：stream 路径复用同一函数，
  至少覆盖非 stream 并在报告注明 stream 复用。
- **child 工具审批元数据**：`loop/decide_react`/`loop/process_task` 的 `approval` 与 `deny_without_parent_policy`
  默认下须显式配 `parent_approval` 策略/transport，否则先被拒成 `PermissionDenied` 而非走目标路径。
- **异步事件**：`tool.execution.end` 由 `EndEmitGuard` 析构发；订阅后 `wait_for_drain()`；回调加锁
  （模式见 `test_tool_event_payload_shape.cpp:193-201`）。
- **多调用批次**：按 index 断言（别用 `outcomes.back()`）；`all_ok()` 对失败批为 false。
- **报告须列既有断言核对清单**（4 个候选：`test_default_approval_surface.cpp:277-278`、`test_llm_tool_protocol.cpp:436`、
  `test_node_executor_caller_layer.cpp:209`、`test_execution_result_error_taxonomy.cpp:49-76`）—— 预期保持不动；
  任何改动须逐条列名 + 理由，**禁止放宽断言**。
- **用例命名/标签**：`[subengine][wire-envelope][e2e]`；文件名不与 examples 冲突（CMP0002 风险见 `tests/AGENTS.md` §4）。

## Capabilities

- **子引擎内部工具失败的 wire code 从「被洗成 `Unknown`」变为「原文穿透到 `ExecutionResult.wire_error_code` → 桥接
  输出 → tool message / end / 审计」**：这是 ADR-0023 v1.1 D1「lossless wire string」在子引擎路径上首次落地的载体。
- **ADR-0023 v1.1 V1 的 ③ 段从「未闭合（实现缺口）」变为「分层可机判」**（层① 6/6 · 层② 可达 2/2 · 层③ 6/6 × 两路）
  ⇒ objective done-when #4 的最后一块证据可闭合。
- **任意 wire 串（含非枚举扩展码）在子引擎边界无损**：不再被 `optional<ErrorCode>` 的封闭枚举压回 `Unknown`。

## Impact

- **改动面**：`src/core/types/execution_result.h`（+ 末尾字段）、`src/modules/scheduler/execution_session.h`（+ 字段 +
  捕获写入 wire）、`src/modules/executor/node_executor.h`/`node_executor.cpp`（新 typed 异常 + `handle_tool_errors` 读 wire）、
  `src/modules/scheduler/topo_scheduler.cpp`（两条失败分支拷贝 wire）、`pdk/loop_agent/src/pdk_entry.cpp`（三输出点读 wire）、
  根 `tests/` 新用例（分层矩阵）、`tests/test_tool_result.cpp`（+4 加固行）、验收报告与 objective §11 台账。
- **风险**：① `is_retryable()` 翻转（已选 (b) 规避；(a) 须 architect）；② 异常捕获顺序破坏 `ToolCallDeniedError` 语义；
  ③ 聚合初始化被新字段破坏（须带默认值 + 末尾追加；build 即验）；④ `topo_scheduler` 两分支漏拷贝 ⇒ 只在某路径丢码；
  ⑤ 既有断言对 `nullopt`/`"Unknown"` 的依赖（4 候选清单见边界段）；⑥ **`execution.failed` 与 `to_tool_result` 残余**
  未覆盖 ⇒ 不得声称「全链无损」。
- **估时**：1.5–2 人日（实现改动 6 处 + 分层矩阵测试 + 消融取证 + 门禁实测 + 验收报告）。
- **依赖**：ADR-0023 v1.1 amendment 已生效（`7ff31330`）；`tool-error-envelope-wire-code` 已 SHIPPED（`19313ef9`）；
  V1 判据原文 `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90`；ADR-0094 D3（`is_retryable` / typed 语义）；
  ADR-0097 D4（禁测试 seam）；metis 报告见「metis 结论」段。**闭合时点**：objective done-when #4 评审前；闭合后由
  architect 回填 V1 勾选（不由本提案代勾）。
