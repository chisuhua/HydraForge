#pragma once

#include <agenticdsl/contract/itool_registry.h>

namespace pdk_chat_demo {

/// ADR-0092 B1 的单一真源（注册与命令侧共用同一份元数据）。
agenticdsl::ToolMetadata session_branch_metadata();

/// 注册 `session/new_branch` 工具（**当前会话内**新开一条分支）。
///
/// 与 `session/fork`（Pi 语义 = **创建新会话**）**语义不同** ⇒ 两者并存、名字不重叠。
/// 名字用 `new_branch` 而非 `branch`：后者被 legacy `infra.session` 插件占用
/// （它操作自己的 `SessionStore`，与本树的 `SessionManager` 不是一套）。
void register_session_branch_tool(agenticdsl::IToolRegistry& registry);

}  // namespace pdk_chat_demo
