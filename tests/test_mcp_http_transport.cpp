// tests/test_mcp_http_transport.cpp
// 功能描述：Streamable HTTP transport 守卫（Phase 4.1 T3.4）。
//          用仓内 HttpMockServer（真 httplib server + 真 127.0.0.1 socket）跑，
//          不靠读代码推断「应该能过」。
// 覆盖的硬约束：5（单端点 POST / Accept / 会话头 / 版本头 / 两形态 / 404 重握手）、
//              5b（3xx 不跟随）、14（通知无响应体）。
// 作者：Phase 4.1 T3.4
// 最后修改日期：2026-12-05
#include "catch_amalgamated.hpp"

#include <httplib.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_http_transport.h"
#include "test_helpers/http_mock_server.h"

using namespace agenticdsl;
using mcp::McpClient;
using mcp::McpServerConfig;
using mcp::McpTransportKind;
using nlohmann::json;

namespace {

/// 记录每次请求的头 + body，并按脚本回响应。
///
/// 脚本刻意做成「**缺会话头或版本头的非 initialize 请求一律 400**」——
/// 这样任何一次成功的后续请求本身就是「两个必需头都齐备」的证据（证伪式断言），
/// 比在客户端里翻内部状态强。
class RecordingServer {
 public:
  struct Seen {
    std::map<std::string, std::string> headers;
    /// ⚠️ 必须单独记**出现次数**：httplib 的 `Headers` 是 insertion-ordered **multimap**
    /// （`external/cpp-httplib/httplib.h:1283`），而 `set_header` 是 emplace 不是替换
    /// （同文件 :7989）⇒ 手写 Content-Type + Post 的第 4 个参数会**真的发出两条**
    /// （2026-11-28 那个 415 就是这个机制）。上面的 `headers`  map 会把重复项折叠掉，
    /// 只看它就等于对这类缺陷免疫。
    std::map<std::string, int> header_counts;
    std::string body;
    std::string path;
  };

  std::string session_id_to_give = "sess-42";
  bool give_session_id = true;
  bool reply_sse = false;
  bool reply_sse_cr = false;  ///< SSE 用 CR 作行终止符（规范允许 CR / LF / CRLF）
  bool reply_array = false;
  bool reply_raw_status = false;  ///< 见 status_override
  int status_override = 0;        ///< >0 ⇒ 所有请求直接回该状态码
  bool redirect = false;
  bool refuse_non_initialize = false;  ///< 404 一切非 initialize（验重握手）
  bool answer_tools_list = true;

  RecordingServer() {
    auto handler = [this](const httplib::Request& req, httplib::Response& res) {
      handle(req, res);
    };
    mock_.server().Post("/", handler);
    mock_.server().Post("/mcp", handler);  // MCP 端点常带路径
  }

  std::string url(const std::string& path = "/") const {
    return "http://127.0.0.1:" + std::to_string(mock_.port()) + path;
  }

