#pragma once
#include <string>
#include <vector>

namespace pdk_chat_demo {
struct CliOptions {
  bool mock = false;
  /// 一次性执行（`--print` / `-p`）。等价于 `--mode print`。
  bool print = false;
  /// 输出模式：`interactive` / `print` / `json` / `rpc`。空 = 按 stdin 是否 TTY 自动判定
  /// （TTY ⇒ interactive；非 TTY ⇒ print，与 Pi 的「非 TTY 自动降级」一致）。
  std::string mode;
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
  /// Pi 4.3 / #60：项目信任的 CLI 显式决策（三态）。
  /// 空 = 没给 ⇒ 走「已存决策 → 询问」；`trusted` / `untrusted` = 显式覆盖。
  std::string trust;
  /// Pi 4.3 / ADR-0092 B3：跳过危险工具的审批提示（显式逃生口，**默认关**）。
  bool yolo = false;
  /// coding-agent-toolcall-streaming AC-14：显式 opt-in 流式桥接（默认关 ⇒ 既有行为不变）。
  bool enable_streaming = false;
  /// 位置参数（Pi #65 `--print` 的 prompt；多段以单个空格拼接）。
  std::vector<std::string> positional;
};
struct CliParseResult {
  bool ok = false;
  bool show_help = false;
  CliOptions options;
  std::string help;
  std::string error;
};
}  // namespace pdk_chat_demo
