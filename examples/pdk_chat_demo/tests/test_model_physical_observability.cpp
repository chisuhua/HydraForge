// examples/pdk_chat_demo/tests/test_model_physical_observability.cpp
// 功能描述：Phase 4.2 / Pi #48 / #50 —— **实际派发的物理模型**的可观测性守卫。
//
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/
//          design.md D5（五跳落点）/ tasks.md T4.1–T4.6
//
// 锁定 6 件事（缺一即红）：
//  1. **assistant 消息**含物理模型（harness 折叠后的 assistant 消息）；
//  2. **每轮 usage entry**（会话 jsonl）含物理模型 + 路由原因；
//  3. **`model.response` 扩展事件载荷**含物理模型（+ 虚拟模型 + 原因）；
//  4. **未装配路由** ⇒ 消息**无** model 字段（逐字等价）；
//  5. **哨兵值拷贝完整性（HC-4）**：所有字段非默认的 `GenerationResult` 过**真实
//     `TurnProviderAdapter`** ⇒ 逐字段断言（防未来加字段漏拷）；
//     **禁止 mock `ITurnProvider`**（那会绕过适配器 ⇒ 漏拷不可见）；
//  6. **legacy 路径**（`enable_turn_loop=false`）产出的 assistant **无** model 字段
//     （遗留口径防漂移）。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include "agent_harness.h"

#include <agenticdsl/contract/illm_turn.h>
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/llm_protocol.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/extensions/extension_registry.h>
#include <common/llm/llm_types.h>
#include <common/llm/turn_provider_adapter.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <core/session_manager.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

using namespace agenticdsl;
using hydraforge::pdk::AgentHarness;
using hydraforge::pdk::HarnessConfig;

namespace {

class TempDir {
 public:
  explicit TempDir(const std::string& prefix = "hf_obs_") {
    auto t = std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = std::filesystem::temp_directory_path() / (prefix + std::to_string(t));
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

/// 返回**带路由结果**的 turn provider（harness 契约面）。
class RoutedTurnProvider : public ITurnProvider {
 public:
  RoutingOutcome routing;
  std::string text = "routed reply";

  TurnResponse generate(const TurnRequest&, std::stop_token) override {
    TurnResponse resp;
    resp.ok = true;
    resp.text = text;
    resp.finish_reason = "stop";
    resp.usage.prompt_tokens = 7;
    resp.usage.completion_tokens = 11;
    resp.usage.estimated = false;
    resp.routing = routing;
    return resp;
  }
};

/// L1 provider（**真实 ILLMProvider**，供 TurnProviderAdapter 使用 ⇒ 不 mock ITurnProvider）。
class SentinelProvider : public ILLMProvider {
 public:
  GenerationResult sentinel;

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest&,
                                                     std::stop_token) override {
    return sentinel;
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ILLMProvider::ModelInfo> available_models() const override { return {}; }
};

/// legacy `loop/run` 工具（`enable_turn_loop=false` 时走这条路径）。
void register_mock_loop_run(ToolRegistry& reg) {
  reg.register_tool_function(
      "loop/run",
      ToolMetadata{
          .name = "loop/run",
          .description = "mock loop/run for test",
          .domain = "loop",
          .category = ToolCategory::Execute,
          .min_layer = LayerProfile::Workflow,
          .approval = ApprovalPolicy{
              .requires_approval_in_plan = false,
              .requires_approval_in_agent = true,
              .requires_approval_in_yolo = false,
              .force_approval_always = false},
          .allowed_layers = {LayerProfile::Workflow}},
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json{{"ok", true},
                              {"success", true},
                              {"response", "legacy reply"},
                              {"steps", 1},
                              {"tokens_used", 5},
                              {"cost_usd", 0.0}};
      });
}

std::vector<nlohmann::json> read_entries(const std::filesystem::path& file) {
  std::vector<nlohmann::json> out;
  std::ifstream in(file);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    try {
      out.push_back(nlohmann::json::parse(line));
    } catch (...) {
    }
  }
  return out;
}

RoutingOutcome routed_outcome() {
  RoutingOutcome r;
  r.physical_model = "deepseek-chat";
  r.virtual_model = "auto-chat";
  r.reason = "user";
  r.state = "cost";
  return r;
}

}  // namespace

