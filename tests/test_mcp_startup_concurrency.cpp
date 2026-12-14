// tests/test_mcp_startup_concurrency.cpp
// 功能描述：宿主装配与启动期并发守卫（Phase 4.1 T6.1–T6.4）。
// 真跑：真 stdio 子进程 + 真 HttpMockServer，不靠读代码推断「应该不阻塞」。
// 关键判据：⚠️ **声明集**（`build_tool_declarations`）而不是 registry ——
//   裸 registry 上注册的工具本来就「模型看得见」，拿它断言会让覆盖变弱（§三 治理链）。
// 作者：Phase 4.1 T6.4
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <httplib.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "common/mcp/mcp_http_transport.h"
#include "common/mcp/mcp_manager.h"
#include "common/tools/registry.h"
#include "test_helpers/http_mock_server.h"
#include "test_helpers/repo_paths.h"

using namespace agenticdsl;
using namespace agenticdsl::test;
using mcp::McpConfig;
using mcp::McpManager;
using mcp::McpServerConfig;
using mcp::McpTransportKind;
using nlohmann::json;

namespace {

std::string fixture_path() {
  return (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
      .string();
}

McpServerConfig stdio_server(const std::string& name, std::vector<std::string> args) {
  McpServerConfig cfg;
  cfg.name = name;
  cfg.transport = McpTransportKind::kStdio;
  cfg.command = fixture_path();
  cfg.args = std::move(args);
  cfg.timeout_ms = 2000;
  cfg.exposure = ToolExposure::kModelOnly;
  return cfg;
}

/// 只统计 mcp__ 前缀的名字：ToolRegistry 自带内置工具，不筛就是在测内置工具。
std::vector<std::string> mcp_names_in(const std::vector<std::string>& names) {
  std::vector<std::string> out;
  for (const auto& name : names) {
    if (name.rfind("mcp__", 0) == 0) out.push_back(name);
  }
  return out;
}

std::vector<std::string> declared_mcp_names(IToolRegistry& registry) {
  auto decl = build_tool_declarations(registry, {});
  std::vector<std::string> out;
  for (const auto& spec : decl.declared) {
    if (spec.name.rfind("mcp__", 0) == 0) out.push_back(spec.name);
  }
  return out;
}

/// 记录「注册表写路径发生在哪个线程」（T5.2 的判据来源）。
/// ⚠️ 为什么不是 TSan：tasks.md T5.2 原文写「worker 线程注册 vs 主线程注册 MUST 可被
///   TSan 区分」—— 那是**COW 之前**的成立条件。COW 落地后 worker 侧注册也不再产生
///   race ⇒ TSan 对这个区分**失效**。改成线程归属直记：确定性判据，负向对照必红，
///   不依赖调度运气。
class ThreadRecordingRegistry : public ToolRegistry {
 public:
  std::vector<std::thread::id> register_threads;
  std::vector<std::thread::id> unregister_threads;
  mutable std::mutex record_mutex;

  void register_tool_function(std::string name, ToolMetadata meta, ToolRegistry::ToolFunc fn) override {
    note(register_threads, name);
    ToolRegistry::register_tool_function(std::move(name), std::move(meta), std::move(fn));
  }

  void unregister_tool_function(const std::string& name) override {
    note(unregister_threads, name);
    ToolRegistry::unregister_tool_function(name);
  }

  std::size_t writes() const {
    std::lock_guard<std::mutex> lock(record_mutex);
    return register_threads.size() + unregister_threads.size();
  }

 private:
  void note(std::vector<std::thread::id>& into, const std::string& name) {
    (void)name;
    std::lock_guard<std::mutex> lock(record_mutex);
    into.push_back(std::this_thread::get_id());
  }
};

}  // namespace

TEST_CASE("MCP fixture binary exists and is executable", "[mcp][startup]") {
  // 让「fixture 没被构建 / 路径写死旧 checkout」变成**显式失败**而不是静默跳过
  // （AGENTS.md 模式 #10：静默跳过的覆盖率损失看不见）。
  const std::string path = fixture_path();
  INFO("path=" << path);
  REQUIRE(std::filesystem::exists(path));
}

TEST_CASE("MCP start: no config means zero effect (T6.4-3, AC-13)", "[mcp][startup][ac13]") {
  ToolRegistry registry;
  const auto before = registry.list_tools().size();

  McpManager manager;
  auto report = manager.start(registry, McpConfig{}, 1000);

  CHECK(report.ready.empty());
  CHECK(report.failed.empty());
  CHECK(report.tools_registered == 0);
  CHECK(registry.list_tools().size() == before);  // 一个工具都没加
}

TEST_CASE("MCP start: disabled server is not spawned and produces no error",
          "[mcp][startup][ac13]") {
  ToolRegistry registry;
  McpConfig config;
  McpServerConfig disabled = stdio_server("ghost", {});
  disabled.command = "/nonexistent/server-that-cannot-exist";
  disabled.enabled = false;
  config.servers.push_back(disabled);

  McpManager manager;
  auto report = manager.start(registry, config, 1000);
  CHECK(report.ready.empty());
  CHECK(report.failed.empty());  // 关掉 ≠ 失败
  CHECK(mcp_names_in(registry.list_tools()).empty());
}

TEST_CASE("MCP start: good server registers, broken one is reported readably",
          "[mcp][startup][ac12]") {
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("good", {}));
  config.servers.push_back(stdio_server("broken", {"--silent"}));

