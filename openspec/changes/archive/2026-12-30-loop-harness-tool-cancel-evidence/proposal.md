# loop-harness-tool-cancel-evidence

**ac_sharing**: full
**source_improvement**: loop-harness-tool-cancel-evidence
**siblings**: []

## Why

**要解决什么问题**：ADR-0095 §五 **V4** 的字面含「在 harness **工具执行中**停止 run」。V4 取消域证据切片
（`loop-harness-cancel-domain-evidence`，实现 commit `a3a53ebe`，验收报告
`.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`）把该子项判为**不可达**（依据只取 2 参
`execute(call, meta)` 不收 stop_token + harness 取消检查点只在工具执行**前** `agent_harness.cpp:795-804`）
⇒ V4 整条无法闭合 ⇒ **Gate 3 条件②**（「取消无回归（ADR-0095 V4 证据）」）缺这一环 ⇒ 阶段 B 放行被卡。
…

> 完整 Why 见 `.rddf/improvements/loop-harness-tool-cancel-evidence.md`

## What Changes

**In Scope**:

- `tests/test_pdk_chat_session_cancel_domain.cpp` **新增 2 条 TEST_CASE**：工具执行中 `request_stop()` 取消、
  工具执行中外部 `chat(token)` 取消 ⇒ 自动挂上**既有** `test_pdk_chat_session_cancel_domain` ctest target
  （**不改 CMake**、无新增文件、无需重 configure）。
- `tests/test_helpers/lc9_cancel_domain.h` **新增并列断言函数**（如 `assert_tool_cancel_case`）：**不动**现有 4 条用例的
  断言体 ⇒ 保住跨树断言单源与 examples 侧薄壳不动。
- 阻塞工具用 `condition_variable` + `std::stop_callback` 唤醒（**禁** `sleep_for` 轮询，**不照抄**
  `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1310` 的轮询写法）。
- 新验收报告 `.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md`（体例照
  `loop-harness-cancel-domain-evidence-verify.md`：§一 V4 逐子项→证据行映射表 / §二 命令原文+输出摘要 /
  §三 sanitizer 结论 / §四 边界声明）+ objective §11 台账登记。

### 关键场景

1. **工具执行中 `request_stop()` 取消**：harness 路径（`enable_turn_loop=true` + L3 provider + 能力位 `true`）下，provider 第 1 轮返回一次工具调用 ⇒ harness 进入 `execute_tool_calls` ⇒ 阻塞型 contextual 工具（经 `register_tool_function_contextual` 注册 ⇒ 拿得到 `ctx.cancel_token`）进入后置位 `tool_started`；此时 `request_stop()` 触发 ⇒ 工具侧 `std::stop_callback` 被唤醒并记 `saw_cancel` ⇒ 工具批次返回 ⇒ 下一 turn 的取消检查点（`agent_harness.cpp:399-407`）以 `stop_reason="cancelled"` + `harness.run.error`（`error_code=Cancelled`）早退 ⇒ `chat()` 返回 `success == false`。
2. **工具执行中外部 `chat(token)` 取消**：同上，但取消由调用方传入的 `std::stop_token` 触发（经 `std::stop_callback` 桥接到同一 source ⇒ 同一 `RunScope.cancel_token`）⇒ 断言集合与场景 1 一致。
3. **run 级取消形态**：两条用例各断言 `stop_reason == "cancelled"`（且 `!= "max_turns"`）、`harness.run.error` 计数 == 1 且 `error_code == "Cancelled"`、`error_message` 含 `"cancelled before turn"`、`harness.run.done` 计数 == 0、`harness.turn.end` 计数 == 1（`decision == "tool_call"`）、provider `generate_calls == 1`（第 2 次为哨兵 ⇒ 取消检查点失效即红）、`loop/run` spy == 0。
4. **注册项零残留**：每条用例在 worker 启动前采样 `registry_baseline`（== 0）；`worker.join()` + `bus->wait_for_drain()` 后 `CancellationRegistry::active_count()` 回到基线。
5. **边界：协作式不抢占 + `max_turns` 末轮优先级**：本切片只承诺**配合** `ctx.cancel_token` 的工具被唤醒，不承诺抢占不配合的工具线程；`max_turns` 显式留余量（`agent.max_turns = 4`）—— `agent_harness.cpp:387-397` 的 `max_turns` 判定**先于** `:399` 的取消检查 ⇒ 工具批次恰为末轮时表现为 `max_turns` 而非 `cancelled`（既有语义边界，不在本切片偷改）。
6. **不代勾**：补证完成 ≠ V4 `[x]` —— ADR-0095 `:96` 保持 `- [ ]`，回填由 architect 在验收后执行（AC-13）。

