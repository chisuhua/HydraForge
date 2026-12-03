#include <agenticdsl/pdk/cancellation_globals.h>

namespace hydraforge::pdk {

// §4.0.1: defaults to nullptr; main.cpp sets it before constructing ChatSession.
//
// ⚠️ **非拥有观察指针**（2026-12-03 缺陷 B 修复）⇒ 平凡可析构 ⇒ **不注册静态析构器**
// ⇒ 不再出现「.so 的 dlclose 析构器 + 宿主 atexit 把同一个 shared_ptr 各析构一次」的
// 双析构（根因与 TSan 双栈见 cancellation_globals.h 的注释）。
CancellationRegistry* g_cancellation_registry = nullptr;

}  // namespace hydraforge::pdk
