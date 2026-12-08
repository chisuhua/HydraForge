#pragma once

#include <agenticdsl/contract/itool_registry.h>

namespace pdk_chat_demo {

/// ADR-0092 B1 的单一真源（注册与命令侧共用同一份元数据）。
agenticdsl::ToolMetadata session_clone_metadata();

void register_session_clone_tool(agenticdsl::IToolRegistry& registry);

}  // namespace pdk_chat_demo
