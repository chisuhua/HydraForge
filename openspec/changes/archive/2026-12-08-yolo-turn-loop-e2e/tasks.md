# Tasks — `--yolo` / `host_callback_` 的真 turn-loop e2e

TDD 5 步：**RED（写用例并确认真失败）→ GREEN（最小实现）→ REFACTOR → 验证 → 负向对照**。
每批都要**实测负向对照变红**。

## T1 抽取可复用审批接线（REFACTOR，生产零行为变化）

- [x] **T1.1** `examples/pdk_chat_demo/console_approval.h` 新增
      `make_demo_approval_gate(bool yolo, ApprovalAskFn ask)` 与
      `make_demo_host_callback(bool yolo, ApprovalAskFn ask)`；语义逐字保持现有实现。
- [x] **T1.2** `examples/pdk_chat_demo/main.cpp` 的 `gate` 与 `host_callback` 改为调用它们。
- [x] **T1.3** 增量构建零 error（生产行为不变）。

## T2 真 turn-loop e2e（RED → GREEN）

- [x] **T2.1 RED**：新建 `examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp`，
      先写 5 行矩阵（底线 × yolo 关/开、无底线 × yolo 关/开、ReadOnly），
      注册到 examples CMakeLists。此时若接线函数未实现 ⇒ 编译失败（RED 证据）。
- [x] **T2.2 GREEN**：测试用真实产品件（`MockLLMProvider::enqueue_tool_calls` +
      `TurnProviderAdapter` + `AgentHarness` + `CoordinatorBackend` + `AgentModePolicy`
      + demo 的真接线）组装；断言「被问次数」「工具是否真执行」「拒绝可观测形态」。
- [x] **T2.3 验证**：`ctest -R test_yolo_turn_loop_e2e` 全绿。

## T3 负向对照（逐条实测变红后还原）

- [x] **T3.1** `needs_floor_approval` 恒 false ⇒ 底线行红。
- [x] **T3.2** `make_approval_callback` 的 yolo 分支失效（恒走 ask）⇒ 无底线 + yolo 开行红。
- [x] **T3.3** `AgentModePolicy::requires_approval` 恒 false ⇒ 拒绝行红。

## T4 文档

- [x] **T4.1** `main.cpp` 运行期 NOTE：把「`--turn-loop` off」订正为真实开关
      `agent.enable_turn_loop`。
- [x] **T4.2** `docs/security.md` §四 审批小节：补 `--yolo` 语义边界 + 白名单上无可观测作用面。
- [x] **T4.3** `docs/guides/chat-agent-cli.md` 陷阱 #9：补同一事实。

## T5 门禁

- [x] **T5.1** `cmake --build build-test -j4` 零 error（新增测试后**重新 configure**）。
- [x] **T5.2** 根 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 全绿。
- [x] **T5.3** examples `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` 全绿。
- [x] **T5.4** `openspec validate 2026-12-08-yolo-turn-loop-e2e --strict` rc=0。
- [x] **T5.5** `python3 tools/adr_lint.py` ✓；`python3 tools/docs_drift_audit.py` 0/0；
      `python3 tools/gen-improvement-index.py --check` ✓。

## T6 审稿与归档

- [x] **T6.1** 增量 critic（7 字段；`review_profile: plan, build`）；BLOCKER 全处置。
- [x] **T6.2** 审稿结论落 `.rddf/reviews/2026-12-08-yolo-turn-loop-e2e-arch-review.md`。
- [x] **T6.3** 覆盖率不动（不涉及 baseline 条目）。
      ⇒ 已核实：`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` 的覆盖表
      （第 745 行 `60 ✅ / 65.5/81 = 80.9%`）不涉及本 change 的任何 baseline 条目；
      `--yolo` / `host_callback_` 的接线已在 4.3 记入 #60/#61；本 change 只补证据 ⇒ **O1 60 / 80.9% 不变**。
- [x] **T6.4** 归档：`git mv` + `git add -f` **单目录**；commit（含 `[Reverse Indicator]` 五字段）；
      **push 前问用户**。
      ⇒ commit `73349796`；归档见下一次提交。

## 执行记录

### T1 抽取（REFACTOR，生产零行为变化）

- `console_approval.h` 新增 `make_demo_approval_gate` / `make_demo_host_callback`；
  `main.cpp` 的 `gate`、`host_callback`、`approval_cb` 三处改为调用它们。
- 语义逐字搬自原 `gate` lambda（`yolo && !needs_floor_approval(meta)` ⇒ 放行；否则 `ask`，
  `nullopt ⇒ false`）；`make_demo_host_callback` 直接委托 `make_approval_callback`。

### T2 RED → GREEN

- **RED 证据（首版按正确原因红，且抓到自身缺陷）**：首版在 `set_config(cfg)` **之前**调
  `harness.set_tool_backend()` ⇒ `set_config` 整份覆盖 `config_` 把 backend 清空 ⇒
  工具被**直接执行**（`ask_count=0` / `executed=1` / 无 error），5 cases 中 3 红、14 断言红。
  ⇒ 修：把 `set_tool_backend` 移到 `set_config` 之后，并加注释「先设会被清掉」。
