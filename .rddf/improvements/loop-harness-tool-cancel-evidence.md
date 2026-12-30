# loop-harness-tool-cancel-evidence

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: tooling-debt
**主题**: ADR-0095 V4 工具执行中协作式取消的根树证据（补证切片 · 零生产改动）
**Baseline items**: （无）

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-30：V4 工具执行中协作式取消根树补证切片归档 —— 实现 commit `0d784162`（根树 `tests/test_pdk_chat_session_cancel_domain.cpp` +2 条 `[lc9][v4][cancel][tool]` 用例 + 共享 helper `tests/test_helpers/lc9_cancel_domain.h` 仅追加并列 `run_tool_cancel_case`/`assert_tool_cancel_case`/阻塞型 contextual `demo/block`；零生产改动）；验收报告 `.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md`（13/13 AC 机判通过，402/402 `-LE must_realllm`，20/20 repeat，TSan 0 race）；归档 `openspec/changes/archive/2026-12-30-loop-harness-tool-cancel-evidence/`；**ADR-0095 V4 仍 `[ ]` —— 回填由 architect 在验收后执行（AC-13）**）

## metis 结论（2026-12-29 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 表面是「+2 条 `TEST_CASE`」，实为**为 Gate 3 条件② 补最后一块可在默认 CI 判定的事实证据**（V4 才算具备由 architect 改 `[x]` 的前提，但 ≠ Gate 3 已打开）；并消除一处跨文档张力：ADR-0096 V2 已勾 `[x]` 并称「工具中」已闭合，而 ADR-0095 V4 的对应证据此前只在 examples 树（CI 不构建）与只看取消信号的同级测试里。第三重意图是**不重开生产观察基线**（阶段 A 观察窗在累计，改 `pdk/`/`IToolExecutionBackend` 会扰动基线）。第四重是**把协作式语义的可测边界固定下来**：不证明抢占不配合工具，也不把 `max_turns` 末轮优先级误记为 L-C9 | 采纳：AC-13 锁「不代勾、V4 仍 `[ ]`、由 architect 验收后回填」；AC-1 锁零生产/零 ADR/零 objective diff；AC-13 的边界声明段写「协作式不抢占」 |
| 歧义（P0） | ① `assert_cancel_case()` **不可复用**（`tests/test_helpers/lc9_cancel_domain.h:305` 断言 `provider_cancelled`，工具中取消场景该字段为 false ⇒ 复用假红；改旧断言体则破跨树单源）；② 工具轮 `harness.turn.end` 为 **1** 而非 0（工具批次返回后仍发 `agent_harness.cpp:954-959`）；③ `harness.run.error` 精确形态 = 计数 1 + `error_code=="Cancelled"` + message `"harness: cancelled before turn"`（`:399-406`），**不得**断言 `result.error_code` 非空/等于 `"Cancelled"`（`out.error_code` 未赋值）；④ 「工具侧观测到取消」须锁 `ctx.cancel_token.stop_requested()` 为真（非「工具已返回」）；⑤ 「工具执行中」须证明取消发生在工具进入后、返回前（`tool_started` → 触发取消 → `stop_callback` 唤醒 → `join`）；等待超时须 FAIL，不得 SKIP/静默 | ①→AC-9（新增并列断言函数，旧函数与旧 4 用例体逐字节不动）；②→AC-6（`turn.end==1`）；③→AC-6；④⑤→AC-5 |
| 歧义（P1） | ① `max_turns` 优先级：`:387-397` 先于 `:399` ⇒ 触顶当轮返回 `ok=true`/`stop_reason="max_turns"`；② 注册项基线须在 worker 启动前采（且额外断言 `baseline==0`）；③ `session.disconnected` 依 trigger 分叉（`request_stop()` 发一次 `chat_session.cpp:692-704`，外部 token 桥接不发 `:837-844`）；④ examples 树是否同步新增薄壳；⑤ 「不改旧 4 条用例断言体」的判据形态 | ①→AC-8（显式 `max_turns=4` 且断 `stop_reason=="cancelled"`）；②→AC-7；③→AC-5（不断言 disconnected，或按 trigger 分支）；④→AC-9（examples 零改动、仅共享头追加 inline）；⑤→AC-9（删除行计数 == 0） |
| AI slop 风险 | ① 把 `saw_cancel` / `success==false` 当 run 级断言（无法区分「真取消」与「其他失败」）；② 照抄 `test_meta_loop_bridge.cpp:1310` / `tests/test_chat_session_llm_scope.cpp:404-406` 的 `sleep_for` 轮询 ⇒ flake；③ `>=` 或模糊匹配冒充断言；④ 超时即 `SUCCEED()`/`SKIP()` 式伪绿；⑤ 复用旧 `assert_cancel_case` 后去改 `provider_cancelled` 语义 ⇒ 跨树漂移；⑥ 写 `turn.end==0` 逼实现弱化断言；⑦ 头文件里写 `TEST_CASE`/非 inline 全局（ODR/撞名，`lc9_cancel_domain.h:4` 明禁）；⑧ 「取消语义正确」式不可判定表述；⑨ 减断言/打 `[.]`/`SKIP`/`must_realllm` 凑绿 | AC-4（禁 sleep + 须 cv/stop_callback）、AC-6（精确值/计数）、AC-3（禁豁免标签）、AC-9（helper 无 TEST_CASE、删除行 0）；「边界与夹具约束」段写死超时即 FAIL |
| 缺失的验收标准 | 缺：范围锁 / 注册存在性 / 豁免标签 / 禁 sleep / 工具侧断言 / 精确 run 级断言 / 基线残留 / `max_turns` 余量 / 旧断言单源 / 抗 flake 复跑 / 全量门禁 / 报告必含段 / 不代勾 | 落为 **AC-1..AC-13**（逐条可机判，命令级） |
| 边界情况 | 取消早于工具启动（工具不启动 ⇒ `tool_started` 超时，须 FAIL）；取消晚于工具返回（须 `tool_saw_cancel` + `generate_calls==1` + `turn.end==1` 锁时序）；停止态先于 `stop_callback` 注册（谓词式 `wait_for`）；超时被当正常返回；并行工具批次（`execute_tool_calls` 固定 `parallel=true`）；非 contextual 工具拿不到 `ctx`（`registry.cpp:221-224`）；`max_turns==1` 优先级；`session.disconnected` 非对称；事件异步须 `bus->wait_for_drain()`；provider 二次调用（须断言 `generate_calls==1` + 第二段哨兵文本）；`result.error_code` 为空；examples 目标仍须可编译；`dispose()` 与取消并发不在本切片 | 写入「边界与夹具约束」段并映射到 AC-1..AC-13 |
| 建议修改 | P0 4 条 / P1 4 条 / P2 2 条 | P0 全采纳（AC-5/6/9、AC-1..4）；P1 全采纳（AC-8/7/9/12、P1-3 落 AC-12 §五、P1-4 落 Impact 依赖）；P2 全采纳（AC-9 追加 inline 且不改 `CancelTrigger`/`CancelObservations` 布局；AC-12 §三 TSan 诚实记录） |

