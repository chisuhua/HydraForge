// src/common/mcp/mcp_config.cpp
// 功能描述：`$HOME/.hydraforge/mcp.json` 的加载与校验（4.1 全局配置）
//          + **项目级** `<项目根>/.hydraforge/mcp.json`（4.4：路径 / 相对路径归一 / 合并）。
//          形态先例：src/common/tools/tool_exposure_policy_file.cpp。
// 作者：Phase 4.1 T1.2 · Phase 4.4 T1.2
// 最后修改日期：2026-12-08
#include "common/mcp/mcp_config.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace agenticdsl {
namespace mcp {
namespace {

std::string env_home_path(const char* file_name) {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') return {};
  return (std::filesystem::path(home) / ".hydraforge" / file_name).string();
}

/// 读一个字符串数组字段（缺失 ⇒ 空；类型不符 ⇒ false + 原因）。
bool read_string_array(const nlohmann::json& node, const std::string& key,
                       std::vector<std::string>& out, const std::string& where,
                       std::string& error) {
  if (!node.contains(key)) return true;
  if (!node[key].is_array()) {
    error = where + ": '" + key + "' must be an array of strings";
    return false;
  }
  for (const auto& item : node[key]) {
    if (!item.is_string()) {
      error = where + ": '" + key + "' must contain only strings";
      return false;
    }
    out.push_back(item.get<std::string>());
  }
  return true;
}

/// 读一个 {string: string} 映射字段，保留键的字典序（确定性）。
bool read_string_map(const nlohmann::json& node, const std::string& key,
                     std::vector<std::pair<std::string, std::string>>& out,
                     const std::string& where, std::string& error) {
  if (!node.contains(key)) return true;
  if (!node[key].is_object()) {
    error = where + ": '" + key + "' must be an object of string values";
    return false;
  }
  for (auto it = node[key].begin(); it != node[key].end(); ++it) {
    if (!it.value().is_string()) {
      error = where + ": " + key + "." + it.key() + " must be a string";
      return false;
    }
    out.emplace_back(it.key(), it.value().get<std::string>());
  }
  return true;
}

bool parse_server(const std::string& origin, const std::string& name, const nlohmann::json& node,
                  McpServerConfig& out, std::string& error) {
  const std::string where = origin + ": servers." + name;
  if (name.empty()) {
    error = origin + ": server name must not be empty";
    return false;
  }
  if (!node.is_object()) {
    error = where + " must be an object";
    return false;
  }

  out.name = name;

  if (node.contains("enabled")) {
    if (!node["enabled"].is_boolean()) {
      error = where + ": 'enabled' must be a boolean";
      return false;
    }
    out.enabled = node["enabled"].get<bool>();
  }

  std::string type = "stdio";
  if (node.contains("type")) {
    if (!node["type"].is_string()) {
      error = where + ": 'type' must be a string (stdio | http)";
      return false;
    }
    type = node["type"].get<std::string>();
  }
  if (type == "stdio") {
    out.transport = McpTransportKind::kStdio;
  } else if (type == "http") {
    out.transport = McpTransportKind::kHttp;
  } else {
    error = where + ": unsupported transport type \"" + type + "\" (permitted: stdio, http)";
    return false;
  }

  if (!read_string_array(node, "args", out.args, where, error)) return false;
  if (!read_string_map(node, "env", out.env, where, error)) return false;
  if (!read_string_map(node, "headers", out.headers, where, error)) return false;

  if (node.contains("command")) {
    if (!node["command"].is_string()) {
      error = where + ": 'command' must be a string";
      return false;
    }
    out.command = node["command"].get<std::string>();
  }
  if (node.contains("cwd")) {
    if (!node["cwd"].is_string()) {
      error = where + ": 'cwd' must be a string";
      return false;
    }
    out.cwd = node["cwd"].get<std::string>();
  }
  if (node.contains("url")) {
    if (!node["url"].is_string()) {
      error = where + ": 'url' must be a string";
      return false;
    }
    out.url = node["url"].get<std::string>();
  }

  // timeout = **秒**（design D5 表），映射到 ToolMetadata::timeout_ms。
  if (node.contains("timeout")) {
    if (!node["timeout"].is_number_integer()) {
      error = where + ": 'timeout' must be an integer number of seconds";
      return false;
    }
    const long long seconds = node["timeout"].get<long long>();
    if (seconds <= 0 || seconds > 24 * 60 * 60) {
      error = where + ": 'timeout' must be within (0, 86400] seconds, got " +
              std::to_string(seconds);
      return false;
    }
    out.timeout_ms = static_cast<int>(seconds * 1000);
  }

  std::string exposure_text = "model_only";
  if (node.contains("exposure")) {
    if (!node["exposure"].is_string()) {
      error = where + ": 'exposure' must be a string";
      return false;
    }
    exposure_text = node["exposure"].get<std::string>();
  }
  // 硬约束 8c：越界取值 ⇒ 整份配置可读拒绝（不是跳过这个 server）。
  // 理由：配置作者写的是 `direct`，静默丢掉整个 server 同样会让「以为生效」
  // 与「实际没生效」不一致；fail-fast 才有机会被修。
  if (!parse_server_exposure(exposure_text, out.exposure, error)) {
    error = where + ": " + error;
    return false;
  }

  // transport 必需字段（enabled=false 的 server 不启动 ⇒ 不必校验其参数）。
  if (out.enabled) {
    if (out.transport == McpTransportKind::kStdio && out.command.empty()) {
      error = where + ": stdio server requires a non-empty 'command'";
      return false;
    }
    if (out.transport == McpTransportKind::kHttp && out.url.empty()) {
      error = where + ": http server requires a non-empty 'url'";
      return false;
    }
  }
  return true;
}

}  // namespace

std::string default_mcp_config_path() { return env_home_path("mcp.json"); }

std::string project_mcp_config_path(const std::filesystem::path& project_root) {
  return (project_root / ".hydraforge" / "mcp.json").string();
}

namespace {
// 相对路径归一（**只**用于项目级配置；全局配置不经过它 —— 见 design D3 / tasks T1.3）。
//
// 为什么在**加载期**归一而不是在 transport 里解析：
//   transport 拿到的是绝对路径 ⇒ transport 层零改动 ⇒ 4.1 的行为逐字节不变。
// 规则（design D3 表）：
//   command —— 含 '/' 且非绝对 ⇒ 相对项目根；**裸名**原样不动
//              （`posix_spawn` 不查 PATH ⇒ 裸名必然失败；不静默改写，
//                否则「以为生效」与「实际没生效」又不一致了）。
//   cwd —— 缺省 ⇒ 项目根（项目级 server 默认在项目里跑 ⇒ 配置自包含）；
//          相对 ⇒ 相对项目根；绝对 ⇒ 原样。
void resolve_project_relative_paths(McpConfig& config,
                                    const std::filesystem::path& project_root) {
  for (auto& server : config.servers) {
    if (server.transport != McpTransportKind::kStdio) continue;  // http 无路径概念
    if (!server.command.empty() &&
        server.command.find('/') != std::string::npos &&
        !std::filesystem::path(server.command).is_absolute()) {
      server.command = (project_root / server.command).lexically_normal().string();
    }
    if (server.cwd.empty()) {
      server.cwd = project_root.string();
    } else if (!std::filesystem::path(server.cwd).is_absolute()) {
      server.cwd = (project_root / server.cwd).lexically_normal().string();
    }
  }
}
}  // namespace

McpConfigLoadResult parse_mcp_config(const nlohmann::json& root, const std::string& origin) {
  McpConfigLoadResult out;
  const std::string at = origin.empty() ? std::string("mcp.json") : origin;

  if (!root.is_object()) {
    out.ok = false;
    out.error = at + ": root must be an object";
    return out;
  }

  if (root.contains("version")) {
    if (!root["version"].is_number_integer()) {
      out.ok = false;
      out.error = at + ": 'version' must be an integer";
      return out;
    }
    const int version = root["version"].get<int>();
    if (version != 1) {
      out.ok = false;
      out.error = at + ": unsupported version " + std::to_string(version) + " (supported: 1)";
      return out;
    }
  }

  if (!root.contains("servers")) return out;  // 没有 servers 段 ⇒ 空配置（非错误）
  if (!root["servers"].is_object()) {
    out.ok = false;
    out.error = at + ": 'servers' must be an object keyed by server name";
    return out;
  }

  for (auto it = root["servers"].begin(); it != root["servers"].end(); ++it) {
    McpServerConfig server;
    std::string error;
    if (!parse_server(at, it.key(), it.value(), server, error)) {
      out.ok = false;
      out.error = error;
      return out;
    }
    out.config.servers.push_back(std::move(server));
  }
  return out;
}

McpConfigLoadResult load_mcp_config_file(const std::string& path) {
  McpConfigLoadResult out;
  if (path.empty()) return out;  // 无路径 ⇒ 无配置（硬约束 13：零影响，非错误）

  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    return out;  // 文件不存在 ⇒ 空配置、不 spawn、不注册、不报错
  }
  out.file_exists = true;

