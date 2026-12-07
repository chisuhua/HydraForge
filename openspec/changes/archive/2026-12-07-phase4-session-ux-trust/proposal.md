# 提案 — Phase 4.3：会话 UX 与信任/权限（#60 / #61 / #64）

## Why

Phase 4.3 是 Pi 对齐路线图里**唯一被 D4 门禁挡住的批次**（roadmap §六：「D4 签批后才开工 4.3」，
审计 S3）。**D4 已于 2026-12-07 签批**（ADR-0092 ✅ Approved）⇒ 门禁解除，本 change 可以开工。

本条要解决的是**同一个根问题**在两处的表现：**「外部来源的东西被当成本地可信的东西执行」**。

### 1. 项目资源无信任门控（#60 / #61）

外部与项目内的可执行内容**今天全部无条件加载**：

| 对象 | 现状落点 | 风险 |
|---|---|---|
| 项目技能 `<work_dir>/.hydraforge/skills/*` | `request_assembly.cpp:238` `scan_skill_root(...)` | 仓库一 clone 就把技能注入模型 prompt |
| 项目 prompt 模板 `<work_dir>/.hydraforge/prompts/*` | 同文件 `:309` | 同上（模板可含任意指令） |
| 工作目录 `./plugins/` 的 `.so` | `plugin_loader.cpp:228` `paths.push_back("./plugins/")` | **直接 `dlopen` 进宿主进程**（`docs/security.md` §一：同进程同权限） |
| 用户级 `~/.hydraforge/{skills,prompts,plugins}` | 同上 | **不受**本 change 管控（用户自己的目录 = 已隐含信任） |

`manifest.h:49` 有一个 `trust_level` 字段，但它是**插件自述**（`untrusted|low|medium|high`）
—— 让被审对象自己声明可信度，等于没有门控。**没有任何"这个项目我信不信"的概念。**

### 2. 审批没有接到主路径（#64 的邻接面，也是 ADR-0092 的 B3/B4/B5）

ADR-0092 签批了"外部工具一律要人工批准"，但**落地面全在组 B（今天全不成立）**：

- **B3**：`examples/pdk_chat_demo/main.cpp:849-853` 的审批回调**恒 `true`** ⇒ 策略算出"该问"也没用；
  且 demo **没有 `--yolo` 开关**（全仓 `yolo` 只出现在字段赋值与测试里）。
- **B4**：审批不能裸读 stdin —— `main.cpp:781` 已注入 `StdinInputSource` 并
  `poll([STDIN_FILENO, pipe_read_fd_])`（`stdin_input_source.cpp:66-86`）⇒ 裸读会把聊天输入当审批答案吃掉。
- **B5**：无交互通道时必须**立即**失败，不能挂 5 分钟（默认超时 300000ms）。

### 3. #64 已落地，本 change 只需承接它的验收

凭证扫描（`src/common/utils/credential_scan.{h,cpp}`，commit `b87c4bd1`）已 ship：
会话 JSONL / `--mode json` / 导出面三处都在写出前告警、且**不改内容**。
本 change **不重做**，只在 spec 里把它钉成 Requirement（避免将来被当作"没做"）。

## What Changes

1. **项目信任判定（#60）**：引入 `ProjectTrust` 概念与一个**可读的判定入口**：
   - 判定输入 = 项目根（最近的含 `.git` 的目录，与 `docs/security.md` §二 的上下文文件发现同口径）；
   - 受控对象 = `<root>/.hydraforge/{skills,prompts}` 与 `<root>/plugins/`（`.so`）；
   - **未信任 ⇒ 不加载**（不是加载后警告）。加载器必须能在"扫描之前"拿到判定结果。
   - **`AGENTS.md` 族不受信任门控**（`docs/security.md` §二 已把这条写成既定事实：
     项目规则是 coding agent 的**基本输入**，挡住它会让未信任项目完全不可用）。
2. **信任决策顺序 + 持久化（#61）**：
   - 顺序：**CLI 显式参数 → 已保存的决策 → 交互询问**（非交互环境下"询问"= 默认**不信任**）；
   - 持久化落点：`~/.hydraforge/trust.json`（**用户级**，不是项目级 —— 否则 clone 下来的项目
     可以自带"请信任我"的文件）；
   - 记录内容 = `{ 项目绝对路径规范化后 → 决策 + 决策时间 }`；**不**记录任何项目自带的东西。
3. **审批接主路径（ADR-0092 B3/B4/B5）**：
   - 新增 `--yolo` CLI 开关（显式逃生口，默认关）；
   - 审批走**独立 interaction transport**（不裸读 stdin）；
   - 无交互通道 ⇒ **立即** fail-closed，不等超时。
4. **`docs/security.md` 收口**：把信任门控的**边界**写进该文件（它是安全事实的唯一真源）。

