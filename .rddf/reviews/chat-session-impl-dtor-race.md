# 根因报告 — `chat-session-impl-dtor-race`（2026-12-02，builder）

> 对应提案：`.rddf/improvements/chat-session-impl-dtor-race.md`
> 树：`build-tsan`（Debug + `AGENTICDSL_ENABLE_TSAN=ON` + `AGENTICDSL_BUILD_EXAMPLES=ON`）。

## 0. 复现（修复前）

| 缺陷 | 命令 | 结果 |
|---|---|---|
| A | `./build-tsan/examples/pdk_chat_demo/tests/test_chat_session_queues` | 1 条 `data race`（测试本身 PASS，TSan exit 66） |
| B | `echo hello \| ./build-tsan/examples/pdk_chat_demo/pdk_chat_demo --mock --mode json` | 1 条 `heap-use-after-free`（exit 66） |
| B（rpc） | `printf '{"id":"1","method":"prompt","params":{"text":"hello"}}\n{"id":"2","method":"shutdown"}\n' \| … --mode rpc` | 同一条 UAF（exit 66） |

## 1. 缺陷 A — 已修复

**报告**：写 `timer_ = nullptr`（`chat_session.cpp:457`，main thread）vs 读 `timer_`
（`:1351`，T1 = `input_thread_main`）。

**机制（代码级）**：`input_thread_main` 是 `timer_` 的唯一读者（`:1351` 读它决定是否
`register_periodic`；`:1381` 把它交给 `TimerGuard`）。旧 `~Impl` 先 cancel/写 `timer_`，
之后才 `join` input thread ⇒ writer 与 reader 并发。附带窗口：input thread 可能在 `~Impl`
cancel **之后**才注册 periodic（`TimerGuard` 再取消，但注册与取消之间 callback 可能触发，
而 `in_flight_callbacks_` barrier 已先行通过）。

**修复**（`pdk/chat_session/src/chat_session.cpp` `~Impl`）：把「停 + join input thread」提到
最前（置 `stop_input_thread_` → `input_->close()` → `input_cv_.notify_all()` → `join`），
之后才 cancel periodic、barrier wait in-flight callback、`timer_ = nullptr`。
join 之后 `timer_` 的读写全在单线程 ⇒ 不再有并发。

**验证**：
- `test_chat_session_queues`：**20/20 次 TSan 0 告警**（修复前每次 1 条）。
- 新增 `test_chat_session` 7.C32-1（建销 ×25，`enable_input_thread=true` + FakeTimerService）：
  **10/10 次 TSan 0 告警**。
- 统计判据 K=20（对齐 metis P1-7 建议），写在用例注释里。

## 2. 缺陷 B — 根因已定位，**升级**（不在本批修）

### 2.1 两段栈（TSan 原文节选）

**被释放（free）** —— 发生在 `~Impl` 的成员隐式析构：

```
#0 operator delete
...
#5 std::_Sp_counted_ptr_inplace<CancellationRegistry>::_M_destroy()
#7 _Sp_counted_base::_M_release()
#10 std::shared_ptr<CancellationRegistry>::~shared_ptr()
#11 hydraforge::pdk::ChatSession::Impl::~Impl()   chat_session.cpp:470
#12 std::default_delete<Impl>::operator()
#14 ChatSession::~ChatSession()                    chat_session.cpp:556
#15 main                                           main.cpp:902
```

⇒ 被释放的是 **`CancellationRegistry` 的 shared_ptr 控制块**；当时 `~Impl` 的
`cancellation_registry_` 是**最后一个**计数持有者（refcount 1 → 0）。

**访问（access）** —— 发生在进程退出的静态析构：

```
#0 __gnu_cxx::__exchange_and_add
#2 _Sp_counted_base::_M_release()
#5 std::shared_ptr<CancellationRegistry>::~shared_ptr()
#6 cxa_at_exit_callback_installed_at
#7 __static_initialization_and_destruction_0   pdk/chat_session/src/cancellation_globals.cpp:6
```

⇒ 进程退出时销毁全局 `hydraforge::pdk::g_cancellation_registry`，对**已释放**的控制块再减一次。

### 2.2 关键取证：谁先减了那一次

用 gdb 在 `ChatSession::chat` 断点取控制块地址，`watch` refcount：

```
Old value = 2
New value = 1
...
#6  ~__shared_count (this=...<hydraforge::pdk::g_cancellation_registry+8>)
#8  ~shared_ptr<CancellationRegistry> (this=...<hydraforge::pdk::g_cancellation_registry>)
#9  cxa_at_exit_callback_installed_at
#10 __cxa_finalize
#11 __do_global_dtors_aux () from .../pdk/loop_agent/libLoopAgent.so
#13 _dl_call_fini
```

