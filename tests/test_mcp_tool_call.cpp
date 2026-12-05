// tests/test_mcp_tool_call.cpp
// 功能描述：MCP 调用往返与错误分层守卫（Phase 4.1 T5.1–T5.4）。
// T5.4①（整数到 server 端仍是整数）额外走**真 stdio 子进程**：
//   `restore_arguments` 的输出不是「我以为发出去了」，而是子进程**回显的字节**。
//   这条是硬约束 9 的唯一强证据 —— 只看注入 lambda 捕获的 params 会漏掉序列化环节。
// 作者：Phase 4.1 T5.4
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_registry.h"
#include "common/mcp/mcp_stdio_transport.h"
#include "common/tools/registry.h"
#include "test_helpers/mcp_fake.h"
#include "test_helpers/repo_paths.h"

using namespace agenticdsl;
using namespace agenticdsl::test;
using mcp::McpClient;
using mcp::McpServerConfig;
using mcp::McpTransportKind;
using nlohmann::json;

namespace {

McpServerConfig probe_config() {
  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.transport = McpTransportKind::kStdio;
  cfg.command = "true";
  cfg.timeout_ms = 2000;
  cfg.exposure = ToolExposure::kModelOnly;
  return cfg;
}

/// 记录 client 实际发出的 params（不 spawn，走环回 fake）。
struct Captured {
  std::string method;
  json params;
  std::int64_t timeout_ms = 0;
};

mcp::McpRequestFn capturing(Captured& cap, json reply, std::string error = {}) {
  return [&cap, reply, error](const std::string& method, const json& params,
                             std::int64_t timeout_ms) -> std::expected<json, std::string> {
    cap.method = method;
    cap.params = params;
    cap.timeout_ms = timeout_ms;
    if (!error.empty()) return std::unexpected(error);
    return reply;
  };
}

mcp::McpToolDef simple_tool(const std::string& name = "run") {
  mcp::McpToolDef def;
  def.name = name;
  def.description = "run it";
  def.input_schema = json{{"type", "object"}};
  return def;
}

/// 注册一个工具并返回它的宿主调用结果。
json call_via_registry(ToolRegistry& registry, const std::string& registered,
                       const std::unordered_map<std::string, std::string>& args) {
  return registry.call_tool(registered, args);
}

}  // namespace

// ===== T5.1 参数还原 =====

TEST_CASE("MCP args: integers and booleans are restored, not left as strings",
          "[mcp][call][ac9]") {
  // 宿主接口是 map<string,string>（`call_tool_json` 会把非字符串 .dump()，
  // itool_registry.h:98-106 的 type-loss 警告）⇒ 不逐值还原，server 收到的就是
  // "42" 这个**字符串**，整数参数被破坏。
  const json restored = mcp::restore_arguments({{"value", "42"}, {"flag", "true"},
                                                {"count", "-7"}, {"ratio", "1.5"}});
  CHECK(restored["value"].is_number_integer());
  CHECK(restored["value"].get<int>() == 42);
  CHECK(restored["flag"].is_boolean());
  CHECK(restored["flag"].get<bool>());
  CHECK(restored["count"].get<int>() == -7);
  CHECK(restored["ratio"].get<double>() == 1.5);
}

TEST_CASE("MCP args: structured values survive the round trip", "[mcp][call][ac9]") {
  const json restored = mcp::restore_arguments(
      {{"tags", R"(["a","b"])"}, {"opts", R"({"k":1})"}, {"nothing", "null"}});
  REQUIRE(restored["tags"].is_array());
  CHECK(restored["tags"].size() == 2);
  REQUIRE(restored["opts"].is_object());
  CHECK(restored["opts"].value("k", 0) == 1);
  CHECK(restored["nothing"].is_null());
}

TEST_CASE("MCP args: non-JSON values are sent as the original string", "[mcp][call][ac9]") {
  // 失败按**原字符串**送出：不猜类型、不丢参数。
  const json restored = mcp::restore_arguments({{"path", "/tmp/a b"}, {"text", "hello world"}});
  CHECK(restored["path"] == "/tmp/a b");
  CHECK(restored["text"] == "hello world");
}