TEST_CASE("observability: the assistant message records the physical model",
          "[model-observability][pi-48]") {
  DSLEngine engine;
  AgentHarness harness(engine.get_tool_registry(), nullptr);
  auto provider = std::make_shared<RoutedTurnProvider>();
  provider->routing = routed_outcome();
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;  // ADR-0091 §二.7.4：未填 ⇒ run 启动即 fail-fast
  cfg.model = "auto-chat";  // 请求的是**虚拟**模型
  harness.set_config(cfg);
  const auto result = harness.run("hi", {}, "sess-1");

  REQUIRE(result.ok);
  REQUIRE(result.messages.size() == 1);
  // assistant 消息记录的是**物理**模型（不是请求的虚拟名）。
  REQUIRE(result.messages[0].model == "deepseek-chat");
  REQUIRE(result.routing.physical_model == "deepseek-chat");
  REQUIRE(result.routing.virtual_model == "auto-chat");
  REQUIRE(result.routing.reason == "user");
}

TEST_CASE("observability: without routing the assistant message has no model field",
          "[model-observability][pi-48]") {
  DSLEngine engine;
  AgentHarness harness(engine.get_tool_registry(), nullptr);
  auto provider = std::make_shared<RoutedTurnProvider>();
  provider->routing = RoutingOutcome{};  // 未装配路由 ⇒ 全空
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.model = "gpt-4o-mini";
  harness.set_config(cfg);
  const auto result = harness.run("hi", {}, "sess-1");

  REQUIRE(result.ok);
  REQUIRE(result.messages.size() == 1);
  // 未装配路由 ⇒ **不写** model（逐字等价）。
  REQUIRE(result.messages[0].model.empty());
}

TEST_CASE("observability: the model.response event carries the physical model",
          "[model-observability][pi-48]") {
  ExtensionRegistry registry;
  nlohmann::json captured;
  bool hit = false;
  registry.subscribe_extension_event("model.response",
                                     [&](ExtensionEvent& ev) {
                                       captured = ev.payload;
                                       hit = true;
                                     });

  DSLEngine engine;
  AgentHarness harness(engine.get_tool_registry(), nullptr);
  auto provider = std::make_shared<RoutedTurnProvider>();
  provider->routing = routed_outcome();
  harness.set_provider(provider);

  HarnessConfig cfg;
  cfg.supports_native_tool_calls = true;
  cfg.extension_registry = &registry;
  cfg.model = "auto-chat";
  harness.set_config(cfg);
  const auto result = harness.run("hi", {}, "sess-1");

  REQUIRE(result.ok);
  REQUIRE(hit);
  REQUIRE(captured.contains("physical_model"));
  REQUIRE(captured["physical_model"] == "deepseek-chat");
  REQUIRE(captured["virtual_model"] == "auto-chat");
  REQUIRE(captured["reason"] == "user");
}

TEST_CASE("observability: the usage entry carries the physical model and reason",
          "[model-observability][pi-48][pi-50]") {
  TempDir tmp;
  SessionManager sm(tmp.path());
  sm.open("obs-usage");

  auto bus = std::make_shared<InMemoryBus>();
  auto registry = std::make_unique<ToolRegistry>();
  auto engine = std::make_unique<DSLEngine>(std::vector<ParsedGraph>{});
  engine->set_interaction_bus(bus);

  hydraforge::pdk::AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = true;
  agent_cfg.provider = "deepseek";
  agent_cfg.model = "auto-chat";

  hydraforge::pdk::SessionConfig session_cfg;
  session_cfg.persist_dir = tmp.path().string();

  hydraforge::pdk::ChatSession session(engine.get(), bus, registry.get(), agent_cfg, session_cfg,
                      /*cancellation_registry=*/nullptr, /*timer=*/nullptr,
                      /*input_source=*/nullptr, /*logger=*/nullptr, /*session_manager=*/&sm);

  auto provider = std::make_shared<RoutedTurnProvider>();
  provider->routing = routed_outcome();
  session.set_provider(provider);
  session.set_model_capabilities(true);

  const auto result = session.chat("hi");
  REQUIRE(result.success);
  REQUIRE(result.total_tokens == 18);  // 7 + 11
  REQUIRE(result.routing.physical_model == "deepseek-chat");
  REQUIRE(result.routing.reason == "user");

  // 会话 jsonl 里��� usage entry 承载物理模型 + 路由原因。
  const std::filesystem::path jsonl = tmp.path() / "obs-usage.jsonl";
  REQUIRE(std::filesystem::exists(jsonl));
  bool found = false;
  for (const auto& entry : read_entries(jsonl)) {
    if (entry.value("type", "") != "usage") continue;
    found = true;
    INFO(entry.dump());
    // ⚠️ session entry 的载荷在 `meta` 下（ADR-0079 的 entry 形状）。
    const auto& meta = entry.at("meta");
    REQUIRE(meta.contains("physical_model"));
    REQUIRE(meta["physical_model"] == "deepseek-chat");
    REQUIRE(meta.contains("routing"));
    REQUIRE(meta["routing"]["reason"] == "user");
    REQUIRE(meta["routing"]["virtual_model"] == "auto-chat");
    // `model` 仍是**请求的**模型名（虚拟名）⇒ 实际派发看 physical_model。
    REQUIRE(meta["model"] == "auto-chat");
  }
  REQUIRE(found);
}