  std::size_t count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_.size();
  }
  Seen at(std::size_t i) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return i < requests_.size() ? requests_[i] : Seen{};
  }
  /// 取头的**只读**方式（`std::map::operator[]` 非常量，const 对象上不可用）。
  static std::string header_of(const std::map<std::string, std::string>& headers,
                              const std::string& key) {
    auto it = headers.find(key);
    return it == headers.end() ? std::string() : it->second;
  }

  Seen last() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_.empty() ? Seen{} : requests_.back();
  }
  /// 第一条 method == tools/list 的请求头（没有则空 map）。
  std::map<std::string, std::string> tools_headers() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& seen : requests_) {
      json m = json::parse(seen.body, nullptr, false);
      if (!m.is_discarded() && m.value("method", "") == "tools/list") return seen.headers;
    }
    return {};
  }

 private:
  static json initialize_result() {
    json result;
    result["protocolVersion"] = mcp::kProtocolVersion;
    result["capabilities"] = {{"tools", json::object()}};
    result["serverInfo"] = {{"name", "http-fake"}, {"version", "1.0"}};
    return result;
  }

  static json tools_result() {
    json tool;
    tool["name"] = "http_tool";
    tool["description"] = "served over http";
    tool["inputSchema"] = {{"type", "object"}};
    json result;
    result["tools"] = json::array({tool});
    return result;
  }

  void handle(const httplib::Request& req, httplib::Response& res) {
    Seen seen;
    for (const auto& [key, value] : req.headers) {
      seen.headers[key] = value;
      ++seen.header_counts[key];
    }
    seen.body = req.body;
    seen.path = req.path;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      requests_.push_back(seen);
    }

    json message = json::parse(req.body, nullptr, false);
    const std::string method =
        message.is_discarded() ? std::string() : message.value("method", std::string());
    const bool is_initialize = method == "initialize";

    if (redirect) {
      res.set_header("Location", "http://127.0.0.1:1/moved");
      res.status = 302;
      res.set_content("moved", "text/plain");
      return;
    }
    if (status_override > 0) {
      res.status = status_override;
      res.set_content("refused", "text/plain");
      return;
    }
    if (method == "notifications/initialized") {
      res.status = 202;  // 通知按规范就是**没有**响应体
      return;
    }
    if (refuse_non_initialize && !is_initialize) {
      res.status = 404;  // 会话已终止
      res.set_content("session terminated", "text/plain");
      return;
    }

    const std::string session = req.get_header_value("Mcp-Session-Id");
    const std::string version = req.get_header_value("MCP-Protocol-Version");
    if (!is_initialize) {
      // 会话头只在 server **给过** id 时才校验（给过就必须回带）；
      // 版本头无论如何都要带。两者分开判定，否则「没发会话头」与「发错了」不可区分。
      const bool session_wrong = give_session_id && session != session_id_to_give;
      if (session_wrong || version != std::string(mcp::kProtocolVersion)) {
        res.status = 400;
        res.set_content("missing or invalid Mcp-Session-Id / MCP-Protocol-Version", "text/plain");
        return;
      }
      if (method == "tools/list") {
        if (!answer_tools_list) {
          res.status = 500;
          res.set_content("boom", "text/plain");
          return;
        }
        json reply;
        reply["jsonrpc"] = "2.0";
        reply["id"] = message["id"];
        reply["result"] = tools_result();
        set_message(res, reply);
        return;
      }
      json reply;
      reply["jsonrpc"] = "2.0";
      reply["id"] = message["id"];
      reply["result"] = json::object();
      set_message(res, reply);
      return;
    }

    if (give_session_id) res.set_header("Mcp-Session-Id", session_id_to_give.c_str());
    json reply;
    reply["jsonrpc"] = "2.0";
    reply["id"] = message["id"];
    reply["result"] = initialize_result();
    set_message(res, reply);
  }

  void set_message(httplib::Response& res, const json& reply) {
    if (reply_sse) {
      res.set_content("event: message\ndata: " + reply.dump() + "\n\n", "text/event-stream");
      return;
    }
    if (reply_sse_cr) {
      // CR-only 的 SSE server：规范允许 CR / LF / CRLF 三种行终止符。
      // 事件边界 = 空行 ⇒ 这里用两个 '\r'（第二个是那个空行）。
      res.set_content("event: message\rdata: " + reply.dump() + "\r\r", "text/event-stream");
      return;
    }
    if (reply_array) {
      res.set_content(json::array({reply}).dump(), "application/json");
      return;
    }
    res.set_content(reply.dump(), "application/json");
  }

  std::vector<Seen> requests_;
  mutable std::mutex mutex_;
  agenticdsl::test::HttpMockServer mock_;
};

McpServerConfig http_config(const std::string& url,
                           std::vector<std::pair<std::string, std::string>> extra = {}) {
  McpServerConfig cfg;
  cfg.name = "probe";
  cfg.transport = McpTransportKind::kHttp;
  cfg.url = url;
  cfg.timeout_ms = 4000;
  cfg.headers = std::move(extra);
  return cfg;
}

std::unique_ptr<mcp::McpClient> make_http_client(const std::string& url,
                                                std::vector<std::pair<std::string, std::string>> extra = {}) {
  auto transport = std::make_unique<mcp::McpHttpTransport>(http_config(url, std::move(extra)));
  return std::make_unique<mcp::McpClient>(std::unique_ptr<mcp::McpTransport>(std::move(transport)));
}

}  // namespace

