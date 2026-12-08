// src/core/session_manager.h
// 功能描述：SessionManager — JSONL 树状会话存储核心组件
//           替代 chat_session.cpp 线性 JSON 单文件原子写,
//           支持 open/fork/branch/compact API + 叶子到根上下文重建,
//           每行 fsync 保证崩溃安全 (Decision 1/2 in design.md)
// 设计依据：OpenSpec change session-manager-jsonl
//          + ADR-0033 三层 Session 执行模型 (UserSession/TaskSession/SubtaskSession)
//          + ADR-0068 session.persisted 生命周期事件 (Task 7 引入)
// 关键决策 (来自 design.md):
//   - JSONL append-only: 每条记录一行, 末尾换行, 崩溃时丢弃不完整最后一行
//   - parent 指针 + branch 元数据: 字段直接嵌入每条记录 (避免独立索引)
//   - 线程安全: std::mutex write_mutex_ 保护 flush_append (line-level atomic)
//   - PIMPL-lite: dir_/mutex_/counters_ 通过前向声明 + 简单值成员, 析构 out-of-line
// 实施状态：Task 1 (JSONL record types + append-only writer),
//          后续 Task 2-9 逐步实现 open/load_jsonl/fork/branch/compact/build_context_entries
//          + session.persisted 事件发射
// 作者：AgenticDSL Phase 5 / Session Manager JSONL Sprint
// 最后修改日期：2026-08-05

#ifndef AGENTICDSL_CORE_SESSION_MANAGER_H
#define AGENTICDSL_CORE_SESSION_MANAGER_H

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "nlohmann/json.hpp"

#include "agenticdsl/contract/model_catalog.h"  // ThinkingLevel（Pi #17 的 thinking_level entry）

#include "common/utils/credential_scan.h"  // Pi 4.3 / #64: 落盘前凭证告警（只提示不改内容）

namespace agenticdsl {

/**
 * @brief SessionNode — JSONL 单条记录 (Decision 2 in design.md)
 *
 * 每条记录自描述, append-only 友好:
 *   - id:        节点唯一标识 (next_node_id() 生成)
 *   - parent_id: 父节点 id; 空字符串表示根
 *   - branch_id: 当前分支标识 (Decision 2: 嵌入每条记录, 避免单独索引)
 *   - content:   业务载荷 (nlohmann::json — message / tool result / metadata 等)
 *   - type:      entry 类型 (ADR-0079 v1.3 D11); 缺省 "message"
 *   - meta:      类型专属载荷 (D11); 缺省 null ⇒ 写出时省略该键
 *
 * ⚠ 两个新字段**末尾追加** ⇒ 既有的 4 参聚合初始化
 *   (`SessionNode{id, parent, branch, content}`) 仍可编译且语义不变。
 */
struct SessionNode {
  std::string id;
  std::string parent_id;
  std::string branch_id;
  nlohmann::json content;
  /// entry 类型（D11 的 6 类 + 未知类型）；`message` 是唯一会写 `content` 的类型。
  std::string type = "message";
  /// 类型专属载荷；`null` ⇒ 省略键（消息行因此逐字节不变）。
  nlohmann::json meta = nullptr;