TEST_CASE("observability: the real adapter copies every routing field (HC-4)",
          "[model-observability][pi-48][hc-4]") {
  // **不 mock ITurnProvider**：走真实 `TurnProviderAdapter`（L1→L3）⇒
  //    若适配器漏拷某个字段，这里必红。
  SentinelProvider provider;
  provider.sentinel.text = "sentinel text";
  provider.sentinel.prompt_tokens = 13;
  provider.sentinel.completion_tokens = 29;
  provider.sentinel.finish_reason = "length";
  ToolCall call;
  call.id = "call-1";
  call.name = "demo/echo";
  call.arguments = "{\"text\":\"hi\"}";
  provider.sentinel.tool_calls.push_back(call);
  provider.sentinel.routing = routed_outcome();

  TurnProviderAdapter adapter(provider);
  TurnRequest req;
  ChatMessage user;
  user.role = "user";
  user.content = "hi";
  req.messages.push_back(user);

  const TurnResponse resp = adapter.generate(req, {});
  REQUIRE(resp.ok);
  REQUIRE(resp.text == "sentinel text");
  REQUIRE(resp.finish_reason == "length");
  REQUIRE(resp.tool_calls.size() == 1);
  REQUIRE(resp.tool_calls[0].name == "demo/echo");
  REQUIRE(resp.usage.prompt_tokens == 13);
  REQUIRE(resp.usage.completion_tokens == 29);
  REQUIRE_FALSE(resp.usage.estimated);
  // 路由字段逐个断言（漏一个就红）。
  REQUIRE(resp.routing.physical_model == "deepseek-chat");
  REQUIRE(resp.routing.virtual_model == "auto-chat");
  REQUIRE(resp.routing.reason == "user");
  REQUIRE(resp.routing.state == "cost");
}

TEST_CASE("observability: the legacy path writes no model field",
          "[model-observability][pi-48]") {
  TempDir tmp;
  SessionManager sm(tmp.path());
  sm.open("obs-legacy");

  auto bus = std::make_shared<InMemoryBus>();
  auto registry = std::make_unique<ToolRegistry>();
  register_mock_loop_run(*registry);
  auto engine = std::make_unique<DSLEngine>(std::vector<ParsedGraph>{});
  engine->set_interaction_bus(bus);

  hydraforge::pdk::AgentConfig agent_cfg;
  agent_cfg.enable_turn_loop = false;  // ← legacy `loop/run` 路径
  agent_cfg.provider = "mock";
  agent_cfg.model = "mock-llm-v1";

  hydraforge::pdk::SessionConfig session_cfg;
  session_cfg.persist_dir = tmp.path().string();

  hydraforge::pdk::ChatSession session(engine.get(), bus, registry.get(), agent_cfg, session_cfg,
                      /*cancellation_registry=*/nullptr, /*timer=*/nullptr,
                      /*input_source=*/nullptr, /*logger=*/nullptr, /*session_manager=*/&sm);

  const auto result = session.chat("hi");
  REQUIRE(result.success);
  // legacy 路径不携带 `TurnResponse` ⇒ **没有**物理模型可写 ⇒ 路由结果全空。
  REQUIRE(result.routing.physical_model.empty());
  REQUIRE(result.routing.virtual_model.empty());

  // 会话 jsonl 里的 assistant 消息**无** `model` 键（遗留口径）。
  const std::filesystem::path jsonl = tmp.path() / "obs-legacy.jsonl";
  REQUIRE(std::filesystem::exists(jsonl));
  for (const auto& entry : read_entries(jsonl)) {
    if (entry.value("type", "") != "message") continue;
    const auto& payload = entry.contains("message") ? entry["message"] : entry;
    if (payload.value("role", "") != "assistant") continue;
    INFO(entry.dump());
    REQUIRE_FALSE(payload.contains("model"));
  }
}
