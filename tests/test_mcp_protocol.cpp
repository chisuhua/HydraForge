// tests/test_mcp_protocol.cpp
// 功能描述：MCP 协议层守卫（Phase 4.1 T1.5）——握手顺序、版本协商、能力声明、
//          JSON-RPC id 匹配与通知跳过。全部走环回 fake，不 spawn 进程、不打网络。
// 覆盖的硬约束：1（版本）、2（能力为空）、11（协议级错误可读）、14（id 匹配 + 跳过通知）
// 作者：Phase 4.1 T1.5
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <memory>
#include <string>

#include "common/mcp/mcp_client.h"
#include "test_helpers/mcp_fake.h"

using namespace agenticdsl;
using namespace agenticdsl::test;
using mcp::McpClient;
using mcp::McpReceive;

namespace {

/// 建一个已接好线的 client：返回 client + 可观测的 fake handle。
/// fake 由 client 持有（unique_ptr 转移），handle 仅用于断言。
struct Wired {
  std::unique_ptr<McpClient> client;
  FakeMcpTransport* fake = nullptr;
};

Wired make_wired(McpClient::Options options = {}) {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  auto client = std::make_unique<McpClient>(
      to_transport(std::move(fake)), std::move(options));
  REQUIRE(client->open().has_value());
  return {std::move(client), handle};
}

/// initialize 响应里带指定协议的 client（用于版本协商用例）。
Wired make_wired_with_version(const std::string& version) {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  handle->protocol_version = version;
  auto client = std::make_unique<McpClient>(to_transport(std::move(fake)));
  REQUIRE(client->open().has_value());
  return {std::move(client), handle};
}

json rpc_error_response(json id, int code, const std::string& message) {
  json reply;
  reply["jsonrpc"] = "2.0";
  reply["id"] = std::move(id);
  reply["error"] = {{"code", code}, {"message", message}};
  return reply;
}

}  // namespace

TEST_CASE("MCP handshake sends initialize -> notifications/initialized -> tools/list",
          "[mcp][protocol][ac1][ac2]") {
  Wired w = make_wired();
  w.fake->set_tools({make_mcp_tool("echo")});

  auto info = w.client->handshake();
  REQUIRE(info.has_value());
  CHECK(info->protocol_version == mcp::kProtocolVersion);
  CHECK(info->name == "fake-server");
  CHECK(w.client->initialized());

  auto tools = w.client->list_tools(1000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo");

  // 顺序断言（不是集合断言）：tools/list **必须**在 initialized 通知之后。
  REQUIRE(w.fake->sent_methods.size() == 3);
  CHECK(w.fake->sent_methods[0] == "initialize");
  CHECK(w.fake->sent_methods[1] == "notifications/initialized");
  CHECK(w.fake->sent_methods[2] == "tools/list");
}

TEST_CASE("MCP handshake: notifications/initialized carries no id and is never awaited",
          "[mcp][protocol][ac14]") {
  Wired w = make_wired();
  auto info = w.client->handshake();
  REQUIRE(info.has_value());

  const json noted = w.fake->last_message_with_method("notifications/initialized");
  REQUIRE(noted.is_object());
  // 硬约束 14：通知**不得**带 id（带了 server 会回响应 ⇒ 那条响应吃掉下一条消息的位序）。
  CHECK_FALSE(noted.contains("id"));
  CHECK(noted.value("jsonrpc", "") == "2.0");

  // initialize 的请求 + 一次响应读取；通知**不**消耗 receive
  // ⇒ receive_calls 只应等于已发出的带 id 请求数。
  CHECK(w.fake->receive_calls == 1);
}

TEST_CASE("MCP unsupported protocol version -> readable failure, no tools/list",
          "[mcp][protocol][ac1]") {
  Wired w = make_wired_with_version("2024-11-05");

  auto info = w.client->handshake();
  REQUIRE_FALSE(info.has_value());
  // 可读：必须点名 server 回的版本 + 客户端支持的版本（只说「失败」无法诊断）。
  CHECK(info.error().find("2024-11-05") != std::string::npos);
  CHECK(info.error().find(mcp::kProtocolVersion) != std::string::npos);
  CHECK_FALSE(w.client->initialized());

  // **不发** tools/list；也不发 notifications/initialized（断开优先于继续）。
  CHECK(w.fake->sent_methods == std::vector<std::string>{"initialize"});

  // 握手没成 ⇒ list_tools 必须拒绝（不能绕过握手直接拉工具）。
  auto tools = w.client->list_tools(1000);
  REQUIRE_FALSE(tools.has_value());
  CHECK(w.fake->sent_methods.size() == 1);
}

TEST_CASE("MCP missing protocolVersion in response -> readable failure",
          "[mcp][protocol][ac1]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  // server 压根没回 protocolVersion ⇒ 视同不支持，不得当「版本相同」蒙过去。
  handle->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") == "initialize") {
      json reply;
      reply["jsonrpc"] = "2.0";
      reply["id"] = sent["id"];
      reply["result"] = {{"capabilities", json::object()}};
      return {reply};
    }
    return {};
  };
  auto client = std::make_unique<McpClient>(to_transport(std::move(fake)));
  REQUIRE(client->open().has_value());

  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("<missing>") != std::string::npos);
  CHECK(handle->sent_methods == std::vector<std::string>{"initialize"});
}

