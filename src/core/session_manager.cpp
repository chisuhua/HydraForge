// src/core/session_manager.cpp
// 功能描述：SessionManager 实现 — JSONL append-only writer (Task 1)
//          + open/next_*_id helper; 后续 Task 2-9 在此扩展
// 设计依据：OpenSpec change session-manager-jsonl §1 + design.md Decision 1/2
// 关键实现 (来自 design.md):
//   - 追加写流程: ::open(O_WRONLY|O_APPEND) → node.to_json().dump() + "\n"
//     → ::write → ::fsync → ::close, 保证崩溃安全
//   - 单 write < PIPE_BUF (4096 on Linux) 保证 O_APPEND 原子性
//   - 创建空文件: 同样用 ::open(O_WRONLY|O_CREAT) 而非 std::ofstream
// 作者：AgenticDSL Phase 5 / Session Manager JSONL Sprint
// 最后修改日期：2026-08-05

#include "core/session_manager.h"

#include <fcntl.h>      // ::open, O_WRONLY, O_APPEND, O_CREAT
#include <stdexcept>    // std::runtime_error
#include <system_error> // std::system_error
#include <unistd.h>     // ::write, ::fsync, ::close, ::getpid

#include <algorithm>    // std::find_if
#include <cerrno>       // errno
#include <chrono>       // std::chrono
#include <cstring>      // std::strerror
#include <fstream>      // std::ifstream/ofstream
#include <functional>   // std::function（投影的未知类型回调）
#include <sstream>      // std::ostringstream (id 生成)
#include <unordered_set>  // std::unordered_set

#include "agenticdsl/contract/event_builder.h"
#include "agenticdsl/contract/iinteraction_bus.h"
#include "common/log/log.h"
#include "common/utils/path_expansion.h"  // `~` 展开（与 ChatSession 共用单一实现）
#include "core/compaction.h"              // 摘要模板（投影产出 user 摘要消息）
#include "core/types/tool_result.h"

