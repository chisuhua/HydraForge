# ADR-0023 v1.1 V1「端到端错误码」③ 段证据口径裁决记录（architect · 2026-12-29）

> **裁决者**: architect（HydraForge Solo Dev 单人开发模式下由 agent 代拟）
> **触发**: planner 立项具名切片 `adr-0023-v1-1-subengine-wire-envelope`（`.rddf/improvements/adr-0023-v1-1-subengine-wire-envelope.md`）时，
> 其 metis 1 轮 gap 分析（2026-12-29）列出两处**需 architect 裁决的开放点**（planner 提案 P0-4 / P0-8 标「须先得 architect 裁决」）：
> ① V1 ③ 段字面「六码 **经子引擎→工具→`ToolCallExecutor`/`ToolCoordinator`→harness→tool message→审计/事件**」如何满足；
> ② `is_retryable()` / typed mirror 决议。
> 用户指令：**切 architect 重新裁决**，并走 **metis → oracle → critic** 审查。
> **输入**: ① V1 判据原文 `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90`
> ② `.rddf/improvements/adr-0023-v1-1-subengine-wire-envelope.md`（planner 提案）
> ③ metis gap 分析（本轮 1 轮，会话 `ses_d4040edccffekJxnWtTNtoMiwU`）
> ④ oracle 审查 第 1 轮（会话 `ses_d403a62d5ffeeUu6qadHWcxBHP`）**判定 REJECT**（否决「分层矩阵」方案 A；指一条无 seam 真桥接路径 + 多处硬伤）→ 本记录按 REJECT 全面重写
> ⑤ 本轮 scratch 实测（§二，`/tmp/opencode/pre_fix_check.cpp`，不改仓库）
> ⑥ oracle 复审 + critic 审查（会话/判定见 §七）

---

## 一、裁决结论

**与 planner 提案的关系**：本裁决**修订**其 P0-4 —— **废弃「三层分层矩阵」，改用方案 A′（无 seam 真桥接单 run 端到端矩阵）**；
Q2 确认 planner 的 (b)（wire-only，修正论证）；其余（P0-1/2/3/5/6/7）确认。**不替代**该提案文件（由 planner 同步）。

### Q1 = 方案 A′：无 seam 真桥接单 run 端到端矩阵

被测件 = `pdk_register_tools` 注册的真实 `loop/execute_plan` / `loop/run` 工具，**跑在真实 `execute_tool_calls` 下**
（no-backend 直连 + backend 用 `CoordinatorBackend` 包真实 `ToolCoordinator`），**同一次调用**自 `execute_tool_calls`
的入参 `plan` / 工具标量，走完：外层 `pdk_entry` 桥接 → Child 1 `handle_tool_errors`（`meta.error_code` 权威）→
Child 1 `ExecutionSession`（只写 `wire_error_code`）→ Child 1 `topo_scheduler`/`DSLEngine::run` →
`child_result_error_code` → 外层桥接 JSON → 外层 `execute_tool_calls`/`ToolCoordinator` →
`tool message`（`meta.error_code`）+ `tool.execution.end` +（仅 backend）`tool.audit.completed`（data+meta）。
**同一测试同时断言两端产出等值**（消除层间接缝盲区）。

**六码的无 seam 触发（本轮 scratch 已实测：修复前 HEAD 输出见 §二）**：
| 码 | 构造 | 修复前实测（`error_code`） |
|---|---|---|
| `InvalidParams` | 外层 `plan` = 单节点 `tool_call loop/decide_react` 不带 `response`（`pdk_entry.cpp:374`）（或 `loop/process_task` 缺 `task_id` `:549`） | `Unknown` |
| `Cancelled` | 单节点 `loop/process_task`（带 `task_id`/`input`）+ Mock `generate` 返回 `LLMError::Code::Cancelled`（`:579`） | `Unknown` |
| `ProviderNotConfigured` | 单节点 `loop/process_task` + **计数 resolver**（第 1 次外层 `:597` 返回 `&mock`、后续 `:555` 返回 `nullptr`）⇒ 命中 `:558` 内层信封（**不得**用「resolver 恒 nullptr 直接调外层桥接工具」——那是 `:600` pre-child guard，pre-fix 已绿） | `Unknown` |
| `ToolNotRegistered` | 外层 `plan` 单节点调本地 `loop/execute_plan`，内层 `plan2` = `tool_call foo/not_registered`（嵌套信封转换） | `Unknown` |
| `PermissionDenied` | 同上，内层 `plan2` = `tool_call llama-default`（missing_metadata 先例 `test_subengine_error_code_e2e.cpp:148`） | `Unknown` |
| `BudgetExhausted` | **入口不同（实测）**：`loop/execute_plan` 的 `extract_agenticdsl_block` 只取首个 yaml 块重包为 `/main`（`pdk_entry.cpp:486-505`）⇒ `/__meta__` 预算经该入口不可达；改用 **`loop/run` + 临时 loop 目录模板 `/__meta__ execution_budget.max_nodes: 0`** | **`BudgetExhausted`（pre-fix 已绿；budget 的 typed 入口）** |

- **`BudgetExhausted` 的诚实定位**：它**不是** wire 信封丢码路径（无子引擎工具返回该码；预算入口是 typed）⇒
  不计入「修复前必须红」的消融红点；其 V1 证据 = **预算入口经同一 harness 链「子引擎→工具（loop/run）→
  ToolCallExecutor/ToolCoordinator→harness→三投影」保留 `BudgetExhausted`**（pre-fix 已可，必须纳入断言防回归）。
  **必须如实写**：这不是 wire 修复的判别力测试。若要求「预算码也走子引擎内部工具信封」⇒ 需 seam（撞 ADR-0097 D4）
  或 v1.2 amendment —— 本裁决**不做**，并明确 V1 的「六码」覆盖 = 5 码 wire 路径（消融红点）+ 1 码预算路径（端到端断言）。
