# 安全模型（现状声明）

> **定位**：本文件只写**当前实现的事实与边界**，不写目标态。
> 目标态与决策依据见 `docs/adr/`（尤其是 ADR-0004 工具安全模型、ADR-0073 校验、ADR-0075 执行环境）。
> **维护**：任何改变下列任一条事实的改动 MUST 同步本文件。

---

## 一、无内置沙箱

HydraForge **不提供内置沙箱**。工具执行的安全性依赖下列**已有**设施的组合：

| 设施 | 作用 | 落点 |
|------|------|------|
| `ToolRegistry` 元数据（layer / category / 注解） | 暴露度分层与审批门控的输入 | `src/common/policy/execution_policy.h` |
| `ToolExposurePolicy` | hidden / model_only / deferred / direct 四档暴露度 | `include/agenticdsl/contract/tool_exposure_policy.h` |
| `ToolApprovalGate` | 本地执行回路（未注入 tool backend）对 `model_only` 工具的审批门；**未注入 ⇒ 默认拒绝**。注入 backend 后审批归 backend 审批链（`host_callback` → gate → 默认拒绝），`exposure` 不承担审批语义（ADR-0092 §D2） | `include/agenticdsl/contract/tool_approval.h` |
| JSON Schema 校验 | 工具参数在进入执行前校验 + 宽松强制转换 | `src/common/tools/tool_schema_validator.cpp` |
| `PathPolicy` / `ShellGuard` | 文件路径与 shell 命令的白名单约束 | `src/common/policy/` |
| `SkillInterpreter` | **子进程**隔离（posix_spawn + IPC） | `src/modules/skill_interpreter/` |

⚠️ **`SkillInterpreter` 是「进程隔离」，不是「沙箱」**：它有 **syscall 级 seccomp BPF 白名单**
（`src/modules/skill_interpreter/skill_child_main.cpp:329-418` `apply_seccomp_filter()`，
约 25-30 个 syscall 白名单 + 默认 `KILL`，`:654-658` 无条件加载；父进程侧
`skill_interpreter.cpp:274,291` 用 `posix_spawn --skill-child` 拉起），
但**没有** namespace / cgroup / 资源限额隔离 ⇒ 仍**不能**当作「沙箱」来声明。
⚠️ **2026-12-03 事实订正**：本句此前写「它没有 seccomp / namespace / cgroup 限制」——
**seccomp 部分与实现相反**（BPF 白名单确实存在），已改为上文的准确表述。

### 扩展与插件：**同进程、同权限**（无隔离）

`.so` 插件经 `dlopen(RTLD_NOW | RTLD_LOCAL)` 直接加载进宿主进程
（`src/modules/plugin/`），其注册的工具 handler、hook、扩展回调
（`IExtensionRegistry` / `IToolHookRegistry`）**全部在宿主进程内执行**
⇒ 与宿主**同一进程、同一 UID、同一套文件/网络/环境变量权限**。
加载路径上**没有** `fork` / `posix_spawn` / namespace / seccomp / cgroup 任何一项包裹
（实测 `src/modules/plugin/` 里这些调用**零命中**）。

**因此必须知道**：

- **一个恶意或有缺陷的扩展 = 宿主全权**。它能读写宿主可访问的任何文件、发起任意网络请求、
  读取进程内所有敏感环境变量与内存（含 API key）。
- **manifest 校验不是隔离**。加载前的 `ManifestValidator` 只做**准入检查**
  （`src/modules/plugin/` 的 "Reject before dlopen"），能挡住**声明不合规**的插件，
  挡不住**声明合规但行为恶意**的插件。不要把「过了校验」读成「被沙箱约束」。
- **`dlclose` 有既有风险面**：扩展 handler 是 `.so` 内的可调用体 ⇒ 宿主在 `dlclose` 后仍持有
  并调用它们即 use-after-free。本仓在 `g_cancellation_registry` 上真踩过一次
  **链接层双析构**（STATIC 库的同一份 `.o` 被链进可执行文件与 `.so` ⇒ 两个静态析构器；
  宿主 `--export-dynamic` 触发 ELF 符号插入 ⇒ `dlclose` 与 atexit 各析构一次 ⇒ heap-use-after-free。
  修复 = 全局改非拥有裸指针 ⇒ 平凡可析构 ⇒ 该类双析构**结构上不可能**；
  见 `openspec/changes/archive/2026-12-03-fix-cancellation-registry-double-destruction/`
  与 `pdk/chat_session/include/agenticdsl/pdk/cancellation_globals.h:21-24`）。
  因此 hook / extension registry MUST 由**宿主**拥有并先于 loader 析构（ADR-0069 §8.1）。