TEST_CASE("MCP client capabilities MUST be an empty object", "[mcp][protocol][ac2]") {
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  const json init = w.fake->last_message_with_method("initialize");
  REQUIRE(init.is_object());
  REQUIRE(init.contains("params"));
  const json& params = init["params"];
  CHECK(params.value("protocolVersion", "") == mcp::kProtocolVersion);

  // 硬约束 2：**空对象**，不是省略、不是 null。
  REQUIRE(params.contains("capabilities"));
  CHECK(params["capabilities"].is_object());
  CHECK(params["capabilities"].empty());

  // clientInfo 是规范要求的字段（server 用它做日志/诊断）。
  REQUIRE(params.contains("clientInfo"));
  CHECK(params["clientInfo"].value("name", "") == "hydraforge");
  CHECK_FALSE(params["clientInfo"].value("version", "").empty());
}

TEST_CASE("MCP response matched by id; notifications and server->client requests are skipped",
          "[mcp][protocol][ac14]") {
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  // 先发一个 tools/list，然后在**目标响应之前**塞入：
  //   ① 一条 notification（无 id 的 method）
  //   ② 一条 server→client request（有 id + method）
  //   ③ 一条属于别的 id 的响应
  // 期望：三者都被跳过，最终拿到**本请求**的响应。
  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    const json id = sent["id"];
    std::vector<json> before;
    json note;
    note["jsonrpc"] = "2.0";
    note["method"] = "notifications/message";  // 无 id ⇒ 日志通知
    before.push_back(note);
    json server_request;
    server_request["jsonrpc"] = "2.0";
    server_request["id"] = "srv-1";  // server→client request
    server_request["method"] = "sampling/createMessage";
    before.push_back(server_request);
    before.push_back(make_response("other", {{"unrelated", true}}));  // 别的 id 的响应
    json mine;
    mine["jsonrpc"] = "2.0";
    mine["id"] = id;
    mine["result"] = {{"tools", json::array({make_mcp_tool("echo")})}};
    before.push_back(mine);
    return before;
  };

  auto tools = w.client->list_tools(1000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo");

  // 那条「别的 id」的响应必须被缓存（丢了 ⇒ 等它的请求会永远挂住），
  // 而不是被当成本请求的响应错配掉。
  auto again = w.client->request("tools/list", json::object(), 1000);
  REQUIRE(again.has_value());
  // 拿到的必须是 tools 列表本身（decoy / notification / server request 都不能顶替它）。
  REQUIRE(again->contains("tools"));
  CHECK((*again)["tools"].size() == 1);
  CHECK((*again)["tools"][0].value("name", "") == "echo");
  CHECK_FALSE(again->contains("decoy"));
}

TEST_CASE("MCP string response id does not collide with numeric id", "[mcp][protocol][ac14]") {
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  // 客户端自己用数字 id；若匹配键不做类型区分，server 回的**字符串** id
  // 会被当成数字 id 的响应 ⇒ 错配。这里让干扰响应的字符串 id **等于**本请求的数字 id，
  // 这样「键带类型前缀」与「不带」两种实现会产生不同结果（探针 P6 依赖这一点）。
  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    const json id = sent["id"];
    const std::string numeric_text = id.dump();  // 例 "2"
    std::vector<json> before;
    before.push_back(make_response(json(numeric_text), {{"decoy", true}}));  // 字符串 "2"
    json mine;
    mine["jsonrpc"] = "2.0";
    mine["id"] = id;  // 数字 2
    mine["result"] = {{"tools", json::array({make_mcp_tool("real")})}};
    before.push_back(mine);
    return before;
  };

  auto tools = w.client->list_tools(1000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "real");  // 取到的是**本请求**的响应，不是 decoy
}