## Why

**要解决什么问题**：ADR-0095 §五 **V4** 的字面含「在 harness **工具执行中**停止 run」。V4 取消域证据切片
（`loop-harness-cancel-domain-evidence`，实现 commit `a3a53ebe`，验收报告
`.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`）把该子项判为**不可达**（依据只取 2 参
`execute(call, meta)` 不收 stop_token + harness 取消检查点只在工具执行**前** `agent_harness.cpp:795-804`）
⇒ V4 整条无法闭合 ⇒ **Gate 3 条件②**（「取消无回归（ADR-0095 V4 证据）」）缺这一环 ⇒ 阶段 B 放行被卡。

**「不可达」已被实测推翻（architect 裁决 2026-12-29，`.rddf/reviews/adr-0095-v4-tool-cancel-ruling.md`）**：取消 token
经 `RunScope.cancel_token`（`pdk/chat_session/src/chat_session.cpp:830`）→ `ToolCallContext.cancel_token`
（`pdk/chat_session/src/agent_harness.cpp:860` → `include/agenticdsl/tools/tool_call_executor.h:401,432`）**已贯通至工具**，
且工具批次返回后由下一 turn 检查点（`pdk/chat_session/src/agent_harness.cpp:398-407`）以 `stop_reason="cancelled"` +
`harness.run.error`(`error_code=Cancelled`) 停止 run；三条取消入口同源（`chat_session.cpp:692-701` `request_stop()` /
`:710-715` `dispose()` 第一步 / `:837-844` 外部 token 桥接同一 `source->request_stop()`）。裁决 = **不移出、不设
future tracker**（移出会把可达回归从 CI 机械门禁降级为无人读约定、降低 `L-C9`/D4 强度）⇒ **本切片就是闭合该证据链的载体**。

