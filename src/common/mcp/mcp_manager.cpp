// src/common/mcp/mcp_manager.cpp
// 功能描述：启动期并发拉取 + 主线程注册 + 有界 join（形态理由见同名头文件）。
// 作者：Phase 4.1 T6.1–T6.3
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_manager.h"

#include <algorithm>
#include <chrono>
#include <thread>

#include "common/log/log.h"
#include "common/mcp/mcp_http_transport.h"
#include "common/mcp/mcp_stdio_transport.h"
#include "common/mcp/mcp_tool_naming.h"

namespace agenticdsl {
namespace mcp {
namespace {

constexpr std::int64_t kMinOpMs = 50;

std::int64_t floor_ms(std::int64_t value) { return value < kMinOpMs ? kMinOpMs : value; }

}  // namespace

/// 一个 server 的运行期状态。worker 只写**自己**这个对象；主线程在 `is_done()` 之后才读，
/// 并在 join 之后才接管。注册表**只由主线程写**（见头文件的形态说明）。
struct McpManager::Server {
  McpServerConfig config;
  /// **shared_ptr**：handler 会持有一份拷贝 ⇒ 工具在表里的这段时间里 client 必然存活，
  /// manager 析构与否都不构成悬垂访问（这是把「registry 要比 manager 活得久」
  /// 从**注释契约**降级成**结构保证**的关键一步）。
  std::shared_ptr<McpClient> client;
  bool ready = false;
  /// 本次失败是否由**全局启动预算**截断（区别于 server 自己太慢或协议错误）。
  bool cut_by_budget = false;
  std::string error;
  std::vector<McpToolDef> tools;
  McpRegistrationResult registration;
  std::jthread worker;
  std::atomic<bool> done{false};