TEST_CASE("MCP args: empty argument map still produces an object", "[mcp][call][ac9]") {
  const json restored = mcp::restore_arguments({});
  CHECK(restored.is_object());
  CHECK(restored.empty());
}

// ===== T5.2 结果转换 =====

TEST_CASE("MCP content: text blocks are concatenated in order", "[mcp][call][ac10]") {
  json result;
  result["content"] = json::array({{{"type", "text"}, {"text", "first"}},
                                   {{"type", "text"}, {"text", "second"}}});
  const auto extracted = mcp::extract_call_content(result);
  CHECK(extracted.text == "first\nsecond");
  CHECK(extracted.ignored_blocks == 0);
}

TEST_CASE("MCP content: non-text blocks are dropped WITH a warning (T5.4-3)",
          "[mcp][call][ac10]") {
  json result;
  result["content"] = json::array({{{"type", "text"}, {"text", "kept"}},
                                   {{"type", "image"}, {"data", "AAAA"}},
                                   {{"type", "audio"}, {"data", "BBBB"}},
                                   {{"type", "resource_link"}, {"uri", "file://x"}}});
  const auto extracted = mcp::extract_call_content(result);
  CHECK(extracted.text == "kept");
  CHECK(extracted.ignored_blocks == 3);
  // 告警必须是**可断言的返回值**，不能只落在日志里（否则 CI 上没人看得见覆盖损失）。
  CHECK(extracted.warnings.size() == 3);
  CHECK(extracted.warnings[0].find("image") != std::string::npos);
  CHECK(extracted.warnings[1].find("audio") != std::string::npos);
  CHECK(extracted.warnings[2].find("resource_link") != std::string::npos);
}

TEST_CASE("MCP content: structuredContent is appended as a JSON string", "[mcp][call][ac10]") {
  json result;
  result["content"] = json::array({{{"type", "text"}, {"text", "rows:"}}});
  result["structuredContent"] = {{"count", 3}, {"names", {"a", "b"}}};
  const auto extracted = mcp::extract_call_content(result);
  CHECK(extracted.text.rfind("rows:", 0) == 0);
  // 尾部的 JSON 必须能**再解析回来**（模型/下游要拿得到结构化值）
  const json tail = json::parse(extracted.text.substr(extracted.text.find('\n') + 1));
  CHECK(tail.value("count", 0) == 3);
  CHECK(tail["names"].size() == 2);
}

TEST_CASE("MCP content: malformed results degrade to empty instead of throwing",
          "[mcp][call][ac11]") {
  CHECK(mcp::extract_call_content(json()).text.empty());
  CHECK(mcp::extract_call_content(json(5)).warnings.size() == 1);
  json no_content;
  no_content["other"] = 1;
  CHECK(mcp::extract_call_content(no_content).text.empty());
  json bad_type;
  bad_type["content"] = json("not-an-array");
  CHECK(mcp::extract_call_content(bad_type).text.empty());
  json block_no_text;
  block_no_text["content"] = json::array({{{"type", "text"}}});  // text 字段缺失
  CHECK(mcp::extract_call_content(block_no_text).ignored_blocks == 1);
}

// ===== T5.3 错误分层 =====

TEST_CASE("MCP errors: isError keeps the server's original text for model self-correction",
          "[mcp][call][ac11]") {
  ToolRegistry registry;
  Captured cap;
  json error_reply;
  error_reply["content"] = json::array({{{"type", "text"},
                                        {"text", "ENOENT: no such file /tmp/zz"}}});
  error_reply["isError"] = true;

  const auto result = mcp::register_server_tools(registry, probe_config(), {simple_tool()}, {},
                                                capturing(cap, error_reply));
  REQUIRE(result.registered.size() == 1);

  const json out = call_via_registry(registry, result.registered[0], {{"value", "1"}});
  // 工具执行错误 ⇒ **失败** + **原文**（模型看得见才能自纠）
  REQUIRE(out.contains("error"));
  CHECK(out["error"].get<std::string>().find("ENOENT: no such file /tmp/zz") != std::string::npos);
  // 且它**没有**被当成协议错误：请求确实发出去了（method == tools/call）
  CHECK(cap.method == "tools/call");
  // ⚠️ 这两条是「handler 把什么交给 transport」的**唯一**断言点：
  //   注册名是清洗/hash 过的，server 只认**原始工具名**；接错就只能调到一个不存在的工具。
  CHECK(cap.params.value("name", "") == "run");
  // server 级 `timeout` 必须下传（design D5：它管的就是单次 tools/call 的上限）。
  CHECK(cap.timeout_ms == 2000);
}

