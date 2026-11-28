// include/agenticdsl/tools/tool_specs.h
// 工具声明集组装（ADR-0091 §二.6 / V10）。
//
// 职责：把 registry 里的元数据（name + description + input_schema）转成下发模型用的
// `ToolSpec` 列表。**唯一**的声明集来源 —— 不要在别处再手搓一份。
//
// 关键约束（ADR-0091）：
//  - 拿不到 metadata 时**必须显式降级**（仅名字 + 说明「无 schema」），并通过 out 参数
//    回报被降级的工具名；**禁止静默返回空声明集**（那等于「模型看不到任何工具」）。
//  - 不做暴露度过滤/分层/搜索（那是 coding-agent-tool-discovery-tiering 的职责）。
#pragma once

#include "agenticdsl/contract/itool_registry.h"
#include "common/llm/llm_types.h"

#include <algorithm>
#include <string>
#include <vector>

namespace agenticdsl {

struct ToolSpecBuildResult {
  std::vector<ToolSpec> specs;            // 可直接放进 GenerationRequest.tools
  std::vector<std::string> degraded;      // 只有名字、没有 schema 的工具（显式降级）
  std::vector<std::string> missing;       // 请求了但 registry 里没有的工具名
};

/// @brief 按名字列表组装声明集。
/// @param registry 工具注册表（经契约接口取 metadata）
/// @param names    需要暴露的工具名；**空 = 全部**（含 registry 的默认工具）
/// @return specs + 降级/缺失清单（调用方据此打日志或拒绝，不要静默）
inline ToolSpecBuildResult build_tool_specs(
    const IToolRegistry& registry, const std::vector<std::string>& names) {
  ToolSpecBuildResult out;

  const auto metadata = registry.list_metadata();  // vector<pair<name, ToolMetadata>>
  auto find_meta = [&metadata](const std::string& name) -> const ToolMetadata* {
    for (const auto& [n, m] : metadata) {
      if (n == name) return &m;
    }
    return nullptr;
  };

  auto to_spec = [&out](const std::string& name, const ToolMetadata& meta) {
    ToolSpec spec;
    spec.name = name;
    spec.description = meta.description;
    if (meta.input_schema.has_value() && meta.input_schema->is_object()) {
      spec.input_schema = *meta.input_schema;
    } else {
      // 显式降级：仍然下发（模型至少知道有这个工具），并回报「没有 schema」
      spec.description = meta.description.empty()
                             ? "(no schema available)"
                             : meta.description + " (no schema available)";
      spec.input_schema = nlohmann::json{
          {"type", "object"}, {"properties", nlohmann::json::object()}};
      out.degraded.push_back(name);
    }
    out.specs.push_back(std::move(spec));
  };

  if (names.empty()) {
    for (const auto& [name, meta] : metadata) to_spec(name, meta);
    return out;
  }

  for (const auto& name : names) {
    const ToolMetadata* meta = find_meta(name);
    if (meta == nullptr) {
      out.missing.push_back(name);
      continue;  // 不伪造 spec：缺失由调用方决定（报错或忽略）
    }
    to_spec(name, *meta);
  }
  return out;
}

}  // namespace agenticdsl