  /// 序列化为单行 JSON (不含换行符, 由 writer 负责添加 "\n")
  ///
  /// 写出规则（ADR-0079 v1.3 D11）：`message` 不写 `type`、`meta == null` 不写 `meta`
  /// ⇒ 消息行与 v1.2 及以前**逐字节相同**（老读取器零迁移可读）。
  nlohmann::json to_json() const {
    nlohmann::json j{
        {"id", id},
        {"parent_id", parent_id},
        {"branch_id", branch_id},
        {"content", content}};
    if (type != "message") j["type"] = type;
    if (!meta.is_null()) j["meta"] = meta;
    return j;
  }
};

/**
 * @brief 压缩 entry 的载荷 (ADR-0079 v1.3 D13)
 *
 * 压缩 = **追加一条 `type: "compaction"` 的 entry**（永不重写文件）。
 * `first_kept_entry_id` 是保留区起点 ⇒ 投影据此跳过被压缩区。
 */
struct CompactionSpec {
  std::string summary;                 ///< 摘要正文（≤ 2 KiB，D16 S1）
  std::string first_kept_entry_id;     ///< 保留区起点（第一个保留的 entry id）
  std::size_t tokens_before = 0;       ///< 压缩前的上下文 token 数
  nlohmann::json usage = nullptr;      ///< 生成摘要的 LLM 调用用量（可选）
  std::string system_message;          ///< 压缩边界的 system 快照（可选，Pi #25）
};

/**
 * @brief BranchMeta — 分支元数据 (Decision 2 in design.md)
 *
 * 描述一次 fork 的元信息; 由 SessionManager::fork() 写入 JSONL
 * (序列化为 {"type":"branch", ...} meta record, 与 SessionNode 共享文件)
 *
 *  - branch_id:       分支唯一标识 (next_branch_id() 生成)
 *  - name:            用户友好的分支名 (e.g. "explore")
 *  - forked_from_node: fork 时的父节点 id
 *  - created_at:      ISO 8601 时间戳字符串
 */
struct BranchMeta {
  std::string branch_id;
  std::string name;
  std::string forked_from_node;
  std::string created_at;

  /// 序列化为 type=branch 的 JSONL meta 记录
  nlohmann::json to_json() const {
    return nlohmann::json{
        {"type", "branch"},
        {"branch_id", branch_id},
        {"name", name},
        {"forked_from_node", forked_from_node},
        {"created_at", created_at}};
  }
};

/**
 * @brief SessionHandle — 打开的 session 句柄 (Task 2 扩展, Task 1 仅占位)
 *
 * Task 1 仅声明最小字段, Task 2 (open/load_jsonl) 补全 in-memory node index
 * + branch index + leaf pointer。保留 forward-declared style 是为了不让
 * SessionManager::open 返回值在 Task 1 即固定为单一对象, 给后续设计留余地。
 */
struct SessionHandle {
  std::string session_id;
  std::filesystem::path jsonl_path;
};

/// @brief 全局 session JSONL 文件后缀 (.jsonl append-only 文件)
inline constexpr const char* kSessionFileExt = ".jsonl";

/**
 * @brief SessionManager — JSONL 树状会话存储核心组件
 *
 * Task 1 提供的最小 API:
 *   - 构造: SessionManager(dir) — dir 为 session 文件存储根目录
 *   - open(session_id): 创建/打开 <dir>/<session_id>.jsonl 文件, 空文件即视为新 session
 *   - flush_append(node): 追加单条 SessionNode 到当前 session 文件, 末尾 "\n"
 *   - next_node_id(): 生成唯一 node_id ("node_<hex_counter>")
 *   - next_branch_id(): 生成唯一 branch_id ("branch_<hex_counter>")
 *
 * 线程安全: 所有公开方法由 write_mutex_ 保护, 调用方可并发调用 flush_append
 *           而无需额外同步。
 *
 * 崩溃安全: flush_append 在 write() 之后调用 ::fsync(fd) 强制刷盘, 然后 ::close()。
 *           若进程在 write 与 fsync 之间崩溃, 该行被丢弃 (下次读取时检测到非 '\n'
 *           结尾即可跳过)。单行内不会出现部分内容 (write < PIPE_BUF 保证原子写)。
 *
 * 锁顺序约定 (CP.22):
 *   - 仅持有一把 write_mutex_, 无嵌套获取, 无死锁风险
 *   - 持锁期间 MUST NOT 调用外部回调 (避免持锁递归)
 */
class SessionManager {
 public:
  /// @brief 构造 — dir 为 session 文件存储根目录, 自动 create_directories
  ///
  /// `~` 开头的路径会按 `$HOME` 展开（用户路径约定 ⇒ 真实路径；见
  /// `common/utils/path_expansion.h`）—— 不展开会在当前工作目录下写出字面 `~/` 目录。
  explicit SessionManager(std::filesystem::path dir);

