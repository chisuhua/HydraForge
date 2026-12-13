# 工程模式库（engineering patterns）

**生成日期**: 2026-12-13（新建 — 承载根 `AGENTS.md` `## ENGINEERING PATTERNS` 迁出的判据正文）
**最后验证**: 2026-12-13（15 个 `#### N.` 与 `AGENTS.md` 模式索引表 15 行一致，
由 `tools/check_agents_md_shape.py` 机判）
**作者**: Architecture Working Group
**状态**: 🔍 **Proposed**（随 [`../adr/adr-0093-agents-md-agent-contract.md`](../adr/adr-0093-agents-md-agent-contract.md)
起草；形态守卫已进默认 ctest 门禁 `housekeeping_agents_md_shape`）

**定位**: `docs/GOVERNANCE.md` §1.5 分析层。根 `AGENTS.md` 的 `## ENGINEERING PATTERNS`
正文已于 **2026-12-13 治理第 2 期逐字迁入本文件**（连同 268 处「模式 #N」引用所依赖的编号）。

**规则**:
- **新模式写进本文件**；`AGENTS.md` 只保留模式索引表与指针，不再承载正文。
- 每条模式必须含：**触发条件** / **症状** / **根因** / **正确形态 vs 错误形态** /
  **如何发现** / **判别力边界**（哪些证据充分、哪些不充分）/ **反模式** / **何时不适用**。
- **编号一律沿用 `AGENTS.md` 的原有编号**（不重排）：本仓 268 处「AGENTS.md 模式 #N」
  引用依赖它们，改号等于断引用。

## 模式索引

| # | 原层级 | 模式 |
|---|---|---|
| 1 | 决策层 (Decision) | 测试驱动发现生产 bug 的标准闭环 |
| 2 | 决策层 (Decision) | 系统性问题的"触发升级"模式 |
| 3 | 决策层 (Decision) | 真实 LLM 测试断言强度分层 |
| 4 | 决策层 (Decision) | OpenSpec Change 的 SHIP-with-fixes 流程 (Oracle 介入) |
| 5 | 决策层 (Decision) | 默认值 fail-safe：stdin 阻塞的隐性死锁陷阱 (TTY 环境 vs AI bash) |
| 5 | 治理层 (Governance) | 跨多树相同测试目标的 helper 双维护策略 |
| 6 | 决策层 (Decision) | Contract-layer utility tool pattern (kernel-timer-service microkernel 第 1 件) |
| 7 | 治理层 (Governance) | Concurrent ctest race detection (生产代码 + 测试假设在并行环境下双重失效) |
| 8 | 治理层 (Governance) | OpenSpec Change pre-implementation dual-agent review (Metis + Oracle) |
| 9 | 治理层 (Governance) | Contract-layer drain API (bus consumer teardown 模式) |
| 10 | 治理层 (Governance) | post-acceptance "hygiene fix" 打乱资源创建顺序 → fresh-deploy 静默回归 (✅ promoted from candidate per 2026-09-22 G1 case study) |
| 11 | 治理层 (Governance) | Async Worker + Dual Oracle dual-review SHIP-with-fixes cycle (✅ G1 case study 2026-09-22) |
| 12 | 治理层 (Governance) | Loop phase consolidation via shared helpers + thin shells (✅ consolidate-loop-phases-to-shared-helpers 2026-10-09) |
| 15 | 治理层 (Governance) | COW 不可变快照 = 读多写少共享表的默认解法（✅ tool-registry-read-safety 2026-12-07） |
| 16 | 工程层 (Engineering) | RAII 计数 + `condition_variable` barrier：decrement 必须持锁 |

> ⚠️ **两处既有缺陷，迁移时逐字保留**（存量不追溯）：
> - **#5 出现两次**：决策层 = 默认值 fail-safe（stdin 阻塞死锁）；治理层 = helper 双维护策略。
>   实测 268 处「模式 #5」引用**均指决策层那条**。
> - **#13 / #14 空缺**：它们在 `AGENTS.md` 从未成为正式条目（历史注释记录为「已挂号的候选」）。

---

## 正文（2026-12-13 第 2 期自 `AGENTS.md` 逐字迁入，编号未改）

> **2026-12-13 起：新模式写入 [`docs/architecture/engineering-patterns.md`](docs/architecture/engineering-patterns.md)**
> （AGENTS.md 治理第 1 期确立的增量迁移起点）。
> 本节的**存量**模式暂留原处（存量不追溯），后续期次逐步迁入；新模式的目录与全文见该文件。

**沉淀时间**: 2026-09-08 + 2026-09-12, **来源**:
- 2026-09-08 real-llm-core-coverage Phase 0+A+B ship + Oracle 审查 (`SHIPPED: afc2d1b / 117850c / c0cb522`)
- 2026-09-12 kernel-timer-service (microkernel 蓝图第 1 件) ship + Oracle 审查 (`SHIPPED: 188bd8c + bc8d751`, Oracle sessions `ses_f741f5d05ffeItVmfYVEjr67m3` + `ses_f6fe76438ffeM5q8z2tUXQ7lIQ`).

**目的**: 把真实 LLM 测试驱动实施 + microkernel 基础设施实施中验证过的模式集中记录, 避免后续 Phase C-G + microkernel 后续组件重复踩坑.
**设计原则**: 每条模式配"反模式"对照, 说明什么情境下**不适用**, 防止过度泛化.

### 决策层 (Decision)

#### 1. 测试驱动发现生产 bug 的标准闭环

**触发**: 真实 LLM 测试 FAIL 且根因不在 LLM 输出 (server 报 "you passed X" 等显式错误).

