// src/common/mcp/mcp_client.h
// 功能描述：MCP 客户端的**协议层** —— 握手、版本协商、JSON-RPC 请求/响应匹配、tools 拉取。
//          不依赖具体 transport（只吃 `McpTransport` 抽象），因此可用环回 fake 做单测。
// 设计依据：design D2 / D3.1；硬约束 1（版本）、2（能力为空）、14（id 匹配 + 跳过通知）。
// 作者：Phase 4.1 T1.3 / T1.4
// 最后修改日期：2026-12-05
#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/mcp/mcp_transport.h"
#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

/// `initialize` 响应里客户端需要记住的部分。
struct McpServerInfo {
  std::string protocol_version;
  nlohmann::json capabilities;  ///< 原样保留（消费面只看是否声明 tools）
  std::string name;             ///< serverInfo.name
  std::string title;            ///< serverInfo.title（可选）
  std::string version;          ///< serverInfo.version
  std::string instructions;     ///< 可选，给模型的服务器使用说明
};

/// `tools/list` 里的单条工具声明（原始名，未经 D4.3 改名）。
struct McpToolDef {
  std::string name;
  std::string title;
  std::string description;
  nlohmann::json input_schema;   ///< 规范里必需；缺失 ⇒ null（注册期按降级处理）
  nlohmann::json output_schema;  ///< 可选；缺失 ⇒ null
  nlohmann::json annotations;    ///< 原样；**按不可信提示处理**（D4.4）
};

/// 客户端构造参数。**必须在命名空间作用域**：C++ 规定嵌套类的默认成员初始化器
/// 在其外层类完成之前不可用（[class.mem]），写成 `McpClient::Options` + `= {}`
/// 会让 gcc 报「could not convert brace-enclosed initializer list」。
struct McpClientOptions {
  std::string client_name = "hydraforge";
  std::string client_version = "0.1";
  /// 握手（`initialize` + `notifications/initialized`）的上限；与 tools/call 的
  /// server 级 `timeout` 分开：握手失败要**尽快**回报，不能让一个挂住的 server
  /// 把启动拖到 30s（硬约束 12 的全局 deadline 由调用方再收紧）。
  std::int64_t handshake_timeout_ms = 5000;
};

class McpClient {
 public:
  using Options = McpClientOptions;  ///< 兼容 `McpClient::Options` 写法

  explicit McpClient(std::unique_ptr<McpTransport> transport, Options options = {});

  McpClient(const McpClient&) = delete;
  McpClient& operator=(const McpClient&) = delete;

  /// 打开 transport。失败 ⇒ 可读原因（不抛）。
  std::expected<void, std::string> open();

  /// 握手（硬约束 1/2/14）：
  ///   `initialize` → 校验 `protocolVersion` ∈ 支持集 → `notifications/initialized`
  /// 版本不被支持 ⇒ **可读失败**，且**不发** `notifications/initialized`、**不发** `tools/list`。
  std::expected<McpServerInfo, std::string> handshake();

  /// 发一条带 id 的请求，返回 `result`；JSON-RPC `error` ⇒ 可读失败（硬约束 11 的协议级分支）。
  /// 读循环按 id 匹配，**跳过** notification 与 server→client request（硬约束 14）；
  /// 乱序到达的其它响应缓存到 inbox，供后续请求直接命中。
  std::expected<nlohmann::json, std::string> request(const std::string& method,
                                                     const nlohmann::json& params,
                                                     std::int64_t timeout_ms);

  /// 发一条通知（**不等响应**，硬约束 14：`notifications/initialized` 没有响应，
  /// 等它会吃掉下一条消息）。
  std::expected<void, std::string> notify(const std::string& method, const nlohmann::json& params);

  /// `tools/list`。**本期只取单页** —— 分页游标循环属 T4.1，装配（Phase 6）前不会有人
  /// 消费这个缺口；T4.1 先写 RED 用例再补循环。
  std::expected<std::vector<McpToolDef>, std::string> list_tools(std::int64_t timeout_ms);

  /// 会话被服务端终止（HTTP 404）⇒ 客户端会**自行重新握手并重试一次**（spec MUST 重新握手）。
  /// 重握手之后**工具集可能已经变了** ⇒ 装配层必须重新注册并撤销失效名。
  /// 本回调就是给装配层的确定入口（client 不持有注册表，不该自己动它）。
  using SessionResetHandler = std::function<void()>;
  void set_session_reset_handler(SessionResetHandler handler) {
    session_reset_handler_ = std::move(handler);
  }

  /// 发生过多少次「404 ⇒ 重新握手」（守卫用它断言「确实重连了，而不是没重连」）。
  int rehandshake_count() const { return rehandshake_count_; }

  bool opened() const { return opened_; }

  bool initialized() const { return initialized_; }
  const McpServerInfo& server_info() const { return server_info_; }

  void close();

 private:
  /// 取回 `id_key` 对应的响应消息（已过滤 JSON-RPC 结构错误）。
  std::expected<nlohmann::json, std::string> await_response(const std::string& id_key,
                                                            std::int64_t deadline_ms);

  /// 单次「分配 id → send → 等响应」尝试（`request()` 的重试单位）。
  std::expected<nlohmann::json, std::string> attempt(const std::string& method,
                                                     const nlohmann::json& params,
                                                     std::int64_t timeout_ms);

  std::unique_ptr<McpTransport> transport_;
  Options options_;
  std::map<std::string, nlohmann::json> inbox_;  ///< 乱序到达的、不属于当前请求的响应
  std::int64_t next_id_ = 1;
  void on_session_reset();

  bool opened_ = false;
  bool initialized_ = false;
  McpServerInfo server_info_;
  SessionResetHandler session_reset_handler_;
  int rehandshake_count_ = 0;
};

/// JSON-RPC id → 稳定可区分的键。
/// `id` 可以是 string 或 number（硬约束 14）⇒ **必须区分两种形态**，
/// 否则服务端的字符串 `"1"` 会和我们自己的数字 `1` 撞上，把响应错配给另一个请求。
std::string jsonrpc_id_key(const nlohmann::json& id);

/// 把 JSON-RPC `error` 对象格式化成可读原因（code + message + data 摘要）。
std::string format_jsonrpc_error(const nlohmann::json& error);

}  // namespace mcp
}  // namespace agenticdsl