**Out of Scope**:

- **零生产改动**：不动 `pdk/`、`src/`、`include/`；不动 `IToolExecutionBackend`（其 3 参 additive 重载已足够）；
  不新增 `ErrorCode` 枚举值。
- **不改 ADR 判据文本**：不改 ADR-0095 的任何 V 条目文本（V4 判据句由 architect 在补证闭合后单独回填勾选）。
- 不改 Gate 3 四条件文本；不碰 T1 / T2 与 demo 既有 pin；不落 `max_turns` 优先级改动；
  不给不配合 `ctx.cancel_token` 的工具体做抢占（协作式语义不变）。
- 不动 examples 树薄壳（共享 helper ⇒ 两树断言体自动单源）；不新建 openspec change（由 rdd-builder P0 创建）。

## Capabilities

- **「工具阶段取消回归」从「默认门禁里不可判定」变成「可判定」**：现为 examples 树专有（CI 不构建）+ 根树仅断
- **V4 的闭合判据从「不可达（误判）」变成「可达（协作式取消）+ 根树证据链闭合」**：ADR-0095 V4 的可勾选状态由此具备
- **「协作式取消」的边界被写进守卫**：工具侧观测到取消 + run 级早退 + 事件计数三项同时成立 ⇒ 未来若有人在工具执行里

## Impact

- **改动面**：`tests/test_pdk_chat_session_cancel_domain.cpp`（+2 用例）、`tests/test_helpers/lc9_cancel_domain.h`
  （+并列断言函数）、`.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md`（新）、objective §11 台账（+1 行）。
  **零** `src/` / `include/` / `pdk/` / `examples/` 改动；**零** CMake 改动。
- **风险**：① **假红**：工具批次返回后仍会执行 `tool.after_call` 并发 `harness.turn.end`
  （`agent_harness.cpp:895-959`）⇒ 断言「工具轮 `harness.turn.end == 0`」必假红，断言须按实际行为写；
  ② **优先级边界**：`agent_harness.cpp:387`（`max_turns` 判定）先于 `:399`（取消检查）⇒ 工具批次恰为第 `max_turns` 轮时
  表现为 `max_turns` 而非 `cancelled` ⇒ 用例须留一 turn 余量（`agent.max_turns ≥ 4`）而非改语义；
  ③ **协作式语义**：非 contextual 工具退回 `call_tool(name, args)` 拿不到 `ctx`（`src/common/tools/registry.cpp:221-224`）
  ⇒ 不承诺抢占不配合 `ctx.cancel_token` 的工具线程；④ **flake**：轮询式等待会 flake ⇒ 必须 cv + `stop_callback`。
- **估时**：0.5 人日（2 条用例 + 1 个断言函数 + 门禁实测 + 验收报告）。
- **依赖**：`loop-harness-cancel-domain-evidence` 已归档的共享 helper 与 4 条根树用例（`a3a53ebe`）；
  ADR-0095 V4 裁决记录 `.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`（D-A4/D-A7(b) 的归属与闭合时点口径）；
  **闭合时点 = Gate 3 放行评审前**；闭合后由 architect 回填 V4 勾选（不由本提案代勾）。

## Acceptance

