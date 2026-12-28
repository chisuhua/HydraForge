# loop-harness-cancel-domain-evidence

**优先级**: 🟠 P1
**阶段**: post-4 | **分类**: post-4 | **类型**: runtime
**主题**: ADR-0095 V4 取消域证据：L-C9 取消回归落根 tests/ 树 + dispose()/注册项零残留断言（Gate 3 条件② 可机判前置）
**Baseline items**: （无）
**架构依据**: [ADR-0095](../../docs/adr/adr-0095-default-loop-path-convergence.md) V4 取消（`L-C9` 前置）+ [ADR-0096](../../docs/adr/adr-0096-loop-execution-scope-authority.md)（run 级取消域 + `CancellationRegistry::active_count()` + E1 AC-E1-2(d)「dispose = 请求取消 + 不等待」）+ [loop-cleanup-plan-2026-12.md](../../docs/architecture/loop-cleanup-plan-2026-12.md) `L-C9`（`:62` / `:97` / `:103` / `:354` / `:377`）；objective：[objective-loop-runtime-hardening](../roadmap/objectives/objective-loop-runtime-hardening.md) Gate 3 条件②
**关联 change**: （待 planner/rdd-builder P0 立项后回填）
**delta**: added loop-harness-cancel-domain-evidence
**语义要求**: harness 取消域证据落根 tests/ 树并可机判 | ADR-0095 V4 的**可达**子项（provider 调用中取消 / dispose() 生效 / 取消后注册项零残留 / 重复取消幂等）必须在根 `tests/` 树落成可机判断言；断言必须能区分「harness 取消」与「其他任何失败」（legacy 路径失败同样给 `success == false`） | L-C9 取消回归在默认门禁中被判定 | `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain` 被执行（默认门禁；examples 树不参与构建） | 四条用例全部执行且通过；每条取消用例断言 `result.stop_reason == "cancelled"`、`result.success == false`、总线 `harness.run.error` 的 `payload.data["error_code"] == "Cancelled"`、且 `harness.run.done` 计数 == 0
**语义要求**: 取消后 CancellationRegistry 注册项零残留 | 每次 `chat()` 的 stop_source 注册必须由 RAII guard 在返回与异常路径注销；零残留判据 = `CancellationRegistry::active_count()` 回到**用例开始时的基线**（不得假设基线为 0） | 正常路径与取消路径均无残留注册项 | `chat()` 返回后（worker 已 join）读取 `active_count()` | `active_count()` == 用例开始时基线；正常段与取消段各断言一次
**语义要求**: 取消域证据切片零生产语义变更且不代勾 V4 | 本切片只新增测试与跨树共享 helper，不得修改 `chat_session.h` / `chat_session.cpp` / `cancellation_registry.h` / `tool_execution_backend.h`；V4 字面的「工具执行**中**停止 run」当前**不可达**（工具 backend 不收 stop_token + 取消检查点只在工具执行前），**禁止**据本切片回填 ADR-0095 V4 `[x]` | 切片落盘后的生产面与 ADR 判据面 | 对基准 commit 执行 `git diff --name-only <base>..HEAD -- <生产路径前缀> .rddf/roadmap/objectives` | 生产路径前缀与 objective 目录的输出均为空；验收报告的 V4 映射表含「工具执行中取消：未覆盖（不可达）」行
**语义要求**: 取消断言跨树单源不漂移 | 根 `tests/` 树与 `examples/pdk_chat_demo/tests/` 树的取消用例共用同一 helper 头（helper 内**不得**出现 `TEST_CASE` 定义），examples 侧**保留**既有覆盖不删除 | 两树跑的是同一套取消断言 | `grep` 两文件对 helper 的引用并检查 helper 内的 `TEST_CASE` 计数 | 两文件各至少 1 处引用；helper 内 `TEST_CASE` 计数 == 0；examples 树两条 `[lc9]` 用例仍在
**语义要求**: 取消断言抗负载抖动 | 阻塞型 provider 用 `condition_variable` + `std::stop_callback` 唤醒（**禁固定 sleep**）；worker 线程用 RAII 收尾，所有断言在 `join()` 之后进行 | 并发负载下重复运行不假红 | `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20` | 退出码 0；新文件与 helper 内 `sleep_for` / `sleep(` 计数均为 0