TEST_CASE("MCP server->client request reusing our numeric id must not be taken as our response",
          "[mcp][protocol][ac14]") {
  // 这条用例是让「跳过 server→client request」成为**承重**守卫的唯一场景：
  // server 发的 request 复用了与我们某个在途请求**同号**的 id。若不按 `method` 先过滤，
  // 它会被当成响应返回 ⇒ request() 找不到 result/error ⇒ 一次本应成功的调用变成假失败。
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    json server_request;  // **有 id**（是 request，不是 notification）
    server_request["jsonrpc"] = "2.0";
    server_request["id"] = sent["id"];  // 复用我们的 id
    server_request["method"] = "roots/list";
    json mine;
    mine["jsonrpc"] = "2.0";
    mine["id"] = sent["id"];
    mine["result"] = {{"tools", json::array({make_mcp_tool("echo")})}};
    return {server_request, mine};
  };

  auto tools = w.client->list_tools(1000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "echo");
}

TEST_CASE("MCP JSON-RPC error surfaces a readable reason (protocol-level)",
          "[mcp][protocol][ac11]") {
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    return {rpc_error_response(sent["id"], -32601, "method not found")};
  };

  auto tools = w.client->list_tools(1000);
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("-32601") != std::string::npos);
  CHECK(tools.error().find("method not found") != std::string::npos);
}

TEST_CASE("MCP request with no response body -> readable failure (not a silent success)",
          "[mcp][protocol][ac14]") {
  Wired w = make_wired();
  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    return {};  // server 对带 id 的请求**没有**回任何消息
  };
  fake->set_no_response(McpReceive::kEmpty);

  // 没握手过 ⇒ 先拒（顺序守卫）。
  auto tools = w.client->list_tools(1000);
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("handshake") != std::string::npos);

  // 握手成功后同样：带 id 的请求拿到「无响应体」⇒ 可读失败。
  auto ok_client_fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* ok_fake = ok_client_fake.get();
  auto client = std::make_unique<McpClient>(to_transport(std::move(ok_client_fake)));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  ok_fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "ping") return {};
    return {};
  };
  ok_fake->set_no_response(McpReceive::kEmpty);
  auto ping = client->request("ping", json::object(), 200);
  REQUIRE_FALSE(ping.has_value());
  CHECK(ping.error().find("no response body") != std::string::npos);
}

TEST_CASE("MCP closed transport -> readable failure naming the close", "[mcp][protocol][ac14]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  FakeMcpTransport* handle = fake.get();
  auto client = std::make_unique<McpClient>(to_transport(std::move(fake)));
  REQUIRE(client->open().has_value());

  handle->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "initialize") return {};
    return {};  // 什么都不回
  };
  handle->set_no_response(McpReceive::kClosed);

  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("closed") != std::string::npos);
}

TEST_CASE("MCP transport open failure is reported without throwing", "[mcp][protocol]") {
  auto fake = std::make_unique<FakeMcpTransport>();
  fake->open_ok = false;
  McpClient client(to_transport(std::move(fake)));

  auto opened = client.open();
  REQUIRE_FALSE(opened.has_value());
  CHECK(opened.error().find("open refused") != std::string::npos);

  // 没开成 ⇒ 任何请求都应可读失败，而不是崩或阻塞。
  auto req = client.request("tools/list", json::object(), 100);
  REQUIRE_FALSE(req.has_value());
}

TEST_CASE("MCP tools/list result shape violations are readable failures", "[mcp][protocol]") {
  Wired w = make_wired();
  REQUIRE(w.client->handshake().has_value());

  auto fake = w.fake;
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    return {make_response(sent["id"], {{"tools", json::object()}})};  // tools 不是数组
  };
  auto tools = w.client->list_tools(1000);
  REQUIRE_FALSE(tools.has_value());
  CHECK(tools.error().find("'tools' array") != std::string::npos);

  // 无 name 的条目跳过（无法注册/调用），不判整个列表失败。
  fake->hook = [](const json& sent) -> std::vector<json> {
    if (sent.value("method", "") != "tools/list") return {};
    json unnamed;
    unnamed["description"] = "no name";
    return {make_response(sent["id"],
                          {{"tools", json::array({unnamed, make_mcp_tool("kept")})}})};
  };
  auto kept = w.client->list_tools(1000);
  REQUIRE(kept.has_value());
  REQUIRE(kept->size() == 1);
  CHECK((*kept)[0].name == "kept");
}
