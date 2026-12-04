// src/common/llm/request_options.h
// 功能描述：请求级选项解析（Phase 4.2 / Pi #45 #46）——
//          把 `LLMConfig` 的 thinking 级别与采样覆盖，按**目录裁剪 + provider 三态映射 +
//          四档采样优先级**解析成「要下发的字段」，并给出可读失败与告警。
//
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/design.md
//          D1（三态映射）/ D2（裁剪 fail-fast，两种错误信息）/ D3（采样四档）/ D7（未启用逐字不变）
//
// 为什么是**独立纯函数**而不是塞进 adapter：
//   - 三个 adapter（cloud / http / 未来 anthropic 原生）都要同一套规则 ⇒ 单点定义；
//   - 纯函数可单测（不需要 HTTP mock；
//   - 「未启用 ⇒ 请求体逐字节不变」可以直接在 json 层断言。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "agenticdsl/contract/model_catalog.h"
#include "common/llm/llm_config.h"

namespace agenticdsl {

/// 解析结果 = 最终要下发的采样值 + thinking 字段。
///
/// ⚠️ `top_p` 用 optional 表达「是否下发」：既有行为是**仅在 (0,1) 时下发**
/// （`cloud_adapter.cpp`），保持这一口径 ⇒ 未启用时请求体逐字不变。
struct RequestOptions {
  float temperature = 0.7f;
  std::int64_t max_tokens = 2048;
  std::optional<float> top_p;
  ThinkingFields thinking;
};

struct RequestOptionsInput {
  const LLMConfig& params;
  const ModelDescriptor& model;   ///< 目录条目（含 `thinking_levels` / `sampling_by_level`）
  float config_top_p = 0.95f;     ///< adapter 的配置档 top_p（legacy 第 3 档）
};

namespace detail {

inline std::string level_list(const std::vector<ThinkingLevel>& levels) {
  std::string out = "{";
  for (std::size_t i = 0; i < levels.size(); ++i) {
    if (i) out += ",";
    out += thinking_level_name(levels[i]);
  }
  out += "}";
  return out;
}

inline bool contains_level(const std::vector<ThinkingLevel>& levels, ThinkingLevel lv) {
  return std::find(levels.begin(), levels.end(), lv) != levels.end();
}

inline void apply_sampling(const SamplingOverride& o, RequestOptions& out,
                           bool* changed_temperature) {
  if (o.temperature.has_value()) {
    out.temperature = static_cast<float>(*o.temperature);
    if (changed_temperature) *changed_temperature = true;
  }
  if (o.top_p.has_value()) out.top_p = static_cast<float>(*o.top_p);
  if (o.max_tokens.has_value()) out.max_tokens = *o.max_tokens;
}

}  // namespace detail

/// 解析请求选项。
///
/// 失败只有两类（design D2，两种错误信息**必须可区分**）：
///   ① 模型**声明了**支持集合，但不含所请求的级别 ⇒ 点名支持集合；
///   ② 模型**未声明**（目录未收录 / 条目未声明）⇒ 点名「支持情况未知」。
///
/// @param warn 告警出口（HC-5：必须可捕获）；`nullptr` = 不告警。
///        「已知 provider 但本仓无映射」「provider 不在映射表」两类**都要**告警，
///        且文案含**模型 + 级别 + provider** 三要素。
inline std::expected<RequestOptions, std::string> resolve_request_options(
    const RequestOptionsInput& in, ModelCatalogWarn warn = nullptr) {
  RequestOptions out;
  // 第 3/4 档（legacy 逐字 + 模型默认）—— 与今天的行为一致。
  out.temperature = in.params.temperature;
  out.max_tokens = in.params.max_tokens;
  if (in.config_top_p > 0.0f && in.config_top_p < 1.0f) {
    out.top_p = in.config_top_p;
  }

  const auto level = in.params.thinking_level;
  const bool level_requested = level.has_value() && *level != ThinkingLevel::off;

  if (level_requested) {
    const auto& declared = in.model.thinking_levels;
    // ① 模型裁剪（D2）：声明了集合却不含该级别 ⇒ 可读失败（不静默降级）。
    if (!declared.empty() && !detail::contains_level(declared, *level)) {
      return std::unexpected(
          "model \"" + in.model.id + "\" supports " + detail::level_list(declared) +
          ", not \"" + thinking_level_name(*level) +
          "\"; unset thinking_level or pick a model that supports it");
    }
    // ② 未声明（空集）⇒ 支持情况未知 ⇒ 同样拒绝（爆炸半径可控：thinking 是 opt-in）。
    if (declared.empty()) {
      return std::unexpected(
          "model \"" + in.model.id +
          "\" does not declare thinking-level support; support unknown"
          " (add a catalog entry, or unset thinking_level)");
    }

    // provider 三态映射（D1）。
    out.thinking = thinking_request_fields(in.params.provider, *level);
    if (warn && (out.thinking.state == ThinkingFields::State::kUnsupported ||
                 out.thinking.state == ThinkingFields::State::kUnknownProvider)) {
      const std::string why =
          out.thinking.state == ThinkingFields::State::kUnsupported
              ? "has no thinking-level mapping in this build"
              : "is not in the thinking mapping table";
      warn(std::string("thinking level \"") + thinking_level_name(*level) +
           "\" requested for model \"" + in.model.id + "\" via provider \"" +
           in.params.provider + "\": provider " + why +
           " ⇒ no thinking field is sent");
    }

    // 第 2 档：级别采样覆盖（逐键）。
    const auto it = in.model.sampling_by_level.find(*level);
    if (it != in.model.sampling_by_level.end()) {
      bool changed_temperature = false;
      detail::apply_sampling(it->second, out, &changed_temperature);
      // legacy 值 ≠ 默认值 ⇒ 用户可能显式设过 ⇒ 覆盖必须可见（D3）。
      if (warn && changed_temperature && in.params.temperature != 0.7f) {
        warn(std::string("thinking level \"") + thinking_level_name(*level) +
             "\" overrides your temperature (" +
             std::to_string(in.params.temperature) + " → " +
             std::to_string(out.temperature) +
             "); pass sampling_override to keep your own value");
      }
    }
  }

  // 第 1 档：请求覆盖（最高优先级，逐键）。
  if (in.params.sampling_override.has_value()) {
    detail::apply_sampling(*in.params.sampling_override, out, nullptr);
  }
  return out;
}

/// 把解析结果写进**已构造好**的请求体（原生 OpenAI 形态）。
///
/// ⚠️ 未启用（thinking 未请求 且 无覆盖）时写入的键与值**与既有实现逐字相同**；
/// `top_p` 不存在时会被**擦除**（既有实现本就不写该键）。
inline void apply_request_options(nlohmann::json& body,
                                  const RequestOptions& opts) {
  body["temperature"] = opts.temperature;
  body["max_tokens"] = opts.max_tokens;
  if (opts.top_p.has_value()) {
    body["top_p"] = *opts.top_p;
  } else {
    body.erase("top_p");
  }
  if (opts.thinking.state == ThinkingFields::State::kSupported) {
    body[opts.thinking.key] = opts.thinking.value;
  }
}

}  // namespace agenticdsl
