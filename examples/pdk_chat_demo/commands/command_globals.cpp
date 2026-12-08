#include "commands/command_globals.h"
#include <common/tools/command_registry.h>
#include <core/session_manager.h>

#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/pdk/chat_session.h>

#include <optional>
#include <string>

namespace pdk_chat_demo {

agenticdsl::ToolCoordinator* g_command_coordinator = nullptr;
agenticdsl::CommandRegistry* g_command_registry = nullptr;
agenticdsl::SessionManager* g_session_manager = nullptr;
agenticdsl::IToolRegistry* g_command_tool_registry = nullptr;
hydraforge::pdk::ChatSession* g_command_session = nullptr;
std::string g_current_command_input;

std::optional<agenticdsl::ToolMetadata> lookup_tool_metadata(const std::string& name) {
  if (g_command_tool_registry == nullptr) return std::nullopt;
  for (const auto& [n, meta] : g_command_tool_registry->list_metadata()) {
    if (n == name) return meta;
  }
  return std::nullopt;
}

}  // namespace pdk_chat_demo
