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
#include <core/engine.h>
#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include <agenticdsl/pdk/chat_session.h>

#include "agenticdsl/contract/inmemory_bus.h"
#include "common/tools/registry.h"
#include "core/engine.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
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

/// 阻塞到 stop_token 被请求的 provider（用于 ChatSession 取消回归，L-C9）。
class BlockingTurnProvider : public agenticdsl::ITurnProvider {
 public:
  std::atomic<bool> started{false};

  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&,
                                     std::stop_token token) override {
    started.store(true, std::memory_order_release);
    for (int i = 0; i < 600 && !token.stop_requested(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    agenticdsl::TurnResponse r;
    if (token.stop_requested()) {
      r.ok = false;
      r.error_message = "cancelled";
    } else {
      r.ok = true;
      r.text = "timeout";
    }
    return r;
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

/// ADR-0091 §二.7.4：装配期能力位（能力表 `available_models()` 的投影）。
/// 未填（nullopt）⇒ harness run 启动即 fail-fast —— 本文件用的 provider 都支持原生
/// 工具调用（脚本化的 native tool_calls），故能力位 = true。
HarnessConfig native_capable_config() {
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  return cfg;
}

}  // namespace

TEST_CASE("harness turn loop counts one turn per provider response", "[agent-harness][turn]") {
  auto registry = make_registry();
  EventCapture cap;
  ScriptedTurnProvider provider;
  provider.script = {text_response("final answer")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(std::make_shared<ScriptedTurnProvider>(provider));
  harness.set_config(native_capable_config());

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
  harness.set_config(native_capable_config());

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
  harness.set_config(native_capable_config());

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
  cfg.supports_native_tool_calls = true;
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
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/not_registered"};
  harness.set_config(cfg);

  auto result = harness.run("hello", {}, "sess-5");

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "error");
  REQUIRE(result.error_message.find("demo/not_registered") != std::string::npos);
  REQUIRE(provider->requests.empty());  // 失败发生在发请求之前
  REQUIRE(cap.has("harness.run.error"));
}

TEST_CASE("harness.turn.end carries assistant text and tool result summaries",
          "[agent-harness][events][pi-4]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"hi"})"),
                      text_response("all done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());

  auto result = harness.run("hello", {}, "sess-4");
  cap.drain();
  REQUIRE(result.ok);

  // 两次 turn.end：先 tool_call（带 1 条结果摘要），再 respond（无工具结果）
  std::vector<nlohmann::json> ends;
  for (size_t i = 0; i < cap.topics.size(); ++i) {
    if (cap.topics[i] == "harness.turn.end") ends.push_back(cap.payloads[i]);
  }
  REQUIRE(ends.size() == 2);

  const auto& tool_turn = ends[0];
  REQUIRE(tool_turn.contains("text"));
  REQUIRE(tool_turn.contains("tool_results"));
  REQUIRE(tool_turn["decision"] == "tool_call");
  REQUIRE(tool_turn["tool_results"].is_array());
  REQUIRE(tool_turn["tool_results"].size() == 1);
  const auto& tr = tool_turn["tool_results"][0];
  REQUIRE(tr["tool"] == "demo/echo");
  REQUIRE(tr["ok"] == true);
  REQUIRE(tr["tool_call_id"] == "c1");
  // 摘要**不含**完整结果（避免事件膨胀）
  REQUIRE_FALSE(tr.contains("data"));

  const auto& final_turn = ends[1];
  REQUIRE(final_turn["decision"] == "respond");
  REQUIRE(final_turn["text"] == "all done");
  REQUIRE(final_turn["tool_results"].is_array());
  REQUIRE(final_turn["tool_results"].empty());
}

TEST_CASE("harness emits the five registered event topics", "[agent-harness][events]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());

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

TEST_CASE("harness consumes one llm-call credit per provider response",
          "[agent-harness][budget]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), tool_response("c2", "demo/echo"),
                      text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());
  int consumed = 0;
  harness.set_llm_call_consumer([&consumed] { ++consumed; return true; });

  auto result = harness.run("go", {}, "sess-b1");

  REQUIRE(result.ok);
  REQUIRE(result.turns == 3);
  // ADR-0090 §二.5：harness 直连调用不进 DSL 的 max_llm_calls ⇒ 由注入方按次扣减
  REQUIRE(consumed == result.turns);
}

TEST_CASE("harness stops with BudgetExhausted when the credit consumer refuses",
          "[agent-harness][budget]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), text_response("never reached")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());
  int allowed = 1;  // 只放行 1 次
  harness.set_llm_call_consumer([&allowed] { return allowed-- > 0; });

  auto result = harness.run("go", {}, "sess-b2");

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "error");
  REQUIRE(result.error_message.find("budget") != std::string::npos);
  REQUIRE(result.turns == 1);            // 已完成的 turn 保留
  REQUIRE(result.tool_calls == 1);
  REQUIRE_FALSE(cap.has("harness.run.done"));
  REQUIRE(cap.has("harness.run.error"));
}

TEST_CASE("harness accumulates usage across turns monotonically",
          "[agent-harness][usage]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  auto with_usage = [](const std::string& text, std::uint64_t p, std::uint64_t c) {
    auto r = text_response(text);
    r.usage.prompt_tokens = p;
    r.usage.completion_tokens = c;
    r.usage.estimated = false;
    return r;
  };
  provider->script = {with_usage("", 10, 5), with_usage("", 12, 7), with_usage("done", 8, 3)};
  provider->script[0].tool_calls = {agenticdsl::ToolCall{"c1", "demo/echo", "{}"}};
  provider->script[1].tool_calls = {agenticdsl::ToolCall{"c2", "demo/echo", "{}"}};

  // 单 turn 基线（同样的 provider 脚本只跑 1 次）
  AgentHarness single(registry, cap.bus.get());
  auto single_provider = std::make_shared<ScriptedTurnProvider>();
  single_provider->script = {with_usage("final", 10, 5)};
  single.set_provider(single_provider);
  single.set_config(native_capable_config());
  const auto single_result = single.run("go", {}, "sess-u1");

  AgentHarness multi(registry, cap.bus.get());
  multi.set_provider(provider);
  multi.set_config(native_capable_config());
  const auto multi_result = multi.run("go", {}, "sess-u2");

  REQUIRE(single_result.ok);
  REQUIRE(multi_result.ok);
  REQUIRE(multi_result.turns == 3);
  // ADR-0090 §五 V6 数值断言：多 turn 总用量 ≥ 单 turn
  REQUIRE(multi_result.tokens_used >= single_result.tokens_used);
  REQUIRE(multi_result.tokens_used == (10 + 5) + (12 + 7) + (8 + 3));
}

