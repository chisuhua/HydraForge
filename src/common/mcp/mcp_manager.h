// src/common/mcp/mcp_manager.h
// 功能描述：MCP 的**宿主装配**层 —— 拥有 client 生命周期、启动期并发拉取、注册/撤销。
// 设计依据：design D5 / D8；proposal「宿主拥有」（ADR-0069 §8.1 同形）；硬约束 12 / 13。
//
// 并发形态为什么是「worker 只拉取、主线程注册」：
//  1. `ToolRegistry` 的写路径有 `mutation_mutex_`，但**读路径没有**
//     （`registry.cpp:86-97` 的 `list_tools()` 裸遍历 `tools_`）
//     ⇒ worker 边就绪边注册，会与 harness 构声明集的读**并发** = data race（TSan 必报）。
//  2. 硬约束 12 明确**不做**「先返回再补注册」：模型看到「声明了但调用必失败」的工具，
//     比看不到更糟 ⇒ `start()` 返回时，ready 的工具必须**已经**在表里，not-ready 的必须不在。
//  ⇒ 于是：并发只做网络/子进程 I/O，注册在主线程串行完成。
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
  /// ⚠️ 析构**必须**摘掉自己注册的工具：handler 捕获的是本 manager 持有的
  /// `McpClient*` ⇒ 工具留着而 client 先死 = 调用即 UAF。
  /// 因此所有权契约是：**registry 必须比 manager 活得久**
  /// （与 `main.cpp` 里 `host_hook_registry` 声明在 loader 之后同一类顺序纪律）。
  /// `registry_` 为空 ⇒ 没起过 server，析构什么都不碰。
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
  /// 析构会自动做同样的事（见下），本函数用于**提前**摘掉而不必销毁 manager。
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

  /// 重握手后**不自动改注册表**（`ToolRegistry` 读路径无锁 ⇒ 后台改会与声明集读竞争）。
  /// 这里只记账，由宿主在安全点显式调用 `resync()` 完成「重新注册 + 撤销失效名」。
  /// 返回并清除待重同步的 server 名。
  std::vector<std::string> take_pending_resync();

  /// 对指定 server 重新拉取 + 重新注册（§三 5 的确定行为：本轮消失的名字会被注销）。
  /// 必须在**没有并发读 registry** 的点调用（装配期 / 会话边界）。
  std::expected<McpRegistrationResult, std::string> resync(IToolRegistry& registry,
                                                          const std::string& server);

  std::size_t server_count() const { return servers_.size(); }

 private:
  struct Server;
  static McpServerState snapshot_of(const Server& server);

  /// 单个 server 的拉取流程（在 worker 线程里跑）：open → handshake → capabilities → list。
  /// 返回 false ⇒ 未就绪（error 已填）。**所有 I/O 都用全局剩余额度当超时**。
  static bool fetch(Server& server, std::int64_t deadline_ms, std::int64_t handshake_ms);

  /// 注册（主线程）。
  void claim(IToolRegistry& registry, Server& server);

  IToolRegistry* registry_ = nullptr;  ///< start() 记录；析构按它注销
  std::vector<std::unique_ptr<Server>> servers_;
  mutable std::mutex servers_mutex_;  ///< 保护 servers_ 容器
  std::vector<std::string> pending_resync_;
  /// ⚠️ **必须**与 servers_mutex_ 分开：`resync()` 持 servers_mutex_ 期间会发 MCP 请求，
  /// 而会话重置回调也要登记 pending ⇒ 同一把锁就是自死锁。
  mutable std::mutex pending_mutex_;
};

}  // namespace mcp
}  // namespace agenticdsl