**MCP server 的位置**（Phase 4.1 新增，别与上面混淆）：MCP server 本体是**独立进程或远端服务**，
不在宿主进程内 ⇒ 它的代码越权不影响宿主。**但**它的客户端 handler 仍在宿主进程里，
且 **server 返回的内容会作为工具结果进入模型上下文** ⇒ 属于**不可信外部输入**，
信任级别等同 `AGENTS.md`（见 §二）：MUST NOT 因为 server「说了可以」就放行审批或放宽暴露度。
工具注解按此原则**只用于收紧、不用于放松**（`src/common/mcp/mcp_registry.cpp` 的 D4.4 落地：
缺失 `destructiveHint` / `openWorldHint` 一律按 `true`，注解类型不符也按「没给」处理）。
⚠️ **谁能定义 server 是另一道门**（Pi 4.4）：**项目级** `.hydraforge/mcp.json` 只在
**项目被信任**时加载 ⇒ 信任一个项目 = 允许它定义以宿主权限运行的外部 server（见 §四）。

**想要真正的隔离**：当前实现**不提供**。可选路径是把高危扩展改造成
`SkillInterpreter` 式的子进程（有 seccomp 白名单，仍无 namespace/cgroup），
或部署级用容器 / VM 包住整个宿主（见 ADR-0075 的执行环境后端）。

---

## 二、上下文文件**不受**项目信任门控（Pi #62）

### 事实

请求组装会读取工作目录及其祖先链（上界 = 最近的含 `.git` 的目录）的上下文文件，
并把它们注入 **system 段**：

| 文件 | 作用 |
|------|------|
| `AGENTS.override.md` / `AGENTS.md` / `AGENTS.MD` / `CLAUDE.md` | 项目规则（每目录取首个） |
| `SYSTEM.md` | 替换 `preamble` 段 |
| `APPEND_SYSTEM.md` | 追加到 system 段末尾 |

代码落点：`pdk/chat_session/src/request_assembly.cpp`（`discover_context_files` / `assemble_chat_system_prompt`）。

### 为什么不受门控

与 Pi 保持一致：项目规则是 coding agent 的**基本输入**，把它放到信任门控之后会让
「未信任项目」完全失去工作能力（模型不知道任何项目约定）。**项目信任门控已于 2026-12-07 落地**
（见 §四）⇒ 本条是**门控里的刻意例外**，不是"暂时没有门控"的巧合。

### 风险边界（必须知道）

- **`AGENTS.md` 是不可信输入**：它来自磁盘，可能包含诱导模型执行危险动作的内容（prompt injection）。
  它的内容与用户输入享有**同等**的信任级别 —— 不因为它在 system 段就更高。
- **因此**：工具侧的审批门控与暴露度策略**不能**因为「AGENTS.md 说可以」而放行。
  审批是**执行期**的硬约束，不受任何 prompt 内容影响。
- **门控落地后的现状**（2026-12-07）：项目信任门控**只挡**项目内的可执行资源
  （`.hydraforge/{skills,prompts}` 与 `plugins/*.so`），**不挡**上下文文件 —— 见 §四。
  二者不可混为一谈：**规则是输入，代码是执行**。

### 关闭方式

- 库侧：`AgentConfig::load_context_files = false`（**默认即为 false**，库不会在嵌入方不知情时读文件）。
- 命令行：`--no-context-files`（CLI 侧默认开启）。
- 祖先链上界固定在 `.git` 所在目录，避免读到 `$HOME` 下与项目无关的 `AGENTS.md`。

---

## 三、凭证

- API key 只从环境变量读取（`DEEPSEEK_API_KEY` / `MINIMAX_API_KEY` / `DASHSCOPE_API_KEY`）。
- **key 不写入日志、不写入事件 payload**（ADR-0068 §3.1）；事件里只出现环境变量名。
- 真实 LLM 测试的 skip 语义见 `tests/test_helpers/real_llm_env.h`。

### 落盘面的凭证**告警**（不是脱敏）

会话内容会写到两个可以分享出去的落盘面：**会话 JSONL**（`<persist_dir>/<id>.jsonl`）
与 **`--mode json` 的协议输出**。两者在写出前都会扫一遍凭证形态
（`src/common/utils/credential_scan.{h,cpp}`），命中就向 **stderr** 报一次。

