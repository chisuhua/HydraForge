# chat-session-impl-dtor-race

**优先级**: 🟠 P1 | **来源**: 2026-12-02 TSan 实测（Pi 对齐 Phase 3 收尾的验证副产物）
**阶段**: 不在 pi-alignment 条目内（属 `pdk/chat_session` 生命周期质量） | **分类**: concurrency / lifetime | **类型**: bugfix
**主题**: `ChatSession::Impl` 析构与 input thread / timer callback 的两处并发缺陷（data race + heap-use-after-free）
**Baseline items**: 无（不是 Pi 能力缺口，是既有实现的 TSan 缺陷）

## Status: ✅ SHIPPED（2026-12-03）

- **缺陷 A**（2026-12-02 修）：`~Impl` 先 join input thread 再做 timer 收尾 ⇒ TSan 20/20 + churn 10/10 零告警。
- **缺陷 B**（2026-12-03 修）：根因 = **链接层双析构**（`pdk_chat_session` 是 STATIC 库 ⇒ 同一份 `cancellation_globals.o` 被链进可执行文件与 `libLoopAgent.so`；宿主 `--export-dynamic` ⇒ 符号插入让 .so 的静态析构器指向**宿主那个** `shared_ptr` ⇒ dlclose 与宿主 atexit 各析构一次 ⇒ heap-use-after-free）。**修法 = 结构消除**：全局 `g_cancellation_registry` 由 `std::shared_ptr` 改为**非拥有观察指针**（裸指针）⇒ **平凡可析构** ⇒ 根本不注册静态析构器 ⇒ 该类双析构不可能再发生；所有权回到宿主（demo 的 `shared_ptr` + ChatSession 成员副本），插件侧零改动。**守卫**：编译期 `static_assert(std::is_trivially_destructible_v<...>)`（改回智能指针 ⇒ 编译失败）+ TSan 端到端（`--mode json` / `--mode rpc` 各 0 告警，K=20 统计判据 0/0）。
- **验证**：core 303/303 + examples 42/42；TSan 定向 23/24（唯一失败是 `test_loop_agent_plan_execute_realllm` = `must_realllm` 真实 LLM 路径，环境余额问题，非本改动）。
- 变更记录：`.rddf/reviews/chat-session-impl-dtor-race.md`（根因报告）·
  `openspec/changes/archive/2026-12-03-fix-cancellation-registry-double-destruction/`（5 文件）。
- ⚠️ **遗留（诚实边界）**：① 树外第三方插件若自带旧头（`shared_ptr` 布局）编译 ⇒ 需重编；② 第三方宿主若在插件存活期释放 registry ⇒ 观察指针悬垂（契约：宿主持有、插件只读）。


> ### metis 结论（2026-12-02，批量 1 轮，见 `coding-agent-extension-surface` 的 metis 段）
>
> | # | finding | 处置 |
> |---|---|---|
> | P1-7 | 🔴 **「修前回退后该用例必红」可能不可兑现**：TSan race 是**时序依赖的统计事件**（当前 repro 就是「1 条告警、测试仍 PASS」）。材料没给确定性复现手段 ⇒「必红」退化成「跑 N 次见过红」，修后的「0 warning」也分不清是「修好了」还是「没踩到」 | ✅ AC 改为**二选一且必须选一个**：① 在 `:1351`/`:1352` 之间注入测试专用**窗口加宽**做确定性复现；或 ② 统计性判据「K 次 ≥1 告警 → 修后 K 次 0 告警」**并写明 K**（建议 20，对齐 fix-timer-service-lost-wakeup 的 3/15 量级） |
> | 隐藏意图 | **归因实验强度被高估**：`if(false)` 只控制了 usage-entry **一个变量**，没控制 3.1 同批新增的 `dispose()` / `--mode json` / rpc 关闭路径 —— 而**缺陷 B 的复现路径本身就是 2026-12-01 才存在的代码** | ✅ 如实降级：对缺陷 A「既有」成立（机制已代码级核实）；对缺陷 B **只证明了出错行是旧行，没证明触发条件不是新路径引入**，并写明「若是新路径制造的交错，只修 `~Impl` 顺序可能不够」 |
> | 歧义 | 「同一根因家族」是**假设不是结论**：缺陷 A 机制已核实（取消窗口 `:443` vs 注册 `:1352`，in-flight 计数只覆盖 callback 体、不覆盖注册窗口），缺陷 B 根因未定位 | ✅ 标题改为「**推测为**同一根因家族」，并说明若 B 实为双所有权（本仓有 `shared_ptr + raw + new unique_ptr` double-free 前科）**就是两个病、1.5 天打包估时失效** |
> | 缺失 AC | AC 里没有一条要求「先交缺陷 B 根因报告再动手」，而 What Changes 第 2 条**暗含**该顺序 ⇒ 1.5 天里「0.5 天定位」一旦定位到双所有权或 dispose 新路径即爆 | ✅ 显式化为**前置 gate**（🔒 不可跳），并写明「0.5 天没定位到就升级、不要在预算内试错」 |
> | 边界 | 复现矩阵**漏最坏交错**：`--mode rpc` 带外 `shutdown` 撞上在途 `prompt` = reader/worker/input **三线程**在析构处交错，比 json 的 EOF 关闭更凶 | ✅ 补进 AC 复现矩阵 |
## Why