- [ ] **AC-1（范围锁）**：`git diff --name-only <change-base> -- src/ pdk/ include/ tests/CMakeLists.txt CMakeLists.txt examples/ docs/adr/ .rddf/roadmap/objectives/` **全空**；仅改动（或新增）`tests/test_pdk_chat_session_cancel_domain.cpp` 与 `tests/test_helpers/lc9_cancel_domain.h`，另加新验收报告与 objective §11 台账登记。零生产改动、零 CMake 改动、零 ADR/Gate 3/T1/T2/demo pin 改动。
- [ ] **AC-2（注册存在性）**：`AGENTICDSL_BUILD_EXAMPLES=OFF` 的 `build-test` 中 `ctest --test-dir build-test -N | grep -c test_pdk_chat_session_cancel_domain` **== 1**；`./build-test/tests/test_pdk_chat_session_cancel_domain --list-tests` 输出含 **2 条新用例名**（总 **6** 条）；`grep -c '^TEST_CASE(' tests/test_pdk_chat_session_cancel_domain.cpp` **== 6**；未改 CMake 即可编译出该二进制（未新增 `.cpp` ⇒ 无需重 configure）。
- [ ] **AC-3（无豁免标签 · 不被默认门禁排除）**：两测试文件 `grep -nE '\[[.]\]|\[!shouldfail\]|\[!mayfail\]|must_realllm|\bSKIP\('` 计数 **== 0**；新用例可被 `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain` 实际执行（非 skipped）。
- [ ] **AC-4（阻塞实现）**：两文件 `grep -nE 'sleep_for|sleep\(|usleep|nanosleep|this_thread::sleep'` 计数 **== 0**；`grep -c 'stop_callback' >= 1` 且 `grep -c 'condition_variable' >= 1`；工具经 `register_tool_function_contextual` 注册（`grep -c 'register_tool_function_contextual' >= 1`）。
- [ ] **AC-5（工具侧断言 · 两条新用例各一组）**：`tool_started == true`；`tool_saw_cancel == true`；`ctx.cancel_token.stop_possible() == true`；`wait_for` 超时**不得判绿**（测试中对等待结果有显式 CHECK/REQUIRE，超时即 FAIL）；不断言 `session.disconnected`（依 trigger 分叉），或在两用例分别按 trigger 设定。
- [ ] **AC-6（run 级断言 · 两条新用例各一组）**：`result.success == false`；`result.stop_reason == "cancelled"`（且 `!= "max_turns"`）；`harness.run.error` 计数 **== 1** 且 `error_code == "Cancelled"`；`error_message` 含 `"cancelled before turn"`；`harness.run.done` 计数 **== 0**；`harness.turn.end` 计数 **== 1**（`decision == "tool_call"`，若非空 payload）；`provider generate_calls == 1`；`loop/run` spy 计数 **== 0**。**不得**断言 `result.error_code` 非空或等于 `"Cancelled"`（`:399-406` 未赋值）。
- [ ] **AC-7（注册项零残留）**：每条新用例采样 `registry_baseline`（worker 启动前）且 **`== 0`**；`worker.join()` + `bus->wait_for_drain()` 后 `CancellationRegistry::active_count() == baseline`。
- [ ] **AC-8（`max_turns` 余量）**：两条新用例显式 `agent.max_turns = 4`（或明确 ≥4 的值并在报告记录），并以 AC-6 的 `stop_reason == "cancelled"` 锁定未触顶 `max_turns` 分支（`:387-397` 优先级高于 `:399`）。
- [ ] **AC-9（旧断言与跨树单源不变）**：`git diff --unified=0 <change-base> -- tests/test_pdk_chat_session_cancel_domain.cpp tests/test_helpers/lc9_cancel_domain.h` 的**删除行计数 == 0**（仅追加）；旧 4 条 `TEST_CASE` 名称仍存在；`assert_cancel_case` 与 `assert_zero_residual` 名称仍存在（未被替代）；`grep -cE '^[[:space:]]*TEST_CASE\(' tests/test_helpers/lc9_cancel_domain.h` **== 0**；`git diff --name-only <change-base> -- examples/` 为空，且 `grep -c '\[lc9\]' examples/pdk_chat_demo/tests/test_agent_harness.cpp >= 2`。
- [ ] **AC-10（抗 flake 复跑）**：`ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure` **rc=0**（20/20 passed），输出存档于验收报告。
- [ ] **AC-11（全量默认门禁）**：`ctest --test-dir build-test -LE must_realllm --output-on-failure` **rc=0**；新 target 在 100% passed 集合内，无新增 skipped 用例。
- [ ] **AC-12（验收报告必含段）**：新报告 `.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md` 必含 5 个标题：**§一** V4 逐子项→证据行映射表（第 5 项「工具执行中」标**已覆盖**并列 2 条新用例名与断言）；**§二** 逐条 AC 命令原文 + 输出摘要；**§三** TSan 结论（实跑或未跑及原因）；**§四** 边界声明（协作式不抢占 / `max_turns` 优先级 / `turn.end == 1` / `result.error_code` 为空 / 零生产 diff / V4 仍 `[ ]`）；**§五** 跨树·构建验证结论（examples 目标对共享头可编译性或未跑原因）。
- [ ] **AC-13（不代勾 · 文本未改）**：`docs/adr/adr-0095-default-loop-path-convergence.md:96` 仍为 `- [ ]`；`grep -c '^- \[x\] \*\*V4' docs/adr/adr-0095-default-loop-path-convergence.md` **== 0**；ADR-0095 相对基线无 diff；报告与提交说明明写「补证完成 ≠ V4 `[x]`，V4 回填由 architect 在验收后执行」。