**必须知道的边界**（别把它读成「有 DLP 了」）：

- **只告警，不改内容**：落盘字节与协议行**逐字节不变**。自动脱敏会让会话无法回放、
  也会破坏事后审计 —— 真脱敏属于导出工具的事，不是存储层的事。
- **覆盖形态有限**：`sk-` 前缀 key（含 Anthropic `sk-ant-`）/ GitHub token（`ghp_` 等）/
  AWS access key id（`AKIA` + 16 位）/ Slack token（`xox?-`）/ PEM 私钥块头。
  **Bearer 头、口令、自研格式不在覆盖内** —— 扫描器不猜。
- **告警不回显凭证本体**：只报种类 + 偏移 + 位置（否则告警日志自己就成了泄漏面）。
- **不阻断**：命中不影响退出码，也不拦截写入。
- **同类去重按 (种类, 位置)**：同一文件同类只报一次（不逐行刷屏），但导出到**新文件**
  （`export_branch_from`，即 `/fork` `/clone` 的落盘路径）会重新报一次 —— 导出正是分享面。

---

## 四、项目信任门控（Pi 4.3 / #60 #61）

### 受控对象（**四类**）

项目里的**可执行内容**默认**不加载**。判定入口 = `src/common/trust/project_trust.{h,cpp}`。

| 对象 | 加载路径 | 门控开关 |
|------|----------|----------|
| `<project_root>/.hydraforge/skills/**` | `pdk/chat_session/src/request_assembly.cpp` 的 `discover_skills` | `SkillDiscoveryOptions::include_project_scope` |
| `<project_root>/.hydraforge/prompts/**` | 同文件 `discover_prompt_templates` | `PromptTemplateOptions::include_project_scope` |
| `<project_root>/plugins/*.so` | ① 自动发现：`plugin_loader.cpp` 的 `get_search_paths()`；② 宿主显式路径：如 demo 的 `config.json` `plugins[]` → `load_so()` | ① `PluginLoader::set_include_project_scope(bool)`（只影响自动发现）；② 宿主调用 `trust::is_path_within_project()` 自行跳过 |
| `<project_root>/.hydraforge/mcp.json` | `src/common/mcp/mcp_config.cpp` 的 `load_project_mcp_config_file`（**4.4**） | **信任决策本身**（宿主的 `project_trusted`）：未信任 ⇒ **不加载，且不解析** |

`project_root` = 自工作目录向上**最近**含 `.git` 的目录 —— 与 §二 的上下文文件发现
**同一口径**（不引入第二套"项目根"定义）。

**不受门控**（同样是事实，不是放行）：

- **用户级** `~/.hydraforge/{skills,prompts,plugins}` —— 用户自己的目录 = 已隐含信任；
- **系统 / 全局插件目录**（`PluginLoader` 的其余搜索路径）；
- **宿主 / 插件注入的追加资源目录**（`extra_roots`，Pi #56）—— 那是**宿主自己的**决定，
  不来自被审项目；
- **上下文文件**（`AGENTS.md` 族 / `SYSTEM.md` / `APPEND_SYSTEM.md`）—— §二的**刻意例外**。

### 决策顺序与落点

顺序：**CLI 显式 → 已存决策 → 交互询问**；**非交互（拿不到答复）⇒ 不信任**，
MUST NOT 挂起等待输入。

持久化落点 = **用户级** `$HOME/.hydraforge/trust.json`：

```json
{ "version": 1,
  "projects": { "<项目根的规范化绝对路径>": { "decision": "trusted", "at": "<ISO-8601 UTC>" } } }
```

读取侧只认 `decision`（**忽略** `at`）⇒ 旧文件（无 `at`）仍可读。

**为什么必须是用户级**：落点若在项目内（`<root>/.hydraforge/trust.json`、`.git/` 内、
或任何随仓库分发的文件），则 `git clone` 下来的仓库**自带通行证** ——
被审对象决定自己是否可信 ⇒ 门控等于不存在。用户级文件不在被审对象的控制范围内。

**失败即不信任**：以下三种情况**同等**按「无已存决策」处理，**不静默信任** ——
① 找不到项目根（工作目录向上无 `.git`）；② `trust.json` 损坏 / 结构不对；
③ `decision` 字面量未知。

