// tests/test_helpers/mcp_fake.h
// 功能描述：MCP 客户端测试用的**环回 fake**（不 spawn 进程、不打网络）。
//          一个 fake 同时服务两类断言：
//            ① 发出的消息序列（握手顺序、帧格式、请求头）
//            ② 预置的应答脚本（版本协商、分页、乱序响应、通知）
//          真实 transport 的测试（stdio / http）用另外的假 server，见各文件。
// 作者：Phase 4.1 T1.5
// 最后修改日期：2026-12-05
#pragma once

#include <cstdint>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/mcp/mcp_transport.h"

namespace agenticdsl {
namespace test {

using nlohmann::json;

/// 收到一条消息后，需要**额外**塞进取向（供 server→client 消息、错序响应等场景注入）。
using MessageHook = std::function<std::vector<json>(const json& sent)>;

/// 环回 transport：记录发出的每一条消息，按脚本回消息。
class FakeMcpTransport : public mcp::McpTransport {
 public:
  // === 行为开关 ===
  std::string protocol_version = mcp::kProtocolVersion;  ///< initialize 回什么版本
  bool open_ok = true;
  bool send_ok = true;
  /// 应答钩子：设置后**接管全部**应答（含 initialize）；返回空 = 该消息不回任何东西。
  MessageHook hook;

  // === 可观测记录 ===
  std::vector<json> sent;         ///< 发出的每条 JSON-RPC 消息（顺序即线上顺序）
  std::vector<std::string> sent_methods;
  int open_calls = 0;
  int close_calls = 0;
  /// receive 被调用的次数（用来抓「等 notifications/initialized 的响应」这类错误）。
  int receive_calls = 0;

  bool open(std::string& error) override {
    ++open_calls;
    if (!open_ok) {
      error = "fake: open refused";
      return false;
    }
    return true;
  }

  bool send(const json& message, std::string& error) override {
    if (!send_ok) {
      error = "fake: send failed";
      return false;
    }
    sent.push_back(message);
    if (message.contains("method") && message["method"].is_string()) {
      sent_methods.push_back(message["method"].get<std::string>());
    }
    for (const auto& reply : route(message)) queue_.push_back(reply);
    return true;
  }

  mcp::McpReceive receive(json& out, std::int64_t /*deadline_ms*/, std::string& error) override {
    ++receive_calls;
    if (queue_.empty()) {
      // 默认「本条请求没有响应体」—— 专门用来抓「等通知的响应」的实现错误：
      // 客户端若去等 notifications/initialized 的响应，这里就会让它失败。
      return no_response_;
    }
    out = queue_.front();
    queue_.pop_front();
    return mcp::McpReceive::kMessage;
  }

  void close() override { ++close_calls; }

  // === 脚本控制 ===

  /// 手工往取回队列塞消息（乱序响应 / server→client request / notification）。
  void enqueue(json message) { queue_.push_back(std::move(message)); }
  void set_no_response(mcp::McpReceive outcome) { no_response_ = outcome; }
  std::size_t pending() const { return queue_.size(); }

  /// 最近一条发出的、method == m 的消息（没有则返回 null）。
  json last_message_with_method(const std::string& m) const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
      if (it->contains("method") && (*it)["method"] == m) return *it;
    }
    return json();
  }

 private:
  std::vector<json> route(const json& message) {
    // hook 一旦设置即**权威**：返回空 = 「server 对该消息什么都不回」。
    // 不能「空 ⇒ 回落 default_respond」—— 那会让「不回响应」这个场景无法构造
    // （正是硬约束 14 / 超时路径要测的东西）。
    if (hook) return hook(message);
    return default_respond(message);
  }

  std::vector<json> default_respond(const json& message) {
    if (!message.contains("method") || !message.contains("id")) {
      return {};  // 通知：规范上**没有**响应
    }
    const json id = message["id"];
    const std::string method = message["method"].get<std::string>();
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = id;
    if (method == "initialize") {
      reply["result"] = initialize_result();
      return {reply};
    }
    if (method == "tools/list") {
      reply["result"] = tools_list_result(message);
      return {reply};
    }
    reply["error"] = {{"code", -32601}, {"message", "method not found: " + method}};
    return {reply};
  }

  json initialize_result() const {
    json result;
    result["protocolVersion"] = protocol_version;
    result["capabilities"] = {{"tools", json::object()}};
    result["serverInfo"] = {{"name", "fake-server"}, {"version", "9.9"}};
    return result;
  }

