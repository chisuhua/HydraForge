// examples/pdk_chat_demo/tests/test_tool_model_router.cpp
// 功能描述：宿主侧路由接线（Phase 4.2 / Pi #47）—— `model_router/*` **工具**适配成 IModelRouter。
//
// 为什么需要它：路由策略的实现在 PDK 插件里（`pdk/model_router/*_strategy/*.h` 是插件内部头，
// 宿主 include 它会违反架构文档 §2.4 R1）⇒ 宿主必须经**工具**复用同一实现。
// 本文件锁住适配层：候选编码 → 工具调用 → `model_id` 解析 → 错误传播 → 与 engine 的接线。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include <agenticdsl/contract/model_catalog.h>
#include <agenticdsl/pdk/model_router.h>
#include <common/llm/routing_provider.h>
#include <common/tools/registry.h>
#include <core/engine.h>
#include <tools/tool_model_router.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

using namespace agenticdsl;

namespace {

ToolMetadata read_only_meta(const std::string& name, const std::string& domain) {
  return ToolMetadata{.name = name,
                      .description = "test router tool",
                      .domain = domain,
                      .category = ToolCategory::ReadOnly,
                      .min_layer = LayerProfile::Workflow,
                      .approval = ApprovalPolicy{},
                      .allowed_layers = {LayerProfile::Workflow}};
}

/// 注册一个「回显第一个候选」的路由工具（模拟插件策略：只做选择，不派发）。
void register_echo_router(ToolRegistry& reg, const std::string& name) {
  reg.register_tool_function(
      name, read_only_meta(name, "model_router"),
      [](const std::unordered_map<std::string, std::string>& args_map) -> nlohmann::json {
        nlohmann::json args;
        for (const auto& [k, v] : args_map) {
          if (!v.empty() && (v.front() == '[' || v.front() == '{')) {
            try {
              args[k] = nlohmann::json::parse(v);
            } catch (...) {
              args[k] = v;
            }
          } else {
            args[k] = v;
          }
        }
        if (!args.contains("candidates") || !args["candidates"].is_array() ||
            args["candidates"].empty()) {
          return nlohmann::json{{"error", "no candidates"},
                                {"code", 0}};
        }
        return nlohmann::json{{"model_id", args["candidates"][0]["model_id"]},
                              {"router", "cost"}};
      });
}

/// 注册一个总是报错的路由工具（验证错误传播）。
void register_failing_router(ToolRegistry& reg, const std::string& name) {
  reg.register_tool_function(
      name, read_only_meta(name, "model_router"),
      [](const std::unordered_map<std::string, std::string>&) -> nlohmann::json {
        return nlohmann::json{{"error", "no model satisfies constraints"}, {"code", 0}};
      });
}

class RecordingProvider : public ILLMProvider {
 public:
  std::string last_model;
  int calls = 0;

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                     std::stop_token) override {
    last_model = req.params.model;
    ++calls;
    GenerationResult r;
    r.text = "ok";
    r.prompt_tokens = 1;
    r.completion_tokens = 1;
    return r;
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ILLMProvider::ModelInfo> available_models() const override {
    ILLMProvider::ModelInfo mi;
    mi.name = "deepseek-chat";
    mi.provider = "deepseek";
    mi.capabilities = {ILLMProvider::ModelCapability::Chat};
    return {mi};
  }
};

pdk::RoutingContext ctx() {
  pdk::RoutingContext c;
  c.task_type = "completion";
  return c;
}

std::vector<pdk::ModelCapability> two_candidates() {
  pdk::ModelCapability a;
  a.model_id = "deepseek-chat";
  pdk::ModelCapability b;
  b.model_id = "deepseek-reasoner";
  return {a, b};
}

}  // namespace

TEST_CASE("tool-model-router: candidates are encoded and the model_id is parsed",
          "[model-routing][pi-47]") {
  ToolRegistry registry;
  register_echo_router(registry, "model_router/cost");

  pdk_chat_demo::ToolModelRouter router(registry, "model_router/cost");
  REQUIRE(router.name() == "cost");  // 策略名写进 RoutingOutcome.state
  REQUIRE(router.route(ctx(), two_candidates()) == "deepseek-chat");
}

TEST_CASE("tool-model-router: a router error becomes a ModelRoutingError",
          "[model-routing][pi-47]") {
  ToolRegistry registry;
  register_failing_router(registry, "model_router/cost");

  pdk_chat_demo::ToolModelRouter router(registry, "model_router/cost");
  REQUIRE_THROWS_AS(router.route(ctx(), two_candidates()),
                    pdk::ModelRoutingError);
}

TEST_CASE("tool-model-router: engine wiring dispatches the physical model",
          "[model-routing][pi-47][hc-1]") {
  ToolRegistry registry;
  register_echo_router(registry, "model_router/cost");

  DSLEngine engine;
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  auto router = std::make_shared<pdk_chat_demo::ToolModelRouter>(registry, "model_router/cost");
  engine.set_provider_wrapper(
      make_routing_wrapper(std::move(router), builtin_virtual_models()));
  engine.set_llm_provider(std::move(downstream));

  GenerationRequest req;
  req.prompt = "hi";
  req.params.model = "auto-chat";  // 虚拟模型
  const auto result = engine.get_llm_provider()->generate(req, {});

  REQUIRE(result.has_value());
  // 下游收到的是**物理**模型（auto-chat 的候选里、provider 能服务的那个）。
  REQUIRE(observed->last_model == "deepseek-chat");
  REQUIRE(result->routing.virtual_model == "auto-chat");
  REQUIRE(result->routing.physical_model == "deepseek-chat");
  REQUIRE(result->routing.reason == "user");
  REQUIRE(result->routing.state == "cost");
}