- **GREEN**：`test_yolo_turn_loop_e2e` **6 cases / 35 断言**全绿。
  矩阵实测（`ask` 恒 `nullopt` ⇒ 走到询问必拒）：

  | 工具 | `--yolo` | ask 次数 | 执行次数 | 结果 |
  |---|---|---|---|---|
  | 底线（`force=true`） | 开 | 1 | 0 | `PermissionDenied` + backend 文案 |
  | 底线（`force=true`） | 关 | 1 | 0 | `PermissionDenied` + backend 文案 |
  | 无底线（`requires_agent=true, force=false`） | 关 | 1 | 0 | `PermissionDenied` |
  | 无底线 | 开 | **0** | **1** | 成功 |
  | ReadOnly | 关/开 | 0 | 1 | 成功 |

  另断言 `turns == 2`（工具调用轮 + 收尾轮）⇒ 真 turn loop（AC-5）；
  以及 **`gate_calls == 0`**（工具为 `kDirect` ⇒ 审批只可能经 `host_callback_`）。

  > **RED 说明（critic N3）**：本 change 是「抽取 + 补证据」，接线函数不存在时的编译失败
  > 只是**形式化 RED**；真实行为级 RED 来自 T3 的负向对照（首版因
  > `set_tool_backend` 早于 `set_config` 被清空而 3 cases / 14 断言红，也是一个真实 RED）。

### T3 负向对照（逐条实测变红后还原；`src/` 最终零改动）

| 突变 | 实测 |
|---|---|
| `needs_floor_approval` 恒 false | 底线行 **5 断言红**（yolo 开时被当无底线 ⇒ 放行） |
| `make_approval_callback` 的 yolo 分支失效 | 无底线 + yolo 开行 **3 断言红**（被问 1 且拒） |
| `AgentModePolicy::requires_approval` 恒 false | **15 断言红**（不审批直接执行） |
| `make_demo_approval_gate` 恒 `false` | **仍全绿**（35/35）⇒ 证明审批不经 `gate_` |
| `coordinator_backend.cpp` 的 `exposure != kModelOnly` 反转 | **3 断言红**（`gate_calls=1`）⇒ 分支归属有判别力 |

> 后两行是 critic S2 要求的「分支归属」双向证据：单看结果无法区分两条等价回调，
> 故用 `gate_calls` 计数把路由钉住。委托改造（S4）后三条负向对照已**重跑复核**，判别力不变。

### T4 文档

- `main.cpp` 运行期 NOTE 措辞订正（真实开关是 `agent.enable_turn_loop`；demo 无 `--turn-loop` flag）。
- `docs/security.md` §四：新增「`--yolo` 在 demo 默认工具集上无可观测作用面」段（含白名单逐条理由、
  反例范围限定、回归命令）。
- `docs/guides/chat-agent-cli.md` 陷阱 #9：补同一事实。

### T5 门禁（实测）

| 门 | 结果 |
|---|---|
| `cmake --build build-test -j4` | 零 error |
| 根 `ctest -LE must_realllm -j2 -E test_skill_interpreter` | **337/337 PASS**（基线 336 ⇒ +1） |
| examples `ctest -LE must_realllm` | **51/51 PASS**（基线 50 ⇒ +1） |
| `openspec validate --strict` | valid |
| `tools/adr_lint.py` | ✓ |
| `tools/docs_drift_audit.py` | 0 DRIFT / 0 WARNING |
| `tools/gen-improvement-index.py --check` | ✓（101 份） |

> 根 scope 的 +1 已核实 = 本 change 新增的 `test_yolo_turn_loop_e2e`（root 递归含 examples 子树：
> `ctest --test-dir build-test -N` 清单里 Test #53 即它）⇒ 非异常增量。

### T6 critic 第 1 轮（APPROVE_WITH_CONDITIONS / mergeable: yes / **0 BLOCKER**）

4 项 SHOULD_FIX + 3 项 NITS **当批全处置**（详见
`.rddf/reviews/2026-12-08-yolo-turn-loop-e2e-arch-review.md`）：

- **S1 文档因果不成立**（原写「多为 lazy 激活 ⇒ 模型当前看不到」）：实测 demo **不消费**
  `plugins[].lifecycle`（`main.cpp` 无该字段读取；全仓仅 `chat_session.h:233` 一处声明）⇒
  插件一律 eager 加载 ⇒ `budget/alerts` 等「需审批无底线」工具**在注册表里**；
  且白名单只约束**声明集**、不约束**按名执行**。⇒ 改写为「**默认配置（turn loop 关闭）**下
  无可观测作用面」，删 lazy 因果，补「白名单不约束按名执行」。
- **S2 分支归属不可判**：两个回调语义等价 ⇒ 加 `gate_calls` 计数 + 一条独立 case；
  **双向实测**（`make_demo_approval_gate` 恒 false ⇒ 仍全绿；backend 路由反转 ⇒ `gate_calls=1` 红）。
- **S3 归因错误**（`code_review/run` 不是「skill 插件名」）：实测全仓无生产注册点，
  skill id 是 `skill.code_review_run`。⇒ 三处改为「工具名，无生产注册点」。
- **S4 并行维护同一 yolo/floor 判定**：`make_demo_approval_gate` 改为**委托**
  `make_approval_callback`（单一真源）；改后 6 cases / 35 断言仍全绿，三条负向对照
  重跑判别力不变。
- **NITS**：N1 AC-8 计数改 337/337 + 51/51（并说明 +1 来源）；N2 `security.md` 区分
  「测出来的」与「按元数据推出的」；N3 注明 RED 是形式化的、真实判别力在 T3。

**无 BLOCKER ⇒ 不触发复审**（评审预算规则）。

## 登记不修（本 change 明确不做）

| 项 | 理由 |
|---|---|
| ADR-0092 组 B 的 B1/B2（注册元数据传递 + 无 coordinator 直调 fail-closed） | 4.3 显式划到范围外 ⇒ 另立项（安全类） |
| `docs/security.md` 里 `docs_drift_audit` 报出的 9 条 DEPRECATED-注释 WARNING | 均标「DEPRECATED 注释准确」（API 确已删除），非漂移；工具 SUMMARY 亦为 0/0 |