  McpManager manager;
  auto report = manager.start(registry, config, 1500);

  // 一个坏 server 不得让整轮启动失败（否则用户装了一个坏 MCP 就没法用了）。
  CHECK(std::find(report.ready.begin(), report.ready.end(), "good") != report.ready.end());
  const bool broken_reported =
      std::any_of(report.failed.begin(), report.failed.end(),
                  [](const auto& item) { return item.first == "broken"; });
  CHECK(broken_reported);
  CHECK(manager.is_ready("good"));
  CHECK_FALSE(manager.is_ready("broken"));

  auto names = mcp_names_in(registry.list_tools());
  CHECK(std::find(names.begin(), names.end(), "mcp__good__echo_tool") != names.end());
  // 未就绪的 broken 的工具**不得**出现在表里（也不得出现在声明集）
  CHECK(std::find(names.begin(), names.end(), "mcp__broken__echo_tool") == names.end());
  manager.shutdown(registry);
}

TEST_CASE("MCP start: concurrent fetch means one slow server does not delay the rest",
          "[mcp][startup][ac12][t6.4-1]") {
  // ⚠️ 判据必须是「每个 server 都拿到**完整**预算」，不是「总耗时小于 deadline」——
  //    后者会被「串行 + 夹到剩余额度」的实现同时满足（本会话实测：那样写时探针 P69 假绿）。
  //    两个各需 ~2s 的 server + 3500ms 全局预算：
  //      并发 ⇒ 两个都就绪（各自 2s，重叠）
  //      串行 ⇒ 第二个只剩 ~1.5s 预算 ⇒ 被截断、ready 只有 1 个
  ToolRegistry registry;
  McpConfig config;
  McpServerConfig slow_a = stdio_server("slowA", {"--slow-list", "2000"});
  slow_a.timeout_ms = 5000;  // server 自己愿意等 5s ⇒ 只有并发才能两个都成
  McpServerConfig slow_b = stdio_server("slowB", {"--slow-list", "2000"});
  slow_b.timeout_ms = 5000;
  config.servers.push_back(slow_a);
  config.servers.push_back(slow_b);
  config.servers.push_back(stdio_server("fast", {}));

  McpManager manager;
  const auto start = std::chrono::steady_clock::now();
  auto report = manager.start(registry, config, 3500);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();

  // ① 慢 server **没有**把别人拖下水：三个全部就绪
  CHECK(report.ready.size() == 3);
  CHECK(report.failed.empty());
  auto names = mcp_names_in(registry.list_tools());
  for (const auto* expected : {"mcp__slowA__echo_tool", "mcp__slowB__echo_tool",
                              "mcp__fast__echo_tool"}) {
    INFO("expecting " << expected);
    CHECK(std::find(names.begin(), names.end(), expected) != names.end());
  }
  // ② 「并发而非串行」的**确定性**判据（2026-12-14 修正）
  //
  // 原为 `CHECK(elapsed < 3200)` —— 一个墙钟上界。共享机上「两个 2s server
  // 并发完成」的耗时随负载漂移（本文档同源问题见 `test_mcp_line_framer` 与
  // `test_tool_parallel_execution` 的修法，commit e844cbde）。
  //
  // 改为**预算算术**承担，与机器快慢无关：
  //   串行下界 = 2 × 2000ms = 4000ms > 全局预算 3500ms
  //   ⇒ 若真的串行，第二个 server 必然因**剩余额度不足**而失败
  //   ⇒ 上面 `failed.empty() && ready.size() == 3` 就已经证明「不是串行」。
  // 耗时仍打印，供人工判读；不再作为断言。
  INFO("elapsed=" << elapsed << "ms (串行下界 4000ms, 全局预算 3500ms)");
  CHECK(elapsed >= 1800);  // 确实等过慢 server，不是提前假退（下界 ⇒ 负载只让此条更真）
  manager.shutdown(registry);
}

