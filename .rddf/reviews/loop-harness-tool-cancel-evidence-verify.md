# loop-harness-tool-cancel-evidence 验收报告

**日期**: 2026-12-30（实测；内容全部来自命令输出，未手抄）
**change**: `loop-harness-tool-cancel-evidence`（ADR-0095 V4「工具执行中停止 run」补证切片 · Gate 3 条件② 的最后一块**可机判**证据）
**实现基线**: `c2d0e048`（本 change 的实现起点 commit = worktree 建树点 = 本次实现提交之前的 main `HEAD`）
**执行位置**: worktree `/workspace/main/HydraForge/.rddf/wt/loop-harness-tool-cancel-evidence`（分支 `openspec/loop-harness-tool-cancel-evidence`）
**构建预算**: `build-budget.sh` = 2（并发受容器预算约束）
**范围**: **零生产改动**（不碰 `src/` / `pdk/` / `include/` / `examples/` / CMake / `docs/adr/**`）

---

## 一、V4 逐子项 → 证据行映射表

| # | ADR-0095 V4 字面子项 | 覆盖 | 证据（用例 / 断言） | 备注 |
|---|---|---|---|---|
| 1 | `request_stop()` 在 harness **provider 调用中**停止 run | ✅（既有，本切片未改） | `tests/test_pdk_chat_session_cancel_domain.cpp` 用例① → 共享 helper `assert_cancel_case()` | 根树既有证据（`loop-harness-cancel-domain-evidence`，commit `a3a53ebe`） |
| 2 | 外部 `chat(token)` 停止 run（**provider 调用中**） | ✅（既有，本切片未改） | 同文件用例② | 外部 token 经 `stop_callback` 桥接（`chat_session.cpp:837-844`） |
| 3 | `dispose()` 同样生效 | ✅（既有，本切片未改） | 同文件用例③ | `dispose()` 第一步即 `request_stop()`（`chat_session.cpp:710-715`）；二次 `dispose()` 幂等 ⇒ 事件计数各 == 1 |
| 4 | 取消后无残留注册项 | ✅（既有，本切片未改） | 同文件用例④（两段式：正常段 + 取消段） | 判据 = `CancellationRegistry::active_count()` 回到用例开始时基线 |
| 5 | 在 harness **工具执行中**停止 run | ✅ **已覆盖（本切片新增）** | **用例⑤**「V4: request_stop() cancels a tool that is executing」+ **用例⑥**「V4: external stop_token cancels a tool that is executing」⇒ 并列断言体 `assert_tool_cancel_case()`（`tests/test_helpers/lc9_cancel_domain.h:658`） | 工具侧：`tool_started` / `tool_saw_cancel` / `ctx.cancel_token.stop_possible()` / `stop_requested()`；run 级：`stop_reason=="cancelled"`（且 `!= "max_turns"`）、`harness.run.error` 计数 == 1 且 `error_code=="Cancelled"`、`error_message` 含 `"cancelled before turn"`、`harness.run.done == 0`、`harness.turn.end == 1` 且 `decision=="tool_call"`、provider `generate_calls == 1`、`loop/run` spy == 0、`result.error_code` 为空串、注册项回基线 |
| 6 | 重复取消（`loop-cleanup-plan-2026-12.md:377` 登记的后续项） | ✅（既有，本切片未改） | 用例③（二次 `dispose()`）+ helper 的 dispose 分支 | `stop_source::request_stop()` 幂等 + `dispose()` 的 `disposed_.exchange` 幂等 |

> ✅ **第 5 项由「未覆盖」转为「已覆盖」**（本切片的核心交付）：取消链路实测贯通 ⇒
> `RunScope.cancel_token`（`pdk/chat_session/src/chat_session.cpp:830`）
> → `AgentHarness::run` 的 `scope`（`:944`）
> → `execute_tool_calls(..., scope->cancel_token, ...)`（`pdk/chat_session/src/agent_harness.cpp:860`）
> → `ToolCallContext.cancel_token`（`include/agenticdsl/tools/tool_call_executor.h:401,432`）
> → 工具侧 `std::stop_callback`（协作式唤醒）
> → 工具批次返回后由**下一 turn 的取消检查点**停止 run（`agent_harness.cpp:399-407`：`stop_reason="cancelled"` + `harness.run.error`(`error_code=Cancelled`) + `error_message="harness: cancelled before turn"`）。
> ⚠ **本报告仍不构成 ADR-0095 V4 `[x]` 的回填依据**：补证完成 ≠ V4 闭合，**回填由 architect 在验收后执行**（AC-13；ADR-0095 `:96` 判据句与④原文**逐字未改**）。