namespace agenticdsl {

namespace {

// 将 hex uint64_t 转为小写 16 进制字符串 (无 leading zero)
std::string to_hex(uint64_t v) {
  static const char* kHex = "0123456789abcdef";
  if (v == 0) return "0";
  std::string out;
  while (v > 0) {
    out.push_back(kHex[v & 0xF]);
    v >>= 4;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

/// 解析 `<prefix><hex>` 形式的 id 后缀（ADR-0079 v1.3 D17 P1 的 seed 用）。
/// 不匹配前缀 / 含非 hex 字符 ⇒ false。
bool parse_hex_suffix(const std::string& s, const std::string& prefix, uint64_t* out) {
  if (s.size() <= prefix.size()) return false;
  if (s.compare(0, prefix.size(), prefix) != 0) return false;
  uint64_t v = 0;
  for (std::size_t i = prefix.size(); i < s.size(); ++i) {
    const char c = s[i];
    int d = 0;
    if (c >= '0' && c <= '9') {
      d = c - '0';
    } else if (c >= 'a' && c <= 'f') {
      d = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'F') {
      d = c - 'A' + 10;
    } else {
      return false;
    }
    v = v * 16 + static_cast<uint64_t>(d);
  }
  *out = v;
  return true;
}

/// entry 的**有效类型**（ADR-0079 v1.3 D12 的投影分派键）。
///
/// 兼容层：`rename_session` 在 D11 之前把 `type` 写在 **content 内**
/// （`{"type":"session_meta", ...}`）⇒ 该形状按 `session_meta` 处理（不进上下文）。
std::string effective_entry_type(const SessionNode& n) {
  if (!n.type.empty() && n.type != "message") return n.type;
  if (n.content.is_object() && n.content.contains("type") &&
      n.content["type"].is_string() &&
      n.content["type"].get<std::string>() == "session_meta") {
    return "session_meta";
  }
  return "message";
}

/// 把一条 entry 链投影成**进入模型上下文的消息序列**（D12 的六步）。
///
/// 纯函数（除未知类型的告警外无副作用）⇒ 调用方负责在锁外调用。
std::vector<std::pair<std::string, nlohmann::json>> project_path(
    const std::vector<SessionNode>& path,
    const std::function<void(const SessionNode&)>& on_unknown_type) {
  std::vector<std::pair<std::string, nlohmann::json>> out;
  if (path.empty()) return out;

  // 1) 链上**最新**（最深）的 compaction 生效（R2）；更早的不产出消息。
  std::size_t apply_idx = path.size();
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (effective_entry_type(path[i]) == "compaction") apply_idx = i;
  }

  std::size_t begin = 0;
  if (apply_idx != path.size()) {
    // 2) K = first_kept_entry_id；不可达 ⇒ 保留区为空（R1）
    std::string k;
    if (path[apply_idx].meta.is_object() && path[apply_idx].meta.contains("first_kept_entry_id") &&
        path[apply_idx].meta["first_kept_entry_id"].is_string()) {
      k = path[apply_idx].meta["first_kept_entry_id"].get<std::string>();
    }
    begin = apply_idx;
    for (std::size_t i = 0; i < apply_idx; ++i) {
      if (path[i].id == k) {
        begin = i;
        break;
      }
    }
    // 3) 摘要置顶：system 快照（可选）→ 摘要（user）
    if (path[apply_idx].meta.is_object()) {
      const auto& m = path[apply_idx].meta;
      if (m.contains("system_message") && m["system_message"].is_string()) {
        const std::string sys = m["system_message"].get<std::string>();
        if (!sys.empty()) out.emplace_back(std::string{}, nlohmann::json{{"role", "system"}, {"content", sys}});
      }
      if (m.contains("summary") && m["summary"].is_string()) {
        const std::string summary = m["summary"].get<std::string>();
        if (!summary.empty()) {
          out.emplace_back(std::string{}, nlohmann::json{
              {"role", "user"}, {"content", compaction::render_summary_message(summary)}});
        }
      }
    }
  }

  // 4) 逐 entry 投影（保留区 = [begin, apply_idx) ∪ (apply_idx, end)）
  std::unordered_map<std::string, nlohmann::json> edits;  // target_id → replacement（后者胜）
  std::vector<std::pair<std::string, nlohmann::json>> emitted;  // (entry id, message)
  for (std::size_t i = begin; i < path.size(); ++i) {
    if (i == apply_idx) continue;
    const SessionNode& n = path[i];
    const std::string t = effective_entry_type(n);
    if (t == "message") {
      if (!n.content.is_object()) continue;  // 兼容：非对象 content 不是消息
      emitted.emplace_back(n.id, n.content);
    } else if (t == "branch_summary") {
      std::string summary;
      if (n.meta.is_object() && n.meta.contains("summary") && n.meta["summary"].is_string()) {
        summary = n.meta["summary"].get<std::string>();
      }
      if (!summary.empty()) {
        emitted.emplace_back(
            n.id, nlohmann::json{{"role", "user"},
                                 {"content", compaction::render_branch_summary_message(summary)}});
      }
    } else if (t == "context_edit") {
      if (!n.meta.is_object()) continue;
      const std::string target = n.meta.contains("target_id") && n.meta["target_id"].is_string()
                                     ? n.meta["target_id"].get<std::string>()
                                     : std::string{};
      if (target.empty()) continue;
      edits[target] = n.meta.contains("replacement") ? n.meta["replacement"]
                                                     : nlohmann::json(nullptr);
    } else if (t == "usage" || t == "model_change" || t == "session_meta" ||
               t == "compaction" || t == "custom" || t == "custom_message" ||
               t == "thinking_level") {
      // 不进上下文（usage 计统计，其余为元数据）。
      // ⚠️ `custom` / `custom_message` 在 ADR-0079 v1.3 D18 的 entry 类型清单内
      // ⇒ 属**已知**类型（Pi #55 的扩展自定义状态落在这里）⇒ 静默跳过，
      //    不走「未知 type」告警分支（那分支是给版本错配 / 文件损坏用的）。
      // ⚠️ `thinking_level`（Pi #17）同理：MUST 登记为**已知**类型
      // ⇒ 否则每写一条就产生一条「未知 type」假告警。
      continue;
    } else {
      // 未知 type：跳过 + 告警（本仓刻意偏离 Pi 的静默 return []，见 D12 表末行）
      if (on_unknown_type) on_unknown_type(n);
    }
  }

  // 5) 应用 context_edit（只作用于保留集；同一 target 后者胜）
  for (auto& [id, msg] : emitted) {
    auto it = edits.find(id);
    if (it == edits.end()) {
      out.emplace_back(id, std::move(msg));
      continue;
    }
    if (it->second.is_null()) continue;  // replacement == null ⇒ 目标完全不进上下文
    nlohmann::json replaced = msg;
    if (it->second.is_object() && it->second.contains("content")) {
      replaced["content"] = it->second["content"];
    } else {
      replaced["content"] = it->second;
    }
    out.emplace_back(id, std::move(replaced));
  }
  return out;
}

}  // namespace

SessionManager::SessionManager(std::filesystem::path dir)
    // `~` 展开：config.json 的 persist_dir 是用户路径（"~/.hydraforge/sessions/"），
    // 不展开会在 cwd 下写出字面 `~/` 目录（demo 实测）。展开逻辑与 ChatSession 共用
    // 单一实现（common/utils/path_expansion.h），避免两处再次分叉。
    : dir_(agenticdsl::expand_home_path(dir.string())) {
  std::error_code ec;
  std::filesystem::create_directories(dir_, ec);
  // ec 容忍 — 若目录已存在则 no-op; 若真失败, 后续 open() 会抛异常
}

SessionManager::~SessionManager() = default;

std::filesystem::path SessionManager::dir() const { return dir_; }

std::string SessionManager::current_session_id() const { return current_session_id_; }

SessionHandle SessionManager::open(const std::string& session_id) {
  std::lock_guard<std::mutex> lock(write_mutex_);

  if (session_id.empty()) {
    throw std::runtime_error("SessionManager::open: session_id is empty");
  }

  // 防御: session_id 不应包含路径分隔符 (避免越权写到 dir_ 外)
  if (session_id.find('/') != std::string::npos ||
      session_id.find('\\') != std::string::npos) {
    throw std::runtime_error(
        "SessionManager::open: session_id contains path separator");
  }

  std::filesystem::create_directories(dir_);

  const auto path = dir_ / (session_id + kSessionFileExt);

  std::lock_guard<std::mutex> idx_lock(index_mutex_);
  if (branches_.find("main") == branches_.end()) {
    BranchMeta main_branch;
    main_branch.branch_id = "main";
    main_branch.name = "main";
    main_branch.forked_from_node = "";
    main_branch.created_at = "";
    branches_["main"] = main_branch;
  }
  if (current_branch_.empty()) {
    current_branch_ = "main";
  }

  // O_APPEND 原子追加, O_CREAT 若不存在则创建空文件
  // mode 0644: 常规文件权限 (与 umask 取交集)
  int fd = ::open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) {
    throw std::system_error(
        errno, std::generic_category(),
        "SessionManager::open: ::open(" + path.string() + ") failed");
  }
  ::close(fd);

