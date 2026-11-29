// include/agenticdsl/tools/tool_activity_set.h
// 工具活动集解析（ADR-0091 §二.6 的「活动集」面）。
//
// 职责：在 `build_tool_specs`（声明集组装，唯一来源）之上，补齐调用方必须**显式表态**的
// 两件事：
//  1. 请求了但 registry 里没有的工具名 ⇒ **显式回报**（`missing`），由调用方决定报错
//     还是降级；**禁止静默丢弃**（那等于模型看到的工具集与调用方预期不一致）；
//  2. 请求列表里的重复名 ⇒ **去重**（保持首次出现顺序），避免同一工具重复下发。
//
// 与「工具暴露度分层」（路线图 B3.1 / coding-agent-tool-discovery-tiering）的边界：
// 本文件只做「点名 → 活动集」的解析与错误语义；**不做**分层 / 延迟加载 / 搜索。
#pragma once

#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/tools/tool_specs.h"

#include <string>
#include <vector>

namespace agenticdsl {

/// 工具活动集：下发给模型的声明集 + 降级/缺失清单。
struct ToolActivitySet {
  std::vector<ToolSpec> specs;       ///< 可直接放进 TurnRequest.tools
  std::vector<std::string> degraded;  ///< 有名字但无 schema ⇒ 显式降级（仍然下发）
  std::vector<std::string> missing;   ///< 请求了但 registry 里没有（**不伪造 spec**）
  bool strict = true;                 ///< 缺失是否算失败

  /// @brief 活动集是否可用。`strict=false` 时恒为 true（但 `missing` 仍被回报）。
  bool ok() const { return !strict || missing.empty(); }

  /// @brief 可读错误（`missing` 非空时非空，列出缺失的工具名）。
  std::string error_message() const;
};

/// @brief 解析工具活动集。
/// @param registry 工具注册表（经契约接口取 metadata）
/// @param wanted   需要暴露的工具名；**空 = 全部**（与 `build_tool_specs` 同语义）
/// @param strict   未注册的工具是否算失败（默认 true = 显式报错）
inline ToolActivitySet resolve_tool_activity_set(
    const IToolRegistry& registry, const std::vector<std::string>& wanted,
    bool strict = true) {
  ToolActivitySet out;
  out.strict = strict;

  // 去重（保持首次出现顺序）—— 同一工具重复下发会让模型看到重复项。
  std::vector<std::string> unique;
  unique.reserve(wanted.size());
  for (const auto& name : wanted) {
    bool seen = false;
    for (const auto& u : unique) {
      if (u == name) {
        seen = true;
        break;
      }
    }
    if (!seen) unique.push_back(name);
  }

  auto built = build_tool_specs(registry, unique);
  out.specs = std::move(built.specs);
  out.degraded = std::move(built.degraded);
  out.missing = std::move(built.missing);
  return out;
}

inline std::string ToolActivitySet::error_message() const {
  if (missing.empty()) return {};
  std::string msg = "tool(s) not registered:";
  for (const auto& m : missing) {
    msg += ' ';
    msg += m;
  }
  return msg;
}

}  // namespace agenticdsl