- **附加辅助行**（非 V1 必需，但用于锁 wire 载体/任意性）：① 自建 `DSLEngine` + 子引擎 registry 探针工具
  返回信封失败 ⇒ `ExecutionResult.wire_error_code == code`（含 `BudgetExhausted` 等 6 码 + 任意非枚举扩展码）；
  ② 任意非枚举扩展码（如 `"VendorProprietaryCode"`）：自建 `DSLEngine` wire 载体 + 父侧探针工具经 `execute_tool_calls`
  三投影（真实桥接工具集封闭 ⇒ 扩展码只能以此证明「任意 wire 串无损」）。
- **删掉**原「其余 3 码不得写成桥接 wire 断言」的禁令（已证可构造）；改为：
  **桥接工具 handler 直接 pre-child 返回的路径**（`:600`、`:1104-1122`、`:1182-1193`、`:1215-1229`、`:812-815` 等
  子引擎未运行）**不得**冒充「子引擎内 `handle_tool_errors` wire 路径」；每个桥接用例须提供**子引擎确已运行证据**
  （§二 的 pre-fix `Unknown` 消融红点 + 错误文案含 `Node execution failed: Tool '…' failed:` 形态）。

**不改 V1 判据句、**不加**测试 seam**；**不再**需要「禁止『单次 run 全链』措辞」（A′ 就是单 run 端到端）。
**不设 v1.2 amendment**（前提 = 上述 A′ 实证成立；若后续证伪则走 v1.2，见 §三否决 C）。

### Q2 = (b) wire-only（保留；**修正否决 (a) 的论证**）

- 两处 `ExecutionResult`（`src/core/types/execution_result.h:19-48`、`src/modules/scheduler/execution_session.h:92-100`）
  **成员末尾追加** `std::optional<std::string> wire_error_code = std::nullopt;`。
- **写死**：`ExecutionSession` 捕获新 typed 异常时**只写 `wire_error_code`**，**不写** typed `error_code`（保持 `nullopt`；
  除既有 `ToolCallDeniedError`/预算分支）⇒ `is_retryable()` 对子引擎信封失败**仍为 `true`**（与修复前裸异常一致）。
  `error_code.has_value() == false` 是**实现隔离断言**，**不是** V1 语义成就。
- **论证修正**（oracle 指原论证失实）：`adr-0094:57`「其余保持 `nullopt`」是 **ADR-0094 当时的「允许改动面」白名单**，
  不是永久全局契约；后续 ADR-0098 D2 已让 `ToolCallDeniedError` 经 `map_denial_to_error_code` 写 typed
  `PermissionDenied`/`InvalidParams`/`Cancelled`（`execution_session.cpp:364-365` → `tool_result.h:270-285`）；
  `is_retryable` 翻转是 ADR-0098 D2 **显式批准的迁移**而非禁区。选 (b) 的理由 = **最小爆炸半径**：
  本切片只承诺「wire 字符串载体无损」，**不**修 `ExecutionResult` typed mirror 与 `is_retryable()` 语义；
  (a) 可选但须另做完整设计（含 `is_retryable` 期望表与既有断言迁移）⇒ 本轮不做。

### Q3 = 传播 / 真值表 / 残余 / ABI

- **传播硬约束**：`topo_scheduler.cpp:288-290` **显式**拷贝 `r.wire_error_code = session_result.wire_error_code;`
  （四参聚合初始化 `r{false, …}` 后再赋 `error_code` 处；**编译通过不算数**）。`topo_scheduler.cpp:279-284` 的
  `terminated_by_budget` 分支（`success=true` + typed `BudgetExhausted`）**`wire_error_code = nullopt`**；
  `dispatch_ready_nodes`/`finalize_execution`/其它 `ExecutionResult` 出口一律 `nullopt`（`topo_scheduler.cpp:743-746,753-756,777-778`）。
  `DSLEngine::run` 原样透传（`engine.cpp:469-473`，不改）为验收点。
- **fork 分支丢码纳入本切片**（原 `execute_single_branch` `topo_scheduler.cpp:534-537` 对 `!session_result.success` 抛裸
  `std::runtime_error` ⇒ 丢 `wire_error_code`/`error_code`，一路逃出 `run_main_loop`/`execute` → pdk_entry catch ⇒
  `Unknown`）：**要求**改为保留 wire 的 typed 异常（可复用 node_executor 新 typed 异常），并在 `TopoScheduler` 入口
  转为 `ExecutionResult{success=false, message=…, wire_error_code=…}`；验收 = fork 分支内工具失败 → 
  `ExecutionResult.wire_error_code == code`（1 行）+ 既有 fork 测试回归。若与既有 fork 断言冲突须回 architect 确认
  （**不得静默改既有断言**）。
