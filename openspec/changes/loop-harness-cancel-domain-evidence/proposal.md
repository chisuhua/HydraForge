# loop-harness-cancel-domain-evidence

**ac_sharing**: full
**source_improvement**: loop-harness-cancel-domain-evidence
**siblings**: []

## Why

**要解决什么问题**：ADR-0095 阶段 B（默认翻转 `enable_turn_loop`）的 Gate 3 条件② 要求「取消/兼容矩阵无回归
（ADR-0095 V4 证据）」，而 **ADR-0095 V4 至今 `[ ]` 未勾** ⇒ 阶段 B 的真实前置之一未闭合。

**实现层已具备机制（2026-12-27 实测，非推测）**：
…

> 完整 Why 见 `.rddf/improvements/loop-harness-cancel-domain-evidence.md`

## What Changes

**In Scope**:

- 新增 `tests/test_helpers/lc9_cancel_domain.h`（**纯 fixture + 断言逻辑，文件内不得出现 `TEST_CASE` 定义** ——
  两树是两个独立 Catch2 二进制，同名用例在聚合 runner 下会撞名）：
  - 阻塞型 `ITurnProvider`（`std::condition_variable` + `std::stop_callback` 唤醒，**无 sleep**；
    被取消时返回 `TurnResponse{ok=false, error_message="cancelled"}` 并置 `cancelled=true`）；
  - `loop/run` 计数型 spy（返回 `{"ok":true}`，计数调用次数）—— 根树普通 registry 里 `loop/run` 根本不存在，
    没有这个 spy 就无法区分「harness 取消」与「legacy 失败」；
  - 「跑一条取消用例」的共享函数（装配 fixture → 起 worker → 等 provider started → 触发取消 → join → 断言）。
- 新增 `tests/test_pdk_chat_session_cancel_domain.cpp`（根 `tests/` 树，命中 `tests/CMakeLists.txt` 的
  `^test_pdk_chat_session` 规则 + GLOB 自动注册为独立 ctest target）：**4 条**用例 = V4 覆盖矩阵的 ①~④ + ⑥。
- examples 树 `examples/pdk_chat_demo/tests/test_agent_harness.cpp` 的两条 `[lc9]` 用例改为**薄壳**
  （调用同一 helper，断言体单源 ⇒ 不漂移），并给该 target 增加 `${PROJECT_SOURCE_DIR}/tests/test_helpers`
  include 路径（`PROJECT_SOURCE_DIR` = 仓库根：`examples/pdk_chat_demo/CMakeLists.txt` 无独立 `project()`，
  由根 `CMakeLists.txt` 的 `add_subdirectory` 引入 ⇒ `${PROJECT_SOURCE_DIR}/include` 已在用）。
  ⚠ **不删除**既有覆盖：examples-only 构建（`AGENTICDSL_BUILD_EXAMPLES=ON`）仍跑得到取消回归。
- **不改生产代码、不新增公共 API、不新增事件主题**。
### 不在本提案范围（硬边界）
- **不改** `include/agenticdsl/pdk/chat_session.h` / `pdk/chat_session/src/chat_session.cpp` /
  `include/agenticdsl/pdk/cancellation_registry.h` 的任何生产逻辑（取消域实现已就位，本切片只补证据）；
- **不实现**「工具执行中取消」（当前不可达 ⇒ 架构裁决项，见覆盖矩阵第 5 行）；
- **不勾** ADR-0095 V4 `[x]`、**不改** objective 的 Gate 3 状态行（ADR 判据回填与 gate 状态推进属 architect 侧）；
- 不涉及 `enable_turn_loop` 默认值翻转（那是 T2，Gate 3 四条件齐备后另切片）；
- 不涉及 ADR-0095 兼容矩阵 / V3 弃用信号 / V6 迁移清单（归 `loop-default-path-convergence`）；
- 不做真 LLM 接入（离线确定性用例，不带 `[realllm]` / `must_realllm`）。

### 关键场景

1. **provider 调用中 `request_stop()` 取消**：harness 路径（`enable_turn_loop=true` + L3 provider + 能力位 `true`）下，worker 线程在 provider 调用中被 `request_stop()` 打断 ⇒ provider 侧观测到 `stop_requested()`；`chat()` 返回 `success == false` 且 `stop_reason == "cancelled"`；总线 `harness.run.error` 的 `error_code == "Cancelled"`；`harness.run.done` 计数 == 0；`loop/run` spy 调用数 == 0；`active_count()` 回到基线。
2. **外部 `chat(token)` 取消**：同上，但取消由调用方传入的 `std::stop_token` 触发（经 `std::stop_callback` 桥接到同一 source）⇒ 断言集合与场景 1 一致。
3. **`dispose()` 在途取消 + 幂等**：`dispose()` 在 worker 在途时调用 ⇒ provider 侧观测到取消；`result.success == false`（`join()` 之后取）；二次 `dispose()` 不崩，且 `session.disconnected` / `session.disposed` 事件计数各 == 1。
4. **注册项零残留（正常段 + 取消段）**：先跑一次不取消的 `chat()`（断言 `success == true` 且 `active_count()` 回到基线），再跑一次取消路径（同样回到基线）⇒ 两条路径均零残留。
5. **（不可达 · 未覆盖）工具执行中取消**：当前 `IToolExecutionBackend::execute(call, meta)` 不收 stop_token，且 harness 的取消检查点只在工具执行**前**（`agent_harness.cpp:795-804`）⇒ 该子项在当前实现下无法被取消打断 ⇒ 本切片**不覆盖**，且**禁止**据本切片回填 ADR-0095 V4 `[x]`（AC-V4-12）；其处置属 architect 裁决。

