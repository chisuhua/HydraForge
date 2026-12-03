# 提案 — 修 `g_cancellation_registry` 的双析构（缺陷 B）

## Why

`.rddf/reviews/chat-session-impl-dtor-race.md` §2 已把**缺陷 B** 的根因定死
（TSan 双栈可复现）：

> **链接/所有权层的静态析构双注册** —— `pdk_chat_session` 是 **STATIC** 库，
> 同一份 `cancellation_globals.o` 被链进**可执行文件**（demo）与**`libLoopAgent.so`**
> （`pdk/loop_agent` PRIVATE 链 `pdk_chat_session`）⇒ **两个**静态析构器；
> 又因宿主用 `-Wl,--export-dynamic` ⇒ **ELF 符号插入**让 .so 的引用绑定到
> **宿主那个对象** ⇒ `dlclose` 时 .so 的析构器析构**宿主的 shared_ptr**（引用计数 −1），
> 进程退出时宿主的 atexit 析构器**再析构一次** ⇒ 对**已释放**的控制块再减引用计数
> ⇒ **heap-use-after-free**。

**复现（修复前，2026-12-03 实测）**：

```
cd build-tsan/examples/pdk_chat_demo
echo hello | ./pdk_chat_demo --mock --mode json
→ WARNING: ThreadSanitizer: heap-use-after-free
  Atomic write of size 4 ... __exchange_and_add
  #6 cxa_at_exit_callback_installed_at
  #7 __static_initialization_and_destruction_0  pdk/chat_session/src/cancellation_globals.cpp:6
  Previous write of size 8 ... operator delete
  #11 hydraforge::pdk::ChatSession::Impl::~Impl()  chat_session.cpp:480
```

⇒ 「插件能加载 ⇒ 进程退出 ⇒ UAF」—— demo **每次运行**都满足触发条件
（加载 `loop_agent` + 退出前 `dlclose`）。

**为什么不能只靠调用顺序打补丁**：报告里的兜底方案 O（demo 在 `dlclose` 前
`g_cancellation_registry.reset()`）只是**把第二次析构变成 no-op**，缺陷本体
（「同一对象被两个静态析构器销毁」）仍在，且**只覆盖 demo**（第三方宿主照旧）。
本提案走**结构消除**：让全局**平凡可析构** ⇒ 根本不注册静态析构器 ⇒ 该类双析构
**不可能发生**。

## What Changes

1. **`g_cancellation_registry` 从 `std::shared_ptr<CancellationRegistry>` 改成
   `CancellationRegistry*`（非拥有观察指针）**
   （`pdk/chat_session/include/agenticdsl/pdk/cancellation_globals.h` +
   `pdk/chat_session/src/cancellation_globals.cpp`）。
   - 平凡可析构 ⇒ **不注册静态析构器** ⇒ .so 的 dlclose 与宿主 atexit 都**不再触碰**它
     ⇒ 双析构**结构上消失**。
   - **所有权归宿主**：demo `main.cpp` 用局部 `shared_ptr` 持有 registry，
     ChatSession 持成员副本（共享所有权）⇒ registry 生命周期覆盖插件使用期。
   - 插件侧（`pdk/loop_agent/src/pdk_entry.cpp`）**只读**（`resolve_token`）⇒ **零改动**。
2. **宿主接线**（`examples/pdk_chat_demo/main.cpp`）：本地 `shared_ptr` 持有 +
   全局只发布 `.get()`；**声明顺序**保证 registry 晚于 session 析构。
3. **编译期守卫**（`examples/pdk_chat_demo/tests/test_pdk_chat_demo_null_registry.cpp`）：
   `static_assert(std::is_trivially_destructible_v<decltype(g_cancellation_registry)>)`
   ⇒ 任何人把它改回 `shared_ptr` 都会**编译失败**（不是靠 review 发现）。
4. **既有测试适配**：`test_pdk_chat_demo_null_registry.cpp` 的「保存 / 恢复」
   按裸指针语义（`auto* saved = ...` / `= shared.get()`）。

## Acceptance

- [x] `g_cancellation_registry` 为**平凡可析构**类型（编译期 `static_assert` 守卫）。
- [x] 全局**不持有所有权**；所有权在宿主（demo 的 `shared_ptr` + ChatSession 成员副本）。
- [x] 插件侧零改动仍能读到**宿主那个** registry（符号插入路径不变）。
- [x] **TSan 端到端**：`--mode json` 与 `--mode rpc` 各 **0 告警**（修复前各 1 条 UAF）。
- [x] 既有守卫零回归：core **303/303** + examples **42/42**。
- [x] `test_pdk_chat_demo_null_registry` 三例仍绿（null 回退路径未被破坏）。

## Capabilities

- agent-extensions：扩展面（PDK 插件）的**宿主所有权**模型 —— 宿主持有、插件只读，
  跨 `.so` 的全局**不产生静态析构器** ⇒ 插件卸载路径不再有 UAF。

## Impact

- 受影响文件：
  `pdk/chat_session/include/agenticdsl/pdk/cancellation_globals.h`（类型）、
  `pdk/chat_session/src/cancellation_globals.cpp`（定义）、
  `examples/pdk_chat_demo/main.cpp`（宿主接线）、
  `examples/pdk_chat_demo/tests/test_pdk_chat_demo_null_registry.cpp`（适配 + 守卫）。
- **插件侧零改动**（`pdk/loop_agent` 与其它 PDK .so 不用改）⇒ ABI 面只在
  **该全局的类型**上变化（16 字节 shared_ptr → 8 字节裸指针）：
  ⚠️ **树外第三方插件**若自带旧头编译，需要重编（已在 design.md §4 记录）。
- 关联：`.rddf/improvements/chat-session-impl-dtor-race.md`（缺陷 B 段）、
  `.rddf/reviews/chat-session-impl-dtor-race.md` §2（根因报告）、
  ADR-0021 §7（PDK 双仓同步：PDK 头文件 API 变更 ⇒ 需 `scripts/sync-pdk.sh` 同步，
  **push 需用户确认**）。