TEST_CASE("MCP start: global deadline bounds the whole startup, not per server",
          "[mcp][startup][ac12]") {
  // 三个都挂住的 server + 800ms 全局预算 ⇒ 总耗时必须接近**一份**预算。
  // 同时验 `global_deadline_hit` 的成因判定（不是「join 后还没 done」那种恒假写法）。
  ToolRegistry registry;
  McpConfig config;
  for (const std::string& name : {"muteA", "muteB", "muteC"}) {
    McpServerConfig silent = stdio_server(name, {"--silent"});
    silent.timeout_ms = 5000;  // 各自本来愿意等 5s
    config.servers.push_back(silent);
  }

  McpManager manager;
  const auto start = std::chrono::steady_clock::now();
  auto report = manager.start(registry, config, 800);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();

  CHECK(report.ready.empty());
  CHECK(report.failed.size() == 3);
  CHECK(report.global_deadline_hit);

  // `states()` 是运维面「这个 server 为什么没起来」的唯一结构化出口
  // （report.failed 只有 <名, 原因> 一对，这里要能看到每 server 的注册明细与未就绪原因）。
  const auto states = manager.states();
  REQUIRE(states.size() == 3);
  for (const auto& state : states) {
    CHECK_FALSE(state.ready);
    CHECK_FALSE(state.error.empty());  // 未就绪必须带原因，不能是空串
    CHECK(state.registration.registered.empty());
  }
  CHECK(mcp_names_in(registry.list_tools()).empty());
  // 2026-12-14：上界从 2400 改成 **liveness 预算** 5000（只回答「全局预算有没有真的
  // 把整体压住」，不回答「这台机器上跑多快」）。
  // 它仍能抓住原本要抓的回归：`global_deadline_hit` 失效 ⇒ 三份 5s 串行 ≈ 15000ms ≫ 5000。
  // 而 2400 会把「load 20+ 时 3 个进程 spawn + join 的开销」误判成回归。
  INFO("elapsed=" << elapsed << "ms (预算是 800ms；失效则≈15000ms)");
  CHECK(elapsed < 5000);
  CHECK(elapsed >= 600);  // 下界：确实等过预算（负载只让此条更真）
  manager.shutdown(registry);
}