- **`pdk_entry` 三入口真值表（写死）**：
  - `child_result_error_code(r)` 优先级 = **`wire_error_code`（has_value 且非空）→ `r.error_code`（typed fallback，
    `error_code_to_string`）→ `"Unknown"`**；**inline `:863-869` 改走同一 helper**（不得两处逻辑分叉）。
  - `run_execute_plan`（`:652-663`）：`ok = result.success`；`success = result.success`；
    `error_code = result.success ? null : child_result_error_code(result)`；`error` 仅 `!success && !message.empty()`（既有）。
  - `run_meta_loop`（`:853-871`）：`ok = result.success && !terminated`；`terminated ⇒ code="BudgetExhausted"`（既有）；
    其余 `!result.success ⇒ child_result_error_code(result)`（改：原为只读 typed）。
  - `loop/run`（`:1362-1368`）：`ok = success = result.success`；error_code 三元式同上；`error = result.success ? "" : message`
    **保留既有空串语义**（不得 blanket 要求「ok=true 无 error 键」）。
  - **`terminated_by_budget` 优先 `BudgetExhausted` 只在 `run_meta_loop` 一处成立**（其余两入口 `success=true` ⇒
    `ok=true, error_code=null`，**不得**要求 `BudgetExhausted` 与 `ok=true` 同现）。
  - 三处 catch 块（`:664-666`、`:889-891`、`:1401-1407`）保持 `"Unknown"`；**非信封异常不伪造 wire**
    （保持 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp:154-163` 语义）。
  - **沿用顶层 `error_code` 字段**（ADR-0023 v1.1 D3 允许 + D2 优先级 2 兼容位）；**不新增** `meta` 字段
    （显式决定：避免改 JSON 外形与既有断言；不假装已走 D1 canonical 写入）。
- **`emit_failed` 纳入（定性 = 防御性加固）**：`node_executor.cpp:1191-1200`；**实现写死**：
  `auto tr = ToolResult::error(ctrl_code, err_msg, extras); tr.meta["error_code"] = wire;`（防 `tool_result.h:382`
  以枚举字符串覆写传入的 meta）；断言读 `ev.payload.meta.value("error_code")`（`BusEvent.payload` 即 `ToolResult`），
  测试须**显式注入 bus**（`DSLEngine` 无 bus 时不可观测）。**不**以本项充当 V1 外层审计证据（生产桥接子引擎无 bus）。
- **已知残余（唯一一份，各处逐字一致）**：
  - **R1** `src/core/engine.cpp:645-656` 的 `to_tool_result`（`UserSession` 路径；不在 V1 枚举的
    `ToolCallExecutor/ToolCoordinator→harness` 链内）—— 本切片不做；报告须写明；
  - **R2** 既有 `is_retryable()` 语义未修（(b) 的已知代价，见 Q2）。
  报告**不得**写「全链无损」，只写「V1 指定投影面（tool message/end/audit）经 A′ 矩阵闭合」。
- **ABI = breaking**：向 `src/core/types/execution_result.h` 公开结构体末尾追加 `std::optional<std::string>` ⇒
  `sizeof` 变（源码兼容），**按 `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` 体例产出 ABI 判定文档**
  （建议 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`）；验收要求 **clean 全量重编**（含所有 dlopen
  插件（`LoopAgent` 等）），禁止只增量编部分 target 就跑测试。
- **V1 仍 `[ ]`**：本裁决不代勾；切片落地并验收绿后由 architect 按 §四 回填 `[x]`，**同时**同步 `:90` 的状态括注
  （「部分已证、暂保持未勾」→ dated 闭合注）与头部 `:10` 行（「V2–V5 已勾、V1 未勾 ⇒ 未整体闭合」→ 全闭合指针）——
  **V1 终态回填的写集在 §六.3 显式授权**（本轮不做）。

### Q4 = `error_code_normalized` 降为回归断言（确认）

只在 wire 空时置位（`tool_result.h:551-562`）；修复前后同为「非空 wire ⇒ 不置位」⇒ 无观测差异 ⇒ 只作回归断言，
**不得**写成修复成就。

### 效力边界

`§五` 对 ADR `:90` 的追加注是**证据口径的事实认定记录**，不具规范效力、不改判据句字义；**本认定仅限证据口径**，
不得援引为放宽 V1 其他段落或其他判据的先例。Solo Dev 自审隔离：回填 `[x]` 须引用 §四 6 条证据（验收报告 + commit +
实测输出），**不得**仅凭本裁决记录勾选。

**不得触碰**：V1 判据句（一字不改）· D1–D4 · V2–V5（已勾，不回改）· ADR-0094/0095/0096/0097/0098 正文 · Gate 3 四条件 ·
T1/T2 与 demo pin · `IToolExecutionBackend` 签名 · `examples/` 既有断言 · `ErrorCode` 枚举（值数 19→19）。

## 二、实测与代码锚点（2026-12-29）

### 2.1 scratch 实测（修复前，HEAD `3f707933` + 已建 `build-test` 与 `libLoopAgent.so`）

方法：`/tmp/opencode/pre_fix_check.cpp` 复刻 `examples/pdk_chat_demo/tests/test_subengine_error_code_e2e.cpp` 的 Fixture
（`DSLEngine::from_markdown` + `set_llm_provider(MockLLMProvider)` + `PluginLoader::load_so(libLoopAgent.so)` +
`ToolRegistry::call_tool_with_context("loop/execute_plan"/"loop/run", …)`），逐构造跑一次并打印输出（不改仓库）。

