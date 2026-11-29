// include/agenticdsl/contract/tool_exposure_policy.h
// 工具暴露度策略（1.4b2）—— **运行时**的曝光度覆盖与排除名单。
//
// 与 `ToolMetadata::exposure` 的关系（优先级，后者覆盖前者）：
//   1. `ToolMetadata::exposure`（工具作者声明的**静态默认**，默认 kDirect）
//   2. 本策略的 `exposure_rules`（宿主/用户按名字或前缀覆盖）
//   3. 本策略的 `excludes`（排除名单 ⇒ 视同 hidden：不下发、不可按名调用）
//
// 设计依据：ADR-0091 §2.5（声明集 = 暴露度策略的输出）；Oracle 建议 1（策略与元数据分离，
// 避免改 `ToolMetadata` 结构体与 PDK ABI）。
//
// 放在 contract 层的理由：PDK 公开头（`include/agenticdsl/pdk/chat_session.h`）只允许依赖
// `agenticdsl/contract/*.h`（ADR-0021 §3.5）⇒ 策略类型必须落 contract 才能被 AgentConfig 持有。
#pragma once

#include "common/policy/execution_policy.h"  // ToolExposure（与 ToolMetadata 同处）

#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

/// 工具暴露度策略（会话/宿主级）。
struct ToolExposurePolicy {
  /// 曝光度规则：`{工具名或前缀, 曝光度}`。**按声明顺序**解析，后出现的规则覆盖先出现的；
  /// 前缀写法以 `*` 结尾（如 `shell/*`）；无匹配规则时用工具自身的 `ToolMetadata::exposure`。
  std::vector<std::pair<std::string, ToolExposure>> exposure_rules;

  /// 排除名单（工具名或前缀）：命中的工具视同 `kHidden` —— 不进声明集、不进索引、按名调用被拒。
  std::vector<std::string> excludes;

  /// @brief 规则是否命中工具名。`rule` 以 `*` 结尾 ⇒ 前缀匹配，否则精确匹配。
  static bool rule_matches(const std::string& rule, const std::string& tool_name) {
    if (rule.empty()) return false;
    if (rule.back() == '*') {
      const std::string prefix = rule.substr(0, rule.size() - 1);
      return tool_name.rfind(prefix, 0) == 0;
    }
    return rule == tool_name;
  }

  /// @brief 该工具是否被排除。
  bool is_excluded(const std::string& tool_name) const {
    for (const auto& e : excludes) {
      if (rule_matches(e, tool_name)) return true;
    }
    return false;
  }

  /// @brief 策略解析出的曝光度；无匹配规则 ⇒ `fallback`（= 工具自身的 exposure）。
  ToolExposure resolve(const std::string& tool_name, ToolExposure fallback) const {
    ToolExposure out = fallback;
    for (const auto& [rule, exposure] : exposure_rules) {
      if (rule_matches(rule, tool_name)) out = exposure;
    }
    return out;
  }
};

}  // namespace agenticdsl
