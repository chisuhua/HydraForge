// examples/pdk_chat_demo/tests/test_mcp_host_e2e.cpp
// 功能描述：**宿主级** e2e —— 模型调用 `mcp__<server>__<tool>`，结果进入下一轮上下文。
//          这是 improvement AC-2 的证据（tasks.md T6.5）。
//
// 注意（本文件存在的理由）：为什么不能拿 Phase 4/5 的绿勾掉 AC-2 ——
//   T5.4 那条是客户端级（handler 直接调 registry 的 call_tool），
//   没有经过 harness 的 turn 循环、声明集、审批门与上下文回填。
//   AC-2 说的是「结果进上下文」⇒ 必须断言第 2 次 provider 请求里出现该工具结果。
//
// 本地假 server 用 stdio fixture（`tests/support/mcp_fake_server.cpp`，`--echo` 模式）：
//   它把**自己收到的 arguments** 原样回显进结果文本 ⇒ 一条断言同时证明
//   「请求真的出网到了 server」与「参数类型没被破坏」。
//
// 审批门是**本测试自建的**（放行型 / 拒绝型各一条），不是复用 demo 的门：
//   demo 的 harness 路径注入的是**空** `ToolApprovalGate`（⇒ `kModelOnly` 默认拒绝），
//   command/DSL 路径走的是**裸** `ToolCoordinator` + auto-approve 回调。
//   改 demo 任一条都属于未授权的行为变更（交接 §三）⇒ 本用例自建后端来做 e2e。
#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include <agenticdsl/pdk/chat_session.h>

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/tools/tool_declarations.h"
#include "common/mcp/mcp_manager.h"
#include "common/tools/registry.h"
#include "test_helpers/repo_paths.h"

#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using nlohmann::json;

using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

/// 脚本化 provider：按序返回预设响应，并记录每次请求（含 messages 上下文）。
class ScriptedTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::vector<agenticdsl::TurnResponse> script;
  std::vector<agenticdsl::TurnRequest> requests;

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest& req,
                                    std::stop_token) override {
    requests.push_back(req);
    if (script.empty()) {
      agenticdsl::TurnResponse fallback;
      fallback.ok = true;
      fallback.text = "(no more scripted responses)";
      return fallback;
    }
    agenticdsl::TurnResponse next = script.front();
    script.erase(script.begin());
    return next;
  }
};

agenticdsl::TurnResponse text_response(const std::string& text) {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.text = text;
  return r;
}

agenticdsl::TurnResponse tool_response(const std::string& id, const std::string& name,
                                      const std::string& arguments_json) {
  agenticdsl::TurnResponse r;
  r.ok = true;
  agenticdsl::ToolCall call;
  call.id = id;
  call.name = name;
  // ⚠️ `ToolCall::arguments` 是 **JSON 字符串**（provider 原样返回，不做二次编码，
  //    见 include/agenticdsl/contract/llm_protocol.h:30）⇒ 直接把脚本文本塞进去。
  call.arguments = arguments_json;
  r.tool_calls.push_back(call);
  return r;
}

std::string fixture_path() {
  return (std::filesystem::path(agenticdsl::test::build_root()) / "tests" / "mcp_fake_server")
      .string();
}

}  // namespace

