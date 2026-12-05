// src/common/mcp/mcp_config.h
// 功能描述：MCP server 配置的**文件加载**（4.1 只做全局配置）。
// 文件位置（默认）：`$HOME/.hydraforge/mcp.json`
//   —— 项目级 `.hydraforge/mcp.json` 属 **4.4**（依赖项目信任），本期不做。
// 形态先例：`src/common/tools/tool_exposure_policy_file.cpp`。
//
// 格式：
// ```json
// {
//   "version": 1,
//   "servers": {
//     "fs": { "type": "stdio", "command": "npx", "args": ["-y", "server-fs", "/tmp"],
//             "env": {"K": "V"}, "cwd": "/tmp", "timeout": 30,
//             "enabled": true, "exposure": "model_only" },
//     "api": { "type": "http", "url": "http://127.0.0.1:3000/mcp",
//              "headers": {"Authorization": "Bearer ..."}, "exposure": "hidden" }
//   }
// }
// ```
// 语义：
//  - `servers` = 对象，键 = server 名（参与工具命名）；解析顺序 = **键的字典序**
//    （`nlohmann::json` 的对象后端是 `std::map`，不是插入序）⇒ 确定性可复现，
//    但配置文件里的书写顺序**不**影响启动顺序（要控制顺序请给 server 起有前缀的名）。
//  - `type` ∈ {stdio, http}，缺省 stdio。
//  - `timeout` = **秒**（正整数），映射到 `ToolMetadata::timeout_ms`。
//  - `exposure` ∈ {model_only, hidden}（硬约束 8c）；`direct`/`deferred`/未知 ⇒ 可读拒绝。
//  - 未知顶层键**忽略**（前向兼容）；`version` ≠ 1 ⇒ 报错。
// 失败语义：文件不存在 ⇒ 空配置、零影响（硬约束 13）；
//          JSON 损坏 / 字段非法 / exposure 越界 ⇒ ok=false + 可读原因（不静默忽略：
//          「以为生效了」与「实际没生效」必须可区分）。
// 作者：Phase 4.1 T1.2
// 最后修改日期：2026-12-05
#pragma once

#include <string>

#include <nlohmann/json.hpp>

#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

/// 默认配置路径：`$HOME/.hydraforge/mcp.json`（HOME 未设置 ⇒ 空串 ⇒ 空配置）。
std::string default_mcp_config_path();

/// 从 JSON 文件加载 server 配置。文件不存在 ⇒ ok=true + file_exists=false + 空配置。
McpConfigLoadResult load_mcp_config_file(const std::string& path);

/// 从 JSON 文本加载（供测试与内联配置复用，避免为了测解析而造文件）。
McpConfigLoadResult parse_mcp_config(const nlohmann::json& root, const std::string& origin);

}  // namespace mcp
}  // namespace agenticdsl