TEST_CASE("MCP http: initialize declares both accepts and no premature session headers",
          "[mcp][http][ac5]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());

  const RecordingServer::Seen init = srv.at(0);
  CHECK(RecordingServer::header_of(init.headers, "Accept") ==
        "application/json, text/event-stream");
  // initialize 正在协商版本 ⇒ 不该预先带版本头；会话 id 此时还不存在。
  CHECK(init.headers.find("Mcp-Session-Id") == init.headers.end());
  CHECK(init.headers.find("MCP-Protocol-Version") == init.headers.end());
  // Content-Type 只有一份（双写会让服务端 415 —— 2026-11-28 修过的真 bug）。
  // 必须用 header_counts：`headers` map 会把重复项折叠，对双写免疫。
  CHECK(init.header_counts.count("Content-Type") == 1);
  CHECK(init.header_counts.at("Content-Type") == 1);
  CHECK(RecordingServer::header_of(init.headers, "Content-Type") == "application/json");
}

TEST_CASE("MCP http: follow-up requests carry session id and protocol version",
          "[mcp][http][ac5]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());

  // 缺任一头 server 就回 400 ⇒ tools/list 成功本身就证明两头齐备。
  auto tools = client->list_tools(2000);
  REQUIRE(tools.has_value());
  REQUIRE(tools->size() == 1);
  CHECK((*tools)[0].name == "http_tool");

  const std::map<std::string, std::string> headers = srv.tools_headers();
  CHECK(RecordingServer::header_of(headers, "Mcp-Session-Id") == "sess-42");
  CHECK(RecordingServer::header_of(headers, "MCP-Protocol-Version") ==
        std::string(mcp::kProtocolVersion));
  CHECK(RecordingServer::header_of(headers, "Accept") ==
        "application/json, text/event-stream");
}

TEST_CASE("MCP http: every message is a separate POST to the same endpoint",
          "[mcp][http][ac5]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url("/mcp"));
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  REQUIRE(client->list_tools(2000).has_value());

  REQUIRE(srv.count() == 3);  // initialize + notifications/initialized + tools/list
  for (std::size_t i = 0; i < srv.count(); ++i) {
    // ⚠️ 端点路径必须**原样**保留：把 /mcp 当 base 再拼一次会变成 /mcp/mcp。
    CHECK(srv.at(i).path == "/mcp");
  }
}

TEST_CASE("MCP http: SSE response form is parsed", "[mcp][http][ac5]") {
  RecordingServer srv;
  srv.reply_sse = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE(info.has_value());
  CHECK(info->protocol_version == mcp::kProtocolVersion);
  CHECK(info->name == "http-fake");
  auto tools = client->list_tools(2000);
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);
}

TEST_CASE("MCP http: single-JSON response form is parsed", "[mcp][http][ac5]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  REQUIRE(client->list_tools(2000).has_value());
}

TEST_CASE("MCP http: batch (array) response form is parsed", "[mcp][http][ac5]") {
  RecordingServer srv;
  srv.reply_array = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  auto tools = client->list_tools(2000);
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);
}

TEST_CASE("MCP http: server that never issues a session id gets no session header back",
          "[mcp][http][ac5]") {
  // `Mcp-Session-Id` 是 server 的 MAY：没给 ⇒ 客户端**不该**凭空造一个带上，
  // 但**版本头仍然必须带**（它是协商完成的结果，与会话无关）。
  RecordingServer srv;
  srv.give_session_id = false;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());

  auto tools = client->list_tools(2000);
  // server 在没有会话的情况下**不会**因为缺会话头而拒绝（脚本按 give_session_id 分支）。
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);

  const std::map<std::string, std::string> headers = srv.tools_headers();
  CHECK(headers.find("Mcp-Session-Id") == headers.end());
  CHECK(RecordingServer::header_of(headers, "MCP-Protocol-Version") ==
        std::string(mcp::kProtocolVersion));
}

TEST_CASE("MCP http: 404 causes exactly one re-handshake then a retry", "[mcp][http][ac5]") {
  RecordingServer srv;
  srv.refuse_non_initialize = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  const std::size_t after_handshake = srv.count();  // 2：initialize + initialized 通知

  auto tools = client->list_tools(2000);
  // 404 ⇒ 重握手（initialize 仍放行）⇒ 再试 tools/list ⇒ 仍 404 ⇒ 只重试一次后可读失败。
  REQUIRE_FALSE(tools.has_value());
  CHECK(client->rehandshake_count() == 1);
  // 上界：initialize(1) + notified(2) + list(404)=3 + re-init(4) + notified(5) + list(6)。
  // 若「无限重试」这里会远大于 6；若「根本不重握手」则等于 3。
  CHECK(srv.count() <= 6);
  CHECK(srv.count() > after_handshake);
}

