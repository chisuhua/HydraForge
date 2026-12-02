// include/agenticdsl/tools/tool_chain.h
// 工具调用链（Pi #38 / ADR-0091 §6.1）：链 ID 传播 + 用量向父级累加。
//
// 语义：
//  - 一次**顶层**工具调用开启一条链（ID = `<session>:<tool_call_id>` 或仅 `tool_call_id`）。
//  - 该调用内部再发起的工具调用（嵌套 / 子引擎）**继承**同一链 ID，不另起一条链
//    （thread-local 作用域，同线程嵌套调用自动继承；跨线程需调用方显式传 ID）。
//  - 嵌套调用的 token 用量在作用域析构时**合并进父帧** ⇒ 父级 `ToolResult::usage`
//    天然包含子调用的用量（不重复计入 transcript —— 嵌套调用不产生 `role:"tool"` 回填消息）。
//
// 该头是**工具层**的内部约定（不是 provider 协议）：OpenAI/DeepSeek 的 tool 消息里没有链字段。
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace agenticdsl::tool_chain {

/// 一次调用链上的用量累计（tokens）。
struct Usage {
  int tokens_in = 0;
  int tokens_out = 0;

  bool empty() const { return tokens_in == 0 && tokens_out == 0; }
};

namespace detail {

struct Frame {
  std::string id;
  Usage usage;
};

// thread_local：每次工具调用执行在自己的线程栈上；跨线程调用由调用方显式传 ID。
inline thread_local std::vector<Frame> g_frames;

inline Usage& top() { return g_frames.back().usage; }

}  // namespace detail

/// 当前（最内层）链 ID；不在任何链内时为空串。
inline std::string current_id() {
  return detail::g_frames.empty() ? std::string{} : detail::g_frames.back().id;
}

/// 把一次模型/子调用的 token 用量累加进**当前作用域**（嵌套调用向父级累加的入口）。
/// 不在任何作用域内 ⇒ no-op（顶层之外没有可累加的对象）。
inline void add_usage(int tokens_in, int tokens_out) {
  if (detail::g_frames.empty()) return;
  auto& u = detail::top();
  u.tokens_in += tokens_in;
  u.tokens_out += tokens_out;
}

/// 链作用域（RAII）。
///
/// - `id` 非空 ⇒ 用该 ID 开一个新帧；
/// - `id` 为空 ⇒ **继承**父作用域的 ID（无父作用域则留空 ⇒ 表示「不在链内」）。
/// - 析构时把本帧累计的用量合并进父帧（有父帧时）⇒ 子调用用量向父级累加。
class Scope {
 public:
  explicit Scope(std::string id) {
    if (id.empty()) id = current_id();
    detail::g_frames.push_back(detail::Frame{std::move(id), Usage{}});
  }

  ~Scope() {
    if (detail::g_frames.empty()) return;
    const Usage mine = detail::g_frames.back().usage;
    detail::g_frames.pop_back();
    if (!detail::g_frames.empty()) {
      auto& parent = detail::top();
      parent.tokens_in += mine.tokens_in;
      parent.tokens_out += mine.tokens_out;
    }
  }

  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;
  Scope(Scope&&) = delete;
  Scope& operator=(Scope&&) = delete;

  const std::string& id() const { return detail::g_frames.back().id; }

  /// 本帧当前的累计用量（**含**已结束的子作用域合并进来的部分）。
  Usage accumulated() const { return detail::g_frames.back().usage; }
};

/// **worker 线程的链帧播种**（ADR-0091 §二.7.2 末条 / V5 并行工具执行）。
///
/// 问题：`g_frames` 是 per-thread ⇒ 并行批次里 worker 看不到父线程的链帧，后果有两条
///  1. `current_id()` 为空 ⇒ 本该**继承父链**的调用另起一条链（链 ID 语义破）；
///  2. 用量无处上汇 ⇒ 嵌套调用的 token 用量丢失（#38 的「向父级累加」失效）。
///
/// 做法：在 worker 起始处压入父链**内层帧的副本**（用量清零 —— 父帧已计过自己的量，
/// worker 只该贡献新增量），结束时把本线程累计的用量交给 `out` 槽位。
///
/// ⚠️ `out` 必须是**该 worker 独占**的槽位（并行写同一 `Usage` 即 race）；父线程在
/// join 之后再把各槽位合并进自己的内层帧 ⇒ 全程无并发写。
///
/// `parent_id` 为空（父线程不在链内，harness 顶层的常见形态）⇒ 本守卫什么都不做，
/// worker 的链行为与串行时逐字一致。
class WorkerScope {
 public:
  WorkerScope(std::string parent_id, Usage* out) : out_(out) {
    if (parent_id.empty()) return;
    detail::g_frames.push_back(detail::Frame{std::move(parent_id), Usage{}});
    seeded_ = true;
  }

  ~WorkerScope() {
    if (!seeded_) return;
    // 正常配对：本帧之下没有别的帧（每调用的 Scope 已在其上开合）。
    if (detail::g_frames.empty()) {
      seeded_ = false;
      return;
    }
    const Usage mine = detail::g_frames.back().usage;
    detail::g_frames.pop_back();
    seeded_ = false;
    if (out_ != nullptr) {
      out_->tokens_in += mine.tokens_in;
      out_->tokens_out += mine.tokens_out;
    }
  }

  WorkerScope(const WorkerScope&) = delete;
  WorkerScope& operator=(const WorkerScope&) = delete;
  WorkerScope(WorkerScope&&) = delete;
  WorkerScope& operator=(WorkerScope&&) = delete;

 private:
  bool seeded_ = false;
  Usage* out_ = nullptr;
};

}  // namespace agenticdsl::tool_chain