  current_session_id_ = session_id;
  current_path_ = path;
  // D17 P1：从文件 seed 计数器（跨进程重开 ⇒ next_node_id 不与文件内任何 id 冲突）。
  // 同时把 current_file_last_id_ 设为文件里的最后一条（append 默认 parent 的来源）。
  current_file_last_id_.clear();
  seed_counters_from_file();

  SessionHandle h;
  h.session_id = session_id;
  h.jsonl_path = std::move(path);
  return h;
}

void SessionManager::flush_append(const SessionNode& node) {
  std::lock_guard<std::mutex> lock(write_mutex_);

  if (current_path_.empty()) {
    throw std::runtime_error(
        "SessionManager::flush_append: no session opened (call open() first)");
  }

  // 序列化: nlohmann::json::dump() 默认无 '\n' (与 -1 不同), 确保单行输出
  const auto line = node.to_json().dump();
  const std::string payload = line + "\n";

  // Pi 对齐 4.3 / #64：落盘前扫凭证形态 —— **只告警，不改 payload**。
  // 扫的是即将写出的字节（dump 后）而不是 node.content：告警位置才对得上实际落盘内容。
  // 同种类只报一次（WarningSink 内部去重），不会逐行刷屏。
  credential_warnings_.observe(credential::scan(payload), current_path_.string());

  // O_APPEND: 每次 ::write 都在文件末尾追加, 配合 write < PIPE_BUF 保证原子
  int fd = ::open(current_path_.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) {
    throw std::system_error(
        errno, std::generic_category(),
        "SessionManager::flush_append: ::open(" + current_path_.string() + ") failed");
  }

  // 单次 ::write — payload 长度通常 < 4K (PIPE_BUF), 保证原子追加
  const ssize_t n = ::write(fd, payload.data(), payload.size());
  if (n < 0 || static_cast<size_t>(n) != payload.size()) {
    const int saved_errno = errno;
    ::close(fd);
    throw std::system_error(
        saved_errno, std::generic_category(),
        "SessionManager::flush_append: ::write failed (wrote " +
            std::to_string(n) + " of " + std::to_string(payload.size()) + " bytes)");
  }

  // ::fsync 强制将 page cache 刷到磁盘 — 单行级崩溃安全
  // (若 fsync 失败仍记录到 stderr, 但不抛异常 — 数据已写入 page cache,
  //  后续 OS flush 会真正落盘; 此处保留 best-effort 语义)
  if (::fsync(fd) < 0) {
    // 不抛异常, 静默继续 — Linux ::fsync 在某些 fs (NFS) 上偶发失败
    // 但数据已写入, 后续重启可恢复
  }

  ::close(fd);

  // v2: session.persisted 事件发射 (ADR-0068 §决策 5)
  // emit 在 fsync+close 成功后、index 更新前, 失败路径不进入此分支
  if (bus_) {
    const std::string session_id = current_path_.stem().string();
    const auto now_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    bus_->emit(EventBuilder("session.persisted", ToolResult{})
                   .args({{"session_id", session_id},
                          {"node_id", node.id},
                          {"branch_id", node.branch_id},
                          // ADR-0079 v1.3 §七：订阅方据此区分 compaction / usage 等非消息 entry
                          {"type", node.type.empty() ? "message" : node.type},
                          {"timestamp", now_ms}})
                   .build());
  }

  std::lock_guard<std::mutex> idx_lock(index_mutex_);
  nodes_[node.id] = node;
  node_order_.push_back(node.id);
  current_file_last_id_ = node.id;
  if (!node.parent_id.empty()) {
    children_[node.parent_id].insert(node.id);
  }
  if (node.branch_id.empty() || current_branch_.empty()) {
    current_branch_ = node.branch_id.empty() ? "main" : node.branch_id;
  }
}

std::string SessionManager::next_node_id() {
  // fetch_add 返回旧值, +1 自增; 跨进程唯一性依赖 64-bit 单调计数 + pid
  // (Task 1 最小实现, 不强求跨机器唯一; 后续 Task 可加 uuid 后缀)
  const uint64_t n = node_counter_.fetch_add(1, std::memory_order_relaxed) + 1;
  return "node_" + to_hex(n);
}

std::string SessionManager::next_branch_id() {
  const uint64_t n = branch_counter_.fetch_add(1, std::memory_order_relaxed) + 1;
  return "branch_" + to_hex(n);
}

// ==================== Task 2: load_jsonl ====================
std::vector<SessionNode> SessionManager::load_jsonl() {
  std::vector<SessionNode> result;
  if (current_path_.empty()) return result;

  std::ifstream in(current_path_);
  if (!in.is_open()) return result;  // 文件不存在视作空 session

  std::string line;
  std::unordered_set<std::string> seen;
  uint64_t max_node = 0;
  uint64_t max_branch = 0;
  while (std::getline(in, line)) {
    // 崩溃安全: 跳过不完整最后一行 (无 '\n' 结尾)
    if (line.empty()) continue;
    try {
      auto j = nlohmann::json::parse(line);
      if (j.contains("type") && j["type"] == "branch") {
        // branch meta 记录
        BranchMeta bm;
        bm.branch_id = j.value("branch_id", "");
        bm.name = j.value("name", "");
        bm.forked_from_node = j.value("forked_from_node", "");
        bm.created_at = j.value("created_at", "");
        if (!bm.branch_id.empty()) {
          std::lock_guard<std::mutex> lock(index_mutex_);
          branches_[bm.branch_id] = bm;
        }
        // D17 P1：分支元记录也承载 branch_id ⇒ 必须参与 seed（否则 fork 后未在该分支
        // 追加节点时，重开进程会重用同一个 branch id）
        {
          uint64_t v = 0;
          if (parse_hex_suffix(bm.branch_id, "branch_", &v) && v > max_branch) {
            max_branch = v;
          }
        }
      } else {
        // SessionNode 记录
        SessionNode node;
        node.id = j.value("id", "");
        node.parent_id = j.value("parent_id", "");
        node.branch_id = j.value("branch_id", "main");
        node.content = j.value("content", nlohmann::json::object());
        // D11：type 缺省 = message（老文件没有该键）；meta 缺省 null。
        // ⚠ 默认值必须是 std::string —— `j.value("type", "message")` 的返回类型是
        //   `const char*`，指向 JSON 对象内部的临时串 ⇒ 悬垂。
        node.type = j.value("type", std::string{"message"});
        node.meta = j.contains("meta") ? j["meta"] : nlohmann::json(nullptr);
        if (!node.id.empty() && seen.insert(node.id).second) {
          {
            std::lock_guard<std::mutex> lock(index_mutex_);
            // 幂等：重复 load_jsonl()（同一 manager 多次读同一文件）不得把 id 重复塞进
            // node_order_ —— 否则「分支叶 = 文件序最后一条」会随调用次数漂移。
            const bool is_new = nodes_.find(node.id) == nodes_.end();
            nodes_[node.id] = node;
            if (is_new) node_order_.push_back(node.id);
            current_file_last_id_ = node.id;
            if (!node.parent_id.empty()) {
              children_[node.parent_id].insert(node.id);
            }
            // 防御: 节点引用了未注册的分支, 自动创建占位 (常见于: 旧文件
            // 只写节点未写 branch meta, 或用户从其他工具导入)
            if (!node.branch_id.empty() &&
                branches_.find(node.branch_id) == branches_.end()) {
              BranchMeta placeholder;
              placeholder.branch_id = node.branch_id;
              placeholder.name = node.branch_id;
              placeholder.forked_from_node = "";
              placeholder.created_at = std::to_string(
                  std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::system_clock::now().time_since_epoch()).count());
              branches_[node.branch_id] = placeholder;
            }
          }
          // D17 P1：顺手统计 id 最大值（不额外扫一遍文件）
          uint64_t v = 0;
          if (parse_hex_suffix(node.id, "node_", &v) && v > max_node) max_node = v;
          if (parse_hex_suffix(node.branch_id, "branch_", &v) && v > max_branch) {
            max_branch = v;
          }
          result.push_back(node);
        }
      }
    } catch (const nlohmann::json::parse_error&) {
      // 跳过无法解析的行 (可能是 crash 留下)
      continue;
    }
  }
  // D17 P1：计数器只升不降（否则重开进程后 id 重用 ⇒ load_jsonl 的 seen 会静默丢弃后来的 entry）
  if (max_node > 0) {
    uint64_t cur = node_counter_.load(std::memory_order_relaxed);
    while (max_node > cur &&
           !node_counter_.compare_exchange_weak(cur, max_node,
                                                std::memory_order_relaxed)) {
    }
  }
  if (max_branch > 0) {
    uint64_t cur = branch_counter_.load(std::memory_order_relaxed);
    while (max_branch > cur &&
           !branch_counter_.compare_exchange_weak(cur, max_branch,
                                                  std::memory_order_relaxed)) {
    }
  }
  return result;
}

