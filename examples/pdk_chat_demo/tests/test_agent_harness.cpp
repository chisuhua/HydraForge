// examples/pdk_chat_demo/tests/test_agent_harness.cpp
// harness turn 体的行为守卫（ADR-0090 §二.1 / §二.6 / §二.7 / §五 V1–V3、V6）。
//
// 覆盖：
//  - V1  计数口径：turn 数 = provider 响应次数；无工具 / 1 工具 / 3 工具串行的轮次与单调递增
//  - V2  工具结果进入下一轮上下文（第 2 次 provider 请求里含 role:"tool" 回填）
//  - V3  max_turns 用尽 ⇒ stop_reason=max_turns 且 **ok 不为 false**
//  - V6  5 个新事件主题各断言**真实发射**（ADR-0068 §决策 6 的测试契约）
//  - §二.6 未注册工具 ⇒ 显式错误（不静默）
//  - §二.7 消息折叠开关
#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include <agenticdsl/pdk/chat_session.h>

#include "agenticdsl/contract/inmemory_bus.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <memory>
#include <string>
#include <vector>

using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::ChatSession;
using hydraforge::pdk::HarnessConfig;
using hydraforge::pdk::HarnessRunResult;

namespace {

/// 脚本化 provider：按序返回预设响应，并记录每次请求。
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
    auto next = script.front();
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
                                        const std::string& args = "{}") {
  agenticdsl::TurnResponse r;
  r.ok = true;
  r.tool_calls = {agenticdsl::ToolCall{id, name, args}};
  return r;
}

/// 捕获 harness.* 事件的主题序列。
struct EventCapture {
  std::shared_ptr<agenticdsl::InMemoryBus> bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::vector<std::string> topics;
  std::vector<nlohmann::json> payloads;

  EventCapture() {
    for (const char* t : {"harness.turn.start", "harness.turn.end", "harness.turn.decision",
                          "harness.run.done", "harness.run.error"}) {
      bus->subscribe(t, [this](const agenticdsl::BusEvent& e) {
        topics.push_back(e.topic);
        payloads.push_back(e.payload.data);
      });
    }
  }

  // 事件走总线分发线程 ⇒ 读断言前必须排空，否则与回调并发写 topics/payloads（data race）。
  // 析构同理：回调捕获了 this，若此时 payloads/topics 已销毁即 UAF。
  ~EventCapture() { bus->wait_for_drain(); }

  void drain() { bus->wait_for_drain(); }

  bool has(const std::string& topic) {
    drain();
    for (const auto& t : topics) {
      if (t == topic) return true;
    }
    return false;
  }

  size_t count(const std::string& topic) {
    drain();
    size_t n = 0;
    for (const auto& t : topics) {
      if (t == topic) ++n;
    }
    return n;
  }
};

/// 带一个可执行工具的 registry。
agenticdsl::ToolRegistry make_registry() {
  agenticdsl::ToolRegistry registry;
  agenticdsl::ToolMetadata meta{
      .name = "demo/echo",
      .description = "Echo the input back",
      .domain = "demo",
      .category = agenticdsl::ToolCategory::ReadOnly,
      .min_layer = agenticdsl::LayerProfile::Workflow,
      .approval = agenticdsl::ApprovalPolicy{}};
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", {{"input", {{"type", "string"}}}}},
                                     {"required", nlohmann::json::array({"input"})}};
  registry.register_tool_function(
      "demo/echo", meta,
      [](const std::unordered_map<std::string, std::string>& args) {
        auto it = args.find("input");
        return nlohmann::json{{"echo", it == args.end() ? std::string() : it->second}};
      });
  return registry;
}

}  // namespace