  /// @brief 析构 — 关闭当前打开的文件 (如有) — 头文件外定义 (PIMPL-lite)
  ~SessionManager();

  std::filesystem::path dir() const;
  std::string current_session_id() const;

  // 禁止拷贝/移动 (mutex + 文件句柄不可复制)
  SessionManager(const SessionManager&) = delete;
  SessionManager& operator=(const SessionManager&) = delete;
  SessionManager(SessionManager&&) = delete;
  SessionManager& operator=(SessionManager&&) = delete;

  /**
   * @brief 创建或打开指定 session
   * @param session_id session 标识 (作为 <dir>/<session_id>.jsonl 文件名)
   * @return SessionHandle — 描述打开的 session
   *
   * 行为:
   *   1. 若 <dir> 不存在, std::filesystem::create_directories(dir)
   *   2. 若 <dir>/<session_id>.jsonl 不存在, 以 O_WRONLY|O_CREAT 模式 touch 空文件
   *   3. 记录 current_session_id_ + current_path_ 供后续 flush_append 使用
   *
   * 旧版线性 JSON 迁移: 调用方需先 open(session_id), 再显式调用
   * migrate_legacy_json(legacy_path)。旧版 open() 曾含 legacy_path 参数自动
   * 触发迁移, 但那会在持 write_mutex_ 时重入取 write_mutex_ 的路径
   * (migrate_legacy_json 内部调 open()), 该参数已删除以构造性消除此风险。
   *
   * 线程安全: 与 flush_append 共用 write_mutex_, 避免 open 与并发 append 冲突
   */
  SessionHandle open(const std::string& session_id);

  /**
   * @brief 追加单条 SessionNode 到当前 session JSONL 文件
   * @param node 要追加的节点 (id 必须由 next_node_id() 生成)
   * @throw std::runtime_error 当前未打开任何 session (open 未调用)
   *
   * 行为:
   *   1. 加锁 write_mutex_
   *   2. ::open() 文件以 O_WRONLY|O_APPEND (若 O_CREAT 也设置, 兼容空文件)
   *   3. node.to_json().dump() 序列化 (无换行)
   *   4. 追加 "\n" 末尾
   *   5. ::write() 单次写入 (PIPE_BUF <= 4K 保证原子性)
   *   6. ::fsync() 强制刷盘
   *   7. ::close() 关闭 fd
   *
   * 注: 单次 ::write 写入长度 < PIPE_BUF (4096 on Linux) 保证原子性,
   *     即使多个进程同时 O_APPEND 追加也不会交叉。
   */
  void flush_append(const SessionNode& node);

  /// @brief 生成唯一 node_id — "node_<hex_counter>", 跨进程单调递增
  std::string next_node_id();

  /// @brief 生成唯一 branch_id — "branch_<hex_counter>", 跨进程单调递增
  std::string next_branch_id();

  // ==================== Task 2: load_jsonl ====================
  /// @brief 从 JSONL 文件加载所有记录到内存索引
  /// 跳过不完整最后一行 (崩溃安全: 检测 `line.back() != '\n'`)
  /// 解析每行为 SessionNode (type=branch 行转为 BranchMeta)
  /// 非 const: 填充 nodes_/branches_/children_ 索引
  std::vector<SessionNode> load_jsonl();

  /// @brief 从 in-memory 索引查找节点
  /// @return 找到返回节点指针, 否则 nullptr
  const SessionNode* find_node(const std::string& id) const;

  /// @brief 从 in-memory 索引获取所有分支
  std::vector<BranchMeta> list_branches() const;

  /// @brief 从 in-memory 索引获取所有节点 (O(N))
  std::vector<SessionNode> list_all_nodes() const;

  /// @brief 短前缀匹配节点 (8 字符), 歧义返回 nullopt
  std::optional<SessionNode> get_node_by_short_id(const std::string& short_id) const;