TEST_CASE("harness folds multi-turn messages when fold_turns is on", "[agent-harness][fold]") {
  auto registry = make_registry();
  EventCapture cap;

  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo"), text_response("final")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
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
  cfg2.supports_native_tool_calls = true;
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

  explicit ChatSessionFixture(bool enable_turn_loop, const std::string& system_prompt = "",
                              int max_turns = 0) {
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
    if (max_turns > 0) agent_cfg.max_turns = max_turns;
    agent_cfg.tools = {"demo/echo"};
    hydraforge::pdk::SessionConfig session_cfg;
    session_cfg.persist_dir = "";
    session = std::make_unique<ChatSession>(engine.get(), bus, registry.get(), agent_cfg,
                                            session_cfg);
    // ADR-0091 §二.7.4：装配期能力位（否则 harness run 启动即 fail-fast）。
    session->set_model_capabilities(true);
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

TEST_CASE("ChatSession::request_stop cancels an in-flight harness provider call",
          "[agent-harness][cancellation][lc9]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true);
  auto provider = std::make_shared<BlockingTurnProvider>();
  fx.session->set_provider(provider);

  hydraforge::pdk::ChatResult result;
  std::thread worker([&]() { result = fx.session->chat("hello"); });

  for (int i = 0; i < 400 && !provider->started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider->started.load(std::memory_order_acquire));

  fx.session->request_stop();
  worker.join();

  REQUIRE_FALSE(result.success);
}

TEST_CASE("external stop_token cancels an in-flight harness provider call",
          "[agent-harness][cancellation][lc9]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true);
  auto provider = std::make_shared<BlockingTurnProvider>();
  fx.session->set_provider(provider);

  std::stop_source external_stop;
  hydraforge::pdk::ChatResult result;
  std::thread worker([&]() {
    result = fx.session->chat("hello", external_stop.get_token());
  });

  for (int i = 0; i < 400 && !provider->started.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE(provider->started.load(std::memory_order_acquire));

  external_stop.request_stop();
  worker.join();

  REQUIRE_FALSE(result.success);
}

TEST_CASE("harness injects a steering message at the turn boundary",
          "[agent-harness][pi-5]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("first"), text_response("second")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());
  std::vector<std::string> queued = {"turn left instead"};
  harness.set_steering_source([&queued]() -> std::optional<std::string> {
    if (queued.empty()) return std::nullopt;
    std::string m = queued.front();
    queued.erase(queued.begin());
    return m;
  });

  auto result = harness.run("go", {}, "sess-s1");

  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  REQUIRE(result.turns == 2);              // 第 1 轮 respond 后未 settle，带 steering 又跑一轮
  REQUIRE(result.response == "second");
  REQUIRE(provider->requests.size() == 2);

  // 第 2 轮请求里：steering 以 user 消息出现，且紧跟在第 1 轮的 assistant 响应之后
  const auto& msgs = provider->requests[1].messages;
  bool saw_steering = false;
  for (size_t i = 0; i < msgs.size(); ++i) {
    if (msgs[i].role == "user" && msgs[i].content == "turn left instead") {
      saw_steering = true;
      REQUIRE(i > 0);
      REQUIRE(msgs[i - 1].role == "assistant");
      REQUIRE(msgs[i - 1].content == "first");
    }
  }
  REQUIRE(saw_steering);
}

TEST_CASE("harness returns queued messages when the run is cancelled",
          "[agent-harness][pi-6]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("never reached")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());
  harness.set_pending_snapshot(
      [] { return std::vector<std::string>{"queued A", "queued B"}; });

  std::stop_source stop;
  stop.request_stop();
  auto result = harness.run("go", {}, "sess-c1", stop.get_token());

  REQUIRE_FALSE(result.ok);
  REQUIRE(result.stop_reason == "cancelled");
  REQUIRE(result.turns == 0);
  REQUIRE(provider->requests.empty());
  // #6：中止不静默吞掉排队消息 —— 快照回吐给宿主
  REQUIRE(result.pending_messages == std::vector<std::string>{"queued A", "queued B"});
}

TEST_CASE("harness does not report pending messages when the run settles",
          "[agent-harness][pi-6]") {
  auto registry = make_registry();
  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  harness.set_config(native_capable_config());
  harness.set_pending_snapshot(
      [] { return std::vector<std::string>{"should not be reported"}; });

  auto result = harness.run("go", {}, "sess-c2");

  REQUIRE(result.ok);
  REQUIRE(result.stop_reason == "settled");
  // 正常结束 ≠ 中止：快照不参与（那些消息会被下一次 run 正常消费）
  REQUIRE(result.pending_messages.empty());
}

TEST_CASE("chat session injects steering mid-run and keeps follow-ups for the next run",
          "[agent-harness][chat-session][pi-5][pi-6]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true, /*system_prompt=*/"", /*max_turns=*/2);
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"ping"})"),
                      text_response("after steering")};
  fx.session->set_provider(provider);
  fx.session->try_push_steering_for_test("steering msg");
  fx.session->try_push_follow_up_for_test("follow-up msg");

  auto result = fx.session->chat("hello");

  REQUIRE(result.success);
  REQUIRE(result.response == "after steering");
  REQUIRE(result.total_steps == 2);
  // #5：steering 在 turn 边界被注入（作为第 2 轮的 user 消息喂给 provider）
  REQUIRE(provider->requests.size() == 2);
  bool saw_steering = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role == "user" && m.content == "steering msg") saw_steering = true;
  }
  REQUIRE(saw_steering);
  // follow-up **不**在 run 内注入（语义分层：它是下一次 run 的输入）
  bool saw_follow_up = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.content == "follow-up msg") saw_follow_up = true;
  }
  REQUIRE_FALSE(saw_follow_up);
  // 正常 settle ⇒ 无回吐；follow-up 仍留在队列里等下一次输入循环
  REQUIRE(result.pending_messages.empty());
  auto still_queued = fx.session->try_peek_input();
  REQUIRE(still_queued.has_value());
  REQUIRE(still_queued->kind == hydraforge::pdk::QueueKind::FollowUp);
  REQUIRE(still_queued->text == "follow-up msg");
}

