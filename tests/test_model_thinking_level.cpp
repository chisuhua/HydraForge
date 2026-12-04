// tests/test_model_thinking_level.cpp
// 功能描述：Phase 4.2 / Pi #45 #46 —— thinking 级别与按级别采样（请求层）单元测试
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/design.md D1/D2/D3/D7
// 覆盖：三态映射 / 模型裁剪两种错误信息 / 采样四档 / legacy 覆盖告警（可捕获出口）/
//       未启用时请求体逐字节不变
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/model_catalog.h"
#include "common/llm/llm_config.h"
#include "common/llm/request_options.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using namespace agenticdsl;

namespace {

struct CapturedWarns {
  std::vector<std::string> messages;
  ModelCatalogWarn sink() {
    return [this](const std::string& m) { messages.push_back(m); };
  }
  bool any_contains(const std::string& needle) const {
    for (const auto& m : messages) {
      if (m.find(needle) != std::string::npos) return true;
    }
    return false;
  }
};

/// 一个声明了 `{off, low}` 的模型（用于「已知不支持」那条错误信息）。
ModelDescriptor partial_model() {
  ModelDescriptor d;
  d.id = "partial-model";
  d.provider = "openai";
  d.context_window = 8000;
  d.thinking_levels = {ThinkingLevel::off, ThinkingLevel::low};
  return d;
}

RequestOptionsInput input_for(const LLMConfig& cfg, const ModelDescriptor& model,
                              float config_top_p = 0.95f) {
  RequestOptionsInput in{cfg, model, config_top_p};
  return in;
}

nlohmann::json body_shaped_like_cloud_adapter(const std::string& model,
                                              const RequestOptions& opts) {
  nlohmann::json j;
  j["model"] = model;
  j["messages"] = nlohmann::json::array({{{"role", "user"}, {"content", "hi"}}});
  j["stream"] = false;
  apply_request_options(j, opts);
  return j;
}

}  // namespace

TEST_CASE("thinking: supported level is applied to the request body",
          "[model-thinking][pi-45]") {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.model = "o3-mini";
  cfg.thinking_level = ThinkingLevel::high;

  const auto opts = resolve_request_options(input_for(cfg, lookup_model("o3-mini")));
  REQUIRE(opts.has_value());
  REQUIRE(opts->thinking.state == ThinkingFields::State::kSupported);
  REQUIRE(opts->thinking.key == "reasoning_effort");

  const auto body = body_shaped_like_cloud_adapter("o3-mini", *opts);
  REQUIRE(body["reasoning_effort"] == "high");
}

TEST_CASE("thinking: not requested leaves the request body byte-identical",
          "[model-thinking][pi-45]") {
  LLMConfig cfg;  // 默认值：temperature 0.7 / max_tokens 2048 / 无 thinking
  cfg.provider = "openai";
  cfg.model = "o3-mini";

  const auto opts = resolve_request_options(input_for(cfg, lookup_model("o3-mini")));
  REQUIRE(opts.has_value());
  REQUIRE(opts->thinking.state == ThinkingFields::State::kNotRequested);

  // 既有实现写出的键与值（逐字节参照）。
  nlohmann::json legacy;
  legacy["model"] = "o3-mini";
  legacy["messages"] = nlohmann::json::array({{{"role", "user"}, {"content", "hi"}}});
  legacy["stream"] = false;
  legacy["temperature"] = 0.7f;
  legacy["max_tokens"] = 2048;
  legacy["top_p"] = 0.95f;

  const auto body = body_shaped_like_cloud_adapter("o3-mini", *opts);
  REQUIRE(body.dump() == legacy.dump());
  REQUIRE_FALSE(body.contains("reasoning_effort"));

  // ⚠️ 第二种 legacy 形态：`top_p == 1.0` ⇒ 既有实现**不写**该键
  // （`cloud_adapter.cpp` 只在 (0,1) 时下发）⇒ 未启用时必须不出现。
  const auto opts_no_top_p =
      resolve_request_options(input_for(cfg, lookup_model("o3-mini"), /*config_top_p=*/1.0f));
  REQUIRE(opts_no_top_p.has_value());
  REQUIRE_FALSE(opts_no_top_p->top_p.has_value());
  nlohmann::json legacy_no_top_p = legacy;
  legacy_no_top_p.erase("top_p");
  const auto body_no_top_p = body_shaped_like_cloud_adapter("o3-mini", *opts_no_top_p);
  REQUIRE(body_no_top_p.dump() == legacy_no_top_p.dump());
  REQUIRE_FALSE(body_no_top_p.contains("top_p"));
}

TEST_CASE("thinking: level outside a declared set fails with the supported set",
          "[model-thinking][pi-45]") {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.model = "partial-model";
  cfg.thinking_level = ThinkingLevel::high;

  const auto opts = resolve_request_options(input_for(cfg, partial_model()));
  REQUIRE_FALSE(opts.has_value());
  INFO(opts.error());
  REQUIRE(opts.error().find("partial-model") != std::string::npos);
  REQUIRE(opts.error().find("{off,low}") != std::string::npos);
  REQUIRE(opts.error().find("high") != std::string::npos);
}