| # | 构造 | 输出 `error_code` | 错误文案（首 80 字） |
|---|---|---|---|
| 1 | `loop/execute_plan` + plan 单节点 `loop/decide_react` 缺 `response` | `Unknown` | `Node execution failed: Tool 'loop/decide_react' failed: Missing 'response' argument` |
| 2 | + 单节点 `loop/process_task` + `set_simulate_error(Cancelled)` | `Unknown` | `… Tool 'loop/process_task' failed: Cancelled: cancelled by mock` |
| 3 | + 单节点 `loop/process_task` + 计数 resolver（1→parent，2→nullptr） | `Unknown` | `… failed: parent provider not configured in run scope` |
| 4 | 嵌套：外层单节点 `loop/execute_plan`{plan=内层 `foo/not_registered`} | `Unknown` | `… Tool 'loop/execute_plan' failed: Node execution failed: Tool 'foo/not_registered' not registered …` |
| 5 | 嵌套：内层 `llama-default` | `Unknown` | `… Tool 'loop/execute_plan' failed: Node execution failed: Tool 'llama-default' has no registry metadata …` |
| 6 | 嵌套：内层 `/__meta__ execution_budget: {max_nodes: 0}` | **失败** `Required /main subgraph not found` | 原因：`extract_agenticdsl_block`（`pdk_entry.cpp:486-505`）只取首个 ```yaml 块重包为 `/main` ⇒ 预算 `/__meta__` 经 `loop/execute_plan` 不可达 |
| 6′ | `loop/run` + 临时 `HYDRAFORGE_LOOP_DIR`/`react.agent.md` 模板含 `/__meta__ max_nodes: 0` | **`BudgetExhausted`**（pre-fix 已绿） | `Budget exceeded: Node limit reached`（budget typed 入口） |

**嵌套构造的两个夹具约束（实测踩到，写死供 builder）**：
- 内层 plan 嵌在外层 YAML 的 `arguments` 里会**撞 `extract_pathed_blocks` 的 C++ `find("# --- END AgenticDSL ---")`**
  （先命中内层标记 ⇒ YAML 截断 `illegal EOF in scalar`）⇒ 外层 YAML 须把 `#` 写成 `\x23`（yaml-cpp 解码回 `#`）；
- 内层 markdown heading 用 **单 `#`**（`# AgenticDSL \`/main\``，`extract_pathed_blocks` 正则 `#\s+AgenticDSL` 接受）
  —— `###` 会触发 **Inja line_statement 前缀 `##`** ⇒ `Template render error: expected statement, got '#'`
  （`template_renderer.cpp:17` `env_.set_line_statement("##")`）。
- 结论：**嵌套 `loop/execute_plan` 可行**（第 4、5 行实测通过），但必须按上面两约束写 plan 字符串。

### 2.2 代码锚点（已核）

| 事实 | 锚点 |
|---|---|
| 子引擎工具集封闭 | `pdk_entry.cpp:340-348`（清 builtin）；`:360` `loop/decide_react`；`:381` `finish`；`:414` `loop/process_task`；`:436` `loop/execute_plan`；`:635` `register_llm_tool("llama-default")` |
| 嵌到外层/内层的信封桥 | `pdk_entry.cpp:194-199`（`child_result_error_code`）· `:655-657`（execute_plan）· `:863-869`（meta_loop inline）· `:1365-1367`（loop/run）· `:664-666`/`:889-891`/`:1401-1407`（3 处 catch 保持 Unknown） |
| 预跑 guard（**不属** wire 路径） | `pdk_entry.cpp:597-605`（execute_plan 取 provider）、`:812-815`（meta_loop guard）、`:1182-1193`（loop/run provider guard）、`:1215-1229`（loop/run stop guard） |
| 丢码 6 环 | `node_executor.cpp:1188`（只读 typed）→ `:1203-1214` 裸 runtime_error → `execution_session.cpp:358-366` → `execution_result.h:24` / `execution_session.h:92-100` → `pdk_entry.cpp` 上述输出点 → `tool_result.h:170-178` |
| fork 分支丢码 | `topo_scheduler.cpp:534-537`（`execute_single_branch` 抛裸 runtime_error）；`run_main_loop:232` → `handle_fork_branches_block:970-977` → `execute_fork_branches:463-510` |
| 串行失败拷贝点 | `topo_scheduler.cpp:288-290`（4 参聚合 `r{false,…}` 后 `r.error_code = …`） |
| terminated 分支 | `topo_scheduler.cpp:279-284`（success=true + `BudgetExhausted`）；`pdk_entry.cpp:854-865`（meta_loop `ok = success && !terminated`） |
| `is_retryable` | `execution_result.h:31-35`；`node_executor.cpp:1143-1148`（同类副作用记录） |
| `emit_failed` | `node_executor.cpp:1191-1200`；`ToolResult::error` 只收枚举 ⇒ `tool_result.h:371-386`（`:382` 覆写 meta） |
| 扩展码 to_json | `tool_result.h:441-445`（erase 顶层 `error_code`）；`BusEvent.payload` = `ToolResult`（`bus_event.h:24`） |
| D3 允许面 | `adr-0094:57`「其余保持 `nullopt`」（当时「允许改动面」白名单） |
| ADR-0098 D2 已写 typed | `execution_session.cpp:364-365` → `tool_result.h:270-285`；`adr-0098:59` |
| D4 转发关闭 | `adr-0097:51-54`；`:30-32` `isolated` 默认 |
| ABI 先例 | `.rddf/reviews/loop-subengine-policy-audit-v2-v4-closure-abi.md` |
| 源码结构 | `tests/CMakeLists.txt:326` 只给 `test_loop_parent_policy_propagation` 加 `-Wl,--export-dynamic`；`tests/CMakeLists.txt:305` `file(GLOB)`；`test_loop_parent_policy_propagation.cpp:467-477` dlopen 先例 |