TEST_CASE("chat session reports still-queued messages when the run stops early",
          "[agent-harness][chat-session][pi-6]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true, /*system_prompt=*/"", /*max_turns=*/1);
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/echo", R"({"input":"ping"})"),
                      text_response("never reached")};
  fx.session->set_provider(provider);
  fx.session->try_push_steering_for_test("steering msg");
  fx.session->try_push_follow_up_for_test("follow-up msg");

  auto result = fx.session->chat("hello");

  REQUIRE(result.success);
  REQUIRE(result.total_steps == 1);  // max_turns 截断
  // steering 已在 turn 边界被消费；follow-up 原样回吐给宿主
  REQUIRE(result.pending_messages == std::vector<std::string>{"follow-up msg"});
  // 回吐是**只读快照**：队列里仍读得到（ADR-0090 V5「不丢」）
  auto still_queued = fx.session->try_peek_input();
  REQUIRE(still_queued.has_value());
  REQUIRE(still_queued->text == "follow-up msg");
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

TEST_CASE("explicit enable_turn_loop fails fast when no provider is configured (ADR-0095 stage A)",
          "[agent-harness][chat-session][stage-a]") {
  ChatSessionFixture fx(/*enable_turn_loop=*/true);
  // No provider injected: must NOT silently fall back to the legacy loop/run stub.
  auto result = fx.session->chat("hello");

  REQUIRE_FALSE(result.success);
  REQUIRE(result.response.empty());
  REQUIRE(result.response.find("legacy loop response") == std::string::npos);
  REQUIRE(result.error_message.find("turn provider") != std::string::npos);
  REQUIRE(result.error_message.find("enable_turn_loop=false") != std::string::npos);
}

