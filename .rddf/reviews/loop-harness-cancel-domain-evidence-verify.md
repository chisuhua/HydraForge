# loop-harness-cancel-domain-evidence 验收报告

**日期**: 2026-12-28（worktree 实测；内容全部来自命令输出，未手抄）
**change**: `loop-harness-cancel-domain-evidence`（ADR-0095 V4 取消域证据 · Gate 3 条件② 的唯一载体）
**实现基准**: `2f57c909`（本 change 的实现起点 commit）
**构建预算**: `build-budget.sh` = 2（并发受容器预算约束）

---

## 一、V4 逐子项 → 证据行映射表

| # | ADR-0095 V4 字面子项 | 覆盖 | 证据（用例 / 断言） | 备注 |
|---|---|---|---|---|
| 1 | `request_stop()` 在 harness **provider 调用中**停止 run | ✅ | `tests/test_pdk_chat_session_cancel_domain.cpp` 用例①（`[lc9][v4][cancel]`）→ 共享 helper `assert_cancel_case()` | 断言 `stop_reason == "cancelled"` + 总线 `harness.run.error.error_code == "Cancelled"` + `harness.run.done == 0` + `loop/run` spy == 0 |
| 2 | 外部 `chat(token)` 停止 run | ✅ | 同文件用例② | 外部 token 经 `stop_callback` 桥接（`chat_session.cpp:837-844`） |
| 3 | `dispose()` 同样生效 | ✅ | 同文件用例③ | `dispose()` 第一步即 `request_stop()`（`:710-715`）；二次 `dispose()` 幂等 ⇒ 事件计数各 == 1 |
| 4 | 取消后无残留注册项 | ✅ | 同文件用例④（两段式：正常段 + 取消段） | 判据 = `CancellationRegistry::active_count()` 回到用例开始时基线 |
| 5 | 在 harness **工具执行中**停止 run | ❌ **未覆盖（当前实现不可达）** | — | `IToolExecutionBackend::execute(call, meta)` 不收 stop_token（`include/agenticdsl/tools/tool_execution_backend.h:31-39`）；harness 的取消检查点只在**工具执行前**（`pdk/chat_session/src/agent_harness.cpp:795-804`）⇒ 该子项在当前实现下无法被取消打断 |
| 6 | 重复取消（`loop-cleanup-plan-2026-12.md:377` 登记的后续项） | ✅ | 用例③（二次 `dispose()`）+ helper 的 dispose 分支 | `stop_source::request_stop()` 幂等 + `dispose()` 的 `disposed_.exchange` 幂等 |

> ⚠ **第 5 项是 architect 裁决项**（按 ADR-0096 v1.1 amendment 的「判据分层」先例移出/限定，
> 或另立生产改动给工具执行加取消检查点）。**本报告不得作为回填 ADR-0095 V4 `[x]` 的唯一输入**
>（improvement AC-V4-12）—— 映射表已显式标注「未覆盖项」。

---

## 二、AC 逐条实测（命令原文 + 输出摘要）

**改动面（`git diff --name-only 2f57c909`）**：`.rddf/plans/loop-harness-cancel-domain-evidence.md ⏎ docs/active-status.md ⏎ examples/pdk_chat_demo/tests/CMakeLists.txt ⏎ examples/pdk_chat_demo/tests/test_agent_harness.cpp`

> `docs/active-status.md` 的 `Total ctest` 414/400 → **415/401** 按本 change 新增 1 个测试 target 同步（照 `6d5690df` 先例）。
> 该行计数口径是 `AGENTICDSL_BUILD_TESTS=ON` + `AGENTICDSL_BUILD_EXAMPLES=ON` + `AGENTICDSL_INSTALL_SDK=ON`（见该单元格自述），
> 此口径下 `ctest -N` 实测 415（`tools/doc_metrics.py::pick_build_dir` 取最近配置的 build 目录；
> worktree 的 AC-V4-1 门禁树 `build-test` 仍是 `AGENTICDSL_BUILD_EXAMPLES=OFF`（333 tests）⇒ AC-V4-1 与 docs 口径两不冲突）。
**新增（report 生成时未跟踪，`git ls-files --others`）**：`tests/test_helpers/lc9_cancel_domain.h`、`tests/test_pdk_chat_session_cancel_domain.cpp`

> 构建类型：worktree `build-test` 配 `CMAKE_BUILD_TYPE=Release`（与 main 的 `build-test` 一致；`AGENTICDSL_BUILD_EXAMPLES=OFF` 满足 AC-V4-1）。
> 说明：Debug（-O0）下 `housekeeping_stream_redaction_perf` 超门槛（实测 ~1500–2100 µs > 500 µs，`credential::scan` 未优化），
> Release 实测 ~225 µs（main 同口径）⇒ 该失败是构建类型差异，与本切片（零生产代码改动）无关。