> **区分注（2026-12-31 architect 补记，不阻塞）**：本表「子引擎工具集封闭」行指**子引擎 registry**（`clear_default_builtin_tools` 清掉 `web_search`/`get_weather`/`calculate` 后由 `pdk_register_tools` 显式注册的 `loop/decide_react` / `finish` / `loop/process_task` / `loop/execute_plan` / `llama-default`）；它**不是**「外层桥接工具集」= 宿主 registry 既有项 + `pdk_register_tools` 注册的 9 个 `loop/*` 工具 —— 后者是封闭有限字面集（`InvalidParams` / `Cancelled` / `PermissionDenied` / `ProviderNotConfigured` / `BudgetExhausted` / `Unknown` 及子引擎透传码；其中 `ProviderNotConfigured` 本身即非枚举扩展码），**不能**产生调用方传入的任意自定义串（`VendorProprietaryCode` 只能经自建 `DSLEngine` 载体 + 父侧探针三投影证明）。两集合不得互引（详见 improvement §S4「论证（封闭字面集 · 不是「枚举封闭」）」）。

## 三、选项对比（Q1 / Q2）

### Q1

| 选项 | 结论 | 理由 |
|---|---|---|
| **A′. 无 seam 真桥接单 run 端到端矩阵**（5 码 wire + 1 码 budget 入口 + 任意扩展码/载体辅助 + 消融） | ✅ **采纳** | 实测 5 码 pre-fix `Unknown`（§2.1），无需 seam、不动 D4；同 run 覆盖桥接→外层三投影；与 V1 字面一致 |
| A. 三层分层矩阵（层①/②/③ 各自证明） | ❌ 否决（oracle REJECT） | 层间无接缝证据；「拼接 proclaim 判据已闭」= 自认无 V1 字面证据；改用真桥接后无必要 |
| B. 加测试 seam（子引擎注册探针工具 / 转发宿主工具） | ❌ 否决 | **无需 seam**（A′ 已实证无 seam 可达 5 码）；「子引擎显式注册本地工具」属 `isolated` 允许面、**不**撞 D4 —— 撞 D4（`:51-54`）的仅「宿主工具转发」变体；两者都扩生产面 ⇒ 否决（critic SHOULD_FIX 2 已订正归因） |
| C. 走 v1.2 amendment 改 V1 判据句 | ❌ 否决（本轮） | A′ 实证成立 ⇒ 判据句原意可达，无需改；若实测另有码不能闭合再走 v1.2 |
| D. 不补证据直接勾 V1 | ❌ 否决 | 丢码实现缺口真实（§2.2 6 环） |

### Q2

| 选项 | 结论 | 理由 |
|---|---|---|
| **(b) wire-only**（typed 维持既有语义） | ✅ **采纳** | 最小爆炸半径；V1 只要求 wire 无损；`is_retryable()` 不变；不触既有 typed 消费者 |
| (a) typed mirror 由 wire 回填 | ❌ 否决（本轮） | 会翻 `is_retryable()` 并需配套迁移设计；非 V1 必需（ADR-0098 D2 已证明此类迁移可裁但本轮不做） |
| (c) wire 编进 message 由上层解析 | ❌ 否决 | 违「不嗅探 message」（ADR-0094 D3）；`topo_scheduler.cpp:287` 依赖 message 形状 |

## 四、V1 闭合判据（architect 据此勾 `[x]`）

1. **实现**：`wire_error_code` 两处结构体末尾追加（`= std::nullopt`，不改既有成员顺序）；`handle_tool_errors` 以
   `meta.error_code` 为权威（meta 胜 typed；typed fallback；控制流码 = `string_to_error_code(wire)`；`Retry`/`Abort`/`Skip`
   文本/行为逐字保留）；新 typed 异常（`std::runtime_error` 派生、携带 wire、允许改 `node_executor.h`；`ExecutionSession`
   捕获时**只写 wire 不写 typed**、`ToolCallDeniedError` 先判、不嗅探 message）；`topo_scheduler.cpp:288-290` 显式拷贝、
   `:279-284` terminated 分支 `wire=nullopt`、其它出口 `nullopt`；`pdk_entry` 三入口真值表按 §一 Q3；`emit_failed` 按
   §一 Q3；`ErrorCode` 枚举零新增；fork 分支按 §一 Q3 保留 wire。
2. **端到端矩阵（A′，`execute_tool_calls` + 真实 `CoordinatorBackend` backend 路 + no-backend 路）**：
   6 行（码 → 构造 → tool message `meta.error_code == code` 且 `ok == false`；`tool.execution.end` `data.error_code == code`；
   backend 路 `tool.audit.completed` `data/meta.error_code == code`；no-backend 路 `tool.audit.completed` 计数 `== 0`；
   事件计数 == 1；`wait_for_drain()`；禁 substring；按 index）：
   - 5 行 wire 路径（`InvalidParams`、`Cancelled`、`ProviderNotConfigured`、`ToolNotRegistered`、`PermissionDenied`），
     构造按 §2.1（含嵌套两约束）；
   - 1 行 `BudgetExhausted`（`loop/run` + 模板 `/__meta__ max_nodes: 0`），**注明**非 wire 修复判别力行（pre-fix 已绿）。
   - 另 1 行 `ok=true` 负向行（end `ok==true` 且无 `error_code` 键；message `meta` 无 `error_code`；audit 如测 `error_code == ""`）。
   - backend 路须用 `CoordinatorBackend` + 显式放行 gate/callback；父侧探针/外层桥接 `ToolMetadata` 显式 `ReadOnly`
     （或 approval 三项 false）+ `min_layer`/`allowed_layers` 同步（默认 `Execute`+`requires_approval_in_agent=true` 会先被拒
     ⇒ `PermissionDenied`，`coordinator_backend.cpp:71-77`）。