  /// @brief 返回分支元信息 + 该分支最新 leaf 节点
  std::optional<std::pair<BranchMeta, SessionNode>> get_branch_leaf_node(
      const std::string& branch_id) const;

  // ==================== Task 3: fork / switch_branch / append_to_branch ====================
  /// @brief 从指定节点 fork 新分支
  /// @param node_id fork 起始节点 (必须存在于索引)
  /// @param name 分支名 (e.g. "explore")
  /// @return 新分支的 branch_id
  /// @throw std::runtime_error 节点不存在时
  std::string fork(const std::string& node_id, const std::string& name);

  /// @brief 切换当前分支
  /// @throw std::runtime_error branch_id 不存在
  void switch_branch(const std::string& branch_id);

  /// @brief 追加节点到当前分支
  /// @return 生成的 node_id
  /// @throw std::runtime_error 无当前分支或 ID 生成失败
  std::string append_to_branch(const std::string& message);

  /// @brief 追加节点到当前分支（显式 parent，ADR-0079 v1.3 D17 P2）
  /// @param message 消息正文
  /// @param parent_id 父节点 id；空 ⇒ 取该分支的文件序最后一条（无则空根）
  std::string append_to_branch(const std::string& message,
                               const std::string& parent_id);

  /// @brief 获取当前分支
  std::string current_branch() const;

  // ==================== Pi #71（批次 3）：导出一个分支为新会话 ====================

  /// 把**某个分支自己的 entry**（按文件序）导出为一个**新会话文件**。
  ///
  /// - `branch_id`：要导出的分支；
  /// - `from_node_id`：非空 ⇒ 只导出该节点**及其之后**的 entry（Pi 的 `/fork`：
  ///   「从较早的 user message 派生新会话」）；空 ⇒ 导出整个分支；
  /// - `new_session_id`：新会话标识（文件 `<dir>/<id>.jsonl`）。
  ///
  /// **自洽性**：导出集的**根节点 parent 置空** ⇒ 新会话不引用外部 entry（可独立打开）。
  /// **不覆盖**：目标文件已存在 ⇒ 抛异常（调用方给可读错误）。
  /// @return 写入的 entry 条数
  /// @throw std::runtime_error 分支/节点不存在、或目标文件已存在
  std::size_t export_branch_from(const std::string& branch_id,
                                 const std::string& from_node_id,
                                 const std::string& new_session_id);

  /// 把**一个分支的全部 entry**导出为一个新会话文件（`/clone` 的语义：
  /// 「只拷 active branch」，**不是**整文件复制 ⇒ 其它分支的 entry 不随之过去）。
  /// @return 写入的 entry 条数
  /// @throw std::runtime_error 分支不存在 / 目标文件已存在
  std::size_t export_branch_to_session(const std::string& branch_id,
                                       const std::string& new_session_id);

  /// 生成分支导出用的新会话标识（`fork-<ms>-<counter>`；仅标识，不落盘）。
  static std::string make_exported_session_id(const std::string& branch_id);

  // ==================== ADR-0079 v1.3 D11/D12/D13: entry 类型 + 投影 ====================
  /**
   * @brief 追加一条**非消息** entry（ADR-0079 v1.3 D11）
   *
   * `content` 恒为 `null`，载荷放 `meta`；`parent_id` 空 ⇒ 取「文件序最后一条」
   * （append-only ⇒ 文件序即时间序）。
   *
   * @return 新 entry 的 id
   */
  std::string append_typed_entry(const std::string& type, nlohmann::json meta,
                                 const std::string& parent_id = "");

  /// @brief 追加 `compaction` entry（D13）；返回新 entry id
  std::string append_compaction_entry(const CompactionSpec& spec,
                                      const std::string& parent_id = "");

  /// @brief 追加 `usage` entry（Pi #18；不进上下文但计统计）
  std::string append_usage_entry(nlohmann::json usage,
                                 const std::string& parent_id = "");

  /// @brief 追加 `model_change` entry（Pi #17；不进上下文）
  std::string append_model_change_entry(const std::string& provider,
                                        const std::string& model,
                                        const std::string& parent_id = "");

