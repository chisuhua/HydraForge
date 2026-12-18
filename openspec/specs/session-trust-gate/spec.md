# session-trust-gate Specification

## Purpose
TBD - created by archiving change 2026-12-07-phase4-session-ux-trust. Update Purpose after archive.

## Requirements

### Requirement: 未信任项目的可执行资源 MUST NOT 被加载

项目级可执行内容 MUST 在加载**之前**经信任判定；判定为未信任时 MUST NOT 加载。
受控对象 = `<project_root>/.hydraforge/skills/**`、`<project_root>/.hydraforge/prompts/**`、
`<project_root>/plugins/*.so`。

`project_root` MUST 取「自工作目录向上最近的含 `.git` 的目录」—— 与 `docs/security.md` §二
的上下文文件发现**同一口径**，MUST NOT 引入第二套"项目根"定义。

判定为未信任时 MUST 给出**点名路径**的可读提示，说明未加载了什么以及如何信任。

#### Scenario: 未信任项目的技能不出现在发现结果里

- GIVEN 一个含 `.hydraforge/skills/x/SKILL.md` 的项目，且该项目的信任判定为未信任
- WHEN 技能发现被执行
- THEN 结果 MUST NOT 含该技能
- AND 该技能的 `SKILL.md` MUST NOT 被读取（判据：读取发生在发现阶段，未信任时根本不进扫描根列表）

#### Scenario: 未信任项目的插件不被 dlopen（两条加载路径都要挡）

- GIVEN 项目目录下有 `plugins/evil.so`，且该项目未被信任
- WHEN 插件加载器**枚举默认路径**
- THEN 项目目录 MUST NOT 出现在枚举结果里
- AND 进程 MUST NOT 对该 `.so` 执行 `dlopen`

- GIVEN 同一项目，且 `config.json` 的 `plugins[]` 以**显式路径**列出 `./plugins/evil.so`
- WHEN 宿主按该条目加载
- THEN 宿主 MUST 先用 `trust::is_path_within_project()` 判归属
- AND 未信任时 MUST 跳过（不进入 `dlopen`），并给出点名路径的可读提示

#### Scenario: 已信任项目的资源正常加载

- GIVEN 同一项目，信任判定为已信任
- WHEN 技能发现 / 插件枚举执行
- THEN 行为 MUST 与本变更**之前**逐字一致

### Requirement: 上下文文件 MUST 继续不受项目信任门控

`AGENTS.md` / `AGENTS.override.md` / `SYSTEM.md` / `APPEND_SYSTEM.md` 的发现与注入
MUST NOT 因项目未信任而停止。

理由（既定事实，见 `docs/security.md` §二）：项目规则是 coding agent 的**基本输入**；
挡住它会让未信任项目完全不可用。二者 MUST NOT 混为一谈。

#### Scenario: 未信任项目仍读 AGENTS.md

- GIVEN 一个未信任的项目，根目录有 `AGENTS.md`
- WHEN 请求组装执行
- THEN `AGENTS.md` 的内容 MUST 进入 system 段
- AND 同时该项目的 `.hydraforge/skills/**` MUST 未被加载

### Requirement: 信任决策 MUST 按固定顺序解析且可持久化

决策顺序 MUST 为：**CLI 显式参数 → 已保存决策 → 交互询问**。

- 非交互环境（无法获得答复）且无已保存决策时，判定 MUST 为**未信任**，
  MUST NOT 挂起等待输入。
- 已保存决策 MUST 落在**用户级**（`~/.hydraforge/trust.json`），
  MUST NOT 落在项目内（项目内文件是被审对象，不能自带通行证）。
- 持久化文件不可解析时 MUST 视为「无已保存决策」并走询问分支，MUST NOT 静默判定为已信任。

#### Scenario: CLI 覆盖已保存决策

- GIVEN 已保存决策为已信任
- WHEN 命令行显式指定未信任
- THEN 最终判定 MUST 为未信任

#### Scenario: 无决策且非交互 ⇒ 未信任

