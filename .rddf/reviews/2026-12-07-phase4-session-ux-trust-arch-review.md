# 架构审稿报告 — `2026-12-07-phase4-session-ux-trust`（Pi 对齐 Phase 4.3）

> **审稿者**：critic（只读 subagent）｜**轮次**：第 1 轮 REJECT → 第 2 轮 **APPROVE**（/ 上限 2）｜**日期**：2026-12-08
> **profile**：`plan, build`｜**范围**：第 1 轮 `33f1bb8f^..590c3a51`；第 2 轮只验 B1/B2 闭合（`40d7ba6d`）
> **本文件由 builder 从 critic 输出誊写**（审查者一律只读，不改文件）。

---

## 一、结论

**REJECT**　`mergeable: no`　`scope_exceeded: false`

**focus 三问直答**（critic 原文）：

1. **fail-closed 是否真**：skills/prompts 是（门控在扫描前）；审批的 nullopt/空 ask 是（结构性）；
   **插件不是**（开关无生产接线）。`--yolo` 不放宽信任（已核）。
2. **信任来源是否单一**：落点/顺序/三条退化路径无缺口；但有 2 处"以为生效其实没生效"
   （无 `.git` 时 `--trust trusted` 被静默忽略、交互询问拿不到答复却被持久化）。
3. **契约面**：未越 `PDK_CONTRACT_DEPS`（17 头未改）；`include_project_scope` 默认 `true`
   不会让既有嵌入方资源消失，但**门控因此只存在于 demo 一处**，与 proposal §Impact 的表述不符。

---

## 二、BLOCKERS（2 项）与处置

### B1 `--yolo` 无条件放行 ⇒ 绕过 ADR-0092 与 ADR-0004 的两条底线

**critic 依据**：ADR-0092 §D1 三档矩阵（MCP 在 yolo 档 = **问**）、§后果 1
（「yolo 用户对 MCP 工具**也要逐次批**」）、§选项对比 **C 已否决**、§D5 的逃生口名字是
**`--approve-mcp`**；且 `YoloModePolicy::can_skip` 保留 `force_approval_always` 底线。

**builder 实证**：

- `ApprovalPolicy` 字段序 = `{in_plan, in_agent, in_yolo, force_approval_always}`
  ⇒ MCP 的 `{true,true,false,true}` 第 4 位 `force_approval_always = true`。
- `YoloModePolicy::requires_approval/can_skip` 只读 `force_approval_always`。
- `AgentModePolicy::requires_approval` 也 OR 了该位 ⇒ 回调被调用时审批**已被判定为必需**。
  ⇒ 结论：**B1 成立**。

**处置（已修）**：

- 新增 `agenticdsl::needs_floor_approval(meta)`（只看 `force_approval_always`，**不**看 `exposure`）。
- `make_approval_callback(yolo, ask)`：`yolo && !needs_floor_approval` ⇒ 放行；否则走 `ask`。
- demo 的 `CoordinatorBackend` gate 同源修正（原来 `--yolo ⇒ return true`）。
- spec delta 新增 Requirement「`--yolo` MUST NOT 绕过安全底线」（2 Scenario）。
- 守卫：`AC-6: yolo skips only tools WITHOUT a safety floor`（4 SECTION）+
  `MCP tools carry the floor bit`（真实元数据形状）。
- **负向对照实测**：改回 `if (yolo) return true` ⇒ **2 用例 / 3 断言失败**。

### B2 插件门控没有生产接线，而 spec / §四 / 运行期 NOTE 都写成了已落地

**critic 依据**：`set_include_project_scope` 调用点只有测试；demo 的真实加载路径是
`config.json` 的 `plugins[]` → `load_so()`（只走 `apply_path_whitelist`，不看该开关）；
而 NOTE 与 spec 都声称项目级插件不加载；另指出 `./plugins/` 白名单条目是**相对串**，
与 canonical 绝对路径比较恒不成立 ⇒ AC-2 被无关机制平凡满足。

