// tests/test_model_virtual_routing.cpp
// 功能描述：Phase 4.2 / Pi #47 #48 —— 虚拟模型路由（装配层 + 装饰器）单元测试
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/design.md D4 / D4.1 / D4.2
// 覆盖：虚拟模型命中 ⇒ 实际派发物理模型 / 非虚拟透传 / 无候选可读失败 /
//       候选能力异质被拒 / 虚拟撞物理 id 被拒 / 全 opt-in 装饰链不撞上限 /
//       HC-1 双装配点（set_llm_provider + 构造函数默认链）/ 内置表自检（HC-3）
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/inmemory_bus.h"
#include "agenticdsl/contract/model_catalog.h"
#include "agenticdsl/pdk/model_router.h"
#include "pdk/model_router/cost_strategy/cost_router.h"  // 真实 cost 策略（header-only）
#include "common/llm/routing_provider.h"
#include "core/engine.h"

#include <exception>
#include <memory>
#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

/// 记录下游收到的 model（**唯一**能证明「实际派发的是物理模型」的证据）。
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

  std::vector<ILLMProvider::ModelInfo> available_models() const override { return {}; }
};

/// 选第一个候选的策略（`IModelRouter` 的最小实现，不依赖 PDK plugin）。
class FirstCandidateRouter : public pdk::IModelRouter {
 public:
  std::string route(const pdk::RoutingContext&,
                    const std::vector<pdk::ModelCapability>& candidates) override {
    if (candidates.empty()) {
      throw pdk::ModelRoutingError(pdk::ModelRoutingError::Code::NoViableModel,
                                   "no candidates");
    }
    return candidates.front().model_id;
  }
  std::string name() const override { return "first"; }
};

/// 上报能力表的 provider（装配期校验需要真实的物理 id 集与工具调用能力）。
class CapabilityReportingProvider : public ILLMProvider {
 public:
  std::vector<ILLMProvider::ModelInfo> models;

  explicit CapabilityReportingProvider(std::vector<ILLMProvider::ModelInfo> m)
      : models(std::move(m)) {}

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest&,
                                                     std::stop_token) override {
    GenerationResult r;
    r.text = "ok";
    return r;
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                     std::stop_token) override {
    return nullptr;
  }
  std::vector<ILLMProvider::ModelInfo> available_models() const override { return models; }
};

/// 选**最后一个**候选的策略（用于验证「不可服务的候选不会进入选择集」）。
class LastCandidateRouter : public pdk::IModelRouter {
 public:
  std::string route(const pdk::RoutingContext&,
                    const std::vector<pdk::ModelCapability>& candidates) override {
    if (candidates.empty()) {
      throw pdk::ModelRoutingError(pdk::ModelRoutingError::Code::NoViableModel,
                                   "no candidates");
    }
    return candidates.back().model_id;
  }
  std::string name() const override { return "last"; }
};

/// 返回表外模型（用于「拒绝派发到未声明的模型」）。
class RogueRouter : public pdk::IModelRouter {
 public:
  std::string route(const pdk::RoutingContext&,
                    const std::vector<pdk::ModelCapability>&) override {
    return "some-unlisted-model";
  }
  std::string name() const override { return "rogue"; }
};

VirtualModelCatalog one_entry(const std::string& id, std::vector<std::string> candidates) {
  VirtualModelCatalog c;
  VirtualModelDescriptor v;
  v.id = id;
  v.candidates = std::move(candidates);
  c.entries.push_back(std::move(v));
  return c;
}

GenerationRequest request_for(const std::string& model) {
  GenerationRequest req;
  req.prompt = "hi";
  req.params.model = model;
  return req;
}

}  // namespace

TEST_CASE("routing: virtual model dispatches the physical candidate", "[model-routing][pi-47]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat", "gpt-4o-mini"}));
  const auto result = provider.generate(request_for("auto-chat"), {});

  REQUIRE(result.has_value());
  // ① 下游看到的是**物理**模型名（不是虚拟名）。
  REQUIRE(observed->last_model == "deepseek-chat");
  REQUIRE(observed->calls == 1);
  // ② 路由结果随响应返回。
  REQUIRE(result->routing.physical_model == "deepseek-chat");
  REQUIRE(result->routing.virtual_model == "auto-chat");
  REQUIRE(result->routing.reason == "user");
}