<!-- ledger-required -->

## Status: ✅ SHIPPED（2026-12-28：V4 取消域证据切片 P3 归档 —— 实现 commit `a3a53ebe`（根树 `tests/test_pdk_chat_session_cancel_domain.cpp` 4 条 `[lc9][v4]` 用例 + 跨树共享断言 helper `tests/test_helpers/lc9_cancel_domain.h` + examples 树薄壳改造 + 验收报告 `.rddf/reviews/loop-harness-cancel-domain-evidence-verify.md`）；提案机判口径订正 commit `bd077242`（AC-V4-8 机判恢复权威 draft 的「只判定义形态」口径 —— 原抄漏形态会被 helper 文件头注释命中而假红）；合并 commit `31fef757`；13 条 AC 全部 pass（verdict cache `codebase_commit=bd077242`、`ac_fingerprint=b535fbc1`）；归档 `openspec/changes/archive/2026-12-28-loop-harness-cancel-domain-evidence/` + 新 capability spec `openspec/specs/loop-harness-cancel-domain-evidence/spec.md`（5 条 Requirement）；主仓全量 `ctest --test-dir build-test -LE must_realllm` **401/401 PASS**（ctest 总数 415）；`openspec validate --specs` 141/141；**ADR-0095 V4 未回填** —— 「工具执行中取消」在当前实现下不可达（`IToolExecutionBackend::execute(call, meta)` 不收 stop_token + harness 取消检查点只在工具执行前），属 architect 裁决项，见报告 §一 第 5 行与 governance 移交项）

## metis 结论（2026-12-27 · 立项 gap 分析，预算 1 轮）