  void mark_done() { done.store(true, std::memory_order_release); }
  bool is_done() const { return done.load(std::memory_order_acquire); }
};

McpManager::McpManager() = default;

McpManager::~McpManager() {
  // **故意不碰注册表**（理由见头文件的 ~McpManager）。
  // 留下的工具因为 handler 持的是 `shared_ptr<McpClient>` 而**仍然安全**：
  // 最多得到「channel closed」类可读失败，不会访问已释放对象。
  std::vector<std::unique_ptr<Server>> owned;
  {
    std::lock_guard<std::mutex> lock(servers_mutex_);
    owned.swap(servers_);
    registry_ = nullptr;
  }
  for (auto& server : owned) {
    if (server->worker.joinable()) server->worker.join();
    if (server->client) server->client->close();
  }
}

bool McpManager::fetch(Server& server, std::int64_t deadline_ms, std::int64_t handshake_ms) {
  const std::int64_t remaining = remaining_ms(deadline_ms);
  if (remaining <= 0) {
    server.error = "startup budget exhausted before connecting";
    return false;
  }

  std::unique_ptr<McpTransport> transport =
      server.config.transport == McpTransportKind::kHttp
          ? std::unique_ptr<McpTransport>(std::make_unique<McpHttpTransport>(server.config))
          : std::unique_ptr<McpTransport>(std::make_unique<McpStdioTransport>(server.config));

  // 握手上限 = min(默认, 全局剩余额度) ⇒ 单个 server 再慢也不会越过全局预算，
  // 这正是「join 有界、不需要 detach」的前提。
  McpClient::Options options;
  options.handshake_timeout_ms = floor_ms(std::min(handshake_ms, remaining));
  server.client = std::make_shared<McpClient>(std::move(transport), options);

  auto opened = server.client->open();
  if (!opened.has_value()) {
    server.error = opened.error();
    return false;
  }
  auto info = server.client->handshake();
  if (!info.has_value()) {
    server.error = info.error();
    // 夹过的握手上限 < 配置默认 ⇒ 是全局预算把它截了，不是 server 自己的问题
    server.cut_by_budget = options.handshake_timeout_ms < handshake_ms;
    server.client.reset();
    return false;
  }

  // 消费面只看 server 是否声明 `tools` 能力（design D2）：**未声明 ⇒ 没有工具，跳过不报错**。
  bool declares_tools = false;
  if (info->capabilities.is_object() && info->capabilities.contains("tools")) {
    const nlohmann::json& capability = info->capabilities.at("tools");
    declares_tools = capability.is_object() || capability.is_boolean();
  }
  if (!declares_tools) {
    server.ready = true;  // 就绪但零工具：server 可能只提供 resources/prompts，不是失败
    LOG_WARN("[mcp] server \"" << server.config.name
                              << "\" does not declare the 'tools' capability; nothing to register");
    return true;
  }

  const std::int64_t budget = remaining_ms(deadline_ms);
  if (budget <= 0) {
    server.error = "startup budget exhausted before tools/list";
    server.client.reset();
    return false;
  }
  auto tools = server.client->list_tools(budget);
  if (!tools.has_value()) {
    server.error = tools.error();
    // 全局剩余额度比 server 自己的 `timeout` 还小 ⇒ 这次失败是预算造成的
    server.cut_by_budget = budget < server.config.timeout_ms;
    server.client.reset();
    return false;
  }
  server.tools = std::move(*tools);
  server.ready = true;
  return true;
}

void McpManager::claim(IToolRegistry& registry, Server& server) {
  if (!server.ready || !server.client) return;

  std::shared_ptr<McpClient> client = server.client;  // **按值共享**，不是裸指针
  const std::int64_t server_timeout = server.config.timeout_ms;
  const std::string server_name = server.config.name;

  // §三 5：重握手后工具集可能变 ⇒ **只记账**，不后台改注册表。
  // ⚠️ 理由**不是**「读路径无锁」（那条已被 `2026-12-05-tool-registry-read-safety` 的
  //   COW 快照消除，worker 侧注册在并发上已安全）—— 而是**接线点是独立决定**
  //   （Phase 4.1 遗留 3）：在回调里改注册表会让"工具集变了"发生在模型没预料的位置。
  // 用**独立的** pending_mutex_：`resync()` 持 servers_mutex_ 期间会发请求，
  // 若回调再抢同一把锁就是自死锁（本仓在 SessionWriter / ChatSession 上各烧过一轮）。
  client->set_session_reset_handler([this, server_name]() {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    if (std::find(pending_resync_.begin(), pending_resync_.end(), server_name) ==
        pending_resync_.end()) {
      pending_resync_.push_back(server_name);
    }
  });

  auto request = [client, server_timeout](const std::string& method,
                                         const nlohmann::json& params,
                                         std::int64_t caller_timeout)
      -> std::expected<nlohmann::json, std::string> {
    // server 级 `timeout` 是**上限**：调用方要得更少就用更少的（硬约束 12 的反面是
    // 「调用方要得多也不能突破 server 配置」）。
    const std::int64_t effective = caller_timeout > 0 ? std::min(caller_timeout, server_timeout)
                                                     : server_timeout;
    return client->request(method, params, effective);
  };

  server.registration =
      register_server_tools(registry, server.config, server.tools, server.registration, request);
  for (const auto& [remote_tool, reason] : server.registration.failed) {
    LOG_WARN("[mcp] server \"" << server_name << "\" tool \"" << remote_tool
                              << "\" not registered: " << reason);
  }
}

McpManager::StartReport McpManager::start(IToolRegistry& registry, const McpConfig& config,
                                         std::int64_t overall_deadline_ms) {
  StartReport report;
  const auto started = std::chrono::steady_clock::now();

  // 硬约束 13：没有 server ⇒ 零影响（不 spawn、不注册、不报错）。
  std::vector<std::unique_ptr<Server>> active;
  for (const auto& server_config : config.servers) {
    if (!server_config.enabled) continue;  // 关掉的连线程都不起
    auto server = std::make_unique<Server>();
    server->config = server_config;
    active.push_back(std::move(server));
  }
  if (active.empty()) {
    report.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    return report;
  }

  // **可重入**处理：同一注册表上二次 start() 必须先把上一轮的工具摘掉。
  // 不做这件事的后果不是 UAF（handler 持 shared_ptr），而是**上一轮的工具留在表里**
  // ⇒ 新一轮的同名工具会撞 already registered 而被判 conflict 跳过 ⇒ 表现为
  // 「server 就绪了但工具不见了」。critic S5 点名的缺口。
  std::vector<std::unique_ptr<Server>> previous;
  {
    std::lock_guard<std::mutex> lock(servers_mutex_);
    if (registry_ != &registry || servers_.empty()) previous.clear();
    else previous.swap(servers_);
    registry_ = &registry;
  }
  if (!previous.empty()) {
    for (auto& server : previous) {
      if (server->worker.joinable()) server->worker.join();
      for (const auto& [registered_name, remote_tool] : server->registration.remote_by_registered) {
        (void)remote_tool;
        if (!name_belongs_to_server(registered_name, server->config.name)) continue;
        if (registry.has_tool(registered_name)) registry.unregister_tool_function(registered_name);
      }
      if (server->client) server->client->close();
    }
  }
  // 全局**唯一**的绝对截止点（所有 server 共享，不是每 server 各一份）。
  const std::int64_t deadline = steady_now_ms() + floor_ms(overall_deadline_ms);
  const std::int64_t handshake_ms = 5000;

  for (auto& server : active) {
    Server* raw = server.get();
    // ⚠️ 按值捕获 `raw`（Server 在 vector 里稳定：元素是 unique_ptr，搬运的是指针）；
    //    并**不在 lambda 里引用栈上对象** ⇒ 没有 Wave 4.7 那类悬垂引用。
    server->worker = std::jthread([raw, deadline, handshake_ms]() {
      try {
        raw->ready = McpManager::fetch(*raw, deadline, handshake_ms);
      } catch (const std::exception& e) {
        raw->ready = false;
        raw->error = std::string("unexpected exception: ") + e.what();
        raw->client.reset();
      } catch (...) {
        raw->ready = false;
        raw->error = "unexpected exception while contacting server";
        raw->client.reset();
      }
      raw->mark_done();
    });
  }

  // 等「全部完成」或「全局 deadline 到点」，取先到者。
  while (remaining_ms(deadline) > 0) {
    bool all_done = true;
    for (const auto& server : active) {
      if (!server->is_done()) {
        all_done = false;
        break;
      }
    }
    if (all_done) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  // 注册：**只注册已完成且就绪的**。没赶上的先 join（其 I/O 已被全局额度约束 ⇒ 有界）。
  for (auto& server : active) {
    if (!server->is_done()) {
      if (server->worker.joinable()) server->worker.join();
    }
    if (!server->ready) {
      if (server->cut_by_budget) report.global_deadline_hit = true;
      report.failed.emplace_back(server->config.name,
                                server->error.empty() ? "server not usable" : server->error);
      continue;
    }
    claim(registry, *server);
    report.ready.push_back(server->config.name);
    report.tools_registered += server->registration.registered.size();
  }

  {
    std::lock_guard<std::mutex> lock(servers_mutex_);
    servers_ = std::move(active);
  }
  report.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now() - started);
  return report;
}

void McpManager::shutdown(IToolRegistry& registry) {
  std::vector<std::unique_ptr<Server>> owned;
  {
    std::lock_guard<std::mutex> lock(servers_mutex_);
    owned.swap(servers_);
    registry_ = nullptr;
  }
  for (auto& server : owned) {
    if (server->worker.joinable()) server->worker.join();
    // 注销自己注册过的名字（先 join ⇒ 不会再有人写注册表）。
    for (const auto& [registered_name, remote_tool] : server->registration.remote_by_registered) {
      (void)remote_tool;
      if (!name_belongs_to_server(registered_name, server->config.name)) continue;
      if (registry.has_tool(registered_name)) registry.unregister_tool_function(registered_name);
    }
    server->registration.registered.clear();
    server->registration.remote_by_registered.clear();
    if (server->client) server->client->close();
  }
}

std::vector<McpServerState> McpManager::states() const {
  std::lock_guard<std::mutex> lock(servers_mutex_);
  std::vector<McpServerState> out;
  out.reserve(servers_.size());
  for (const auto& server : servers_) out.push_back(snapshot_of(*server));
  return out;
}

bool McpManager::is_ready(const std::string& name) const {
  std::lock_guard<std::mutex> lock(servers_mutex_);
  for (const auto& server : servers_) {
    if (server->config.name == name) return server->ready && server->is_done();
  }
  return false;
}

std::expected<nlohmann::json, std::string> McpManager::request(const std::string& server_name,
                                                              const std::string& method,
                                                              const nlohmann::json& params,
                                                              std::int64_t timeout_ms) {
  std::lock_guard<std::mutex> lock(servers_mutex_);
  for (const auto& server : servers_) {
    if (server->config.name != server_name) continue;
    if (!server->ready || !server->client) {
      return std::unexpected("mcp server \"" + server_name + "\" is not ready");
    }
    const std::int64_t configured = server->config.timeout_ms;
    const std::int64_t effective =
        timeout_ms > 0 ? std::min(timeout_ms, configured) : configured;
    return server->client->request(method, params, effective);
  }
  return std::unexpected("no such mcp server: " + server_name);
}

std::vector<std::string> McpManager::take_pending_resync() {
  std::lock_guard<std::mutex> lock(pending_mutex_);
  std::vector<std::string> out;
  out.swap(pending_resync_);
  return out;
}

std::expected<McpRegistrationResult, std::string> McpManager::resync(IToolRegistry& registry,
                                                                   const std::string& name) {
  // ⚠️ 本方法**持 servers_mutex_ 期间发网络请求**（list_tools）：
  //   后果是把 `request()/states()/is_ready()/shutdown()` 挡到该 server 的 timeout 为止。
  //   已知代价，不是疏漏：工具 handler **不经这把锁**（它捕获 shared_ptr<McpClient> 直接调），
  //   所以常规工具调用不会被 resync 串行化；只有当宿主同时调 `McpManager::request()` 才会等锁。
  //   会话重置回调走**另一把** pending_mutex_ ⇒ 不会自死锁。
  std::lock_guard<std::mutex> lock(servers_mutex_);
  for (auto& server : servers_) {
    if (server->config.name != name) continue;
    if (!server->client) return std::unexpected("mcp server \"" + name + "\" has no client");
    auto tools = server->client->list_tools(server->config.timeout_ms);
    if (!tools.has_value()) return std::unexpected(tools.error());
    server->tools = std::move(*tools);
    server->ready = true;
    claim(registry, *server);  // register_server_tools 会注销本轮消失的名字
    return server->registration;
  }
  return std::unexpected("no such mcp server: " + name);
}

McpServerState McpManager::snapshot_of(const Server& server) {
  McpServerState state;
  state.config = server.config;
  state.ready = server.ready;
  state.error = server.error;
  state.tools = server.tools;
  state.registration = server.registration;
  return state;
}

}  // namespace mcp
}  // namespace agenticdsl