在 `build-tsan`（`Debug` + `AGENTICDSL_ENABLE_TSAN=ON` + `AGENTICDSL_BUILD_EXAMPLES=ON`）下实测到两条告警。
**2026-12-02 根因定位后确认是「两个病」，不是同一根因家族**（metis 当初的怀疑成立）：
- **缺陷 A**：`chat_session.cpp` 内部顺序问题（`~Impl` 在 join 前写 `timer_`）→ **已修**；
- **缺陷 B**：**链接/所有权层**的静态析构双注册（`pdk_chat_session` 同时链接进可执行文件与
  `libLoopAgent.so`，`.so` 在 `dlclose` 时析构了宿主的 `g_cancellation_registry`，宿主 atexit 再析构一次）
  → **升级为独立 change**（详见 `.rddf/reviews/chat-session-impl-dtor-race.md`）。

### 缺陷 A —— data race：`~Impl` 置空 `timer_` 与 `input_thread_main` 使用它并发

```
WARNING: ThreadSanitizer: data race
  Write of size 8 at 0x... by main thread:
    #0 hydraforge::pdk::ChatSession::Impl::~Impl()   pdk/chat_session/src/chat_session.cpp:457   // timer_ = nullptr
  Previous read of size 8 at 0x... by thread T1:
    #0 hydraforge::pdk::ChatSession::Impl::input_thread_main()  chat_session.cpp:1351            // timer_->register_periodic(...)
```
复现：`./build-tsan/examples/pdk_chat_demo/tests/test_chat_session_queues`（**1 条告警，测试本身仍 PASS**）。

### 缺陷 B —— heap-use-after-free：`~Impl` 的成员隐式析构

```
SUMMARY: ThreadSanitizer: heap-use-after-free  /usr/include/c++/14/ext/atomicity.h:66
  in __gnu_cxx::__exchange_and_add(int volatile*, int)
    #11 ChatSession::Impl::~Impl()   pdk/chat_session/src/chat_session.cpp:470   // ~Impl 函数体结束，成员隐式析构处
    #14 ChatSession::~ChatSession()  chat_session.cpp:556
    #15 main                        examples/pdk_chat_demo/main.cpp:870
```
复现：`cd examples/pdk_chat_demo && echo "hello" | ../../build-tsan/examples/pdk_chat_demo/pdk_chat_demo --mock --mode json`
⇒ TSan 报 1 条。**非 TTY 的 `--mode json` / `--mode rpc` 路径都能触发**（脚本化关闭路径）。

### 归因（**不是本会话引入**，已做对照实验）

- 本会话对 `chat_session.cpp` 的全部改动只在三处：`chat()` 内落 usage entry、
  `push_steering` / `push_follow_up` 的公开化重构（`:927-942` / `:1226-1250`）—— **均未触碰 `~Impl`（:457/:470）或 `input_thread_main`（:1351）**。