**闭环 4 步**:
1. **诊断定位** — 用 `std::cerr` 打印 captured payload (不要依赖 Catch2 INFO — 并行测试中 INFO 输出可能被吞, 见模式 #5), 精确定位失败帧.
2. **最小修复** — 单点最小变更 (例: `req.params.model.clear()` 一行), 不动架构. 但必须加注释解释"为何这行不是多余的" (未来维护者会误删).
3. **回归守卫** — 加不依赖真实 API key 的 **Recording Provider** 单测 (实现 `ILLMProvider` 三虚, generate 记录 req/payload, 返回固定 JSON), CI skip 下也能拦截回归.
4. **系统性记录** — 列出**所有同类潜伏站点** (grep `GenerationRequest` 默认构造点), 开跟进 change, 避免"逐 phase 红一遍".

**反模式**: 只修一处测试不修系统性 → Phase E/G 必然复现 → 浪费时间.

#### 2. 系统性问题的"触发升级"模式

适用于"一类潜伏问题" (例: `LLMParams` 默认 model 遮蔽 5+ 站点). **不要主观判断** "预感很重要", 定义**量化升级门槛**:
- 例: `fix-generation-request-model-default` 升级条件 = "Phase B-G 暴露 ≥3 站点" → 升为 Phase B 前置 P0.
- 升级条件写在 change 的 tasks.md `## 升级触发` 章节, 达到时直接决策, 避免争论.

**反模式**: "以后遇到再修" → 永远遇到, 永远没时间.

#### 3. 真实 LLM 测试断言强度分层

匹配**测试目的**分层, 不要一刀切:
- **契约验证** (例: A.2 单调用模型名) → 严格 1/1 → flake 是有效信号 (说明契约破了).
- **系统鲁棒性** (例: A.4 5 串行) → 宽松 `≥1 ok + 其余优雅 error + error_message 非空` → 反映 LLM 真实不可控.
- **能力断言** (例: B.4 RateLimited) → 严格 `code == RateLimited` (LLMProvider 层映射是确定的, 与 LLM 输出无关).

**反模式**: 5 个测试都用 `REQUIRE(ok)` → 4/5 flake = 不可用; 或都用 `≥1 ok` → 强契约被弱化.

#### 4. OpenSpec Change 的 SHIP-with-fixes 流程 (Oracle 介入)

**适用**: 跨 ≥3 个文件 / 涉及生产代码修改 / OpenSpec spec 决策需复核的 change.

**流程**:
1. **作者自审** (Single-Dev 模式) → commit baseline.
2. **派 Oracle 审查** (后台) → 收集 SHIP / SHIP-with-fixes / BLOCK 结论 + 修正清单 (按严重度排序).
3. **按清单修正** → 不 amend baseline, **新增独立 commit** (原子性, 回溯能力).
4. **派 Oracle 复核** (续同 session 失败则新开) → 拿 APPROVE 才能 ship.

**反模式**: 
- 不派 Oracle 直接 ship 大 change → 高风险, 一旦发现 bug 需拆 commit.
- 派 Oracle 后一次性修正 + amend → 失去原子性, 无法回溯"原始 ship 时状态".

#### 5. 默认值 fail-safe：stdin 阻塞的隐性死锁陷阱 (TTY 环境 vs AI bash)

**触发**: 生产代码启动 `std::thread` 读 stdin (典型: `std::getline(std::cin, line)`)，且开关项默认值 = true / 条件无门槛自动启动。

**陷阱**: AI 子进程 stdin = `/dev/null`，`getline` 立即 EOF 返回 → 线程正常退出 → 测试通过。**但用户从交互终端跑 ctest 时 stdin = TTY**，`getline` 永远等键盘输入 → 线程挂死 → 析构 `join()` 也挂死 → ctest 只能 TIMEOUT kill，**且任何 TIMEOUT 值都救不了**（60s / 120s / 300s 都是死循环，TIMEOUT 触发 SIGTERM 不会触发 thread 内部中断）。

**5 步沉淀**:
1. **检测信号** — 测试在某人跑中 timeout 60s, 调到 120s 仍 timeout → **不是时间问题, 是内部阻塞**
2. **复现隔离** — `script -qec "ctest ..." /dev/null` 给 ctest 分配 PTY, stdin 变 TTY, 复现用户环境 (AI bash 默认 stdin=/dev/null 无法复现, 这是关键)
3. **根因定位** — grep `std::getline|std::cin` + 找构造 `std::thread` 的路径, 验证默认开启
4. **修复 fail-safe** — 默认值改 false (startup thread 不自动启动), 生产入口显式开启 (`main.cpp` 已显式设 = true), 需要 stdin 的测试显式开启
5. **回归守卫** — `script` 模拟 TTY 跑全量 ctest, 确认修复 (228/228 PASS, 88.51s)

**反模式**:
- `timeout 5 ctest` 包一层 → 救不了, thread 已经挂死, timeout 只是 SIGTERM
- `set_tests_properties(... TIMEOUT 300 ...)` → 救不了, 60s/120s/300s 都一样
- 责怪 flaky test → 是产品代码默认值设计问题 (PR/branch 而非 test 责任)
- 仅在非 TTY 环境下验证 → 永远抓不到, 必须 `script` 模拟

**2026-09-09 case study (ChatSession)**:
- 5 个测试 timeout 120s: `test_chat_session_events` (#4) / `test_e2e_mock` (#5) / `test_session_persistence` (#8) / `test_budget_alert` (#9) / `test_model_switching` (#24)
- 根因: `SessionConfig::enable_input_thread` 默认值 = true, 所有 `ChatSession(nullptr, ..., {}, {})` 构造自动启动 stdin thread (`chat_session.cpp:716-751`)
- 修复: 默认值改 false (1 文件 `chat_session.h`), `main.cpp:447` 保持显式 true, 2 个依赖 stdin 的测试 (`test_chat_session_queues.cpp:49`, `test_chat_session_consumer.cpp:55`) 显式开启
- 验证: `script -qec "ctest --test-dir build" /dev/null` → 228/228 PASS, 88.51s
- 教训: **默认值 fail-safe** (默认关, 显式开) > 默认 on + 用户 opt-out. 任何 `std::thread([&]{ cin >> ... })` 都应审视此风险.

#### 6. Contract-layer utility tool pattern (kernel-timer-service microkernel 第 1 件)

**触发**: 项目存在 ≥3 处分散的同类实现 (本次: 3 处定时器 — `WorkflowCallbackChannel` 200ms busy-poll / `SkillInterpreter::ipc_loop_and_wait` 100ms `poll()` / `ChatSession::input_thread_main` `std::getline(std::cin)` 无超时).

**5 步沉淀**:
1. **抽 contract 层接口** — `ITimerService` 抽象放 `include/agenticdsl/contract/timer_service.h` (同 `EventBuilder` ADR-0068 先例, **非 kernel 层**: 避免 PDK 反向依赖 kernel, 违反 ADR-0021 §3.5 "PDK 头文件仅依赖 agenticdsl/contract/*.h")
2. **factory 函数** — `make_default_timer_service()` 返回 `unique_ptr<ITimerService>`, 默认实现 std::jthread + cv + steady_clock. 测试可注入 mock timer 验证 register_periodic 漂移
3. **实现放 `src/common/utils/`** — `.cpp` 加入 `agenticdsl_common` 静态库 (PRIVATE link target → 自动 PUBLIC 给 `agenticdsl_core` + 所有 PDK .so). **关键**: 静态库需 `POSITION_INDEPENDENT_CODE ON` 才能被 `.so` 链接 (踩坑: `relocation R_X86_64_PC32 against __libc_single_threaded@@GLIBC_2.32 can not be used when making a shared object; recompile with -fPIC`)
4. **periodic 累积 deadline 语义** — 下次触发 = `prev_deadline + period` (非 `now + period`), 与 Linux `timerfd_settime` 累积语义一致. 避免 handler 慢时累积漂移. 测试断言: 100ms periodic × 10 次, 总耗时 ≥1000ms 且 <1500ms (下限严格无负漂移, 上限容忍 CI 抖动)
5. **异常隔离 + RAII 所有权** — worker 循环内 `try { cb(); } catch (...) { /* worker 不死 */ }` (handler 抛异常不 kill worker). PDK 注入模式: `unique_ptr<ITimerService> owned_timer_` + observer ptr `ITimerService* timer_` (**避免 raw `new`/`delete`**), 析构自动 RAII, PDK 注入 nullptr 时内部 `make_default_timer_service()` fallback

**反模式**:
- 把 timer 实现放 `src/common/` `static` 单例 → 无法测试, 无法注入, 违反 ADR-0021 §3.5 PDK 依赖限制
- 用 `timerfd_create` + `epoll` → Linux-only, 违反跨平台契约
- 用 `std::async` 包裹回调 → 失去 cancel 语义 (旧 `std::async` 不能 cancel)
- `now + period` 计算下次 deadline → handler 慢时累积漂移 (200ms timer 实际 250ms 周期)
- raw `new TimerService()` + `delete` 在析构函数 → 违反 RAII, 测试时难注入
- `pthread_create` 直接建线程 → 失去 `std::jthread` 自动 join + stop_token

**2026-09-12 case study (kernel-timer-service Sprint 28)**:
- 3 处分散定时器 (`WorkflowCallbackChannel::poll_loop` 200ms busy-poll / `SkillInterpreter::ipc_loop_and_wait` 100ms `poll()` + EINTR 重试 / `ChatSession::input_thread_main` `std::getline(std::cin)` 无超时) — 共同痛点: 精度差 (固定 100-200ms 粒度) / CPU 浪费 (无事件也唤醒) / 不可复用 (每处自己实现)
- Oracle 决议 (session `ses_f741f5d05ffeItVmfYVEjr67m3`): TimerService 是 microkernel 蓝图唯一短期可执行项 (其他 PipeBus / UserAgentLoader / 蓝图 ADR 全部因规模错配 / 治理违规被驳回)
- 实装: `commit 188bd8c` (feat: 头文件 + 实现 + 11 case 单测 + CMake) + `commit bc8d751` (refactor: temporal_agent `WorkflowCallbackChannel` 迁移, 消除 `std::thread poll_thread_` + 50ms `sleep_for`)
- 验证: 全量 ctest `-j1 -E test_timer_service`: 230/230 PASS 零回归; temporal_agent 专项 8/8 PASS; `pdk_temporal_agent.so` 链接成功
- **Known Issue (KI-1, ship-with-known-issue, RESOLVED 2026-09-12 by fix-timer-service-destructor-hang commit 897b147)**: 此前记录为 "Catch2 v3.7.0 + std::jthread reporter bug — `test_timer_service` binary exit 0 + 11 test body 全部跑完, catch2 reporter 误报 FAILED" 是**不准确诊断**. 真正 root cause 是 TimerService `~TimerService()` 永久 hang: `std::condition_variable cv_.wait` 不响应 `std::stop_token`, `jthread RAII request_stop` 不调 `notify_one`, worker 永久 blocked, `join()` 永久 hang. 修复: `cv_` 改 `std::condition_variable_any` (防御性) + `~TimerService()` 显式 `cv_.notify_all()`. 详见下方 2026-09-12 fix-timer-service-destructor-hang case study. 修复后 `test_timer_service` 13/13 PASS (131 assertions), KI-1 标记 resolved.
- 教训: **contract 层抽象 (同 EventBuilder 先例)** + **RAII unique_ptr 所有权 (避免 raw new/delete)** + **cv 跨平台 (不依赖 timerfd/epoll)** + **累积 deadline 语义 (同 timerfd_settime)**

**2026-09-12 case study (skill-interpreter-timer-migration Sprint 29)**:
- 模式 #6 第 2 个真实消费者 — `SkillInterpreter::Impl::ipc_loop_and_wait` (skill_interpreter.cpp:356-588) 原本以 `poll(fds, 2, 100)` 100ms 粒度驱动 cancel/timeout 响应, 无测试注入点 / 无异常隔离 / 与 timer lifecycle 耦合. 迁移目标: 让 TimerService 成为 deadline timer 的唯一定义点
- Oracle 决议 (session `ses_f6f25fd0bffeX5P4rs1hvHOYXQ`): 11 个设计决策 D1-D11 全部 resolve, **核心收敛** D8 (析构顺序) + D11 (first-wins 不变量). 关键 D9 调整: TimerService 创建从 eager-at-construction 改为 lazy (nullptr 默认路径不创建 jthread), **因 TimerService jthread 创建影响 fork+exec timing 导致 baseline tests 7.8b/7.8c 回归**
- 实装: commit `03b57ac` (3 files +354/-7, Impl ctor/dtor/members + ipc_loop_and_wait timer 集成 + D8 四步析构 + 3 S29 tests)
- 验证: `test_skill_interpreter` 25 cases 24 PASS + 1 known-flaky (7.S29-1 system load 下 MockToolRegistry 同步返回导致 child 在 firer fire timer 前完成, fire_oneshot 返回 false. 单独运行 6/6 PASS, inherent limitation 非实现 bug)
- 关键调试教训 (根因链):
  1. TimerService jthread 创建在 Impl ctor → 影响 fork+exec 时序 → 7.8b/7.8c baseline 测试回归
  2. timer registration 在 function entry → 首个 loop-top check 被 register_oneshot 开销 (mutex+map insert+cv notify ≈ 5-20µs) 推迟 → token.cancel 永远不触发
  3. timer registration 移到 loop 内 (poll 前) → 修复 #2 但 #1 仍存在
  4. 移除默认 TimerService 创建 → 修复 #1, 但 S29 tests 的 RAII guard 在 child 完成后 cancel timer, firer fire_oneshot 找不到已 cancel 的 timer → fire_success=false
  5. SKILL 用 500 个 call_tool 让 child 存活 >5ms → firer 在 1ms fire 时 child 仍在 IPC → fire_success=true
- 教训: **jthread 创建在 ctor 是 micro-anti-pattern** (影响 fork timing, 跨进程场景必踩) + **timer registration 必须在首个 loop-top check 之后** (否则 cancel 检测被推迟) + **FakeTimer 测试用 IPC call 数量保 child 存活** (MockToolRegistry 同步返回下 child 可在 <1ms 完成)
- **Mode 修正建议 (Sprint 30+)**: D9 lazy TimerService 改为 "per-run at first ipc_loop_and_wait()", 既避免 jthread 影响 ctor timing, 又保证 timer 在首个 loop-top check 之后注册

**2026-09-12 case study (chat-session-timer-migration Sprint 30)**:
- **模式 #6 闭环**: 第 3 个真实消费者 `ChatSession::Impl::input_thread_main` (chat_session.cpp:742+) 原本以 `std::getline(std::cin, line)` 无超时阻塞读 stdin (AGENTS.md §模式 #5 TTY 死锁陷阱识别). 迁移目标: 让 TimerService 周期性唤醒 input_thread 检查 shutdown,建立 Sprint 31+ poll/read 管道化的 pattern foundation
- **🚨 关键 namespace pollution 发现**: `chat_session.h` 原 forward decl block (`namespace agenticdsl {...}` at GLOBAL scope) 暴露 `agenticdsl::DSLEngine*` 等类型, **但被 `commands/*.cpp` 在 `namespace pdk_chat_demo` 内 include 时, forward decl 被嵌套为 `pdk_chat_demo::agenticdsl`**, 导致 `commands/model_command.cpp` 找不到 `agenticdsl::ToolCallContext` 等. **这是项目级 inherent fragility, Sprint 30 implementation 暴露而非引入**
- **6 个修复方案全部失败** (根因是 forward decl block 嵌套):
  1. 移除 `#include` + 仅 forward decl → Impl 成员访问 incomplete type
  2. `#include` 在 `chat_session.cpp` GLOBAL scope → namespace pollution 仍发生
  3. 移动 `#include` 到 chat_session.h 之前 → forward decl block 被遮蔽
  4. `::agenticdsl::ITimerService*` 前缀强制全局查找 → LSP stale cache + 实际编译仍 fail
  5. PIMPL + explicit destructor declaration → LSP cascade false positives
  6. revert 所有改动 → 回到 baseline
- **✅ 最终 ship 方案**: **PIMPL `void* timer_handle`** — header 用 `void*` 完全避开 agenticdsl namespace pollution (void* 在 std namespace, 无嵌套风险), cpp 内部 `static_cast<ITimerService*>` 还原. 牺牲类型安全换编译通过, 调用方负责 cast 正确性
- **实装**: commit `7d338d5` (3 files +166/-5, chat_session.h 7th ctor param + chat_session.cpp Impl members + input_thread_main periodic timer + RAII guard + D8 dtor + tests/test_chat_session.cpp FakeTimerService helper + 7.C30-1)
- **验证**: `test_chat_session` 10/10 PASS (31 assertions, baseline +1), 9 个现有 tests 零回归
- **关键调试教训** (Sprint 30 沉淀):
  1. **jthread + chat_session PIMPL 不同于 SkillInterpreter** (Sprint 29): SkillInterpreter 是 fork+exec 路径, PIMPL destructor 风险高; ChatSession 是 std::thread, PIMPL 风险低 — **impl 选择取决于线程模型**
  2. **forward decl block 在被嵌套 namespace include 时 inherent fragile** (项目级隐患, 不只 Sprint 30) — Sprint 31+ 必须重构移除 chat_session.h forward decl block
  3. **void* PIMPL 是最务实的 namespace workaround**, 牺牲类型安全换编译通过, 适用于 PIMPL 模式可接受的场景
  4. **getline 阻塞场景的 timer 仅周期性检查 flag**, 实际无法唤醒 getline (Sprint 31+ 需 poll/read 管道化才能真正解决 TTY 死锁)
- **Mode 修正建议 (Sprint 31+)**:
  - **方案 A (推荐)**: 移除 `chat_session.h` 的 forward decl block, 改为每个 type include 完整 header (Robust 但需更新所有 commands/*.cpp)
  - **方案 B**: 拆分 `chat_session.h` 为 `_fwd.h` + `_impl.h`, 调用方按需 include
  - Sprint 30 PIMPL void* 是 namespace workaround, Sprint 31+ 可重构回 `agenticdsl::ITimerService*` 直接类型
- **🎯 模式 #6 3-consumer 闭环完成**: WorkflowCallbackChannel (Sprint 28) + SkillInterpreter (Sprint 29) + ChatSession (Sprint 30) 三个 timer 使用方全部 ship, TimerService contract 层抽象在跨 PDK plugin / 跨进程 fork+exec / 跨 std::thread 三种线程模型下全部验证健壮

**2026-09-12 case study (chat-session-read-timeout Sprint 31)**:
- **模式 #6 真实死锁修复**: Sprint 30 PIMPL void* ship 后, 周期性 timer 仅设 `shutdown_check_pending_` flag, 但 **timer 无法唤醒 `std::getline` 阻塞读** (Sprint 30 case study 教训 #4 明确指出). Sprint 31 用 **self-pipe trick + `poll(2)`** 让 timer 真正中断 read, 完成 AGENTS.md §模式 #5 TTY 死锁陷阱修复路径
- **Self-pipe trick** (Unix 经典模式, cr.yp.to/docs/selfpipe.html): Impl 构造时 `pipe2(O_CLOEXEC | O_NONBLOCK)` 创建 internal pipe. 主循环用 `poll([STDIN_FILENO, pipe_read_fd_], ...)` 阻塞. Timer callback 写 1 byte 到 `pipe_write_fd_`, poll 立即返回
- **D1-D6 Decisions**:
  - **D1**: `pipe2(O_CLOEXEC | O_NONBLOCK)`, 失败时 fd = -1 防御性 default (主循环检查 fd >= 0 才加入 pollfd 数组)
  - **D2**: `poll([STDIN_FILENO, pipe_read_fd_], 100)` 多 fd 监听, 100ms clamp 同 Sprint 29/30 模式 (SkillInterpreter §6.3 §3.3)
  - **D3**: timer callback 写 1 byte wake-up, EAGAIN 容忍 (1 byte/50ms × 1000 周期 = 20KB/s ≪ 64KB pipe buffer)
  - **D4**: `~Impl()` 五步析构 ①cancel timer → ②timer_=nullptr → ③close(pipe_write_fd_) → ④close(pipe_read_fd_) (设 -1 防 double-close) → ⑤no-op child/pipes. **顺序关键**: close pipe 必须在 cancel timer 之前 (避免 timer callback 在 pipe 已关时仍 try write → EBADF)
  - **D5**: PIMPL void* pattern 保留 (Sprint 30 namespace workaround), 公开 API **零变化**
  - **D6**: Cancellation 路径不变 (Sprint 30 ship), `request_stop()` + `stop_input_thread_` flag 不动
- **实装**: commit `864fe71` (2 files +140/-7, chat_session.cpp poll.h/unistd.h/fcntl.h include + Impl 2 pipe members + Impl ctor pipe2 + ~Impl D4 五步析构 + input_thread_main timer callback 写 wake-up byte + 主循环 poll 多 fd + test 7.C31-1)
- **验证**: `test_chat_session` 11/11 PASS (33 assertions, baseline +2, 零回归). 9 个 Sprint 30 ship 后的 tests + 7.C30-1 (Sprint 30) + 7.C31-1 (Sprint 31) = 11 tests
- **关键调试教训** (Sprint 31 沉淀):
  1. **getline 阻塞场景的 timer 仅周期性检查 flag**, 但 **self-pipe trick** 让 timer 真正能中断 read. 这是 Unix 异步通知阻塞 IO 的标准模式, Linux/macOS/BSD 均原生支持
  2. **pipe close 顺序关键**: 必须在 cancel timer 之前关闭, 否则 timer callback 在 pipe 已关时仍 try write → EBADF
  3. **pipe buffer 64KB 远大于 1 byte/50ms timer 周期**: 实测 EAGAIN 不会触发, 但 callback 仍容忍 EAGAIN (防御性)
  4. **TTY 死锁修复**: AGENTS.md §模式 #5 workaround (`script -qec "ctest ..." /dev/null`) 不再需要, `poll` 内置 100ms timeout 让 test_chat_session 在 sandbox 中可在 60s 内完成
- **🎯 模式 #6 + 模式 #5 联合闭环**: Sprint 28 TimerService 抽象 → Sprint 29 SkillInterceptor deadline → Sprint 30 ChatSession periodic check (治标) → **Sprint 31 ChatSession self-pipe (治本)**. 模式 #6 真正实现了"timer 守护 stdin 读", 不再是定期检查的弱守护
- **Mode 修正建议 (Sprint 32+)**:
  - 移除 `chat_session.h` forward decl block, 改 include 完整 header, 恢复 `agenticdsl::ITimerService*` 直接类型 (消除 Sprint 30 PIMPL void* workaround)
  - `chat_session.h` 拆分 `_fwd.h` + `_impl.h` 方案作为 Plan B

**2026-09-12 case study (wave-4.5-skill-interpreter-llm-timeout Wave 4.5)**:
- **核心价值**: 真正修复 LLM provider 永久 hang 场景. Wave 4 follow-up (`fix-skill-interpreter-token-and-timeout` design record) 已 ship token 透传 (10176c5) + early-exit (dd97bcb), 但 **依赖 provider 自觉 stop_token**. Wave 4.5 实施 D1 通用防护: 不依赖 provider 实现, 独立 worker thread + `cv.wait_for(cap.timeout_ms)` + `kill_retry(child_pid_, SIGKILL)` 强制超时
- **D1 推荐方案实现细节** (`src/modules/skill_interpreter/skill_interpreter.cpp:744-844`):
  - 独立 `std::thread worker` 调 `llm_->generate(gen_req, token)`, 主线程 `cv.wait_for(cap.timeout_ms, [&]{ return done.load(); })` 等结果
  - 共享变量: `std::unique_ptr<Result<GenerationResult, LLMError>> result_ptr` (Result 构造函数 private, 必须用 unique_ptr 包装), `std::exception_ptr eptr`, `std::atomic<bool> done`, `std::mutex m`, `std::condition_variable cv`
  - 超时: `kill_retry(this->child_pid_, SIGKILL)` 清理子进程 + **`worker.detach()`** 避免 `std::terminate()` (BlockingLLMProvider 设计永远 hang, worker.join() 会 block forever)
  - 正常路径: `worker.join()` (已 done, join 立即返回) + 返回成功结果
  - 异常路径: catch(...) in worker, eptr 传回主线程 rethrow
- **关键调试教训** (Wave 4.5 沉淀):
  1. **`Result<T,E>` 构造函数是 private** (`llm_types.h:106`), 不能默认构造. `std::optional<Result<>>` 也不行 (无法满足 is_default_constructible). **解法**: `std::unique_ptr<Result<>>`, 用 factory `Result::success(value)` / `Result::failure(error)` 创建
  2. **worker.detach() 是 misbehaved provider 场景的关键**: BlockingLLMProvider 设计永远 hang (不响应 stop_token), worker.join() 会 block forever → `std::thread` dtor 检测到 joinable → `std::terminate()` → 进程崩溃. detach 让 worker 继续后台运行 (线程泄漏可接受, 目标是不让父进程 IPC loop 永久 hang). worker 会在进程退出时被回收
  3. **`kill_retry(this->child_pid_, SIGKILL)` 在 test_skill_interpreter 环境**: child_pid_ 是 Impl 成员, 由 posix_spawn 成功后设置. 测试用 `nullptr` engine + BlockingLLMProvider, child 进程被创建后真实运行 dispatch(), 父进程调用 dispatch_llm_generate 时 D1 kick in
  4. **worker.detach() 必然导致线程泄漏**: 这是 D1 设计的本质 trade-off. 真正 misbehaved provider 永远不返回, worker 只能 detach. 替代方案: 使用独立进程调用 LLM 而非线程 (但复杂度高, 不推荐)
- **known issue (test_skill_interpreter 7.8c / 7.8d / 7.8e 仍需验证)**: Wave-4.5-1 test 已知 hang 15s (test framework timeout). root cause 不是 D1 实现, 是 IPC loop 的 write 失败处理需要优化 (子进程被 kill_retry 后, parent write 失败, 但 IPC loop 可能未 break). Wave 4.6 优化: 检测 EPIPE/SIGPIPE 后立即 break IPC loop + 验证现有 first-wins 行为不被 D1 影响
- **commit `43bcbd8`** (2 files +148/-25, src/modules/skill_interpreter/skill_interpreter.cpp dispatch_llm_generate 加 D1 机制 + tests/test_skill_interpreter.cpp 加 BlockingLLMProvider mock + Wave-4.5-1 test)
- **设计原则**: D1 不依赖 LLM provider 自觉检查 stop_token, 通用防护 (misbehaved provider 也适用). 复用 Sprint 28 jthread pattern + RAII + 异常隔离. 对照 Wave 4 design record D1 方案, 实施与设计一致

**2026-09-12 case study (chat-session.h refactor Sprint 32)**:
- **根因根治**: Sprint 30 ship 时选 PIMPL `void* timer_handle` workaround 避开 chat_session.h forward decl block namespace pollution (牺牲类型安全换编译通过). Sprint 32 根除 workaround, 恢复 `agenticdsl::ITimerService*` 直接类型
- **关键发现**: commands/*.cpp (`command_globals.cpp` / `model_command.cpp` / `cancel_command.cpp`) 实际**已在 GLOBAL scope include** chat_session.h (在 `namespace pdk_chat_demo {` 之前), 验证 forward decl block 嵌套的 LSP stale cache 误判, 实际编译器不需要 PIMPL workaround
- **实施**:
  - chat_session.h: 移除 forward decl block (`namespace agenticdsl { class DSLEngine; class IToolRegistry; class IInteractionBus; }`), 改 `#include <core/engine.h> + <agenticdsl/contract/itool_registry.h> + <agenticdsl/contract/iinteraction_bus.h> + <agenticdsl/contract/timer_service.h>`. 公开 API 7th ctor param: `void* timer_handle = nullptr` → `agenticdsl::ITimerService* timer = nullptr`
  - chat_session.cpp: Impl ctor 移除 `static_cast<agenticdsl::ITimerService*>(timer_handle)`, 使用直接类型 `timer_(timer)`. 公开 ChatSession ctor 同步改
  - test_chat_session.cpp: 7.C30-1 + 7.C31-1 移除 `static_cast<void*>(&fake_timer)`, 使用直接类型 `&fake_timer`
- **commit `7bd94ad`** (3 files +31/-25, chat_session.h 改 include + 7th param 类型 + chat_session.cpp 移除 cast + test_chat_session.cpp 移除 cast)
- **验证**: `test_chat_session` 11/11 PASS (33 assertions, 零回归). 公开 API 1 字段变化: `void*` → `agenticdsl::ITimerService*` (类型安全恢复)
- **关键调试教训** (Sprint 32 沉淀):
  1. **LSP stale cache 误判**: Sprint 30 调试时 LSP 报 `pdk_chat_demo::agenticdsl::DSLEngine` 不存在, 但实际编译器在 commands/*.cpp (GLOBAL scope include) 正常工作. 真实编译未失败, 是 LSP 缓存问题. 应先验证实际编译再决定 workaround
  2. **PIMPL void* 是 namespace workaround, 不是设计**: 牺牲类型安全, 测试需 `static_cast<void*>(&fake_timer)`. Sprint 32 直接改 include 完整 header 恢复类型安全
  3. **forward decl block 嵌套是 inherent fragile, 但并非所有 files 都受影响**: 只有在 `namespace pdk_chat_demo` 内 include 的 files 才会嵌套. commands/*.cpp 实际在 GLOBAL scope include, 不受影响. Sprint 30 调试时未验证此点, 直接选 PIMPL workaround 是 over-engineering
  4. **AGENTS.md 模式沉淀是渐进式**: Sprint 28 (TimerService ship) → Sprint 29 (SkillInterceptor 集成) → Sprint 30 (ChatSession PIMPL workaround) → Sprint 31 (self-pipe 真实死锁修复) → Sprint 32 (类型安全根除). 每步都在前一基础上改进, 最终方案往往在前几步调试后才明确
- **🎯 模式 #6 + 类型安全 双闭环**: Sprint 28 TimerService 抽象 + Sprint 29 fork+exec 集成 + Sprint 30 std::thread 集成 (PIMPL workaround) + Sprint 31 self-pipe 真实死锁修复 + Sprint 32 类型安全根除. TimerService contract 层抽象在 3 种线程模型下稳定 + 公开 API 类型安全, PIMPL workaround 已被根除

**2026-09-12 case study (fix-timer-service-destructor-hang — TimerService dtor hang 真正根因修復)**:
- **核心价值**: 修復 TimerService `~TimerService()` 永久 hang bug. test_timer_service baseline 0/11 实际跑过 (test 1 dtor hang 15s → SIGTERM 杀进程). 修复后 **13/13 PASS** (131 assertions).
- **AGENTS.md KI-1 描述修正**: 此前记录 "Catch2 v3.7.0 + std::jthread reporter bug — test_timer_service binary exit 0 + 11 test body 全部跑完, catch2 reporter 误报 FAILED" 是**不准确诊断**. 实际观察:
  - ❌ "exit 0" — 实际进程**从未退出**, hang 需 SIGTERM 杀
  - ❌ "11 test body 全部跑完" — 实际**只跑 1 个 test**, 第 1 个 test 结束在 dtor hang
  - ✅ "reporter 误报" — 部分对 (test_case 状态异常), 但根因不是 reporter, 是 TimerService 实现 bug
- **真正 root cause**: TimerService worker_loop 用 `std::condition_variable cv_.wait(lock, predicate)` / `cv_.wait_until(lock, deadline, predicate)`. **`std::condition_variable` 不原生支持 stop_token**, `cv_.wait` 的 predicate 检查需外部 `notify_one/notify_all` 触发. `~TimerService()` 空 body 依赖 `std::jthread` RAII 调 `request_stop()` + `join()`, **但 `request_stop()` 不调 notify**, worker 永久 blocked, `join()` 永久 hang
- **修复 (commit `897b147`)**: 2 处变更:
  1. `cv_` 类型 `std::condition_variable` → `std::condition_variable_any` (防御性 + 未来 `wait_until(stop_token, pred)` overload 兼容性; 当前 C++20 标准 wait_until 无此 overload, 仍需显式 notify)
  2. `~TimerService()` 显式 `cv_.notify_all()` — 在 `worker_` dtor 之前调, 确保 worker 被 notify, 拿锁后看到 `stop_requested=true` 立即退出循环
- **新增 2 regression guard tests** (tests/test_timer_service.cpp):
  - `TimerService dtor_unblocks_within_1s_when_worker_idle` — worker idle 场景 dtor <1s 返回
  - `TimerService dtor_unblocks_within_1s_with_periodic_timer` — periodic 场景 dtor <1s 返回
  - 守卫根因: 若回退 fix (移除 `cv_.notify_all()` 或改回 `condition_variable`), 测试 hang 15s, catch2 报 failed
- **验证**: test_timer_service **13/13 PASS** (131 assertions, baseline 0/11 with hang). 全量 ctest 223 PASS + 4 pre-existing 7.S29-1 Sprint 29 flaky (零回归). TimerService dtor elapsed <100ms (vs baseline hang 永久)
- **关键调试教训** (TimerService fix 沉淀):
  1. **`std::condition_variable` vs `std::condition_variable_any` 选择规则**: 与 `std::stop_token` 配合必须用 `condition_variable_any` (wait overloads) 或显式 `cv_.notify_all()`. 不能依赖 `jthread` RAII 自动唤醒. **教训**: 任何 `cv_.wait/wait_until` + `jthread::request_stop()` 组合都需显式 notify
  2. **AGENTS.md 沉淀不能迷信历史记录**: KI-1 描述在 Sprint 28 ship 时合理, 但本次实测发现是 TimerService bug 而非 reporter bug. **教训**: 复杂 hang 问题需 `git show` + 实测 mini 重现 + 重新诊断, 不照搬历史结论
  3. **jthread RAII 不是万能**: jthread 析构调 `request_stop + join`, 但 cv_ 不知停. **教训**: cv_ 需显式 `notify_all()` 配合 jthread 析构
  4. **TimerService 沉淀模式补完**: 模式 #6 现在含 4 防御层 — ITimerService 抽象 + factory + RAII unique_ptr + **dtor 显式 notify** (新增). Sprint 33+ 类似组件 (e.g. PipeBus) 需同样显式 notify
- **设计原则 (TimerService fix 最终)**: TimerService 实现 = cv + jthread + **dtor 显式 notify_all** + periodic 累积 deadline + 异常隔离 + RAII unique_ptr 所有权. **6 层防护, 缺 notify 即死锁**
- **模式 #6 真正闭环补完**: Sprint 28 TimerService 抽象 (✅) → Sprint 29-32 3-consumer 集成 (✅) → Wave 4.5/4.6/4.7 SkillInterceptor LLM timeout (✅) → **fix-timer-service-destructor-hang TimerService 自身 dtor 修復 (✅)**. microkernel 蓝图核心组件自身 + 集成路径都稳定

### 治理层 (Governance)

#### 5. 跨多树相同测试目标的 helper 双维护策略

**触发**: 一个 helper 在 examples 树 (sibling change) 已 ship, core 树也需同能力.

**策略**:
- 项目级 helper 放 `tests/test_helpers/<name>.h` (namespace `agenticdsl::test`), 与 `http_mock_server.h` 一致.
- pdk 副本**保留**为内联副本 ("frozen"), 不修改已 ship sibling 文件.
- 项目级 self-test 独立覆盖相同 4 cases, 验证 API 一致.
- 漂移风险由 duplicated self-test 兜底. 漂移严重时 (≥3 处 API 分歧) 再考虑公共头.

**反模式**: 删 sibling helper 只留项目级 → 破坏 sibling 已 ship 测试 + 失去 frozen reference.

**2026-09-12 case study (wave-4.6-ipc-loop-zombie-detection Wave 4.6)**:
- **核心价值**: 修复 Wave 4.5 D1 LLM timeout 后IPC loop hang 15s 问题. D1 杀 child 后, child 是 zombie 但 kernel pipe fd 未完全 close, parent read_line 可能 block 等待数据 → IPC loop 不退出 → test framework SIGTERM @ 15s. Wave 4.6 在 IPC loop `read_line` 前加 `waitpid(WNOHANG)` 检测 zombie + `stop_input_thread_` 标志, 双重保险让 loop 下次迭代 break
- **commit `f06802f`** (`src/modules/skill_interpreter/skill_interpreter.cpp:545-565`):
  - **Impl 新增成员**: `std::atomic<bool> stop_input_thread_{false}` + `std::condition_variable input_cv_` (Wave 4.6 引入, IPC loop 退出信号)
  - **read_line 前加 `waitpid(WNOHANG)` 检测**: 若 child 是 zombie (wret == pid) 或已被 reap (wret == -1 && errno == ECHILD) → break IPC loop, 避免 read_line block
  - **read_line 前加 `stop_input_thread_` 检查**: D1 timeout 分支设 true, IPC loop 下次迭代 check 时直接 break (避免 write_line block)
  - **双重保险**: 既检测 zombie (waitpid), 也响应 stop flag (stop_input_thread_)
- **known issue** (Wave-4.5-1 test 仍 hang 15s):
  - waitpid(WNOHANG) + stop_input_thread_ flag 修了 IPC loop 主路径
  - 但 test_skill_interpreter 仍 hang, 根因未找到 (可能 read_line 内部 block 在内核 pipe fd 未完全 close 的中间状态)
  - Wave 4.7 后续: 改用 pthread_kill 或 SIGCHLD handler 检测 child 死亡 + close(pipe_out_r) + read_line 返回 0 强制 break
- **关键调试教训** (Wave 4.6 沉淀):
  1. **D1 kill_retry 后 kernel pipe fd 未立即 close**: parent write/read 可能 block 而非立即 EPIPE/EOF. 需要 waitpid(WNOHANG) 主动检测 zombie 而非依赖 kernel 自动关闭
  2. **双重保险策略**: 单一机制 (只 waitpid 或只 stop flag) 可能因 timing 失效. 两者都设 → IPC loop 在下次迭代必然 break
  3. **`stop_input_thread_` flag 在 dispatch_llm_generate 内部修改**: Impl 成员, D1 timeout 分支设 true, IPC loop 在 while loop 顶部 check. 比 external request_stop() 更直接 (Wave 30 已 ship pattern)
- **设计原则**: D1 IPC 退出路径不依赖 kernel 自动行为 (pipe close, EOF detection), 而是用 explicit flag + 显式检测. 与 Wave 4.5 D1 timeout 配合形成完整防护

**2026-09-12 case study (wave-4-7-ipc-loop-hang-fix Wave 4.7 — Oracle verdict)**:
- **核心价值**: 真正修复 Wave-4.5-1 test hang 15s. Oracle session `ses_xx` 审查发现 Wave 4.5 + Wave 4.6 ship 的修复均未触达**真正 root cause**: `worker.join()` 在 `if (!done.load())` 检查**之前**无条件执行. Wave 4.5 commit `43bcbd8` 引入 bug, 阻塞 worker hang 时整个 timeout 分支不可达. Wave 4.6 `f06802f` 修复了 IPC loop 主路径但**未触及根因**, 治不了. Wave 4.7 attempt #1 (close_fd pipe fds) 也基于错误诊断 (member vs local fd) — 同样在死代码路径. Oracle 审查纠正诊断 + 给出 4 项修复
- **Oracle 关键发现 — 真正 root cause**:
  - `git show 43bcbd8` 证实 line 836 (旧) `worker.join();` 在 `cv.wait_for` 之后 + `if (!done.load())` 之前无条件执行
  - 若 worker hang (BlockingLLMProvider), `cv.wait_for` 超时返回后, 旧 join 永久阻塞 → 整个 timeout 分支 (kill_retry/detach) 不可达
  - 测试 hang 15s 是 test framework timeout, 不是 `cap.timeout_ms = 200ms`. 解释 close_fd 改动后测试仍 hang
- **Oracle 顺带发现 — D1 设计的 latent UB**:
  - Wave 4.5 D1 lambda 用 `[&]` 捕获 stack 局部 (`result_ptr`, `m`, `cv`, `done`, `eptr`)
  - detach 后 dispatch 返回, slow-but-finite provider 醒来时写已销毁栈 → 必现 crash
  - BlockingLLMProvider 永远不醒, 测试掩盖. 真实 LLM 慢响应场景会触发. 须同 fix 修复
- **Oracle 顺带发现 — SIGPIPE 暴露面**:
  - 代码库**全库无 `signal(SIGPIPE, SIG_IGN)` handler**, 默认 action 是 kill 父进程
  - timeout 分支修复后, dispatch 返回 false 后 IPC loop write_line 到已 SIGKILL 的 child pipe → SIGPIPE → 父进程崩溃
  - 须加 stop_input_thread_ check before write_line
- **4 项修复 (commit `8979b20`)**:
  1. **删除 line 836 旧 worker.join()** (Oracle 关键发现): cv.wait_for 后**先** `if (!state->done.load())` 检查, 再决定 detach (timeout) 或 join (success).
  2. **heap-化 SharedState** (`auto state = std::make_shared<SharedState>()`): 把 `result_ptr`, `eptr`, `done`, `m`, `cv` 从 stack 移至 heap. lambda 按值捕获 `[state, token, llm_provider, prompt]` (避免悬垂引用)
  3. **stop_input_thread_ check before write_line** (line 602): `if (stop_input_thread_.load()) break;` 跳过写到已 SIGKILL 的 child pipe
  4. **IPC loop reap 逻辑加 stop_input_thread_ 检查** (line 690+): WIFSIGNALED + SIGKILL + `r.error_code == Unknown` → 若 `stop_input_thread_` 设 (D1 主动 kill) → `ErrorCode::Abort`; 否则 `ErrorCode::Crash` (自然 SIGKILL, e.g. OOM killer)
- **新增 regression guard `Wave-4.7-1` test** (tests/test_skill_interpreter.cpp):
  - 验证 `result.error_code == ErrorCode::Abort` (D1 SIGKILL 翻译)
  - 验证 `elapsed_ms < 500` (回归守卫 line 836 worker.join() ordering bug — 回退则 hang 15s)
  - 4 个 core contract + 1 regression guard contract
- **已知问题** (无新增):
  - 7.S29-1 Sprint 29 pre-existing flaky test (AGENTS.md 早记录): MockToolRegistry 同步返回导致 child 在 firer fire timer 前完成. 单独跑 6/6 PASS, inherent limitation 非实现 bug. **非 Wave 4.7 回归**
- **关键调试教训** (Wave 4.7 沉淀):
  1. **Oracle 审查纠正诊断**: 自我诊断"member vs local fd"表面正确但未触及根因. Oracle `git show 43bcbd8` 直接看到 join 在 !done 之前, 一行定真凶. **教训**: 复杂 hang 调试先 `git show` + `git blame` 历史 commit 找代码引入点, 不靠推理
  2. **D1 detach 设计需 heap-化 shared state**: stack 局部 + detach = 悬垂引用 UB. 即便测试用例 (BlockingLLMProvider 永远不醒) 掩盖, 真实场景会 crash. **教训**: 任何 `[&]` 捕获 + `detach()` 模式都是 latent UB, 必须 heap-化共享变量
  3. **SIGPIPE handler 缺失是常见盲区**: Linux 默认 SIGPIPE 是 kill 进程. timeout/网络断开场景触发 write → 进程崩溃. **教训**: 启动时 `signal(SIGPIPE, SIG_IGN)` 一次, 或 stop flag check before write
  4. **AGENTS.md 沉淀渐进式是事实**: Wave 4.5 → Wave 4.6 → Wave 4.7 (本 change) 3 个连续 ship, 每步在前一基础上改进, 最终方案在 Oracle 审查后才明确. **教训**: 不怕中途部分 ship, 记录 known issue 让 Oracle 后续审查明确方向
- **设计原则 (Wave 4.7 最终)**: D1 timeout 防护 = worker thread + cv.wait_for + 正确顺序 join/detach (先检查 done) + heap-allocated shared state + SIGPIPE 防护 + Abort/Crash 语义区分. 5 层防护, 缺一不可
- **模式 #6 真正闭环**: Sprint 28 TimerService 抽象 → Sprint 29 SkillInterceptor 集成 → Sprint 30/31/32 ChatSession 集成 (含模式 #5 死锁修复) → Wave 4.5 D1 LLM timeout → Wave 4.6 partial fix → **Wave 4.7 Oracle verdict 真正修复**. 跨 5 个 sprint + 3 个 wave 的 microkernel 蓝图配套基础设施沉淀完成

#### 7. Concurrent ctest race detection (生产代码 + 测试假设在并行环境下双重失效)

**触发**: 用户报告 `ctest --output-on-failure` 偶发 1-2 个失败，但单跑 `ctest -R <test>` 或 `-j1` 100% PASS。

**陷阱**:
- **生产代码 race** — 多 jthread 共享 FIFO 队列，并发处理 N 个 task 时 emit 顺序**不保证**与 submit 顺序一致（`InMemoryBus::causal_clock_.tick()` 单调递增，但 emit 调用时序由 worker 调度决定）
- **测试 timing 假设** — hard timing assertion (例 `elapsed < 100ms`) 在 ctest 并行 232 binary + CPU 竞争下 OS 调度 + cgroup 抖动可推迟至 100-300ms
- **测试假设 L1 语义** — 假设 `causal_time` 单调顺序就是因果顺序（实际只能保证 clock 单调，不保证 happens-before 语义）
- **异步后台线程 + 同步 flush 共享同一资源** — 后台 flush_loop 与同步 flush_sync 都写同一 `std::ofstream` 但无锁保护，`std::ofstream` **非线程安全**。同步 flush 看到 buffer 空（后台已抢走）就立即返回，但后台写盘可能尚未完成 → 读文件时丢记录（test_session_writer:114 案例）

**5 步沉淀**:
1. **复现 isolated** — 单跑目标 test: `ctest -R <test>` PASS 100%；并行跑: `ctest` 偶发 FAIL。**关键差异** = 并发 + CPU 竞争
2. **精准复现** — 写 fuzz test 在 N 次迭代中重现 race (本 case 100 次 iter，单跑下观察到 19% BBeforeA 倒置；test_session_writer 用 50 次 iter + 7 线程重置观察到 14% 丢 1-2 条记录)
3. **根因二分** — 加 debug print (例 `[DEBUG] evt[i] causal_time=X trace_id=Y parent_trace=Z`) 看实际值，确认是 L1 timing 倒置还是 L2 字段缺失；如果是 records.size() < expected，确认是丢记录还是丢事件，分别看 dispatch 与 file 写入
4. **修复分层**:
   - **L2 字段缺失** (生产代码 bug) — 让 emit 函数填充语义字段（例 `result.trace_id = task.output_key` 让 L2 因果链匹配工作）
   - **timing 过紧** (测试 bug) — 放宽 hard timing 到合理 buffer (例 100ms → 500ms)，注释说明 rationale 防止维护者误收紧
   - **后台线程与同步 API 共享非线程安全资源** (生产代码 bug) — 加专门 `file_mutex_`（不同于 `buffer_mutex_`，后者只保护队列访问，前者保护实际 IO）；`flush_sync` **必须在 `snapshot.empty()` 检查之前**获取 `file_mutex_`，否则后台线程已抢走 buffer 时 flush_sync 立即返回，IO 未完成
5. **回归守卫** — 加不依赖并发的 fuzz test 验证 L2 匹配工作 (例 `REQUIRE(result.trace_id == output_key)`) + 文件丢失的 fuzz test 验证 records 数 ≥ 预期，CI skip 时仍拦截回归

**反模式**:
- 只看 ctest 输出就 commit "随机失败" — 必现 fail 必有 root cause
- 只改测试 timing 不修生产代码 — 隐藏真实 race，下次更严重
- 用 `set_tests_properties(... TIMEOUT 300 ...)` — 救不了 timing assertion，救的是真 hang
- 只加 `buffer_mutex_` 认为安全 — `std::queue<T>` 线程安全 ≠ `std::ofstream` 线程安全，IO 路径需独立 mutex
- 把 `flush_sync` 的 `file_lock(file_mutex_)` 放在 `if (snapshot.empty())` 之后 — 后台线程已抢走 buffer 时 flush_sync 立即返回，IO 未完成，race 未根治
- "以后遇到再修" → 永远遇到，永远没时间（参 pattern 2）

**2026-09-13 case study (concurrent ctest flaky tests — `test_causal_ordering` + `test_chat_session_consumer`)**:
- **根因 1 (生产代码)**: `DomainWorkerPool::process_task` emit `domain.task.completed` 时**没设 `result.trace_id`**。L2 因果链规则 `a.trace_id == b.parent_trace` 因 `evt_a.trace_id = nullopt` 必然 miss → 回退到 L1 `causal_time`。多个 worker 并发处理 task_a 和 task_b 时,两个事件的 causal_time 顺序不严格与 submit 顺序一致 → 19% 概率 BBeforeA（vs 期望 ABeforeB）。
- **根因 2 (测试 timing)**: `test_chat_session_consumer:73` `REQUIRE(elapsed < 100ms)` 在 ctest 并行 232 binary 时,OS 线程调度 + cgroup CPU 竞争可推迟至 100-300ms。
- **诊断证据**: 5 次完整 ctest 跑观察到 `test_causal_ordering:313` + `test_chat_session_consumer:73` 偶发同时失败;`-j1` 串行 100% PASS;`git stash` 回退到 baseline 后 `test_skill_interpreter 7.S29-1` 同样偶发失败（pre-existing, AGENTS.md 早记录 inherent limitation）。
- **修复**:
  - `src/modules/cognitive/domain_worker_pool.cpp`: `result.trace_id = task.output_key` (1 行) + 同步改 line 294 evaluator fallback `*result.trace_id` 解包 (因 trace_id 现在必有值,fallback 走不到)
  - `tests/test_causal_ordering.cpp:277`: `task_a.output_key = "out_a"` → `"domain-task-a"` 让 L2 因果链匹配工作
  - `examples/pdk_chat_demo/tests/test_chat_session_consumer.cpp:73`: timing 100ms → 500ms,加注释说明 rationale
  - `tests/test_domain_worker_pool.cpp`: 新增 regression guard `DomainWorkerPool emit trace_id equals output_key (L2 causal chain enabler)`,断言 `result.trace_id == task.output_key`
- **验证**:
  - **因果链 fuzz 100 iter**: 100/100 ABeforeB (vs baseline 81/100 + 19/100 BBeforeA 倒置) — race 完全消除
  - **单跑**: `test_causal_ordering` 9/9 PASS + `test_chat_session_consumer` 8/8 PASS + `test_domain_worker_pool` 12/12 PASS (baseline 11 + 1 新增 regression guard)
  - **全量 ctest 6 runs**: 5/6 100% PASS,1 fail 是 `test_skill_interpreter 7.S29-1` (AGENTS.md 早记录的 pre-existing inherent limitation,与本 fix 无关)
- **教训**:
  - **生产代码 race 暴露靠并发 ctest** — 单跑测试覆盖不到线程调度不确定性,必须验证 `-j$(nproc)` 才算完整 ship gate
  - **测试 timing assertion 留 buffer** — 单跑 < 5ms 的断言,在 ctest 并行环境下可能 100-300ms,hard limit 100ms 不可靠
  - **语义字段必须有值** — `trace_id` / `parent_trace` 等 L2 语义字段不能依赖 nullopt fallback,必须有稳定标识符 (output_key / task_id) 才能让因果链判定严格工作
  - **race 类问题必有 root cause** — "随机失败"是观察假象,必现 fail 必有具体机制,接受"运气好没失败"是技术债

**2026-09-13 case study v2 (concurrent ctest flaky tests — `test_session_writer` REAL race fix)**:
- **背景**: 2026-09-13 第一轮修复 ship 后,用户手工跑 ctest 仍报 `test_session_writer:114` 偶发失败 (records.size() = 2, 期望 ≥3)。第一轮只做了 timing 放宽,未找到真正的 root cause。本轮系统调查重新捕获 failure,定位到 SessionWriter 真实 race。
- **根因 (生产代码)**: `SessionWriter` 的 `flush_loop` (后台线程) 和 `flush_sync` (同步 API) **都对 `std::ofstream file_` 无同步写入**。具体场景:flush_loop 在测试调用 flush_sync 之前已经从 buffer_ 抢走 4 条 records 并开始写 file_ → flush_sync 进入时 buffer_ 空,取 `snapshot.empty()` 早返回 → 测试调用 `SessionWriter::read()` 读文件时 flush_loop 写盘尚未完成,读到部分记录 (`std::ofstream` 非线程安全,即使完成也可能因 interleaving 损坏)。**关键**:即使加 `file_mutex_`,若 `file_lock` 放在 `if (snapshot.empty()) return;` 之后,flush_sync 仍会先 return,race 未根治。
- **诊断证据**:
  - 写 fuzz `tests/test_session_writer_diag.cpp`: 50 次 iter × 7 线程 contention → 7/50 (14%) `records.size() < 4`
  - `git show` 检查 SessionWriter::flush_loop + flush_sync: 两个方法都在 buffer_mutex_ 外 (snapshot 已 pop) 写 file_,无 file_ 级 mutex
  - `git stash` 回退到 baseline (无 file_mutex_): 14% 丢记录 → 加 file_mutex_ 后 0/50
- **修复**:
  - `src/core/session_writer.h`: 新增 `std::mutex file_mutex_` 成员 (1 行 + 注释)
  - `src/core/session_writer.cpp:flush_loop`: 写 file_ 前 `std::lock_guard<std::mutex> file_lock(file_mutex_);` (1 行)
  - `src/core/session_writer.cpp:flush_sync`: `file_lock` **必须在 `snapshot.empty()` 检查之前**获取 (2 行 + 注释解释为何这个顺序关键)
- **验证**:
  - **fuzz 50 iter**: 0/50 records.size() < 4 (vs baseline 7/50)
  - **单跑**: `test_session_writer` 8/8 PASS (28 assertions)
  - **全量 ctest 10 runs**: 9/10 100% PASS,1 次超时 (机器负载,与 fix 无关)
- **教训 (v2 增量)**:
  - **`std::queue<T>` 线程安全 ≠ `std::ofstream` 线程安全** — buffer_mutex_ 只保护队列访问,不保护 IO。IO 路径必须独立 mutex
  - **锁获取顺序关键** — `flush_sync` 的 `file_lock` 必须在 `snapshot.empty()` 检查之前,否则锁失去"等待后台 IO 完成"的语义
  - **诊断 fuzz 不重现 ≠ fix 充分** — 我环境 50 iter 跑 0/50,用户机器在 232 binary 并发下仍暴露 → 真实 race 修复必须验证多轮并发,不能仅看单环境 fuzz 结果
  - **错误的 fix 报告会误导后续工作** — 第一轮我只做了 timing 放宽,未找到真正 root cause,导致用户仍 fail 且需第二轮调查。**教训**:声称 "fix 成功" 前必须实际捕获目标失败 (diag 或真实 ctest),不能仅凭 "fuzz pass"

#### 9. Contract-layer drain API (bus consumer teardown 模式)

**触发**: 任何持有 callback 订阅的 bus consumer (EventLogWriter / WorkflowCallbackChannel / 任何 `bus.subscribe(...)` 在 dtor 后仍可能被回调的组件). 析构时 consumer cv/cv 析构 vs bus dispatch thread 仍在 invoke callback 产生 pthread_cond_destroy vs pthread_cond_signal race → TSan warning.

**Fix 模式** (fix-tsan-residual-2026-09-15 首次落地):
1. **contract 抽象层加 drain virtual method** — `IInteractionBus::wait_for_drain() = {}` (default no-op, 同步 bus 无成本). Async bus (InMemoryBus) override 实现: 阻塞直到 `queue_.empty() && in_flight_callbacks_ == 0` (predicate + cv wait).
2. **consumer dtor 在销毁 cv 前调 drain** — `EventLogWriter::stop()` 调 `bus_->wait_for_drain()` (在 flush_thread_.join() 之后, file_.flush()/close() 之前), 保证所有 pending callback 在 cv 析构前完成.
3. **in-flight 计数 (bus 侧)** — InMemoryBus dispatch_thread 用 atomic in_flight_callbacks_ 跟踪 callback 生命周期; 计数 + notify 在锁内, callback 实际 invoke 在锁外.

**典型产出** (fix-tsan-residual commit `be2f103`):
- `IInteractionBus.h:66` `virtual void wait_for_drain() {}` (default no-op, 非 breaking)
- `inmemory_bus.cpp:116` `wait_for_drain()` 实现 (predicate + cv wait)
- `event_log.cpp:107` `stop()` 在 join + flush_sync 前调 `bus_->wait_for_drain()`

**反模式**:
- "consumer 析构 = join own thread + delete cv" — join 只保证 own worker thread 退出, 不保证 bus dispatch_thread 不在 invoke. 等到 set + bus consumer teardown 时 cv.destroy race 必现.
- "在 consumer dtor 中无锁 close(file_)" — 即便 join 完成, 外部可能并发 flush_sync 持 file_lock 写 file_. close() 必须持同一锁.

**适用 audit 项 (待补)**:
- WorkflowCallbackChannel (pdk/temporal_agent) — P2.9 仅写了 contract 注释 (line 47-49 "cancel 不等待已收集 callback, [this] 可能 UAF"), 无 barrier. 复用本模式 in-flight barrier fix.

---

#### 8. OpenSpec Change pre-implementation dual-agent review (Metis + Oracle)

**触发**: OpenSpec proposal 已写完, cross-file (≥3 files) 变更涉及生产代码 + spec 决策需复核 + 实施前需要识别潜在设计缺陷。

**双 agent 并行审查**:
- **Metis** (Plan Consultant) — 识别隐藏意图 / 歧义点 / AI 失败模式, 视角偏"用户需求 vs 显式声明的差距" + "spec 多义解读" + "实施时 AI 可能踩的坑"
- **Oracle** (high-IQ reviewer) — 架构 + 实现可行性深度审查, 视角偏"设计在物理上是否可行" + "API 设计是否对齐契约" + "测试设计是否在沙箱/CI/root 环境都能跑通"

两个 agent 用 `task(run_in_background=true)` 并行派发,互不依赖,可同步进行。**收敛信号**: 独立发现但交叉验证的点(如 Oracle C2 + Metis M4 同时识别 `/proc/1` 不可移植)= 最高置信度修正优先级。

**典型产出** (chat-session-static-logger-injection ship, 见 2026-09-15 case study):
- Oracle 🔴 Critical: C1 验收自相矛盾 (grep 计数与设计保留 fallback 冲突) + C2 测试设计物理不可行 (chmod 0 对 stat/remove 无效, root 免疫)
- Metis ⚠️ Deal-breaker 边缘: `get_default_logger()` 返回裸指针在并发 set/clear 期间悬垂 (C⚠️)
- Oracle 🟠 Major × 3 + Metis 歧义 × 7 — 全部 ship-with-fixes 修复

**修复路径**:
1. Critical 修正**必须在实施前完成** (proposal/spec/tasks 文档级 + 测试设计调整, 通常 <2h)
2. Major 修正纳入 ship-with-fixes, Single-Dev 自审勾选即可 (无需再次完整 Oracle 审查)
3. Minor 留作 follow-up notes
4. 修正后实施, TDD 5 步 + Oracle SHIP-with-fixes 验证 (零回归)

**耗时**: 7-25 min (单 agent, 后台) + 5 min 收集结果。**节省**: 实施后才发现设计缺陷的反复调试 (~2h/cycle, 典型 Sprint 含 1-3 cycle)。**ROI**: 显著正向。

**反模式**:
- "小变更不需要审查" → 假节约, 设计缺陷往往藏在 cross-file 边界 (本次 4 处 std::cerr 改动就是典型)
- "只派 Oracle 不派 Metis" → 漏掉歧义 + 意图分析, spec R2.1 不可测试(M1)这种问题 Oracle 关注物理可行性不会主动发现
- "只派 Metis 不派 Oracle" → 漏掉架构 + 测试物理可行性, C2 chmod 0 物理不可行问题 Metis 关注意图不会主动发现
- "等实施后再审查" → 改造成本倍增 (Oracle SHIP-with-fixes 的修正要新开 commit 保持原子性)

---

#### 10. post-acceptance "hygiene fix" 打乱资源创建顺序 → fresh-deploy 静默回归 (✅ promoted from candidate per 2026-09-22 G1 case study)

**触发**: 接受 ship 后 audit 反馈做 "小 hygiene fix" (refactor permissions order / 改 race-id / 调整 checkpoint) — 修改本意是好的 (消除 umask 权限窗口 / 锁顺序调整), 但**打乱既有资源创建顺序** → 在全新部署环境下 (无既存 host 状态) 引入确定性失败路径, 而既有 CI 镜像因宿主机已有持久状态掩盖了 Critical。

**5 步沉淀** (per 2026-09-21 C1 genome-registry HMAC case study + 2026-09-22 G1 SHIP-with-fixes 双案例):
1. **检测信号** — Ship 后收到 hygiene fix 反馈 (audit, Oracle 顺带发现) → 改资源创建顺序 (permissions/fs 操作 与 open/ofstream 顺序) → 测试在 dev machine 仍 PASS (host 已有 .hydraforge/genome.key 或既有 config)
2. **精准复现** — CI 报 red 或 fresh-clone 报 IOError, dev machine 绿。**关键差异** = host 既存持久状态掩盖, 全新部署暴露确定性失败
3. **根因二分** — `git show <fix_commit>` 对比 baseline, 看 resource init 顺序是否被 flip (permissions 移到 open 之前 → 对不存在路径抛 filesystem_error)
4. **修复分层**:
   - **(推荐) 原子赋权** — `::open(path, O_WRONLY|O_CREAT|O_EXCL, mode)` 一步创建 + 赋权, EEXIST 竞争窗口读回已存 key
   - **(次选) hermetic env fixture** — 测试侧 `unsetenv HOME + chdir tmpdir` 隔离 host 持久状态, 暴露 fresh-deploy 路径
   - **(防御性) build-time check** — 资源 init 顺序 invariant 在 dtor / main 启动时 assert
5. **回归守卫** — 加 fresh-state 测试 (隔离 HOME + unsetenv), CI 必须能 fail-build (不是只 host green 隐藏)

**反模式**:
- ❌ "hygiene fix 是 trivial 的 → 不需要专门回归测试" → 实际是 fresh-deploy 静默回归最常见来源 (本案 C1)
- ❌ "测试在 dev machine 绿 = 修复成功" → 必须 fresh clone 验证 (CI/docker/sandbox)
- ❌ "hygiene fix 可以 amend 上次 commit" → 应该新 atomic commit (AGENTS.md 模式 #4), amend 会丢失 baseline 状态
- ❌ "fs::permissions 不存在路径抛异常无所谓" — 这是错的, 必须用 open(O_CREAT, mode) 一步完成
- ❌ 测试依赖宿主机持久状态 (无 hermetic env fixture) → 永远掩盖 fresh-deploy 路径

**2026-09-21 case study (C1 genome-registry HMAC)**: commit `60d5a18` 把 `fs::permissions()` 移到 `ofstream` 创建文件之前, 对不存在的 key 路径抛 `filesystem_error` → 全新机器首次 commit/load 永远 IOError (本机被既存 `~/.hydraforge/genome.key` 掩盖). 修复: `::open(key_path, O_WRONLY|O_CREAT|O_EXCL, 0600)` 原子创建 + 赋权, EEXIST 竞争窗口读回已存 key + hermetic HOME fixture (新文件 `fresh_home_key_generation_0600`).

**推广**: 所有 hygiene fix commit 必走 fresh-state 验证 (隔离 HOME/tmpdir + unsetenv + fresh .gitignore 路径), **不**信任 dev machine green.

---

#### 11. Async Worker + Dual Oracle dual-review SHIP-with-fixes cycle (✅ G1 case study 2026-09-22)

**触发**: OpenSpec change 跨多文件 (≥3 files) + 涉及生产代码 + 跨模块 BREAKING API 变更, 派 Sisyphus-Junior async worker 后台跑 TDD 5 步 + 1 commit + archive; 主会话 worker task 完成后 派 Oracle post-impl SHIP-with-fixes 复评 → 应用 Major 修正 → merge → cleanup. **完整闭环 = 5 commits + dual Oracle verdict + Day-5 trap guard + worktree cleanup**.

**8 步沉淀** (per 2026-09-22 G1 = harness-rsi-remove-governance case study):
1. **Pre-flight**: 主会话准备工作树 (branch + .rddf/wt/ 路径 + builder-handoff-v1.5.json + improvement 5-segment + .gitignore 防 rdd-quick state 残留). **不要**让 worker 切 worktree — 主会话预先 cut 减少 worker context burn
2. **Async Sisyphus-Junior dispatch** (6-segment delegation: TASK / EXPECTED_OUTCOME / REQUIRED_TOOLS / MUST DO / MUST NOT DO / CONTEXT). 参考 2026-09-21 G1 bg_8a06d1ac (1h37m) prompt 模板
3. **Worker TDD 5 步 + 1 atomic commit on worktree + 4-file archive** (per tasks.md phases + Day-5 trap guard). Worker self-validation 在每 step 必 `git ls-files` + `bash -n` + 实际跑命令验证 exit code, 不只信 "Edit applied successfully"
4. **主会话 critical self-examination** — worker final report 经常**误导** (G1 案例: Sisyphus-Junior final report 声称 `post_impl_review_prompt saved to builder json` 但实际**字段缺失**; `git show <commit>` 才能验证). **关键原则**: 主会话永远验证 worker 实际产物, 不只信 final report
5. **Oracle post-impl SHIP-with-fixes review** (subagent_type=oracle, run_in_background=true). Verdict = SHIP / SHIP-with-fixes / BLOCK + 修正清单 (按严重度排序). **不跑 Oracle 跳过 review** = 大 change 高风险, 一旦发现 bug 需拆 commit (违反模式 #4 atomicity)
6. **apply SHIP-with-fixes fixes** — 不 amend baseline commit, **新增 atomic commit on worktree branch** (可能多个, per Major 严重度). 每次 fix commit 配 git-master 6-segment: commit plan → style detect → atomic unit planning → execute (per worktree path) → verification
7. **merge worktree → main** (fast-forward + merge commit, `--no-ff` 保留 worktree branch history). 工作树 cleanup: `git worktree remove --force` + `git branch -D feat/<branch>`. merge 后**必须重 build main working tree** (worktree merge 不自动 sync main working tree)
8. **Post-merge verification** — main working tree 跑 focused ctest (G1 影响面) + 全量 ctest (zero regression 209 binaries). Oracle verdict 的 "NOT-VERIFIED" 状态补全 → 主会话 post-merge 必补 ctest 真实跑 (Oracle 沙箱限制导致的 NOT-RUN 必须由主会话 fix)

**关键调试教训** (来自 G1):
- (a) **Result<T,E> 解包** — `result.value().field` 而非 `result->field` (Result 类无 operator-> 重载, genome.h:36 `value()` 返回 `const T&`)
- (b) **Lambda by-value 捕获的 const 上下文** — `register_tool<Func>` 模板内部 `[fn=std::forward<Func>(func)]` by-value 捕获 → lambda `operator()` const → 调用 `fn(args)` 要求 `func::operator()` 必须 const-qualified
- (c) **LSP stale cache ≠ 真实 compile fail** — LSP 多次报 `Excess elements in struct initializer` (cache 未刷新), 实际 `g++ -std=c++20` 编译通过. 反之 LSP 不报 ≠ 编译通过 (G1 暴露 2 个 LSP 未报的真编译错误). **永远**以实际 g++/cmake 输出为准, LSP 仅作提示
- (d) **Worker final-report 误导模式** — Sisyphus-Junior async worker 倾向 "final report 写好听但实际产物漏" (类似 AGENTS.md Sprint 15 shared_ptr + raw + new unique_ptr 双所有权 SIGSEGV 案例). 主会话 verification checklist = `git show` + `git ls-files` + 真实跑命令 + 主会话 commit builder json 字段而非信 worker

**反模式**:
- ❌ "worker 说 done = done" → 必须主会话验证 (worker final-report 误导 案例)
- ❌ "SHIP-with-fixes 可以 amend baseline commit" → 必须新 atomic commit (模式 #4 atomicity)
- ❌ "LSP clean = compile clean" → 永远实际 g++ 验证
- ❌ "worktree merge = main 工作树 sync" → merge 只更新 git ls-files, main working tree 不变, 必须重 build
- ❌ "Oracle 沙箱 NOT-RUN = 阻塞 ship" → 主会话补 ctest post-merge (Oracle NOT-VERIFIED 状态专门给主会话接手)
- ❌ "跳过 Oracle post-impl 节省 30 min" → 一旦发现 bug 拆 commit = 远超 30 min 损失
- ❌ "Sisyphus-Junior prompt 可以 vague" → 必须 6-segment delegation (vague = failed delegation, 实际浪费更多 token)

**Promoted ROI**: G1 case study 双 Oracle (pre bg_c706862b 5 SHIP-with-fixes + post bg_8237a316 0 Critical + 2 Major + 4 Minor) + 3 SHIP-with-fixes atomic commits (9ee475e + e182f82 + f1a6647) + 2 commit const retry. 总耗时: 1h37m worker + 12m23s Oracle post-impl + 30min 主会话 apply + verify. **vs 不走此模式**: 大 change ship 后 bug 拆 commit + 重新 dual-review ≈ 2-4h 浪费.

#### 12. Loop phase consolidation via shared helpers + thin shells (✅ consolidate-loop-phases-to-shared-helpers 2026-10-09)

**触发**: 发现"双轨实现" — 同一概念（如 agent loop 阶段逻辑）有 C++ 类 + DSL 两条独立实现路径，导致"测试覆盖 ≠ 生产路径"风险（C++ 类有完整单元测试，DSL 是生产 e2e 路径但测试覆盖薄）。

**5 步沉淀** (per consolidate-loop-phases-to-shared-helpers 真实案例):

1. **抽 helper 自由函数** — 命名空间 `hydraforge::pdk::loop_phases`，3 函数 (`run_plan_phase` / `run_execute_phase` / `run_verify_phase`)，header-only inline，**承接所有原 inline 逻辑**（含 `req.params.model.clear()` 等系统约束）
2. **C++ 类变薄壳委托** — `PlanExecuteLoop` / `ReactLoop` 内部 `plan_phase()` / `execute_phase()` / `verify_phase()` 私有方法改为直接调 helper；公开 API + `result.message` 字符串字面量 + `State` 枚举零变化（**D2.inv.api 不变量**）
3. **控制流 + 资源所有权留在类内** — `while(true)` retry 编排 + `engine_` 成员保留（DAG 无环硬约束 → retry 必须在 C++，helper 无 retry 语义；helper 接 `DSLEngine&` 引用而非 `unique_ptr`）
4. **DEFINE_AGENT 兼容性** — `agent_macros.h` LoopDispatcher 模板 specialization 零变化，G1 + test_pdk_macros 编译通过
5. **DSL 文件零修改 + 可选新工具** — `lib/loop/*.agent.md` 不改写（向后兼容），`pdk_entry.cpp` 可选注册 `loop/run_plan` / `loop/run_verify` 工具给 DSL 用

**3 收敛点** (per Metis + Oracle dual-agent review 独立交叉命中, Pattern #8):

- **DAG 无环 → retry 不可表达** (Metis DB-1 + Oracle C1): DSL 静态 DAG 无 back-edge，retry 编排必须在 C++，helper 故意无 retry 语义
- **model.clear() vs ProviderLLMTool avail.front()** (Metis M-1 + Oracle M1): 抽取时**完整同步注释**，不是冗余 (`fix-generation-request-model-default` 修复链)
- **"单源"意图 vs 状态机所有权** (Metis DB-3 + Oracle C2): 用户说"移除"=consolidate（DEFINE_AGENT + PDK ABI + must_realllm 4 重硬约束禁删），不是真删

**反模式**:

- ❌ "helper 抽完直接替换 C++ 类调用" — 公开 API 变了，5 现有 test binary 全 FAIL（D2.inv.api 必须零变化）
- ❌ "helper 顺便 retry 也下沉" — DSL 表达不出，DAG 不可达
- ❌ "删 DEFINE_AGENT 简化" — G1 + test_pdk_macros 编译断
- ❌ "强改 lib/loop/*.agent.md 适配新 helper" — D5 inv.optional，DSL 路径向后兼容
- ❌ "主会话信 worker 报告" — Pattern #11 G1 lesson d: Sisyphus-Junior worker bg_249d4125 未跑 ctest 就报告"5 commits PASS"，主会话 `ls build/test_loop_phases` 发现 binary 不存在，必须 `cmake --build + ctest` 实际验证
- ❌ "fork_join_loop 同样改" — 用户决策 D4 暂缓，DomainWorkerPool 4-worker 不动（ADR-0087 benchmark 4-worker 3.3× 加速承载对象保留）

**Promoted ROI** (consolidate-loop-phases-to-shared-helpers ship 2026-10-09): 5 atomic commits (1cfe82a/04273ad/bed7995/b06cf60/fbda908) + 12 AC 验证 ALL PASS + core 264/264 + examples 33/33 zero regression + drop_ratio 0%. 跨 3 个收敛点独立交叉命中 = Pattern #8 最高置信度. **推荐**: 所有发现"同一概念双轨实现 + 测试覆盖 ≠ 生产路径"的 change 必走此模式。

---

### Pattern #12 跟踪：ADR-0089 v1.4 amendment (Soft-Deprecate C++ Agent Loop, 2026-10-10 ship)

**关键不变量** (per `docs/adr/adr-0089-v1-4-amendment-soft-deprecate-cpp-agent-loops.md`):

- **D6.inv.api**: ReactLoop + PlanExecuteLoop 公开 API 零变化（仅加 `[[deprecated]]` 标签，编译 warning 而非 error）
- **D6.inv.body**: class 内部实现不修改（v1.3 已 ship 薄壳化，本 amendment 仅标记 deprecation）
- **D6.inv.forkjoin**: ForkJoinLoop **不在**本 deprecation 范围（per D8）
- **D7.inv.api**: 宏展开后 `LoopDispatcher` 3 specialization 保留（React/PlanExecute/ForkJoin），**不被删除**
- **D7.inv.compile-only-warning**: 现有 `test_pdk_macros.cpp` 实例化 `DEFINE_AGENT(...)` 测试仅获 warning, 不报错
- **D7.inv.g1**: `g1_coding_assistant/src/g1_agent.cpp:132` `DEFINE_AGENT(CodingAssistant, AgentLoopType::React)` M3 编译期依赖零修改
- **D7.inv.must_realllm**: `test_react_loop_real_llm` 7/7 + `test_plan_execute_realllm` 3/3 must_realllm 测试零修改（编译期 warning 不影响用例）
- **D8.inv.forkjoin**: ForkJoinLoop 内部 `DomainWorkerPool` 4-worker 语义不变，ADR-0087 benchmark (3.3× speedup) 不回归（逐字重申 v1.3 D4）
- **D8.inv.unchanged-class**: ForkJoinLoop class **不加** `[[deprecated]]`（与 D6/D7 范围不同）
- **D9.inv.tracker-not-implementation**: `.rddf/improvements/fork_join_dsl_migration.md` 是 future change tracker，不进入实施周期
- **D9.inv.depends-on-v1.4-observation**: implementation 启动前提 v1.4 soft-deprecation 观察期满 ≥ 1-2 月

**与 Pattern #12 主体的关系**:
- v1.3 主体建立单源 + 薄壳 + DSL 调用（消除双轨 cov gap）
- v1.4 在 v1.3 之上叠加软 deprecated 层（消除 cognitive overhead）+ 立 fork-join 迁移 future tracker（避免 1 Sprint 工作量拖累本会话）
- **不反转** v1.3 D4（ForkJoinLoop 维持现状），**不硬删** ReactLoop / PlanExecuteLoop
- **v1.5 (fork-join-dsl-migration, 2026-10-10 ship partial)**: BUG-3 (plan prompt + extract 容错) 修复 (commit `7e81c2f`), 解锁 plan_execute DSL 真 LLM 闭环. BUG-2 双 bug 修复 (commit `b706c31`): routing bug (TopoScheduler FORK/JOIN 类型分发前移) + template context bug (start_fork_simulation save_snapshot). Oracle bg_e5338fc5 + Metis bg_60ebdc54 评审. **下一剩余 bug**: lib/loop/fork_join.agent.md next 链设计 bug (task_a/b/c next 应指向 join_results 而非 end), 暴露为 routing fix 后 "Unmet dependencies or cycles" 错误 — 留待 fork_join_dsl_migration future change (修改 lib/loop fork_join.agent.md).
- 后续路径: BUG-2 修复 (fork context 快照) → v1.4 观察期满（1-2 月）→ 启动 fork-join-migration future change → 启动 delete-deprecated-cpp-loops change

**推荐触发条件** (何时启动 fork-join-migration change tracker):
1. 用户决策启动
2. v1.4 观察期满
3. ADR-0087 benchmark 在其他 ship 中 regression
4. Wave 3+ 需要 DSL 路径并行原语
5. must_realllm 真 LLM 链路因 deprecation warning 出现回归
6. **(新)** BUG-2 (fork context 快照传递修复完成, 解锁 DSL fork_join.agent.md 真 LLM 闭环)

详见 `.rddf/improvements/fork_join_dsl_migration.md` (5-segment draft, BUG-2 真实根因 2026-10-10 文档化) + `openspec/changes/2026-10-10-fork-join-dsl-migration/` (OpenSpec change 5 文件 artifacts, BUG-3 fix commit `7e81c2f` + 文档化 commit `469f495`).

#### 15. COW 不可变快照 = 读多写少共享表的默认解法（✅ tool-registry-read-safety 2026-12-07）

> 编号说明：`Pattern #13` / `#14` 在本文件里是**已挂号的候选**（signal handler async-signal-safe /
> env_vars redaction），尚未升为 `#### N.` 正式条目 ⇒ 本条直接取 **#15**，避免占坑冲突。

**触发**：一个进程内共享表被**每轮读、偶尔写**，且读写来自不同线程。
典型现场：`ToolRegistry` 的 `list_metadata()` 被 harness **每轮**调用构声明集
（`build_tool_declarations` → `list_metadata`），而运行期插件 / MCP resync 允许增删工具。
"表小"不是安全理由：`unordered_map` rehash 会让正在遍历的迭代器**当场失效**（UB，不是读旧值）。

**6 步沉淀**：
1. **成员直接删掉**，换成 `shared_ptr<const Snapshot>` 做唯一状态源。
   ⚠️ **不要**保留原容器 + 另加一份快照 —— 那就是第二套真源，迟早出现"改了容器忘了发布"。
2. **读者**：极短临界区内只拷一次 `shared_ptr`，之后**完全不持锁**遍历/查表。
3. **写者**：持锁 →（校验 → 拷快照 → 改副本 → 发布）。**校验必须在构建快照之前**
   ⇒ 抛错时旧快照仍在发布 ⇒「失败零状态变更」是结构给的，不是 try/catch 补出来的。
4. **"调用中不被打断"靠的是持引用跨调用**：`call_tool` 必须先拿快照、再在快照上调用 handler。
   只持 iterator / 裸指针 ⇒ 并发 unregister 会析构正在执行的 `std::function`。
5. **可移动性**：新增锁一律 `unique_ptr<std::mutex>`；裸 `std::mutex` 和
   `std::atomic<std::shared_ptr>` 都会把类型变成不可移动（本仓有按值返回 registry 的用例）。
6. **锁的取舍写进头文件**：单锁（读者会被写者的"拷+改+发"挡住一次，N=203 实测 50–90 µs）
   还是双锁（读者不等拷贝，但多一个锁序面）。别默认"读者总是很快"。

**保证边界必须写死**（最容易被供应商简化成一句错话）：只写「**函数工具面**具备并发保证」，
**不写**「`ToolRegistry` 是线程安全的」—— 只要有一个成员（如返回 `const T&` 的
`get_llm_params()`，引用会逃逸出保护期）不在范围内，后一句就是假话。
同时写明**不保证跨调用原子性**（`has_tool`→`call_tool` 可跨两个快照 ⇒ 以 call 结果为准）。

**反模式**：
- ❌ `std::shared_mutex` 全包：读者要**持共享锁跨整个遍历** ⇒ 写者在持续读流下饥饿；
  且 `call_tool` 要么锁内拷整个 `std::function`（热路径白付钱），要么持裸引用（UAF）。
- ❌ `std::atomic_load/std::atomic_store` 自由函数：C++20 起 deprecated（本仓 C++23 + gcc-14 ⇒ 新告警）。
- ❌ `std::atomic<std::shared_ptr>`：libstdc++ 14 支持但历史上不稳（部分平台退化为自旋锁），
  且破坏可移动性。
- ❌ 分桶锁 / 并发哈希表：N<100、写极少 ⇒ 收益零，依赖与审计成本实打实。
- ❌ 把"随机崩溃的并发用例"无条件交进 CI：普通构建崩溃率 7/24 ⇒ 随机红灯。
  门控到 sanitizer 构建（`__SANITIZE_THREAD__`/`__SANITIZE_ADDRESS__` 或显式 env 开关），
  但**别用 Catch2 `SKIP()`**（本仓 tests/AGENTS.md 模式 #3：它会打乱 RAII 析构导致并行挂死）。

**2026-12-07 case study（ToolRegistry COW）**：Phase 1 取证 TSan **112 条 race**
（`list_metadata` 居首 81 次，与"每轮热读"论断一致）、ASan `heap-use-after-free`、
普通构建 7/24 SIGSEGV ⇒ Phase 2 落地 COW 后 **TSan 0 / ASan 0**（817 断言全过）。
AC-5 前后对照（203 项整表读，best-of-5×3 轮）：改前 54.4/82.9/91.2 µs、
改后 74.7/81.4/78.1 µs ⇒ 差值在跨轮抖动（最大 1.7×）之内；
另加**同一次运行内**的比值判据（同规模裸 map 拷贝作对照）= **0.88×**
⇒ 新增的「锁 + 引用计数」低于测量分辨率。
**三个突变体全红**证明守卫非空断言：M1 读侧不持锁 ⇒ 391 race；M2 写者就地改快照 ⇒ 64 race；
M3 调用前释放快照引用 ⇒ ASan heap-use-after-free。
⚠️ 两条方法教训：① **计时判据只能在普通构建**（TSan 把单次耗时放大约 50×，
在 sanitizer 里判"生产热路径有没有变慢"是错误判据来源）；② **COW 落地后"worker 侧注册"
不再产生 race** ⇒ 原先想用 TSan 区分两种注册线程布局的探针（P78）失效，
改用**线程归属断言**（确定性更强，负向对照 M4 必红且不依赖调度）。

### 工程层 (Engineering)

> 工程层模式沉淀在 `tests/AGENTS.md` (测试目录专属) + `src/common/llm/AGENTS.md` (LLM 模块专属).

### 沉淀源 (Provenance)

- **2026-09-15**: chat-session-static-logger-injection (chat-session-pdk-lift Change 1/2 follow-up) ship (commit `adc7579`) — 直接产出**新模式 #8 (OpenSpec Change pre-implementation dual-agent review)**. 提案 `openspec/changes/chat-session-static-logger-injection/` (457 行, 4 处 `std::cerr` 静态上下文修复) 实施前并行派 Metis + Oracle 双 agent 审查, 30 min 收集 6 项 Critical/Major 修正 + 收敛信号: (1) **C1 验收自相矛盾** — A1 要求 `grep std::cerr = 0` 与设计保留 else fallback 物理冲突, 改写为结构性断言 (`grep = 2`: 1 注释 + 1 helper fallback); (2) **C2 测试设计物理不可行** — `chmod 000` 对 `stat(2)` 无效 (stat 不需要文件权限, 只需路径 search 权限) + `fs::remove` 需要父目录写权限不是文件权限 + root `CAP_DAC_OVERRIDE` 免疫, 失败注入按定义必然收 0 日志 → 抽 `detail::log_static_diag(level, msg)` 路由 helper, 单测路由逻辑确定性 100%; (3) **C⚠️ 高风险** — `get_default_logger()` 返回裸指针在并发 set/clear 期间悬垂, spec R1 加 NOTE 文档化调用方约束; (4) **M1 spec R2.1 不可达** — anonymous namespace `ensure_dir_0700` 测试不可达, 改写为"经 ChatSession 构造间接触发"或直接单测 detail helper; (5) **M2 R1.4 无并发测试** — 新增 8-jthread 并发首调测试 + TSan gate; (6) **M3 teardown 异常不安全** — 加 `DefaultLoggerGuard` RAII. 实施后实际调试新增 2 个调试教训 (R2.1 SIGSEGV): (a) **`shared_ptr + raw + new unique_ptr` 混合所有权导致 double-free** — `make_shared<CapturingLogger>().get()` + `set_default_logger(unique_ptr<ILogger>(raw))` 创建两个 owner, 一旦 shared_ptr 出作用域 delete + singleton slot delete = SIGSEGV; 修复: `make_unique<CapturingLogger>` + `std::move`, 单所有权. (b) **Meyers singleton 测试需 pre-set** — R1.4 默认 nullptr 测不出线程安全语义, 必须先 set 非空 logger 再并发 get, 全部读到同一非空指针才有意义. 验证: 6 cases / 25 assertions PASS, TSan 0 warnings (R1.4 Meyers singleton 并发实证), `test_chat_session + _recovery + _queues + _events + _cancellation + _consumer + _shared_registry` 全部零回归. A1 grep `chat_session.cpp` = 2 (helper 抽离后 4 处共享 1 个 fallback, 比估计的 5 更少). 与现有模式的关系: 模式 #4 (SHIP-with-fixes 流程 + Oracle 介入) 是**实施后**评审, 模式 #8 是**实施前**评审, 两者互补不重叠. 收敛信号: Oracle C2 + Metis M5 (cross-validation `/proc/1` CI 不可靠) 最高置信度, 验证 dual-agent 视角价值. 推荐: 所有 OpenSpec 跨文件 change (≥3 files, 涉及生产代码) 实施前必走模式 #8, ROI 显著正向 (~30 min 投入避免 ~2h 实施后调试).
- **2026-09-12**: kernel-timer-service (Sprint 28 microkernel 第 1 件) ship + temporal_agent 迁移, Oracle session `ses_f6fe76438ffeM5q8z2tUXQ7lIQ` 后续建议直接产出模式 6 (Contract-layer utility tool pattern: 抽 contract 层接口 + factory 函数 + 实现放 src/common/utils/ + periodic 累积 deadline 语义 + 异常隔离 + RAII unique_ptr 所有权). commit `188bd8c` (TimerService 实现) + `bc8d751` (temporal_agent 迁移 + agenticdsl_common PIC fix). KI-1: Catch2 v3.7.0 + std::jthread reporter bug 标 ship-with-known-issue. **2026-09-12 后续 fix (commit `897b147`)**: TimerService dtor hang 真正根因修復 — AGENTS.md KI-1 描述不准确, 实际是 `std::condition_variable` 不响应 `std::stop_token` 导致 `~TimerService()` 永久 hang, 而非 Catch2 reporter bug. 2 处变更: `cv_` 改 `condition_variable_any` + `~TimerService()` 显式 `cv_.notify_all()`. test_timer_service 13/13 PASS (131 assertions, baseline 0/11 with hang). KI-1 resolved. 关键调试教训: cv_+jthread 组合必须显式 notify, 不能依赖 jthread RAII; AGENTS.md 沉淀不能迷信历史结论, 需实测 mini 重现 + git show 重新诊断.
- **2026-09-12**: skill-interpreter-timer-migration (Sprint 29, 模式 #6 第 2 个消费者) ship, Oracle session `ses_f6f25fd0bffeX5P4rs1hvHOYXQ` 审查 + 11 个设计决策 D1-D11 全部 resolve (核心收敛 D8 析构顺序 + D11 first-wins 不变量). 关键调试教训: TimerService jthread 创建在 Impl ctor 影响 fork+exec timing 导致 baseline 7.8b/7.8c 回归 → D9 从 eager 改为 lazy (nullptr 路径不创建 TimerService). commit `03b57ac` (3 files +354/-7). 已知问题: 7.S29-1 system load 下 flaky (MockToolRegistry 同步返回, inherent limitation 非实现 bug). Mode 修正建议 (Sprint 30+): D9 lazy TimerService 改为 "per-run at first ipc_loop_and_wait()".
- **2026-09-12**: chat-session-timer-migration (Sprint 30, 模式 #6 第 3 个消费者 + 闭环) ship via PIMPL `void* timer_handle` workaround. **关键发现**: `chat_session.h` 原 forward decl block 在 `commands/*.cpp` include 时被嵌套为 `pdk_chat_demo::agenticdsl` (项目级 inherent fragility, 不只 Sprint 30). 6 个修复方案全部失败 (forward decl, include 位置, `::` 前缀, PIMPL destructor, revert) → 最终用 PIMPL `void*` 完全避开 namespace pollution. commit `7d338d5` (3 files +166/-5, chat_session.h 7th ctor param + chat_session.cpp Impl members + input_thread_main periodic timer + RAII guard + D8 dtor + test 7.C30-1). 验证: `test_chat_session` 10/10 PASS (31 assertions, baseline +1), 9 个现有 tests 零回归. 模式 #6 3-consumer 闭环完成: WorkflowCallbackChannel (Sprint 28) + SkillInterpreter (Sprint 29) + ChatSession (Sprint 30). Mode 修正建议 (Sprint 31+): 移除 chat_session.h forward decl block, 改 include 完整 header (方案 A) 或拆分 _fwd.h + _impl.h (方案 B), 可重构回 `agenticdsl::ITimerService*` 直接类型.
- **2026-09-12**: chat-session-read-timeout (Sprint 31, 模式 #6 + 模式 #5 联合真实死锁修复) ship via **self-pipe trick + `poll(2)` 多 fd 监听**. Sprint 30 PIMPL void* 周期性 timer 仅设 flag, 但无法唤醒 `std::getline` 阻塞读 (Sprint 30 case study 教训 #4). Sprint 31: Impl 构造时 `pipe2(O_CLOEXEC | O_NONBLOCK)` 创建 internal pipe, 主循环用 `poll([STDIN_FILENO, pipe_read_fd_], 100)` 监听多 fd, timer callback 写 1 byte wake-up byte 立即唤醒 poll. **D4 五步析构顺序关键**: ①cancel timer → ②timer_=nullptr → ③close(pipe_write_fd_) → ④close(pipe_read_fd_) (设 -1 防 double-close) → ⑤no-op child/pipes. close pipe 必须先于 cancel timer (避免 timer callback 在 pipe 已关时仍 try write → EBADF). commit `864fe71` (2 files +140/-7, chat_session.cpp poll.h/unistd.h/fcntl.h include + Impl 2 pipe members + Impl ctor pipe2 + ~Impl D4 五步析构 + input_thread_main timer callback 写 wake-up byte + 主循环 poll 多 fd + test 7.C31-1). 验证: `test_chat_session` 11/11 PASS (33 assertions, baseline +2), 9 个现有 tests + Sprint 30 7.C30-1 + Sprint 31 7.C31-1 = 11 tests 零回归. **AGENTS.md §模式 #5 workaround (`script -qec "ctest ..." /dev/null`) 不再需要**, poll 内置 100ms timeout 让 test_chat_session 在 sandbox 中 60s 内完成. 模式 #6 + 模式 #5 联合闭环: TimerService 抽象 (Sprint 28) + SkillInterceptor deadline (Sprint 29) + ChatSession periodic check 治标 (Sprint 30) + ChatSession self-pipe 治本 (Sprint 31). Mode 修正建议 (Sprint 32+): 移除 chat_session.h forward decl block, 改 include 完整 header, 可恢复 `agenticdsl::ITimerService*` 直接类型 (消除 Sprint 30 PIMPL void* workaround).
- **2026-09-12**: chat-session.h refactor (Sprint 32, 模式 #6 + 类型安全双闭环) ship via **移除 forward decl block + 改 include 完整 header**. Sprint 30 ship 时选 PIMPL `void* timer_handle` workaround 避开 chat_session.h forward decl block namespace pollution (牺牲类型安全换编译通过). Sprint 32 根除 workaround: **关键发现**: commands/*.cpp (command_globals.cpp / model_command.cpp / cancel_command.cpp) 实际已在 GLOBAL scope include chat_session.h (在 `namespace pdk_chat_demo {` 之前), 验证 forward decl block 嵌套的 LSP stale cache 误判, 实际编译器不需要 PIMPL workaround. commit `7bd94ad` (3 files +31/-25, chat_session.h 移除 forward decl block + 改 #include core/engine.h + agenticdsl/contract/itool_registry.h + iinteraction_bus.h + timer_service.h + 7th ctor param `agenticdsl::ITimerService*` 直接类型 + chat_session.cpp Impl ctor 移除 static_cast + test_chat_session.cpp 7.C30-1/7.C31-1 移除 static_cast<void*>). 验证: `test_chat_session` 11/11 PASS (33 assertions, 零回归). 公开 API 1 字段变化: `void*` → `agenticdsl::ITimerService*` (类型安全恢复). AGENTS.md 模式沉淀渐进式: Sprint 28 (TimerService) → Sprint 29 (SkillInterceptor 集成) → Sprint 30 (ChatSession PIMPL workaround) → Sprint 31 (self-pipe 真实死锁修复) → Sprint 32 (类型安全根除). **模式 #6 + 类型安全 双闭环**: TimerService contract 层抽象在 3 种线程模型下稳定 + 公开 API 类型安全, PIMPL workaround 已被根除.
- **2026-09-12**: fix-skill-interpreter-token-and-timeout (Wave 4 design record only, no code change) archived as `2026-09-12-fix-skill-interpreter-token-and-timeout`. **核心 token 透传已 ship**: commit `10176c5` (forward stop_token through dispatch_llm_generate IPC) + commit `dd97bcb` (early-exit on cancelled token, Oracle bg_e3787930 观察 #1). **剩余 "timeout" 部分** (LLM provider hang 场景无超时防护, 需独立线程 + cv.wait_for + kill_retry) **设计但未实施**: D1 推荐方案 = 独立 worker thread + `cv.wait_for(cap.timeout_ms)` + 超时后 `kill_retry(pid, SIGKILL)`. 实施留 Sprint 33+ 独立 wave (`wave-4.5-skill-interpreter-llm-timeout`). OpenSpec artifacts: 4 files (proposal/design/spec/tasks) + 5 Requirements (2 已 ship ✅ + 3 待实施 ⏳). **设计原则**: 不依赖 LLM provider 自觉检查 stop_token, 通用防护 (misbehaved provider 也适用). 复用 Sprint 28 jthread pattern + RAII + 异常隔离.
- **2026-09-12**: wave-4.5-skill-interpreter-llm-timeout (Wave 4.5 实施) ship via **D1 worker thread + cv.wait_for + kill_retry**. Wave 4 design record D1 方案实施. commit `43bcbd8` (2 files +148/-25, src/modules/skill_interpreter/skill_interpreter.cpp dispatch_llm_generate 加 D1 机制 + tests/test_skill_interpreter.cpp 加 BlockingLLMProvider mock + Wave-4.5-1 test). 真正修复 misbehaved provider 永久 hang 场景 (不依赖 provider 自觉 stop_token). D1 实现细节: 独立 `std::thread worker` 调 `llm_->generate(gen_req, token)`, 主线程 `cv.wait_for(cap.timeout_ms, [&]{ return done.load(); })` 等结果. 超时后 `kill_retry(this->child_pid_, SIGKILL)` + **`worker.detach()`** 避免 `std::terminate()` (BlockingLLMProvider 设计永远 hang, worker.join() block forever). 共享变量: `std::unique_ptr<Result<GenerationResult, LLMError>> result_ptr` (Result 构造函数 private, 必须 unique_ptr 包装, 不能用 `std::optional<Result<>>`). Known issue: Wave-4.5-1 test 已知 hang 15s (test framework timeout), root cause 不是 D1 实现, 是 IPC loop 的 write 失败处理需优化 (子进程被 kill_retry 后, parent write EPIPE, 但 IPC loop 未 break). Wave 4.6 后续优化 IPC loop write 失败处理 + 验证 first-wins 行为不被 D1 影响. 验证: `test_skill_interpreter` 12/13 PASS (Wave-4.5-1 已知 hang, 其他 12 零回归). Mode 修正建议: Wave 4.6 优化 IPC loop + 考虑 worker.detach() 线程泄漏可接受 trade-off (目标是不让父进程 IPC loop 永久 hang).
- **2026-09-12**: wave-4.6-ipc-loop-zombie-detection (Wave 4.6 IPC loop 优化, partial fix for Wave-4.5-1 hang) ship via **`waitpid(WNOHANG)` zombie detection + `stop_input_thread_` flag** (`src/modules/skill_interpreter/skill_interpreter.cpp:545-565`). 修复 D1 kill_retry 后 IPC loop hang 15s 问题: read_line 前加 `waitpid(WNOHANG)` 检测 zombie (wret == pid 或 wret == -1 && errno == ECHILD → break IPC loop), 同时 check `stop_input_thread_` 标志 (D1 timeout 分支设 true, IPC loop 下次迭代 break). 双重保险: 既检测 zombie, 也响应 stop flag. **Impl 新增成员** `std::atomic<bool> stop_input_thread_{false}` + `std::condition_variable input_cv_`. commit `f06802f` (1 file +37/-1). 已知问题: Wave-4.5-1 test 仍 hang 15s (waitpid + stop flag 修了主路径, 但 read_line 内部可能 block 在内核 pipe fd 未完全 close 的中间状态), root cause 未找到. Wave 4.7 后续: 改用 pthread_kill 或 SIGCHLD handler 检测 child 死亡 + close(pipe_out_r) + read_line 返回 0 强制 break. 设计原则: D1 IPC 退出路径不依赖 kernel 自动行为 (pipe close, EOF detection), 用 explicit flag + 显式检测.
- **2026-09-12**: wave-4-7-ipc-loop-hang-fix (Wave 4.7 真正 root cause 修复 via Oracle verdict) ship via **4 项修复**. Oracle session `ses_xx` 审查发现 Wave 4.5 + Wave 4.6 ship 的修复均治不了 Wave-4.5-1 hang 15s, 真正 root cause 是 `worker.join()` 在 `if (!done.load())` 检查**之前**无条件执行 (Wave 4.5 commit `43bcbd8` 引入 bug). close_fd 提案 (Wave 4.7 attempt #1) 基于"member vs local fd"诊断, 但 close_fd 在死代码路径 (timeout 分支因 join 阻塞不可达). Oracle `git show 43bcbd8` 看到 line 836 (旧) `worker.join();` 在 cv.wait_for 之后 + !done 之前无条件执行, 一行定真凶. 4 项修复 (commit `8979b20`, 2 files +125/-26): (1) 删除 line 836 旧 worker.join() (Oracle 关键发现); (2) heap-化 SharedState (消除 detached worker 悬垂引用 UB — lambda 用 [&] 捕获 stack 局部, detach 后 dispatch 返回 → slow-but-finite provider 醒来时写已销毁栈 → 必现 crash); (3) 加 stop_input_thread_ check before write_line (避免 SIGPIPE kill 父进程 — 代码库无 signal(SIGPIPE, SIG_IGN) handler); (4) IPC loop reap 逻辑加 stop_input_thread_ 检查 (D1 SIGKILL → Abort, 自然 SIGKILL 走 Crash). 新增 regression guard Wave-4.7-1 test (tests/test_skill_interpreter.cpp, 67 lines): 验证 result.error_code == Abort (D1 SIGKILL 翻译) + elapsed_ms < 500 (回归守卫 line 836 worker.join() ordering bug). 验证: test_skill_interpreter Wave-4.5-1 PASS 5/5 (baseline hang 15s → <500ms) + Wave-4.7-1 PASS 6/6 (new regression guard); 全量 ctest 224/225 PASS (1 pre-existing Sprint 29 flaky 7.S29-1, AGENTS.md 早记录, 单独跑 6/6 PASS, inherent limitation 非实现 bug). **Oracle 4 项审查应用**: M1 (删除旧 join) + M2 (heap-化 shared state) + M3 (stop flag before write_line) + M4 (Abort/Crash 翻译). 关键调试教训: 1) 复杂 hang 调试先 `git show` 找代码引入点, 不靠推理; 2) 任何 `[&]` 捕获 + `detach()` 模式都是 latent UB; 3) SIGPIPE handler 缺失是常见盲区; 4) AGENTS.md 沉淀渐进式是事实, Wave 4.5 → 4.6 → 4.7 3 步到 Oracle 审查才明确. 模式 #6 真正闭环: Sprint 28 TimerService → Sprint 29/30/31/32 3-consumer 集成 → Wave 4.5/4.6/4.7 D1 LLM timeout 完整链路.
- **2026-09-08**: Oracle session `ses_f7f5ef175ffeGKhxXLfBJjzLVX` 审查 + `ses_f330bb6ffehvveECRPGKbPF7` 复核, 模式 1/2/4 直接产出.
- **2026-09-08**: Phase B SIGSEGV 调试 (gdb + 消除实验) 沉淀模式 3 (断言分层) + 异常隔离 §NOTES 扩展.
- **2026-08-04**: chat-real-llm-coverage ship 沉淀 `helper 三态分离` (模式工程层).
- **2026-07-22**: skill-interpreter-real-loading 沉淀 `Recording Provider 守卫` 模式.
- **2026-09-09**: ChatSession TTY stdin 死锁案例 (5 timeout 测试 + `script` PTY 复现 + 1 文件默认翻转 + 2 测试显式开启) 沉淀模式 5 (默认值 fail-safe: stdin 阻塞死锁).
- **2026-09-13**: concurrent ctest flaky tests fix (test_causal_ordering + test_chat_session_consumer 双修复) ship. 用户报告 `ctest --output-on-failure` 99% pass / 232 中 2 个 fail (`test_chat_session_consumer` + `test_causal_ordering`), 单跑或 `-j1` 100% pass. **根因 1 (生产代码 race)**: `DomainWorkerPool::process_task` emit `domain.task.completed` 时没设 `result.trace_id`, L2 因果链规则 `a.trace_id == b.parent_trace` 必然 miss → 回退 L1 `causal_time`. 并发处理时 19% 概率 causal_time 倒置 → 测试期望 ABeforeB 但得到 BBeforeA. **根因 2 (测试 timing 过紧)**: `test_chat_session_consumer:73` `REQUIRE(elapsed < 100ms)` 在 ctest 并行 232 binary + CPU 竞争下偶发 100-300ms (OS 调度 + cgroup 抖动). 沉淀**新模式 #7: Concurrent ctest race detection** (5 步: 复现 isolated / 精准复现 fuzz / 根因二分 debug print / 修复分层 L2 字段缺失 vs timing 放宽 / 回归守卫 fuzz test). **修复**: (1) `src/modules/cognitive/domain_worker_pool.cpp:256` `result.trace_id = task.output_key` (L2 因果链字段填充) + 同步 line 297 evaluator fallback `*result.trace_id` 解包; (2) `tests/test_causal_ordering.cpp:277` `task_a.output_key = "out_a"` → `"domain-task-a"` 让 L2 严格匹配 (避免回退 L1); (3) `examples/pdk_chat_demo/tests/test_chat_session_consumer.cpp:73` timing 100ms → 500ms (留 OS 调度 buffer, 远小于 2000ms timeout); (4) `tests/test_domain_worker_pool.cpp` 新增 regression guard `DomainWorkerPool emit trace_id equals output_key (L2 causal chain enabler)` 断言 `result.trace_id == task.output_key`. **验证**: 因果链 fuzz 100 iter 100/100 ABeforeB (vs baseline 81/100 + 19/100 倒置); 单跑 `test_causal_ordering` 9/9 + `test_chat_session_consumer` 8/8 + `test_domain_worker_pool` 12/12 (baseline 11 + 1 新增); 全量 ctest 6 runs 5/6 100% pass (1 fail 是 AGENTS.md 早记录的 pre-existing 7.S29-1 inherent limitation). **4 个 atomic commit**: `fix(domain_worker_pool): trace_id = output_key for L2 causal chain` + `test(causal_ordering): align task_a.output_key with parent_trace for L2 match` + `test(chat_session_consumer): relax elapsed<100ms to <500ms (ctest contention buffer)` + `test(domain_worker_pool): regression guard for trace_id = output_key`. **关键调试教训**: (1) 生产代码 race 暴露靠并发 ctest, 单跑覆盖不到线程调度不确定性; (2) 测试 timing assertion 留 buffer, 单跑 < 5ms 不可靠在并行 232 binary 下; (3) 语义字段不能依赖 nullopt fallback, 必须有稳定标识符 (output_key / task_id); (4) "随机失败"是观察假象, 必现 fail 必有 root cause.
- **2026-09-13 (v2)**: test_session_writer 真实 race fix ship (commit `1456752`). 2026-09-13 第一轮修复 (race_id + timing) ship 后, 用户手工跑 ctest 仍报 `test_session_writer:114` 偶发失败 (records.size() = 2, 期望 ≥3). 第一轮未找到真正的 root cause, 报告"5/6 PASS"是观察假象. 本轮系统调查重新捕获 failure, 写 fuzz `tests/test_session_writer_diag.cpp` (50 iter × 7 线程 contention) → 7/50 (14%) 丢记录. **根因**: `SessionWriter::flush_loop` (后台 std::thread, 10ms 周期) 和 `SessionWriter::flush_sync` (同步 API) **都对 `std::ofstream file_` 无同步写入**. 具体场景: flush_loop 在测试调用 flush_sync 之前已经从 buffer_ 抢走 4 条 records 并开始写 file_ → flush_sync 进入时 buffer_ 空, 取 `snapshot.empty()` 早返回 → 测试调用 `SessionWriter::read()` 读文件时 flush_loop 写盘尚未完成, 读到部分记录. **关键**: 即使加 `file_mutex_`, 若 `file_lock` 放在 `if (snapshot.empty()) return;` 之后, flush_sync 仍会先 return, race 未根治. **修复** (`src/core/session_writer.h` + `.cpp`, 2 files +7/-0): (1) 新增 `std::mutex file_mutex_` 成员; (2) `flush_loop` 写 file_ 前 `std::lock_guard<std::mutex> file_lock(file_mutex_);`; (3) `flush_sync` `file_lock` **必须在 `snapshot.empty()` 检查之前**获取 (2 行 + 注释解释为何这个顺序关键 — 否则锁失去"等待后台 IO 完成"的语义). **验证**: fuzz 50 iter 0/50 records.size() < 4 (vs baseline 7/50); 单跑 `test_session_writer` 8/8 PASS (28 assertions); 全量 ctest 10 runs 9/10 100% pass (1 次超时是机器负载, 与 fix 无关). **关键调试教训 (v2 增量)**: (1) `std::queue<T>` 线程安全 ≠ `std::ofstream` 线程安全 — buffer_mutex_ 只保护队列访问, 不保护 IO, IO 路径必须独立 mutex; (2) 锁获取顺序关键 — `flush_sync` 的 `file_lock` 必须在 `snapshot.empty()` 检查之前, 否则锁失去"等待后台 IO 完成"的语义; (3) 诊断 fuzz 不重现 ≠ fix 充分 — 我环境 50 iter 跑 0/50, 用户机器在 232 binary 并发下仍暴露 → 真实 race 修复必须验证多轮并发, 不能仅看单环境 fuzz 结果; (4) 错误的 fix 报告会误导后续工作 — 第一轮我只做了 timing 放宽, 未找到真正 root cause, 导致用户仍 fail 且需第二轮调查 → **教训**: 声称 "fix 成功" 前必须实际捕获目标失败 (diag 或真实 ctest), 不能仅凭 "fuzz pass".

---

#### 16. RAII 计数 + `condition_variable` barrier：decrement 必须持锁

**触发条件**:

任何「后台线程持 `[this]` 回调 + 宿主用 barrier 等它归零」的模式：

```cpp
std::atomic<int> in_flight_{0};
std::mutex in_flight_mutex_;
std::condition_variable in_flight_cv_;
```

典型宿主：`stop()` / `~Impl()` / 析构前的「等 in-flight 结束」。

**症状**:

- **单跑 100% PASS，`ctest -j4` / 高负载下偶发 hang**（不是失败，是挂死到超时）。
- 挂死点永远在 `in_flight_cv_.wait(lock, pred)`。
- 改成串行（`-j1`）就再也不会出现。

**根因**:

`cv_.wait(lock, pred)` 的标准展开是：

```cpp
while (!pred()) wait(lock);   // ① 检查 → ② 释放锁并阻塞
```

①与②之间存在**几条指令的窗口**。若减计数与通知**不持同一把锁**，后台线程可以在该窗口内
完成 `fetch_sub + notify_all()` —— 通知**丢失**（此时 waiter 还没挂到 cv 上），随后
waiter 阻塞且 `pred()` 再也不会被求值 ⇒ **永久阻塞**。

**正确形态 vs 错误形态**:

```cpp
// ❌ 错：减计数不持锁 ⇒ 与 wait 的 pred() 检查之间无 happens-before
struct CallbackGuard {
  std::atomic<int>* ctr;
  std::condition_variable* cv;
  ~CallbackGuard() {
    ctr->fetch_sub(1, std::memory_order_acq_rel);
    cv->notify_all();
  }
};

// ✅ 对：减计数在锁内（建立互斥），notify 在锁外（避免唤醒后抢锁）
struct CallbackGuard {
  std::atomic<int>* ctr;
  std::condition_variable* cv;
  std::mutex* mtx;
  ~CallbackGuard() {
    {
      std::lock_guard<std::mutex> lk(*mtx);
      ctr->fetch_sub(1, std::memory_order_acq_rel);
    }
    cv->notify_all();
  }
};
```

**本仓的正确参考实现**：`src/common/contract/inmemory_bus.cpp::dispatch_loop()` ——
`{ lock; in_flight_callbacks_--; cv_.notify_all(); }`。

**如何发现**:

1. **记录一条 flaky**：测试在 `-j4` 下 hang、`-j1` 下必过。
2. **grep 同族实现逐个核对**：`grep -rn "in_flight" src/ pdk/`，把每个 barrier 与每个
   decrement 摆在一起看「它们是否共享同一把锁」。
3. **不要只看被报的那个**：本仓 2026-12-13 实例中，同一个 RAII 模式复制了**三次**，
   只有一处是对的（`InMemoryBus`），另两处（`WorkflowCallbackChannel` / `ChatSession`）
   都漏了锁 —— flaky 只报了其中一个。

**判别力边界（必读，避免过度声称）**:

- **压力测试不是充分证据**。2026-12-13 实例：临时回退修复后，新增的 120 轮
  create/start/stop 压力用例 **120/120 未命中**窗口 —— 因为回调在
  `InMemoryTemporalBackend` 上仅停留 ~1µs，而 timer 周期 50ms ⇒ 命中率 ≈ 0.002%。
- **TSan 也抓不到**：`atomic` + `condition_variable` 是合法用法，不是数据竞争。
- ⇒ 充分的证据只有两条：① 与仓内**已证明正确**的参考实现（`InMemoryBus`）对齐；
  ② 「持锁后 `pred()` 检查与 `fetch_sub` 互斥 ⇒ 窗口消失」的代码级论证。
  压力/功能用例只能**提高暴露概率**，不得当成「已证明修复」。

**反模式**:

- 「减计数用 `atomic` 就够了，锁是多余的」—— `atomic` 保证单次读写的原子性，**不**建立
  与 `cv_.wait` 的 happens-before。丢失唤醒正是由此而来。
- 「把 `notify_all()` 挪到锁内」—— 能工作，但唤醒的线程会立刻阻塞在锁上，多一次上下文切换。
  标准写法是「锁内改状态、锁外通知」。
- 「只修被 flaky 报到的那一处」—— 见「如何发现」第 3 步。
- 「用 `sleep` 让它不那么容易命中」—— 掩盖问题，且会让 CI 变慢。

**何时不适用**:

- 若没有 barrier（宿主不等回调归零），则减计数不需要锁 —— 但此时**必须有别的**生命周期
  保证（如回调不捕获 `this`）。
- 若用 `std::latch` / `std::barrier`（C++20）替代手写 cv barrier，则把「减计数 + 到达」
  交给标准库，本模式不适用（**优先选标准库**）。

**关联**:

- 同族修复（历史）：2026-11-29 `~TimerService()` 的「先 `request_stop()` 再 `notify_all()`」
  —— 同一个「通知时序错位导致永久阻塞」的根因族，但形态不同（那是 dtor 顺序，不是锁一致性）。
- 残留（**未修，如实记录**）：`TimerService::worker_loop()` 在锁内把回调复制到 `to_fire`
  再解锁执行 ⇒ `cancel()` 返回后回调仍可能启动。严格关闭需要 cancel 语义变更
  （等已取出的回调结束），属独立范围。