// ────────────────────────────────────────────────────────────────
// 1.4a：暴露度分层在 harness 上的行为（声明集计数 + hidden 拒绝）
// ────────────────────────────────────────────────────────────────
namespace {

void add_tiered_tool(agenticdsl::ToolRegistry& registry, const std::string& name,
                     agenticdsl::ToolExposure exposure) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "tiered " + name;
  meta.domain = "demo";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = exposure;
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", nlohmann::json::object()}};
  registry.register_tool_function(
      name, meta,
      [name](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}, {"ran", name}};
      });
}

}  // namespace

TEST_CASE("harness declares by exposure tier and blocks hidden tool calls",
          "[agent-harness][exposure]") {
  auto registry = make_registry();  // demo/echo 已注册（kDirect）
  add_tiered_tool(registry, "demo/later", agenticdsl::ToolExposure::kDeferred);
  add_tiered_tool(registry, "demo/internal", agenticdsl::ToolExposure::kHidden);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  // 模型直接按名调用 hidden 工具（未声明也能被「幻觉」出来）
  provider->script = {tool_response("c1", "demo/internal", "{}"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/later", "demo/internal"};
  harness.set_config(cfg);

  auto result = harness.run("go", {}, "sess-tier");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 1);

  // 计数（复用 harness.turn.start，不新增事件主题）
  bool counts_seen = false;
  for (const auto& p : cap.payloads) {
    if (!p.contains("tools_declared")) continue;
    REQUIRE(p["tools_declared"].get<int>() == 1);   // 只有 demo/echo 是 direct
    REQUIRE(p["tools_deferred"].get<int>() == 1);   // demo/later 只进索引
    REQUIRE(p["tools_hidden"].get<int>() == 1);     // demo/internal 不外泄
    counts_seen = true;
    break;
  }
  REQUIRE(counts_seen);

  // hidden 调用被拒：回填给模型的 tool 消息里是「未注册」（不暴露 hidden 语义）
  REQUIRE(provider->requests.size() == 2);
  bool rejected = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role == "tool" && m.content.find("not registered") != std::string::npos) {
      rejected = true;
    }
  }
  REQUIRE(rejected);
}

