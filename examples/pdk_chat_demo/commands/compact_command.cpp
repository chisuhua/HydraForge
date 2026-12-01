#include "commands/compact_command.h"
#include "commands/command_globals.h"
#include <agenticdsl/pdk/chat_session.h>
#include <core/session_manager.h>

namespace pdk_chat_demo {

hydraforge::pdk::CommandSpec make_compact_command_spec() {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/compact";
  spec.description = "compress the current session transcript (append-only compaction entry)";
  spec.usage = "/compact";
  spec.plugin_origin = "pdk_chat_demo";
  spec.handler = [](agenticdsl::ToolCallContext&) -> std::string {
    // ADR-0079 v1.3 D15：旧的「重写文件」压缩已退役（会不可逆删掉非活跃分支）。
    // 现在压缩 = 追加一条 `compaction` entry + 投影 ⇒ 必须经 ChatSession 的新入口，
    // 因为摘要需要 LLM，而 SessionManager 本身不持有 provider。
    if (g_command_session == nullptr) {
      return "compaction unavailable: no active ChatSession";
    }
    const std::size_t written = g_command_session->compact_now();
    if (written == 0) {
      return "nothing to compact (below threshold / no provider / cancelled)";
    }
    return "Compacted session " +
           (g_session_manager != nullptr ? g_session_manager->current_session_id()
                                         : std::string{}) +
           " (" + std::to_string(written) + " bytes of summary appended)";
  };
  return spec;
}

}  // namespace pdk_chat_demo