**为什么现在做（时限）**：证据缺口必须**在 Gate 3 放行评审前**闭合（否则评审现场会同时读到 objective 的
「不可达…移出/限定」与 ADR-0095 `:96`「确认为可达」⇒ 矛盾复活，视为材料不全）。阶段 B 窗口在 2027-01
⇒ 本切片不占关键路径，但**越晚做越容易与阶段 B 的翻转 commit 混批**（T2 明文只准翻 3 处常量）。

**证据链现在断在哪（实测）**：根树已有 token 透传与 worker 取消的机制用例
（`tests/test_chat_session_llm_scope.cpp:168-214,388-435`），但**只断 `saw_cancel` 与零残留**，未断
`result.success == false` / `stop_reason == "cancelled"` / `harness.run.error` 计数 / `harness.run.done == 0`；
根树**没有**「工具执行中外部 `chat(token)`」用例；examples 树虽有端到端用例
（`examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:1295-1352,1744-1797`），但 **CI 默认不构建 examples 树**
（`AGENTICDSL_BUILD_EXAMPLES=OFF`，`CMakeLists.txt:7`）⇒ 不能当门禁证据。

## What Changes

**In Scope（只做测试）**：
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

**Out of Scope（明确不做）**：
- **零生产改动**：不动 `pdk/`、`src/`、`include/`；不动 `IToolExecutionBackend`（其 3 参 additive 重载已足够）；
  不新增 `ErrorCode` 枚举值。
- **不改 ADR 判据文本**：不改 ADR-0095 的任何 V 条目文本（V4 判据句由 architect 在补证闭合后单独回填勾选）。
- 不改 Gate 3 四条件文本；不碰 T1 / T2 与 demo 既有 pin；不落 `max_turns` 优先级改动；
  不给不配合 `ctx.cancel_token` 的工具体做抢占（协作式语义不变）。
- 不动 examples 树薄壳（共享 helper ⇒ 两树断言体自动单源）；不新建 openspec change（由 rdd-builder P0 创建）。

## 关键场景

1. **工具执行中 `request_stop()` 取消**：harness 路径（`enable_turn_loop=true` + L3 provider + 能力位 `true`）下，provider 第 1 轮返回一次工具调用 ⇒ harness 进入 `execute_tool_calls` ⇒ 阻塞型 contextual 工具（经 `register_tool_function_contextual` 注册 ⇒ 拿得到 `ctx.cancel_token`）进入后置位 `tool_started`；此时 `request_stop()` 触发 ⇒ 工具侧 `std::stop_callback` 被唤醒并记 `saw_cancel` ⇒ 工具批次返回 ⇒ 下一 turn 的取消检查点（`agent_harness.cpp:399-407`）以 `stop_reason="cancelled"` + `harness.run.error`（`error_code=Cancelled`）早退 ⇒ `chat()` 返回 `success == false`。
2. **工具执行中外部 `chat(token)` 取消**：同上，但取消由调用方传入的 `std::stop_token` 触发（经 `std::stop_callback` 桥接到同一 source ⇒ 同一 `RunScope.cancel_token`）⇒ 断言集合与场景 1 一致。
3. **run 级取消形态**：两条用例各断言 `stop_reason == "cancelled"`（且 `!= "max_turns"`）、`harness.run.error` 计数 == 1 且 `error_code == "Cancelled"`、`error_message` 含 `"cancelled before turn"`、`harness.run.done` 计数 == 0、`harness.turn.end` 计数 == 1（`decision == "tool_call"`）、provider `generate_calls == 1`（第 2 次为哨兵 ⇒ 取消检查点失效即红）、`loop/run` spy == 0。
4. **注册项零残留**：每条用例在 worker 启动前采样 `registry_baseline`（== 0）；`worker.join()` + `bus->wait_for_drain()` 后 `CancellationRegistry::active_count()` 回到基线。
5. **边界：协作式不抢占 + `max_turns` 末轮优先级**：本切片只承诺**配合** `ctx.cancel_token` 的工具被唤醒，不承诺抢占不配合的工具线程；`max_turns` 显式留余量（`agent.max_turns = 4`）—— `agent_harness.cpp:387-397` 的 `max_turns` 判定**先于** `:399` 的取消检查 ⇒ 工具批次恰为末轮时表现为 `max_turns` 而非 `cancelled`（既有语义边界，不在本切片偷改）。
6. **不代勾**：补证完成 ≠ V4 `[x]` —— ADR-0095 `:96` 保持 `- [ ]`，回填由 architect 在验收后执行（AC-13）。

