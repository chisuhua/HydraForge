// src/common/mcp/mcp_http_transport.h
// 功能描述：MCP 的 Streamable HTTP transport —— 单端点逐条 POST（design D3.3）。
// 要点：
//   - 每条 JSON-RPC 消息 = 一次新的 POST；请求头 MUST 同时接受
//     `application/json` 与 `text/event-stream`（两种响应形态都要能吃）。
//   - `Mcp-Session-Id`：initialize 响应给了就**必须**在后续每个请求回带。
//   - `MCP-Protocol-Version`：握手成功后的后续请求 MUST 带（initialize 本身不带 ——
//     那正是它在协商的东西）。
//   - 404（会话已终止）⇒ 置 `wants_rehandshake()`，由 client 重新握手后重试一次。
//   - 301/302/3xx ⇒ **可读错误，绝不跟随**（硬约束 5b）：httplib 本仓 vendored 版的
//     `follow_location_` 默认就是 false（`external/cpp-httplib/httplib.h:2916`），
//     ⇒ 只要**不去开它**就行（守卫 `scripts/check-httplib-no-follow-location.sh`
//     是对整个 src/ 的**纯字符串 grep**，连注释里出现那个 API 名、或写
//     「显式关掉」的同名调用都会被判违规 ⇒ 本文件与 .cpp 一律**不提那个标识符**）；
//     跟随重定向会把
//     `Authorization` 头泄给第三方（CVE-2026-33745 同族）。
//   - GET 监听 / DELETE 终止：本期不做（design D3.3）。
// 已知边界（诚实登记）：响应体按**整块**读取（httplib 缓冲式 Post）。
//   合规 server 在回完本次请求的响应后会结束该 SSE 流；若 server 选择长期挂着流，
//   本实现会在 read timeout 后给可读错误，而不是无限等。真·增量 SSE（边到边处理）
//   属后续项，不在本期范围。
// 响应体上限（硬约束 15 的 HTTP 半边）：`kMaxHttpBodyBytes`（8 MiB）—— httplib
//   自带的默认上限是 100 MB，那不是本仓的边界。超限 ⇒ **可读失败**（错误信息
//   点名上限），不静默截断，也不无界缓冲。
// 作者：Phase 4.1 T3.1–T3.3
// 最后修改日期：2026-12-06
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "common/mcp/mcp_transport.h"
#include "common/mcp/mcp_types.h"

namespace httplib {
class Client;
}

namespace agenticdsl {
namespace mcp {

class McpHttpTransport : public McpTransport {
 public:
  explicit McpHttpTransport(McpServerConfig config);
  ~McpHttpTransport() override;

  McpHttpTransport(const McpHttpTransport&) = delete;
  McpHttpTransport& operator=(const McpHttpTransport&) = delete;

  bool open(std::string& error) override;
  bool send(const nlohmann::json& message, std::string& error) override;
  McpReceive receive(nlohmann::json& out, std::int64_t deadline_ms, std::string& error) override;
  void close() override;

  /// 调用方的时间上限（硬约束 12）：HTTP 用它对齐 connect/read timeout。
  void set_op_timeout(std::int64_t timeout_ms) override;

  /// 404 后置位；client 取用即清除（每个失效会话至多触发一次重握手 + 重试）。
  bool take_rehandshake() override {
    const bool pending = rehandshake_;
    rehandshake_ = false;
    return pending;
  }

  // === 测试与诊断可见 ===
  const std::string& session_id() const { return session_id_; }
  int last_status() const { return last_status_; }

  /// 解析 URL ⇒ scheme / host:port / path。失败返回 false + 可读原因。
  static bool parse_url(const std::string& url, std::string& scheme, std::string& authority,
                        std::string& path, std::string& error);

 private:
  /// 把一次 POST 的响应体解析成 0..n 条 JSON-RPC 消息，塞进 pending_。
  /// 两形态：`application/json` 单对象；`text/event-stream` 多事件。
  bool absorb(int status, const std::string& content_type, const std::string& body,
              std::string& error);

  McpServerConfig config_;
  std::string scheme_;
  std::string authority_;
  std::string path_;
  std::unique_ptr<httplib::Client> client_;
  std::deque<nlohmann::json> pending_;
  std::string session_id_;
  bool negotiated_ = false;  ///< initialize 成功后才发 MCP-Protocol-Version
  bool rehandshake_ = false;
  int last_status_ = 0;
  std::int64_t op_timeout_ms_ = 0;
};

/// 解析 `text/event-stream` 响应体，取出每条 `data:` 载荷（多行 data 会拼接）。
/// 返回解析出的**非空**载荷列表；忽略注释行（以 `:` 开头）与 event/id/retry 字段。
std::vector<std::string> parse_sse_data(const std::string& body);

}  // namespace mcp
}  // namespace agenticdsl
