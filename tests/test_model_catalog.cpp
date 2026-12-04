// tests/test_model_catalog.cpp
// 功能描述：最小模型目录（Phase 2.0 / Pi 条目 #51）单元测试
// 设计依据：openspec/changes/2026-12-01-model-catalog-minimal/{design.md §五,specs/}
// 覆盖：目录查表 / 未收录默认 + 告警 / provider 自述覆盖 / 阈值换算 + 下限保护 /
//       ContextCompactor 阈值随模型变化 / 既有显式阈值路径零回归
// 作者：HydraForge pi-alignment Phase 2.0
// 最后修改日期：2026-12-01

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/model_catalog.h"
#include "common/llm/llm_types.h"
#include "common/llm/model_catalog_adapter.h"
#include "core/context_compactor.h"

using namespace agenticdsl;

namespace {

/// provider 自述条目（构造给 lookup_model 的覆盖路径）。
ModelDescriptor provider_entry(const std::string& id, std::int64_t ctx) {
  ModelDescriptor d;
  d.id = id;
  d.provider = "stub";
  d.context_window = ctx;
  d.input_modalities = {ModelModality::Text};
  return d;
}

}  // namespace

TEST_CASE("catalog: static table hit returns curated entry", "[model-catalog][pi-51]") {
  const auto desc = lookup_model("qwen-plus");

  REQUIRE(desc.source == ModelCatalogSource::Static);
  REQUIRE(desc.context_window == 131072);
  REQUIRE(desc.max_output > 0);
  REQUIRE(desc.provider == "dashscope");
  REQUIRE_FALSE(desc.input_modalities.empty());
  REQUIRE(desc.input_modalities.front() == ModelModality::Text);
}

TEST_CASE("catalog: unknown model falls back to conservative default", "[model-catalog][pi-51]") {
  const auto desc = lookup_model("no-such-model-xyz");

  REQUIRE(desc.source == ModelCatalogSource::Default);
  REQUIRE(desc.context_window == kDefaultContextWindow);
  REQUIRE(desc.max_output == kDefaultMaxOutput);
  REQUIRE(desc.context_window > 0);
  REQUIRE(desc.max_output > 0);
}

TEST_CASE("catalog: unknown model triggers a warning naming the model", "[model-catalog][pi-51]") {
  std::string captured;
  int calls = 0;
  const auto desc = lookup_model(
      "no-such-model-xyz", {},
      [&](const std::string& message) {
        captured = message;
        ++calls;
      });

  REQUIRE(calls == 1);
  REQUIRE_FALSE(captured.empty());
  REQUIRE(captured.find("no-such-model-xyz") != std::string::npos);
  REQUIRE(captured.find("default") != std::string::npos);
  REQUIRE(desc.source == ModelCatalogSource::Default);
}

TEST_CASE("catalog: known model does not warn", "[model-catalog][pi-51]") {
  int calls = 0;
  const auto desc = lookup_model("qwen-plus", {},
                                 [&](const std::string&) { ++calls; });

  REQUIRE(calls == 0);
  REQUIRE(desc.source == ModelCatalogSource::Static);
}

TEST_CASE("catalog: provider self-report overrides the static table", "[model-catalog][pi-51]") {
  const auto desc = lookup_model("qwen-plus", {provider_entry("qwen-plus", 200000)});

  REQUIRE(desc.source == ModelCatalogSource::Provider);
  REQUIRE(desc.context_window == 200000);
  // 静态表的其余字段保留（provider 不提供 max_output ⇒ 0 不覆盖）。
  REQUIRE(desc.max_output == 8192);
}

TEST_CASE("catalog: provider self-report covers an unlisted model", "[model-catalog][pi-51]") {
  int calls = 0;
  const auto desc = lookup_model(
      "my-local-llama", {provider_entry("my-local-llama", 32768)},
      [&](const std::string&) { ++calls; });

  REQUIRE(desc.source == ModelCatalogSource::Provider);
  REQUIRE(desc.context_window == 32768);
  REQUIRE(calls == 0);  // provider 认识它 ⇒ 不算「未收录」⇒ 不告警
}

