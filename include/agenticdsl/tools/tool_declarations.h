// include/agenticdsl/tools/tool_declarations.h
// 工具声明集的**唯一**组装入口（1.4a / ADR-0091 §2.5 的「收窄」面）。
//
// 与相邻头文件的分工：
//  - `tool_specs.h`        : 名字 → ToolSpec（含「无 schema 时显式降级」语义）
//  - `tool_activity_set.h` : 点名 → 活动集（含缺失/去重语义，**不做**暴露度）
//  - 本文件                : 活动集 + 暴露度策略 → { declared / deferred 索引 / hidden / missing }
//
// 语义（必须与 design.md D2 一致）：
//  - `wanted` 为空 = 「全部注册工具」；**空 ≠ 全部 direct** —— 全部按各自 exposure 归档。
//  - `wanted` 点名一个 kDeferred 工具 ⇒ 它**仍只进索引**（不得因被点名而下发 schema）。
//  - `wanted` 点名一个 kHidden 工具 ⇒ 进 hidden，**不算 missing**（它已注册）。
//  - `kDeferred` 索引条目**不带 input_schema**（ADR-0091 §2.5：未暴露的工具不得出现在 schema 里）。
#pragma once

#include "agenticdsl/contract/itool_registry.h"
#include "agenticdsl/contract/tool_exposure_policy.h"
#include "agenticdsl/tools/tool_specs.h"

#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

/// 索引条目：只有名字 + 一行描述（**没有** schema）。
struct ToolIndexEntry {
  std::string name;
  std::string description;
};

/// 一次声明集组装的完整结果。
struct ToolDeclarationResult {
  std::vector<ToolSpec> declared;          ///< 下发给模型的声明（只含 kDirect）
  std::vector<ToolIndexEntry> deferred;    ///< 可按需激活的索引（只含 kDeferred，无 schema）
  std::vector<std::string> hidden;         ///< 被隐藏的工具名（只给审计/计数，不外泄）
  std::vector<std::string> model_only;     ///< 声明集里但**执行前需审批**的工具（1.4b3）
  std::vector<std::string> missing;        ///< 点名了但 registry 里没有
  std::vector<std::string> degraded;       ///< 下发了但缺 input_schema（沿用 tool_specs 语义）
  bool strict = true;                      ///< 缺失是否算失败（与 tool_activity_set 同义）

  /// @brief 是否可用。`strict=false` 时恒为 true（但 `missing` 仍被回报）。
  bool ok() const { return !strict || missing.empty(); }

  /// @brief 可读错误（`missing` 非空时非空）。
  std::string error_message() const {
    if (missing.empty()) return {};
    std::string msg = "tool(s) not registered:";
    for (const auto& m : missing) msg += ' ' + m;
    return msg;
  }
};

/// @brief 组装声明集：活动集 ∩ 暴露度策略。
/// @param registry  工具注册表（metadata 的事实源）
/// @param wanted    白名单；空 = 全部已注册工具
/// @param strict    缺失名是否算失败（legacy `loop/run` 传 false 以保持 WARN 语义）
/// @param activated 已按需激活的工具名（1.4b1）：这些名字**按 kDirect 下发完整 schema**，
///        即便其元数据仍是 kDeferred —— 激活是**会话级**状态，由调用方（harness）持有。
/// @param policy   运行时暴露度策略（1.4b2，可为 nullptr）：覆盖工具自身的 exposure；
///        `excludes` 命中的工具视同 kHidden（不下发、不可按名调用）。
inline ToolDeclarationResult build_tool_declarations(
    const IToolRegistry& registry, const std::vector<std::string>& wanted,
    bool strict = true, const std::vector<std::string>& activated = {},
    const ToolExposurePolicy* policy = nullptr) {
  ToolDeclarationResult out;
  out.strict = strict;

  const auto metadata = registry.list_metadata();
  auto find_meta = [&metadata](const std::string& name) -> const ToolMetadata* {
    for (const auto& [n, m] : metadata) {
      if (n == name) return &m;
    }
    return nullptr;
  };

  // 去重（保持首次出现顺序）
  std::vector<std::string> unique;
  unique.reserve(wanted.size());
  for (const auto& name : wanted) {
    bool seen = false;
    for (const auto& u : unique) {
      if (u == name) { seen = true; break; }
    }
    if (!seen) unique.push_back(name);
  }

  // 已激活集合（线性查找即可：会话级、量级为个位数）
  auto is_activated = [&activated](const std::string& name) {
    for (const auto& a : activated) {
      if (a == name) return true;
    }
    return false;
  };

  std::vector<std::string> direct_names;
  auto classify = [&out, &direct_names, &is_activated, policy](const std::string& name,
                                                                const ToolMetadata& meta) {
    if (is_activated(name)) {
      // 已激活 ⇒ 按 direct 下发（含完整 schema），不再进索引
      direct_names.push_back(name);
      return;
    }
    if (policy != nullptr && policy->is_excluded(name)) {
      // 排除名单 ⇒ 视同 hidden：不下发、不可按名调用（审计可见）
      out.hidden.push_back(name);
      return;
    }
    const ToolExposure exposure =
        policy != nullptr ? policy->resolve(name, meta.exposure) : meta.exposure;
    switch (exposure) {
      case ToolExposure::kDeferred:
        out.deferred.push_back(ToolIndexEntry{
            name, meta.description.empty() ? "(no description)" : meta.description});
        break;
      case ToolExposure::kHidden:
        out.hidden.push_back(name);
        break;
      case ToolExposure::kModelOnly:
        // 模型可见（含完整 schema），但执行前需审批 ⇒ 归入声明集 + 单独记账
        out.model_only.push_back(name);
        direct_names.push_back(name);
        break;
      case ToolExposure::kDirect:
      default:
        direct_names.push_back(name);
        break;
    }
  };

  if (unique.empty()) {
    for (const auto& [name, meta] : metadata) classify(name, meta);
  } else {
    for (const auto& name : unique) {
      const ToolMetadata* meta = find_meta(name);
      if (meta == nullptr) {
        out.missing.push_back(name);
        continue;
      }
      classify(name, *meta);
    }
  }

  // declared 复用 tool_specs 的唯一组装逻辑（含「无 schema 显式降级」）。
  // ⚠️ 不能传空列表：`build_tool_specs` 的空列表语义是「全部」。
  if (!direct_names.empty()) {
    auto built = build_tool_specs(registry, direct_names);
    out.declared = std::move(built.specs);
    out.degraded = std::move(built.degraded);
  }
  return out;
}

}  // namespace agenticdsl
