// src/common/mcp/mcp_registry.h
// 功能描述：把 MCP server 声明的工具注册进**宿主** `IToolRegistry`（design D4.1 / D4.2 / D4.4）。
//          核心主张：**不新造治理通道** —— 进宿主表之后，声明集 / schema 校验 / 审批 /
//          hook / 审计 / 输出截断全部自动生效（它们本来就走 ToolCoordinator 管道）。
//
// 硬约束 8b（审批门**怎么才算真的生效**）：
//   ⚠️ 范围限定：这条**只在 `CoordinatorBackend` 这条执行路径上**成立，
//   **不是**跨实现的保证 —— 裸 `ToolCoordinator`（`src/common/tools/tool_coordinator.h:75-77`）
//   只收**一个** `ApprovalCallback`、**没有** exposure 分支 ⇒ 同一种 `kModelOnly` 工具
//   接在「裸 Coordinator + 放行回调」上**会被执行**（实测由
//   `tests/test_mcp_tool_registry.cpp` 的 `MCP governance boundary` 两 SECTION 对照钉住）。
//   demo 自己就两条路径并存（harness 走 Backend=拒绝、command/DSL 走裸 Coordinator=放行）。
//   ⇒ 接入新宿主时必须**先看它用哪条路径**，不要把「设了 kModelOnly」当成一定过审批门。
//   依据：`src/common/tools/coordinator_backend.cpp:106-111`：只有 `kModelOnly` 走 `gate_`
//   （`!gate_ || call == nullptr` ⇒ `return false` **默认拒绝**）；其余档位一律走
//   `host_callback_`，缺省 `return true`（**放行**）。
//   ⇒ 单设 `ToolMetadata::approval` **不产生 fail-closed**，不能作为「审批门生效」的凭证
//     （它只喂 `IExecutionPolicy::requires_approval`，最终仍落到同一个 `host_callback_`）。
//   本文件因此**强制**：注册用的 exposure 只从 config 取（config 加载期已限定
//   只允许 model_only / hidden，见 mcp_types.cpp），且这里再兜一次，
//   绝不把 direct/deferred 写进 MCP 工具的元数据。
//
// 硬约束 8（注解按不可信提示，**只收紧不放松**）：
//   缺 `destructiveHint` ⇒ destructive=true；缺 `openWorldHint` ⇒ open_world=true；
//   缺 `readOnlyHint` ⇒ read_only=false。
//   ⚠️ `readOnlyHint=true` **不**把 `category` 降级成 `ReadOnly`：那会**放松**层级门禁
//     （`src/common/policy/layer_profile.cpp:44` 的 Thinking 只允许 ReadOnly）。
//     MCP 工具是外部 API 调用 ⇒ `category` 恒 `Network`，只读性只体现在 `read_only` 标志上。
//
// 作者：Phase 4.1 T4.3 / T4.4 / T4.5
// 最后修改日期：2026-12-05
#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "agenticdsl/contract/itool_registry.h"
#include "common/mcp/mcp_client.h"
#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

/// 发起一次 `tools/call` 的注入点（由装配层提供，指向某个 `McpClient`）。
/// 返回 JSON-RPC 的 `result` 对象，或可读错误（硬约束 11 的协议级分支）。
using McpRequestFn = std::function<std::expected<nlohmann::json, std::string>(
    const std::string& method, const nlohmann::json& params, std::int64_t timeout_ms)>;

/// 一次注册的结果。
struct McpRegistrationResult {
  std::vector<std::string> registered;                        ///< 最终注册名
  std::vector<std::string> unregistered;                      ///< 本轮失效、已注销的名字
  std::vector<std::pair<std::string, std::string>> failed;    ///< <remote tool, 原因>
  /// server 自报名超出规范 SHOULD 上限（`kSpecRecommendedNameLength`）等**不致命**诊断。
  /// 为什么是返回值而不是只打日志：只落日志的话 CI 上没人看得见（同 `extract_call_content`
  /// 的 `warnings` 口径），这条诊断就会退化成没人负责的装饰。
  std::vector<std::string> notes;
  std::map<std::string, std::string> remote_by_registered;    ///< 注册名 → server 原始工具名

  /// 注册名 → 原始工具名（handler 调用时用；命名是有损的，必须留着这张表）。
  std::string remote_for(const std::string& registered) const {
    auto it = remote_by_registered.find(registered);
    return it == remote_by_registered.end() ? std::string() : it->second;
  }
};

/// 由 MCP 注解算出四个收紧标志（design D4.4）。纯函数 ⇒ 可单测。
/// `annotations` 可能是 null / 缺字段 / 类型不符（server 不可信 ⇒ 任何形态都不能崩）。
struct McpAnnotationFlags {
  bool read_only = false;
  bool destructive = true;   ///< 缺省**收紧**
  bool idempotent = false;
  bool open_world = true;    ///< 缺省**收紧**
  std::vector<std::string> notes;  ///< 类型不符等诊断（不静默按 false 处理）
};
McpAnnotationFlags annotations_from_json(const nlohmann::json& annotations);

/// 构造 MCP 工具的元数据（D4.2 映射 + 8b exposure + D4.4 收紧）。
/// `assigned_name` 来自 mcp_tool_naming（已清洗/已 hash）。
ToolMetadata build_mcp_tool_metadata(const McpServerConfig& config, const McpToolDef& tool,
                                    const std::string& assigned_name);

/// 注册（并按需撤销旧名）。
/// @param previously 上一轮该 server 注册的 `注册名 → 原始名`（重握手后刷新工具集用）；
///                   本轮不再出现的名字会被 `unregister_tool_function` 撤销。
/// @param request    `tools/call` 的注入点（Phase 5 的往返与错误分层走它）。
/// 说明：`hidden` 档的工具**照样注册**（registry 是事实源），由声明集负责不外泄 ——
///       撤销/覆盖判定都必须看得见它，否则 `hidden` 工具在下一轮会留成孤儿名。
McpRegistrationResult register_server_tools(IToolRegistry& registry, const McpServerConfig& config,
                                           const std::vector<McpToolDef>& tools,
                                           const McpRegistrationResult& previously,
                                           McpRequestFn request);

/// 结果转换（design D6 / 硬约束 10）：`content[]` 取 text 块拼接；
/// 非文本块忽略 **+ WARN**；`structuredContent` 以 JSON 字符串附在尾部。
/// 纯函数 ⇒ 可单测。`warnings` 收集给调用方（测试断言「确实告警了」而不是只看日志）。
struct McpContentExtraction {
  std::string text;
  std::size_t ignored_blocks = 0;
  std::vector<std::string> warnings;
};
McpContentExtraction extract_call_content(const nlohmann::json& call_result);

/// 参数还原（design D6 / 硬约束 9）：宿主传来的是**字符串**形态
/// （`IToolRegistry::call_tool_json` 会把非字符串值 `.dump()`，见 itool_registry.h:98-106 的
/// type-loss 警告）⇒ 逐值 `json::parse` 还原，失败按原字符串送出。
/// 纯函数 ⇒ 可单测（T5.4①：整数到 server 端仍是整数）。
nlohmann::json restore_arguments(const std::unordered_map<std::string, std::string>& args);

}  // namespace mcp
}  // namespace agenticdsl