TEST_CASE("harness turn loop counts one turn per provider response", "[agent-harness][turn]") {
  auto registry = make_registry();
  EventCapture cap;
  ScriptedTurnProvider provider;
  provider.script = {text_response("final answer")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(std::make_shared<ScriptedTurnProvider>(provider));
  harness.set_config(HarnessConfig{});

  auto result = harness.run("hello", {}, "sess-1");

  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  REQUIRE(result.turns == 1);
  REQUIRE(result.tool_calls == 0);
  REQUIRE(result.response == "final answer");
}

TEST_CASE("harness turn loop feeds tool results back into the next turn context",
          "[agent-harness][turn][context]") {
  auto registry = make_registry();
  EventCapture cap;

  // 脚本化 provider 需与 harness 共享同一实例（记录请求）
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"ping"})"),
                      text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(HarnessConfig{});

  auto result = harness.run("call the tool", {}, "sess-2");

  REQUIRE(result.ok);
  REQUIRE(result.turns == 2);       // 2 次 provider 响应 = 2 turn（§2.1 口径）
  REQUIRE(result.tool_calls == 1);
  REQUIRE(result.response == "done");

  // V2：第 2 次请求的上下文必须含第 1 轮的工具结果
  REQUIRE(provider->requests.size() == 2);
  const auto& second = provider->requests[1];
  bool found_tool_msg = false;
  for (const auto& m : second.messages) {
    if (m.role == "tool") {
      found_tool_msg = true;
      REQUIRE(m.tool_call_id == "c1");
      REQUIRE(m.tool_name == "demo/echo");
      REQUIRE(m.content.find("ping") != std::string::npos);
    }
  }
  REQUIRE(found_tool_msg);
}

TEST_CASE("harness turn loop handles three serial tool calls", "[agent-harness][turn]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), tool_response("c2", "demo/echo"),
                      tool_response("c3", "demo/echo"), text_response("all done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(HarnessConfig{});

  auto result = harness.run("three tools", {}, "sess-3");

  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 3);
  // 3 次带工具的 assistant 响应 + 1 次收尾响应 = 4 turn
  //（ADR-0090 §2.1 的唯一定义口径：turn 数 = provider 响应次数）
  REQUIRE(result.turns == 4);
  REQUIRE(provider->requests.size() == 4);
  // 轮次计数单调递增：turn.start 的 turn 字段依次为 1,2,3,4
  cap.drain();  // 事件走总线分发线程，读前先排空
  std::vector<int> starts;
  for (const auto& p : cap.payloads) {
    if (p.contains("turn") && p.contains("step")) starts.push_back(p["turn"].get<int>());
  }
  REQUIRE(starts.size() == 4);
  for (size_t i = 0; i < starts.size(); ++i) REQUIRE(starts[i] == static_cast<int>(i) + 1);
}

TEST_CASE("harness max_turns is not a failure and reports a distinguishable stop_reason",
          "[agent-harness][turn][max-turns]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), tool_response("c2", "demo/echo"),
                      text_response("never reached")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.max_turns = 2;
  harness.set_config(cfg);

  auto result = harness.run("keep going", {}, "sess-4");

  // V3：第 3 轮不发起；返回 stop_reason=max_turns；ok 不为 false
  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "max_turns");
  REQUIRE(result.turns == 2);
  REQUIRE(provider->requests.size() == 2);
  REQUIRE(result.tool_calls == 2);
}

TEST_CASE("harness reports unregistered tools explicitly instead of silently dropping them",
          "[agent-harness][tools]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("never used")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.tools = {"demo/echo", "demo/not_registered"};
  harness.set_config(cfg);

  auto result = harness.run("hello", {}, "sess-5");

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "error");
  REQUIRE(result.error_message.find("demo/not_registered") != std::string::npos);
  REQUIRE(provider->requests.empty());  // 失败发生在发请求之前
  REQUIRE(cap.has("harness.run.error"));
}

TEST_CASE("harness emits the five registered event topics", "[agent-harness][events]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(HarnessConfig{});

  auto result = harness.run("hello", {}, "sess-6");
  cap.bus->wait_for_drain();

  REQUIRE(result.ok);
  // V6：每个新主题各配一个断言真实发射的测试
  REQUIRE(cap.has("harness.turn.start"));
  REQUIRE(cap.has("harness.turn.end"));
  REQUIRE(cap.has("harness.turn.decision"));
  REQUIRE(cap.has("harness.run.done"));
  REQUIRE_FALSE(cap.has("harness.run.error"));
  REQUIRE(cap.count("harness.turn.start") == 2);
  REQUIRE(cap.count("harness.run.done") == 1);
}

TEST_CASE("harness folds multi-turn messages when fold_turns is on", "[agent-harness][fold]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), text_response("final")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.fold_turns = true;
  harness.set_config(cfg);

  auto result = harness.run("hello", {}, "sess-7");
  REQUIRE(result.ok);
  // §二.7：一次 chat 内的全部 turn 折叠为一条 assistant 消息
  REQUIRE(result.messages.size() == 1);
  REQUIRE(result.messages[0].role == "assistant");
  REQUIRE(result.messages[0].content == "final");

  // 关闭折叠 ⇒ 保留逐 turn 消息（assistant + tool 回填）
  auto provider2 = std::make_shared<ScriptedTurnProvider>();
  provider2->script = {tool_response("c1", "demo/echo"), text_response("final")};
  AgentHarness harness2(registry, cap.bus.get());
  harness2.set_provider(provider2);
  HarnessConfig cfg2;
  cfg2.fold_turns = false;
  harness2.set_config(cfg2);

  auto result2 = harness2.run("hello", {}, "sess-8");
  REQUIRE(result2.ok);
  REQUIRE(result2.messages.size() > 1);
}

