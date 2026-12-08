# Design — `--yolo` / `host_callback_` 的真 turn-loop e2e

## 背景事实（跨会话易失，sed 前先读）

- `enable_turn_loop` 默认 `false`；demo 默认走 legacy `loop/run` 的 child engine。
- demo **没有** `--turn-loop` CLI flag；真实开关是 `config.json` 的 `agent.enable_turn_loop`。
- demo 白名单 `agent.tools` = `fs/read` / `fs/write` / `shell/exec` / `code_review/run`：
  - `fs/write`、`shell/exec`：`requires_approval_in_agent = true` **且** `force_approval_always = true`；
  - `fs/read`：两者皆 false（ReadOnly）；
  - `code_review/run`：**工具名**，全仓无生产注册点（只在 `skills/code-review/SKILL.md` 的
    `activation_events` 与 `skill_interpreter.h:150` 的 `allowed_tools` 里出现）⇒ 不在 `ToolRegistry`。
- `CoordinatorBackend` 的两条审批分支：`exposure == kModelOnly` ⇒ `gate_`；其余 ⇒ `host_callback_`。
  `host_callback_` 缺省为空 ⇒ 放行（`coordinator_backend.cpp:107` 的 `: true`）。
- 拒绝的可观测形态（backend 路径）：`PermissionDenied` +
  `"Approval denied by policy for tool: <name>"`（`tool_coordinator.cpp:719-720`）。

## D1 — 为什么抽 `make_demo_approval_gate` / `make_demo_host_callback`

测试若复制一份审批 lambda，就**不是在测 demo 的真接线**：demo 以后改坏了，测试仍绿。
抽成 `console_approval.h` 的两个内联函数后，`main.cpp` 与测试**调用同一段代码**。

语义（逐字保持现有实现）：
- `make_demo_approval_gate(yolo, ask)`：构造 `ApprovalRequest` 后**委托**
  `make_approval_callback(yolo, ask)` 做判定。
- `make_demo_host_callback(yolo, ask)`：直接返回 `make_approval_callback(yolo, ask)`。

**为什么门也走委托**（critic S4）：`gate_` 与 `host_callback_` 是同一安全底线的两条路径，
各写一份 yolo/floor 判定 ⇒ 任一边漂移都会让「底线不被 `--yolo` 绕过」只在一半路径上成立。
委托后判定逻辑只有 `approval_transport.cpp` 一个真源；门控只多一次 `ApprovalRequest` 构造
（把模型给的调用塞进 preview），**无语义差异**（抽取前 lambda 展开与该委托逐字等价）。

两者都**不读 fd**、不 sleep；`ask` 由调用方注入（按值 + `std::move` 进闭包 ⇒ 两份独立副本）。

## D2 — 为什么 e2e 必须自建 harness（而不是翻 `agent.enable_turn_loop`）

翻开关也到不了 turn loop：`code_review/run` 在 `ToolRegistry` 里没有生产注册点 ⇒ harness 的 strict 预检
（`build_tool_declarations(..., strict=true)`）报 `ToolNotRegistered`。
⇒ e2e 直接用 `AgentHarness` + `CoordinatorBackend` 组装真 turn loop（ADR-0090 的循环持有者），
不依赖 demo 的 `config.json`。

## D3 — 矩阵 5 行的判定口径

| 工具类别 | 元数据 | `--yolo` | 期望 |
|---|---|---|---|
| 底线 | `requires_approval_in_agent=true`、`force_approval_always=true`、`WriteFile` | 关 / 开 | 都拒 + 被问 1 次（`ok=false` + `PermissionDenied`） |
| 需审批无底线 | `requires_approval_in_agent=true`、`force=false`、`WriteFile` | 关 | 拒（问 1 次） |
| 需审批无底线 | 同上 | 开 | 放行（问 0 次）+ 真执行 |
| 免审批 | 两标志皆 false、`ReadOnly` | 任意 | 放行（问 0 次）+ 真执行 |