TEST_CASE("thinking: model without declared support fails as unknown",
          "[model-thinking][pi-45]") {
  LLMConfig cfg;
  cfg.provider = "openai";
  cfg.model = "no-such-model";
  cfg.thinking_level = ThinkingLevel::high;

  const auto opts =
      resolve_request_options(input_for(cfg, lookup_model("no-such-model")));
  REQUIRE_FALSE(opts.has_value());
  INFO(opts.error());
  REQUIRE(opts.error().find("no-such-model") != std::string::npos);
  REQUIRE(opts.error().find("does not declare thinking-level support") !=
          std::string::npos);
  // 与「已知不支持」那条**必须可区分**（一个给支持集合，一个给「未知」）。
  REQUIRE(opts.error().find("{off,low}") == std::string::npos);
}

TEST_CASE("thinking: provider without a mapping sends nothing and warns (three fields)",
          "[model-thinking][pi-45][hc-5]") {
  const auto run = [](const std::string& provider, ThinkingFields::State expect) {
    LLMConfig cfg;
    cfg.provider = provider;
    cfg.model = "o3-mini";
    cfg.thinking_level = ThinkingLevel::medium;
    CapturedWarns warns;
    const auto opts =
        resolve_request_options(input_for(cfg, lookup_model("o3-mini")), warns.sink());
    REQUIRE(opts.has_value());
    REQUIRE(opts->thinking.state == expect);
    const auto body = body_shaped_like_cloud_adapter("o3-mini", *opts);
    REQUIRE_FALSE(body.contains("reasoning_effort"));
    // 告警三要素：模型 + 级别 + provider（HC-5）。
    REQUIRE(warns.messages.size() == 1);
    REQUIRE(warns.any_contains("o3-mini"));
    REQUIRE(warns.any_contains("medium"));
    REQUIRE(warns.any_contains(provider));
  };

  run("deepseek", ThinkingFields::State::kUnsupported);
  run("some-vendor", ThinkingFields::State::kUnknownProvider);
}

TEST_CASE("thinking: sampling priority is request > level > legacy",
          "[model-thinking][pi-46]") {
  ModelDescriptor model = lookup_model("o3-mini");
  SamplingOverride level_profile;
  level_profile.temperature = 0.2;
  level_profile.top_p = 0.8;
  level_profile.max_tokens = 4096;
  model.sampling_by_level[ThinkingLevel::high] = level_profile;

  // 级别覆盖生效 + legacy 温度被覆盖 ⇒ 必须告警（可捕获出口）。
  {
    LLMConfig cfg;
    cfg.provider = "openai";
    cfg.model = "o3-mini";
    cfg.thinking_level = ThinkingLevel::high;
    cfg.temperature = 0.9f;  // 用户显式设过（≠ 默认 0.7）
    CapturedWarns warns;
    const auto opts = resolve_request_options(input_for(cfg, model), warns.sink());
    REQUIRE(opts.has_value());
    REQUIRE(opts->temperature == Catch::Approx(0.2f));
    REQUIRE(opts->top_p.has_value());
    REQUIRE(*opts->top_p == Catch::Approx(0.8f));
    REQUIRE(opts->max_tokens == 4096);
    REQUIRE(warns.any_contains("temperature"));
    REQUIRE(warns.any_contains("high"));
  }

  // 请求覆盖最高：提供 temperature ⇒ 压过级别 profile。
  {
    LLMConfig cfg;
    cfg.provider = "openai";
    cfg.model = "o3-mini";
    cfg.thinking_level = ThinkingLevel::high;
    SamplingOverride request_override;
    request_override.temperature = 0.5;
    cfg.sampling_override = request_override;
    const auto opts = resolve_request_options(input_for(cfg, model));
    REQUIRE(opts.has_value());
    REQUIRE(opts->temperature == Catch::Approx(0.5f));
    // 未覆盖的键仍来自级别 profile。
    REQUIRE(opts->max_tokens == 4096);
  }

  // 不设级别 ⇒ legacy 逐字（不触碰）。
  {
    LLMConfig cfg;
    cfg.provider = "openai";
    cfg.model = "o3-mini";
    cfg.temperature = 0.33f;
    const auto opts = resolve_request_options(input_for(cfg, model));
    REQUIRE(opts.has_value());
    REQUIRE(opts->temperature == Catch::Approx(0.33f));
    REQUIRE(opts->max_tokens == 2048);
  }
}

TEST_CASE("thinking: off is treated as not requested (no clipping, no warning)",
          "[model-thinking][pi-45]") {
  LLMConfig cfg;
  cfg.provider = "deepseek";
  cfg.model = "deepseek-chat";
  cfg.thinking_level = ThinkingLevel::off;
  CapturedWarns warns;

  const auto opts = resolve_request_options(
      input_for(cfg, lookup_model("deepseek-chat")), warns.sink());
  REQUIRE(opts.has_value());
  REQUIRE(opts->thinking.state == ThinkingFields::State::kNotRequested);
  REQUIRE(warns.messages.empty());  // off 是用户意图，不是「被丢弃」
  const auto body = body_shaped_like_cloud_adapter("deepseek-chat", *opts);
  REQUIRE_FALSE(body.contains("reasoning_effort"));
}