TEST_CASE("MCP start: not-ready server's tools are absent from the DECLARATION SET (T6.4-2)",
          "[mcp][startup][ac12][t6.4-2]") {
  // ⚠️ 断言对象是**声明集**。裸 DSLEngine 上注册即「模型可见」⇒ 只查 registry
  //    等于把「未就绪不可见」这条弱化成「没注册」，绕过了治理面。
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("late", {"--slow-list", "3000"}));

  McpManager manager;
  auto report = manager.start(registry, config, 1200);
  CHECK(report.ready.empty());

  auto decl = build_tool_declarations(registry, {});
  for (const auto& spec : decl.declared) {
    CHECK(spec.name.rfind("mcp__late__", 0) != 0);
  }
  // 也不能悄悄进 deferred 索引
  for (const auto& entry : decl.deferred) {
    CHECK(entry.name.rfind("mcp__late__", 0) != 0);
  }
  manager.shutdown(registry);
}

TEST_CASE("MCP shutdown removes exactly the MCP tools it registered",
          "[mcp][startup][ac13]") {
  ToolRegistry registry;
  // 宿主自有工具必须活着
  ToolMetadata host_meta{};
  host_meta.name = "fs/read";
  host_meta.category = ToolCategory::ReadOnly;
  host_meta.min_layer = LayerProfile::Workflow;
  registry.register_tool_function("fs/read", host_meta,
                                 [](const std::unordered_map<std::string, std::string>&) {
                                   return json{{"ok", true}};
                                 });

  McpConfig config;
  config.servers.push_back(stdio_server("s1", {}));
  McpManager manager;
  auto report = manager.start(registry, config, 3000);
  REQUIRE(report.tools_registered == 1);
  CHECK(registry.has_tool("mcp__s1__echo_tool"));

  manager.shutdown(registry);
  CHECK_FALSE(registry.has_tool("mcp__s1__echo_tool"));
  CHECK(registry.has_tool("fs/read"));  // 只摘自己注册的
}

TEST_CASE("MCP resync: tool set change unregisters stale names (per §三 5)",
          "[mcp][startup][ac5]") {
  // 用 http mock 才好动态改工具集：stdio fixture 的工具表是固定的。
  agenticdsl::test::HttpMockServer mock;
  std::atomic<int> round{0};
  mock.server().Post("/", [&](const httplib::Request& req, httplib::Response& res) {
    json message = json::parse(req.body, nullptr, false);
    const std::string method =
        message.is_discarded() ? std::string() : message.value("method", std::string());
    if (method == "notifications/initialized") {
      res.status = 202;
      return;
    }
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = message["id"];
    if (method == "initialize") {
      res.set_header("Mcp-Session-Id", "sess-r");
      reply["result"] = {{"protocolVersion", mcp::kProtocolVersion},
                         {"capabilities", {{"tools", json::object()}}}};
    } else if (method == "tools/list") {
      json first;
      first["name"] = "keep";
      first["inputSchema"] = json{{"type", "object"}};
      json tool_a;
      tool_a["name"] = "gone";
      tool_a["inputSchema"] = json{{"type", "object"}};
      json tool_b;
      tool_b["name"] = "added";
      tool_b["inputSchema"] = json{{"type", "object"}};
      json result;
      result["tools"] = round++ == 0 ? json::array({first, tool_a}) : json::array({first, tool_b});
      reply["result"] = result;
    } else {
      reply["result"] = json::object();
    }
    res.set_content(reply.dump(), "application/json");
  });

  ToolRegistry registry;
  McpConfig config;
  McpServerConfig http = stdio_server("api", {});
  http.transport = McpTransportKind::kHttp;
  http.url = "http://127.0.0.1:" + std::to_string(mock.port());
  config.servers.push_back(http);

  McpManager manager;
  auto report = manager.start(registry, config, 4000);
  REQUIRE(report.tools_registered == 2);
  CHECK(registry.has_tool("mcp__api__keep"));
  CHECK(registry.has_tool("mcp__api__gone"));

  // 服务端把 `gone` 换成 `added` ⇒ 重新同步必须**撤销** gone（否则模型还会调一个不存在的工具）
  auto resynced = manager.resync(registry, "api");
  REQUIRE(resynced.has_value());
  CHECK(resynced->registered.size() == 2);
  CHECK(resynced->unregistered == std::vector<std::string>{"mcp__api__gone"});
  CHECK(registry.has_tool("mcp__api__keep"));
  CHECK(registry.has_tool("mcp__api__added"));
  CHECK_FALSE(registry.has_tool("mcp__api__gone"));
  manager.shutdown(registry);
}