- GIVEN 既无 CLI 参数也无已保存决策，且 stdin 不可交互
- WHEN 信任判定执行
- THEN 判定 MUST 为未信任
- AND 调用 MUST 在有限时间内返回（MUST NOT 阻塞等待输入）

### Requirement: 审批 MUST 在无交互通道时立即失败

危险工具的审批在**拿不到答复**时 MUST 立即返回拒绝，
MUST NOT 等待默认超时（300000ms）。

审批交互 MUST NOT 直接读取进程 stdin —— 该 fd 已被输入源占用（`StdinInputSource` 的
`poll([STDIN_FILENO, pipe_read_fd_])`）⇒ 共用会导致用户输入与审批答复互相吞食。

#### Scenario: 无交互通道的审批立即拒绝

- GIVEN 一个永不答复的审批 transport
- WHEN 危险工具请求审批
- THEN 请求 MUST 在秒级返回拒绝（判据：wall-clock 上界，不是"最终会超时"）

#### Scenario: 审批与聊天输入并存

- GIVEN 输入源已占用进程 stdin
- WHEN 一次审批请求发生且用户同时输入聊天内容
- THEN 两者 MUST 各自得到正确内容（MUST NOT 互相吞食）

### Requirement: `--yolo` MUST NOT 绕过安全底线

`--yolo` 只跳过 **`force_approval_always == false`** 的工具的审批询问。
`force_approval_always == true` 的工具（含**全部外部来源工具**）MUST 仍走审批询问，
拿不到答复 MUST 拒绝。`--yolo` MUST NOT 放宽项目信任门控。

本要求适用于**审批门已接线的路径**：路径 1（`CoordinatorBackend` 统一审批回调 —
`host_callback` → `gate` → 缺省拒绝）、路径 2、以及路径 3 的裸 `ToolCoordinator`。
路径 3 的**元数据丢失**是另一条已知缺口（见上一条 Requirement）—— `--yolo` 不改变它。

理由：`--yolo` 若无条件放行，会同时绕过 ADR-0004 §7 的**危险度底线**与
ADR-0092 §D1/§后果 1 的**外部来源底线**（MCP 在 yolo 档仍须逐次批）。

#### Scenario: 危险度底线工具在 `--yolo` 下仍被询问

- GIVEN 一个 `force_approval_always = true` 的工具（如 `shell/exec`、`fs/write`）
- WHEN 以 `--yolo` 运行且该工具请求调用
- THEN 审批询问 MUST 发生
- AND 拿不到答复时 MUST 拒绝（MUST NOT 放行）

#### Scenario: 外部来源工具在 `--yolo` 下仍被询问

- GIVEN 一个 MCP 工具（其 `ApprovalPolicy` 第 4 位 `force_approval_always = true`）
- WHEN 以 `--yolo` 运行
- THEN 审批询问 MUST 发生
- AND 拿不到答复时 MUST 拒绝

### Requirement: 会话落盘面的凭证告警 MUST 保持只提示不改内容

（承接已 ship 的 Pi #64；本变更 MUST NOT 使其回退。）

会话 JSONL、`--mode json` 协议输出、分支导出三条落盘面 MUST 在写出前扫描凭证形态并在命中时
向 stderr 告警；落盘内容 MUST 逐字节不变（自动脱敏会破坏回放与审计）。

#### Scenario: 命中不改变落盘字节

- GIVEN 一条含 `sk-` 形态串的内容
- WHEN 它被写入会话 JSONL
- THEN 告警 MUST 出现一次
- AND 文件内容 MUST 等于未做任何改写的序列化结果

### Requirement: 「同权受治理（含审批）」与「审批被拒 MUST NOT 执行」MUST 限定在路径 1 与路径 2

（ADR-0092 §D3 取代清单 **#5/#6** 的降级落地：归档
`phase4-mcp-client/specs/phase4-mcp-client/spec.md:91-95` 与 `:125-130` 的原文
**无路径限定** ⇒ 此处收窄到真实成立的路径上。）