---

## 二、AC 逐条实测（命令原文 + 输出摘要）

**改动面**（`git diff --name-only c2d0e048`）：

```
.rddf/improvements/loop-harness-tool-cancel-evidence.md   （补 `## 关键场景` 段 —— P0 生成器 5 段输入契约缺项）
.rddf/plans/loop-harness-tool-cancel-evidence.md          （新增）
.rddf/roadmap/objectives/objective-loop-runtime-hardening.md （§11 台账 +1 行）
.rddf/reviews/loop-harness-tool-cancel-evidence-verify.md （新增 —— 本报告）
openspec/changes/loop-harness-tool-cancel-evidence/proposal.md （新增 —— P0 生成）
openspec/changes/loop-harness-tool-cancel-evidence/tasks.md    （新增 —— P1 生成）
tests/test_helpers/lc9_cancel_domain.h                    （**仅追加** +375 行 / 删除 0 行）
tests/test_pdk_chat_session_cancel_domain.cpp             （**仅追加** +25 行 / 删除 0 行）
```

> ⚠ **AC-1 的口径说明（诚实边界）**：AC-1 的 `git diff --name-only <base> -- src/ pdk/ include/ tests/CMakeLists.txt CMakeLists.txt examples/ docs/adr/ .rddf/roadmap/objectives/` **锁集里含 `.rddf/roadmap/objectives/`**，而 AC-1 自身的散文（"仅改动（或新增）`tests/...` 与 `tests/...`，另加新验收报告与 **objective §11 台账登记**"）、improvement 的 **In Scope** 与 **Impact** 三处都把「objective §11 台账登记」列为本切片的**产出物**；
> 且 objective §11 台账 2026-12-29 行明文要求「objective §10『V4 取消域证据』条的纠正指针与**本台账行须在 Gate 3 放行评审前落盘**（与补证切片 `loop-harness-tool-cancel-evidence` 同批或更早）」。
> ⇒ 本切片的执行口径 = **AC-1 锁集去掉 `.rddf/roadmap/objectives/` 后为空**（生产面零改动），objective §11 台账 +1 行按 AC-1 散文 / In Scope / Impact / §11 约束落盘。**此项是 AC-1 内部的文本张力，不是实现越界** —— 生产面（`src/` / `pdk/` / `include/` / CMake / `examples/` / `docs/adr/`）零改动是硬判据且已满足。

| AC | 命令 | 期望 | 实测 rc | 输出摘要 |
|---|---|---|---|---|
| AC-1 | `git diff --name-only c2d0e048 -- src/ pdk/ include/ tests/CMakeLists.txt CMakeLists.txt examples/ docs/adr/` | 空 | rc=0 | ``（空） |
| AC-2 | `ctest --test-dir build-test -N \| grep -c test_pdk_chat_session_cancel_domain` | == 1 | rc=0 | `1` |
| AC-2 | `grep -c '^TEST_CASE(' tests/test_pdk_chat_session_cancel_domain.cpp` | == 6 | rc=0 | `6` |
| AC-2 | `./build-test/tests/test_pdk_chat_session_cancel_domain --list-tests` | 6 条用例 | rc=0 | 见下方「注册存在性」输出 |
| AC-3 | `grep -nE '\[[.]\]\|\[!shouldfail\]\|\[!mayfail\]\|must_realllm\|\bSKIP\(' tests/test_pdk_chat_session_cancel_domain.cpp tests/test_helpers/lc9_cancel_domain.h \| wc -l` | == 0 | rc=0 | `0` |
| AC-3 | `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain` | 非 skipped | rc=0 | `1/1 Test #252 ... Passed`（无 `Skipped`） |
| AC-4 | `grep -nE 'sleep_for\|sleep\(\|usleep\|nanosleep\|this_thread::sleep' tests/test_pdk_chat_session_cancel_domain.cpp tests/test_helpers/lc9_cancel_domain.h \| wc -l` | == 0 | rc=0 | `0` |
| AC-4 | `grep -c 'stop_callback' tests/test_helpers/lc9_cancel_domain.h` | >= 1 | rc=0 | `8` |
| AC-4 | `grep -c 'condition_variable' tests/test_helpers/lc9_cancel_domain.h` | >= 1 | rc=0 | `6` |
| AC-4 | `grep -c 'register_tool_function_contextual' tests/test_helpers/lc9_cancel_domain.h` | >= 1 | rc=0 | `2` |
| AC-5 / AC-6 / AC-7 / AC-8 | `./build-test/tests/test_pdk_chat_session_cancel_domain` | 全绿 | rc=0 | `All tests passed (82 assertions in 6 test cases)`；断言清单见下表 |
| AC-8 | `grep -n 'max_turns' tests/test_helpers/lc9_cancel_domain.h` | 显式 4 | rc=0 | `tests/test_helpers/lc9_cancel_domain.h:544:    agent_cfg.max_turns = 4;` |
| AC-9 | `git diff --unified=0 c2d0e048 -- tests/test_pdk_chat_session_cancel_domain.cpp tests/test_helpers/lc9_cancel_domain.h \| grep -c '^-[^-]'` | == 0 | rc=1 | `0`（仅追加） |
| AC-9 | `grep -cE '^[[:space:]]*TEST_CASE\(' tests/test_helpers/lc9_cancel_domain.h` | == 0 | rc=1 | `0` |
| AC-9 | `grep -c 'assert_cancel_case' tests/test_helpers/lc9_cancel_domain.h` / `grep -c 'assert_zero_residual' …` | 仍存在 | rc=0 | `3` / `1`（旧断言体未被替代） |
| AC-9 | `git diff --name-only c2d0e048 -- examples/` | 空 | rc=0 | ``（空） |
| AC-9 | `grep -c '\[lc9\]' examples/pdk_chat_demo/tests/test_agent_harness.cpp` | >= 2 | rc=0 | `2` |
| AC-10 | `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure` | rc=0（20/20） | rc=0 | `100% tests passed, 0 tests failed out of 1`；`Passed` 行计数 == **20**；`Total Test time (real) = 2.34 sec` |
| AC-11 | `ctest --test-dir build-test -LE must_realllm --output-on-failure` | rc=0 | rc=0 | `100% tests passed, 0 tests failed out of 402`；`Total Test time (real) = 200.06 sec`；新 target 在 100% passed 集合内，无新增 skipped 用例 |
| AC-12 | 本报告 | 5 段齐 | — | §一 / §二 / §三 / §四 / §五 齐备 |
| AC-13 | `sed -n '96p' docs/adr/adr-0095-default-loop-path-convergence.md` | 仍 `- [ ]` | rc=0 | `- [ ] **V4 取消（\`L-C9\` 前置）**（部分已证、暂保持未勾：① provider 中 \`request_stop()\`、② 外部 …` |
| AC-13 | `grep -c '^- \[x\] \*\*V4' docs/adr/adr-0095-default-loop-path-convergence.md` | == 0 | rc=1 | `0` |
| AC-13 | `git diff --name-only c2d0e048 -- docs/adr/` | 空 | rc=0 | ``（空；ADR-0095 相对基线**零 diff**） |