- **对照实验（⚠️ 强度有限，metis 已指出）**：把 usage-entry 写入临时改成 `if (false)` 后重建
  `pdk_chat_demo` ⇒ 同一个 UAF 照样出现。**但这只控制了 usage-entry 一个变量**，
  没有控制 3.1 同批新增的 `dispose()` / `--mode json` / rpc 关闭路径 ——
  **缺陷 B 的复现路径（`--mode json` + 管道 stdin）本身就是 2026-12-01 才存在的代码**。
  ⇒ 对**缺陷 A**：「既有」成立（2026-09-15 KI 已登记同族 dtor race；`:443-457` 的取消窗口
  与 `:1351-1352` 的注册窗口在代码中真实存在）。
  对**缺陷 B**：只证明了「出错的行是旧代码行」，**没证明「触发条件不是新路径引入的」**。
  ⇒ 若 B 是 `dispose()` / 脚本化关闭新制造的交错窗口，只调 `~Impl` 顺序可能不够。
- 与 AGENTS.md 早先登记的 KI 属**同一族**（`fix-session-manager-lock-order-inversion` 收官时记的
  「`test_chat_session` + `test_chat_session_queues` → `chat_session.cpp` 的 `~Impl()` dtor race，
  独立 follow-up 跟踪」）—— **当年登记了，但一直没立提案**，本文件补上出口。

### 为什么现在值得做

1. 它是**真实生命周期缺陷**，不是告警噪音：`shared_ptr` 引用计数在已释放对象上递减 = UB。
2. Phase 3 收尾会新增并发消费者（`--mode rpc` 的 worker 线程 + 未来的 V5 并行工具执行，
   见 ADR-0091 §二.7.2）⇒ **在不干净的析构上叠并发**，后续 TSan 结果将不可信（分不清是新引入还是旧债）。
3. `build-tsan` 树今天已可用（本会话新建，此前 `build/tsan` 的 CMakeCache 指向旧 checkout 会 configure 失败）
   ⇒ 验证成本已经降下来了，正是收口时机。

## What Changes

1. **审计并收紧 `~Impl` 的析构顺序**：确保「停 timer → 等 in-flight callback 归零 → join input thread →
   关 self-pipe → 才让成员（`input_` / `logger_` / `timer` 持有的对象）隐式析构」这条链**没有窗口**。
   重点核 `chat_session.cpp:457`（置 `timer_ = nullptr`）与 `:1351`（`timer_->register_periodic`）之间
   的 happens-before 是否真的建立（现有注释声称有 barrier，但 TSan 说明有洞）。
2. 🔒 **（前置 gate，不可跳）** 先交**缺陷 B 的根因报告**再动手修：
   TSan 的 `previously freed by / allocated by` 两段栈 + 双所有权排查 +
   `dispose()` 与 rpc/json 关闭路径的审计。
   ⚠️ 根因未定就改析构顺序 = 撞 AGENTS.md 里反复出现的教训
   （`TimerService` dtor 永久 hang、Wave 4.7 的 `worker.join()` 顺序错误）。
   **定位到 0.5 天还没定 = 停下来升级，不要在 1.5 天预算里试错。**
3. **定位缺陷 B 的被释放对象**：`:470` 处的 `__exchange_and_add` 说明是某个 `shared_ptr` 成员/捕获对象
   在别处仍有引用。需先用 TSan 的 `previously freed/allocated by` 段定位是谁，再决定修法
   （常见形态：input thread 捕获了 `this` 或某个 `shared_ptr`，join 之前对象已进入析构）。
3. **加回归守卫**：一个可在 TSan 下稳定复现的用例（反复构造/销毁 ChatSession × N 轮 + `--mode json`/`rpc`
   的脚本化关闭路径），断言 0 warning。**必须走 PTY/管道两种 stdin 形态**
   （AGENTS.md 模式 #5 的教训：非 TTY 与 TTY 行为不同，只测一种会漏）。
4. **两条告警在守卫落地后**从「已知噪音」降级为「门禁项」：在 `scripts/` 或 CI 里对
   `test_chat_session*` 的 TSan 运行加 0-warning 断言。

## Acceptance Criteria