| metis 面 | 结论 | 本提案处置 |
|---|---|---|
| 隐藏意图 | 真实目标不是「多一个测试文件」，而是**让 ADR-0095 V4 可被诚实勾选、让 Gate 3 条件② 闭合**；但 V4 字面含「工具执行**中**停止 run」，而本方案只覆盖 provider 调用中 ⇒ 按现方案出「四子项→证据」映射表会让 architect 做出**不实回填**（overclaim）。第二重意图是**防「空集通过」**：`success == false` 本身证明不了「发生了取消」（legacy 路径失败也是 false）⇒ 断言必须能区分「harness 取消」与「其他任何失败」 | ① 采纳：新增「**不可达项登记**」段（工具执行中取消 = 当前实现不可达，附锚点）+ **AC-V4-12 禁止**据本切片回填 V4 `[x]`；② 采纳：断言精确化到 `stop_reason == "cancelled"` + 总线 `harness.run.error.error_code == "Cancelled"` + `harness.run.done` == 0 + `loop/run` spy 计数 == 0 |
| 歧义（P0） | ① 「四子项」与 V4 字面的映射不清（V4 字面 5 个可判语义）；② `REQUIRE(counter == 4)` 在 Catch2 里**不可落地**（无「全部用例结束」钩子，跨用例静态计数器在执行顺序下断言无效）；③ AC-V4-2（4 条用例）与 AC-V4-5（正常路径也要零残留）**冲突**；④ AC-V4-4 的 `success == false` 依赖 provider 返回约定而提案未写死；⑤ 「provider 侧观测到取消」的唤醒方式未定（易退化成 sleep 轮询）；⑥ 「`loop/run` 调用数 == 0」的计数机制未定（根树普通 registry 里 `loop/run` 根本不存在） | ① 见「V4 字面条目 → 本切片覆盖矩阵」；② 改为**外部判据**：`grep -c '^TEST_CASE(' == 4` 且 `--list-tests` 计数一致；③ case④ 改**两段式**（正常段 → 取消段，顺序固定）；④ provider 契约写死（见夹具约束）；⑤ `std::stop_callback` 唤醒 cv + 有界等待；⑥ fixture 注册**计数型 `loop/run` spy** |
| 歧义（P1） | ⑦ `active_count()` 的 registry 句柄从哪来（`ChatSession` 第 6 参默认 `nullptr` ⇒ 自持 registry 拿不到句柄）；⑧ `dispose()` 幂等的可观测定义缺失；⑨ AC-V4-1「干净顶层构建目录」是过程声称；⑩ 两树「名字逐字一致」只能证明名字一致、**防不住断言漂移** | ⑦ fixture **显式** `make_shared<CancellationRegistry>()` 并传第 6 参，基线取**当前值**而非假设 0；⑧ 事件计数（`session.disconnected` == 1 / `session.disposed` == 1）+ provider `cancelled` + `success == false`；⑨ 改为 `cmake -LA -N build-test \| grep AGENTICDSL_BUILD_EXAMPLES` == OFF（`ctest -N` 可见 target 即 configure 已重跑）；⑩ 改为**方案 A：共享 helper 头** `tests/test_helpers/lc9_cancel_domain.h`（**不含 TEST_CASE**），两树各留薄壳用例 ⇒ 断言体单源 |
| AI slop 风险 | ① 重复构建整个仓库只为证明一个默认值；② 「marker + 名字一致」冒充防漂移；③ 「revert 后全量 ctest 全绿」是废动作且昂贵；④ 把测试框架元数据（静态 counter）塞进被测文件 | ①②③④ 全部按上述修法替换为**廉价且真判**的外部判据 |
| 缺失的验收标准 | 缺：① 工具执行中取消的证据（或明确的「不覆盖 + 禁止据此回填」声明）；② 重复运行抗 flake 判据；③ 区分「取消」与「其他失败」的事件级判据（含「**不要**断言 `result.error_code`」「**不要**断言 `harness.run.done`」两条反向护栏）；④ 禁 sleep 的可机判化；⑤ 并发安全（TSan）验证；⑥ `dispose()` 幂等机判；⑦ `loop/run` spy 机制；⑧ AC-V4-9 的**基准 ref**（未写死）+「不改 objective / 不改 Gate 3 状态 / 不勾 ADR-0095 V4」；⑨ 验收报告必含「未覆盖项」段 | AC-V4-4 重写（③）、AC-V4-6 重写（⑥）、AC-V4-9 重写（⑧）、新增 AC-V4-10（④）、AC-V4-11（②⑨）、AC-V4-12（①）、AC-V4-13（⑤）；并把「双树防漂移」从 AC-V4-8 改成 AC-V4-8'（共享 helper 单源） |
| 边界情况 | ① 线程未 join 就 `REQUIRE` 失败 ⇒ `std::thread` 析构仍 joinable ⇒ **abort**；② `request_stop()` 早于 `register_source` 是 no-op ⇒ 必须等 provider started（注册早于 `harness_->run`）后再取消；③ 阻塞 provider 定义缺失 ⇒ 被取消时必须返回 `ok=false`（否则 harness 走正常响应路径）；④ `dispose()` 不等待在途 run ⇒ 主线程不得立刻读 provider 标志；⑤ `active_count()` 基线漂移（用例间共享 registry）；⑥ 正常路径与取消路径顺序反了会污染会话状态；⑦ `enable_input_thread` 默认 false，别抄 examples fixture 时改成 true（会 join 输入线程 ⇒ stdin 阻塞）；⑧ Catch2 `SKIP` 在并行 ctest 下 abort（同机制）；⑨ `wait_for_drain` 时序（断言事件计数前必须 drain，捕获对象析构前也要 drain）；⑩ 两树同名 `TEST_CASE`（聚合 runner 会撞名 ⇒ 共享 helper 里**不得**放 TEST_CASE 定义） | 全部写入「边界与夹具约束」并映射到 AC-V4-2/3/4/5/6/10/13 |
| 建议修改 | P0 6 条 / P1 4 条 / P2 2 条 | P0 全采纳；P1 全采纳（P1-8 采用**方案 A 共享 helper**，避免删除既有测试）；P2 全采纳 |

## Why

**要解决什么问题**：ADR-0095 阶段 B（默认翻转 `enable_turn_loop`）的 Gate 3 条件② 要求「取消/兼容矩阵无回归
（ADR-0095 V4 证据）」，而 **ADR-0095 V4 至今 `[ ]` 未勾** ⇒ 阶段 B 的真实前置之一未闭合。

**实现层已具备机制（2026-12-27 实测，非推测）**：

