#pragma once

#include <core/session_manager.h>
#include <optional>
#include <string>
#include <unordered_map>

#include <agenticdsl/pdk/chat_session.h>
#include <agenticdsl/contract/itool_registry.h>  // ToolMetadata (ADR-0092 B1)

namespace agenticdsl { class ToolCoordinator; class CommandRegistry; class SessionManager; class IToolRegistry; }

namespace pdk_chat_demo {

extern agenticdsl::ToolCoordinator* g_command_coordinator;
extern agenticdsl::CommandRegistry* g_command_registry;
extern agenticdsl::SessionManager* g_session_manager;
/// ADR-0092 B1：命令侧取**注册元数据**的唯一入口（`main.cpp` 在注册工具后注入）。
/// 命令 handler 没有其它途径拿到注册表 ⇒ 用它 + `lookup_tool_metadata()`。
extern agenticdsl::IToolRegistry* g_command_tool_registry;
extern hydraforge::pdk::ChatSession* g_command_session;
extern std::string g_current_command_input;

inline constexpr const char* kCommandExitSentinel = "__CMD_EXIT__";
inline constexpr const char kExitCommand[] = "/exit";

/// ADR-0092 B1：从**注册表**查元数据（不现造）。
///
/// 返回 `nullopt` = 该工具未注册 ⇒ 调用方 MUST 拒绝执行并给可读原因（D1.2）。
/// 命令 handler 只能经此函数拿 meta —— `g_command_tool_registry` 由宿主在注册工具后注入。
std::optional<agenticdsl::ToolMetadata> lookup_tool_metadata(const std::string& name);

}  // namespace pdk_chat_demo
