// src/common/mcp/mcp_manager.h
// 功能描述：MCP 的**宿主装配**层 —— 拥有 client 生命周期、启动期并发拉取、注册/撤销。
// 设计依据：design D5 / D8；proposal「宿主拥有」（ADR-0069 §8.1 同形）；硬约束 12 / 13。
//
// 并发形态为什么是「worker 只拉取、主线程注册」：
//  1. ~~`ToolRegistry` 的写路径有 `mutation_mutex_`，但读路径没有~~
//     ⇒ **这条已被 `2026-12-05-tool-registry-read-safety` 消除**：函数工具面改 COW 不可变
//     快照后，worker 边就绪边注册**在并发上是安全的**（`list_tools`/`list_metadata`/
//     `has_tool`/`call_tool` 都在快照上无锁读）。
//  2. 但硬约束 12 仍然要求：`start()` 返回时 ready 的工具必须**已经**在表里、not-ready 的
//     必须不在（模型看到「声明了但调用必失败」的工具比看不到更糟）
//     ⇒ 于是仍取「并发只做 I/O、注册在主线程串行完成」——**现在这是选择，不是被迫**。
//  3. 该选择是**被测不变量**而不是口头偏好：`test_mcp_startup_concurrency` 的
//     `[p78][ac8]` 用例直记每次注册表写发生在哪个线程（Phase 4.1 把 P78 记为
//     「不可探」正是因为当时测试从不在 `start()` 期间读注册表）。
//     ⚠️ 判据不是 TSan：COW 之后 worker 侧注册不再产生 race ⇒ TSan 对这个区分**失效**，
//     线程归属才是确定性判据（负向对照把 `claim()` 挪进 worker ⇒ 必红，不依赖调度）。
//
// 「慢 server 不阻塞主流程」怎么在有界 join 下成立：
//  worker 的**每一个**操作都拿**全局 deadline 的剩余额度**当自己的超时
//  （`set_op_timeout` + `request(..., remaining)`）⇒ 单个 server 不可能越过全局预算，
//  join 因此天然有界，不需要 detach 线程（detach + 栈引用 = AGENTS.md Wave 4.7 的悬垂 UB）。
//
// 线程所有权用 `std::jthread`：析构自动 join，配合上面的有界性 ⇒ `~McpManager()` 不会挂死。
// 作者：Phase 4.1 T6.1–T6.3
// 最后修改日期：2026-12-05
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_registry.h"
#include "common/mcp/mcp_types.h"

#include "agenticdsl/contract/itool_registry.h"

namespace agenticdsl {
namespace mcp {

/// 一个 server 从配置到「工具已进宿主表」的完整状态。
struct McpServerState {
  McpServerConfig config;
  bool ready = false;
  std::string error;                      ///< 未就绪原因（可读）
  std::vector<McpToolDef> tools;          ///< 拉到的原始工具声明
  McpRegistrationResult registration;     ///< 注册结果（含注册名 → 原始名映射）
};

class McpManager {
 public:
  struct StartReport {
    std::vector<std::string> ready;                        ///< 就绪的 server 名
    std::vector<std::pair<std::string, std::string>> failed;  ///< <server 名, 原因>
    std::size_t tools_registered = 0;
    /// true ⇒ 至少一个 server **因全局预算而被截断**（不是「它自己慢」）：
    /// 判定按**成因**而不是「deadline 到点时还没 done」—— 后者的写法是错的，
    /// 因为 worker 的每个操作都已经拿全局剩余额度当超时，必然赶在 deadline 前收工，
    /// join 之后 `is_done()` 恒真 ⇒ 那个 flag 永远为 false（本 change 实测踩过）。
    bool global_deadline_hit = false;
    std::chrono::milliseconds elapsed{0};
  };

  McpManager();
  /// 析构**只** join 线程 + 关掉自己的 client 引用，**不碰注册表**。
  /// 为什么刻意不碰：碰注册表就要求「registry 必须比 manager 活得久」，
  /// 而那条契约只能靠声明顺序维持 ⇒ 任何一次把 manager 提前声明的改动都会静默变 UAF。
  /// 现在 handler 捕获的是 **`shared_ptr<McpClient>`**（不是裸指针）⇒ 即便工具留在表里、
  /// manager 已亡，调用只会得到「channel closed」类**可读失败**，不是悬垂访问。
  /// 要真正摘掉工具，宿主显式调 `shutdown(registry)`（装配收尾时调，安全点明确）。
  ~McpManager();