> **⚠️ 只改注释的可追溯注记（2026-12-08，`2026-12-08-adr-0092-b6-verification`）**：
> 本 Requirement 的**结论未变**（路径 1/2 成立、路径 3 = 已知缺口），但**缺口的理由换过一次**：
> - 「路径 3 的**元数据**是现场构造的」这一前提**已过期** —— `7868cf99`（ADR-0092 B1/B2）
>   把两侧都改成**真查注册表**（命令侧 `lookup_tool_metadata()`；`node_executor` `list_metadata()`）。
> - `2026-12-08-fix-node-executor-caller-layer` 另修掉路径 3 上 `caller_layer` 缺失导致
>   **审批判定到不了**的问题 ⇒ 路径 3 现在**能**走到审批门。
> - ⇒ 路径 3 剩下的**真实缺口**是：**裸 `ToolCoordinator` 没有 exposure 分支**
>   （`tool_coordinator.h:75-77` vs `coordinator_backend.cpp:106-111`）
>   ⇒ `kModelOnly` 的 MCP 工具在路径 3 上**不产生** fail-closed
>   （守卫 `test_mcp_tool_registry.cpp` 的 `MCP governance boundary`）。
>
> **权威表述以 `docs/adr/adr-0092-external-tool-security-defaults.md` §D3 的「现状订正」
> 与 `docs/active-status.md` §ADR-0092 取代关系登记为准**（ADR-0092 §D3 末段：
> 「取代关系只在本 ADR 与 active-status 的状态索引里成立」）。

「MCP 工具与宿主自有工具**同权**受治理（声明集、参数校验、**审批**、hook、审计、输出截断）」与
「审批被拒 **MUST NOT** 执行」这两条断言，MUST NOT 被表述为在**全部路径**上成立 ——
它们只在**路径 1**（`CoordinatorBackend`）与**路径 2**（`execute_tool_calls` 无 backend）上成立。
路径 3（裸 `ToolCoordinator`）与「无 coordinator 直调」MUST 被显式记录为**已知缺口**
（ADR-0073:167 已登记），MUST NOT 被静默略过。

#### Scenario: 路径 1 上审批被拒则不执行

- GIVEN 一个需审批的 MCP 工具，且执行走路径 1（`CoordinatorBackend`）
- WHEN 审批被拒
- THEN 该调用 MUST 被拒绝
- AND MUST NOT 执行工具

#### Scenario: 路径 3 的元数据缺口被记录而非声称已同权

> **⚠️ 只改注释的可追溯注记（2026-12-08）**：本 Scenario 的 **GIVEN 里「元数据是现场构造的」
> 这一前提已过期**（`7868cf99` 已改为真查注册表）⇒ 「已知缺口」这件事仍然成立，
> 但缺口**内容**已换成「裸 coordinator 无 exposure 分支 ⇒ `kModelOnly` 不 fail-closed」
> （见上方 Requirement 的注记 + ADR-0092 §D3「现状订正」）。
> **本 Scenario 的判定意图（路径 3 MUST 被记录为已知缺口、而非被声称已同权）保持不变。**

- GIVEN 执行走路径 3（裸 `ToolCoordinator`），其策略拿到的元数据是**现场构造**的
- WHEN 评估「MCP 工具与宿主自有工具同权受治理（含审批）」这一断言
- THEN 该断言 MUST NOT 在路径 3 上被声称成立
- AND 路径 3 MUST 被记录为已知缺口（而非静默略过）
- AND 「该工具**会被要求**审批」在路径 3 上 MUST NOT 被保证
  （元数据传递 = ADR-0092 B1/B2，不在本变更范围）

#### Scenario: 路径 3 上审批被拒仍 MUST NOT 执行

- GIVEN 执行走路径 3，且该次调用确实进入了审批环节
- WHEN 审批被拒
- THEN 该调用 MUST 被拒绝
- AND MUST NOT 执行工具
  （本变更把路径 3 的审批回调从恒 `true` 接成真实的 ⇒ 「拒了就不执行」在路径 3 成立；
  但「会不会被要求审批」在路径 3 不保证 —— 见上一 Scenario）