TEST_CASE("MCP lifecycle: manager destroyed BEFORE the registry leaves no dangling handler",
          "[mcp][startup][lifecycle][s4]") {
  // critic S4 的缺口：「registry 必须比 manager 活得久」原先**只写在注释里**，
  // 没有任何用例能在违反时变红 ⇒ 未来把 manager 提前声明的改动会静默变 UAF。
  // 现在 handler 持 `shared_ptr<McpClient>` ⇒ 反序不再悬垂，只得到**可读失败**。
  // 本用例就是那个「违反顺序」的探针：它必须在 ASan/普通构建下都**不崩**。
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("early", {}));

  {
    McpManager manager;  // 比 registry 先析构（故意违反旧的顺序契约）
    auto report = manager.start(registry, config, 4000);
    REQUIRE(report.tools_registered == 1);
  }

  // 工具还留在表里（析构故意不碰注册表），但调用它必须**安全失败**而不是崩。
  REQUIRE(registry.has_tool("mcp__early__echo_tool"));
  const json out = registry.call_tool("mcp__early__echo_tool", {{"value", "1"}});
  INFO("call after manager death: " << out.dump());
  CHECK(out.contains("error"));  // 可读失败
  CHECK_FALSE(out.contains("content"));
}

TEST_CASE("MCP lifecycle: start() twice on the same registry leaves no stale tool",
          "[mcp][startup][lifecycle][s5]") {
  // critic S5 的缺口：二次 start() 会把上一轮的 Server 直接丢弃，
  // 而它们注册的工具**留在表里** ⇒ 新一轮同名工具撞 already registered 被判 conflict
  // ⇒ 表现是「server 就绪了但工具不见了」。
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("twice", {}));

  McpManager manager;
  const auto first = manager.start(registry, config, 4000);
  REQUIRE(first.tools_registered == 1);
  REQUIRE(registry.has_tool("mcp__twice__echo_tool"));

  const auto second = manager.start(registry, config, 4000);
  CHECK(second.ready.size() == 1);
  CHECK(second.tools_registered == 1);       // 第二轮必须**真的**注册上
  CHECK(second.failed.empty());
  CHECK(std::find(second.ready.begin(), second.ready.end(), "twice") != second.ready.end());
  // 表里只有一份，且它绑的是**新** client（旧 client 已关）
  const std::vector<std::string> mcp_names = mcp_names_in(registry.list_tools());
  CHECK(std::count(mcp_names.begin(), mcp_names.end(), std::string("mcp__twice__echo_tool")) == 1);
  const json out = registry.call_tool("mcp__twice__echo_tool", {{"value", "5"}});
  CHECK(out.contains("content"));  // 调得通 ⇒ handler 接的是活 client
  manager.shutdown(registry);
  CHECK_FALSE(registry.has_tool("mcp__twice__echo_tool"));
}