3. **wire 载体辅助行**（非 V1 必需）：自建 `DSLEngine` + 子引擎 registry 探针工具返回 `{"ok":false,"meta":{"error_code":<code>}}`
   ⇒ `DSLEngine::run` 返回 `ExecutionResult.wire_error_code == code` 且 `error_code.has_value() == false`；
   6 码 + 任意非枚举扩展码（`VendorProprietaryCode`）各 1 行；扩展码再经父侧探针 `execute_tool_calls` 三投影 1 行。
4. **`emit_failed`**：注入 bus 的 `DSLEngine` 上，扩展码失败 ⇒ `execution.failed` 事件 `payload.meta.error_code == code`
   （非 `"Unknown"`），`Retry`/`Abort`/`Skip` 文案/行为不变（1 行以上）。
5. **fork 分支**：fork 分支内工具失败 ⇒ `ExecutionResult.wire_error_code == code`（1 行）；既有 fork 测试全绿。
6. **流路径**：`node_executor.cpp:496`（stream）与 `:562`（非 stream）两调用点各 ≥1 行断言 `wire_error_code`。
7. **消融**：A′ 的 5 行 wire 用例（**不引用 `wire_error_code` 字段**）在修复前 commit 须**编译通过**并运行期**5/5 全红**
   （实测 §2.1：5 码 pre-fix 全 `"Unknown"`；critic SHOULD_FIX 1 已收紧）；或采用「保留头字段、仅回退实现逻辑」法。**不得**要求引用新字段的断言在修复前编译。
8. **回归**：`is_retryable` 既有断言（`test_execution_result_error_taxonomy`、`test_default_approval_surface.cpp:277-278` 等）·
   `error_code_normalized` 回归（`tests/test_tool_result.cpp:394-400` 仍绿；6 码失败 `meta` 不含该键）· typed-only 窄路径根树断言
   （如 `loop/execute_plan` + `foo/not_registered` ⇒ `ToolNotRegistered`，防默认门禁漏掉 examples 回归）· 全量
   `ctest --test-dir build-test -LE must_realllm` rc=0 **且 clean 全量重编**（ABI）· `examples/`/ADR 文本零 diff · 枚举 19→19。
9. **ABI 判定文档**（breaking）+ **2 项残余（R1/R2）列名** + 报告措辞（不写「全链无损」）。
10. **回填触发**：1–9 全核 + 验收报告（路径 + commit）+ 根树新用例在 `AGENTICDSL_BUILD_EXAMPLES=OFF` 的 `ctest -N` 可见
    ⇒ architect 回填 V1 `[x]` 并同步 `:90` 状态括注与 `:10` 头行（§六.3）；**禁止**凭本记录直接勾。

## 五、本次落盘（architect 写集内）

| 落点 | 内容 |
|---|---|
| `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md` | 本记录 |
| `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md:90` | V1 行**末尾追加**简短裁决注（A′ 口径 + 切片名 + 本记录相对路径 + V1 仍 `[ ]`）；**原判据句与开头括注逐字节不变**；注内「typed 维持（ADR-0094 D3 允许面内、非其强制）」消歧（critic NIT 1） |

- **追加注先落盘、先于切片 change-base**（⇒ planner AC-10 的 `change-base..HEAD` 文件 diff 为空仍成立；
  若 change-base 更早则 AC-10 放宽为「仅限 `:90` 裁决注新增句」）。
- **校验（可执行，不用 `:90-94` 假路径）**：`git diff <base>..HEAD -- docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md`
  只改 `:90` 一行；该行仍以 `- [ ] **V1 端到端错误码**` 开头且原判据句为子串；`grep -c '^- \[x\] \*\*V1'` == 0；
  枚举计数脚本断言 19→19。

## 六、后续动作（本次不做）

1. **planner 域**（builder 开工硬前置）：按本裁决同步 `.rddf/improvements/adr-0023-v1-1-subengine-wire-envelope.md`：
   - P0-4 改为 **A′**；P0-8 保留 (b) 但按 §一 Q2 修正论证与断言定位；移除「须先得 architect 裁决」标注；
   - AC-5 整条改写为 A′ 6 行 + 负向行 + 辅助行（§四.2/3）；AC-3 加「允许 `node_executor.h` 窄测试访问口
     （`handle_tool_errors` 是 private；**禁** `#define private public`）」；AC-4 按三入口真值表 + 3 处 catch +
     typed fallback + `loop/run` 空串 `error`；AC-2 加 `topo_scheduler:288-290` 显式拷贝 / terminated nullopt / 其它出口 nullopt /
     `error_code.has_value()==false`；AC-6 消融改可执行形态（§四.7）；AC-9 加 clean 重编 + ABI 文档；AC-10 删 `:90-94`
     假路径、给脚本断言；AC-11 加 `tests/CMakeLists.txt` 授权（`-Wl,--export-dynamic` + `add_dependencies(… LoopAgent)` +
     新 `.cpp` 后重新 configure）；AC-12 保留；AC-13 明确「自建 DSLEngine 载体 + 父侧探针三投影」（不经真桥接）；
     AC-14 保留；**新增** AC-15 `emit_failed`、AC-16 fork、AC-17 流路径两调用点、AC-18 typed-only fallback 根树断言、
     AC-19 ABI 判定文档 + 残余 R1/R2 列名。
   - **完成判据**：上述落盘后 `gen-improvement-index --check`/`check_improvement_ledger`/`check_rddf_status` 全绿，
     并**重新取 change-base**；未同步 ⇒ builder 不得实施。