TEST_CASE("catalog: provider self-report with zero window does not override", "[model-catalog][pi-51]") {
  const auto desc = lookup_model("qwen-plus", {provider_entry("qwen-plus", 0)});

  REQUIRE(desc.source == ModelCatalogSource::Static);
  REQUIRE(desc.context_window == 131072);
}

TEST_CASE("catalog: L1 adapter maps ModelInfo capabilities to modalities",
          "[model-catalog][pi-51]") {
  const std::vector<ILLMProvider::ModelInfo> models = {
      ILLMProvider::ModelInfo("vision-model", {ILLMProvider::ModelCapability::Vision}, 4096, "stub"),
      ILLMProvider::ModelInfo("chat-model", {ILLMProvider::ModelCapability::Chat,
                                             ILLMProvider::ModelCapability::ToolUse}, 8192, "stub"),
      ILLMProvider::ModelInfo("embed-model", {ILLMProvider::ModelCapability::Embedding}, 512, "stub"),
  };

  const auto descriptors = to_model_descriptors(models);

  REQUIRE(descriptors.size() == 3);
  REQUIRE(descriptors[0].id == "vision-model");
  REQUIRE(descriptors[0].context_window == 4096);
  REQUIRE(descriptors[0].input_modalities.size() == 1);
  REQUIRE(descriptors[0].input_modalities.front() == ModelModality::Image);

  REQUIRE(descriptors[1].input_modalities.size() == 1);
  REQUIRE(descriptors[1].input_modalities.front() == ModelModality::Text);

  // 嵌入模型不消费对话输入 ⇒ 不产出输入模态。
  REQUIRE(descriptors[2].input_modalities.empty());
}

TEST_CASE("catalog: compaction threshold follows the model window", "[model-catalog][pi-51]") {
  const auto wide = lookup_model("qwen-plus");          // 131072
  const auto narrow = lookup_model("gpt-4o-mini");      // 128000

  const auto wide_threshold = compaction_threshold_tokens(wide, kDefaultReserveTokens);
  const auto narrow_threshold = compaction_threshold_tokens(narrow, kDefaultReserveTokens);

  REQUIRE(wide_threshold == wide.context_window - kDefaultReserveTokens);
  REQUIRE(narrow_threshold == narrow.context_window - kDefaultReserveTokens);
  REQUIRE(wide_threshold != narrow_threshold);
}

TEST_CASE("catalog: compaction threshold has a positive floor", "[model-catalog][pi-51]") {
  // 窗口小于预留（默认 16384）⇒ 直接相减为负 ⇒ 必须退化但仍为正且小于窗口。
  const auto small = lookup_model("mock-llm-v1");  // 4096
  const auto threshold = compaction_threshold_tokens(small, kDefaultReserveTokens);

  REQUIRE(threshold > 0);
  REQUIRE(threshold < small.context_window);

  // 极端：窗口 = 1 ⇒ 阈值仍为正。
  ModelDescriptor tiny;
  tiny.id = "tiny";
  tiny.context_window = 1;
  REQUIRE(compaction_threshold_tokens(tiny, kDefaultReserveTokens) > 0);
}

TEST_CASE("compactor: threshold follows the model id", "[model-catalog][pi-51]") {
  ContextCompactorImpl compactor("qwen-plus", nullptr, nullptr);

  const auto expected = compaction_threshold_tokens(lookup_model("qwen-plus"),
                                                    kDefaultReserveTokens);
  REQUIRE(compactor.threshold_tokens() == expected);
  REQUIRE(compactor.model().source == ModelCatalogSource::Static);
  REQUIRE(compactor.model().context_window == 131072);
  REQUIRE(compactor.should_compact(static_cast<size_t>(expected)) == false);
  REQUIRE(compactor.should_compact(static_cast<size_t>(expected) + 1) == true);
}

