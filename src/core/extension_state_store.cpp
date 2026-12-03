// src/core/extension_state_store.cpp
// 文件头注释
// 功能描述：扩展自定义状态的读写实现（Pi #55）—— 追加 `custom` entry + 沿链读回。
//
//          关键口径：
//          - 写侧用 `SessionManager::append_typed_entry("custom", meta)`
//            ⇒ 复用 ADR-0079 v1.3 D18 的 entry 形状层（append-only + 类型 + meta）
//            ⇒ **不新造持久化格式**；
//          - `custom` 类型**不进模型上下文**（表驱动投影只放行消息类 entry）
//            ⇒ 扩展状态不会污染模型看到的对话；
//          - 读侧沿**当前分支的 entry 链**（`build_context_entries(last_entry_id())`）
//            ⇒ 重开会话文件后（`load_jsonl`）同样能读到 ⇒ **重启后读回**。
//
// 设计依据：src/core/extension_state_store.h（口径说明）+ ADR-0079 v1.3 D18
// 作者：AgenticDSL / pi-alignment phase 3.2b
// 最后修改日期：2026-12-03

#include "core/extension_state_store.h"

#include "core/session_manager.h"

#include <algorithm>
#include <map>
#include <set>

namespace agenticdsl {

namespace {

/// 自定义状态 entry 的 `type`（ADR-0079 v1.3 D11 的 entry 类型清单内）。
constexpr const char* kExtensionStateEntryType = "custom";

/// `meta` 里的扩展标识键名。
constexpr const char* kExtensionIdKey = "extension_id";

/// `meta` 里的状态载荷键名。
constexpr const char* kExtensionPayloadKey = "payload";

}  // namespace

ExtensionStateStore::ExtensionStateStore(SessionManager* session_manager)
    : session_manager_(session_manager) {}

void ExtensionStateStore::set_session_manager(SessionManager* session_manager) {
  std::lock_guard<std::mutex> lock(mtx_);
  session_manager_ = session_manager;
}

bool ExtensionStateStore::append_extension_state(const std::string& extension_id,
                                                 const nlohmann::json& payload) {
  if (extension_id.empty()) return false;

  SessionManager* sm = nullptr;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    sm = session_manager_;
  }
  if (sm == nullptr) return false;

  nlohmann::json meta = nlohmann::json::object();
  meta[kExtensionIdKey] = extension_id;
  meta[kExtensionPayloadKey] = payload.is_null() ? nlohmann::json::object() : payload;

  try {
    sm->append_typed_entry(kExtensionStateEntryType, std::move(meta));
  } catch (const std::exception&) {
    // 写盘失败（未 open / 磁盘错误）⇒ 视为「未追加」⇒ 由调用方决定是否重试。
    return false;
  }
  return true;
}

std::vector<std::pair<std::string, std::vector<nlohmann::json>>>
ExtensionStateStore::collect_extension_state() const {
  std::vector<std::pair<std::string, std::vector<nlohmann::json>>> out;
  SessionManager* sm = nullptr;
  {
    std::lock_guard<std::mutex> lock(mtx_);
    sm = session_manager_;
  }
  if (sm == nullptr) return out;

  const std::string leaf = sm->last_entry_id();
  if (leaf.empty()) return out;

  std::vector<SessionNode> chain;
  try {
    chain = sm->build_context_entries(leaf);
  } catch (const std::exception&) {
    return out;
  }

  // 按扩展 id 聚合（保持 entry 链的**追加顺序**）。
  std::map<std::string, std::vector<nlohmann::json>> grouped;
  for (const auto& node : chain) {
    if (node.type != kExtensionStateEntryType) continue;
    if (!node.meta.is_object()) continue;
    if (!node.meta.contains(kExtensionIdKey)) continue;
    const auto id = node.meta[kExtensionIdKey];
    if (!id.is_string()) continue;
    const auto& ext_id = id.get_ref<const std::string&>();
    if (ext_id.empty()) continue;
    const nlohmann::json payload = node.meta.contains(kExtensionPayloadKey)
                                       ? node.meta[kExtensionPayloadKey]
                                       : nlohmann::json::object();
    grouped[ext_id].push_back(payload);
  }

  out.reserve(grouped.size());
  for (auto& [ext_id, states] : grouped) {
    out.emplace_back(ext_id, std::move(states));
  }
  return out;
}

std::vector<nlohmann::json> ExtensionStateStore::read_extension_state(
    const std::string& extension_id) const {
  if (extension_id.empty()) return {};
  for (const auto& [ext_id, states] : collect_extension_state()) {
    if (ext_id == extension_id) return states;
  }
  return {};
}

std::vector<std::pair<std::string, std::vector<nlohmann::json>>>
ExtensionStateStore::read_all_extension_state() const {
  return collect_extension_state();
}

}  // namespace agenticdsl