// ────────────────────────────────────────────────────────────────
// ChatSession 集成（B1.3 接线守卫）：
//  - enable_turn_loop=true  ⇒ 走 harness（provider 被调用，历史折叠）
//  - enable_turn_loop=false ⇒ 走既有 loop/run（provider 不被调用）
// 历史去重：chat() 先把用户输入落库，harness 又自行追加 ⇒ 请求里必须只出现一次。
// ────────────────────────────────────────────────────────────────
namespace {

struct ChatSessionFixture {
  std::unique_ptr<agenticdsl::DSLEngine> engine;
  std::shared_ptr<agenticdsl::InMemoryBus> bus;
  std::unique_ptr<agenticdsl::ToolRegistry> registry;
  std::unique_ptr<ChatSession> session;

  explicit ChatSessionFixture(bool enable_turn_loop, const std::string& system_prompt = "") {
    registry = std::make_unique<agenticdsl::ToolRegistry>(make_registry());
    // 既有路径的 loop/run 替身（开关关闭时必须命中它）
    registry->register_tool_function(
        "loop/run",
        agenticdsl::ToolMetadata{.name = "loop/run",
                                 .description = "mock loop/run",
                                 .domain = "loop",
                                 .category = agenticdsl::ToolCategory::Execute,
                                 .min_layer = agenticdsl::LayerProfile::Workflow,
                                 .approval = agenticdsl::ApprovalPolicy{},
                                 .allowed_layers = {agenticdsl::LayerProfile::Workflow}},
        [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
          return nlohmann::json{{"ok", true}, {"response", "legacy loop response"},
                                {"steps", 1}, {"tokens_used", 7}, {"cost_usd", 0.0}};
        });
    engine = std::make_unique<agenticdsl::DSLEngine>(std::vector<agenticdsl::ParsedGraph>{});
    bus = std::make_shared<agenticdsl::InMemoryBus>();
    engine->set_interaction_bus(bus);

    hydraforge::pdk::AgentConfig agent_cfg;
    agent_cfg.enable_turn_loop = enable_turn_loop;
    agent_cfg.system_prompt = system_prompt;
    agent_cfg.tools = {"demo/echo"};
    hydraforge::pdk::SessionConfig session_cfg;
    session_cfg.persist_dir = "";
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg);
  }
};

}  // namespace

TEST_CASE("chat session uses the harness when enable_turn_loop is on",
          "[agent-harness][chat-session][turn]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true, "be brief");
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"ping"})"),
                      text_response("final from harness")};
  fx.session->set_provider(provider);

  auto result = fx.session->chat("hello");

  REQUIRE(result.success);
  REQUIRE(result.response == "final from harness");
  REQUIRE(result.total_steps == 2);  // 2 次 provider 响应 = 2 turn (§2.1)
  // 折叠模式：一次 chat 只落一条 assistant 消息（user + assistant = 2）
  REQUIRE(fx.session->history().size() == 2);

  // 历史去重：第一轮请求里 system 在前、用户输入只出现一次
  REQUIRE(provider->requests.size() == 2);
  const auto& first = provider->requests[0].messages;
  REQUIRE(first.size() == 2);
  REQUIRE(first[0].role == "system");
  REQUIRE(first[1].role == "user");
  REQUIRE(first[1].content == "hello");
  int user_msgs = 0;
  for (const auto& m : first) {
    if (m.role == "user") ++user_msgs;
  }
  REQUIRE(user_msgs == 1);
}

TEST_CASE("chat session keeps the legacy loop/run path when enable_turn_loop is off",
          "[agent-harness][chat-session][legacy]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/false);
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("should not be reached")};
  fx.session->set_provider(provider);

  auto result = fx.session->chat("hello");

  REQUIRE(result.success);
  REQUIRE(result.response == "legacy loop response");
  REQUIRE(provider->requests.empty());  // 开关关闭 ⇒ provider 不被调用
}