// ────────────────────────────────────────────────────────────────
// 1.4b1：deferred 按需激活（会话级）
//   - deferred 工具不在声明集里，只出现在 system 索引（name + 描述，无 schema）
//   - 模型按名调用 ⇒ 激活并执行；下一轮声明集含其完整 schema
//   - 激活状态跨 run 保持（会话级）
//   - 未注册且非 deferred 的工具不被激活（照旧拒绝）
// ────────────────────────────────────────────────────────────────
namespace {

bool has_tool(const std::vector<agenticdsl::ToolSpec>& specs, const std::string& name) {
  for (const auto& s : specs) {
    if (s.name == name) return true;
  }
  return false;
}

std::string join_messages(const std::vector<agenticdsl::ChatMessage>& msgs) {
  std::string out;
  for (const auto& m : msgs) out += m.role + ":" + m.content + "\n";
  return out;
}

}  // namespace

TEST_CASE("harness activates a deferred tool on first use and exposes its schema next turn",
          "[agent-harness][deferred][activation]") {
  auto registry = make_registry();  // demo/echo（kDirect）
  add_tiered_tool(registry, "demo/later", agenticdsl::ToolExposure::kDeferred);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/later", R"({"input":"x"})"),
                      text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/later"};
  harness.set_config(cfg);

  auto result = harness.run("use the later tool", {}, "sess-deferred");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 1);
  REQUIRE(provider->requests.size() == 2);

  // 第 1 轮：deferred 工具**不在**声明集里，只在 system 索引中（无 schema）
  const auto& first = provider->requests[0];
  REQUIRE(has_tool(first.tools, "demo/echo"));
  REQUIRE_FALSE(has_tool(first.tools, "demo/later"));
  const auto first_text = join_messages(first.messages);
  REQUIRE(first_text.find("demo/later") != std::string::npos);   // 索引里有名字
  REQUIRE(first_text.find("[available tools]") != std::string::npos);

  // 第 2 轮：已激活 ⇒ 进声明集且带完整 schema
  const auto& second = provider->requests[1];
  REQUIRE(has_tool(second.tools, "demo/later"));
  for (const auto& spec : second.tools) {
    if (spec.name != "demo/later") continue;
    REQUIRE(spec.input_schema.is_object());
    REQUIRE(spec.input_schema.contains("type"));
  }

  // 计数：第 1 轮 deferred=1，第 2 轮 deferred=0 / declared=2
  // + 1.4 收尾的 `tools_activated`（提案 AC-6 原本要的三个口径之一）
  std::vector<int> declared_counts;
  std::vector<int> deferred_counts;
  std::vector<int> activated_counts;
  for (const auto& p : cap.payloads) {
    if (!p.contains("tools_declared")) continue;
    declared_counts.push_back(p["tools_declared"].get<int>());
    deferred_counts.push_back(p["tools_deferred"].get<int>());
    // 缺键直接失败而不是静默 0：否则「payload 里根本没这个字段」会伪装成「计数是 0」
    REQUIRE(p.contains("tools_activated"));
    activated_counts.push_back(p["tools_activated"].get<int>());
  }
  REQUIRE(declared_counts.size() == 2);
  REQUIRE(declared_counts[0] == 1);
  REQUIRE(declared_counts[1] == 2);
  REQUIRE(deferred_counts[0] == 1);
  REQUIRE(deferred_counts[1] == 0);
  // 语义（**实测锁定**，不是推断）：第 1 轮请求时尚未激活 ⇒ 0；
  // 模型在第 1 轮按名调用该 deferred 工具 ⇒ 当场进 `activated_` ⇒ 第 2 轮 turn.start 时 = 1。
  // 它与上面 declared 1→2 是同一次激活的两个侧面（正因为已激活，第 2 轮才带完整 schema）。
  // ⚠️ 将来若把激活时机挪到「下一轮请求前」，这条会红 ⇒ 那是语义变更，不是测试坏了。
  REQUIRE(activated_counts.size() == 2);
  REQUIRE(activated_counts[0] == 0);
  REQUIRE(activated_counts[1] == 1);
}