⇒ **在 `dlclose(libLoopAgent.so)` 时**，`.so` 的 `__cxa_finalize` 运行了
`g_cancellation_registry` 的静态析构器，并且操作的是**可执行文件里的那个全局对象**
（地址 `0x5555…`，即宿主对象）。

### 2.3 根因：同一全局对象被两处静态析构器销毁（双所有权 / 双析构）

- `pdk_chat_session` 是 **STATIC** 库，`cancellation_globals.cpp` 同时被链接进
  **可执行文件**（demo）和 **`libLoopAgent.so`**（`pdk/loop_agent` PRIVATE 链 `pdk_chat_session`，
  且 `pdk_entry.cpp` 引用了 `g_cancellation_registry` ⇒ 该 object 被拉入）。
- 运行期 ELF 符号解析让 `.so` 对 `g_cancellation_registry` 的引用绑定到**可执行文件的定义**
  （宿主唯一 BSS 对象）；但 `.so` 自己的 `cancellation_globals.o` 仍在加载时注册了
  **该对象的静态析构器**。
- 因此：`dlclose` → `.so` 的析构器把宿主的全局 shared_ptr 析构一次（refcount −1）；
  进程退出 → 可执行文件自己的 atexit 析构器再析构**同一个对象**一次（refcount 再 −1）。
- 配合本场景的引用计数演变：chat 期间 = 2（全局 + `Impl::cancellation_registry_`）；
  `dlclose` 时 `.so` 析构器 2→1；`~Impl` 成员析构 1→0 **释放控制块**；
  进程退出时宿主 atexit 再 1→0（对已释放块）⇒ **heap-use-after-free**。

### 2.4 既有性判定（订正提案里的“推测同一族”）

- A 与 B **不是同一根因家族**：A 是 `chat_session.cpp` 内部的顺序问题（已修）；
  B 是 **链接/所有权层**的静态析构双注册，代码在 `cancellation_globals.cpp` + CMake 链接面。
- B **不是 3.1 新路径引入**：`dispose()` 不触碰该全局；`--mode json` / `--mode rpc` 只是
  “正常退出”路径。触发条件是 **加载过 `loop_agent` 并在进程退出前 `dlclose`**（demo 每次运行都满足）。
  与其出现时间吻合的是 `pdk-chat-session-shim-cleanup`（2026-09-15）把
  `cancellation_globals` 移入 PDK 并让 `pdk/loop_agent` 链接 `pdk_chat_session` —— 即 **PDK lift 的遗留债**。

### 2.5 为什么不在本批修（升级理由）

正确修法都落在 **PDK 构建/ABI 边界**，不是 `~Impl` 能解决的：

| 方案 | 内容 | 代价/风险 |
|---|---|---|
| **L（推荐）显式宿主所有权** | 把 `cancellation_globals.cpp` 从 `pdk_chat_session` 拆到单独 lib（仅宿主链接）；插件侧不再定义该符号，改为**由宿主注入**（setter 或导出符号 + `ENABLE_EXPORTS`） | 触及 `pdk/chat_session` + `pdk/loop_agent` + demo/多个测试 target 的 CMake；宿主要求 `-rdynamic`；需逐个验证 dlopen 解析 |
| **O 宿主归一化（兜底）** | demo 在 `unload_all_plugins` 前 `g_cancellation_registry.reset()` | 只覆盖 demo；仍是「同一对象析构两次」的形式 UB（虽然第二次因 `_M_pi==nullptr` 无实际访问），且第三方宿主会重演 |
| **M 通过 init 注入** | `pdk_plugin_init` 增加 registry 注入，插件改 file-static | 新 ABI 符号 + 插件侧改造，超出本批 |

按提案的前置 gate（metis：若 B 是双所有权 ⇒ **就是两个病，1.5 天打包估时失效**），
本批只修 A；B 的根因与候选方案在此存档，**另立 change**（建议排在 ADR-0091 V5 之前，（已登记：chat-session-impl-dtor-race）
与提案一致），实施前需确认：
1. 插件（第三方）是否允许要求宿主 `ENABLE_EXPORTS`；
2. `g_cancellation_registry` 的宿主注入点（`pdk_plugin_init` vs 新 setter）；
3. 受影响测试的 dlopen 路径全部回归。

## 3. 影响

- 缺陷 A 已消除：`test_chat_session*` 在 TSan 下 0 告警（20/20 + churn 10/10）。
- 缺陷 B 仍在：`pdk_chat_demo --mode json` / `--mode rpc` 在 TSan 下各 1 条 UAF（exit 66）。
  **不影响** `ctest` 主门禁（TSan 不是默认门禁）；但「TSan 0 warning」判据对 demo 路径仍未达成，
  需由 B 的独立 change 关闭。