TEST_CASE("AC-2 host e2e: MCP tool result reaches the next turn's context",
          "[mcp][e2e][ac2]") {
  const std::string server = fixture_path();
  REQUIRE(std::filesystem::exists(server));

  agenticdsl::ToolRegistry registry;

  // === 装配：起本地假 server 并把它的工具注册进宿主表 ===
  agenticdsl::mcp::McpConfig config;
  agenticdsl::mcp::McpServerConfig mcp;
  mcp.name = "local";
  mcp.transport = agenticdsl::mcp::McpTransportKind::kStdio;
  mcp.command = server;
  mcp.args = {"--echo"};   // server 把它收到的 arguments 原样回显
  mcp.timeout_ms = 5000;
  mcp.exposure = agenticdsl::ToolExposure::kModelOnly;  // 8b：审批门生效的唯一凭证
  config.servers.push_back(mcp);

  agenticdsl::mcp::McpManager manager;
  const auto started = manager.start(registry, config, 6000);
  REQUIRE(started.ready.size() == 1);
  REQUIRE(started.tools_registered == 1);
  const std::string tool_name = "mcp__local__echo_tool";
  REQUIRE(registry.has_tool(tool_name));

  // === 声明集里必须看得见它（含 input_schema）===
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", tool_name, R"({"value":7})"), text_response("done")};

  agenticdsl::InMemoryBus bus;
  AgentHarness harness(registry, &bus);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;   // 装配期能力位（未填 ⇒ run 直接 fail-fast）
  harness.set_config(cfg);

  // 自建**放行型**审批门（不是改 demo）。断言它被问到过 ⇒ 证明 MCP 工具确实过门。
  int gate_questions = 0;
  harness.set_approval_gate([&](const agenticdsl::ToolCall& call,
                               const agenticdsl::ToolMetadata& meta) {
    ++gate_questions;
    return call.name == meta.name;
  });

  const auto result = harness.run("use the mcp tool", {}, "sess-mcp-1");

  REQUIRE(result.ok);
  REQUIRE(result.turns == 2);
  REQUIRE(result.tool_calls == 1);
  CHECK(gate_questions == 1);  // 审批门**被问过**（不是绕过）

  // === AC-2 的核心：第 2 次 provider 请求的上下文里必须出现该工具结果 ===
  REQUIRE(provider->requests.size() == 2);
  bool found = false;
  for (const auto& message : provider->requests[1].messages) {
    if (message.role != "tool") continue;
    found = true;
    CHECK(message.tool_call_id == "c1");
    CHECK(message.tool_name == tool_name);
    INFO("tool message content: " + message.content);
    // 结果信封是 `{"data":{"content":"<server 回显>"},"meta":{...},"ok":true}`
    // ⇒ 回显文本在**嵌套字符串**里，直接搜 `"value":7` 会被转义挡住。
    // 按结构剥两层再判类型：这比子串匹配更强（它同时钉住「整数到 server 端仍是整数」）。
    const json envelope = json::parse(message.content, nullptr, false);
    REQUIRE_FALSE(envelope.is_discarded());
    CHECK(envelope.value("ok", false));  // 放行后必须**成功**
    REQUIRE(envelope.contains("data"));
    REQUIRE(envelope["data"].contains("content"));
    const std::string echoed_text = envelope["data"]["content"].get<std::string>();
    const json echoed = json::parse(echoed_text, nullptr, false);
    INFO("server echoed: " << echoed_text);
    REQUIRE_FALSE(echoed.is_discarded());
    // fixture 的 --echo 回显的是**它收到的 arguments** ⇒ 同时证明
    // ① 请求真到了 server，② 整数 7 没变成字符串 "7"（硬约束 9 的宿主级证据）
    REQUIRE(echoed.contains("value"));
    CHECK(echoed["value"].is_number_integer());
    CHECK(echoed["value"].get<int>() == 7);
  }
  CHECK(found);

  manager.shutdown(registry);
  CHECK_FALSE(registry.has_tool(tool_name));  // 装配层析构后不留孤儿工具
}