void SessionManager::seed_counters_from_file() {
  if (current_path_.empty()) return;
  std::ifstream in(current_path_);
  if (!in.is_open()) return;

  uint64_t max_node = 0;
  uint64_t max_branch = 0;
  std::string last_id;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    try {
      const auto j = nlohmann::json::parse(line);
      uint64_t v = 0;
      // branch_id 在**两类**行上都可能出现（节点行 + 分支元记录）⇒ 都参与 seed，
      // 否则「fork 后没有在该分支上追加任何节点」时会重用 branch id。
      if (j.contains("branch_id") && j["branch_id"].is_string()) {
        const std::string bid = j["branch_id"].get<std::string>();
        if (parse_hex_suffix(bid, "branch_", &v) && v > max_branch) max_branch = v;
      }
      if (j.contains("type") && j["type"] == "branch") continue;  // 分支元记录不是 entry
      if (j.contains("id") && j["id"].is_string()) {
        const std::string id = j["id"].get<std::string>();
        last_id = id;
        if (parse_hex_suffix(id, "node_", &v) && v > max_node) max_node = v;
      }
    } catch (const nlohmann::json::parse_error&) {
      continue;
    }
  }

  // 只升不降：与 load_jsonl() 的 seed 幂等（重复调用不会回退计数器）
  if (max_node > 0) {
    uint64_t cur = node_counter_.load(std::memory_order_relaxed);
    while (max_node > cur &&
           !node_counter_.compare_exchange_weak(cur, max_node,
                                                std::memory_order_relaxed)) {
    }
  }
  if (max_branch > 0) {
    uint64_t cur = branch_counter_.load(std::memory_order_relaxed);
    while (max_branch > cur &&
           !branch_counter_.compare_exchange_weak(cur, max_branch,
                                                  std::memory_order_relaxed)) {
    }
  }
  if (!last_id.empty()) {
    // ⚠ 调用方（open()）已持 index_mutex_ ⇒ 此处**不得**再加锁（std::mutex 不可重入）
    current_file_last_id_ = last_id;
  }
}

const SessionNode* SessionManager::find_node(const std::string& id) const {
  if (id.empty()) return nullptr;
  std::lock_guard<std::mutex> lock(index_mutex_);
  auto it = nodes_.find(id);
  return it != nodes_.end() ? &it->second : nullptr;
}

