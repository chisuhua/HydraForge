// examples/pdk_chat_demo/tools/tool_model_router.cpp
// 功能描述：路由策略工具 → `IModelRouter` 的适配实现（Phase 4.2 / #47）
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#include "tools/tool_model_router.h"

#include <nlohmann/json.hpp>

#include <utility>

namespace pdk_chat_demo {

namespace {

/// 工具名 `model_router/cost` ⇒ 策略名 `cost`（写进 `RoutingOutcome.state`）。
std::string strategy_of(const std::string& tool_name) {
  const auto slash = tool_name.find('/');
  if (slash == std::string::npos || slash + 1 >= tool_name.size()) {
    return tool_name;
  }
  return tool_name.substr(slash + 1);
}

nlohmann::json encode_candidates(
    const std::vector<agenticdsl::pdk::ModelCapability>& candidates) {
  auto out = nlohmann::json::array();
  for (const auto& c : candidates) {
    out.push_back(nlohmann::json{{"model_id", c.model_id},
                                 {"model_name", c.model_name},
                                 {"n_ctx", c.n_ctx},
                                 {"max_tokens", c.max_tokens},
                                 {"supports_streaming", c.supports_streaming},
                                 {"supports_function_call", c.supports_function_call},
                                 {"per_token_cost", c.per_token_cost},
                                 {"avg_latency_ms", c.avg_latency_ms},
                                 {"tags", c.tags}});
  }
  return out;
}

}  // namespace

ToolModelRouter::ToolModelRouter(agenticdsl::IToolRegistry& registry,
                                 std::string tool_name)
    : registry_(registry), tool_name_(std::move(tool_name)), strategy_(strategy_of(tool_name_)) {}

std::string ToolModelRouter::route(
    const agenticdsl::pdk::RoutingContext& ctx,
    const std::vector<agenticdsl::pdk::ModelCapability>& candidates) {
  nlohmann::json args{{"task_type", ctx.task_type},
                      {"session_id", ctx.session_id},
                      {"preferred_model", ctx.preferred_model},
                      {"is_fleet_mode", ctx.is_fleet_mode},
                      {"required_tags", ctx.required_tags},
                      {"candidates", encode_candidates(candidates)}};
  if (ctx.max_tokens.has_value()) args["max_tokens"] = *ctx.max_tokens;
  if (ctx.budget_remaining.has_value()) args["budget_remaining"] = *ctx.budget_remaining;

  nlohmann::json result;
  try {
    // ⚠️ 走 **registry** 而非 ToolCoordinator：路由决策是只读内部选择，
    //    不需要审批/审计链路（审批门在 ToolCoordinator，见 ADR-0031）。
    result = registry_.call_tool_json(tool_name_, args);
  } catch (const std::exception& e) {
    throw agenticdsl::pdk::ModelRoutingError(
        agenticdsl::pdk::ModelRoutingError::Code::ProviderUnavailable,
        std::string("router tool '") + tool_name_ + "' failed: " + e.what());
  }

  // 工具契约：成功 `{"model_id": ..., "router": ...}`；失败 `{"error": ..., "code": N}`。
  if (result.is_object() && result.contains("error")) {
    const auto code = static_cast<agenticdsl::pdk::ModelRoutingError::Code>(
        result.value("code", static_cast<int>(
                                 agenticdsl::pdk::ModelRoutingError::Code::NoViableModel)));
    throw agenticdsl::pdk::ModelRoutingError(
        code, result.value("error", std::string("router tool returned an error")));
  }
  if (!result.is_object() || !result.contains("model_id") ||
      !result["model_id"].is_string()) {
    throw agenticdsl::pdk::ModelRoutingError(
        agenticdsl::pdk::ModelRoutingError::Code::ProviderUnavailable,
        std::string("router tool '") + tool_name_ + "' returned no model_id");
  }
  return result["model_id"].get<std::string>();
}

}  // namespace pdk_chat_demo