- [x] `./build-tsan/examples/pdk_chat_demo/tests/test_chat_session_queues` ⇒ **0 ThreadSanitizer 告警**（实测 20/20 次 0 告警）
- [x] `pdk_chat_demo --mock --mode json`（TSan 树，管道 stdin）⇒ **0 告警**（缺陷 B 已于 2026-12-03 关闭：全局 `g_cancellation_registry` 改为**非拥有观察指针** ⇒ 平凡可析构 ⇒ 不注册静态析构器 ⇒ 双析构结构上消失；实测 K=20 次 0 告警 / 0 异常退出）
- [x] `pdk_chat_demo --mock --mode rpc`（TSan 树）⇒ **0 告警**（同一修复；实测 0 告警）
- [x] 新增回归用例：ChatSession 建销 × **50** 轮（`test_chat_session` 7.C32-1），TSan 0 warning（实测 10/10 次 0 告警）。
- [x] ⚠️ **「修前必红」的可实现性先解决**（metis 命中）——采用方案 ②：**K=20 统计判据**（实测 20/20 次 0 告警；用例内 K=50）：TSan race 是**时序依赖**的统计事件
      （当前 repro 是「1 条告警、测试本身仍 PASS」）⇒ 直接写「修前回退必红」**可能不可兑现**。
      二选一并写进 PR：
      ① **确定性复现**：在 `chat_session.cpp:1351`（`timer_ != nullptr` 检查）与 `:1352`
        （`register_periodic`）之间注入**测试专用窗口加宽**（如可注入的 delay/屏障），把窗口撑开；或
      ② **统计性判据**：写成「**K 次运行中 ≥1 次告警 → 修后 K 次 0 告警**」，并**写明 K**（建议 K=20，
        与 fix-timer-service-lost-wakeup 的 3/15 复现率量级一致）。
      不写 K、不给确定性手段，就等于把「0 warning」变成掷骰子。
- [x] 复现矩阵补最坏交错：**`--mode rpc` 带外 `shutdown` 撞上在途 `prompt`**（已跑：该路径上 A 不再出现；B 同样触发，佐证 B 与关闭路径无关）
      （reader / worker / input 三线程在析构处交错）—— 比 json 的 EOF 关闭更凶，当前矩阵没覆盖。
- [x] 全量 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 不降（实测 297/297）
- [x] examples 树 `ctest -LE must_realllm` 不降（实测 38/38）
- [x] 公开 API **零变化**（`ChatSession` 的构造/成员函数签名不动；仅 `~Impl` 内部顺序调整）

## Capabilities

- `pdk/chat_session` 的**生命周期可信**：宿主可以在任意时刻安全销毁会话（SDK 嵌入、`dispose()` 之后、
  插件 `dlclose` 之前都依赖这一点）。
- TSan 变成**可用门禁**：现在这两条既有告警混在结果里，任何新引入的并发缺陷都会被「反正一直是红的」掩盖。

## Impact

- **改动面**：`pdk/chat_session/src/chat_session.cpp`（`~Impl` + `input_thread_main`）、
  可能涉及 `include/agenticdsl/contract/timer_service.h` 的生命周期契约注释、
  `examples/pdk_chat_demo/tests/` 新增用例、CI 的 TSan job。
- **风险**：
  ① 改析构顺序是**高危**操作 —— AGENTS.md 已有多次教训（`TimerService` dtor 永久 hang、
     Wave 4.7 的 `worker.join()` 顺序错误、Sprint 31 D4 的五步析构顺序）。
     ⇒ 必须**先定位再动手**，不能靠调整顺序试错。
  ② 与 ADR-0091 §二.7.2（V5 并行）有耦合：并行工具执行会新增线程 ⇒ 建议在 V5 **之前**收口本缺陷，
     否则新增线程会让归因更困难。
  ③ 与 ADR-0069 §决策 8 / 3.2a 无耦合（hook 面不涉及会话析构）。
- **估时**：1.5 天（0.5 天定位 + 0.5 天修 + 0.5 天守卫与双形态验证）。
- **依赖**：无外部依赖；需要 `build-tsan` 树（已可用）。
- **优先顺序建议**：**排在 3.2a 之后、ADR-0091 V5 之前**
  （3.2a 是出口验收的硬前置，优先级更高；本项是 V5 的前置卫生条件）。

## 关联

- `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §六.5（本缺陷的登记位置）
- AGENTS.md §模式 #5（默认值 fail-safe / stdin TTY 死锁）、§模式 #6 与 #9（contract drain API：
  「consumer 析构前等 bus 排空」的既有 idiom，本项可复用）
- `openspec/changes/archive/2026-09-14-fix-session-manager-lock-order-inversion/`（当年登记 KI 的 change）