TEST_CASE("MCP http: re-handshake notifies the assembly layer so tools can be re-registered",
          "[mcp][http][ac5]") {
  RecordingServer srv;
  srv.refuse_non_initialize = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());

  int reset_notifications = 0;
  client->set_session_reset_handler([&reset_notifications]() { ++reset_notifications; });
  (void)client->list_tools(2000);
  // §三 5：重握手后**工具集可能变** ⇒ 装配层必须收到通知去重新注册 + 撤销失效名。
  CHECK(reset_notifications == 1);
}

TEST_CASE("MCP http: redirect is refused and never followed", "[mcp][http][ac5b]") {
  RecordingServer srv;
  srv.redirect = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("redirect") != std::string::npos);
  CHECK(srv.count() == 1);  // 只发了一次：没有跟到 Location（跟随会把 Authorization 带给第三方）
}

TEST_CASE("MCP http: transport records the numeric status it observed", "[mcp][http][ac5]") {
  // 直接驱动 transport：错误**文案**里含数字，不等于 transport **读到的状态码**是那个数字
  //   （3xx 的文案里也写着状态码）⇒ `last_status()` 是这条区分唯一的判据来源。
  RecordingServer srv;
  srv.status_override = 409;
  auto transport = std::make_unique<mcp::McpHttpTransport>(http_config(srv.url()));
  std::string error;
  REQUIRE(transport->open(error));

  json request;
  request["jsonrpc"] = "2.0";
  request["id"] = 1;
  request["method"] = "initialize";
  CHECK_FALSE(transport->send(request, error));
  CHECK(transport->last_status() == 409);  // 读到的就是 409，不是别的
  CHECK(error.find("409") != std::string::npos);
  transport->close();
  CHECK(transport->last_status() == 0);  // close 复位，不把上一会话的状态码泄漏给下一次
}

TEST_CASE("MCP http: session id is remembered then cleared on 404", "[mcp][http][ac5]") {
  // `session_id()` 的消费点：404 之后**必须**清空 —— 留着会让重握手后继续带旧 id，
  // server 一直回 404，故障表现为「反复连不上」而不是「会话已换」。
  RecordingServer srv;
  srv.refuse_non_initialize = true;
  auto transport = std::make_unique<mcp::McpHttpTransport>(http_config(srv.url()));
  std::string error;
  REQUIRE(transport->open(error));

  json init;
  init["jsonrpc"] = "2.0";
  init["id"] = 1;
  init["method"] = "initialize";
  REQUIRE(transport->send(init, error));
  json msg;
  REQUIRE(transport->receive(msg, mcp::steady_now_ms() + 2000, error) == mcp::McpReceive::kMessage);
  REQUIRE(transport->session_id() == "sess-42");  // 握手响应头里的 id 被记住了

  json follow;
  follow["jsonrpc"] = "2.0";
  follow["id"] = 2;
  follow["method"] = "tools/list";
  CHECK_FALSE(transport->send(follow, error));     // 404
  CHECK(transport->take_rehandshake());            // 要求重握手
  CHECK(transport->session_id().empty());          // **且**旧 id 已清
  CHECK_FALSE(transport->take_rehandshake());      // 读取即清除（不会每个请求都重连）
  transport->close();
}

TEST_CASE("MCP http: bad status is readable (string path)", "[mcp][http][ac5]") {
  for (int status : {400, 500, 503}) {
    RecordingServer srv;
    srv.status_override = status;
    auto client = make_http_client(srv.url());
    REQUIRE(client->open().has_value());
    auto info = client->handshake();
    INFO("status=" << status);
    REQUIRE_FALSE(info.has_value());
    CHECK(info.error().find(std::to_string(status)) != std::string::npos);
  }
}

TEST_CASE("MCP http: notification gets 202 and is never awaited", "[mcp][http][ac14]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  // 握手内部就发了一次 notifications/initialized；若实现去等它的响应，握手会失败。
  REQUIRE(client->handshake().has_value());
  auto noted = client->notify("notifications/message", json::object());
  CHECK(noted.has_value());  // 202 不算错误
}

