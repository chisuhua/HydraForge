#include "cli_args_parser.h"
#include <algorithm>
#include <cxxopts.hpp>
#include <exception>
#include <iostream>

namespace pdk_chat_demo {
namespace {

constexpr const char* kModeInteractive = "interactive";
constexpr const char* kModePrint = "print";
constexpr const char* kModeJson = "json";
constexpr const char* kModeRpc = "rpc";   // Pi #67/#68

bool is_known_mode(const std::string& mode) {
  return mode == kModeInteractive || mode == kModePrint || mode == kModeJson ||
         mode == kModeRpc;
}

}  // namespace

const std::vector<CliFlagSpec>& cli_flag_declarations() {
  static const std::vector<CliFlagSpec> table = {
    {"mock", "", CliValueKind::flag, "", "Use MockLLMProvider without network requests", CliDestination::mock},
    {"session", "", CliValueKind::string, "ID", "Load the selected persisted session", CliDestination::session_id},
    {"print", "p", CliValueKind::flag, "", "One-shot: run one prompt and print only the final assistant text", CliDestination::print},
    {"provider", "", CliValueKind::string, "NAME", "Override the configured provider for this run", CliDestination::provider},
    // Pi #65/#66：`--offline` 已删除（无本地模型路径，保留只会误导；见 roadmap 3.1「死 flag 处置」）
    {"mode", "", CliValueKind::string, "NAME",
     "Output mode: interactive | print | json | rpc (default: interactive on a TTY, print otherwise)",
     CliDestination::mode},
    {"fork", "", CliValueKind::string, "NODE_ID", "Fork a new branch from the named session node on startup", CliDestination::fork_node_id},
    {"name", "", CliValueKind::string, "SESSION_NAME", "Persist a human-readable name for the new session (ignored when --session loads an existing session)", CliDestination::session_name},
    {"system-prompt", "", CliValueKind::string, "TEXT", "Replace the default system prompt with TEXT (overwrites)", CliDestination::system_prompt},
    {"append-system-prompt", "", CliValueKind::string, "TEXT", "Append TEXT after the default system prompt, separated by one newline", CliDestination::append_system_prompt},
    {"allow-training-capture", "", CliValueKind::flag, "",
     "Enable Training-mode distillation capture (requires real LLM provider, rejected in mock mode)",
     CliDestination::allow_training_capture},
    // 1.4b2：追加在表尾，避免既有下标漂移
    {"tools", "", CliValueKind::string, "LIST",
     "Comma-separated tool whitelist (overrides agent.tools from config.json)", CliDestination::tools},
    {"no-tools", "", CliValueKind::string, "LIST",
     "Comma-separated tool exclusion list (names or prefixes ending with *)", CliDestination::no_tools},
    {"transcript", "", CliValueKind::flag, "",
     "Write a session transcript (SessionWriter, D6 whitelist) under <persist_dir>/transcripts/",
     CliDestination::transcript},
    // Phase 2.1（Pi #9）：追加在表尾，避免既有下标漂移
    {"no-context-files", "", CliValueKind::flag, "",
     "Do not read AGENTS.md / SYSTEM.md / APPEND_SYSTEM.md into the system prompt",
     CliDestination::no_context_files},
    // Pi 4.3（#60 / #61 / ADR-0092）：项目信任与审批逃生口（追加在表尾，避免下标漂移）
    {"trust", "", CliValueKind::string, "trusted|untrusted",
     "Explicitly trust or distrust the project (skips the saved-decision lookup)",
     CliDestination::trust},
    {"yolo", "", CliValueKind::flag, "",
     "Skip approval prompts for dangerous tools (explicit escape hatch; off by default)",
     CliDestination::yolo},
    {"enable-streaming", "", CliValueKind::flag, "",
     "Opt in to TurnProviderAdapter streaming bridge (default off; behavior unchanged)",
     CliDestination::enable_streaming},
  };
  return table;
}

CliParseResult parse_cli_args(int argc, char* argv[]) {
  CliParseResult result;
  cxxopts::Options options("pdk_chat_demo", "HydraForge PDK chat demo");
  for (const auto& spec : cli_flag_declarations()) {
    const std::string spelling = spec.short_name.empty() ? spec.long_name : spec.short_name + "," + spec.long_name;
    if (spec.value_kind == CliValueKind::string)
      options.add_options()(spelling, spec.description, cxxopts::value(), spec.value_name);
    else
      options.add_options()(spelling, spec.description);
  }
  options.add_options()("help", "Show generated usage");
  try {
    const auto parsed = options.parse(argc, argv);
    result.help = options.help();
    result.show_help = parsed.count("help") != 0;
    if (!result.show_help) {
      result.options.mock = parsed["mock"].as<bool>();
      result.options.print = parsed["print"].as<bool>();
      result.options.allow_training_capture = parsed["allow-training-capture"].as<bool>();
      result.options.transcript = parsed["transcript"].as<bool>();
      result.options.no_context_files = parsed["no-context-files"].as<bool>();
      if (parsed.count("trust")) result.options.trust = parsed["trust"].as<std::string>();
      result.options.yolo = parsed.count("yolo") > 0;
      result.options.enable_streaming = parsed.count("enable-streaming") > 0;
      if (parsed.count("session")) result.options.session_id = parsed["session"].as<std::string>();
      if (parsed.count("provider")) result.options.provider = parsed["provider"].as<std::string>();
      if (parsed.count("fork")) result.options.fork_node_id = parsed["fork"].as<std::string>();
      if (parsed.count("name")) result.options.session_name = parsed["name"].as<std::string>();
      if (parsed.count("system-prompt")) result.options.system_prompt = parsed["system-prompt"].as<std::string>();
      if (parsed.count("append-system-prompt")) result.options.append_system_prompt = parsed["append-system-prompt"].as<std::string>();
      if (parsed.count("tools")) result.options.tools = parsed["tools"].as<std::string>();
      if (parsed.count("no-tools")) result.options.no_tools = parsed["no-tools"].as<std::string>();
      if (parsed.count("mode")) {
        const std::string mode = parsed["mode"].as<std::string>();
        if (!is_known_mode(mode)) {
          result.error = "--mode '" + mode + "' is not one of interactive|print|json|rpc. Use --help for usage.";
          return result;
        }
        result.options.mode = mode;
      }
      result.options.positional = parsed.positional_;
    }
    result.ok = true;
  } catch (const std::exception& error) {
    result.error = std::string(error.what()) + ". Use --help for usage.";
    result.help = options.help();
  }
  return result;
}

std::string resolve_cli_mode(const CliOptions& options, bool stdin_is_tty) {
  if (!options.mode.empty()) return options.mode;
  if (options.print) return kModePrint;
  // Pi #65：非 TTY 自动降级（脚本/管道里不该卡在交互提示上）
  return stdin_is_tty ? std::string(kModeInteractive) : std::string(kModePrint);
}
}  // namespace pdk_chat_demo