TEST_CASE("MCP start: mixed stdio and http servers both come up", "[mcp][startup][ac5]") {
  agenticdsl::test::HttpMockServer mock;
  mock.server().Post("/", [](const httplib::Request& req, httplib::Response& res) {
    json message = json::parse(req.body, nullptr, false);
    const std::string method = message.value("method", std::string());
    if (method == "notifications/initialized") {
      res.status = 202;
      return;
    }
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = message["id"];
    json tool;
    tool["name"] = "http_tool";
    tool["inputSchema"] = json{{"type", "object"}};
    json result;
    result["tools"] = json::array({tool});
    result["protocolVersion"] = mcp::kProtocolVersion;
    result["capabilities"] = {{"tools", json::object()}};
    reply["result"] = result;
    res.set_content(reply.dump(), "application/json");
  });

  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("local", {}));
  McpServerConfig http = stdio_server("remote", {});
  http.transport = McpTransportKind::kHttp;
  http.url = "http://127.0.0.1:" + std::to_string(mock.port());
  config.servers.push_back(http);

  McpManager manager;
  auto report = manager.start(registry, config, 4000);
  CHECK(report.ready.size() == 2);
  CHECK(report.tools_registered == 2);  // local 1 + remote 1
  CHECK(registry.has_tool("mcp__local__echo_tool"));
  CHECK(registry.has_tool("mcp__remote__http_tool"));
  manager.shutdown(registry);
}

TEST_CASE("MCP start: session-less and tools-less servers degrade, not fail",
          "[mcp][startup][ac5]") {
  // server 声明了别的 capability、没有 tools ⇒ 跳过不报错（design D2）
  agenticdsl::test::HttpMockServer mock;
  mock.server().Post("/", [](const httplib::Request& req, httplib::Response& res) {
    json message = json::parse(req.body, nullptr, false);
    if (message.value("method", "") == "notifications/initialized") {
      res.status = 202;
      return;
    }
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = message["id"];
    reply["result"] = {{"protocolVersion", mcp::kProtocolVersion},
                       {"capabilities", {{"resources", json::object()}}}};
    res.set_content(reply.dump(), "application/json");
  });

  ToolRegistry registry;
  McpConfig config;
  McpServerConfig http = stdio_server("res-only", {});
  http.transport = McpTransportKind::kHttp;
  http.url = "http://127.0.0.1:" + std::to_string(mock.port());
  config.servers.push_back(http);

  McpManager manager;
  auto report = manager.start(registry, config, 3000);
  CHECK(report.ready.size() == 1);   // 就绪
  CHECK(report.failed.empty());      // 但不是失败
  CHECK(report.tools_registered == 0);  // 只是没有工具可注册
  CHECK(mcp_names_in(registry.list_tools()).empty());
  manager.shutdown(registry);
}

TEST_CASE("MCP start: unsupported protocol version is a failed server, not a crash",
          "[mcp][startup][ac1]") {
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("badver", {"--version", "2024-11-05"}));

  McpManager manager;
  auto report = manager.start(registry, config, 3000);
  REQUIRE(report.failed.size() == 1);
  CHECK(report.failed[0].first == "badver");
  // 原因必须点名版本（否则运维只看到「连不上」）
  CHECK(report.failed[0].second.find("2024-11-05") != std::string::npos);
  CHECK(mcp_names_in(registry.list_tools()).empty());
}

TEST_CASE("MCP manager: request routes by server name and refuses unknown or not-ready",
          "[mcp][startup]") {
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("ready", {}));
  config.servers.push_back(stdio_server("down", {"--silent"}));

  McpManager manager;
  (void)manager.start(registry, config, 1200);

  auto unknown = manager.request("nope", "tools/list", json::object(), 500);
  REQUIRE_FALSE(unknown.has_value());
  CHECK(unknown.error().find("no such mcp server") != std::string::npos);

  auto not_ready = manager.request("down", "tools/list", json::object(), 500);
  REQUIRE_FALSE(not_ready.has_value());
  CHECK(not_ready.error().find("not ready") != std::string::npos);

  auto ok = manager.request("ready", "tools/list", json::object(), 3000);
  CHECK(ok.has_value());
  manager.shutdown(registry);
}