TEST_CASE("routing: non-virtual model passes through unchanged",
          "[model-routing][pi-47]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat"}));
  const auto result = provider.generate(request_for("gpt-4o-mini"), {});

  REQUIRE(result.has_value());
  REQUIRE(observed->last_model == "gpt-4o-mini");
  REQUIRE(result->routing.physical_model == "gpt-4o-mini");
  REQUIRE(result->routing.virtual_model.empty());
  REQUIRE(result->routing.reason == "direct");
}

TEST_CASE("routing: virtual model without candidates fails readably",
          "[model-routing][pi-47]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-empty", {}));
  const auto result = provider.generate(request_for("auto-empty"), {});

  REQUIRE_FALSE(result.has_value());
  // 不静默回退 ⇒ 下游一次都没被调用。
  REQUIRE(observed->calls == 0);
  INFO(result.error().message);
  REQUIRE(result.error().message.find("auto-empty") != std::string::npos);
  REQUIRE(result.error().message.find("no candidate served") != std::string::npos);
}

TEST_CASE("routing: router returning a non-candidate is rejected",
          "[model-routing][pi-47]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<RogueRouter>(),
                           one_entry("auto-chat", {"deepseek-chat"}));
  const auto result = provider.generate(request_for("auto-chat"), {});

  REQUIRE_FALSE(result.has_value());
  REQUIRE(observed->calls == 0);
  INFO(result.error().message);
  REQUIRE(result.error().message.find("some-unlisted-model") != std::string::npos);
  REQUIRE(result.error().message.find("auto-chat") != std::string::npos);
}

TEST_CASE("routing: heterogeneous tool-use candidates are rejected at load time",
          "[model-routing][pi-47]") {
  const auto catalog = one_entry("auto-mixed", {"gpt-4o-mini", "deepseek-chat"});
  const auto tool_use = [](const std::string& id) -> std::optional<bool> {
    if (id == "gpt-4o-mini") return true;
    if (id == "deepseek-chat") return false;
    return std::nullopt;
  };
  const auto issues = validate_virtual_models(catalog, tool_use);
  REQUIRE(issues.size() == 1);
  REQUIRE(issues[0].id == "auto-mixed");
  REQUIRE(issues[0].message.find("gpt-4o-mini") != std::string::npos);
  REQUIRE(issues[0].message.find("deepseek-chat") != std::string::npos);
}

TEST_CASE("routing: built-in virtual table passes its own validation (HC-3)",
          "[model-routing][pi-47]") {
  const auto& builtin = builtin_virtual_models();
  REQUIRE(validate_virtual_models(builtin).empty());
  for (const auto& v : builtin.entries) {
    INFO("virtual=" << v.id);
    REQUIRE_FALSE(is_builtin_physical_id(v.id));
    REQUIRE_FALSE(v.candidates.empty());
    // 每个候选必须在物理目录里 —— 否则路由会派发到目录查不到的 id（窗口/价格全默认）。
    for (const auto& candidate : v.candidates) {
      const auto desc = lookup_model(candidate);
      REQUIRE(desc.id == candidate);
      REQUIRE(desc.source == ModelCatalogSource::Static);
    }
  }
}

TEST_CASE("routing: engine wraps the outermost layer on the set_llm_provider path (HC-1)",
          "[model-routing][pi-47][hc-1]") {
  DSLEngine engine;
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  engine.set_provider_wrapper(make_routing_wrapper(
      std::make_shared<FirstCandidateRouter>(),
      one_entry("auto-chat", {"deepseek-chat", "gpt-4o-mini"})));
  engine.set_llm_provider(std::move(downstream));

  // 装配点是 set_llm_provider（demo / 生产主路径），wrapper 必须也在。
  REQUIRE(dynamic_cast<RoutingProvider*>(engine.get_llm_provider()) != nullptr);

  const auto result = engine.get_llm_provider()->generate(request_for("auto-chat"), {});
  REQUIRE(result.has_value());
  REQUIRE(observed->last_model == "deepseek-chat");
  REQUIRE(result->routing.virtual_model == "auto-chat");
}

