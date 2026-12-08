# 审稿报告 — `2026-12-08-yolo-turn-loop-e2e`

- **评审者**：critic（subagent，只读）
- **轮次**：第 1 轮（增量；`review_profile: plan, build`）
- **结论**：**APPROVE_WITH_CONDITIONS** ｜ `mergeable: yes` ｜ `scope_exceeded: false`
- **BLOCKER**：0 ⇒ **不触发复审**（评审预算规则）
- **日期**：2026-12-08

## 评审输入（7 字段摘要）

| 字段 | 内容 |
|---|---|
| `changes_summary` | `console_approval.h` 抽两个接线函数；`main.cpp` 改调 + NOTE 订正；examples CMake 注册新测试；新增 `test_yolo_turn_loop_e2e.cpp`；`security.md` §四 + CLI 陷阱 #9 补文档；新 OpenSpec change 5 文件 |
| `intent` | Phase 4.3 接线的 `host_callback_` 分支从未被真 turn loop 跑过（`enable_turn_loop` 默认 false ⇒ legacy child engine）；`--yolo` 在白名单上无可观测作用面。只补证据，不改审批语义 |
| `focus` | ①抽取是否语义等价（含 `ask` 捕获安全）②e2e 判别力（被问次数 / 真执行 / 正确文案 / `kDirect`）③文档口径范围是否写准 |
| `review_profile` | `plan, build` |
| `diff_or_paths` | 7 个路径（见 proposal What Changes） |
| `context` | 判据源码指针 + 复现命令 + 三条负向对照实测 + 实施中抓到的 `set_config` 覆盖缺陷 + ADR-0092 组 B 显式不在范围 |
| `expected_format` | 4 段式 + `mergeable` / `scope_exceeded` |

## 评审者逐项核对（无 BLOCKER 的依据）

- **抽取等价**：`gate` 与改动前 lambda 逐字等价；`make_demo_host_callback` 直接委托
  `make_approval_callback`，无漂移。
- **`ask` 悬垂**：两函数形参按值 + `std::move` 进闭包 ⇒ 两份独立副本；
  `make_console_ask` 只捕获 `std::ostream*`（静态存储），测试侧 `&out` 生命周期覆盖 harness。
  ⇒ 无悬垂。
- **e2e 判别力**：`ask` 恒 `nullopt` ⇒ 放行只可能来自 yolo 分支；「真执行」用 handler 计数
  （不是 `result.tool_calls`，后者含被拒调用）；拒绝文案取 backend 路径；`exposure` 默认
  `kDirect` ⇒ 走 `host_callback_`。
- **生产装配顺序**：`ChatSession::Impl` ctor 的 `set_config` 早于宿主 `set_tool_backend`
  ⇒ 测试抓到的覆盖问题**是测试自身陷阱，不是生产缺陷**。
- **文档主结论**：白名单四个工具的元数据核对无误；`main.cpp` NOTE 的「child engine 无宿主
  工具」有 `pdk/loop_agent/src/pdk_entry.cpp:138` 佐证；`agent.enable_turn_loop` 确由
  `chat_session.cpp:140` 从 `config.json` 读取。
- **口径一致**：`security.md` 与 `approval_transport.h` 的 yolo 矩阵一致，未与
  ADR-0092 §D1/D2 冲突；未改审批语义 / `--yolo` 定义 / `CoordinatorBackend` / `AgentModePolicy`。

## SHOULD_FIX（4 条，**当批全处置**）

### S1 — `docs/security.md` 的因果不成立 ✅ 已修

**问题**：原文写「它们目前都不在白名单（例：`budget/alerts`、`loop/*` 6 个），且**多为 lazy
激活 ⇒ 模型当前看不到**」。两点错：

1. demo **不消费** `lifecycle`：`main.cpp` 对 `config.plugins[]` 一律 eager 加载；
   `PluginConfig::lifecycle` 只在 `chat_session.h:233` 声明、全仓无读取方
   ⇒ `loop/*`、`budget/*` 从启动就在宿主表里。
2. 「看不到」≠「不可调用」：harness 只把 `kHidden`/策略排除认作隐藏；`kDirect` 且已注册 ⇒
   按名调用不被拒 ⇒ 一旦打开 turn loop，这些工具仍可被按名调用，`--yolo` 在那里就可观测。

**处置**：改写为「**默认配置（turn loop 关闭）**下无可观测作用面」；删掉 lazy 因果，
补「白名单只约束**声明集**、不约束**按名执行**」；指明 `budget/alerts` 是**活反例**
（已在注册表）。CLI 陷阱 #9 同步。

**核实命令**：`grep -rn "lifecycle" examples/pdk_chat_demo/main.cpp` ⇒ 空；
`pdk/budget_agent/src/pdk_entry.cpp:108-113` ⇒ `requires_approval_in_agent=true, force=false`。