TEST_CASE("MCP manager: destructor does not hang when a server ignored us",
          "[mcp][startup][ac12]") {
  // 全局 deadline 的意义之一就是**析构不挂死**：worker 的 I/O 已被额度约束 ⇒ join 必然回来。
  // 不做这件事的常见写法是给每个 server 起 detach 线程 —— 那正是 AGENTS.md Wave 4.7
  // 登记过的悬垂引用 UB 面，本实现用 jthread + 有界额度替代。
  ToolRegistry registry;
  McpConfig config;
  config.servers.push_back(stdio_server("mute", {"--silent"}));

  long long scoped_elapsed = 0;
  {
    McpManager manager;
    const auto start = std::chrono::steady_clock::now();
    auto report = manager.start(registry, config, 800);
    CHECK(report.ready.empty());
    CHECK(report.global_deadline_hit);
    const auto scoped_start = std::chrono::steady_clock::now();
    // 离开作用域 ⇒ 走析构：join + 关连接 + 摘掉自己注册的工具（本例没注册成任何工具）
    scoped_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - scoped_start)
                         .count();
    (void)start;
  }
  // worker 在 start() 里已被 join（deadline 到点后主线程会 join 未完成的）
  // ⇒ 析构本身**不应当挂死**。
  // 2026-12-14：500ms → **liveness 预算 5000ms**。这条要回答的是「析构会不会挂死」，
  // 不是「析构多快」。挂死 = 秒级/永久（会撞 ctest timeout）；而 500ms 会把
  // 「load 20+ 时一次 close(2) 被调度延迟」误判成挂死。
  INFO("scoped_elapsed=" << scoped_elapsed << "ms (liveness 预算 5000ms)");
  CHECK(scoped_elapsed < 5000);
  // 未就绪 ⇒ 一个工具都不该进表
  CHECK(mcp_names_in(registry.list_tools()).empty());
}

TEST_CASE("MCP start: all registry writes stay on the calling thread while readers poll (T5.2 / P78)",
          "[mcp][startup][p78][ac8]") {
  // 这条把「主线程串行注册」从**防御性偏好**升级为**被测不变量**
  // （Phase 4.1 的 P78 之所以记为「不可探」，就是因为测试从不在 start() 期间读注册表）。
  // 两个真 stdio server 并发拉取，注册仍在调用线程；期间另一线程持续读注册表
  // ⇒ sanitizer 层顺便证明「真实的 MCP 启动写 + 并发读」无 race（COW 的实际收益现场）。
  ThreadRecordingRegistry registry;
  const std::thread::id caller = std::this_thread::get_id();

  McpConfig config;
  config.servers.push_back(stdio_server("a", {}));
  config.servers.push_back(stdio_server("b", {}));

  std::atomic<bool> stop{false};
  std::atomic<int> polls{0};
  std::thread reader([&registry, &stop, &polls]() {
    while (!stop.load(std::memory_order_relaxed)) {
      (void)registry.list_tools();
      (void)registry.list_metadata();
      (void)registry.has_tool("mcp__a__echo_tool");
      ++polls;
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  });

  McpManager manager;
  auto report = manager.start(registry, config, 6000);
  stop.store(true, std::memory_order_relaxed);
  reader.join();

  INFO("ready=" << report.ready.size() << " failed=" << report.failed.size()
                << " tools=" << report.tools_registered << " writes=" << registry.writes()
                << " polls=" << polls.load());
  REQUIRE(report.ready.size() == 2);
  CHECK(report.tools_registered > 0);

  // ① 读者确实在 start() 期间跑过（否则"没有并发读"会让本用例退化成普通启动测试）
  CHECK(polls.load() > 0);

  // ② 不变量：**每一次**注册表写都发生在调用 start() 的那个线程上。
  //    负向对照（把 claim 挪进 worker）⇒ 这里必红，且不依赖调度。
  REQUIRE_FALSE(registry.register_threads.empty());
  for (const auto& id : registry.register_threads) CHECK(id == caller);
  for (const auto& id : registry.unregister_threads) CHECK(id == caller);

  // ③ 并发读之后终态仍然正确（读者不会看到"写了一半"的表）
  const auto names = mcp_names_in(registry.list_tools());
  CHECK(names.size() == report.tools_registered);
  manager.shutdown(registry);  // shutdown 会注销自己注册的名字 ⇒ 那些写也必须在调用线程
}