**builder 实证**（真进程 + 真 `.so`）：

- 未信任时 `NOTE: project /tmp/opencode/p2proj is NOT trusted; ...`
  但插件**照旧进入加载**（当时门控未接线）。
- `--trust trusted` ⇒ `[ERROR] [PluginLoader] path rejected by whitelist: ./plugins/x.so`
  ⇒ 白名单确实把相对串与绝对路径比较（该条目为空转），**critic 说法成立**。

**处置（已修）**：

- ① 自动发现路径接线：`loader.set_include_project_scope(config.agent.include_project_scope)`。
- ② 真正封口：宿主用 `trust::is_path_within_project()` 判项目级 ⇒ 未信任时跳过 + 可读提示。
- ③ **门控范围收窄到 `<root>/plugins/`**（第一版写成"项目根之内"⇒ 构建树的 PDK 插件被误挡，
  本仓 `test_pdk_chat_demo_modes` / `_cli_args` 当场变红，已修正）。
- 守卫：`is_path_within_project` 7 SECTION（含**同前缀兄弟目录 `/repo2` 不算 `/repo` 之内**、
  `..` 逃逸、空路径）。**负向对照实测**：改成字符串前缀 ⇒ 1 用例 / 1 断言失败。
- **e2e 实证**：未信任 ⇒ `NOTE: project plugin ./plugins/x.so NOT loaded`；
  `--trust trusted` ⇒ 进入加载流程（被既有白名单拒，属另一机制）。
- 文档：§四插件行改为**两条路径**的真实描述；`plugin_loader.h` 的误导注释订正。

---

## 三、SHOULD_FIX（5 项）与处置

| # | 问题 | 处置 |
|---|---|---|
| S1 | 无 `.git` 时 `--trust trusted` 被静默忽略（与非法值 fail-fast 口径不一） | **已修**：字面量校验前移；无项目根时 `WARNING: --trust trusted has NO EFFECT here` |
| S2 | 交互路径把"拿不到答复"也持久化 ⇒ transport 故障变成永久 untrusted | **已修**：`AskFn` 返回 `optional<Decision>`；只在 `cli_decision \|\| user_answered` 时落盘 |
| S3 | `/dev/tty` 读无界 ⇒ 有 TTY 但人不答时比 300s 更久 | **已修**：`ApprovalAskFn` 增加 `timeout_ms` 并下传；demo 用 `poll(2)` 封顶；新增"下传"守卫 |
| S4 | `main.cpp` 的 MCP NOTE 已为假（称"空审批门"） | **已修**：改写为实际语义（MCP 恒需审批；无 TTY ⇒ 立即拒） |
| S5 | `tool-exposure-and-annotations.md` 的 `read_only ⇒ 免批` 缺路径限定 | **已修**：补 ADR-0092 §D1/§D2 限定（外部来源不得以 `read_only` 免批） |
| S6 | proposal/design 的"默认不加载"未限定范围（库侧默认 `true`） | **已修**：限定为「**生产入口（demo）**」+ 写明默认 `true` 的取舍 |

---

## 四、NITS（4 项）与处置

| # | 问题 | 处置 |
|---|---|---|
| N1 | §四的 `trust.json` 示例缺 `at`（实现已写） | **已修**（读侧忽略 `at` ⇒ 旧文件仍可读） |
| N2 | guide 写 `--trust trusted`「（一次性）」，实际会落盘 | **已修** |
| N3 | `plugin_loader.h` 注释暗示影响 `load_so` | **已修**（与 B2 同源） |
| N4 | `trust.json` 写盘无 `0600` / `fsync` | **登记不修**（见 tasks.md Phase 5.5；属独立 change，且改权限位须"创建时即 0600"） |

---

## 五、critic 的验证建议（builder 执行情况）

