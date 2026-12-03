#pragma once

#include <memory>

#include <agenticdsl/pdk/cancellation_registry.h>

namespace hydraforge::pdk {

// §4.0.1: shared CancellationRegistry across ChatSession + loop_agent
//
// ⚠️ **非拥有的观察指针**（2026-12-03 缺陷 B 修复）—— 本全局**不持有所有权**。
// 所有权在**宿主**：demo `main.cpp` 的 `std::shared_ptr` 局部变量（+ ChatSession 的
// 成员副本）⇒ registry 的生命周期由宿主保证**覆盖插件使用期**。
//
// **为什么不能是 `std::shared_ptr`**（根因，取证见
// `.rddf/reviews/chat-session-impl-dtor-race.md` §2，TSan 双栈可复现）：
//   - `pdk_chat_session` 是 **STATIC** 库 ⇒ 同一份 `cancellation_globals.o` 被链进
//     **可执行文件**（demo）与 **`libLoopAgent.so`**（`pdk/loop_agent` PRIVATE 链
//     `pdk_chat_session`）⇒ **两个**静态析构器。
//   - 宿主用 `-Wl,--export-dynamic` ⇒ **ELF 符号插入**让 .so 的引用绑定到
//     **宿主那个对象** ⇒ `dlclose` 时 .so 的析构器析构**宿主的 shared_ptr**（引用计数 −1）；
//     进程退出时宿主的 atexit 析构器**再析构一次** ⇒ 对**已释放**的控制块再减引用计数
//     ⇒ **heap-use-after-free**（TSan：`__exchange_and_add` 写已释放内存）。
//   - 改成裸指针 ⇒ **平凡可析构** ⇒ 根本不注册静态析构器 ⇒ 该类双析构**结构上不可能**
//     （不是靠调用顺序打补丁）。
//
// 契约：
//   - 宿主：**持有** registry（shared_ptr），并在插件使用期内保持其存活；
//   - 插件：只**读**（`resolve_token`），**不接管所有权**。
extern CancellationRegistry* g_cancellation_registry;

}  // namespace hydraforge::pdk