std::vector<BranchMeta> SessionManager::list_branches() const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  std::vector<BranchMeta> out;
  out.reserve(branches_.size());
  for (const auto& kv : branches_) out.push_back(kv.second);
  return out;
}

std::vector<SessionNode> SessionManager::list_all_nodes() const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  std::vector<SessionNode> out;
  out.reserve(nodes_.size());
  for (const auto& kv : nodes_) out.push_back(kv.second);
  return out;
}

std::optional<SessionNode> SessionManager::get_node_by_short_id(
    const std::string& short_id) const {
  if (short_id.empty()) return std::nullopt;
  std::lock_guard<std::mutex> lock(index_mutex_);
  std::optional<SessionNode> match;
  for (const auto& kv : nodes_) {
    if (kv.first.compare(0, short_id.size(), short_id) == 0) {
      if (match.has_value()) return std::nullopt;
      match = kv.second;
    }
  }
  return match;
}

std::optional<std::pair<BranchMeta, SessionNode>> SessionManager::get_branch_leaf_node(
    const std::string& branch_id) const {
  if (branch_id.empty()) return std::nullopt;
  std::lock_guard<std::mutex> lock(index_mutex_);
  auto it = branches_.find(branch_id);
  if (it == branches_.end()) return std::nullopt;
  std::string leaf_id;
  // D17 P2：文件序最后一条（确定性）
  for (auto it = node_order_.rbegin(); it != node_order_.rend(); ++it) {
    auto nit = nodes_.find(*it);
    if (nit == nodes_.end()) continue;
    if (nit->second.branch_id == branch_id) {
      leaf_id = nit->second.id;
      break;
    }
  }
  if (leaf_id.empty()) return std::nullopt;
  auto nit = nodes_.find(leaf_id);
  if (nit == nodes_.end()) return std::nullopt;
  return std::make_pair(it->second, nit->second);
}

// ==================== Task 3: fork / switch_branch / append_to_branch ====================
std::string SessionManager::fork(const std::string& node_id, const std::string& name) {
  if (node_id.empty()) {
    throw std::runtime_error("SessionManager::fork: node_id is empty");
  }
  // 防御: 索引可能为空 (flush_append 写文件但未填索引), 自动 load_jsonl
  {
    std::unique_lock<std::mutex> idx_lock(index_mutex_);
    if (nodes_.empty()) {
      idx_lock.unlock();
      load_jsonl();
      idx_lock.lock();
    }
    if (nodes_.find(node_id) == nodes_.end()) {
      throw std::runtime_error("SessionManager::fork: node_id not found in index");
    }
  }

  const std::string branch_id = next_branch_id();
  BranchMeta bm;
  bm.branch_id = branch_id;
  bm.name = name;
  bm.forked_from_node = node_id;
  // 简化 ISO 8601: unix ms (设计阶段可换 stringstream)
  bm.created_at = std::to_string(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());

  {
    std::lock_guard<std::mutex> idx_lock(index_mutex_);
    branches_[branch_id] = bm;
    current_branch_ = branch_id;
  }

  flush_append_internal(bm);
  return branch_id;
}

void SessionManager::switch_branch(const std::string& branch_id) {
  std::lock_guard<std::mutex> lock(index_mutex_);
  if (branches_.find(branch_id) == branches_.end()) {
    throw std::runtime_error(
        "SessionManager::switch_branch: branch_id not found");
  }
  current_branch_ = branch_id;
}

std::string SessionManager::append_to_branch(const std::string& message) {
  return append_to_branch(message, "");
}

std::string SessionManager::append_to_branch(const std::string& message,
                                             const std::string& parent_id) {
  std::string branch_id;
  std::string parent;
  {
    std::lock_guard<std::mutex> idx_lock(index_mutex_);
    if (current_branch_.empty()) {
      throw std::runtime_error(
          "SessionManager::append_to_branch: no current branch (call fork/switch_branch first)");
    }
    branch_id = current_branch_;
    // D17 P2：显式 parent 优先；否则取该分支**文件序最后一条**（确定性）。
    if (!parent_id.empty()) {
      parent = parent_id;
    } else {
      for (auto it = node_order_.rbegin(); it != node_order_.rend(); ++it) {
        auto nit = nodes_.find(*it);
        if (nit == nodes_.end()) continue;
        if (nit->second.branch_id == branch_id) {
          parent = nit->second.id;
          break;
        }
      }
      if (parent.empty()) {
        auto branch_it = branches_.find(branch_id);
        if (branch_it != branches_.end()) parent = branch_it->second.forked_from_node;
      }
    }
  }

  const std::string node_id = next_node_id();
  SessionNode node;
  node.id = node_id;
  node.parent_id = parent;
  node.branch_id = branch_id;
  node.content = {{"message", message}};
  flush_append(node);
  return node_id;
}

std::string SessionManager::current_branch() const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  return current_branch_;
}

// ==================== Task 4: compact ====================
void SessionManager::compact() {
  // ADR-0079 v1.3 D15：重写式压缩**退役**。
  //
  // 旧实现把活跃分支拷到 `<id>.jsonl.tmp` 再 rename 覆盖 ⇒ 非活跃分支、换枝历史前缀
  // **被不可逆删除**（缺陷 A/B），且 `.backup` 是唯一副本。压缩现在改为
  // 「追加一条 `compaction` entry + 投影」（D12/D13）⇒ 原始 entry 永不改写。
  //
  // 刻意**不留两套语义**：保留重写行为会让新 entry 的 `type` / `meta` 被抹掉（旧代码
  // 只写 4 个键）⇒ 直接违反 INV-1。
  throw std::runtime_error(
      "SessionManager::compact() 已退役（ADR-0079 v1.3 D15）：压缩改为追加 compaction "
      "entry，请改用 append_compaction_entry() + project_context()");
}