## Non-goals

- **不做** server 级 `trusted` 标记（ADR-0092 选项 D，理由 = 信任声明的传播模型未定）。
- **不做**项目级 `.hydraforge/mcp.json`（那是 **4.4**，依赖本 change 的信任判定）。
- **不改** `force_approval_always` 的语义（ADR-0092 已裁决：来源判据走 `meta.domain`）。
- **不改** MCP exposure 允许集合（维持 `model_only`/`hidden`，解除条件见 ADR-0092 §D2）。
- **不做**沙箱 / namespace / cgroup（`docs/security.md` §一 的既有边界不变）。
- **不重做** #64 凭证扫描（已 ship）。

## Acceptance

- [ ] **AC-1 未信任项目的技能不加载**：一个含 `<root>/.hydraforge/skills/x/SKILL.md` 的项目
      在**未信任**时，`discover_skills()` 返回结果里**不含**该技能；信任后**含**。
- [ ] **AC-2 未信任项目的插件不加载**：`./plugins/*.so` 在未信任时**不 `dlopen`**
      （判据：`PluginLoader` 的扫描路径列表里不含项目目录，或加载被拒且原因可读）。
- [ ] **AC-3 `AGENTS.md` 不受门控**：未信任项目下 `AGENTS.md` 仍然被读进 system 段
      —— 这是与 Pi 一致的**刻意例外**，必须有断言（否则将来有人"顺手"把它也挡了）。
- [ ] **AC-4 决策顺序可测**：`CLI > 已存决策 > 询问` 三条路径各有一条用例；
      非交互 + 无已存决策 ⇒ **判定为不信任**（不是挂起等输入）。
- [ ] **AC-5 持久化落点是用户级**：`~/.hydraforge/trust.json`；测试必须用 hermetic HOME
      （否则会写进真实 `$HOME`，本仓已有 `setup_hermetic_home()` 先例）。
- [ ] **AC-6 `--yolo` 存在且默认关**：`--help` 可见；不带该 flag 时危险工具走审批。
- [ ] **AC-7 审批不裸读 stdin**：审批 transport 与 `StdinInputSource` 不争 `STDIN_FILENO`
      （判据：注入的 transport 是独立对象；有一条用例证明两者可同时工作）。
- [ ] **AC-8 无交互通道立即失败**：给一个"永不答复"的 transport ⇒ 审批路径在**秒级**返回拒绝，
      **不是** 300s 超时。判据用 wall-clock 上界（如 < 2s），并记录实测值。
- [ ] **AC-9 #64 不回退**：凭证扫描三条落点（会话 JSONL / `--mode json` / 导出）仍绿，
      且**落盘内容逐字节不变**。
- [ ] **AC-10 ADR-0092 的 6 项取代义务 + 1 项登记落地**（见 design §D6 清单）：
      含 spec delta 写成 `## ADDED`（**不是** `## MODIFIED`，本仓无生效 spec 基线）。

## Capabilities

- 项目可被"信任 / 不信任"，**未信任的项目资源不执行** —— 这是 coding agent 接入外部仓库的前提。
- 危险工具在交互与非交互环境下都有确定的行为（问 / 拒 / `--yolo`），不再"恒放行"。
- 安全边界可声明：信任管什么、不管什么（`AGENTS.md` 例外）都有断言钉住。

## Impact

- **改动面**：`pdk/chat_session/src/request_assembly.cpp`（发现层加判定）、
  `src/modules/plugin/plugin_loader.cpp`（路径过滤）、新增 `src/common/trust/`（判定 + 持久化）、
  `examples/pdk_chat_demo/{main.cpp,cli_args_parser.cpp,cli_options.h}`（`--yolo` + 审批接线）、
  `docs/security.md`（边界声明）。
- **兼容性**：**行为变更**（**范围：生产入口（demo）**）—— 项目级资源从"无条件加载"
  变为"默认不加载"。需要发布说明；`--trust` / 已存决策是逃生口。
  ⚠️ **库侧默认值是 `true`**（`AgentConfig::include_project_scope`）⇒ **既有嵌入方行为不变**；
  门控由宿主显式接线。默认取 `true` 而非 `false` 是刻意的：改成 `false` 会让嵌入方升级后
  「资源静默消失」。⇒ 本条的"默认不加载"说的是**接线后的生产入口**，不是库的默认值。
  ⚠️ **这是有意的破窗**：默认信任 = 门控不存在。
- **估时**：4 天（#60 1.5d / #61 1d / 审批接线 1d / 文档与守卫 0.5d）。
- **风险**：现有 demo 与测试大量依赖"项目资源自动加载" ⇒ 需先摸清影响面
  （`grep -rn "\.hydraforge" tests/` 与 `examples/*/tests`），否则会大面积红。