TEST_CASE("harness keeps deferred activation for the whole session",
          "[agent-harness][deferred][session-scope]") {
  auto registry = make_registry();
  add_tiered_tool(registry, "demo/later", agenticdsl::ToolExposure::kDeferred);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/later", "{}"), text_response("a"),
                      text_response("b")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/later"};
  harness.set_config(cfg);

  REQUIRE(harness.run("first", {}, "sess-scope").ok);
  REQUIRE(harness.run("second", {}, "sess-scope").ok);

  REQUIRE(provider->requests.size() == 3);
  // 第 3 次请求（第二次 run 的第 1 轮）仍带 demo/later ⇒ 激活是会话级而非每次 run 重置
  REQUIRE(has_tool(provider->requests[2].tools, "demo/later"));
}

TEST_CASE("harness does not activate an unknown tool", "[agent-harness][deferred][unknown]") {
  auto registry = make_registry();
  add_tiered_tool(registry, "demo/later", agenticdsl::ToolExposure::kDeferred);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/never_registered", "{}"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/later"};
  harness.set_config(cfg);

  auto result = harness.run("go", {}, "sess-unknown");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(result.tool_calls == 1);
  // 未注册且不在索引 ⇒ 不激活：第 2 轮请求里 demo/later 仍不在声明集
  REQUIRE(provider->requests.size() == 2);
  REQUIRE_FALSE(has_tool(provider->requests[1].tools, "demo/later"));
  REQUIRE(has_tool(provider->requests[1].tools, "demo/echo"));
}

// ────────────────────────────────────────────────────────────────
// 1.4b2a：`tool_search` —— harness 内建的检索能力
//   - 有 deferred 时，`tool_search` 出现在 tools 声明里
//   - 检索结果只含名字 + 描述（无 schema），回填给模型
//   - 检索命中后按名调用即激活（闭环）
// ────────────────────────────────────────────────────────────────
TEST_CASE("harness exposes tool_search and returns name-only matches",
          "[agent-harness][tool-search]") {
  auto registry = make_registry();  // demo/echo（kDirect）
  add_tiered_tool(registry, "demo/read_file", agenticdsl::ToolExposure::kDeferred);
  add_tiered_tool(registry, "demo/write_file", agenticdsl::ToolExposure::kDeferred);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {
      tool_response("s1", "tool_search", R"({"query":"read file"})"),
      text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/read_file", "demo/write_file"};
  harness.set_config(cfg);

  auto result = harness.run("find a tool that can read a file", {}, "sess-search");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 2);

  // 第 1 轮：tool_search 与 deferred 工具一起声明给模型
  REQUIRE(has_tool(provider->requests[0].tools, "tool_search"));
  REQUIRE_FALSE(has_tool(provider->requests[0].tools, "demo/read_file"));

  // 检索结果回填：只含名字 + 描述（不含 schema），且命中 read_file
  bool saw_result = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role != "tool") continue;
    if (m.tool_name != "tool_search") continue;
    saw_result = true;
    REQUIRE(m.content.find("demo/read_file") != std::string::npos);
    // 关键词检索：分词命中即算命中（"file" 同时命中 write_file），但**按分数排序**
    // ⇒ 更贴切的 read_file 必须排在前面。
    const auto read_pos = m.content.find("demo/read_file");
    const auto write_pos = m.content.find("demo/write_file");
    REQUIRE(read_pos != std::string::npos);
    if (write_pos != std::string::npos) REQUIRE(read_pos < write_pos);
    REQUIRE(m.content.find("input_schema") == std::string::npos);
  }
  REQUIRE(saw_result);
}

TEST_CASE("harness tool_search hits can be activated by name afterwards",
          "[agent-harness][tool-search][activation]") {
  auto registry = make_registry();
  add_tiered_tool(registry, "demo/read_file", agenticdsl::ToolExposure::kDeferred);

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {
      tool_response("s1", "tool_search", R"({"query":"read_file"})"),
      tool_response("c1", "demo/read_file", R"({"input":"x"})"),
      text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/read_file"};
  harness.set_config(cfg);

  auto result = harness.run("find then use", {}, "sess-search-activate");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 3);
  // 第 2 轮（检索后）仍无 read_file 的 schema；第 3 轮（按名调用激活后）带 schema
  REQUIRE_FALSE(has_tool(provider->requests[1].tools, "demo/read_file"));
  REQUIRE(has_tool(provider->requests[2].tools, "demo/read_file"));
}