  /// @brief 追加 `thinking_level` entry（Pi #17 的第二半；不进上下文）
  ///
  /// 载荷 = **可读名**（`thinking_level_name(level)` 的结果，如 `"high"`）⇒ JSONL 人可读可 grep。
  /// ⚠️ MUST 用 `thinking_level_name()`（`model_catalog.h` 的单一真源），MUST NOT 另写映射。
  ///
  /// @param level 思考级别
  /// @param parent_id 父 entry id；空 = 取「文件序最后一条」
  /// @return 新 entry 的 id
  std::string append_thinking_level_entry(agenticdsl::ThinkingLevel level,
                                          const std::string& parent_id = "");

  /// @brief 追加 `context_edit` entry（Pi #16）
  /// @param replacement 目标的新内容；`null` ⇒ 目标完全不进上下文
  std::string append_context_edit_entry(const std::string& target_id,
                                        nlohmann::json replacement,
                                        const std::string& parent_id = "");

  /// @brief 追加 `branch_summary` entry（Pi #28）
  /// @param from_id 被弃路径的叶；`parent_id` 应为换枝点
  std::string append_branch_summary_entry(const std::string& from_id,
                                          const std::string& summary,
                                          nlohmann::json usage = nullptr,
                                          const std::string& parent_id = "");

  /**
   * @brief 投影：把 leaf 到根的 entry 链转成**进入模型上下文的消息序列**
   *        （ADR-0079 v1.3 D12，表驱动）
   *
   * 与 `build_context_entries()` 并列：后者返回**原始链**（`/tree` 与回放用），
   * 本函数返回**投影**（模型实际看到的）。压缩摘要置顶、被压缩区跳过、
   * `context_edit` 只改投影、`usage` / `model_change` / `session_meta` / 未知 type 不进上下文。
   */
  std::vector<nlohmann::json> project_context(const std::string& leaf_node_id) const;

  /// 投影条目（带来源 entry id）。
  ///
  /// `id` 为空 = 合成消息（摘要 / system 快照 / branch_summary 之外的模板产物）；
  /// 非空 = 可被 `context_edit` 命中的真实 entry id（Pi #16 的编辑入口靠它定位）。
  struct ProjectedEntry {
    std::string id;
    nlohmann::json message;
  };
  std::vector<ProjectedEntry> project_context_entries(const std::string& leaf_node_id) const;

  /// @brief 文件序最后一条 entry 的 id（空 = 无 entry）
  std::string last_entry_id() const;

  // ==================== Task 4: compact ====================
  /// @brief 【已退役】重写式压缩 —— ADR-0079 v1.3 D15
  /// @throw std::runtime_error 恒抛（改用 append_compaction_entry）
  [[deprecated("ADR-0079 v1.3 D15: 压缩改为追加 compaction entry, 请用 append_compaction_entry()")]]
  void compact();

  // ==================== Task 5: build_context_entries ====================
  /// @brief 叶到根上下文重建: 从 leaf_node_id 沿 parent_id 链收集到根
  /// @return root-first 顺序的节点列表
  /// 防御: visited-set 防止循环 parent 引用导致死循环
  std::vector<SessionNode> build_context_entries(const std::string& leaf_node_id) const;

  /// @brief 获取分支的叶子节点 (该分支无子节点的节点)
  /// @return 叶子节点 ID, 空字符串表示分支为空
  std::string get_branch_leaf(const std::string& branch_id) const;

  /// @brief 获取根节点 (parent_id 为空的节点)
  std::string get_root_node() const;

  // ==================== Task 6: legacy migration ====================
  /// @brief 从旧版线性 JSON 文件迁移到 JSONL
  /// @param legacy_path 旧版 .json 文件路径
  /// @return 迁移用的 session_id
  /// 行为: 读取 {messages: [...]} 数组, 逐条创建 SessionNode (parent chain),
  ///       复制原文件到 <legacy_path>.backup
  std::string migrate_legacy_json(const std::filesystem::path& legacy_path);