  std::ifstream in(path);
  if (!in.is_open()) {
    out.ok = false;
    out.error = "mcp config: cannot open " + path;
    return out;
  }

  nlohmann::json root;
  try {
    in >> root;
  } catch (const std::exception& e) {
    out.ok = false;
    out.error = "mcp config: invalid JSON in " + path + ": " + e.what();
    return out;
  }

  // ⚠️ 必须回填 file_exists：parse_mcp_config 返回的是**新构造**的结果对象，
  // 直接 return 会把上面置好的 true 丢掉 ⇒ 调用方看到的「文件不存在」与
  // 「文件存在但没有 servers 段」变成同一形态（两者处置不同：后者可提示配置已生效）。
  McpConfigLoadResult parsed = parse_mcp_config(root, path);
  parsed.file_exists = true;
  return parsed;
}

McpConfigLoadResult load_project_mcp_config_file(const std::filesystem::path& project_root) {
  McpConfigLoadResult result = load_mcp_config_file(project_mcp_config_path(project_root));
  // ⚠️ 只在**加载成功**时归一：文件不存在（零影响）或解析失败（可读拒绝）都不该被"修正"。
  // ⚠️ 失败路径**不**归一，且 `config` **不保证为空**（解析器逐个 push，出错早返回 ⇒
  //    可能含**部分**已解析项）⇒ 调用方 MUST 先判 `ok` 再用 `config`。
  if (!result.ok || !result.file_exists) return result;
  resolve_project_relative_paths(result.config, project_root);
  return result;
}