### S2 — spec/测试的「分支归属」判据不具判别力 ✅ 已修

**问题**：两个注入回调语义等价 ⇒ 若 `coordinator_backend.cpp` 的
`exposure != kModelOnly ⇒ host_callback_` 判据被反转，5 行矩阵仍可全绿，
「审批 MUST 由 `host_callback` 决定」这条 Scenario 无法被平凡区分。

**处置**：在 `gate` 外层包一层**纯计数**（不改语义），并新增独立 case
「approval route is host_callback, not gate_」断言 `gate_calls == 0`。

**双向实测**（关键：证明守卫不是恒绿）：

| 突变 | 实测 |
|---|---|
| `make_demo_approval_gate` 恒 `return false` | **仍全绿（35/35）** ⇒ 证明确实没走 `gate_` |
| 反转 `coordinator_backend.cpp:106` 的 `exposure != kModelOnly` | **3 断言红**（`gate_calls=1`）⇒ 守卫有判别力 |

spec 的该条 Scenario 判据同步收窄为「`exposure` 默认 `kDirect` + 结果与 `host_callback` 判定一致」，
并落到实现里可判的 `gate_calls == 0`。

### S3 — 「`code_review/run` 是 skill 插件名」与事实不符 ✅ 已修

**事实**：技能 id 是 `skill.code_review_run`（`config.json:90`），skill 文件是
`skills/code-review/SKILL.md`；`code_review/run` 是该技能 `activation_events` 与
`skill_interpreter.h:150` 的 `allowed_tools` 里的**工具名**，全仓无生产注册点。

**处置**：`docs/security.md`、`proposal.md`、`design.md` 三处改为
「工具名，全仓无生产注册点」。结论（翻 `enable_turn_loop` 会报 `ToolNotRegistered`）不变
—— 归因改对，避免读者以为「skill 插件已经覆盖它」。

**核实命令**：`grep -rn "code_review/run" pdk/ src/ --include=*.cpp --include=*.h` ⇒ 空。

### S4 — 两条分支并行维护同一 yolo/floor 判定 ✅ 已修

**问题**：`make_demo_approval_gate` 自带一份 `yolo && !needs_floor_approval` 判定，
而 `make_demo_host_callback` 委托 `make_approval_callback` ⇒ 两份真源，任一边漂移都会让
「底线不被 `--yolo` 绕过」只在一半路径上成立。

**处置**：`make_demo_approval_gate` 改为**委托** `make_approval_callback`（只多一次
`ApprovalRequest` 构造）。design D1 记下取舍理由。

**验证**：改后 6 cases / 35 断言仍全绿；三条负向对照**重跑复核**，判别力不变
（5 / 3 / 15 断言红）。

## NITS（3 条，全部处置）

| # | 内容 | 处置 |
|---|---|---|
| N1 | `proposal.md` AC-8 写 336/336 · 50/50，而 tasks 执行记录是 337/337 · 51/51 | 改 AC 为 337/337 · 51/51，并说明 +1 来源（新增测试经 examples 子树计入根 scope） |
| N2 | `security.md` 把「按元数据推出」写成「实测，`test_yolo_turn_loop_e2e`」 | 区分「测出来的」（探针矩阵）与「按元数据推出的」（白名单结论） |
| N3 | 「未实现接线 ⇒ 编译失败」被当 RED 证据 | tasks 注明那是**形式化 RED**，真实判别力在 T3 负向对照（并记录首版 `set_config` 覆盖导致的真实 RED） |

## 评审者建议的验证项 → 执行情况

| 建议 | 结果 |
|---|---|
| 1. 构建 + 单测绿 | ✅ 5→6 cases / 31→35 断言 PASS |
| 2. 三条负向对照红数量 | ✅ 5 / 3 / 15（S4 改造后重跑复核） |
| 3. 分支归属判别（gate 恒 false ⇒ 全绿；反转路由 ⇒ 应区分） | ✅ **双向实测**，并已固化为独立 case |
| 4. 门禁复核 | ✅ 根 337/337、examples 51/51、`validate --strict` valid、`adr_lint` ✓、`docs_drift_audit` 0/0、index ✓ |
| 5. 文档事实复核 | ✅ `lifecycle` 无消费者、`code_review/run` 无生产注册点（均已据此改写） |

## 遗留（不在本 change 范围）

| 项 | 处置 |
|---|---|
| ADR-0092 组 B 的 B1/B2（注册元数据传递 / 无 coordinator 直调 fail-closed） | 4.3 已显式划出 ⇒ 独立 change 另立项（安全类） |
| `docs_drift_audit` 报的 9 条 DEPRECATED-注释 WARNING | 均标「DEPRECATED 注释准确」（API 确已删除），非漂移；SUMMARY 为 0/0 |