TEST_CASE("routing: engine default (ctor) chain is wrapped when the wrapper arrives later",
          "[model-routing][pi-47][hc-1]") {
  DSLEngine engine;  // 构造函数已建默认 mock provider 链
  REQUIRE(dynamic_cast<RoutingProvider*>(engine.get_llm_provider()) == nullptr);

  engine.set_provider_wrapper(
      make_routing_wrapper(std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-mock", {"mock-llm-v1"})));

  // 晚到注入必须立刻套上（ctor 装配点覆盖）。
  REQUIRE(dynamic_cast<RoutingProvider*>(engine.get_llm_provider()) != nullptr);
}

TEST_CASE("routing: no wrapper injected leaves the chain untouched",
          "[model-routing][pi-47][hc-1]") {
  DSLEngine engine;
  // 空 wrapper（router == nullptr）⇒ make_routing_wrapper 返回空 function ⇒ 不包装。
  engine.set_provider_wrapper(make_routing_wrapper(nullptr, one_entry("auto-chat", {"x"})));
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();
  engine.set_llm_provider(std::move(downstream));

  REQUIRE(dynamic_cast<RoutingProvider*>(engine.get_llm_provider()) == nullptr);
  const auto result = engine.get_llm_provider()->generate(request_for("gpt-4o-mini"), {});
  REQUIRE(result.has_value());
  REQUIRE(observed->last_model == "gpt-4o-mini");
  REQUIRE(result->routing.physical_model.empty());  // 未装配 ⇒ 不填路由字段
}

TEST_CASE("routing: full opt-in decorator chain still accepts the routing layer",
          "[model-routing][pi-47][hc-1]") {
  DSLEngine engine;
  engine.set_interaction_bus(std::make_shared<InMemoryBus>());
  engine.set_compliance_enabled(true);
  engine.set_rate_limit_enabled(true, 100000);

  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  engine.set_provider_wrapper(make_routing_wrapper(
      std::make_shared<FirstCandidateRouter>(), one_entry("auto-chat", {"deepseek-chat"})));

  // 4 个 decorator 槽已占满 ⇒ RoutingProvider 若进 wrap_chain 会抛 DecoratorChainTooDeep。
  REQUIRE_NOTHROW(engine.set_llm_provider(std::move(downstream)));

  const auto result = engine.get_llm_provider()->generate(request_for("auto-chat"), {});
  REQUIRE(result.has_value());
  // 最外层仍然是路由 ⇒ 内层（CostTracking 等）看到物理名。
  REQUIRE(observed->last_model == "deepseek-chat");
  REQUIRE(result->routing.physical_model == "deepseek-chat");
}

TEST_CASE("routing: heterogeneous candidates are rejected at assembly time",
          "[model-routing][pi-47]") {
  // provider 能力表：gpt-4o-mini 支持工具、deepseek-chat 不支持 ⇒ 异质 ⇒ 必须拒绝装配。
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "gpt-4o-mini";
  a.capabilities = {ILLMProvider::ModelCapability::Chat,
                    ILLMProvider::ModelCapability::ToolUse};
  ILLMProvider::ModelInfo b;
  b.name = "deepseek-chat";
  b.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);
  models.push_back(b);

  DSLEngine engine;
  engine.set_provider_wrapper(make_routing_wrapper(
      std::make_shared<FirstCandidateRouter>(),
      one_entry("auto-mixed", {"gpt-4o-mini", "deepseek-chat"})));

  // 装配期错误（加载期失败）⇒ set_llm_provider 抛出可读错误。
  std::string message;
  bool threw = false;
  try {
    engine.set_llm_provider(std::make_unique<CapabilityReportingProvider>(models));
  } catch (const std::exception& e) {
    threw = true;
    message = e.what();
  }
  REQUIRE(threw);
  INFO(message);
  REQUIRE(message.find("auto-mixed") != std::string::npos);
  REQUIRE(message.find("gpt-4o-mini") != std::string::npos);
  REQUIRE(message.find("deepseek-chat") != std::string::npos);
}

TEST_CASE("routing: virtual id colliding with a runtime physical id fails assembly",
          "[model-routing][pi-47]") {
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "auto-chat";  // provider 宣告的物理模型与虚拟 id 同名
  a.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);

  DSLEngine engine;
  engine.set_provider_wrapper(make_routing_wrapper(
      std::make_shared<FirstCandidateRouter>(), one_entry("auto-chat", {"gpt-4o-mini"})));

  std::string message;
  bool threw = false;
  try {
    engine.set_llm_provider(std::make_unique<CapabilityReportingProvider>(models));
  } catch (const std::exception& e) {
    threw = true;
    message = e.what();
  }
  REQUIRE(threw);
  INFO(message);
  REQUIRE(message.find("auto-chat") != std::string::npos);
  REQUIRE(message.find("physical") != std::string::npos);
}

