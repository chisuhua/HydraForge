#pragma once

#include <agenticdsl/pdk/chat_session.h>

namespace pdk_chat_demo {

/// `/branch` 命令：**当前会话内**新开一条分支。
///
/// ⚠️ 与 `/fork`（Pi 语义 = **创建新会话**）**语义不同** ⇒ 两者并存、名字不重叠。
hydraforge::pdk::CommandSpec make_branch_command_spec();

}  // namespace pdk_chat_demo