### 默认值与逃生口

| 面 | 怎么改 | 边界 |
|---|---|---|
| 库侧 | `AgentConfig::include_project_scope`（**默认 `true`** = 既有行为） | 门控由宿主显式接线；**不是**"库悄悄改默认值" |
| 配置文件 | `config.json` 的 `agent.include_project_scope`（**库侧**配置解析读取，`chat_session.cpp:157`，缺省 `true`） | ⚠️ **不是信任来源** —— 项目内的配置文件是被审对象；它只提供「宿主显式**关闭**项目级发现」的通道。**生产入口（demo）用信任判定无条件覆写该值** ⇒ demo 里这个键**完全无效** |
| 命令行 | `--trust trusted` / `--trust untrusted` | 显式覆盖；**非法字面量 fail-fast**（退出码 1），不静默当成"没给" |

### 项目级 MCP 配置（Pi 4.4 / #42 的项目级部分）

| 面 | 事实 |
|---|---|
| 路径 | `<项目根>/.hydraforge/mcp.json`（`project_root` 口径与上表同源） |
| 门控 | **信任决策本身**（§四上文那一次）：未信任 ⇒ **不加载**，且**不解析** |
| 合并 | 全局 `~/.hydraforge/mcp.json` + 项目级：**同名 server 由项目级整条覆盖**；异名并集 |
| 相对路径 | 项目级里的相对 `command` / `cwd` 按**项目根**解析；**全局配置语义不变** |

**威胁模型**（ADR-0092 §归因订正：项目级配置的信任边界 = "**谁能写这份配置**"，
与"server 是否可信"不是同一个问题）：

- **信任一个项目 ⇒ 允许它定义的 MCP server 以宿主权限运行**（stdio = `posix_spawn`
  起一个任意程序；http = 宿主向该端点发请求，并把返回内容当工具结果）。
  这与 §一 的「扩展与插件同进程同权限」是**同一量级**的授权 ⇒ **信任不是"小权限"**。
- **未信任 ⇒ 该文件被忽略并告警**（点名路径）；**不是**"加载但过滤字段"，
  也**不是**静默跳过 —— 静默会让用户以为自己的 server 生效了。
- 项目级配置与用户级配置**共享同一套字段约束**（`exposure` 只允许 `model_only` / `hidden`，
  同一解析器）⇒ 项目配置**写不出**用户配置写不出的字段。
- 项目级配置损坏 ⇒ **只降级项目级**（全局配置照常生效），并给出可读告警。

> ⚠️ **边界（必须知道）**：**用户级** `~/.hydraforge/mcp.json` **不受**项目信任门控
> （与"用户级 skills/prompts/plugins 不受门控"同一条理）⇒ 用户的全局配置可以指向
> **项目内**的可执行文件（`command: "./my-server"`），那个程序照样会以宿主权限运行。
> 这是**用户自己写的配置**，不是项目塞进来的 ⇒ 门控管的是"**项目能不能引入新的 server**"，
> 不是"项目里的程序一律不许跑"。要连这一类也管住，需要的是**配置来源级**的门控
> （本仓未提供，登记为边界）。

> ⚠️ **凭证面（4.4 新引入）**：**项目级** `.hydraforge/mcp.json` 位于**仓库内**
> ⇒ 它里面的 `headers`（如 `Authorization: Bearer …`）与 `env` 会**随 clone / 提交分发**。
> ⇒ **不要把凭证写进项目级配置**。需要密钥的 server 请：① 用**用户级**配置（不在仓库里），
> 或 ② 让 server 自己从环境变量读（stdio server **继承宿主环境**，`env` 里的同名键才覆盖它
> —— 见 `src/common/mcp/mcp_stdio_transport.cpp` 的 envp 构造）。
> ⚠️ 项目级配置**不**支持 `${VAR}` 插值 ⇒ 写进 `headers` 的字面量就是明文凭证。

### 审批：无交互通道 ⇒ 立即拒绝（不是"等 5 分钟"）

危险工具的审批走**独立 transport**（demo 用 `/dev/tty`），**不裸读进程 stdin**
—— 该 fd 已被 `StdinInputSource` 占用（`poll([STDIN_FILENO, pipe_read_fd_])`），
共用会让用户聊天输入与审批答复互相吞食。

