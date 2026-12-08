// src/common/mcp/mcp_config.h
// 功能描述：MCP server 配置的**文件加载**（4.1 全局配置 + **4.4 项目级配置**）。
// 文件位置：
//   - 全局（默认）：`$HOME/.hydraforge/mcp.json`
//   - 项目级（4.4）：`<项目根>/.hydraforge/mcp.json`（**项目根** = `trust::find_project_root`
//     定义的「最近含 `.git` 的目录」；加载项目级配置**是宿主的权限决定** —— core 不读
//     `trust.json`、不做信任判定）。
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
//
// ⚠️ **`command` 的路径语义**：`posix_spawn`（**不是** `posix_spawnp`）**不查 PATH**
//   ⇒ 裸命令名（如 `"npx"`）会失败；写相对或绝对路径。
//   项目级配置里的相对路径按**项目根**解析（见 `load_project_mcp_config_file`），
//   全局配置的相对路径维持现状（相对进程 cwd）。
//
// 作者：Phase 4.1 T1.2 · Phase 4.4 T1.2
// 最后修改日期：2026-12-08
#pragma once

#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

/// 默认（全局）配置路径：`$HOME/.hydraforge/mcp.json`（HOME 未设置 ⇒ 空串 ⇒ 空配置）。
std::string default_mcp_config_path();

/// 项目级配置路径：`<project_root>/.hydraforge/mcp.json`（4.4）。
std::string project_mcp_config_path(const std::filesystem::path& project_root);

/// 从 JSON 文件加载 server 配置。文件不存在 ⇒ ok=true + file_exists=false + 空配置。
McpConfigLoadResult load_mcp_config_file(const std::string& path);

/// 从 JSON 文本加载（供测试与内联配置复用，避免为了测解析而造文件）。
McpConfigLoadResult parse_mcp_config(const nlohmann::json& root, const std::string& origin);

/// 加载**项目级**配置（4.4）：路径 = `<project_root>/.hydraforge/mcp.json`，
/// 且**相对路径按 project_root 归一**（`command` 含 `/` 且非绝对者、`cwd` 缺省/相对者）。
/// 文件不存在 ⇒ ok=true + file_exists=false（零影响）；解析失败 ⇒ ok=false + 可读原因。
///
/// ⚠️ 本函数**不**做任何信任判断 —— 「能不能加载」是宿主的权限边界（design D1）。
McpConfigLoadResult load_project_mcp_config_file(const std::filesystem::path& project_root);

/// 合并全局 + 项目级配置（4.4 / design D2）：
/// **同名 server ⇒ overlay 整条替换 base**（不是字段级 merge）；
/// 异名 ⇒ 并集；输出按 server 名字典序（确定性）。
/// 纯函数（无 IO、无全局状态）。
McpConfig merge_mcp_configs(const McpConfig& base, const McpConfig& overlay);

}  // namespace mcp
}  // namespace agenticdsl