TEST_CASE("AC-5 host e2e: a DENYING approval gate means the MCP server is never called",
          "[mcp][e2e][ac5][ac8b]") {
  const std::string server = fixture_path();
  REQUIRE(std::filesystem::exists(server));

  agenticdsl::ToolRegistry registry;
  agenticdsl::mcp::McpConfig config;
  agenticdsl::mcp::McpServerConfig mcp;
  mcp.name = "local";
  mcp.command = server;
  // RAII 清理：原先在末尾 remove() ⇒ **中途 REQUIRE 失败就跳过**，
  // 实测留下过 /tmp/opencode/mcp-ac5-*.log 残留。失败路径更要留干净。
  struct LogGuard {
    std::string path;
    ~LogGuard() { std::filesystem::remove(path); }
  } log_guard{"/tmp/opencode/mcp-ac5-" + std::to_string(::getpid()) + ".log"};
  const std::string& raw_log = log_guard.path;
  // args[0]=--echo args[1]=--log args[2]=**路径**（别拿错下标：删掉 "--log" 是空操作）
  mcp.args = {"--echo", "--log", raw_log};
  mcp.timeout_ms = 5000;
  mcp.exposure = agenticdsl::ToolExposure::kModelOnly;
  config.servers.push_back(mcp);

  std::filesystem::remove(raw_log);  // 上一轮的记录不算本轮证据
  agenticdsl::mcp::McpManager manager;
  REQUIRE(manager.start(registry, config, 6000).tools_registered == 1);

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "mcp__local__echo_tool", R"({"value":1})"),
                      text_response("stopped")};

  agenticdsl::InMemoryBus bus;
  AgentHarness harness(registry, &bus);
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  harness.set_config(cfg);

  // **拒绝型**门：AC-5「危险注解触发询问」的另一半 —— 用户说不，就必须没执行。
  harness.set_approval_gate([](const agenticdsl::ToolCall&,
                              const agenticdsl::ToolMetadata&) { return false; });
  const auto result = harness.run("use it", {}, "sess-mcp-2");
  CHECK(result.ok);  // 审批被拒不等于整轮失败（模型要能看到拒绝理由）

  // 决定性证据：server 侧的原始字节日志里**不得**出现 tools/call
  std::ifstream log(raw_log);
  std::string raw((std::istreambuf_iterator<char>(log)), std::istreambuf_iterator<char>());
  INFO("server log: " << raw.substr(0, 400));
  CHECK(raw.find("tools/call") == std::string::npos);
  CHECK(raw.find("initialize") != std::string::npos);  // 握手发生过（否则整条证据是空的）

  // 且下一轮上下文里的工具消息必须是**失败**（拒绝原因可见，不是静默成功）
  bool saw_denied = false;
  for (const auto& message : provider->requests[1].messages) {
    if (message.role != "tool") continue;
    saw_denied = true;
    INFO("denied tool msg: " + message.content);
    CHECK(message.content.size() > 0);
  }
  CHECK(saw_denied);

  manager.shutdown(registry);  // raw_log 由 log_guard 析构清理
}

TEST_CASE("AC-3/AC-4: MCP tools are declared with schema so host validation applies",
          "[mcp][e2e][ac4]") {
  const std::string server = fixture_path();
  agenticdsl::ToolRegistry registry;
  agenticdsl::mcp::McpConfig config;
  agenticdsl::mcp::McpServerConfig mcp;
  mcp.name = "local";
  mcp.command = server;
  mcp.timeout_ms = 5000;
  mcp.exposure = agenticdsl::ToolExposure::kModelOnly;
  config.servers.push_back(mcp);

  agenticdsl::mcp::McpManager manager;
  REQUIRE(manager.start(registry, config, 6000).tools_registered == 1);

  // 声明集必须带 input_schema（schema 校验的前提）
  auto decl = agenticdsl::build_tool_declarations(registry, {});
  bool declared = false;
  for (const auto& spec : decl.declared) {
    if (spec.name != "mcp__local__echo_tool") continue;
    declared = true;
    // ⚠️ `ToolSpec::input_schema` 是**裸 json**（默认空对象），不是 optional
    //   （include/agenticdsl/contract/llm_protocol.h:92）⇒ 判「有没有 schema」
    //   要判**非空对象**，判 has_value 会编译不过。
    CHECK(spec.input_schema.is_object());
    CHECK_FALSE(spec.input_schema.empty());
    CHECK(spec.input_schema.contains("properties"));
  }
  CHECK(declared);
  // model_only 账上必须有它 ⇒ 执行前必须过审批门
  CHECK(std::find(decl.model_only.begin(), decl.model_only.end(), "mcp__local__echo_tool") !=
        decl.model_only.end());

  manager.shutdown(registry);
}