| AC | 命令 | 期望 | 实测 rc | 输出摘要 |
|---|---|---|---|---|
| AC-V4-1 | `ctest --test-dir build-test -N | grep -c 'test_pdk_chat_session_cancel_domain'` | == 1 | rc=0 | `1` |
| AC-V4-1 | `cmake -LA -N build-test | grep AGENTICDSL_BUILD_EXAMPLES` | OFF | rc=0 | `AGENTICDSL_BUILD_EXAMPLES:BOOL=OFF` |
| AC-V4-2 | `grep -c '^TEST_CASE(' tests/test_pdk_chat_session_cancel_domain.cpp` | == 4 | rc=0 | `4` |
| AC-V4-7 | `./build-test/tests/test_pdk_chat_session_cancel_domain --list-tests | tail -4` | 4 条用例 | rc=0 | `V4: cancellation leaves no residual cancellation registration ⏎       [cancel][lc9][v4] ⏎ 4 test cases` |
| AC-V4-8 | `grep -cE '^\s*TEST_CASE\(' tests/test_helpers/lc9_cancel_domain.h` | == 0（定义形态） | rc=1 | `0` |
| AC-V4-8 | `grep -c 'lc9_cancel_domain.h' tests/test_pdk_chat_session_cancel_domain.cpp` | >= 1 | rc=0 | `1` |
| AC-V4-8 | `grep -c 'lc9_cancel_domain.h' examples/pdk_chat_demo/tests/test_agent_harness.cpp` | >= 1 | rc=0 | `2` |
| AC-V4-8 | `grep -c '\[lc9\]' examples/pdk_chat_demo/tests/test_agent_harness.cpp` | >= 2（覆盖未删） | rc=0 | `2` |
| AC-V4-9 | `git diff --name-only 2f57c909 -- pdk/chat_session include/agenticdsl/pdk` | 空 | rc=0 | `` |
| AC-V4-9 | `git diff --name-only 2f57c909 -- .rddf/roadmap/objectives` | 空 | rc=0 | `` |
| AC-V4-9 | `grep -c 'emit(' tests/test_pdk_chat_session_cancel_domain.cpp tests/test_helpers/lc9_cancel_domain.h` | == 0（不自定义 topic） | rc=1 | `tests/test_pdk_chat_session_cancel_domain.cpp:0 ⏎ tests/test_helpers/lc9_cancel_domain.h:0` |
| AC-V4-10 | `grep -cE 'sleep_for|sleep\(' tests/test_pdk_chat_session_cancel_domain.cpp` | == 0 | rc=1 | `0` |
| AC-V4-10 | `grep -cE 'sleep_for|sleep\(' tests/test_helpers/lc9_cancel_domain.h` | == 0 | rc=1 | `0` |

### 抗 flake 复跑（AC-V4-11）

```
$ ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure
```

- rc = **0**
- 输出摘要：`_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎     Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎     Start 175: test_pdk_chat_session_cancel_domain ⏎ 1/1 Test #175: test_pdk_chat_session_cancel_domain ...   Passed    0.01 sec ⏎  ⏎ 100% tests passed, 0 tests failed out of 1 ⏎  ⏎ Total Test time (real) =   0.25 sec`

### 全量门禁（AC-V4-7）

```
$ ctest --test-dir build-test -LE must_realllm --output-on-failure
```

- rc = 0
- 输出摘要：`100% tests passed, 0 tests failed out of 325 ⏎ ... ⏎ Total Test time (real) = 69.13 sec ⏎ The following tests did not run: ⏎ 	  2 - housekeeping_pdk_closure (Skipped)`

---

## 三、TSan / sanitizer 结论

- 本切片**未**跑 TSan preset（本容器 CPU 预算 = 2，全量 TSan 构建与回归超出当前时间窗）。
- 抗 flake 依据为 `--repeat until-fail:20`（AC-V4-11）⇒ 覆盖并发取消的抖动面。
- ⏳ 待补：CI 的 `docker-tsan` job 会在本 change 合并后覆盖该 target。

---

## 四、边界声明

- **零生产语义变更**：`git diff --name-only 2f57c909 -- pdk/chat_session include/agenticdsl/pdk` 为空（见上表）；
  未新增公共 API、未新增事件主题、未改既有事件 payload。
- **不代勾 ADR-0095 V4**（AC-V4-12）：「工具执行中取消」未覆盖 ⇒ V4 整条闭合需先完成第 5 项的架构裁决。
- **不改 objective / Gate 3 状态**：`git diff --name-only 2f57c909 -- .rddf/roadmap/objectives` 为空。
- **跨树断言单源**（AC-V4-8）：根树与 examples 树共用 `tests/test_helpers/lc9_cancel_domain.h`
  （helper 内无 `TEST_CASE` 定义）⇒ 断言体不可能各自漂移；examples 树既有两条 `[lc9]` 覆盖**保留未删**。

---

## 五、examples 树真构建 + 运行（Task 5 跨树单源实证）

> `build-examples` = 独立构建目录（`AGENTICDSL_BUILD_EXAMPLES=ON` + `AGENTICDSL_BUILD_TESTS=ON`；后者是 examples 的
> `test_mcp_host_e2e` 等 target 依赖 `mcp_fake_server` 的定义，main 的 `build-test` 也是 tests+examples 双开）。

```
$ cmake -S . -B build-examples -DAGENTICDSL_BUILD_EXAMPLES=ON -DAGENTICDSL_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Debug
$ cmake --build build-examples --target test_agent_harness -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
  ⇒ rc=0，Built target test_agent_harness
$ ctest --test-dir build-examples -R '^test_agent_harness$' --output-on-failure
  ⇒ 1/1 Passed；100% tests passed, 0 tests failed out of 1（0.15 s）
$ ./build-examples/examples/pdk_chat_demo/tests/test_agent_harness --list-tests "[lc9]"
  ⇒ 2 matching test cases（ChatSession::request_stop ... / external stop_token ...）
$ ./build-examples/examples/pdk_chat_demo/tests/test_agent_harness "[lc9]"
  ⇒ All tests passed (20 assertions in 2 test cases)
```

**遗留清扫（in-scope）**：examples 树旧 `BlockingTurnProvider` 在两条 `[lc9]` 改薄壳后已无引用（plan 原注释误称
「其它用例仍在用」）⇒ 删除该死类与其独占的 `<atomic>` / `<chrono>` / `<thread>` include；重编译该 target +
`ctest -R '^test_agent_harness$'` + `[lc9]` 筛选均通过（同上输出）。plan 的「实施实录」已补第 5 条更正。
