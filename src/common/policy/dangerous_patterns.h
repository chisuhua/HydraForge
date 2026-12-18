// src/common/policy/dangerous_patterns.h
// 功能描述：ADR-0073 D3 — dangerous pattern 检测 (OWASP 命令注入黑名单)
// 作者：from-roadmap-phase-6c-schema-complete change (Batch 1 Task 2)
// 最后修改日期：2026-08-18
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace agenticdsl::policy {

class DangerousPatterns {
 public:
  // 命令类参数键（单一清单）。
  // 不同工具层的参数名不一致：PDK `shell/exec` 用 "command"，env backend 用 "cmd"。
  // 新增命令类工具时在此登记 —— 不要在调用点各自写 if。
  static constexpr std::array<std::string_view, 2> kCommandArgKeys = {"command", "cmd"};

  // cmd 是否包含任一危险 pattern (大小写不敏感)
  static bool contains_dangerous(std::string_view cmd);

  // 审计日志用: 首个匹配 pattern (无匹配返回空串)
  static std::string first_match(std::string_view cmd);

  // 在 args 的命令类键里查危险模式；命中返回该命令原文，否则 nullopt。
  // ⚠ 单一判据：ToolCoordinator 与 NodeExecutor 都必须调用本函数，
  //   不得各写一套键名判断（历史上只认 "cmd" ⇒ 真实 shell/exec 的 "command" 被漏掉）。
  static std::optional<std::string> find_dangerous_command(const nlohmann::json& args);
};

}  // namespace agenticdsl::policy