TEST_CASE("compactor: unknown model id uses the conservative default", "[model-catalog][pi-51]") {
  ContextCompactorImpl compactor("no-such-model-xyz", nullptr, nullptr);

  const auto expected = compaction_threshold_tokens(lookup_model("no-such-model-xyz"),
                                                    kDefaultReserveTokens);
  REQUIRE(compactor.threshold_tokens() == expected);
  REQUIRE(compactor.model().source == ModelCatalogSource::Default);
}

TEST_CASE("compactor: explicit threshold path is unchanged", "[model-catalog][pi-51]") {
  ContextCompactorImpl compactor(4096, nullptr, nullptr);

  REQUIRE(compactor.threshold_tokens() == 4096);
  REQUIRE(compactor.should_compact(4096) == false);
  REQUIRE(compactor.should_compact(4097) == true);
}

// ── Phase 4.2 / T1：thinking level + 虚拟模型目录（contract，header-only）──

TEST_CASE("catalog: thinking level names are stable and readable",
          "[model-catalog][pi-45]") {
  REQUIRE(std::string(thinking_level_name(ThinkingLevel::off)) == "off");
  REQUIRE(std::string(thinking_level_name(ThinkingLevel::low)) == "low");
  REQUIRE(std::string(thinking_level_name(ThinkingLevel::medium)) == "medium");
  REQUIRE(std::string(thinking_level_name(ThinkingLevel::high)) == "high");
}

TEST_CASE("catalog: reasoning model declares thinking levels, chat models do not",
          "[model-catalog][pi-45]") {
  const auto reasoning = lookup_model("o3-mini");
  REQUIRE(reasoning.source == ModelCatalogSource::Static);
  REQUIRE(reasoning.thinking_levels.size() == 4);  // off/low/medium/high

  // 非推理模型：**不声明**（空集 = 未知），不编造厂商能力。
  const auto chat = lookup_model("deepseek-chat");
  REQUIRE(chat.source == ModelCatalogSource::Static);
  REQUIRE(chat.thinking_levels.empty());

  // 未收录模型同样为空集。
  REQUIRE(lookup_model("no-such-model").thinking_levels.empty());
}

TEST_CASE("catalog: built-in virtual models are looked up by id", "[model-catalog][pi-47]") {
  const auto& vc = builtin_virtual_models();
  REQUIRE(vc.entries.size() == 3);
  const auto* auto_chat = vc.find("auto-chat");
  REQUIRE(auto_chat != nullptr);
  REQUIRE(auto_chat->candidates.size() >= 2);
  REQUIRE(vc.find("no-such-virtual") == nullptr);
}

TEST_CASE("catalog: built-in virtual catalog passes its own validation (HC-3)",
          "[model-catalog][pi-47]") {
  // HC-3：内置虚拟 id 必须**不等于**任何物理 id ⇒ 否则内置表会把自己拒掉。
  const auto& vc = builtin_virtual_models();
  for (const auto& v : vc.entries) {
    for (const auto& m : builtin_model_catalog()) {
      INFO("virtual=" << v.id << " physical=" << m.id);
      REQUIRE(v.id != m.id);
    }
  }
  // 内置表加载**零错误**（不注入能力查询 ⇒ 只做 id / 候选 / 重名校验）。
  REQUIRE(validate_virtual_models(vc).empty());
}

TEST_CASE("catalog: virtual id colliding with a physical id is rejected",
          "[model-catalog][pi-47]") {
  VirtualModelCatalog bad;
  VirtualModelDescriptor v;
  v.id = "deepseek-chat";  // 物理 id
  v.candidates = {"gpt-4o-mini"};
  bad.entries.push_back(v);

  const auto issues = validate_virtual_models(bad);
  REQUIRE(issues.size() == 1);
  REQUIRE(issues[0].id == "deepseek-chat");
  REQUIRE(issues[0].message.find("physical") != std::string::npos);
}

TEST_CASE("catalog: virtual model with no candidates is rejected",
          "[model-catalog][pi-47]") {
  VirtualModelCatalog bad;
  VirtualModelDescriptor v;
  v.id = "auto-empty";
  bad.entries.push_back(v);

  const auto issues = validate_virtual_models(bad);
  REQUIRE(issues.size() == 1);
  REQUIRE(issues[0].message.find("candidate") != std::string::npos);
}