TEST_CASE("MCP http: config headers are merged into every request", "[mcp][http][ac5]") {
  RecordingServer srv;
  auto client = make_http_client(srv.url(), {{"Authorization", "Bearer t"}});
  REQUIRE(client->open().has_value());
  REQUIRE(client->handshake().has_value());
  const RecordingServer::Seen first = srv.at(0);
  CHECK(first.headers.count("Authorization") == 1);
  CHECK(RecordingServer::header_of(first.headers, "Authorization") == "Bearer t");
}

TEST_CASE("MCP http: unsupported response content-type is a readable failure", "[mcp][http]") {
  agenticdsl::test::HttpMockServer mock;
  mock.server().Post("/", [](const httplib::Request&, httplib::Response& res) {
    res.set_content("<html>nope</html>", "text/html");
  });
  auto client = make_http_client("http://127.0.0.1:" + std::to_string(mock.port()));
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  CHECK(info.error().find("content-type") != std::string::npos);
}

TEST_CASE("MCP http: an SSE server that terminates lines with CR is parsed", "[mcp][http][ac2]") {
  // SSE 规范允许 CR / LF / CRLF 三种行终止符。旧实现只按 '\n' 切行 ⇒ CR-only 的
  // server 的整个响应体会被看成**一条巨行** ⇒ 解析不出任何消息 ⇒ 握手直接失败
  // （本条即 D-2 在 HTTP 半边的 RED 起点）。
  RecordingServer srv;
  srv.reply_sse_cr = true;
  auto client = make_http_client(srv.url());
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  INFO("error=" << (info.has_value() ? std::string("none") : info.error()));
  REQUIRE(info.has_value());
  CHECK(info->protocol_version == mcp::kProtocolVersion);
  CHECK(info->name == "http-fake");
  auto tools = client->list_tools(2000);
  REQUIRE(tools.has_value());
  CHECK(tools->size() == 1);
}

TEST_CASE("MCP http: a response body over the limit is refused readably instead of buffered without bound",
          "[mcp][http][ac1]") {
  // 假 server **声明** 128 MiB 的响应体（流式吐，不一次性分配 128 MiB）。
  // 要同时验两件事：
  //   ① 客户端**可读失败**，且错误信息**点名上限**（「httplib 报了个含糊的 Read」不算）；
  //   ② 客户端**没有把整个 64 MiB 拉进内存** —— 服务端侧统计「实际被写进 socket 的字节数」，
  //      它应当停在 ~上限附近（而不是把 64 MiB 全推完）。
  // ⚠️ 不能用「进程 RSS 没涨」当判据：mock server 跑在**同一个进程**里，
  //    服务端自己的缓冲也会计入 RSS ⇒ 那个数字对这件事没有判别力。
  constexpr std::size_t kDeclared = 128u * 1024u * 1024u;
  const std::string block(64u * 1024u, 'x');
  std::atomic<std::size_t> pushed{0};

  agenticdsl::test::HttpMockServer mock;
  mock.server().Post("/", [&](const httplib::Request&, httplib::Response& res) {
    res.set_content_provider(
        kDeclared, "application/json",
        [&block, &pushed, kDeclared](std::size_t offset, std::size_t /*length*/,
                                     httplib::DataSink& sink) {
          if (offset >= kDeclared) {
            sink.done();
            return true;
          }
          const std::size_t n = std::min(block.size(), kDeclared - offset);
          if (!sink.write(block.data(), n)) return false;  // 对端已关 ⇒ 停
          pushed.fetch_add(n);
          return true;
        });
  });

  auto client = make_http_client("http://127.0.0.1:" + std::to_string(mock.port()));
  REQUIRE(client->open().has_value());
  auto info = client->handshake();
  REQUIRE_FALSE(info.has_value());
  INFO("error=" << info.error() << " pushed=" << pushed.load());
  CHECK(info.error().find("exceeds") != std::string::npos);
  CHECK(info.error().find(std::to_string(mcp::kMaxHttpBodyBytes)) != std::string::npos);

  // 上限 8 MiB；服务端最多再多推一点（socket 收发缓冲，实测 ~12.4 MiB）。
  // 若客户端把整条响应体拉进内存，这里会是 128 MiB ⇒ 断言立刻变红。
  CHECK(pushed.load() < 32u * 1024u * 1024u);
}