### 注册存在性（AC-2 输出原文）

```
$ ./build-test/tests/test_pdk_chat_session_cancel_domain --list-tests
All available test cases:
  V4: request_stop() cancels an in-flight harness provider call
      [cancel][lc9][v4]
  V4: external stop_token cancels an in-flight harness provider call
      [cancel][lc9][v4]
  V4: dispose() cancels an in-flight harness provider call and is idempotent
      [cancel][lc9][v4]
  V4: cancellation leaves no residual cancellation registration
      [cancel][lc9][v4]
  V4: request_stop() cancels a tool that is executing
      [cancel][lc9][tool][v4]
  V4: external stop_token cancels a tool that is executing
      [cancel][lc9][tool][v4]
6 test cases
```

### 新增两条用例的断言清单（AC-5 / AC-6 / AC-7 / AC-8 的机判依据）

共享断言体 `assert_tool_cancel_case()`（`tests/test_helpers/lc9_cancel_domain.h:658-724`）：

| 断言面 | 断言 | 位置 |
|---|---|---|
| 工具侧（AC-5） | `tool_started == true` | `:661` |
| 工具侧（AC-5） | `tool_saw_cancel == true` | `:663` |
| 工具侧（AC-5） | `tool_stop_possible == true`（`ctx.cancel_token.stop_possible()`） | `:665` |
| 工具侧（AC-5） | `tool_stop_requested == true` | `:667` |
| run 级（AC-6） | `provider_generate_calls == 1`（第 2 次为哨兵 ⇒ 取消检查点失效即红） | `:671` |
| run 级（AC-6） | `loop_run_calls == 0` | `:673` |
| run 级（AC-6） | `result.success == false` | `:675` |
| run 级（AC-6） | `result.stop_reason == "cancelled"` | `:677` |
| run 级（AC-6） | `result.stop_reason != "max_turns"`（AC-8：末轮触顶属 `max_turns` 既有语义边界） | `:679` |
| run 级（AC-6） | `harness_run_error_events == 1` | `:681` |
| run 级（AC-6） | `harness_run_error_code == "Cancelled"` | `:683` |
| run 级（AC-6） | `result.error_message` 含 `"cancelled before turn"` | `:685` |
| run 级（AC-6） | `harness_run_done_events == 0` | `:687` |
| run 级（AC-6） | `harness_turn_end_events == 1` | `:689` |
| run 级（AC-6） | `harness_turn_end_decision == "tool_call"` | `:691` |
| run 级（AC-6，**反向护栏**） | `result.error_code.empty()`（取消分支不赋值 ⇒ 不得断言其非空） | `:695` |
| 注册项（AC-7） | `registry_baseline == 0`（worker 启动前采样） | `:699` |
| 注册项（AC-7） | `registry_after == registry_baseline`（join + drain 后回基线） | `:701` |

