// src/core/extension_state_store.h
// 文件头注释
// 功能描述：扩展自定义状态的读写（Pi #55）—— 落在**会话 entry 层**。
//
//          为什么落在会话 entry 层（而不是另起一个状态文件）：
//          ADR-0079 v1.3 D18 的 **append-only entry + 表驱动投影**已 ship
//          （`SessionManager::append_typed_entry` / `project_context`），
//          且 `custom` 类型在 entry 类型清单内 ⇒ 本类只补「扩展写 + 恢复读」两件事，
//          **不新造第二套持久化**（否则「状态在哪、怎么恢复」会有两个答案）。
//
//          写：追加一条 `type: "custom"` 的 entry（`meta` = `{extension_id, payload}`）
//          ⇒ **不进模型上下文**（投影跳过非消息类型，与 `usage` / `compaction` 同口径）。
//          读：沿当前分支的 entry 链（`build_context_entries(last_entry_id())`）过滤
//          `type == "custom"` 且 `meta["extension_id"]` 匹配 ⇒ 会话文件重开即可见
//          （**重启后读回**）。
//
//          ⚠️ 放在 `src/core/`（不是 `src/common/`）：它依赖 `SessionManager`
//          （core 层符号）⇒ 放 common 会让链接 agenticdsl_common 的 PDK .so
//          出现未定义符号（agenticdsl_common 被链进 PDK 插件，见根 CMakeLists）。
//
// 设计依据：ADR-0079 v1.3 D18（entry 形状层）+ include/agenticdsl/contract/iextension_registry.h
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03
#pragma once

#include "agenticdsl/contract/iextension_registry.h"

#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace agenticdsl {

class SessionManager;

/// 扩展自定义状态的读写器（会话 entry 层实现）。
///
/// 线程安全：内部加锁（宿主可能在多个扩展回调里并发写状态）。
class ExtensionStateStore : public IExtensionStateStore {
 public:
  explicit ExtensionStateStore(SessionManager* session_manager = nullptr);
  ~ExtensionStateStore() override = default;

  ExtensionStateStore(const ExtensionStateStore&) = delete;
  ExtensionStateStore& operator=(const ExtensionStateStore&) = delete;

  /// 注入会话管理器（**非拥有**；宿主在会话就绪后注入）。
  void set_session_manager(SessionManager* session_manager);

  bool append_extension_state(const std::string& extension_id,
                              const nlohmann::json& payload) override;
  std::vector<nlohmann::json> read_extension_state(
      const std::string& extension_id) const override;
  std::vector<std::pair<std::string, std::vector<nlohmann::json>>>
      read_all_extension_state() const override;

 private:
  /// 收集当前分支 entry 链上的全部自定义状态（`extension_id` → 状态列表）。
  std::vector<std::pair<std::string, std::vector<nlohmann::json>>>
  collect_extension_state() const;

  mutable std::mutex mtx_;
  SessionManager* session_manager_ = nullptr;
};

}  // namespace agenticdsl
