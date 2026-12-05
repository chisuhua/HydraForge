// src/common/mcp/mcp_client.cpp
// 功能描述：MCP 协议层实现 —— 握手 / 版本协商 / id 匹配 / tools 拉取。
//          设计依据：design D2 / D3.1；硬约束 1 / 2 / 11 / 14。
// 作者：Phase 4.1 T1.3 / T1.4
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_client.h"

#include <algorithm>

#include "common/log/log.h"

namespace agenticdsl {
namespace mcp {
namespace {

/// 已发出的请求数量上限（防御：请求计数溢出 ⇒ id 复用 ⇒ 响应错配）。
constexpr std::int64_t kMaxRequests = 1'000'000'000LL;

std::string prefix(const std::string& transport_hint) {
  return "mcp " + transport_hint + ": ";
}

}  // namespace

std::string jsonrpc_id_key(const nlohmann::json& id) {
  if (id.is_number_integer()) return "n:" + id.dump();
  if (id.is_number()) {
    // 非整数 id 在 JSON-RPC 里不合法，但**服务端可能这么回**：按字符串原样入键，
    // 不与整数 1 撞键（"n:1" vs "f:1.0"）。
    return "f:" + id.dump();
  }
  if (id.is_string()) return "s:" + id.get<std::string>();
  return std::string();  // null / 其它类型 ⇒ 无法用作匹配键
}

std::string format_jsonrpc_error(const nlohmann::json& error) {
  if (!error.is_object()) return "server returned a non-object error";
  int code = 0;
  std::string message = "unknown";
  if (error.contains("code") && error["code"].is_number_integer()) {
    code = error["code"].get<int>();
  }
  if (error.contains("message") && error["message"].is_string()) {
    message = error["message"].get<std::string>();
  }
  std::string out = "JSON-RPC error " + std::to_string(code) + ": " + message;
  if (error.contains("data")) {
    // data 可能是结构化对象，截断以免把整份 payload 塞进日志/模型上下文。
    std::string data = error["data"].dump();
    if (data.size() > 512) data = data.substr(0, 512) + "…(truncated)";
    out += " data=" + data;
  }
  return out;
}

McpClient::McpClient(std::unique_ptr<McpTransport> transport, Options options)
    : transport_(std::move(transport)), options_(std::move(options)) {}

std::expected<void, std::string> McpClient::open() {
  if (transport_ == nullptr) {
    return std::unexpected("mcp client: no transport");
  }
  if (opened_) return {};
  std::string error;
  if (!transport_->open(error)) {
    return std::unexpected(prefix("transport") + (error.empty() ? "open failed" : error));
  }
  opened_ = true;
  return {};
}

void McpClient::close() {
  if (transport_ != nullptr) transport_->close();
  opened_ = false;
  initialized_ = false;
  inbox_.clear();
}

std::expected<void, std::string> McpClient::notify(const std::string& method,
                                                  const nlohmann::json& params) {
  if (!opened_) return std::unexpected(prefix("client") + "transport not open");
  nlohmann::json msg;
  msg["jsonrpc"] = "2.0";
  msg["method"] = method;
  // 规范：通知没有 id。带上 id 会被部分 server 当请求处理并回响应
  // ⇒ 那条响应没人取，会吃掉下一条消息的位序（硬约束 14 要防的正是这个）。
  if (!params.is_null()) msg["params"] = params;
  std::string error;
  if (!transport_->send(msg, error)) {
    return std::unexpected(prefix("notify " + method) + (error.empty() ? "send failed" : error));
  }
  return {};
}

std::expected<nlohmann::json, std::string> McpClient::await_response(const std::string& id_key,
                                                                    std::int64_t deadline_ms) {
  auto cached = inbox_.find(id_key);
  if (cached != inbox_.end()) {
    nlohmann::json hit = std::move(cached->second);
    inbox_.erase(cached);
    return hit;
  }

  for (;;) {
    if (remaining_ms(deadline_ms) <= 0) {
      return std::unexpected(prefix("request") + "timed out waiting for response id " + id_key);
    }
    nlohmann::json msg;
    std::string error;
    const McpReceive outcome = transport_->receive(msg, deadline_ms, error);
    switch (outcome) {
      case McpReceive::kMessage:
        break;  // 有消息，往下判定
      case McpReceive::kEmpty:
        // 请求一定期待响应；transport 说「本条没有响应体」⇒ 协议违规
        return std::unexpected(prefix("request") +
                               "server returned no response body for a request");
      case McpReceive::kTimeout:
        return std::unexpected(prefix("request") + "timed out waiting for response id " + id_key);
      case McpReceive::kClosed:
        return std::unexpected(prefix("request") +
                               (error.empty() ? "connection closed by server" : error));
      case McpReceive::kError:
      default:
        return std::unexpected(prefix("request") + (error.empty() ? "transport error" : error));
    }

    if (!msg.is_object()) {
      return std::unexpected(prefix("request") + "server sent a non-object JSON-RPC message");
    }

    // 硬约束 14：notification（无 id 的 method）与 server→client request（有 id 的 method）
    // 都**不是**本次请求的响应 ⇒ 跳过。本期客户端能力声明为空（硬约束 2），
    // server 按规范不应向客户端发 request；真收到时跳过而不是猜一个答复
    // （答复需要实现 sampling/roots 等我们没声明的能力）。
    if (msg.contains("method")) {
      LOG_WARN("[mcp] skipped server->client message method="
               << msg.value("method", std::string{})
               << " (client capabilities are empty this phase)");
      continue;
    }

    if (!msg.contains("id")) {
      LOG_WARN("[mcp] skipped message without id and without method");
      continue;
    }

    const std::string key = jsonrpc_id_key(msg["id"]);
    if (key.empty()) {
      return std::unexpected(prefix("request") + "server sent an unusable response id");
    }
    if (key == id_key) return msg;

    // 乱序到达的响应：缓存，别丢（丢掉 ⇒ 那个请求永远等不到响应）。
    inbox_[key] = std::move(msg);
  }
}

std::expected<nlohmann::json, std::string> McpClient::attempt(const std::string& method,
                                                             const nlohmann::json& params,
                                                             std::int64_t timeout_ms) {
  if (next_id_ > kMaxRequests) {
    return std::unexpected(prefix("client") + "request id space exhausted");
  }
  const std::int64_t id = next_id_++;
  const std::string id_key = "n:" + std::to_string(id);

  nlohmann::json msg;
  msg["jsonrpc"] = "2.0";
  msg["id"] = id;
  msg["method"] = method;
  if (!params.is_null()) msg["params"] = params;

  // 把调用方的超时**下传给 transport**：HTTP 整个请求都在 transport 内部阻塞，
  // 不传就会拿 transport 自己的配置值（`request(..., 200)` 实际等到 30s）。
  transport_->set_op_timeout(timeout_ms > 0 ? timeout_ms : 1);

  std::string error;
  if (!transport_->send(msg, error)) {
    return std::unexpected(prefix("request " + method) + (error.empty() ? "send failed" : error));
  }

  const std::int64_t deadline = steady_now_ms() + (timeout_ms > 0 ? timeout_ms : 1);
  auto response = await_response(id_key, deadline);
  if (!response.has_value()) return std::unexpected(response.error());

  if (response->contains("error")) {
    // 协议级错误（硬约束 11）：可读原因，区别于工具执行错误（isError）。
    return std::unexpected(format_jsonrpc_error((*response)["error"]));
  }
  if (!response->contains("result")) {
    return std::unexpected(prefix("request " + method) +
                           "response has neither result nor error");
  }
  return (*response)["result"];
}

std::expected<nlohmann::json, std::string> McpClient::request(const std::string& method,
                                                             const nlohmann::json& params,
                                                             std::int64_t timeout_ms) {
  if (!opened_) return std::unexpected(prefix("client") + "transport not open");

  auto result = attempt(method, params, timeout_ms);
  if (result.has_value() || !initialized_ || !transport_->take_rehandshake()) {
    return result;
  }

  // 会话已被服务端终止（HTTP 404）。spec 要求**重新握手** ⇒ 这里重做一遍握手再重试**一次**。
  // 只重试一次：重握手后又 404 说明服务端在反复丢会话，继续重试只会把调用方挂住。
  initialized_ = false;
  auto again = handshake();
  if (!again.has_value()) {
    return std::unexpected(prefix("request " + method) +
                           ": session expired, re-handshake failed: " + again.error());
  }
  on_session_reset();
  return attempt(method, params, timeout_ms);
}

void McpClient::on_session_reset() {
  ++rehandshake_count_;
  inbox_.clear();  // 旧会话的缓存响应在新会话里没有意义，留着会把新请求错配到旧消息
  if (session_reset_handler_) session_reset_handler_();
}

std::expected<McpServerInfo, std::string> McpClient::handshake() {
  if (initialized_) return server_info_;

  nlohmann::json params;
  params["protocolVersion"] = kProtocolVersion;
  // 硬约束 2：本期只做 tools ⇒ 客户端能力**必须是空对象**（不是省略、不是 null）。
  params["capabilities"] = nlohmann::json::object();
  params["clientInfo"]["name"] = options_.client_name;
  params["clientInfo"]["version"] = options_.client_version;

  auto result = request("initialize", params, options_.handshake_timeout_ms);
  if (!result.has_value()) return std::unexpected(result.error());

  const nlohmann::json& init = *result;
  if (!init.is_object()) {
    return std::unexpected(prefix("initialize") + "response is not an object");
  }

  // 硬约束 1：版本协商 —— 不在支持集就断开，给出可读原因，**不静默降级**。
  const std::string negotiated = init.value("protocolVersion", std::string{});
  if (!is_supported_protocol_version(negotiated)) {
    return std::unexpected(
        prefix("initialize") + "server protocol version \"" +
        (negotiated.empty() ? std::string("<missing>") : negotiated) +
        "\" is not supported (client supports: " + kProtocolVersion + "); disconnecting");
  }

  McpServerInfo info;
  info.protocol_version = negotiated;
  info.capabilities = init.contains("capabilities") ? init["capabilities"]
                                                    : nlohmann::json::object();
  if (init.contains("serverInfo") && init["serverInfo"].is_object()) {
    const nlohmann::json& si = init["serverInfo"];
    info.name = si.value("name", std::string{});
    info.title = si.value("title", std::string{});
    info.version = si.value("version", std::string{});
  }
  info.instructions = init.value("instructions", std::string{});
  server_info_ = info;

  // 规范：收到成功响应后**必须**发 notifications/initialized，之后才进正常操作。
  // 通知没有响应 ⇒ 这里只负责发出，**不得**等它的 response（硬约束 14）。
  auto noted = notify("notifications/initialized", nlohmann::json());
  if (!noted.has_value()) return std::unexpected(noted.error());

  initialized_ = true;
  return server_info_;
}

std::expected<std::vector<McpToolDef>, std::string> McpClient::list_tools(std::int64_t timeout_ms) {
  if (!initialized_) {
    // 握手没完成就拉工具 = 违规序列（规范：initialize 之后才可正常操作）。
    return std::unexpected(prefix("client") + "tools/list before handshake completed");
  }

  // 硬约束 6：必须跟完 `nextCursor`（漏跟 = 工具照常注册但少几个，**静默**能力缺失），
  // 同时**必须有界**：坏 server 反复回同一个游标、或每页都给新游标，都能把这里拖死。
  std::vector<McpToolDef> tools;
  std::string cursor;
  std::vector<std::string> seen_cursors;
  int pages = 0;

  for (;;) {
    nlohmann::json params = nlohmann::json::object();
    if (!cursor.empty()) params["cursor"] = cursor;

    auto result = request("tools/list", params, timeout_ms);
    if (!result.has_value()) return std::unexpected(result.error());

    const nlohmann::json& list = *result;
    if (!list.is_object()) {
      return std::unexpected(prefix("tools/list") + "result is not an object");
    }
    if (!list.contains("tools") || !list["tools"].is_array()) {
      return std::unexpected(prefix("tools/list") + "result has no 'tools' array");
    }
    for (const auto& item : list["tools"]) {
      if (!item.is_object()) continue;  // 非对象条目不是工具，跳过（不猜）
      McpToolDef def;
      def.name = item.value("name", std::string{});
      if (def.name.empty()) continue;  // 无名工具无法注册/调用，跳过
      def.title = item.value("title", std::string{});
      def.description = item.value("description", std::string{});
      def.input_schema = item.contains("inputSchema") ? item["inputSchema"] : nlohmann::json();
      def.output_schema = item.contains("outputSchema") ? item["outputSchema"] : nlohmann::json();
      def.annotations = item.contains("annotations") ? item["annotations"] : nlohmann::json();
      tools.push_back(std::move(def));
    }

    if (!list.contains("nextCursor") || !list["nextCursor"].is_string() ||
        list["nextCursor"].get<std::string>().empty()) {
      return tools;  // 正常收敛：没有后续游标
    }
    cursor = list["nextCursor"].get<std::string>();

    // **游标去重**：同一个 cursor 出现过还继续给 ⇒ 这个 server 在原地打转。
    // 不等页数上限就断掉，是因为「同一游标」本身就是协议错误，提前停更准。
    if (std::find(seen_cursors.begin(), seen_cursors.end(), cursor) != seen_cursors.end()) {
      return std::unexpected(prefix("tools/list") +
                             "server repeated cursor \"" + cursor + "\"; aborting pagination");
    }
    seen_cursors.push_back(cursor);

    if (++pages >= kMaxToolListPages) {
      // 上限：**报错**而不是返回已取到的部分。静默截断就是「以为拿全了」，
      // 症状是某个工具莫名不存在，比一次启动失败难查得多。
      return std::unexpected(prefix("tools/list") + "exceeded " +
                             std::to_string(kMaxToolListPages) +
                             " pages; refusing to return a partial tool list");
    }
  }
}

}  // namespace mcp
}  // namespace agenticdsl
