# Design — Phase 4.4：项目级 MCP 配置

判据来源：roadmap §六 4.4（三条验收）+ ADR-0092 §归因订正（项目级配置的信任边界 = "**谁能写这份配置**"）
+ `archive/2026-12-07-phase4-session-ux-trust/design.md` D2/D3/D4（信任判定的既有语义）。

## D1 分层：core 提供机制，宿主提供权限边界

| 层 | 负责 | 不负责 |
|---|---|---|
| `src/common/mcp/mcp_config.*` | 找项目级路径 / 解析 / 相对路径归一 / 合并 | **不读 `trust.json`、不做信任决策** |
| `examples/pdk_chat_demo/main.cpp`（宿主） | 4.3 已算出的信任决策 ⇒ 决定「加载不加载」 | 不自己实现信任判定 |

**为什么**：信任决策是**宿主的权限边界**（ADR-0092 §归因订正：项目级配置的信任边界谈的是"谁能写这份配置"）。
把它塞进 core 会让「加载配置」这件事**自带授权**——任何调用方（哪怕没有信任概念的宿主）都能加载项目配置。
⇒ core 的 API 形状必须让"信任"成为**调用方必须显式提供的选择**，而不是 core 内部的默认值。

## D2 合并规则（作者裁决 2026-12-08）

**同名 server ⇒ 项目级整条覆盖；异名 ⇒ 并集。**

- **整条替换，不是字段级 merge**：`{command, args, env, cwd, url, headers, timeout, exposure, enabled}`
  整条取项目级的值；项目级没写的字段**不继承**全局的（否则语义变成"半继承"，不可测也不可解释）。
- **顺序**：输出按 server **名字典序**（与 4.1 的「解析顺序 = 键的字典序」同口径 ⇒ 确定性可复现）。
- **工具名不变**：项目级 server 的工具名仍是 `mcp__<server>__<tool>` ⇒ 覆盖**不改变**模型可见的工具名。
- **为什么允许项目覆盖用户级**：在**信任模型**下这不是新的能力 —— 信任一个项目已经等价于
  允许该项目提供以宿主权限运行的代码（stdio MCP server = spawn 任意进程，
  与 `docs/security.md` §一「扩展与插件同进程同权限」同级）。
  ⇒ 覆盖带来的**安全增量 = 0**；换来的是"项目里写一份就能带走"的可用性。
- **备选与为什么否掉**：
  - *同名可读拒绝*：最保守，但用户想用项目配置却因与全局同名被拒 ⇒ 体验差，且仍要定义"谁生效"。
  - *命名空间隔离*（项目名加前缀）：零冲突，但**破坏 4.1 已 ship 的工具名契约**（工具名是公开面）。
- **覆盖 MUST 可见**（critic SHOULD_FIX 1）：合并 MUST 报告**哪些 base server 被 overlay 整条取代**
  ⇒ 宿主对每个被取代的名字打一行可读诊断。
  **为什么必须**：项目级一条 `"enabled": false` 就能让用户全局配的 server **静默消失**；
  而「用户级被项目级顶掉了」与「用户级本来就没配」在输出上无法区分 ⇒ 违反本仓反复援引的
  「以为生效」与「实际没生效」必须可区分。

## D3 相对路径基准（作者裁决 2026-12-08）

**项目级配置里的相对路径按项目根解析**；全局配置维持现状（相对进程 cwd）。

| 字段 | 规则 |
|---|---|
| `command` | 含 `/` 且非绝对 ⇒ `<project_root>/<command>`（lexical_normal）；**裸名**（不含 `/`）原样不动 |
| `cwd`（stdio） | 缺省 ⇒ `<project_root>`；相对 ⇒ `<project_root>/<cwd>`；绝对 ⇒ 原样 |
| `url` / `headers`（http） | 与路径无关 ⇒ 不涉及 |

- **为什么项目级 `cwd` 缺省 = 项目根**（而不是沿用宿主 cwd）：项目级 server 是"这个项目的工具" ⇒
  默认在项目根里跑才自包含；沿用宿主 cwd 会让"换个目录启动就行为不同"。
- **裸命令名原样不动**：`posix_spawn`（非 `posix_spawnp`）**不查 PATH**
  ⇒ 裸名必然失败。**不静默改写**（改成 `<root>/<name>` 会让"以为生效"与"实际没生效"再次不一致）
  ⇒ 失败仍由 spawn 报出可读原因。
  ⚠️ 附带发现（4.1 的头注释示例 `"command": "npx"` 与实际行为不符）⇒ **登记不修**，本 change 不夹带。
- **归一发生在加载期**（解析后立刻归一进 `McpConfig`）⇒ **transport 层零改动**。

⚠️ **相对 `command` 的解析基准在全局与项目级之间不同**（**实测复核**，2026-12-08）：
glibc 的 `posix_spawn` 先执行 file actions（`addchdir_np`）**再** `execve`
⇒ **全局**配置的相对 `command` 由 **execve 按 chdir 之后的 cwd** 解析（= `cwd` 或宿主 cwd）；
而**项目级**的相对 `command` 在加载期就被归一成**绝对**路径（锚定项目根）⇒ **与 `cwd` 无关**。

复核探针（`/tmp/opencode/spawnprobe/probe.c`）：`addchdir_np("<root>/sub")` + `path="bin/srv"`
⇒ 子进程实际执行的是 `<root>/sub/bin/srv` ⇒ **相对 path 按 chdir 后的 cwd 解析**（已证实）。

