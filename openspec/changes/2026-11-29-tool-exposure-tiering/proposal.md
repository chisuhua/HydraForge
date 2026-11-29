# Proposal — 工具暴露度分层（1.4a）

## Why

1. **现状（可复核）**：声明集 = 「白名单 ∩ 已注册」，没有任何可见性概念。`AgentConfig::tools`
   为空时 `build_tool_specs` 的 `names.empty()` 语义是「全部」（`include/agenticdsl/tools/tool_specs.h:62-65`），
   即工具一多就**全量下发**（description + input_schema 每轮计入 prompt）。
2. **ADR 已定的顺序**：ADR-0091 §2.5 —— 1.2 先落「全部带 `input_schema` 的已注册工具」，
   **1.4 再收窄**；且「未暴露的工具不出现在 provider 的 `tools` 字段里」。本 change 就是那个收窄。
3. **原提案的 Why 层有过期事实（Metis 指出，已按代码核实）**：
   - `loop/run` 的 `tools` 参数**已生效**（B1.2，`pdk/loop_agent/src/pdk_entry.cpp:776-807`），不再是「被忽略」；
   - `lib/` 的 DSL 子图走 `available_subgraphs` prompt 注入，**不是工具**，不计入声明集；
   - 「60 工具 ≈ 6–24k tokens/轮」没有实测基线 —— 本 change 用**可机判的工具名序列**作判据，不用 token 估算。
4. **默认路径必须一起改**：`enable_turn_loop` 默认 `false`（`include/agenticdsl/pdk/chat_session.h:129`），
   默认走 legacy `loop/run`，它在 `pdk/loop_agent/src/pdk_entry.cpp:797` 自组一套声明集。
   只在 harness 过滤 ⇒ 默认配置下收窄等于死代码。

## What Changes

1. **`exposure` 元数据（末尾追加，零破坏）**：`src/common/policy/execution_policy.h` 的
   `ToolMetadata` **在结构体最后**追加 `ToolExposure exposure = ToolExposure::kDirect;`
   （枚举 `kDirect | kDeferred | kHidden`）。全仓 114 处 `ToolMetadata{...}` 聚合初始化
   （含 6 处位置化初始化与 2 处宏展开）在「末尾 + 默认成员初始化器」下**零改动**。
   **不**改 `DECLARE_TOOL` 宏（其 `...` 已是 handler body，加位置参数会吞掉函数体；
   且 12 个插件实际走 `register_tool_function(name, ToolMetadata{...}, fn)`）。
2. **声明集唯一入口**：新增 `include/agenticdsl/tools/tool_declarations.h`：
   `build_tool_declarations(registry, wanted, policy)` →
   `{ declared(specs), deferred_index(name+description，无 schema), hidden, missing, degraded }`。
   过滤语义：`kDirect` → `declared`；`kDeferred` → `deferred_index`；`kHidden` → `hidden`（**不外泄**）。
   `wanted` 空仍表示「全部」，但**空不再等于「全部 direct」**——空 = 全部按各自 exposure 归档。
3. **两条路径各改一行**：`pdk/chat_session/src/agent_harness.cpp`（harness）与
   `pdk/loop_agent/src/pdk_entry.cpp`（legacy，保持 `strict=false` 的 WARN 语义）。
4. **hidden 双闸口**：模型面（`execute_tool_calls`，harness）与 DSL act 路径
   （`src/modules/executor/node_executor.cpp` 的 tool 名解析处）各一处；
   错误统一为既有 `ErrorCode::ToolNotRegistered`（**不新增枚举**，避免模型借错误码枚举 hidden 工具）；
   审计侧经事件 payload 区分（`tool.execution.end` 已登记 `error_code`）。
5. **可见性计数（不新增事件主题）**：复用 `harness.turn.start` 的 payload，追加
   `tools_declared` / `tools_deferred` / `tools_hidden` 三个计数（ADR-0068 §决策 2 允许「已有主题
   payload 只增字段不改语义」）⇒ 不需要修订 ADR-0068 附录 A。