## Acceptance Criteria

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

## 边界与夹具约束（必须遵守）

- **断言函数并列新增**：`assert_tool_cancel_case`（或等价名）—— **不**复用/改写 `assert_cancel_case`
  （其 `provider_cancelled` 断言在工具中取消场景为 false）；旧 4 条用例与旧断言函数体**逐字节不动**。
- **时序**：先等 `tool_started`（谓词式 `wait_for`，有界超时；超时即 FAIL）→ 触发 `request_stop()` /
  外部 `chat(token)` → 工具的 `std::stop_callback` 唤醒并记 `saw_cancel` → `worker.join()` → `bus->wait_for_drain()`。
- **阻塞工具**须用 `condition_variable` + `std::stop_callback`（**禁** `sleep_for` 轮询）；须经
  `register_tool_function_contextual` 注册（非 contextual 退回 `call_tool` 拿不到 `ctx.cancel_token`，
  `src/common/tools/registry.cpp:221-224`）；metadata 须完整（避免 `build_tool_declarations(strict=true)` 提前失败）。
- **`max_turns`**：显式 `agent.max_turns = 4`（≥4 留一 turn 余量）—— `agent_harness.cpp:387-397` 的 `max_turns`
  判定**先于** `:399` 的取消检查 ⇒ `max_turns==1` 会返回 `stop_reason="max_turns"`。
- **run 级期望值**：`stop_reason == "cancelled"`、`harness.run.error` 计数 == 1 且 `error_code == "Cancelled"`、
  `error_message` 含 `"cancelled before turn"`、`harness.run.done == 0`、`harness.turn.end == 1`（工具轮，
  `decision == "tool_call"`）、`provider generate_calls == 1`、`loop/run` spy == 0。
  **禁止**断言 `result.error_code` 非空（`:399-406` 不赋值）。**不要**断言 `session.disconnected`（依 trigger 分叉）。
- **provider 第二段**设为哨兵（被调用即失败），防取消检查点失效后静默进第二轮。
- **共享头文件**：`tests/test_helpers/lc9_cancel_domain.h` 只追加 **inline** 函数/类型，**不得**出现 `TEST_CASE`
  定义（两树独立 Catch2 二进制 ⇒ 撞名/ODR）；不改既有 `CancelTrigger` / `CancelObservations` 语义与布局。
- **examples 树**（`examples/**`）**零改动**；须保证 examples 目标（`AGENTICDSL_BUILD_EXAMPLES=ON`）仍可编译
  （`test_agent_harness.cpp:19` 含该头）。
- **本切片不碰**：`src/` / `pdk/` / `include/` / `tests/CMakeLists.txt` / `CMakeLists.txt`、ADR-0095 任何判据句、
  Gate 3 四条件文本、T1/T2、demo pin、`dispose()` 取消路径。

## Capabilities

- **「工具阶段取消回归」从「默认门禁里不可判定」变成「可判定」**：现为 examples 树专有（CI 不构建）+ 根树仅断
  `saw_cancel` ⇒ 阶段 B 把 harness 翻成默认 turn loop 时，工具阶段的取消语义**没有 CI 守卫**；本切片把它变成根树
  `build-test` 默认门禁里的 **run 级断言**（`success`/`stop_reason`/事件计数/`harness.run.done`/provider 调用数不增/
  注册项回基线）。
- **V4 的闭合判据从「不可达（误判）」变成「可达（协作式取消）+ 根树证据链闭合」**：ADR-0095 V4 的可勾选状态由此具备
  机械依据（不再靠人读 future tracker）。
- **「协作式取消」的边界被写进守卫**：工具侧观测到取消 + run 级早退 + 事件计数三项同时成立 ⇒ 未来若有人在工具执行里
  悄悄去掉 token 透传或检查点，**门禁直接红**，而不是等阶段 B 放行评审时靠人读文档发现。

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