**拿不到答复 ⇒ 立即拒绝**（`src/common/policy/approval_transport.{h,cpp}`：
`ask` 返回 `nullopt` ⇒ 拒绝）。翻译层**自己不 sleep、不等待** —— 它把 `timeout_ms`
**下传**给 transport 当**等待上界**（demo 的 `/dev/tty` 用 `poll(2)` 封顶），
超时按 `nullopt` 处理。判据是"该 transport 能否拿到答复"，不是"等够时间"
⇒ **headless（`--print` / 管道 / CI）下需审批的工具会被拒**，这是**预期行为**。

逃生口 = `--yolo`（**默认关**）：**只**放行**没有安全底线**的工具（`force_approval_always == false`）。

⚠️ **`--yolo` 不绕过两条底线**（ADR-0092 §D1 / §后果 1）——
**仅限审批门已接线的路径**（路径 1 的统一审批回调（`host_callback` → `gate` → 缺省拒绝）、路径 2、路径 3 的裸
`ToolCoordinator`；路径 3 的**元数据/路径限定**是 ADR-0092 §D3 的已知缺口）：
- **危险度底线**（ADR-0004 §7）：`shell/exec`、`fs/write` 等 `force_approval_always = true`
  的工具，开了 `--yolo` **仍然要问**；
- **外部来源底线**：MCP 工具的 `ApprovalPolicy` 第 4 位（`force_approval_always`）恒 `true`
  ⇒ **`--yolo` 下也要逐次批**（ADR-0092 明文：「逃生口只有『不用 MCP』或『配 server 白名单』」）。
  未来若要放开外部工具，ADR-0092 §D5 指定的开关名是 `--approve-mcp`，**不是** `--yolo`。

⚠️ **`--yolo` 在 demo 的默认工具集上"无可观测作用面"**（2026-12-08，结论按工具**元数据分类**推出，
不是由 e2e 覆盖那四个工具本身）：

`config.json` 的 `agent.tools` 白名单是 `fs/read` / `fs/write` / `shell/exec` / `code_review/run`：
- `fs/write` / `shell/exec`：**带底线**（`force_approval_always = true`）⇒ 开了 `--yolo` 仍要问；
- `fs/read`：ReadOnly（两审批标志皆 false）⇒ 从不询问；
- `code_review/run`：**工具名**，全仓无生产注册点（它只是 `skills/code-review/SKILL.md` 的
  `activation_events` 与 `skill_interpreter.h` 的 `allowed_tools` 里的名字）⇒ 不在 `ToolRegistry`
  ⇒ 打开 turn loop 时 harness 的 strict 预检会直接报 `ToolNotRegistered`。

⇒ **在默认配置（turn loop 关闭）下，开不开 `--yolo` 的行为完全一致**（要问的仍然要问）。

`--yolo` 的**作用面**只在「`requires_approval_in_agent = true` 且 `force_approval_always = false`」
的工具上可见：这类工具在 `--yolo` 下**跳过询问直接放行**。它们**不在**白名单里
（活反例：`budget/alerts` —— `pdk/budget_agent/src/pdk_entry.cpp`，以及 `loop/*` 系列 6 个），
但 ⚠️ **它们确实在宿主注册表里**：demo **不消费** `plugins[].lifecycle`（只解析、无读取方）⇒
插件一律 eager 加载。⇒ 一旦打开 turn loop，这些工具**可以按名调用**（白名单只约束
**声明集**，不约束**按名执行**；`kDirect` 且已注册 ⇒ `tool_call_executor` 不会拒），
那时 `--yolo` 就有可观测作用了。

⇒ **不要指望 `--yolo` 在当前默认配置下"解锁"任何东西**；它的价值在于「把无底线工具加进
白名单 / 按名调用时不再逐次打断」。下面那 5 行矩阵由

```
ctest --test-dir build-test/examples/pdk_chat_demo/tests -R test_yolo_turn_loop_e2e
```

固定（底线 × yolo 关/开、无底线 × yolo 关/开、ReadOnly）。它用的是**合成探针工具**
（按类别构造元数据），断言的是**被问次数**与**工具是否真执行**——不是对白名单里那四个
工具本身的覆盖。

> ⚠️ **审批 ≠ 信任**：两者是**两道独立的门**。信任决定"项目里的代码能不能进进程"；
> 审批决定"某个具体工具调用要不要人点头"。`--yolo` 只放开后者，**不放宽前者**。
> 事实依据见 ADR-0092 §D1/D4 与本仓 `docs/specs/tool-exposure-and-annotations.md`。
