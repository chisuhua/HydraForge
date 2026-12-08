# Proposal — `--yolo` / `host_callback_` 的真 turn-loop e2e（证据补齐）

## Why

Phase 4.3（`2026-12-07-phase4-session-ux-trust`）把审批门接进了 demo 的 turn-loop 路径
（`main.cpp` 的 `gate` 与 `host_callback`）。但那两条分支**从未被真实 turn loop 跑过**：

- `enable_turn_loop` **默认 `false`** ⇒ demo 默认走 legacy `loop/run` 的 child engine
  （`pdk/chat_session/src/chat_session.cpp:140`）。
- child engine 的 registry 里没有宿主工具 ⇒ 调用失败在「tool not registered」**之前**，
  ⇒ `host_callback_` 分支根本没被触达。
- demo 白名单里的 `code_review/run` 在 `ToolRegistry` 里**没有生产注册点**（它只是
  `skills/code-review/SKILL.md` 的 `activation_events` 与 `skill_interpreter.h:150` 的
  `allowed_tools` 里的名字）⇒ 直接把
  `agent.enable_turn_loop` 翻成 `true` 也到不了 turn loop（harness 的 strict 预检会报
  `ToolNotRegistered`）。

同时，`--yolo` 的**作用面**在 demo 的 `agent.tools` 白名单上**无可观测差异**：
白名单里需要审批的工具（`fs/write` / `shell/exec`）都带安全底线
（`force_approval_always = true`）⇒ **开不开 `--yolo` 都要问**。若不把这一点写进文档，
用户会以为 `--yolo` 解锁了什么。

本 change **只做证据补齐，不改审批语义**：
1. 把 demo 的审批接线抽成可复用函数（测试跑**真接线**而非复制品）；
2. 写一个真 turn-loop e2e，用「需审批但无底线」的工具把 `--yolo` 的作用面**显形**，
   并证明**底线不会被 `--yolo` 绕过**；
3. 把「`--yolo` 在当前白名单上无可观测作用面」写进文档。

## What Changes

1. **可复用审批接线**：`examples/pdk_chat_demo/console_approval.h` 新增
   `make_demo_approval_gate(yolo, ask)`（`kModelOnly` 分支）与
   `make_demo_host_callback(yolo, ask)`（非 `kModelOnly` 分支）；`main.cpp` 改为调用它们。
   **生产代码零行为变化**（逐字保持现有语义）。
2. **真 turn-loop e2e**：`examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp`。
   用真实产品件（`MockLLMProvider::enqueue_tool_calls` + `TurnProviderAdapter` +
   `AgentHarness` + `CoordinatorBackend` + `AgentModePolicy` + `make_approval_callback`）
   跑 5 行矩阵，断言「被问次数」与「是否真执行」。
3. **文档订正**：
   - `main.cpp` 的运行期 NOTE 措辞（真实开关是 `agent.enable_turn_loop`，不是 `--turn-loop`）；
   - `docs/security.md` §四 + `docs/guides/chat-agent-cli.md` 陷阱 #9：补「`--yolo` 的语义边界
     + 白名单工具集上无可观测作用面」。

## Acceptance Criteria

> 逐条**带证据**才勾。

- [x] **AC-1 接线可复用且语义不变**：`main.cpp` 的 `gate` / `host_callback` 改调
      `make_demo_approval_gate` / `make_demo_host_callback`；两者语义与改动前**逐字一致**
      （`--yolo` 只放行无底线工具；拿不到答复即拒）。
- [x] **AC-2 底线不被 `--yolo` 绕过**：`force_approval_always = true` 的工具，在 `--yolo`
      关 / 开两种状态下**都被拒**（`ok == false` + `PermissionDenied`），且**都被问 1 次**。
- [x] **AC-3 `--yolo` 作用面显形**：`requires_approval_in_agent = true` 且
      `force_approval_always = false` 的工具，`--yolo` 关 ⇒ **拒（问 1 次）**；
      `--yolo` 开 ⇒ **放行（问 0 次）且真执行**。
- [x] **AC-4 免审批工具从不被问**：ReadOnly 工具（两标志皆 false）在任意 `--yolo` 状态
      下**被问 0 次**且真执行。
- [x] **AC-5 `host_callback_` 分支被真 turn loop 触达**：e2e 走 `AgentHarness` + `MockLLMProvider`
      的原生工具调用路径（非 legacy child engine），`turns == 2`，且 `gate_` 的**调用次数恒 0**
      （结构性判别：工具为 `kDirect` ⇒ 审批只可能经 `host_callback_`）。
- [x] **AC-6 负向对照 3 条实测变红**：`needs_floor_approval` 恒 false ⇒ AC-2 行红；
      `make_approval_callback` 的 yolo 分支失效 ⇒ AC-3 行红；
      `AgentModePolicy::requires_approval` 恒 false ⇒ 拒绝行红。逐条**改坏→实测红→还原**。
- [x] **AC-7 文档**：`main.cpp` NOTE 措辞订正；`docs/security.md` §四 + CLI 陷阱 #9
      补「白名单上无可观测作用面 + 语义边界」。
- [x] **AC-8 门禁**：`build-test` 增量构建零 error；根 `-LE must_realllm -j2 -E test_skill_interpreter`
      **337/337**（基线 336，+1 = 本 change 新增的 `test_yolo_turn_loop_e2e` 经 examples 子树计入根）；
      examples `-LE must_realllm` **51/51**（基线 50，+1）；`openspec validate --strict`
      valid；`adr_lint` ✓；`docs_drift_audit` 0/0；`gen-improvement-index --check` ✓。