McpConfig merge_mcp_configs(const McpConfig& base, const McpConfig& overlay,
                             std::vector<std::string>* overridden) {
  McpConfig merged = base;
  for (const auto& incoming : overlay.servers) {
    bool replaced = false;
    for (auto& existing : merged.servers) {
      if (existing.name != incoming.name) continue;
      // 整条替换（**不是**字段级 merge）：项目级没写的字段不继承全局的
      // —— 否则「半继承」既不可测也不可解释（design D2）。
      existing = incoming;
      replaced = true;
      // 被取代的名字必须**可见**（宿主据此打诊断）⇒ 否则「用户级的 server 被项目级
      // 顶掉了」与「用户级本来就没配」在输出上无法区分（critic SHOULD_FIX 1）。
      if (overridden != nullptr) overridden->push_back(incoming.name);
      break;
    }
    if (!replaced) merged.servers.push_back(incoming);
  }
  // 确定性：按 server 名字典序（与 4.1 的「解析顺序 = 键的字典序」同口径）。
  std::sort(merged.servers.begin(), merged.servers.end(),
            [](const McpServerConfig& a, const McpServerConfig& b) { return a.name < b.name; });
  if (overridden != nullptr) {
    std::sort(overridden->begin(), overridden->end());
  }
  return merged;
}

}  // namespace mcp
}  // namespace agenticdsl