| 建议 | 执行 |
|---|---|
| B1：默认 `config.json` 下带/不带 `--yolo` 各跑一次写/执行 turn | **未 e2e 验证**（mock provider 不发起工具调用；`force_approval_always` 的映射由单测 + 代码路径覆盖）。如实记录为未验证项。 |
| B2：加接线前后对比 `get_search_paths()`；`load_so` 用相对/绝对路径各一次 | **已做**（真进程 e2e，见 §二 B2） |
| `.git` 缺失 + `--trust trusted` | **已修**（WARNING）；未跑真进程验证文案 |
| 持久化副作用：TTY 下答 `n` / 模拟 `/dev/tty` 打不开，二次启动是否不再问 | **间接覆盖**：非交互路径已实测**不落盘**（`trust.json` 不存在）；S2 的 `user_answered` 分支未单独 e2e |
| 审批阻塞面：TTY 下不作答量 wall-clock | **未做**（S3 已把等待上界交给 `timeout_ms`，未实测耗时） |

---

## 六、builder 对 critic 的独立异议

无。两条 BLOCKER 均经代码/真进程实证成立；SHOULD_FIX 与 NITS 除 N4 外全部采纳。


---

## 七、第 2 轮（只验闭合）

**结论：APPROVE**　`mergeable: yes`　`scope_exceeded: false`

| 项 | 判定 | critic 依据（摘要） |
|---|---|---|
| **B1 闭合** | ✅ **闭合** | `needs_floor_approval()` 只看 `approval.force_approval_always`；放行分支收窄为 `yolo && !needs_floor_approval`；`ask` 的 `nullopt` 仍折成拒绝；两个审批点同一判据；`ApprovalPolicy` 位序核对 + MCP `{true,true,false,true}` 第 4 位为 true ⇒ MCP 走 `ask`；守卫断言是**判别性的**（有底线 + yolo ⇒ `asked == 1`） |
| **B2 闭合** | ✅ **闭合** | ① 自动发现接线 `set_include_project_scope`；② 宿主显式路径在 `load_so` **之前**用 `is_path_within_project(<root>/plugins)` 判归属并 `continue`；路径判定是**分段比较**（`/repo2` 不落入 `/repo`）；受控范围与 spec 声明**逐字一致** |
| **新 BLOCKER** | **无** | — |

**边界声明（critic 明确不升格，仅登记）**：

1. 门控锚点是 `.git` —— 无 `.git` 时无「项目根」概念，门控天然不生效（与 spec 定义一致）。
2. demo 的 `plugins[] type=skill` 分支未接同一门控；spec 的受控对象只列
   `<root>/.hydraforge/skills/**`，故不升格为 BLOCKER。

**critic 未做（如实）**：未重跑门禁、未自行做变异验证（负向对照数据取自 builder 实测记录，
它只核对代码与断言形态）；`--yolo` 的端到端行为仍是未验证项。

---

## 八、第 2 轮之后的自查补完（`a48332dc`，**不属于第 2 轮评审范围**）

第 2 轮验的是 `40d7ba6d`。之后我自查发现 **B1 的修复不完整**并补完：

- `CoordinatorBackend` 有**两条**审批分支：`kModelOnly` ⇒ `gate_`；**其余** ⇒ `host_callback_`
  （默认 null ⇒ `return true` 放行）。`shell/exec` / `fs/write` 是 `force_approval_always = true`
  但 **`kDirect`**（工具未声明 exposure 时默认 `kDirect`）⇒ 走 `host_callback_`
  ⇒ **harness 路径上从不询问**，与 `--yolo` 无关。
- 已把第 7 个参数 `host_callback` 接成 `make_approval_callback(yolo, ask)`（与 `gate` 同语义）。
  ⇒ B1 的结论在**两条**分支上同时成立（比第 2 轮看到的更强）。
- 同时收紧 spec / `docs/security.md` 的**路径限定**（避免又一次"声明 > 实现"）。

⚠️ **如实记录**：这一补完**没有**经过新一轮 critic（预算已用满 2 轮）。其依据是
代码路径（`coordinator_backend.cpp:107/110`）+ ADR-0092 §D2 的既有登记 + 全面门禁，
但**未经独立审查**。