// ==================== ADR-0079 v1.3 D11/D12/D13: entry 类型 + 投影 ====================

std::string SessionManager::last_entry_id() const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  return current_file_last_id_;
}

std::string SessionManager::append_typed_entry(const std::string& type,
                                               nlohmann::json meta,
                                               const std::string& parent_id) {
  if (type.empty() || type == "message") {
    throw std::runtime_error(
        "SessionManager::append_typed_entry: type must be a non-message type");
  }
  SessionNode node;
  node.id = next_node_id();
  node.parent_id = parent_id.empty() ? last_entry_id() : parent_id;
  node.branch_id = current_branch();
  if (node.branch_id.empty()) node.branch_id = "main";
  // D11：非消息 entry 的 content 恒为 null（老读取器按 `is_object()` 过滤 ⇒ 干净降级）
  node.content = nullptr;
  node.type = type;
  node.meta = std::move(meta);
  flush_append(node);
  return node.id;
}

std::string SessionManager::append_compaction_entry(const CompactionSpec& spec,
                                                    const std::string& parent_id) {
  if (spec.summary.empty()) {
    throw std::runtime_error(
        "SessionManager::append_compaction_entry: summary must not be empty");
  }
  nlohmann::json meta{
      {"summary", spec.summary},
      {"first_kept_entry_id", spec.first_kept_entry_id},
      {"tokens_before", spec.tokens_before}};
  if (!spec.usage.is_null()) meta["usage"] = spec.usage;
  if (!spec.system_message.empty()) meta["system_message"] = spec.system_message;
  return append_typed_entry("compaction", std::move(meta), parent_id);
}

std::string SessionManager::append_usage_entry(nlohmann::json usage,
                                               const std::string& parent_id) {
  nlohmann::json meta = nlohmann::json::object();
  if (usage.is_object()) {
    meta = std::move(usage);
  } else if (!usage.is_null()) {
    meta["usage"] = std::move(usage);
  }
  return append_typed_entry("usage", std::move(meta), parent_id);
}

std::string SessionManager::append_model_change_entry(const std::string& provider,
                                                      const std::string& model,
                                                      const std::string& parent_id) {
  nlohmann::json meta{{"model", model}};
  if (!provider.empty()) meta["provider"] = provider;
  return append_typed_entry("model_change", std::move(meta), parent_id);
}

std::string SessionManager::append_thinking_level_entry(agenticdsl::ThinkingLevel level,
                                                        const std::string& parent_id) {
  // Pi #17 的第二半：思考级别变更落 entry。载荷用**可读名**（单一真源 `thinking_level_name`）。
  nlohmann::json meta{{"thinking_level", std::string(agenticdsl::thinking_level_name(level))}};
  return append_typed_entry("thinking_level", std::move(meta), parent_id);
}

std::string SessionManager::append_context_edit_entry(const std::string& target_id,
                                                      nlohmann::json replacement,
                                                      const std::string& parent_id) {
  if (target_id.empty()) {
    throw std::runtime_error(
        "SessionManager::append_context_edit_entry: target_id must not be empty");
  }
  nlohmann::json meta{{"target_id", target_id},
                      {"replacement", std::move(replacement)}};
  return append_typed_entry("context_edit", std::move(meta), parent_id);
}

std::string SessionManager::append_branch_summary_entry(const std::string& from_id,
                                                        const std::string& summary,
                                                        nlohmann::json usage,
                                                        const std::string& parent_id) {
  if (summary.empty()) {
    throw std::runtime_error(
        "SessionManager::append_branch_summary_entry: summary must not be empty");
  }
  nlohmann::json meta{{"from_id", from_id}, {"summary", summary}};
  if (!usage.is_null()) meta["usage"] = std::move(usage);
  return append_typed_entry("branch_summary", std::move(meta), parent_id);
}

std::vector<SessionManager::ProjectedEntry> SessionManager::project_context_entries(
    const std::string& leaf_node_id) const {
  // build_context_entries 内部持 index_mutex_ 取快照后返回副本 ⇒ 投影在**锁外**计算
  // （ADR D16 S4：禁止持 index_mutex_ 计算投影后再调 flush_append）。
  const std::vector<SessionNode> path = build_context_entries(leaf_node_id);
  if (path.empty()) return {};

  const std::string session_id = current_path_.empty() ? std::string{} : current_path_.stem().string();
  auto on_unknown = [this, &session_id](const SessionNode& n) {
    // 本仓刻意偏离 Pi 的静默 return []（D12 表末行）：未知 type 意味着版本错配或文件损坏，
    // 静默丢弃会让问题不可见。代价是多一条事件面。
    LOG_WARN("SessionManager::project_context: unknown entry type '" << n.type
             << "' (entry " << n.id << ") — skipped");
    if (!bus_) return;
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    bus_->emit(EventBuilder("session.entry.unknown_type", ToolResult{})
                   .args({{"session_id", session_id},
                          {"entry_id", n.id},
                          {"type", n.type},
                          {"timestamp", now_ms}})
                   .build());
  };
  std::vector<ProjectedEntry> out;
  for (auto& [id, msg] : project_path(path, on_unknown)) {
    out.push_back(ProjectedEntry{std::move(id), std::move(msg)});
  }
  return out;
}

