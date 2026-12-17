#pragma once
#include "cli_options.h"
#include <string>
#include <vector>

namespace pdk_chat_demo {
enum class CliValueKind { flag, string };
enum class CliDestination { mock, session_id, print, mode, provider, fork_node_id, session_name, system_prompt, append_system_prompt, allow_training_capture, tools, no_tools, transcript, no_context_files, trust, yolo, enable_streaming };
struct CliFlagSpec {
  std::string long_name;
  std::string short_name;
  CliValueKind value_kind;
  std::string value_name;
  std::string description;
  CliDestination destination;
};
const std::vector<CliFlagSpec>& cli_flag_declarations();
CliParseResult parse_cli_args(int argc, char* argv[]);

/// 解析最终输出模式（Pi #65/#66）。
///
/// 优先级：显式 `--mode <name>` > `--print` / `-p` > stdin 是否 TTY
/// （TTY ⇒ `interactive`；非 TTY ⇒ `print`，即「非 TTY 自动降级」）。
/// 返回值恒为 `interactive` / `print` / `json` 三者之一。
std::string resolve_cli_mode(const CliOptions& options, bool stdin_is_tty);
}  // namespace pdk_chat_demo