TEST_CASE("MCP errors: protocol-level failure is readable and distinct from isError",
          "[mcp][call][ac11]") {
  ToolRegistry registry;
  Captured cap;
  const auto result = mcp::register_server_tools(registry, probe_config(), {simple_tool()}, {},
                                                capturing(cap, json(), "JSON-RPC error -32602: invalid params"));
  REQUIRE(result.registered.size() == 1);

  const json out = call_via_registry(registry, result.registered[0], {});
  REQUIRE(out.contains("error"));
  CHECK(out["error"].get<std::string>().find("JSON-RPC error -32602") != std::string::npos);
  CHECK(out["error"].get<std::string>().find("invalid params") != std::string::npos);
}

TEST_CASE("MCP errors: a throwing handler cannot tear down the host", "[mcp][call][ac11]") {
  // 外部 server 不可信 ⇒ 任何异常都收敛成工具失败。
  // ⚠️ 收敛点是 `ToolRegistry::call_tool` 的 try/catch（registry.cpp:79-83 ⇒
  //   `{"error","Tool execution failed: ..."}`）。MCP handler **自己不再包一层**，
  //   但这条断言之所以必须存在，是因为将来若把 MCP 工具接去别的 registry 实现
  //   （或有人「优化」掉那层 catch），宿主就会直接被外部异常打死。
  ToolRegistry registry;
  auto throwing = [](const std::string&, const json&, std::int64_t)
      -> std::expected<json, std::string> { throw std::runtime_error("boom from server"); };
  const auto result =
      mcp::register_server_tools(registry, probe_config(), {simple_tool()}, {}, throwing);
  REQUIRE(result.registered.size() == 1);

  bool escaped = false;
  json out;
  try {
    out = call_via_registry(registry, result.registered[0], {});
  } catch (const std::exception&) {
    escaped = true;
  }
  CHECK_FALSE(escaped);  // 异常**没有**逃到调用方
  REQUIRE(out.contains("error"));
  CHECK(out["error"].get<std::string>().find("boom from server") != std::string::npos);
}

TEST_CASE("MCP errors: empty tool result is reported as empty, not as a silent success",
          "[mcp][call][ac10]") {
  ToolRegistry registry;
  Captured cap;
  json empty;
  empty["content"] = json::array();
  const auto result = mcp::register_server_tools(registry, probe_config(), {simple_tool()}, {},
                                                capturing(cap, empty));
  REQUIRE(result.registered.size() == 1);
  const json out = call_via_registry(registry, result.registered[0], {});
  CHECK(out.value("content", "") == "(empty result)");
}

// ===== 端到端：真子进程回显，参数类型不被破坏（T5.4-1 的强证据）=====

TEST_CASE("MCP e2e over stdio: an integer argument reaches the server as a JSON integer",
          "[mcp][call][e2e][ac9]") {
  const std::string fixture =
      (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
          .string();
  REQUIRE(std::filesystem::exists(fixture));

  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.command = fixture;
  cfg.args = {"--echo"};
  cfg.timeout_ms = 5000;
  cfg.exposure = ToolExposure::kModelOnly;

  auto transport = std::make_unique<mcp::McpStdioTransport>(cfg);
  auto client = std::make_unique<McpClient>(std::unique_ptr<mcp::McpTransport>(
      std::move(transport)));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());

  ToolRegistry registry;
  const std::vector<mcp::McpToolDef> tools = *client->list_tools(4000);
  REQUIRE_FALSE(tools.empty());

  // 把 client 的 request 接成注册用的注入点（装配层 Phase 6 就是这么接的）
  McpClient* raw = client.get();
  auto request = [raw](const std::string& method, const json& params,
                      std::int64_t timeout_ms) -> std::expected<json, std::string> {
    return raw->request(method, params, timeout_ms);
  };
  const auto registered = mcp::register_server_tools(registry, cfg, tools, {}, request);
  REQUIRE(registered.registered.size() == 1);

  // 宿主侧只能传字符串（map<string,string> 的接口形状）⇒ 还原必须发生在 handler 里
  const json out = registry.call_tool(registered.registered[0], {{"value", "42"}});
  REQUIRE(out.contains("content"));
  // fixture 的 --echo 会把**它收到的 arguments** 原样 dump 回来 ⇒ 这是线上真实字节
  const json echoed = json::parse(out["content"].get<std::string>());
  INFO("server saw: " + echoed.dump());
  REQUIRE(echoed.contains("value"));
  CHECK(echoed["value"].is_number_integer());     // **不是**字符串 "42"
  CHECK(echoed["value"].get<int>() == 42);
  CHECK_FALSE(echoed["value"].is_string());

  client->close();
}