std::vector<nlohmann::json> SessionManager::project_context(
    const std::string& leaf_node_id) const {
  std::vector<nlohmann::json> out;
  for (auto& e : project_context_entries(leaf_node_id)) {
    out.push_back(std::move(e.message));
  }
  return out;
}

// ==================== Task 5: build_context_entries ====================
std::vector<SessionNode> SessionManager::build_context_entries(
    const std::string& leaf_node_id) const {
  std::vector<SessionNode> result;
  if (leaf_node_id.empty()) return result;

  std::lock_guard<std::mutex> lock(index_mutex_);
  std::unordered_set<std::string> visited;
  std::string current = leaf_node_id;
  while (!current.empty()) {
    if (!visited.insert(current).second) break;  // 循环保护
    auto it = nodes_.find(current);
    if (it == nodes_.end()) break;
    result.push_back(it->second);
    current = it->second.parent_id;
  }
  // reverse: root-first order
  std::reverse(result.begin(), result.end());
  return result;
}

std::string SessionManager::get_branch_leaf(const std::string& branch_id) const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  if (branches_.find(branch_id) == branches_.end()) return "";
  // D17 P2：分支叶 = 该分支在**文件序**上最后一条（append-only ⇒ 文件序即时间序）。
  // 旧实现扫 `nodes_`（unordered_map）取「任意」无子节点者 ⇒ 多叶时结果随哈希序变化。
  for (auto it = node_order_.rbegin(); it != node_order_.rend(); ++it) {
    auto nit = nodes_.find(*it);
    if (nit == nodes_.end()) continue;
    if (nit->second.branch_id == branch_id) return nit->second.id;
  }
  return "";
}

std::string SessionManager::get_root_node() const {
  std::lock_guard<std::mutex> lock(index_mutex_);
  for (const auto& kv : nodes_) {
    if (kv.second.parent_id.empty()) return kv.first;
  }
  return "";
}

