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

}  // namespace agenticdsl::tool_chain
