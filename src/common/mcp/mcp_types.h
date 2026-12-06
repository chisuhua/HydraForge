// src/common/mcp/mcp_types.h
// 功能描述：MCP 客户端的公共值类型 —— server 级配置、配置加载结果、协议口径常量。
//          设计依据：openspec/changes/2026-12-04-phase4-mcp-client design D2 / D5。
// 治理口径（硬约束 8c）：server 级 `exposure` 的**允许集合只有两档** ——
//   `model_only` / `hidden`。`direct` / `deferred` 会绕过审批门
//   （`src/common/tools/coordinator_backend.cpp:106-111` 的 `!= kModelOnly` 分支走
//   `host_callback_`，缺省 `return true` 放行），与 design D4.4 规则 3 +
//   spec「注解 MUST NOT 让审批要求变松」冲突 ⇒ 加载期**可读拒绝**，不得静默降级。
// 作者：Phase 4.1 T1.1
// 最后修改日期：2026-12-05
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "common/policy/execution_policy.h"  // ToolExposure

namespace agenticdsl {
namespace mcp {

/// 协议口径：本期**只支持**该修订（硬约束 1）。
/// 服务端回其它版本 ⇒ 断开并给可读原因，不静默降级（design D2）。
inline constexpr const char* kProtocolVersion = "2025-11-25";

/// 支持的协议版本集合。本期只有一个元素，但**按集合判定**：
/// 版本协商返回的是「服务端支持的版本」，判定语义是「∈ 支持集」而非「== 我发的那个」。
inline constexpr const char* const kSupportedProtocolVersions[] = {kProtocolVersion};

/// 是否属于客户端支持的协议修订。
inline bool is_supported_protocol_version(const std::string& version) {
  for (const char* supported : kSupportedProtocolVersions) {
    if (version == supported) return true;
  }
  return false;
}

/// `tools/list` 的分页防护（硬约束 6）：server 重复回同一 cursor 不得死循环。
inline constexpr int kMaxToolListPages = 64;

/// stdio 单行字节上限（硬约束 15）：防无界缓冲把宿主 OOM。
/// 取 8 MiB —— 低于该值的合法消息不受影响；超限 ⇒ 判帧错误并断开（不静默截断，
/// 截断会把半条 JSON 交给解析器，症状比断开更难诊断）。
inline constexpr std::size_t kMaxStdioLineBytes = 8u * 1024u * 1024u;

/// HTTP 响应体字节上限（硬约束 15 的 HTTP 半边）：同样防无界缓冲把宿主 OOM。
/// 与 `kMaxStdioLineBytes` 数值相同但**语义不同**：stdio 限的是**单条消息**，
/// HTTP 限的是**整个响应体**（一个响应体里可能含多条 SSE 事件）。
/// ⚠️ httplib 自带的默认上限是 100 MB —— 那不是本仓的边界（一次响应吃 100 MB
/// 仍然能把宿主拖垮），所以这里显式设成 8 MiB。
inline constexpr std::size_t kMaxHttpBodyBytes = 8u * 1024u * 1024u;

enum class McpTransportKind { kStdio, kHttp };

/// server 级配置（design D5 表）。
struct McpServerConfig {
  std::string name;                                ///< 配置里的键；参与工具命名
  bool enabled = true;                             ///< false ⇒ 不启动、不拉工具、不报错
  McpTransportKind transport = McpTransportKind::kStdio;

  // === stdio ===
  std::string command;                             ///< 可执行文件
  std::vector<std::string> args;                   ///< 参数（不含 argv[0]）
  std::vector<std::pair<std::string, std::string>> env;  ///< 追加到继承环境
  std::string cwd;                                 ///< 空 ⇒ 沿用宿主 cwd

  // === Streamable HTTP ===
  std::string url;                                 ///< 单一端点
  std::vector<std::pair<std::string, std::string>> headers;  ///< 附加请求头

  // === 治理 ===
  int timeout_ms = 30000;                          ///< 单次 tools/call 上限
  /// **只能是** kModelOnly / kHidden（8c）；加载期已校验，运行期再兜一次。
  ToolExposure exposure = ToolExposure::kModelOnly;
};

struct McpConfig {
  std::vector<McpServerConfig> servers;
};

/// 配置加载结果。形态对齐先例 `ToolExposurePolicyLoadResult`
/// （`src/common/tools/tool_exposure_policy_file.h`）：文件不存在 ≠ 错误。
struct McpConfigLoadResult {
  bool ok = true;
  bool file_exists = false;
  McpConfig config;
  std::string error;                                ///< ok=false 时非空
};

/// `exposure` 字符串 → 枚举，**只接受允许集合**（8c）。
/// 不接受的取值（含 `direct` / `deferred` / 未知词）⇒ false + 可读原因。
bool parse_server_exposure(const std::string& text, ToolExposure& out, std::string& error);

/// 枚举 → 配置文件的写法（诊断输出用）。
const char* exposure_to_string(ToolExposure exposure);

}  // namespace mcp
}  // namespace agenticdsl