TEST_CASE("MCP e2e over stdio: isError from a real server keeps its text",
          "[mcp][call][e2e][ac11]") {
  const std::string fixture =
      (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
          .string();
  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.command = fixture;
  cfg.args = {"--iserror"};
  cfg.timeout_ms = 5000;
  cfg.exposure = ToolExposure::kModelOnly;

  auto transport = std::make_unique<mcp::McpStdioTransport>(cfg);
  auto client = std::make_unique<McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  McpClient* raw = client.get();
  auto request = [raw](const std::string& m, const json& p, std::int64_t t)
      -> std::expected<json, std::string> { return raw->request(m, p, t); };

  ToolRegistry registry;
  const auto registered =
      mcp::register_server_tools(registry, cfg, *client->list_tools(4000), {}, request);
  REQUIRE(registered.registered.size() == 1);

  const json out = registry.call_tool(registered.registered[0], {{"value", "1"}});
  REQUIRE(out.contains("error"));
  CHECK(out["error"].get<std::string>().find("tool failed: bad argument") != std::string::npos);
  client->close();
}

TEST_CASE("MCP e2e over stdio: protocol error from a real server is readable",
          "[mcp][call][e2e][ac11]") {
  const std::string fixture =
      (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
          .string();
  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.command = fixture;
  cfg.args = {"--proto-error"};
  cfg.timeout_ms = 5000;
  cfg.exposure = ToolExposure::kModelOnly;

  auto transport = std::make_unique<mcp::McpStdioTransport>(cfg);
  auto client = std::make_unique<McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  McpClient* raw = client.get();
  auto request = [raw](const std::string& m, const json& p, std::int64_t t)
      -> std::expected<json, std::string> { return raw->request(m, p, t); };

  ToolRegistry registry;
  const auto registered =
      mcp::register_server_tools(registry, cfg, *client->list_tools(4000), {}, request);
  REQUIRE(registered.registered.size() == 1);

  const json out = registry.call_tool(registered.registered[0], {{"value", "1"}});
  REQUIRE(out.contains("error"));
  CHECK(out["error"].get<std::string>().find("-32602") != std::string::npos);
  client->close();
}

TEST_CASE("MCP e2e over stdio: image block is ignored and structured content is appended",
          "[mcp][call][e2e][ac10]") {
  const std::string fixture =
      (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
          .string();
  McpServerConfig cfg;
  cfg.name = "fs";
  cfg.command = fixture;
  cfg.args = {"--image-block", "--structured"};
  cfg.timeout_ms = 5000;
  cfg.exposure = ToolExposure::kModelOnly;

  auto transport = std::make_unique<mcp::McpStdioTransport>(cfg);
  auto client = std::make_unique<McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  McpClient* raw = client.get();
  auto request = [raw](const std::string& m, const json& p, std::int64_t t)
      -> std::expected<json, std::string> { return raw->request(m, p, t); };

  ToolRegistry registry;
  const auto registered =
      mcp::register_server_tools(registry, cfg, *client->list_tools(4000), {}, request);
  REQUIRE(registered.registered.size() == 1);

  const json out = registry.call_tool(registered.registered[0], {{"value", "1"}});
  REQUIRE(out.contains("content"));
  const std::string text = out["content"].get<std::string>();
  CHECK(text.find("ok") != std::string::npos);          // text 块
  CHECK(text.find("image") == std::string::npos);        // 非文本块**不**混进正文
  CHECK(text.find("count") != std::string::npos);        // structuredContent 附在尾部
  client->close();
}