2. **builder 域**：按同步后提案实施（openspec change + 实现 + 根树测试 + ABI 诊断文档 + 验收报告）。
3. **architect 域回填（§四.10）**：V1 改 `[x]` + `:90` 状态括注更新 + 头部 `:10` 行闭合指针（**终态写集显式授权**：
   `docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` 的 `:90`/`:10` 两行 + 本记录） + 复跑四门禁。
4. **不代勾**。

## 七、审稿结论

### 7.1 metis（gap 分析，1 轮，会话 `ses_d4040edccffekJxnWtTNtoMiwU`）

P0 5 · P1 5 · P2 3 → 详见本记录上一版（已被 oracle 进一步改写覆盖）；待修项已全部并入 §一 Q1–Q4 / §四 / §六：
- P0-1 ProviderNotConfigured 可达性（→ A′ 计数 resolver，实测通过）
- P0-2 `ExecutionSession` 只写 wire 不写 typed（→ §一 Q2）
- P0-3 追加注/AC-10 基线（→ §五）
- P0-4 层① 语义定位（→ 已改 A′，层次定位不再适用）
- P0-5 `emit_failed` 形态（→ §一 Q3 写死 `meta` 覆盖）
- P1-6 `terminated_by_budget` wire 取值（→ nullopt）；P1-7 字段硬约束；P1-8 异常接口面；P1-9 层③ 关系（A′ 下不再分层次）；P1-10 后置 AC
- P2-11 terminated 优先（→ 仅 meta_loop）；P2-12 非信封异常；P2-13 事件断言细节

### 7.2 oracle 第 1 轮（会话 `ses_d403a62d5ffeeUu6qadHWcxBHP`）**判定: REJECT** —— 逐条处置

| oracle finding | 处置 |
|---|---|
| ① 方案 A 事实前提错：生产 `plan` 参数 + 嵌套 `loop/execute_plan` 可无 seam 驱动；`ProviderNotConfigured` 合成 ctx 是 pre-fix 绿；`ToolNotRegistered`/`BudgetExhausted`/`PermissionDenied` 可嵌套信封 | **已改 A′**。本轮 scratch 实测（§2.1）：5 码 pre-fix `Unknown` 成立；**`BudgetExhausted` 例外** —— `extract_agenticdsl_block` 丢 `/__meta__` 预算（实测 `Required /main subgraph not found`），改走 `loop/run` 模板预算（pre-fix `BudgetExhausted`，非 wire 判别力）。已删除「其余 3 码不得写成桥接 wire 断言」禁令，改为禁 pre-child guard 冒充 |
| ② 三段互不相交 = 拼不出 V1 ③；「事实认定」豁免 v1.2 不成立 | **已改**：A′ 单 run 端到端；不再需要三分层拼接；`BudgetExhausted` 按预算入口如实定位（若不接受 = 二选一：具名缺口 / v1.2 —— 本轮选择前者） |
| ③ fork 分支丢码（`execute_single_branch:534-537`）；`topo_scheduler:288-290` 漏拷不报错；`pdk_entry` 真值表互斥；3 处 catch 漏 `:1401-1407`；`loop/run` 成功带空 `error` 串；JSON 未走 meta canonical | **已修** §一 Q3：fork 纳入；显式拷贝硬约束；三入口真值表写死（`loop/run` 空串保留；`terminated` 仅 meta_loop）；3 处 catch 列全；顶层 `error_code` 显式保留理由 |
| ④ 消融编译不可行；`git diff :90-94` 恒空；`tests/CMakeLists` link options 缺；层③ backend/探针 metadata/事件断言细节；AC-3① 不可观测/private；`emit_failed` 覆写陷阱；AC 对账缺 | **已修** §四.7（不引用新字段的端到端用例消融 / 保留头回退实现）；§五 校验去假路径；§四.2 backend `CoordinatorBackend` + metadata 写死；§四.2 事件按 topic 计数；§四.1/§六.1 窄测试访问口 + AC 对账（§六.1 新增 AC-15..19）；`emit_failed` 写死 `auto tr=…; tr.meta[…]` |
| ⑤ Q2 否决论证失实（D3 `:57` 是允许面白名单；ADR-0098 D2 已写 typed；is_retryable 迁移可裁）；残余清单不一致；ABI breaking 未判；回填后 `:10`/`:90` 自相矛盾 | **已修** §一 Q2 论证改正；残余唯一清单 R1/R2；ABI 判定 breaking + 文档要求 + clean 重编；§六.3 终态回填写集 |

### 7.3 oracle 复审（会话 `ses_d401798c3ffeqD62Ytem0HTbo3`，**只验上表闭合**）

**判定: APPROVE** —— 第 1 轮 REJECT 的 5 项根因逐项复核全部「闭合」（未发现阻断本裁决落盘的 BLOCKER）。

- 关键复核点：A′ 的 5 码无 seam 构造链逐环与代码/§2.1 实测吻合；`BudgetExhausted` 经 `loop/execute_plan` 的期望被代码证伪（`extract_agenticdsl_block` 只取首个 fence），改走 `loop/run` 模板预算并如实标为 pre-fix 已绿（非 wire 判别力）；三入口真值表/三 catch/fork/ABI/残余/回填写集均与代码结构兼容；AC 覆盖与 §四 对应齐。
- oracle 采用的读法（供后续核）：V1 以 `:90` 冒号后规范链句为准；开头括注④「6 码工具信封来源」允许 `BudgetExhausted` 由子引擎预算准入产生、经 `loop/run` 桥接 JSON 信封入外层三投影。**若认为④必须解释为 6/6 均源自子引擎内部 `handle_tool_errors` 内层工具信封 ⇒ 本 A′ 不能闭合 V1，须另走 v1.2 amendment**。
- 落盘动作按 §五（V1 保持 `- [ ]`）。