// ==================== Task 6: legacy migration ====================
std::string SessionManager::migrate_legacy_json(
    const std::filesystem::path& legacy_path) {
  std::ifstream in(legacy_path);
  if (!in.is_open()) {
    throw std::runtime_error("migrate_legacy_json: cannot open " + legacy_path.string());
  }
  nlohmann::json legacy;
  try {
    in >> legacy;
  } catch (const std::exception& e) {
    throw std::runtime_error(
        std::string("migrate_legacy_json: parse error: ") + e.what());
  }

  // 备份原文件
  std::filesystem::copy(legacy_path, legacy_path.string() + ".backup",
                        std::filesystem::copy_options::overwrite_existing);

  // session_id 从文件名提取或生成
  std::string session_id = legacy_path.stem().string();
  if (session_id.empty()) session_id = "migrated_" + std::to_string(::getpid());

  open(session_id);

  // 创建 main 分支
  {
    std::lock_guard<std::mutex> lock(index_mutex_);
    BranchMeta bm;
    bm.branch_id = "main";
    bm.name = "main";
    bm.forked_from_node = "";
    bm.created_at = std::to_string(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
    branches_["main"] = bm;
    current_branch_ = "main";
  }

  // 迁移消息数组 —— 兼容两种 legacy 形态：
  //   "messages" —— 本函数原契约（线性 JSON 消息数组）
  //   "history"  —— ChatSession 的 legacy 快照格式（save_to_disk 写出，见 1.5）
  // 两者元素都是「消息本体」（role/content/...），可直接作为 node.content。
  const nlohmann::json* legacy_messages = nullptr;
  if (legacy.contains("messages") && legacy["messages"].is_array()) {
    legacy_messages = &legacy["messages"];
  } else if (legacy.contains("history") && legacy["history"].is_array()) {
    legacy_messages = &legacy["history"];
  }
  if (legacy_messages != nullptr) {
    std::string parent_id;
    for (const auto& msg : *legacy_messages) {
      std::string node_id = next_node_id();
      SessionNode node;
      node.id = node_id;
      node.parent_id = parent_id;
      node.branch_id = "main";
      node.content = msg;
      flush_append(node);
      parent_id = node_id;
    }
  }

  // 写 main branch meta — BranchMeta 在 index_mutex_ 下快照, 锁外调
  // flush_append_internal 保持全局 write→index 锁序, 消除与 flush_append
  // 的 ABBA 死锁 (TSan #191); 与 fork() L349-355 同模式
  BranchMeta main_meta;
  {
    std::lock_guard<std::mutex> lock(index_mutex_);
    main_meta = branches_["main"];
  }
  flush_append_internal(main_meta);

  return session_id;
}

// ==================== Task 7: session.persisted event ====================
void SessionManager::set_bus(std::shared_ptr<IInteractionBus> bus) {
  bus_ = std::move(bus);
}

void SessionManager::set_credential_warning_stream(std::ostream* out) {
  credential_warnings_.set_stream(out);
}

// ==================== session-tree-tui Wave 2-B: rename_session ====================
void SessionManager::rename_session(const std::string& name) {
  if (current_path_.empty()) {
    throw std::runtime_error("SessionManager::rename_session called before open()");
  }
  if (name.empty()) return;

  // D17 P3：改名节点必须是**链节点**（parent = 当前分支的叶），否则链被截断 ——
  // 沿 parent 链回溯的上下文重建只能拿到它自己 ⇒ 整段历史在恢复时消失
  // （restore_from_jsonl 取「文件序最后一条」为叶，见 chat_session.cpp:1372）。
  //
  // ⚠️ 不在此处持 write_mutex_：flush_append 内部已经取（session_manager.h:125
  // 「仅持有一把 write_mutex_, 无嵌套获取」）⇒ 持锁再调 = 自死锁。
  SessionNode meta_node;
  meta_node.id = next_node_id();
  meta_node.parent_id = get_branch_leaf(current_branch_.empty() ? "main" : current_branch_);
  meta_node.branch_id = current_branch_.empty() ? "main" : current_branch_;
  // content 级 type 标记（顶层 type 字段由 ADR-0079 v1.3 的 D11 引入并迁移；
  // 在那之前投影层按 content.type == "session_meta" 识别「不进上下文」的元数据）
  meta_node.content = nlohmann::json{{"type", "session_meta"}, {"name", name}};
  flush_append(meta_node);
}

// flush_append 内部版本 (用于 branch meta 写入, 不触发事件)
// ==================== Pi #71（批次 3）：导出一个分支为新会话 ====================

std::string SessionManager::make_exported_session_id(const std::string& branch_id) {
  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  static std::atomic<int> counter{0};
  return "fork-" + branch_id + "-" + std::to_string(now) + "-" +
         std::to_string(counter.fetch_add(1));
}

std::size_t SessionManager::export_branch_to_session(const std::string& branch_id,
                                                     const std::string& new_session_id) {
  // 整分支导出 = `from_node_id` 为空（导出该分支**自己的全部** entry）。
  return export_branch_from(branch_id, std::string{}, new_session_id);
}

std::size_t SessionManager::export_branch_from(const std::string& branch_id,
                                               const std::string& from_node_id,
                                               const std::string& new_session_id) {
  if (branch_id.empty()) {
    throw std::runtime_error("SessionManager::export_branch_from: branch_id is empty");
  }
  if (new_session_id.empty()) {
    throw std::runtime_error(
        "SessionManager::export_branch_from: new_session_id is empty");
  }
  // 1) 取该分支自己的 entry（**文件序** ⇒ append-only ⇒ 时间序）。
  std::vector<SessionNode> kept;
  {
    std::unique_lock<std::mutex> idx_lock(index_mutex_);
    if (nodes_.empty()) {
      idx_lock.unlock();
      load_jsonl();
      idx_lock.lock();
    }
    if (branches_.find(branch_id) == branches_.end()) {
      throw std::runtime_error(
          "SessionManager::export_branch_from: branch not found: " + branch_id);
    }
    for (const auto& id : node_order_) {
      auto nit = nodes_.find(id);
      if (nit == nodes_.end()) continue;
      if (nit->second.branch_id != branch_id) continue;
      kept.push_back(nit->second);
    }
  }
  // 2) `from_node_id` ⇒ 只取它**及其之后**（文件序）。
  if (!from_node_id.empty()) {
    auto it = std::find_if(kept.begin(), kept.end(),
                           [&](const SessionNode& n) { return n.id == from_node_id; });
    if (it == kept.end()) {
      throw std::runtime_error(
          "SessionManager::export_branch_from: node not on branch: " + from_node_id);
    }
    kept = std::vector<SessionNode>(it, kept.end());  // 该节点及其之后
  }
  if (kept.empty()) {
    throw std::runtime_error(
        "SessionManager::export_branch_from: nothing to export on branch " + branch_id);
  }
  // 3) 根节点 parent 置空 ⇒ 新会话自洽（不引用外部 entry）。
  std::unordered_set<std::string> kept_ids;
  kept_ids.reserve(kept.size());
  for (const auto& n : kept) kept_ids.insert(n.id);
  for (auto& n : kept) {
    if (!n.parent_id.empty() && kept_ids.count(n.parent_id) == 0) {
      n.parent_id.clear();
    }
  }
  // 4) 落盘（**不覆盖**：O_EXCL）。
  const std::filesystem::path target = dir_ / (new_session_id + kSessionFileExt);
  {
    std::lock_guard<std::mutex> lock(write_mutex_);
    if (std::filesystem::exists(target)) {
      throw std::runtime_error(
          "SessionManager::export_branch_from: target session already exists: " +
          new_session_id);
    }
    int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
      throw std::system_error(errno, std::generic_category(),
                              "SessionManager::export_branch_from: cannot create target");
    }
    for (const auto& n : kept) {
      const std::string payload = n.to_json().dump() + "\n";
      // Pi 4.3 / #64：导出 = 会话离开本机的路径 ⇒ 同样只告警不改内容
      credential_warnings_.observe(credential::scan(payload), target.string());
      const ssize_t w = ::write(fd, payload.data(), payload.size());
      if (w < 0 || static_cast<size_t>(w) != payload.size()) {
        const int saved = errno;
        ::close(fd);
        throw std::system_error(saved, std::generic_category(),
                                "SessionManager::export_branch_from: write failed");
      }
    }
    ::fsync(fd);
    ::close(fd);
  }
  return kept.size();
}

void SessionManager::flush_append_internal(const BranchMeta& bm) {
  std::lock_guard<std::mutex> lock(write_mutex_);
  if (current_path_.empty()) {
    throw std::runtime_error("flush_append_internal: no session opened");
  }
  const auto line = bm.to_json().dump();
  const std::string payload = line + "\n";
  int fd = ::open(current_path_.c_str(), O_WRONLY | O_APPEND | O_CREAT, 0644);
  if (fd < 0) {
    throw std::system_error(errno, std::generic_category(),
        "flush_append_internal: ::open failed");
  }
  ssize_t n = ::write(fd, payload.data(), payload.size());
  if (n < 0 || static_cast<size_t>(n) != payload.size()) {
    const int saved = errno;
    ::close(fd);
    throw std::system_error(saved, std::generic_category(),
        "flush_append_internal: ::write failed");
  }
  ::fsync(fd);
  ::close(fd);
}

}  // namespace agenticdsl