⇒ 后果（**必须让用户知道**）：同一段 JSON（`{"command":"bin/srv","cwd":"sub"}`）从全局搬到项目级
会指向**不同的可执行文件**（全局 `<宿主cwd>/sub/bin/srv` vs 项目级 `<root>/bin/srv`），**且没有告警**。
本批**不**为此加诊断（超出 scope），但口径 MUST 写进 spec 与 CLI 指南（critic SHOULD_FIX 2）。

## D4 未信任 ⇒ 不加载 + 告警（且**不解析**）

- 项目级文件**存在**但项目未被信任 ⇒ 打印 WARN（含路径与"已忽略"）⇒ **不解析**该文件。
  **为什么不解析**：一个未信任项目提供的文件**没有资格产生错误信息**（否则它可以用一个坏 JSON
  刷你的 stderr）；而且"未信任 ⇒ 不加载"是**权限决定**，不是"加载失败"。
- **无项目根**（无 `.git`）⇒ 无项目级配置可谈 ⇒ **零影响、不告警**。
- **全局配置完全不受影响**（它是用户自己的文件，与项目信任无关）。

## D5 项目配置损坏 ⇒ 只降级项目级

项目级 JSON 非法 / 字段越界 ⇒ `ok=false` + 可读原因 ⇒ 宿主告警 + **全局配置照常加载**。
与 4.1 的失败语义同源（「不静默忽略」），但**降级粒度是"项目级这一层"**，不是"整个 MCP 装配"。

## D6 复用同一次信任决策（不二次询问）

4.3 在 `main.cpp` 的**早期**已经算过一次信任决策（`resolve_project_trust`），MCP 装配在**其后**。
⇒ 宿主把该决策结果（`project_trusted`）带到 MCP 装配段。

- **为什么不能重跑一次**：重跑 ⇒ 用户被问**两次**（同一问题问两遍）+ 可能落盘两次
  ⇒ 与 4.3 的「一次启动至多一次询问 / 一次落盘」冲突（`docs/guides/chat-agent-cli.md` 陷阱 #7）。
- **为什么不用 `config.agent.include_project_scope` 当信号**：它是**资源发现范围**的开关，
  语义不是"项目被信任"（宿主可独立设置它）⇒ 语义混用会让两个开关悄悄耦合。
  ⇒ 宿主另持一个显式的 `project_trusted` 布尔。

## D7 威胁模型（写进 `docs/security.md` §四）

- **信任项目 = 允许该项目的 MCP server 以宿主权限运行**（stdio = spawn 任意进程）。
- **未信任项目 = 其 `.hydraforge/mcp.json` 被忽略 + 告警**（不是"加载但过滤"）。
- 项目级配置与用户级配置**共享同一套字段约束**（`exposure` 只允许 `model_only` / `hidden`，
  同一解析器 ⇒ 自动一致）⇒ **不出现"项目配置能写用户配置写不了的字段"**。

## D8 API 形态（`src/common/mcp/mcp_config.h` 新增三个函数）

```cpp
/// 项目级配置路径：`<project_root>/.hydraforge/mcp.json`。
std::string project_mcp_config_path(const std::filesystem::path& project_root);

/// 加载项目级配置：路径 = `<project_root>/.hydraforge/mcp.json`，
/// 且**相对路径按 project_root 归一**（D3）。文件不存在 ⇒ ok=true + file_exists=false。
McpConfigLoadResult load_project_mcp_config_file(const std::filesystem::path& project_root);

/// 合并全局 + 项目级：同名 ⇒ overlay 整条覆盖 base；异名 ⇒ 并集；输出按 server 名字典序。
McpConfig merge_mcp_configs(const McpConfig& base, const McpConfig& overlay);
```

- **不新增 PDK contract 头**：`mcp_config.h` 不在 `PDK_CONTRACT_DEPS`（17 头）⇒ **不触发双仓同步**。
- `merge_mcp_configs` 是**纯函数**（无 IO、无全局状态）⇒ 单测直测，不需要起进程。

## D9 风险与边界

| 风险 | 处置 |
|---|---|
| 项目配置里的 server 名字与全局撞名 ⇒ 工具名冲突 | D2 覆盖 ⇒ 最终每个 server 名唯一 ⇒ 工具名不冲突（4.1 的命名器输入即 server 名） |
| 项目配置里 `command` 指向项目内的脚本 ⇒ 攻击面 | 信任模型已含"项目可提供以宿主权限运行的代码" ⇒ 不新增面；但**未信任时连文件都不解析**（D4） |
| 项目根定义漂移（4.3 一套、4.4 另一套） | **必须**复用 `trust::find_project_root`（唯一真源）⇒ 单测里直接用它取根，不另写探测逻辑 |
| 全局配置行为变化 | **零**：全局走原 `load_mcp_config_file`（不归一、不合并语义变更）⇒ AC-8 用 4.1 的 8 binary + 全量 ctest 兜 |

## D10 明确不做

- 不做 `/mcp` 命令（K 组 #72）；不做 server 级 `trusted` 标记（ADR-0092 §D ⏸）；
- 不改 MCP 协议与 transport；不改工具命名；不造导出面；
- 不夹带 ADR-0092 组 B 的 B1/B2（另立项）。