**Out of Scope**:

- (no items specified)

## Capabilities

- Gate 3 条件② 的「取消无回归」从**依赖 CI 从不构建的 examples 树**（⇒ 默认门禁里不可判定）变为**根 `tests/` 树默认门禁可机判**。
- ADR-0095 V4 的**可达子项**（provider 调用取消 ×2 / `dispose()` / 无残留注册项 / 重复取消幂等）从
- 取消断言**跨树单源**（共享 helper）⇒ examples-only 构建与默认门禁跑的是**同一套断言**，杜绝「一份绿一份红」。
- 阶段 B（默认翻转 `enable_turn_loop`）不再因「取消证据不在门禁里」被字面拦住；

## Impact

- **改动面**（预期）：
  - `tests/test_helpers/lc9_cancel_domain.h`（**新增**：阻塞型 provider + `loop/run` spy + 共享取消用例函数）；
  - `tests/test_pdk_chat_session_cancel_domain.cpp`（**新增**：4 条薄壳用例）；
  - `examples/pdk_chat_demo/tests/test_agent_harness.cpp`（两条 `[lc9]` 用例改薄壳 + include 共享 helper）；
  - `examples/pdk_chat_demo/tests/CMakeLists.txt`（该 target 增加 `${PROJECT_SOURCE_DIR}/tests/test_helpers` include 路径）；
  - `tests/CMakeLists.txt`（通常不需改，GLOB 自动拾取）。
  - **不改**任何生产代码（`chat_session.cpp` / `chat_session.h` / `cancellation_registry.h` / `tool_execution_backend.h` 一律不动）。
- **风险**：
  ① 取消是并发时序 ⇒ 断言必须用「provider 观测到 `stop_requested()`」+ cv 有界等待，**不用**时长阈值；
  ② `active_count()` 基线若用例间共享 registry 会漂移 ⇒ 每用例独立 registry；
  ③ `dispose()` 与在途 run 是「请求取消 + 不等待」⇒ 断言不能等 run 结束（否则可能 UAF，见 ADR-0096 E1 注释）；
  ④ 两树并存 ⇒ 漂移风险用 AC-V4-8 的**共享 helper 单源**兜底（非「名字一致」）；
  ⑤ examples 树改造涉及既有文件 ⇒ 只做薄壳替换，**不删覆盖**；
  ⑥ 「工具执行中取消」不可达 ⇒ 若 architect 不裁决，V4 仍不能整条闭合（本切片不掩盖该缺口）。
- **估时**：0.5–1 人日（共享 helper + 4 条用例 + examples 薄壳 + 抗 flake 复跑 + 验收报告）。
- **依赖**：根树既有 fixture 范式（`tests/test_pdk_chat_session_token_streaming.cpp` 的 `Fixture` + provider 桩）
  + `CancellationRegistry` 公共 API（`active_count()`）+ `ITurnProvider`；**无外部依赖、无生产代码前置**。
- **与相邻提案的边界**：与 `loop-default-path-convergence`（T1 兼容矩阵 + V3 弃用信号 + V6 迁移清单）**零耦合**、
  可并行；两者都服务 Gate 3，但本提案只覆盖条件② 的取消证据，T1 覆盖条件③ 的矩阵证据。

## Acceptance

- [ ] **AC-V4-1（落点与注册）**：新增 `tests/test_pdk_chat_session_cancel_domain.cpp`（根 `tests/` 树）与
  `tests/test_helpers/lc9_cancel_domain.h`；`cmake --build build-test` 后
  `ctest --test-dir build-test -N | grep -c "test_pdk_chat_session_cancel_domain"` **== 1**；
  `cmake -LA -N build-test | grep AGENTICDSL_BUILD_EXAMPLES` == `OFF`（证明该 target **不依赖** examples 树）；
  **新增 `.cpp` 后已重跑顶层 cmake configure**（GLOB 在 configure 期求值；`ctest -N` 可见 target 即其代理）。
- [ ] **AC-V4-2（四条用例 + 外部计数判据）**：文件内 **4 条** `TEST_CASE`；机判 =
  `grep -c '^TEST_CASE(' tests/test_pdk_chat_session_cancel_domain.cpp` **== 4** **且**
  该 binary 的 `--list-tests` 计数 **== 4**（**不用**跨用例静态计数器 —— Catch2 无「全部用例结束」钩子，
  跨用例计数器在执行顺序下断言无效）；每条用例 tag 均含 `[lc9][v4]`。