### 7.4 critic（会话 `ses_d400a6454ffe1C5NIU0qPsqDsK`，`review_profile: arch`）

**APPROVE_WITH_CONDITIONS / mergeable: yes / scope_exceeded: false / BLOCKER 0 / SHOULD_FIX 2 / NITS 3**。
（评审范围：本轮对象 = 本记录 + ADR `:90` 一行追加注；已核契约面：ADR-0023 v1.1 `:90`、ADR-0094 `:57`、ADR-0097 `:25-55`、ADR-0098 `:52-60`、V4 裁决先例 + 关键代码锚点实测复核。）

| # | finding | 处置 |
|---|---|---|
| SHOULD_FIX 1 | §四.7 消融判据写「≥2 红点」而 §2.1 实测 5/5 全红 ⇒ 弱于事实、允许 3/5 构造静默失效 | **已修**：改「**5/5 全红**」（§四.7） |
| SHOULD_FIX 2 | §三 Q1 选项 B 的 D4 归因不准（`isolated` 允许子引擎显式注册本地工具；撞 D4 的是宿主转发） | **已修**：否决理由改写（§三 Q1 B 行） |
| NIT 1 | ADR `:90` 注「typed 维持 ADR-0094 D3」可被误读成 D3 强制 | **已修**：注文改「typed 维持（ADR-0094 D3 允许面内、非其强制）」 |
| NIT 2 | §7.4/§7.5 占位在合并前补实测 | **已修**：本节与 §7.5 已填（见下） |
| NIT 3 | `:889-891` / `:1401-1407` catch 与 `node_executor.cpp:496/:562` 未逐字核 | **已核**（architect 本轮）：`:889-891` = `return meta_loop_error("Unknown", e.what());`；`:1401-1407` 已核；`node_executor.cpp:496`（stream）与 `:562`（非 stream）均调用 `handle_tool_errors(node, tool_result)` |

critic 验证建议（交 builder/verifier）：`BudgetExhausted` 双路径各 1 行（`max_nodes:0` ⇒ `success=false`+`BudgetExhausted`；subgraph-depth ⇒ `success=true`+`terminated_by_budget=true` 且另两入口 `error_code=null`）；`§四.6` 两调用点语义确认；planner 同步后复跑三守卫并重取 change-base。

### 7.5 落盘校验

- `git diff --stat`：`docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md | 2 +-`（1 insertion / 1 deletion = 仅 `:90` 一行）；
  新增 `.rddf/reviews/adr-0023-v1-1-wire-envelope-ruling.md`；无其它文件。
- `grep -c '^- \[x\] \*\*V1' docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` **== 0**（V1 仍 `- [ ]`）；`:90` 行以 `- [ ] **V1 端到端错误码**` 开头且原判据句（…均保留 wire code（含 backend/no-backend 路径）。）为子串；V2–V5 `- [x]` 仍 4 条。
- `enum class ErrorCode` 条目数 **19**（未变）。
- 四门禁（落盘后复跑）：`adr_lint.py` rc=0（无 warning）· `check_adr_status_parity.py` rc=0 · `docs_drift_audit.py` rc=0 · `doc_metrics.py` rc=0。
- 代码零改动（`git diff --name-only -- src/ pdk/ include/ tests/ examples/` 为空）。

---

## 八、V1 终态回填回执（2026-12-31 · architect）

- **裁决来源**：oracle 2026-12-30 裁决 = **选项 1 + 条件 C**（A′ 的 5 码 wire 路径 + 1 码 `BudgetExhausted` 预算入口足以闭合 V1；无需 v1.2 amendment / 作者批准 / 24h cooling-off）。
- **已按 C1/C2 回填**：`docs/adr/adr-0023-v1-1-amendment-tool-error-envelope.md` `:90`（`- [x]` + 闭合注：5 码内层 `handle_tool_errors` 信封 + 1 码 `BudgetExhausted` 预算准入 typed 码经 `loop/run` 桥接信封 = 6 码工具信封经三投影）与 `:10`（AC 映射 / 闭合口径去掉「V1 未勾 ⇒ 未整体闭合」）；**判据句与 ④ 原文逐字未改**；写集仅此两行（C3）。
- **回填依据**：验收报告 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-verify.md`（AC-1..AC-19 全过；根树 `tests/test_subengine_wire_envelope.cpp` 12 cases / 324 assertions；`ctest -LE must_realllm` 402/402）、实现 commit `ab456b08`、归档 `openspec/changes/archive/2026-12-30-adr-0023-v1-1-subengine-wire-envelope/`、ABI 判定 `.rddf/reviews/adr-0023-v1-1-subengine-wire-envelope-abi.md`（breaking；PDK 发布面零影响）。
- **对 objective `done-when #4`**：只记「本 amendment 不再构成未勾阻塞项」，**不宣告整体达成**（C2）。
- **回填后核验**：V 计数 `5/0`；四门禁 `adr_lint` / `check_adr_status_parity` / `docs_drift_audit` / `doc_metrics` 全绿。
- **已知 as-of 残留（按 C3 写集未动）**：`:93` V4 括注内「缺口归 V1（未闭合）」为 2026-12-29 当时快照；如需同步另走一次微回填。
