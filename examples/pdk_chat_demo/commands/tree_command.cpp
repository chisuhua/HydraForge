#include "commands/tree_command.h"
#include "commands/command_globals.h"
#include <core/session_manager.h>
#include <tui/tree_renderer.h>

#include <exception>
#include <string>
#include <vector>

namespace pdk_chat_demo {

namespace {

/// 该分支的 entry 链（叶 → 根）是否包含 `node_id`。
/// 判据依据 D17 P2：分支叶 = 该分支在**文件序**上最后一条（append-only ⇒ 文件序即时间序）。
bool branch_chain_contains(agenticdsl::SessionManager& sm,
                            const std::string& branch_id,
                            const std::string& node_id) {
  if (node_id.empty()) return false;
  std::string cur = sm.get_branch_leaf(branch_id);
  // 防御：文件异常时不死循环（entry 链长度 ≤ 节点数）。
  for (int guard = 0; guard < 100000; ++guard) {
    if (cur.empty()) return false;
    if (cur == node_id) return true;
    const auto* node = sm.find_node(cur);
    if (node == nullptr) return false;
    cur = node->parent_id;
  }
  return false;
}

}  // namespace

hydraforge::pdk::CommandSpec make_tree_command_spec() {
  hydraforge::pdk::CommandSpec spec;
  spec.name = "/tree";
  spec.description = "render the session branch tree";
  spec.usage = "/tree [branch_id|node_id]";
  spec.plugin_origin = "pdk_chat_demo";
  spec.handler = [](agenticdsl::ToolCallContext&) -> std::string {
    if (g_session_manager == nullptr) {
      return "error: SessionManager not injected";
    }
    std::string arg;
    {
      auto pos = g_current_command_input.find(' ');
      if (pos != std::string::npos) {
        arg = g_current_command_input.substr(pos + 1);
      }
    }
    if (arg.empty()) {
      return render_session_tree(*g_session_manager,
                                 g_session_manager->get_branch_leaf(
                                     g_session_manager->current_branch()));
    }

    // Pi #71（2026-12-04）：选中一条 entry ⇒ **继续在它之后**（= 切到「以它为祖先」的分支）。
    // ⚠️ 解析顺序：**分支 id 优先**（确定性）⇒ 再按节点解析（可能多义 ⇒ 报错并列出候选）。
    std::string target_branch;
    const auto branches = g_session_manager->list_branches();
    for (const auto& bm : branches) {
      if (bm.branch_id == arg ||
          (bm.branch_id.size() > arg.size() &&
           bm.branch_id.compare(0, arg.size(), arg) == 0)) {
        target_branch = bm.branch_id;
        break;
      }
    }
    if (target_branch.empty()) {
      auto match = g_session_manager->get_node_by_short_id(arg);
      if (!match) {
        return "error: ambiguous or unknown branch or node id";
      }
      const std::string short_id = match->id.substr(0, 8);
      std::vector<std::string> containing;
      for (const auto& bm : branches) {
        if (branch_chain_contains(*g_session_manager, bm.branch_id, match->id)) {
          containing.push_back(bm.branch_id);
        }
      }
      if (containing.empty()) {
        return "error: node " + short_id + " is not on any branch";
      }
      if (containing.size() > 1) {
        std::string list;
        for (const auto& b : containing) {
          if (!list.empty()) list += ", ";
          list += b;
        }
        return "error: node " + short_id + " continues on multiple branches (" + list +
               "); specify a branch id instead";
      }
      target_branch = containing.front();
    }

    if (target_branch == g_session_manager->current_branch()) {
      return "already on branch " + target_branch;
    }
    if (g_command_session == nullptr) {
      return "error: chat session not injected";
    }
    // ⚠️ **必须真的换枝**（此前只打印「switched to leaf」却没切 ⇒ 输出说谎）。
    // `switch_branch_with_summary()` 内部：写 `branch_summary` entry → 切分支 → 重建投影；
    // 失败时**返回 0 且不换枝**（不半切）；目标分支不存在时**抛异常**（故此处 catch）。
    std::size_t bytes = 0;
    try {
      bytes = g_command_session->switch_branch_with_summary(target_branch);
    } catch (const std::exception& e) {
      return "error: cannot switch to branch " + target_branch + ": " + e.what();
    }
    if (bytes == 0) {
      return "error: could not switch to branch " + target_branch +
             " (no provider, or branch summary failed; branch unchanged)";
    }
    return "switched to branch " + target_branch + " (branch summary written, " +
           std::to_string(bytes) + " bytes)";
  };
  return spec;
}

}  // namespace pdk_chat_demo