// ────────────────────────────────────────────────────────────────
// 1.4b3：model_only 档（模型可见，执行前需审批）
//   - 进声明集（含完整 schema）
//   - 未注入审批门 ⇒ **默认拒绝**（PermissionDenied + end 事件照发）
//   - 注入审批门 ⇒ 由门决定（放行 / 拒绝），门被调用 1 次
// ────────────────────────────────────────────────────────────────
namespace {

void add_model_only_tool(agenticdsl::ToolRegistry& registry, const std::string& name) {
  agenticdsl::ToolMetadata meta{};
  meta.name = name;
  meta.description = "needs approval " + name;
  meta.domain = "demo";
  meta.category = agenticdsl::ToolCategory::ReadOnly;
  meta.min_layer = agenticdsl::LayerProfile::Workflow;
  meta.exposure = agenticdsl::ToolExposure::kModelOnly;
  meta.input_schema = nlohmann::json{{"type", "object"},
                                     {"properties", nlohmann::json::object()}};
  registry.register_tool_function(
      name, meta,
      [name](const std::unordered_map<std::string, std::string>&) {
        return nlohmann::json{{"ok", true}, {"ran", name}};
      });
}

}  // namespace

TEST_CASE("model_only tools are declared but denied without an approval gate",
          "[agent-harness][model-only][approval]") {
  auto registry = make_registry();
  add_model_only_tool(registry, "demo/gated");

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/gated", "{}"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/gated"};
  harness.set_config(cfg);

  auto result = harness.run("use the gated tool", {}, "sess-gated");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(provider->requests.size() == 2);
  // 模型可见：声明集里带完整 schema
  REQUIRE(has_tool(provider->requests[0].tools, "demo/gated"));

  // 但被拒绝：回填给模型的 tool 消息含 PermissionDenied
  bool denied = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role == "tool" && m.content.find("PermissionDenied") != std::string::npos) denied = true;
  }
  REQUIRE(denied);

  // 计数：声明集里有 1 个需审批工具
  bool counted = false;
  for (const auto& p : cap.payloads) {
    if (!p.contains("tools_model_only")) continue;
    REQUIRE(p["tools_model_only"].get<int>() == 1);
    counted = true;
    break;
  }
  REQUIRE(counted);
}

TEST_CASE("model_only tool call is gated by the injected approval gate",
          "[agent-harness][model-only][approval]") {
  auto registry = make_registry();
  add_model_only_tool(registry, "demo/gated");

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/gated", "{}"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/gated"};
  harness.set_config(cfg);

  int gate_calls = 0;
  harness.set_approval_gate([&gate_calls](const agenticdsl::ToolCall&,
                                         const agenticdsl::ToolMetadata& meta) {
    ++gate_calls;
    return meta.name == "demo/gated";  // 放行
  });

  auto result = harness.run("use the gated tool", {}, "sess-gated-ok");
  cap.drain();

  REQUIRE(result.ok);
  REQUIRE(gate_calls == 1);   // 审批门被调用恰好 1 次
  // 放行 ⇒ 工具真的跑了（回填消息里是工具自己的输出）
  bool executed = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role == "tool" && m.content.find("ran") != std::string::npos) executed = true;
  }
  REQUIRE(executed);
}

TEST_CASE("model_only tool call is rejected when the approval gate refuses",
          "[agent-harness][model-only][approval]") {
  auto registry = make_registry();
  add_model_only_tool(registry, "demo/gated");

  EventCapture cap;
  auto provider = std::make_shared<ScriptedTurnProvider>();
  provider->script = {tool_response("c1", "demo/gated", "{}"), text_response("done")};

  AgentHarness harness(registry, cap.bus.get());
  harness.set_provider(provider);
  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.tools = {"demo/echo", "demo/gated"};
  harness.set_config(cfg);
  harness.set_approval_gate([](const agenticdsl::ToolCall&, const agenticdsl::ToolMetadata&) {
    return false;  // 拒绝
  });

  auto result = harness.run("use the gated tool", {}, "sess-gated-deny");
  cap.drain();

  REQUIRE(result.ok);
  bool denied = false;
  for (const auto& m : provider->requests[1].messages) {
    if (m.role == "tool" && m.content.find("PermissionDenied") != std::string::npos) denied = true;
  }
  REQUIRE(denied);
}