  McpManager(const McpManager&) = delete;
  McpManager& operator=(const McpManager&) = delete;

  /// 启动配置里的所有 server 并把工具注册进宿主表。
  /// @param overall_deadline_ms **全局**预算（不是每 server 各一份）：
  ///        所有 server 共享同一个绝对截止点 ⇒ 全部挂住时启动也只花这么久（硬约束 12）。
  /// @param registry 宿主工具表；`enabled=false` 的 server 完全不碰它（硬约束 13）。
  /// 空配置 / 全是 disabled ⇒ 不 spawn、不注册、不报错，report 全空。
  StartReport start(IToolRegistry& registry, const McpConfig& config,
                    std::int64_t overall_deadline_ms = 10000);

  /// 注销本 manager 注册过的工具 + join 线程 + 关连接（幂等、有界）。
  /// ⚠️ 这是**唯一**摘工具的入口（析构故意不摘，见 `~McpManager` 的理由）。
  void shutdown(IToolRegistry& registry);

  /// 当前在管的 server 状态（诊断/测试用；不含已 stop 的）。
  std::vector<McpServerState> states() const;

  /// 某个 server 是否就绪。
  bool is_ready(const std::string& name) const;

  /// 通过某个 server 发一次 MCP 请求（宿主若要把 MCP 调用接去别处时用）。
  std::expected<nlohmann::json, std::string> request(const std::string& server,
                                                    const std::string& method,
                                                    const nlohmann::json& params,
                                                    std::int64_t timeout_ms);

  /// 重握手后**不自动改注册表**。⚠️ 理由**不是**「读路径无锁」（那条已被
  /// `2026-12-05-tool-registry-read-safety` 的 COW 快照消除）—— 而是**接线点本身是独立决定**
  /// （Phase 4.1 遗留 3：接在 turn 边界？输入循环前？）⇒ 本批只登记，由宿主在安全点显式
  /// 调用 `resync()` 完成「重新注册 + 撤销失效名」。返回并清除待重同步的 server 名。
  std::vector<std::string> take_pending_resync();

  /// 对指定 server 重新拉取 + 重新注册（§三 5 的确定行为：本轮消失的名字会被注销）。
  /// 建议在**装配期 / 会话边界**调用 —— ⚠️ 这条现在是**语义**要求（避免一轮对话中途
  /// 工具集半新半旧），不再是内存安全要求：函数工具面已改 COW 快照，并发读写本身安全。
  std::expected<McpRegistrationResult, std::string> resync(IToolRegistry& registry,
                                                          const std::string& server);

 private:
  struct Server;
  static McpServerState snapshot_of(const Server& server);

  /// 单个 server 的拉取流程（在 worker 线程里跑）：open → handshake → capabilities → list。
  /// 返回 false ⇒ 未就绪（error 已填）。**所有 I/O 都用全局剩余额度当超时**。
  static bool fetch(Server& server, std::int64_t deadline_ms, std::int64_t handshake_ms);

  /// 注册（主线程）。
  void claim(IToolRegistry& registry, Server& server);

  /// 仅用于「同一注册表上重复 start() 时先摘旧工具」；**析构不使用**（见 ~McpManager）。
  IToolRegistry* registry_ = nullptr;
  std::vector<std::unique_ptr<Server>> servers_;
  mutable std::mutex servers_mutex_;  ///< 保护 servers_ 容器
  std::vector<std::string> pending_resync_;
  /// ⚠️ **必须**与 servers_mutex_ 分开：`resync()` 持 servers_mutex_ 期间会发 MCP 请求，
  /// 而会话重置回调也要登记 pending ⇒ 同一把锁就是自死锁。
  mutable std::mutex pending_mutex_;
};

}  // namespace mcp
}  // namespace agenticdsl