  json tools_list_result(const json& message) const {
    ++tools_list_calls;
    json result;
    result["tools"] = json::array();

    // 分页脚本优先：按**游标**定位页码 ⇒ 能测出实现是否真的跟了游标
    // （只发一次 tools/list 的话，第二页的工具就静默丢了）。
    if (!pages_.empty()) {
      std::size_t page = 0;
      if (message.contains("params") && message["params"].is_object() &&
          message["params"].contains("cursor")) {
        const std::string cursor = message["params"].at("cursor").get<std::string>();
        if (cursor.rfind("page-", 0) == 0) {
          // 游标 `page-N` 指的是**第 N 页**（1-based）⇒ 数组下标是 N-1。
          const unsigned long one_based = std::strtoul(cursor.c_str() + 5, nullptr, 10);
          page = one_based == 0 ? 0 : static_cast<std::size_t>(one_based - 1);
        }
      }
      if (page < pages_.size()) result["tools"] = pages_[page];
      if (page + 1 < pages_.size()) result["nextCursor"] = "page-" + std::to_string(page + 2);
      return result;
    }
    if (endless_pages_) {
      // 每页都给一个**没见过的**新游标 ⇒ 只有页数上限能停住。
      result["nextCursor"] = "page-" + std::to_string(++endless_counter_);
      return result;
    }
    if (!sticky_cursor_.empty()) {
      // 反复回同一个游标 ⇒ 只有**游标去重**能停住。
      result["nextCursor"] = sticky_cursor_;
      return result;
    }
    for (const auto& tool : scripted_tools_) {
      result["tools"].push_back(tool);
    }
    if (!next_cursor_.empty()) {
      // 只在**第一页**带游标：第二页请求（带 cursor 参数）不带 ⇒ 循环能正常收敛。
      const bool has_cursor =
          message.contains("params") && message["params"].contains("cursor");
      if (!has_cursor) result["nextCursor"] = next_cursor_;
    }
    return result;
  }

 public:
  void set_tools(std::vector<json> tools) { scripted_tools_ = std::move(tools); }
  void set_next_cursor(std::string cursor) { next_cursor_ = std::move(cursor); }

  /// 分页脚本：`pages[i]` 是第 i+1 页的工具；游标自动生成为 `page-<i+2>`。
  /// 用**页码**而不是「第一页带游标」的写法，才能测出「实现有没有真的跟着游标走」。
  void set_pages(std::vector<std::vector<json>> pages) { pages_ = std::move(pages); }
  /// server 反复回同一个游标（死循环守卫）：非空 ⇒ tools/list 永远回这个游标。
  void set_sticky_cursor(std::string cursor) { sticky_cursor_ = std::move(cursor); }
  /// server 回一个**没见过的**游标（页数上限守卫）。
  void set_endless_pages(bool on) { endless_pages_ = on; }
  mutable int tools_list_calls = 0;

 private:
  std::deque<json> queue_;
  std::vector<json> scripted_tools_;
  std::string next_cursor_;
  std::vector<std::vector<json>> pages_;
  std::string sticky_cursor_;
  bool endless_pages_ = false;
  mutable std::size_t endless_counter_ = 0;
  mcp::McpReceive no_response_ = mcp::McpReceive::kEmpty;
};

/// 构造一条 MCP 工具声明（默认字段齐全，测试按需删/改）。
inline json make_mcp_tool(const std::string& name, const std::string& description = "desc") {
  json tool;
  tool["name"] = name;
  tool["description"] = description;
  tool["inputSchema"] = {{"type", "object"},
                         {"properties", {{"value", {{"type", "integer"}}}}}};
  return tool;
}

/// 把 fake 降级成 transport 指针并转移所有权。
/// ⚠️ 测试里必须 **std::move**：`std::unique_ptr<Base>(lvalue_unique_ptr)` 不可转换，
///    而 `McpClient client(std::unique_ptr<...>(x));` 还会撞上 most-vexing-parse。
inline std::unique_ptr<mcp::McpTransport> to_transport(std::unique_ptr<FakeMcpTransport> fake) {
  return std::unique_ptr<mcp::McpTransport>(std::move(fake));
}

/// 构造一条 JSON-RPC 响应（用于注入乱序 / 异常响应）。
inline json make_response(json id, json result) {
  json reply;
  reply["jsonrpc"] = "2.0";
  reply["id"] = std::move(id);
  reply["result"] = std::move(result);
  return reply;
}

}  // namespace test
}  // namespace agenticdsl
