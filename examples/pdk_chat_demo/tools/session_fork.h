#pragma once

#include <agenticdsl/contract/itool_registry.h>

namespace pdk_chat_demo {

/// ADR-0092 B1 的单一真源：注册与命令侧 MUST 用同一份元数据。
///
/// 为什么需要它（ADR-0092 §背景 路径 3）：命令 handler 只拿得到 `ToolCallContext`，
/// 没有 registry 句柄；此前它**现造**了一份残缺 meta（缺 `category` / `approval`）⇒
/// 策略看不到真实的审批声明。本函数让两侧共用同一处定义。
agenticdsl::ToolMetadata session_fork_metadata();

void register_session_fork_tool(agenticdsl::IToolRegistry& registry);

}  // namespace pdk_chat_demo