| V4 子项 | 机制（实测锚点） |
|---|---|
| `request_stop()` 能停止 harness run | `ChatSession::request_stop()` 解析注册的 `stop_source` 并调用 `source->request_stop()`（`pdk/chat_session/src/chat_session.cpp:692-708`）；harness 拿到的 `current_token_` 正是**同一个** source 的 token（`:816-817`，即 `L-C9` 的修复点） |
| 外部 `chat(token)` 能停止 | 外部 token 经 `std::stop_callback` 桥接到同一 source（`:837-844`），harness 与 legacy 两条路径共享该取消域 |
| `dispose()` 同样生效 | `ChatSession::dispose()` 第一步即调用 `request_stop()`（`:710-715`，幂等由 `disposed_.exchange` 保证）；**不等待**在途 run（ADR-0096 E1 AC-E1-2(d)） |
| 取消后无残留注册项 | 每次 `chat()` 都 `register_source` 并由 RAII 的 `CancellationRegistrationGuard` 在返回/异常路径注销（`:809-825`，ADR-0096 D1）；可观测判据 = `CancellationRegistry::active_count()`（`include/agenticdsl/pdk/cancellation_registry.h:39-40`，内部加锁可安全在断言里调用） |

**缺口不在代码，在证据的位置**：

1. 两条核心取消回归**只在 examples 树** —— `examples/pdk_chat_demo/tests/test_agent_harness.cpp:571`
   （`request_stop` 取消在途 harness provider 调用）与 `:591`（外部 `stop_token` 取消在途 harness provider 调用）；
2. 但 **CI 从不构建 examples 树**（`.github/workflows/ci.yml` 的 job 只有 `build-and-test`（`tests`/`asan`/`tsan`
   preset，`:27-28`、`:100`）、`sdk-package`、`docker-tsan`；**无任何 job 设 `AGENTICDSL_BUILD_EXAMPLES`**，
   且该选项默认 OFF（`CMakeLists.txt:7`））⇒ **examples 树不编译、不注册为 ctest target**
   ⇒ 「取消无回归」在**默认门禁里不可判定**（与 ADR-0095 v1.1 amendment 处理兼容矩阵的**同型问题**：
   判据落在 CI 不编译的树里 ⇒ Gate 3 会拿「空集绿」放行）；
3. V4 另两子项（`dispose()` 同样生效、取消后无残留注册项）在**根 `tests/` 树无任何对应用例**。

**为什么现在做**：本切片**零生产代码变更**、零耦合于 T1（兼容矩阵）⇒ 可与 T1 并行；且它是 Gate 3 条件②
从「不可判定」变为「可机判」的**唯一载体**。

## V4 字面条目 → 本切片覆盖矩阵（诚实边界）

ADR-0095 V4 字面（`docs/adr/adr-0095-default-loop-path-convergence.md`「**V4 取消（`L-C9` 前置）**」）：

