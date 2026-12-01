#pragma once
#include <string>

namespace pdk_chat_demo {
struct CliOptions {
  bool mock = false;
  bool print = false;
  bool offline = false;
  bool allow_training_capture = false;  // Phase 2: --allow-training-capture (Training-mode distillation capture)
  std::string session_id;
  std::string provider;
  std::string fork_node_id;
  std::string session_name;
  std::string system_prompt;
  std::string append_system_prompt;
  /// 1.4b2：--tools（白名单，逗号分隔）覆盖 config.json 的 agent.tools；
  ///        --no-tools（排除名单，逗号分隔）追加到暴露度策略的 excludes。
  std::string tools;
  std::string no_tools;
  /// 启用 transcript（SessionWriter，`<persist_dir>/transcripts/<session_id>.v1.jsonl`）。
  /// 默认 false（与库默认一致）；`harness.*` 不在白名单（ADR-0090 §二.6）。
  bool transcript = false;
  /// Phase 2.1（Pi #9）：关闭上下文文件读取（`AGENTS.md` 族 + `SYSTEM.md` / `APPEND_SYSTEM.md`）。
  /// CLI 侧**默认开启**（库侧默认关，见 AgentConfig::load_context_files 的说明）。
  bool no_context_files = false;
};
struct CliParseResult {
  bool ok = false;
  bool show_help = false;
  CliOptions options;
  std::string help;
  std::string error;
};
}  // namespace pdk_chat_demo