- [ ] **AC-V4-3（走 harness 路径，非 legacy）**：每条用例断言 provider `generate` 调用数 **≥ 1**（进入 harness）
  **且** `loop/run` spy 调用数 **== 0**；**不得**以「provider 未被调用」当 legacy 判据
  （没有这个 spy，legacy 路径失败也会给 `success == false`，断言会被空集放过）。
- [ ] **AC-V4-4（取消语义精确断言）**：每条取消用例断言
  ① `result.success == false`；② `result.stop_reason == "cancelled"`；③ `result.error_message` 含 `"cancelled"`；
  ④ 总线 `harness.run.error` 事件的 `payload.data["error_code"] == "Cancelled"`；
  ⑤ `harness.run.done` 事件计数 **== 0**（取消分支早退，走不到 `agent_harness.cpp:996`）。
  **反向护栏（不得断言）**：`result.error_code` **为空**（取消分支未设 `out.error_code` ——
  `agent_harness.cpp` 全文仅 `:453` 设过 `BudgetExhausted`）⇒ 断言它必假红；
  **不得**断言取消路径有 `harness.run.done`。
- [ ] **AC-V4-5（注册项零残留 · 两段式）**：用例④ 固定顺序 —— 先跑**正常路径**（不取消）断言 `success == true`
  且 `reg->active_count()` **== 用例开始时的基线**；再跑**取消路径**断言同样回到基线。
  基线在用例开始时取**当前值**（**不得**假设 0）；registry **每用例新建并显式传入** `ChatSession` 第 6 参。
- [ ] **AC-V4-6（`dispose()` 生效 + 幂等）**：用例③ 断言 —— provider 侧观测到取消（`cancelled == true`）、
  `result.success == false`（join 后取）；连续两次 `dispose()` **不崩**；总线 `session.disconnected` 计数 **== 1**、
  `session.disposed` 计数 **== 1**（先 `wait_for_drain()`）；二次 `request_stop()` 幂等（事件计数不变）。
  **不得**断言 `dispose()` 等待在途 run 结束（ADR-0096 E1 AC-E1-2(d) 语义）。
- [ ] **AC-V4-7（门禁绿 + 无豁免）**：`ctest --test-dir build-test -LE must_realllm --output-on-failure` exit 0；
  新文件**无** `SKIP` / `[.]` / `[!shouldfail]` / `[realllm]` / `must_realllm` 标签；`ctest -N` 可见该 target。
- [ ] **AC-V4-8（跨树断言单源，防漂移）**：`tests/test_helpers/lc9_cancel_domain.h` 内**不含** `TEST_CASE` 定义
  （机判：`grep -cE '^\s*TEST_CASE\(' tests/test_helpers/lc9_cancel_domain.h` == 0 —— 只判**定义形态**；文件头注释里对 TEST_CASE 的说明不计入）；
  根树与 `examples/pdk_chat_demo/tests/test_agent_harness.cpp` 的取消用例**均** `#include` 该 helper
  （机判：两文件各 `grep -c 'lc9_cancel_domain.h'` **≥ 1**）⇒ 断言体单源、不可能各自漂移；
  examples 树**不得**删除其两条 `[lc9]` 用例（examples-only 构建仍需覆盖）。
- [ ] **AC-V4-9（零生产语义变更 + 基准可判）**：本切片 `git diff --name-only <base>..HEAD -- pdk/chat_session include/agenticdsl/pdk`
  **输出为空**；`git diff --name-only <base>..HEAD -- .rddf/roadmap/objectives` **输出为空**；
  `<base>` SHA 写入验收报告；**不新增**公共 API / 事件主题（测试代码不得 `bus->emit` 自定义 topic ——
  机判：新文件 `grep -c 'emit('` == 0）。
- [ ] **AC-V4-10（禁固定 sleep）**：机判 `grep -cE 'sleep_for|sleep\(' tests/test_pdk_chat_session_cancel_domain.cpp`
  **== 0**（helper 内同样为 0）⇒ anti-flaky 从「纪律」变「判据」。
- [ ] **AC-V4-11（抗 flake + 报告必含段）**：
  `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20 --output-on-failure`
  **exit 0**；验收报告 `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md` 必含三段：
  ①「V4 逐子项 → 证据行映射表」（含**未覆盖项**行）；② 全部验证命令**原文** + 输出摘要；
  ③ TSan preset 下该 target 的编译/运行结论（或未跑原因）。
- [ ] **AC-V4-12（禁止据不完整映射表回填 V4）**：验收报告与本提案**均不**代勾 ADR-0095 V4 `[x]`；
  且报告须显式写明「工具执行中取消」为**不可达未覆盖**（附锚点）⇒
  **禁止**以本报告为唯一输入回填 V4 `[x]`；该子项的处置属 architect 裁决
  （按 ADR-0096 v1.1「判据分层」先例移出/限定，或另立生产改动加取消检查点）。
- [ ] **AC-V4-13（回滚）**：本切片为纯增量（新增 2 个文件 + examples 树薄壳改造），单 commit revert 后
  `ctest --test-dir build-test -N | grep -c "test_pdk_chat_session_cancel_domain"` **== 0**
  且**其余 target 数不变**（不做全量 `ctest` 重跑 —— 纯增量 revert 本就不应改变他项）。