> `request_stop()` 与外部 `chat(token)` 均能在 harness 的 provider 调用/**工具执行中**停止 run；`dispose()` 同样生效；取消后无残留注册项。

| # | V4 字面子项 | 本切片 | 依据 |
|---|---|---|---|
| 1 | `request_stop()` 在 harness **provider 调用中**停止 run | ✅ 覆盖（用例①） | `agent_harness.cpp:657-668`（provider 返回后 + token 已取消 ⇒ `stop_reason="cancelled"`） |
| 2 | 外部 `chat(token)` 在 harness provider 调用中停止 run | ✅ 覆盖（用例②） | 同上 + `chat_session.cpp:837-844` 外部 token 桥接 |
| 3 | `dispose()` 同样生效 | ✅ 覆盖（用例③） | `chat_session.cpp:710-715` |
| 4 | 取消后无残留注册项 | ✅ 覆盖（用例④，两段式：正常段 + 取消段） | `chat_session.cpp:809-825` + `cancellation_registry.h:39-40` |
| 5 | 在 harness **工具执行中**停止 run | ❌ **不可达 —— 不在本切片实现** | ① 工具执行 backend **不收 stop_token**（`include/agenticdsl/tools/tool_execution_backend.h:31-39`：`execute(call, meta)` 无 token 形参）；② harness 的取消检查点只在**工具执行前**（`agent_harness.cpp:795-804`「cancelled before tool execution」），执行期间无检查点 ⇒ 该子项在当前实现下**无法被取消打断** |
| 6 | 重复取消（`loop-cleanup-plan:2026-12.md:377` 登记的后续项） | ✅ 覆盖（用例③ 内含二次 `dispose()` + 二次 `request_stop()` 的幂等断言） | `stop_source::request_stop()` 幂等 + `dispose()` 的 `exchange` 幂等（`chat_session.cpp:712`） |

> ⚠ **第 5 项是 architect 裁决项，不是本切片的实现缺口**：要么按
> [ADR-0096 v1.1 amendment](../../docs/adr/adr-0096-v1-1-amendment-verification-testability.md)
> 的「判据分层」先例，把该子项从 V4 移出/限定为「工具执行**前**」，
> 要么另立改动给工具执行加取消检查点（属生产代码变更，不在本切片范围）。
> **本切片不得**据其结果代勾 ADR-0095 V4（见 AC-V4-12）。

## What Changes

**新增一个根 `tests/` 树测试文件 + 一个跨树共享 helper**，把 ADR-0095 V4 的**可达子项**落成可机判断言：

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

## 关键场景

1. **provider 调用中 `request_stop()` 取消**：harness 路径（`enable_turn_loop=true` + L3 provider + 能力位 `true`）下，worker 线程在 provider 调用中被 `request_stop()` 打断 ⇒ provider 侧观测到 `stop_requested()`；`chat()` 返回 `success == false` 且 `stop_reason == "cancelled"`；总线 `harness.run.error` 的 `error_code == "Cancelled"`；`harness.run.done` 计数 == 0；`loop/run` spy 调用数 == 0；`active_count()` 回到基线。
2. **外部 `chat(token)` 取消**：同上，但取消由调用方传入的 `std::stop_token` 触发（经 `std::stop_callback` 桥接到同一 source）⇒ 断言集合与场景 1 一致。
3. **`dispose()` 在途取消 + 幂等**：`dispose()` 在 worker 在途时调用 ⇒ provider 侧观测到取消；`result.success == false`（`join()` 之后取）；二次 `dispose()` 不崩，且 `session.disconnected` / `session.disposed` 事件计数各 == 1。
4. **注册项零残留（正常段 + 取消段）**：先跑一次不取消的 `chat()`（断言 `success == true` 且 `active_count()` 回到基线），再跑一次取消路径（同样回到基线）⇒ 两条路径均零残留。
5. **（不可达 · 未覆盖）工具执行中取消**：当前 `IToolExecutionBackend::execute(call, meta)` 不收 stop_token，且 harness 的取消检查点只在工具执行**前**（`agent_harness.cpp:795-804`）⇒ 该子项在当前实现下无法被取消打断 ⇒ 本切片**不覆盖**，且**禁止**据本切片回填 ADR-0095 V4 `[x]`（AC-V4-12）；其处置属 architect 裁决。

## 边界与夹具约束（必须遵守）

- **每用例新建 `ChatSession`**（不跨用例复用：`set_provider` / `set_model_capabilities` / 取消状态为 per-session）；
- **registry 句柄必须显式持有**：`ChatSession` 构造第 6 参 `std::shared_ptr<CancellationRegistry>` 默认 `nullptr`
  ⇒ 此时 session 自持 registry，外部**拿不到句柄**调 `active_count()` ⇒ fixture 必须
  `auto reg = std::make_shared<CancellationRegistry>()` 并显式传入；基线取 `reg->active_count()` **当前值**
  （**不得**假设 == 0，避免用例间互相污染导致基线漂移）；
- **必须走 harness 路径**：`AgentConfig.enable_turn_loop = true` + `set_provider(...)`（L3 `ITurnProvider`）+
  能力位 `set_model_capabilities(true)` ⇒ 断言 provider `generate` 被调 ≥1 次（证明进了 harness）
  **且** `loop/run` spy 调用数 == 0（未误落 legacy）；能力位缺失会让 harness 提前 fail-fast（`CapabilityUnknown`），
  **不得**用于本提案的用例；
- **阻塞型 provider 契约（写死）**：阻塞在 `std::condition_variable`；用 `std::stop_callback` 唤醒（**不**用
  sleep 轮询）；被取消时返回 `TurnResponse{ok=false, error_message="cancelled"}` ⇒ **只有 `ok=false`** 才会让
  `agent_harness.cpp:657-668` 走 cancelled 分支（若返回 `ok=true`，harness 会按正常响应收尾，断言必假红）；
- **等待 provider started 用 cv + 有界超时**（建议 ≥10s）：`register_source`（`chat_session.cpp:812`）早于
  `harness_->run`，provider started 即意味着注册已完成 ⇒ 此后 `request_stop()` 才不是 no-op
  （`current_cancellation_id_` 为空时直接 return，`:699`）；**不得**用「固定时长后假定已 started」；
- **线程收尾用 RAII**（`std::jthread` 或自写 join guard，析构里 `request_stop()` + `join()`）：
  **任何 `REQUIRE` 之前必须保证线程可收尾** —— 用例线程未 join 即因 `REQUIRE` 抛异常退出作用域 ⇒
  `std::thread` 析构时仍 joinable ⇒ `std::terminate`/abort（`tests/AGENTS.md` 已记 Catch2 `SKIP` 同机制陷阱）；
  ⇒ **所有断言在 `join()` 之后进行**（worker 线程内的读取要 join 后才安全）；
- **`dispose()` 不等待在途 run**（ADR-0096 E1 AC-E1-2(d)）⇒ 主线程 `dispose()` 返回后**不得**立刻读 provider
  标志，必须 `join()` 后再断言；**不得**从 worker 线程内部调 `dispose()`；二次 `dispose()` 幂等
  （`disposed_.exchange`，`:712`）⇒ 事件计数应为 `session.disconnected` == 1、`session.disposed` == 1；
- **事件计数前必须 `bus->wait_for_drain()`**（`InMemoryBus` 异步分发），且订阅捕获对象在其析构前也要 drain（防 UAF）；
- **正常段先于取消段**（用例④ 固定顺序：先跑一次不取消的 `chat()` 断言 `success == true` 且注册项回到基线，
  再跑取消路径；顺序反了会污染会话状态）；
- **`enable_input_thread` 保持默认 false**（`chat_session.h:246`）—— 别抄 examples fixture 时改成 true：
  那会让 `dispose()` join 输入线程（`:718-721`）⇒ 可能引入 stdin 阻塞（本仓模式 #5 的默认值 fail-safe 陷阱）；
- **禁 `SKIP` / `[.]` / `[!shouldfail]` / `[realllm]` / `must_realllm`**（Catch2 `SKIP` 在并行 ctest 下会 abort）；
- **禁固定 sleep**（本仓 anti-flaky 纪律：`tests/AGENTS.md`；本仓已有负载型假红前例
  `test_pdk_chat_session_token_streaming` 首 delta 判据改绝对裕量，commit `5e0d4cd9`）。

## Acceptance Criteria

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

## Capabilities

- Gate 3 条件② 的「取消无回归」从**依赖 CI 从不构建的 examples 树**（⇒ 默认门禁里不可判定）变为**根 `tests/` 树默认门禁可机判**。
- ADR-0095 V4 的**可达子项**（provider 调用取消 ×2 / `dispose()` / 无残留注册项 / 重复取消幂等）从
  「实现层有机制、证据层只有两条且位置错」变为**逐条机判**（含此前完全无对应用例的 `dispose()` 与注册项零残留两项）。
- 取消断言**跨树单源**（共享 helper）⇒ examples-only 构建与默认门禁跑的是**同一套断言**，杜绝「一份绿一份红」。
- 阶段 B（默认翻转 `enable_turn_loop`）不再因「取消证据不在门禁里」被字面拦住；
  同时把「工具执行中取消当前不可达」显式登记为**架构裁决项**，避免用不完整证据做 V4 回填（防 overclaim）。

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

## 与客观进度的关系（objective）

- 本提案是 **objective `loop-runtime-hardening` Gate 3 条件②**（取消/兼容矩阵无回归 = ADR-0095 V4 证据）的**唯一载体**；
- **不改变** Gate 3 的四条件定义、**不改变** ADR-0095 的任何判据文本（只补证据）；
- 完成并验收后，architect 侧可据验收报告的「V4 逐子项 → 证据行映射表」**部分**回填；
  但按 AC-V4-12，**「工具执行中取消」未覆盖 ⇒ 不得据此整条勾 V4**（除非先完成该子项的架构裁决）。