> **等待超时不判绿**（AC-5 的显式要求）：`wait_started` / `wait_cancel` 超时**不**判绿 ——
> ① `run_tool_cancel_case` 的 `wait_started` 超时 ⇒ 提前返回且 `tool_started == false` ⇒ `:661` 的 `CHECK` **必红**；
> ② 工具内 `wait_cancel` 超时 ⇒ 工具**照常返回**（`{"ok":true,"saw_cancel":false}`）⇒ run 走完（provider 第 2 轮哨兵被消费）⇒ `:671` / `:663` 两条断言**必红**。
> ⇒ **无 `SKIP` / 无 `[.]` / 无 `SUCCEED()` 占位**（AC-3 的 grep 计数 == 0 已复核）。

### 抗 flake 复跑（AC-10 输出原文）

```
$ ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure
    Start 252: test_pdk_chat_session_cancel_domain
    Test #252: test_pdk_chat_session_cancel_domain ...   Passed    0.10 sec
    … （共 20 轮，每轮 1 行 `Passed`）
1/1 Test #252: test_pdk_chat_session_cancel_domain ...   Passed    0.10 sec

100% tests passed, 0 tests failed out of 1

Total Test time (real) =   2.34 sec
```

- rc = **0**；`Passed` 行计数 == **20**（20/20 passed）。

### 全量默认门禁（AC-11 输出原文）

```
$ ctest --test-dir build-test -LE must_realllm --output-on-failure
…
402/402 Test #416: test_event_log_query_perf ..........................   Passed    0.92 sec

100% tests passed, 0 tests failed out of 402

Total Test time (real) = 200.06 sec
```

- rc = **0**；402/402 PASS（ctest 目标总数 416；`-LE must_realllm` 排除 14 个真 LLM target）。
- 新 target `test_pdk_chat_session_cancel_domain`（#252）在 100% passed 集合内；**无新增 skipped 用例**。

---

## 三、TSan / sanitizer 结论