TEST_CASE("catalog: heterogeneous tool-use among candidates is rejected",
          "[model-catalog][pi-47]") {
  VirtualModelCatalog cat;
  VirtualModelDescriptor v;
  v.id = "auto-mixed";
  v.candidates = {"gpt-4o-mini", "deepseek-chat"};
  cat.entries.push_back(v);

  const auto tool_use = [](const std::string& id) -> std::optional<bool> {
    if (id == "gpt-4o-mini") return true;   // 支持工具
    if (id == "deepseek-chat") return false;
    return std::nullopt;
  };
  const auto issues = validate_virtual_models(cat, tool_use);
  REQUIRE(issues.size() == 1);
  REQUIRE(issues[0].id == "auto-mixed");
  // 点名两个候选（可操作）。
  REQUIRE(issues[0].message.find("gpt-4o-mini") != std::string::npos);
  REQUIRE(issues[0].message.find("deepseek-chat") != std::string::npos);
}

TEST_CASE("catalog: homogeneous or unknown capabilities are accepted",
          "[model-catalog][pi-47]") {
  VirtualModelCatalog cat;
  VirtualModelDescriptor v;
  v.id = "auto-homogeneous";
  v.candidates = {"gpt-4o-mini", "deepseek-chat"};
  cat.entries.push_back(v);

  const auto all_tools = [](const std::string&) -> std::optional<bool> { return true; };
  REQUIRE(validate_virtual_models(cat, all_tools).empty());

  // 能力未知 ⇒ 无法判定 ⇒ 不误杀（装配期由调用方决定是否补能力表）。
  const auto unknown = [](const std::string&) -> std::optional<bool> { return std::nullopt; };
  REQUIRE(validate_virtual_models(cat, unknown).empty());
}

TEST_CASE("catalog: thinking mapping is three-state per provider (HC-5)",
          "[model-catalog][pi-45]") {
  // off / 未设置 ⇒ 不下发（既有行为逐字不变）。
  REQUIRE(thinking_request_fields("openai", ThinkingLevel::off).state ==
          ThinkingFields::State::kNotRequested);

  const auto high = thinking_request_fields("openai", ThinkingLevel::high);
  REQUIRE(high.state == ThinkingFields::State::kSupported);
  REQUIRE(high.key == "reasoning_effort");
  REQUIRE(high.value == "high");

  const auto medium = thinking_request_fields("openai", ThinkingLevel::medium);
  REQUIRE(medium.state == ThinkingFields::State::kSupported);
  REQUIRE(medium.value == "medium");

  // 已知 provider 但本仓无该映射 ⇒ kUnsupported（≠ 未请求）。
  REQUIRE(thinking_request_fields("deepseek", ThinkingLevel::high).state ==
          ThinkingFields::State::kUnsupported);
  // 不在映射表内的 provider ⇒ kUnknownProvider（两态必须可区分）。
  REQUIRE(thinking_request_fields("some-custom-vendor", ThinkingLevel::high).state ==
          ThinkingFields::State::kUnknownProvider);
}

TEST_CASE("catalog: virtual id colliding with a runtime physical id is rejected",
          "[model-catalog][pi-47]") {
  VirtualModelCatalog cat;
  VirtualModelDescriptor v;
  v.id = "auto-runtime-clash";
  v.candidates = {"gpt-4o-mini"};
  cat.entries.push_back(v);

  // provider 运行时宣告的物理模型里已有同名 id ⇒ 装配期必须报错。
  const auto issues =
      validate_virtual_models(cat, nullptr, std::vector<std::string>{"auto-runtime-clash"});
  REQUIRE(issues.size() == 1);
  REQUIRE(issues[0].id == "auto-runtime-clash");
  REQUIRE(issues[0].message.find("physical") != std::string::npos);

  // 运行时表里没有它 ⇒ 不报（未知不误杀）。
  REQUIRE(validate_virtual_models(cat, nullptr, std::vector<std::string>{"gpt-4o-mini"})
              .empty());
}
