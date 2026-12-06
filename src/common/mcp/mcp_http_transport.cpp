// src/common/mcp/mcp_http_transport.cpp
// 功能描述：Streamable HTTP transport 实现（单端点逐条 POST + 两形态响应 + 会话头）。
// 设计依据：design D3.3；硬约束 5 / 5b。
// 作者：Phase 4.1 T3.1–T3.3
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_http_transport.h"

#include <httplib.h>

#include <cctype>

#include "common/log/log.h"
#include "common/mcp/mcp_line_framer.h"

namespace agenticdsl {
namespace mcp {
namespace {

constexpr const char* kSessionHeader = "Mcp-Session-Id";
constexpr const char* kVersionHeader = "MCP-Protocol-Version";
constexpr const char* kAcceptValue = "application/json, text/event-stream";

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  std::size_t end = text.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  return text.substr(begin, end - begin);
}

bool lower_equals(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool contains_ci(const std::string& haystack, const std::string& needle) {
  if (needle.size() > haystack.size()) return false;
  for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool hit = true;
    for (std::size_t j = 0; j < needle.size(); ++j) {
      if (std::tolower(static_cast<unsigned char>(haystack[i + j])) !=
          std::tolower(static_cast<unsigned char>(needle[j]))) {
        hit = false;
        break;
      }
    }
    if (hit) return true;
  }
  return false;
}

}  // namespace

bool McpHttpTransport::parse_url(const std::string& url, std::string& scheme,
                                std::string& authority, std::string& path, std::string& error) {
  const std::string sep = "://";
  const std::size_t at = url.find(sep);
  if (at == std::string::npos) {
    error = "mcp http url must include a scheme (http:// or https://): " + url;
    return false;
  }
  scheme = url.substr(0, at);
  if (!lower_equals(scheme, "http") && !lower_equals(scheme, "https")) {
    error = "mcp http url scheme must be http or https, got \"" + scheme + "\"";
    return false;
  }
  const std::size_t rest_begin = at + sep.size();
  const std::size_t slash = url.find('/', rest_begin);
  authority = slash == std::string::npos ? url.substr(rest_begin) : url.substr(rest_begin, slash - rest_begin);
  path = slash == std::string::npos ? "/" : url.substr(slash);
  if (authority.empty()) {
    error = "mcp http url has no host: " + url;
    return false;
  }
  scheme = lower_equals(scheme, "https") ? "https" : "http";
  return true;
}

McpHttpTransport::McpHttpTransport(McpServerConfig config) : config_(std::move(config)) {}

McpHttpTransport::~McpHttpTransport() { close(); }

void McpHttpTransport::set_op_timeout(std::int64_t timeout_ms) {
  op_timeout_ms_ = timeout_ms > 0 ? timeout_ms : 0;
}

bool McpHttpTransport::open(std::string& error) {
  if (client_) return true;
  if (config_.url.empty()) {
    error = "http server requires a non-empty url";
    return false;
  }
  if (!parse_url(config_.url, scheme_, authority_, path_, error)) return false;

  // ⚠️ **不要**开 httplib 的重定向跟随开关：vendored 版的
  // `follow_location_` 成员默认就是 false（external/cpp-httplib/httplib.h:2916），
  // 什么都不调就已经是「不跟随」。仓库守卫
  // `scripts/check-httplib-no-follow-location.sh` 对整个 src/ 做**纯字符串 grep**，
  // 出现那个 API 标识符就算违规（连「显式关掉」的调用也一并拒）⇒ 这里不提它。
  // 3xx 由 absorb() 显式转成可读错误。
  client_ = std::make_unique<httplib::Client>((scheme_ + "://" + authority_).c_str());
  const std::int64_t ms = op_timeout_ms_ > 0 ? op_timeout_ms_ : config_.timeout_ms;
  client_->set_connection_timeout(static_cast<time_t>(ms / 1000),
                                 static_cast<suseconds_t>((ms % 1000) * 1000));
  client_->set_read_timeout(static_cast<time_t>(ms / 1000), static_cast<suseconds_t>((ms % 1000) * 1000));
  client_->set_write_timeout(static_cast<time_t>(ms / 1000), static_cast<suseconds_t>((ms % 1000) * 1000));
  // 关闭 keep-alive 之外的隐式重试：httplib 默认会把连接错误重试一次，
  // 对 **带 id 的 JSON-RPC 请求**而言，重试 = 同一条消息发两遍（server 可能已执行过）。
  client_->set_keep_alive(false);
  return true;
}

bool McpHttpTransport::absorb(int status, const std::string& content_type,
                             const std::string& body, std::string& error) {
  if (status >= 300 && status < 400) {
    // 硬约束 5b：重定向 = **可读错误**，不跟随、也不把 Authorization 带过去（SSRF/凭证泄露面）。
    error = "redirect " + std::to_string(status) +
            " is refused for MCP http transport (not followed; would leak auth headers)";
    return false;
  }
  if (status == 202 || status == 204 || (status >= 200 && status < 300 && body.empty())) {
    return true;  // 通知类：规范上就是没有响应体
  }
  if (status == 404) {
    // 会话已终止 ⇒ 清掉 session id，交给 client 重新握手（spec MUST 重新握手）。
    session_id_.clear();
    negotiated_ = false;
    rehandshake_ = true;
    error = "session not found (HTTP 404); re-handshake required";
    return false;
  }
  if (status == 400) {
    error = "server rejected the request (HTTP 400): missing or invalid "
            "session id / protocol version";
    return false;
  }
  if (status < 200 || status >= 300) {
    error = "unexpected HTTP status " + std::to_string(status);
    return false;
  }

  if (contains_ci(content_type, "text/event-stream")) {
    for (const auto& data : parse_sse_data(body)) {
      nlohmann::json parsed = nlohmann::json::parse(data, nullptr, false);
      if (parsed.is_discarded()) {
        error = "SSE event data is not valid JSON: " + data.substr(0, 120);
        return false;
      }
      pending_.push_back(std::move(parsed));
    }
    return true;
  }
  if (contains_ci(content_type, "application/json")) {
    nlohmann::json parsed = nlohmann::json::parse(body, nullptr, false);
    if (parsed.is_discarded()) {
      error = "application/json body is not valid JSON: " + body.substr(0, 120);
      return false;
    }
    // 批处理形态（数组）也接下来：逐条入队，交给 client 的 id 匹配去挑。
    if (parsed.is_array()) {
      for (auto& item : parsed) pending_.push_back(item);
    } else {
      pending_.push_back(std::move(parsed));
    }
    return true;
  }
  error = "unsupported response content-type \"" + content_type +
          "\" (expected application/json or text/event-stream)";
  return false;
}

bool McpHttpTransport::send(const nlohmann::json& message, std::string& error) {
  if (!client_) {
    error = "http transport not open";
    return false;
  }
  if (!pending_.empty()) {
    // 本 transport 是「一次 POST = 一次请求」模型：上一条还没被取完就再发，
    // 说明调用方在并发复用同一 transport（MCP 的 Streamable HTTP 不允许这样拼管道）。
    error = "http transport is busy with an unconsumed response";
    return false;
  }

  const bool is_initialize = message.value("method", "") == "initialize";

  httplib::Headers headers;
  headers.emplace("Accept", kAcceptValue);
  // 会话/版本头只在**握手之后**带：initialize 自己正在协商版本，带上了反而自相矛盾。
  if (!is_initialize && negotiated_) headers.emplace(kVersionHeader, kProtocolVersion);
  if (!is_initialize && !session_id_.empty()) headers.emplace(kSessionHeader, session_id_);
  for (const auto& [key, value] : config_.headers) headers.emplace(key, value);

  const std::int64_t ms = op_timeout_ms_ > 0 ? op_timeout_ms_ : config_.timeout_ms;
  client_->set_read_timeout(static_cast<time_t>(ms / 1000),
                            static_cast<suseconds_t>((ms % 1000) * 1000));

  // ⚠️ Content-Type **只**走 Post 的第 4 个参数，**不要**再往 headers 里手写一份：
  // 2026-11-28 修过的真 bug（cloud_adapter 双写 Content-Type ⇒ 服务端 415）。
  //
  // 响应体**自己**读、自己设上限（硬约束 15 的 HTTP 半边）：
  //   httplib 自带的默认上限是 100 MB —— 那不是本仓的边界（一次响应吃 100 MB
  //   仍然能把宿主拖垮）⇒ 显式按 kMaxHttpBodyBytes 收。
  //   为什么不用 httplib 的 set_payload_max_length：它把「超限」映射成
  //   `Error::Read`（httplib.h 的 client 侧把 413 也归到 Read）⇒ 错误信息既不
  //   点名上限、也分不清「网络读失败」⇒ 这里自己判、自己报可读原因。
  std::string body;
  bool body_overflow = false;
  const httplib::ContentReceiver receiver = [&body, &body_overflow](const char* data,
                                                                    std::size_t len) {
    if (body.size() + len > kMaxHttpBodyBytes) {
      body_overflow = true;
      return false;  // 中止读取 ⇒ 不再往宿主内存里塞
    }
    body.append(data, len);
    return true;
  };
  auto result = client_->Post(path_, headers, message.dump(), "application/json", receiver);
  if (body_overflow) {
    error = "MCP http response body exceeds " + std::to_string(kMaxHttpBodyBytes) +
            " bytes; aborting instead of buffering further";
    return false;
  }
  if (!result) {
    error = "POST " + path_ + " failed: " + httplib::to_string(result.error());
    return false;
  }

  last_status_ = result->status;

  // server MAY 在任意响应里给 Mcp-Session-Id；给了就必须回带。
  const std::string returned = result->get_header_value(kSessionHeader);
  if (!returned.empty()) session_id_ = returned;

  std::string absorb_error;
  if (!absorb(result->status, result->get_header_value("Content-Type"), body, absorb_error)) {
    error = absorb_error;
    return false;
  }
  if (is_initialize && !pending_.empty()) {
    negotiated_ = true;  // 版本由 client 层再校验一次；这里只管「之后要不要带版本头」
  }
  return true;
}

McpReceive McpHttpTransport::receive(nlohmann::json& out, std::int64_t deadline_ms,
                                    std::string& error) {
  (void)deadline_ms;
  if (!client_) {
    error = "http transport not open";
    return McpReceive::kError;
  }
  if (pending_.empty()) {
    // 本 transport 的 POST 同步完成 ⇒ 这里为空只有一种含义：该请求本就没有响应体
    // （通知 / 202 / 204）。**不能**当超时：超时已在 send() 的 read timeout 里体现。
    return McpReceive::kEmpty;
  }
  out = std::move(pending_.front());
  pending_.pop_front();
  return McpReceive::kMessage;
}

void McpHttpTransport::close() {
  client_.reset();
  pending_.clear();
  session_id_.clear();
  negotiated_ = false;
  rehandshake_ = false;
  last_status_ = 0;
}

std::vector<std::string> parse_sse_data(const std::string& body) {
  std::vector<std::string> out;
  std::string current;
  bool has_field = false;

  auto flush = [&]() {
    if (has_field) {
      const std::string trimmed = trim(current);
      if (!trimmed.empty()) out.push_back(trimmed);
    }
    current.clear();
    has_field = false;
  };

  // 行终止符口径与 stdio 一致（**CR / LF / CRLF 三种都算**，SSE 规范三种都合法）⇒
  // 用同一个分帧器，避免两处各写一套口径（口径漂移过一次就够）。
  McpLineFramer framer;
  framer.append(body);

  auto consume_line = [&](const std::string& line) {
    // 事件边界 = 空行（SSE 规范）。
    if (line.empty()) {
      flush();
      return;
    }
    if (line[0] == ':') return;  // 注释行（心跳）

    const std::size_t colon = line.find(':');
    const std::string field = colon == std::string::npos ? line : line.substr(0, colon);
    std::string value = colon == std::string::npos ? std::string() : line.substr(colon + 1);
    if (!value.empty() && value.front() == ' ') value.erase(0, 1);

    if (field == "data") {
      // 多行 data 按 SSE 规范用 \n 连接。
      if (has_field) current += "\n";
      current += value;
      has_field = true;
    }
    // event:/id:/retry: 本期不需要（我们只取 data 里的 JSON-RPC 消息）。
  };

  std::string line;
  while (framer.next_line(line)) consume_line(line);
  // 末尾没有空行的流（server 直接关连接）也要把最后一段吐出来。
  if (framer.flush_line(line)) consume_line(line);
  flush();
  return out;
}

}  // namespace mcp
}  // namespace agenticdsl