## Out of Scope（明确排除，避免范围蔓延）

- **`model_only` 档**：审批门控没有不含冲突的落点 —— `ToolCoordinator` 自己发
  `tool.execution.start/end`（`src/common/tools/tool_coordinator.cpp:574,709`），接进 harness 会与
  `execute_tool_calls`（`tool_call_executor.h:81,127`）双发，违反 ADR-0091 §二.2.4 单点发射；
  该接线在 ADR-0091 §七.2 已被登记为独立 change。本批**不实现** `model_only`。
- **deferred 的按需激活 / `tool_search`**：属 1.4b（需要「每轮重算声明集 + 会话级激活集」改造）。
- **策略来源**（`~/.hydraforge/tools.json` + CLI `--tools/--no-tools`）：属 1.4b。
- **MCP server 级 exposure**：属 Phase 4.1。
- **白名单里未注册名的既有缺口**（demo `config.json` 的 `code_review/run`）：本批只保证语义不变
  （legacy WARN / harness 报错），不修改该配置。

## Acceptance Criteria

- [ ] 55 个 mock 工具（其中 35 个 `kDeferred`、2 个 `kHidden`）⇒ 首轮 `declared` 工具名数 ≤ 20，且
      `deferred_index` 条目**不含** `input_schema`（只有 name + description）。
- [ ] `kHidden` 工具**不出现在** `declared` / `deferred_index`；按名调用 ⇒ `ok=false` +
      `error_code == ErrorCode::ToolNotRegistered`，且 `tool.execution.end` **仍然发出**。
- [ ] 白名单 ∩ exposure：白名单里点名一个 `kDeferred` 工具 ⇒ 它仍**只**进索引、不下发 schema。
- [ ] 默认零回归：所有工具 `exposure` 取默认值 ⇒ `declared` 的工具名序列与改动前**逐项相等**
      （可机判：`std::vector<std::string>` 相等）。
- [ ] 两条路径同源：harness 与 legacy `loop/run` 都经 `build_tool_declarations`；legacy 的
      `strict=false` 行为（缺失名只 WARN）不变。
- [ ] `harness.turn.start` payload 含 `tools_declared` / `tools_deferred` / `tools_hidden` 三计数，
      且与同一轮的声明集一致。
- [ ] 结构体零破坏：**既有** `ToolMetadata{...}` 初始化点**零修改**（判据：`git diff -U0` 中
      `ToolMetadata{` 的增删行只出现在新增测试文件与本头文件的注释里）；新增初始化点仅允许出现在新测试中。
- [ ] 声明集写点可控：`grep -rn "req.tools ="` 命中集恰为 `agent_harness.cpp` / `turn_provider_adapter.cpp`
      （pass-through），无第三方绕过着色点。

## Impact

- **改动面**：`src/common/policy/execution_policy.h`（+1 枚举 +1 字段）、新增
  `include/agenticdsl/tools/tool_declarations.h`、`pdk/chat_session/src/agent_harness.cpp`、
  `pdk/loop_agent/src/pdk_entry.cpp`、`include/agenticdsl/tools/tool_call_executor.h`（hidden 闸口）、
  `src/modules/executor/node_executor.cpp`（DSL act 闸口）、`tests/test_tool_exposure_tiering.cpp`（新增）。
- **PDK**：`ToolMetadata` 尺寸变化 ⇒ 12 个插件 `.so` 随全量构建重编（仓内构建链已覆盖）；
  ADR-0021 §7 的双仓同步仍是既有待办（需 `git push`，不在本批执行）。
- **风险**：`hidden` 若只挡声明不挡执行，等于没挡（已设计双闸口）；`deferred` 在 1.4b 前「只藏不激活」，
  若本批把大量工具标成 `kDeferred` 会让它们不可用 ⇒ **本批不修改任何既有工具的 exposure**。
- **估时**：1.5 天（元数据 + 声明集 + 双闸口 + 8 例测试）。
