// include/agenticdsl/tools/tool_coordinator_seed.h
// 工具执行后端的**每线程状态播种**（V5 并行工具执行 / ADR-0091 §二.7.2 末条）。
//
// 为什么需要：`ToolCoordinator` 的嵌套守卫状态（`tls_nesting_depth` /
// `tls_active_call_stack`，见 `src/common/tools/tool_coordinator.cpp`）是 per-thread。
// 一旦同一批次的工具调用改到多个 worker 线程上执行，每个 worker 的**深度预算清零**、
// 调用栈为空 ⇒ 父工具 → worker → 再调父工具这类跨代际递归**查不出来**，把 ADR-0051 v1
// 明文接受的「跨线程 cycle 不可检测」限制升级成「可跨代际无限递归」的洞。
//
// 契约（ADR-0091 §二.7.2）：spawn worker 时把父线程这两个 tls 播种进 worker 起始状态。
//
// 本头是**公开声明**，定义在 `src/common/tools/tool_coordinator.cpp`（tls 的所有者）——
// 执行回路（`agenticdsl/tools/tool_call_executor.h`）只用声明，不碰实现细节。
#pragma once

#include <string>
#include <vector>

namespace agenticdsl {

/// 嵌套守卫的跨代际播种状态（值语义：可安全拷进新线程）。
struct CoordinatorTlsSeed {
  int nesting_depth = 0;
  std::vector<std::string> active_call_stack;
};

/// 读取当前线程的守卫状态（父线程在 spawn worker **之前**调用）。
CoordinatorTlsSeed capture_coordinator_tls_seed();

/// 把给定状态装进当前线程（worker 起始调用；一般用下面的 RAII 形态）。
void apply_coordinator_tls_seed(const CoordinatorTlsSeed& seed);

/// RAII 播种：进入时安装父状态、退出时复原本线程原值。
///
/// 守卫本身配对平衡（构造抛异常时尚未 push ⇒ 不留脏状态），故单次调用后状态会自然
/// 回到播种值；本类是为了**worker 体整体异常安全**（工具抛异常时不把播种状态留给下一代）。
class CoordinatorTlsSeedScope {
 public:
  explicit CoordinatorTlsSeedScope(CoordinatorTlsSeed seed);
  ~CoordinatorTlsSeedScope();

  CoordinatorTlsSeedScope(const CoordinatorTlsSeedScope&) = delete;
  CoordinatorTlsSeedScope& operator=(const CoordinatorTlsSeedScope&) = delete;
  CoordinatorTlsSeedScope(CoordinatorTlsSeedScope&&) = delete;
  CoordinatorTlsSeedScope& operator=(CoordinatorTlsSeedScope&&) = delete;

 private:
  CoordinatorTlsSeed restore_;
};

}  // namespace agenticdsl
