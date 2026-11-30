# Proposal — 工具发现闭环（1.4b2）

## Why

1. **1.4b1 的激活是「按名」的**：模型必须先**知道名字**才能激活 deferred 工具。名字来自 system 索引，
   但「我不知道名字，只知道要做什么（如『读文件』）」的场景**无法闭合一** ⇒ 需要一个检索能力。
2. **暴露度目前只能编译期决定**：`ToolMetadata::exposure` 是工具作者的静态声明；宿主/用户想按
   自己的场景调（把某个工具降级为 deferred、把内部工具藏起来）**没有入口**。
3. **ADR-0091 §2.5 的定位**：「声明集 = 暴露度策略的**输出**」——策略层缺失，1.2/1.4a 的收益只能在
   代码里硬编码。

## What Changes

1. **`tool_search`（harness 内建检索）**：存在未激活的 deferred 工具时，把 `tool_search` 一起声明给模型
   （`query: string`）；模型调用它 ⇒ harness **自己**处理（**不注册进 engine registry**），
   在 deferred 索引里按关键词检索，返回 **名字 + 一行描述**（**不含 schema**）。
   命中后模型按名调用即激活（1.4b1 的通道）。
2. **暴露度策略（contract 层结构）**：`ToolExposurePolicy` = 曝光度规则（名字或 `*` 前缀，**后出现者覆盖**
   先出现者）+ 排除名单（视同 hidden）。放在 `contract/` 以便 PDK 公开头持有（ADR-0021 §3.5）。
3. **策略文件**：`$HOME/.hydraforge/tools.json`
   （`{"version":1,"tools":{"<名字|前缀>":{"exposure":"direct|deferred|hidden"}},"exclude":["<名字|前缀>"]}`）；
   **非法 JSON / 非法 exposure / 不支持 version ⇒ fail-fast**（不静默忽略）。
4. **CLI 覆盖**：`--tools a,b`（白名单，覆盖 `config.json` 的 `agent.tools`）、
   `--no-tools x,y`（排除名单，追加到策略的 `excludes`）。
5. **接线**：`AgentConfig::exposure_policy` → `HarnessConfig` → `build_tool_declarations(..., policy)`。

## Out of Scope

- **`model_only` 档**（1.4b3）：审批门控需要 `ToolCoordinator` 接线（否则与 `execute_tool_calls` 双发
  `tool.execution.*`，违 ADR-0091 §二.2.4）⇒ 该接线已被 ADR-0091 §七.2 登记为独立 change。
- **策略的热加载**：进程启动时读一次。
- **MCP server 级 exposure**：Phase 4.1 复用同一策略结构。

## Acceptance Criteria

- [ ] 存在未激活的 deferred 工具时，`tool_search` 出现在 provider 的 `tools` 数组里（模型可调用）。
- [ ] `tool_search` 的结果只含**名字 + 一行描述**（**不含** schema），并作为 `role:"tool"` 消息回填给模型。
- [ ] 检索命中后，模型对返回的名字按名调用 ⇒ 该工具被激活（下一轮带完整 schema）。
- [ ] `tool_search` **不注册进 engine registry**（不跨会话泄漏）。
- [ ] 策略能覆盖工具自身的 exposure（`deferred`/`hidden`），且排除名单命中的工具**不进声明集**。
- [ ] 策略文件：合法 ⇒ 解析成功；非法 JSON / 非法 exposure / 不支持 version ⇒ 报错（fail-fast）；
      文件不存在 ⇒ 空策略（非错误）。
- [ ] `--tools` / `--no-tools` 能解析并生效（白名单覆盖 + 排除名单追加）。
- [ ] `PDK_CONTRACT_DEPS` 登记新增 contract 头（drift-guard 绿）。