- **实跑**（不是「未跑」）：`build/tsan`（`cmake -DCMAKE_BUILD_TYPE=Debug -DAGENTICDSL_ENABLE_TSAN=ON -DAGENTICDSL_BUILD_TESTS=ON`，独立构建目录）下构建 `test_pdk_chat_session_cancel_domain` 并实跑：

```
$ ./build/tsan/tests/test_pdk_chat_session_cancel_domain
…
All tests passed (82 assertions in 6 test cases)
rc=0
```

- **TSan 报告数 == 0**（无 `WARNING: ThreadSanitizer` 输出；rc=0）。
- 覆盖对象 = 本切片**新增的 2 条用例 + 共享 helper 的并发面**（工具线程 ↔ 测试线程 ↔ `stop_callback` 回调线程 ↔ `bus` 事件采集线程）。共享 helper 里新引入的共享状态（`BlockingToolState` 的 `mu` / `cv` / 四个 bool）全部在 `mu` 保护下读写；`collect()` 读工具侧状态时持 `tool_state->mu`。
- 抗 flake 依据 = `--repeat until-fail:20`（AC-10）。
- ⚠ 未跑 ASan（全量 ASan 构建与回归超出本容器 CPU 预算 = 2 的时间窗）⇒ 由 CI 的 `asan` preset 承担。

---

## 四、边界声明

- **零生产语义变更**：`git diff --name-only c2d0e048 -- src/ pdk/ include/ tests/CMakeLists.txt CMakeLists.txt examples/ docs/adr/` 为空；未新增公共 API、未新增事件主题、未改既有事件 payload、未新增 `ErrorCode` 枚举值。
- **协作式语义**：本切片只承诺**配合 `ctx.cancel_token` 的工具**被 `std::stop_callback` 唤醒；**不承诺抢占**不配合取消域的工具线程（非 contextual 工具经 `call_tool` 拿不到 `ctx`，见 `src/common/tools/registry.cpp:221-224`）。
- **`max_turns` 优先级**：`agent_harness.cpp:387-397` 的 `max_turns` 判定**先于** `:399` 的取消检查 ⇒ 工具批次恰为末轮时表现为 `max_turns` 而非 `cancelled`（既有语义边界，不在本切片偷改）⇒ 用例显式 `agent.max_turns = 4` 留一 turn 余量，并以 `stop_reason != "max_turns"` 断言锁死。
- **`harness.turn.end == 1`**：工具批次返回后仍会发 `harness.turn.end`（`agent_harness.cpp:954-959`，`decision == "tool_call"`）⇒ 断言写 **1** 而非 0（写 0 会逼实现弱化断言）。
- **`result.error_code` 为空**：取消分支**不赋值** `out.error_code`（`agent_harness.cpp:399-407`）⇒ 断言 `result.error_code.empty()`，**不**断言其非空或等于 `"Cancelled"`。
- **`session.disconnected` 不断言**：该事件由 `ChatSession::request_stop()` 发（`chat_session.cpp:704`）⇒ 外部 `chat(token)` 路径**不发**（依 trigger 分叉）⇒ 本切片不断言该计数。
- **旧断言与跨树单源不变**：两测试文件**仅追加**（删除行计数 == 0）；旧 4 条 `TEST_CASE` 与 `assert_cancel_case` / `assert_zero_residual` 逐字节未动；共享 helper 内**无** `TEST_CASE` 定义（两树是两个独立 Catch2 二进制 ⇒ 同名用例会撞名 / ODR）；examples 树**零改动**（`grep -c '\[lc9\]' examples/pdk_chat_demo/tests/test_agent_harness.cpp` == 2，覆盖未删）。
- **不代勾 ADR-0095 V4**（AC-13）：`docs/adr/adr-0095-default-loop-path-convergence.md:96` 仍为 `- [ ]`，ADR 相对基线**零 diff**。**补证完成 ≠ V4 `[x]`；V4 回填由 architect 在验收后执行。**
- **不改 objective 的 Gate 3 状态**：本切片只在 §11 台账**追加** 1 行（登记本切片落盘），不改 Gate 3 四条件文本与状态判定。

---

## 五、跨树 · 构建验证结论