  // ==================== Task 7: session.persisted event ====================
  /// @brief 注入事件总线 (flush_append 成功后发射 session.persisted)
  /// @param bus IInteractionBus shared_ptr (nullptr = 禁用事件发射)
  void set_bus(std::shared_ptr<class IInteractionBus> bus);

  /// @brief 注入凭证告警流（Pi 对齐 4.3 / baseline #64）
  ///
  /// 写入会话 JSONL 与 `export_branch_from` 导出前会扫一遍内容：命中 `sk-` / GitHub
  /// token / AWS key id / Slack token / PEM 私钥块等形态时向该流报一次告警。
  /// **落盘内容逐字节不变** —— 自动脱敏会破坏回放与可审计性；且告警不回显凭证本体。
  /// @param out 告警输出流；`nullptr` = 静音（仍做扫描与去重，只是不输出）
  void set_credential_warning_stream(std::ostream* out);

  // ==================== session-tree-tui Wave 2-B: rename_session ====================
  /// @brief 为当前 session 持久化人类可读名称
  /// @param name 要持久化的 session 名称 (空字符串表示无变化, 跳过写入)
  /// @throw std::runtime_error 当前未打开任何 session (open 未调用)
  void rename_session(const std::string& name);

 private:
  // flush_append 内部版本 (用于 branch meta 写入, 不触发 session.persisted 事件)
  void flush_append_internal(const BranchMeta& bm);

  /// 从当前文件 seed `node_counter_` / `branch_counter_`（ADR-0079 v1.3 D17 P1）
  /// 只升不降；文件不存在 / 解析失败 ⇒ no-op。
  /// ⚠ 调用方 MUST 已持 `index_mutex_`（本函数会写 `current_file_last_id_`）或保证无并发访问。
  void seed_counters_from_file();

  // 公共成员:
 public:
  std::filesystem::path dir_;          // session 文件根目录
  std::string current_session_id_;      // open() 设置的当前 session
  std::filesystem::path current_path_;  // 当前 session 的 .jsonl 完整路径
  std::atomic<uint64_t> node_counter_{0};
  std::atomic<uint64_t> branch_counter_{0};
  mutable std::mutex write_mutex_;      // 保护 flush_append (line-level atomic)

  // Task 2-5: in-memory 索引 (load_jsonl 填充)
  mutable std::mutex index_mutex_;      // 保护 index 读写
  std::unordered_map<std::string, SessionNode> nodes_;  // id → node
  std::unordered_map<std::string, BranchMeta> branches_;  // branch_id → meta
  std::string current_branch_;          // switch_branch 设置, 默认 "main"
  // children: parent_id → set of child node_ids (用于 build_context_entries + branch_leaf)
  std::unordered_map<std::string, std::unordered_set<std::string>> children_;
  /// 文件序 id 列表（ADR-0079 v1.3 D17 P2）：分支叶 = 该分支在此列表里**最后**出现的一条。
  /// append-only ⇒ 文件序即时间序，故「最后一条」是确定性的（unordered_map 迭代序不是）。
  std::vector<std::string> node_order_;
  /// 当前 session **文件**的文件序最后一条 entry id（`open()` 清空，`load_jsonl()` /
  /// `flush_append()` 维护）。与 `node_order_` 分开是因为后者是 manager 级的全局追加序，
  /// 而「追加到当前文件末尾」必须只看本文件（宿主可能先后 open 过多个 session）。
  std::string current_file_last_id_;

  // Task 7: 事件总线 (flush_append 成功后发射 session.persisted)
  std::shared_ptr<class IInteractionBus> bus_;

  /// Pi 4.3 / #64：凭证告警器（同类只报一次 ⇒ 不会逐行刷屏）。
  /// 默认写 `std::cerr`；`set_credential_warning_stream(nullptr)` 静音。
  credential::WarningSink credential_warnings_;
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_CORE_SESSION_MANAGER_H