TEST_CASE("routing: virtual models are discoverable in available_models()",
          "[model-routing][pi-47]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat"}));
  const auto models = provider.available_models();

  bool found = false;
  for (const auto& mi : models) {
    if (mi.name != "auto-chat") continue;
    found = true;
    REQUIRE(mi.provider == "virtual");
    // capabilities 必须留空 ⇒ 不污染 ADR-0091 的能力位投影（native_tool_capability）。
    REQUIRE(mi.capabilities.empty());
  }
  REQUIRE(found);
  // 下游的模型表**原样保留**（不吞掉物理模型）。
  REQUIRE(observed->calls == 0);
}

TEST_CASE("routing: routing outcome carries the policy name as state",
          "[model-routing][pi-47][pi-47-state]") {
  auto downstream = std::make_unique<RecordingProvider>();
  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat"}));
  const auto result = provider.generate(request_for("auto-chat"), {});
  REQUIRE(result.has_value());
  // `reason` = 谁触发路由；`state` = 当期生效的路由策略 ⇒ 两者正交。
  REQUIRE(result->routing.reason == "user");
  REQUIRE(result->routing.state == "first");
}

TEST_CASE("routing: candidates the downstream cannot serve are excluded",
          "[model-routing][pi-47]") {
  // 下游只服务 deepseek-chat（provider 家族 = deepseek）⇒ gpt-4o-mini（openai 家族）
  // **不得**进入候选集 ⇒ 绝不会被发到 deepseek 端点（否则 provider 400）。
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "deepseek-chat";
  a.provider = "deepseek";
  a.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);

  auto downstream = std::make_unique<CapabilityReportingProvider>(models);
  CapabilityReportingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream), std::make_shared<LastCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat", "gpt-4o-mini"}));
  const auto result = provider.generate(request_for("auto-chat"), {});

  REQUIRE(result.has_value());
  REQUIRE(observed->models.size() == 1);
  // 策略想选最后一个（gpt-4o-mini）⇒ 但它不可服务 ⇒ 只能落到 deepseek-chat。
  REQUIRE(result->routing.physical_model == "deepseek-chat");
  REQUIRE(result->routing.physical_model != "gpt-4o-mini");
}

TEST_CASE("routing: no servable candidate fails readably without calling downstream",
          "[model-routing][pi-47]") {
  // 下游只服务 mock-llm-v1（mock 家族）⇒ 虚拟条目里的 deepseek-chat 不可服务。
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "mock-llm-v1";
  a.provider = "mock";
  a.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);

  auto downstream = std::make_unique<CapabilityReportingProvider>(models);

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-chat", {"deepseek-chat"}));
  const auto result = provider.generate(request_for("auto-chat"), {});

  REQUIRE_FALSE(result.has_value());
  INFO(result.error().message);
  REQUIRE(result.error().message.find("auto-chat") != std::string::npos);
  REQUIRE(result.error().message.find("no candidate served") != std::string::npos);
  // 失败发生在派发之前 ⇒ 下游一次都没被调用（不静默回退）。
  REQUIRE(result.error().code == LLMError::Code::InvalidRequest);
}

TEST_CASE("routing: heterogeneous candidates are rejected at request time too",
          "[model-routing][pi-47]") {
  // provider 同时宣告两个候选且工具能力不同 ⇒ 请求期必须可读失败（第二道防线）。
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "gpt-4o-mini";
  a.provider = "openai";
  a.capabilities = {ILLMProvider::ModelCapability::Chat,
                    ILLMProvider::ModelCapability::ToolUse};
  ILLMProvider::ModelInfo b;
  b.name = "deepseek-chat";
  b.provider = "deepseek";
  b.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);
  models.push_back(b);

  auto downstream = std::make_unique<CapabilityReportingProvider>(models);

  RoutingProvider provider(std::move(downstream), std::make_shared<FirstCandidateRouter>(),
                           one_entry("auto-mixed", {"gpt-4o-mini", "deepseek-chat"}));
  const auto result = provider.generate(request_for("auto-mixed"), {});

  REQUIRE_FALSE(result.has_value());
  INFO(result.error().message);
  REQUIRE(result.error().message.find("auto-mixed") != std::string::npos);
  REQUIRE(result.error().message.find("gpt-4o-mini") != std::string::npos);
  REQUIRE(result.error().message.find("deepseek-chat") != std::string::npos);
}