- 工具的 `exposure` 保持默认 **`kDirect`** ⇒ 走 `host_callback_` 分支（手填 `kModelOnly`
  会改走 `gate_`，测不到本 change 的目标分支）。
- 「被问次数」由注入的 `ask` 计数（区分「被问但没答复」与「压根没问」）。
- 「真执行」由测试工具 handler 的调用计数断言（不是靠 `result.tool_calls` —— 它把
  被拒的调用也计入 `batch.outcomes.size()`）。
- 拒绝断言解析 role:`tool` 回填消息的信封：`ok == false` +
  `meta.error_code == "PermissionDenied"` + `meta.error_message` 命中 backend 文案。
- **分支归属（critic S2 补）**：两个回调语义等价 ⇒ 只看结果无法区分走了哪条分支。
  因此在 `gate` 外层包一层**纯计数**（不改语义）断言 `gate_calls == 0`；
  这是「审批确实由 `host_callback_` 决定」的廉价结构性证据。
  判别力实测：① `make_demo_approval_gate` 改成恒 `return false` ⇒ **仍全绿**
  （证明 `gate_` 从未被调用）；② 反转 `coordinator_backend.cpp` 的
  `exposure != kModelOnly` 判据 ⇒ `gate_calls=1` ⇒ 该 case 红。

## D4 — 为什么 `ask` 恒返回 `nullopt`

矩阵要证明的是「yolo 的**放行/询问**判定」，不是「用户答 y」。
`ask` 恒 `nullopt`（headless 语义）⇒ 任何走到 `ask` 的路径都会被拒 ⇒
「放行」只可能来自 yolo 分支（不调用 `ask`）。这样 `ask` 计数同时是「是否走询问」的证据。

## D5 — 负向对照（判别力）

| 突变 | 期望红在哪 |
|---|---|
| `needs_floor_approval` 恒 false | 底线行：yolo 开时被当无底线 ⇒ 放行（问 0）⇒ 断言红 |
| `make_approval_callback` 忽略 yolo（恒走 ask） | 无底线 + yolo 开行：被问 1 且拒 ⇒ 断言红 |
| `AgentModePolicy::requires_approval` 恒 false | 拒绝行：不走审批 ⇒ 执行 ⇒ 断言红 |
| `make_demo_approval_gate` 恒 `false` | **仍全绿**（证明审批确实不经 `gate_`） |
| `coordinator_backend.cpp` 的 `exposure != kModelOnly` 判据反转 | 分支归属 case：`gate_calls=1` ⇒ 红 |

每条都要**实测红**再还原（否则守卫可能恒绿）。后两条是分支归属的**双向**证据。

## D6 — 文档口径

- `main.cpp:920` 的「with `--turn-loop` off」措辞不实 ⇒ 改为点名 `agent.enable_turn_loop`。
- `docs/security.md` §四 + CLI 陷阱 #9：明确 `--yolo` 的语义边界，并写清
  「**默认配置（turn loop 关闭）**下 `--yolo` 无可观测作用面」。
  范围限定为 `agent.tools` **白名单**（注册表里另有「需审批无底线」工具，
  白名单只约束**声明集**、不约束**按名执行** ⇒ 打开 turn loop 后它们可被按名调用，
  那时 `--yolo` 就有可观测作用了）。
  白名单结论是**按工具元数据分类推出**的（e2e 用的是合成探针工具），文档里须区分
  「测出来的」与「推出来的」（critic S1/N2）。
- ⚠️ `code_review/run` 是**工具名**、全仓无生产注册点（不是「skill 插件名」——
  critic S3 订正；skill 的 id 是 `skill.code_review_run`）。

## 非目标

- 不改审批语义、不改 `--yolo` 定义、不改 `CoordinatorBackend` / `AgentModePolicy`。
- 不做 ADR-0092 组 B 的 B1/B2（注册元数据传递 / 无 coordinator 直调 fail-closed）——另立项。
