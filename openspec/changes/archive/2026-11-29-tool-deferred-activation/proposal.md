# Proposal — deferred 工具按需激活（1.4b1）

## Why

1. **1.4a 只把工具「藏」起来了**：`kDeferred` 工具进了索引（name + description，无 schema），
   但**没有任何激活通道** ⇒ 模型看得见名字却调不动它（调用会被当「未注册」拒绝）。
2. **激活需要的状态必须是会话级**：`ToolRegistry` 是引擎级且读路径未加锁
   （`src/common/tools/registry.h` 注释明说写路径靠外部同步）⇒ 把激活集挂在 registry 上会
   跨会话泄漏 + 引入未加锁读路径竞争。
3. **声明集必须每轮重算**：1.4a 的声明集在循环外算一次（`pdk/chat_session/src/agent_harness.cpp`），
   激活后下一轮拿不到新 schema ⇒ AC「下一轮声明包含完整 schema」的前置。
4. **索引的投递通道**：ADR-0091 §2.5 明令「未暴露的工具不出现在 provider 的 `tools` 字段里」
   ⇒ 索引只能走 system message（name + 描述，无 schema）。

## What Changes

1. **激活集 = harness 会话级成员**：`AgentHarness::activated_`（`std::vector<std::string>`），
   **不进 registry**（理由见 Why.2）。语义 = 「这些名字按 kDirect 下发完整 schema」。
2. **每轮重算声明集**：`build_tool_declarations(registry, wanted, strict, activated)` 增加
   `activated` 参数（默认空 ⇒ 既有调用点零改动）；harness 的循环内每轮重算。
3. **索引注入 system message**：有 deferred 时，在请求消息里插入（已有 system 消息则追加到其尾部）
   一段 `[available tools] …` 文本（name + 一行描述，**无 schema**），并说明「按名调用即可激活」。
4. **激活触发**：模型按名调用了一个「当前只在索引里」的工具 ⇒ 记录进激活集 ⇒ **本轮照常执行**
   （拒绝比执行更差）⇒ **下一轮**声明集含其完整 schema。
5. **不激活未注册工具**：既不在声明集、也不在索引里的名字 ⇒ 照旧被拒（不进入激活集）。

## Out of Scope

- **`tool_search`（按能力语义搜索）**：1.4b2。当前模型可从 system 索引里**按名**发现 deferred 工具，
  但没有「我不知道名字，只知道要做什么」的检索通道。
- **策略来源**（`~/.hydraforge/tools.json` + CLI `--tools/--no-tools`）：1.4b2。
- **`model_only` 档**：依赖 ADR-0091 §七.2 的 ToolCoordinator 接线（见 1.4a 的 D6）。
- **进程级/跨会话共享激活集**：明确禁止（会话级）。

## Acceptance Criteria

- [ ] deferred 工具在激活前**不在** provider 的 `tools` 数组里；其 name + description 出现在
      请求的 system 消息中（**不含** schema）。
- [ ] 模型按名调用该 deferred 工具 ⇒ 该次调用**执行成功**（不是被拒）。
- [ ] 激活后的**下一轮**请求里，该工具出现在 `tools` 数组中且 `input_schema` 为完整对象。
- [ ] 激活状态在**同一 session 的后续 run** 中保持（会话级，非每次 run 重置）。
- [ ] 既不在声明集、也不在索引里的工具名 ⇒ 仍被拒（`ToolNotRegistered`），且**不**进入激活集。
- [ ] 计数随激活变化：激活前 `tools_deferred ≥ 1`、激活后该轮 `tools_deferred == 0` 且
      `tools_declared` 相应 +1。
- [ ] 既有 1.4a 行为零回归：`activated` 为空时 `build_tool_declarations` 与 1.4a 逐项等价。

## Impact

- **改动面**：`include/agenticdsl/tools/tool_declarations.h`（`activated` 参数）、
  `pdk/chat_session/src/agent_harness.{h,cpp}`（激活集 + 每轮重算 + 索引注入 + 激活检测）、
  `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（3 例）。
- **风险**：system 消息每轮可能变长（索引条目数）⇒ 计入每轮 prompt token（真实账本已覆盖）。
- **估时**：0.5 天。