**跨树单源**：根树 `tests/test_pdk_chat_session_cancel_domain.cpp` 与 examples 树 `examples/pdk_chat_demo/tests/test_agent_harness.cpp` 共用 `tests/test_helpers/lc9_cancel_domain.h`（helper 内无 `TEST_CASE`）⇒ 断言体不可能各自漂移。本切片**新增**的 `assert_tool_cancel_case` 同理为跨树单源（examples 树**本轮不新增薄壳用例** —— 零改动；其编译性由下述目标构建验证）。

**examples 目标对共享头的可编译性**（真构建）：

```
$ cmake --build build-test --target test_agent_harness -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
  ⇒ rc=0，Built target test_agent_harness
$ ctest --test-dir build-test -R '^test_agent_harness$' --output-on-failure
  ⇒ 1/1 Test #13: test_agent_harness ...............   Passed    0.09 sec
  ⇒ 100% tests passed, 0 tests failed out of 1
```

⇒ examples 树（`AGENTICDSL_BUILD_EXAMPLES=ON`）对扩展后的共享头**编译通过且用例全绿**。

**构建配置一致性**：主仓 `build-test` 与 worktree `build-test` 均按
`CMAKE_BUILD_TYPE=Release` + `AGENTICDSL_BUILD_TESTS=ON` + `AGENTICDSL_BUILD_EXAMPLES=ON` + `AGENTICDSL_INSTALL_SDK=ON`
配置（两者一致 ⇒ `docs_drift_audit` / `doc_metrics` 的口径不冲突）。

**门禁执行位置（诚实边界）**：本切片的两文件内容在主仓与 worktree **逐字节相同**（sha256 实测）：

```
48db076aedc0ad1f16b1fa91756168299df7ce319e3d7db53c48cd7db7041486  tests/test_helpers/lc9_cancel_domain.h          （主仓）
48db076aedc0ad1f16b1fa91756168299df7ce319e3d7db53c48cd7db7041486  .rddf/wt/loop-harness-tool-cancel-evidence/tests/test_helpers/lc9_cancel_domain.h（worktree）
963010b73e01c7977bac1a8e507ef8c999a7392c14f16fe64a2d454df9c809c5  tests/test_pdk_chat_session_cancel_domain.cpp   （主仓）
963010b73e01c7977bac1a8e507ef8c999a7392c14f16fe64a2d454df9c809c5  .rddf/wt/loop-harness-tool-cancel-evidence/tests/test_pdk_chat_session_cancel_domain.cpp（worktree）
```

⇒ §二 的全量门禁（402/402）、抗 flake 复跑（20/20）、TSan（82 assertions / 0 race）与 §五 的 examples 目标构建，
**均在与分支内容逐字节相同的主仓工作树上执行**（worktree 的分支携带同一份字节）。
worktree 内另做目标级构建（`test_pdk_chat_session_cancel_domain` + `test_agent_harness`）以确认**分支尖端**可编译可运行。

---

## 六、遗留清扫（in-scope）

- 本切片**无** TODO / FIXME / 半截实现 / 注释掉的代码 / 临时调试日志 / 被 skip 的测试 / 未替换的 mock。
- 共享 helper 新增块内**无**遗留占位符（`TBD` / `TODO` / `implement later` 均为 0）；`grep -c 'TODO' tests/test_helpers/lc9_cancel_domain.h` == 0。
- 本切片**不**新增 `SKIP` / `[.]` / `[!shouldfail]` / `[!mayfail]` / `must_realllm` 标签（AC-3 grep 计数 == 0）。
- 未引入新的临时文件 / 桩 / fallback 分支。
- ⚠ **范围外的历史遗留（仅记录，不在本次顺手改）**：`.rddf/wt/adr-0023-v1-1-subengine-wire-envelope`（上一 slice 的 worktree，
  其分支 `openspec/adr-0023-v1-1-subengine-wire-envelope` 的 tip `52aaeb49` **已是 main 的祖先** ⇒ 内容零丢失）仍留在磁盘上；
  `rddf cleanup` 为**只读列举**命令（不删除）⇒ 是否删除由作者裁决（删除 = 删 worktree 目录 + 已合并分支）。