TEST_CASE("routing: a failed assembly leaves the engine with a working provider",
          "[model-routing][pi-47][hc-1]") {
  // provider 宣告两个能力不同的候选 ⇒ 装配期校验失败 ⇒ set_llm_provider 抛错。
  std::vector<ILLMProvider::ModelInfo> models;
  ILLMProvider::ModelInfo a;
  a.name = "gpt-4o-mini";
  a.capabilities = {ILLMProvider::ModelCapability::ToolUse};
  ILLMProvider::ModelInfo b;
  b.name = "deepseek-chat";
  b.capabilities = {ILLMProvider::ModelCapability::Chat};
  models.push_back(a);
  models.push_back(b);

  DSLEngine engine;
  engine.set_provider_wrapper(make_routing_wrapper(
      std::make_shared<FirstCandidateRouter>(),
      one_entry("auto-mixed", {"gpt-4o-mini", "deepseek-chat"})));

  bool threw = false;
  std::string message;
  try {
    engine.set_llm_provider(std::make_unique<CapabilityReportingProvider>(models));
  } catch (const std::exception& e) {
    threw = true;
    message = e.what();
  }
  REQUIRE(threw);
  INFO(message);
  REQUIRE(message.find("auto-mixed") != std::string::npos);

  // ⚠️ 失败后 engine **不得**变成「无 provider」（那会让调用方 catch 后继续即空指针）。
  REQUIRE(engine.get_llm_provider() != nullptr);
  // 旧链仍然可用（默认 mock 链 + 已套的 wrapper）。
  const auto result = engine.get_llm_provider()->generate(request_for("mock-llm-v1"), {});
  REQUIRE(result.has_value());
}

TEST_CASE("routing: an immediate assembly failure rolls back and keeps the provider",
          "[model-routing][pi-47][hc-1]") {
  // 让**当前 owned 链**（默认 mock 链）validate 失败：mock 只宣告 mock-llm-v1 ⇒
  // 撞名检查命中（provider 宣告的物理 id 与虚拟 id 同名）。
  DSLEngine engine;
  bool threw = false;
  std::string message;
  try {
    engine.set_provider_wrapper(make_routing_wrapper(
        std::make_shared<FirstCandidateRouter>(), one_entry("mock-llm-v1", {"mock-llm-v1"})));
  } catch (const std::exception& e) {
    threw = true;
    message = e.what();
  }
  REQUIRE(threw);
  INFO(message);
  REQUIRE(message.find("mock-llm-v1") != std::string::npos);
  // 失败后 engine **不得**变成「无 provider」。
  REQUIRE(engine.get_llm_provider() != nullptr);
}

TEST_CASE("routing: the cost policy picks the cheapest known-price candidate",
          "[model-routing][pi-47]") {
  // 内置 auto-chat = {deepseek-chat (USD 0.27/Mtok), gpt-4o-mini (USD 0.15/Mtok)}
  // ⇒ cost 策略必须选 **USD 价最低**的那个。
  // ⚠️ 未知价（CNY，如 qwen-plus）**不能**因 `per_token_cost = 0` 被当成「最便宜」。
  agenticdsl::pdk::CostModelRouterPolicy policy;
  auto downstream = std::make_unique<RecordingProvider>();
  RecordingProvider* observed = downstream.get();

  RoutingProvider provider(std::move(downstream),
                           std::make_shared<agenticdsl::pdk::CostModelRouterPolicy>(),
                           one_entry("auto-chat", {"deepseek-chat", "gpt-4o-mini"}));
  const auto result = provider.generate(request_for("auto-chat"), {});
  REQUIRE(result.has_value());
  REQUIRE(observed->last_model == "gpt-4o-mini");
}