TEST_CASE("MCP http: url parsing rejects anything without an http(s) scheme", "[mcp][http]") {
  std::string scheme, authority, path, error;
  CHECK_FALSE(mcp::McpHttpTransport::parse_url("127.0.0.1:3000/mcp", scheme, authority, path, error));
  CHECK(error.find("scheme") != std::string::npos);
  CHECK_FALSE(mcp::McpHttpTransport::parse_url("ftp://h/x", scheme, authority, path, error));
  CHECK_FALSE(mcp::McpHttpTransport::parse_url("http:///mcp", scheme, authority, path, error));

  REQUIRE(mcp::McpHttpTransport::parse_url("http://127.0.0.1:3000/mcp", scheme, authority, path,
                                          error));
  CHECK(scheme == "http");
  CHECK(authority == "127.0.0.1:3000");
  CHECK(path == "/mcp");

  REQUIRE(mcp::McpHttpTransport::parse_url("HTTPS://Host/MCP", scheme, authority, path, error));
  CHECK(scheme == "https");
  CHECK(path == "/MCP");  // 路径大小写**不得**被规范化掉

  REQUIRE(mcp::McpHttpTransport::parse_url("http://h", scheme, authority, path, error));
  CHECK(path == "/");
}

TEST_CASE("MCP http: transport without url fails readably at open", "[mcp][http]") {
  McpServerConfig cfg;
  cfg.name = "nourl";
  cfg.transport = McpTransportKind::kHttp;
  mcp::McpHttpTransport transport(cfg);
  std::string error;
  CHECK_FALSE(transport.open(error));
  CHECK(error.find("url") != std::string::npos);
}

TEST_CASE("MCP http: dead endpoint is a readable connection failure, not a hang",
          "[mcp][http][ac12]") {
  McpServerConfig cfg;
  cfg.name = "dead";
  cfg.transport = McpTransportKind::kHttp;
  cfg.url = "http://127.0.0.1:1/mcp";
  cfg.timeout_ms = 2000;
  mcp::McpHttpTransport transport(cfg);
  std::string error;
  REQUIRE(transport.open(error));  // open 只校验/建 client，不发请求
  json msg;
  msg["jsonrpc"] = "2.0";
  msg["id"] = 1;
  msg["method"] = "initialize";
  error.clear();
  CHECK_FALSE(transport.send(msg, error));
  CHECK(!error.empty());
}

TEST_CASE("MCP sse parser: multi-line data, comments, CRLF, trailing event without blank line",
          "[mcp][http]") {
  const std::string body =
      ": keep-alive\n"
      "\n"
      "event: message\r\n"
      "data: {\"a\":\r\n"
      "data: 1}\r\n"
      "\r\n"
      "data: {\"b\":2}\n";  // 末尾没有空行：连接被直接关闭的形态
  auto parsed = mcp::parse_sse_data(body);
  REQUIRE(parsed.size() == 2);
  json first = json::parse(parsed[0]);
  CHECK(first.value("a", 0) == 1);
  json second = json::parse(parsed[1]);
  CHECK(second.value("b", 0) == 2);
}

TEST_CASE("MCP sse parser: event not terminated by a blank line is still returned",
          "[mcp][http]") {
  // server 直接关连接的形态：最后一条事件**没有**结尾空行也没有结尾换行。
  // 丢掉它就会「响应明明收到了却判定超时」—— 这是外层 flush 的承重场景。
  const std::string no_trailing = "data: {\"a\":1}\n\ndata: {\"b\":2}";
  auto parsed = mcp::parse_sse_data(no_trailing);
  REQUIRE(parsed.size() == 2);
  CHECK(json::parse(parsed[0]).value("a", 0) == 1);
  CHECK(json::parse(parsed[1]).value("b", 0) == 2);
}

TEST_CASE("MCP sse parser: empty and comment-only bodies yield nothing", "[mcp][http]") {
  CHECK(mcp::parse_sse_data("").empty());
  CHECK(mcp::parse_sse_data("\n\n\n").empty());
  CHECK(mcp::parse_sse_data(": just a comment\n\n").empty());
}
