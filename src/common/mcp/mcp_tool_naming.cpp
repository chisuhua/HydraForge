// src/common/mcp/mcp_tool_naming.cpp
// 功能描述：MCP 注册名的纯函数实现（规则与理由见同名头文件）。
// 作者：Phase 4.1 T4.2
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_tool_naming.h"

#include <cctype>
#include <cstdio>

namespace agenticdsl {
namespace mcp {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

/// FNV-1a 64：逐字节 hash，无需分配中间串。
std::uint64_t fnv1a(const std::string& text) {
  std::uint64_t hash = kFnvOffset;
  for (unsigned char byte : text) {
    hash ^= static_cast<std::uint64_t>(byte);
    hash *= kFnvPrime;
  }
  return hash;
}

std::size_t clamp_hex(std::size_t requested) {
  if (requested < 1) return 1;
  if (requested > 16) return 16;
  return requested;
}

bool allowed_char(char raw) {
  const unsigned char ch = static_cast<unsigned char>(raw);
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
         ch == '_' || ch == '-' || ch == '.';
}

std::string hex_of(std::uint64_t hash, std::size_t chars) {
  std::string full(16, '0');
  for (std::size_t i = 0; i < 16; ++i) {
    // 取**高位**优先：FNV-1a 的雪崩集中在高位，截低位会把区分度最好的位丢掉。
    const unsigned nibble = static_cast<unsigned>((hash >> (60 - 4 * i)) & 0xFu);
    full[i] = nibble < 10 ? static_cast<char>('0' + nibble)
                          : static_cast<char>('a' + (nibble - 10));
  }
  return full.substr(0, chars);
}

}  // namespace

std::string sanitize_name_part(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (char raw : text) out.push_back(allowed_char(raw) ? raw : '_');
  // 规范名不能为空（空名既不能下发也不能按名调用）⇒ 给一个稳定的占位名，
  // 而不是把空串透传出去让下游崩。
  if (out.empty()) out = "tool";
  return out;
}

std::string tool_name_hash(const std::string& server, const std::string& tool,
                          std::size_t hex_chars) {
  // 输入用 '\0' 分隔**原始**值（文件头第 3 点）：清洗是有损映射，用清洗后的串会把
  // 本来不同的 (server,tool) 塌成同一个 hash；不带分隔符则 ("a_b","c") 与 ("a","b_c")
  // 会撞同一个输入串。
  std::string joined;
  joined.reserve(server.size() + tool.size() + 1);
  joined += server;
  joined.push_back('\0');
  joined += tool;
  return hex_of(fnv1a(joined), clamp_hex(hex_chars));
}

McpAssignedName base_tool_name(const McpNameInput& input, std::size_t max_length) {
  McpAssignedName out;
  const std::string prefix = "mcp__" + sanitize_name_part(input.server) + "__";
  const std::string full = prefix + sanitize_name_part(input.tool);

  if (full.size() <= max_length) {
    out.name = full;
    return out;
  }

  // 超长：截断到「留得下 `_` + 短 hash」，再接 hash。
  // hash 必须留在**尾部**：截断段是共同前缀，区分度全靠尾部那段 hash；
  // 反过来（hash 在前）会让两个长名截断后仍然相同。
  const std::size_t hash_chars = 8;
  const std::size_t keep = max_length > hash_chars + 1 ? max_length - hash_chars - 1 : 0;
  out.name = full.substr(0, keep) + "_" + tool_name_hash(input.server, input.tool, hash_chars);
  out.hashed = true;
  if (out.name.size() > max_length) {
    // 夹紧后仍越界（max_length 给得极小）⇒ 截到一个合法前缀，不留非法长名。
    out.name = out.name.substr(0, max_length);
  }
  return out;
}

std::vector<McpAssignedName> assign_tool_names(const std::string& server,
                                              const std::vector<std::string>& tools,
                                              const std::vector<std::string>& taken,
                                              std::size_t max_length) {
  std::vector<McpAssignedName> results(tools.size());
  for (std::size_t i = 0; i < tools.size(); ++i) {
    results[i] = base_tool_name(McpNameInput{server, tools[i]}, max_length);
  }

  // 第一遍：找出**本批内部**重复的基础名。
  // ⚠️ 必须「一组同名全部加 hash」而不是「只给后来者加」：后者让结果依赖 server
  // 返回工具的顺序 ⇒ 两次启动名字会漂（审计/会话历史里的名字就对不上了）。
  for (std::size_t i = 0; i < results.size(); ++i) {
    if (!results[i].error.empty()) continue;
    for (std::size_t j = i + 1; j < results.size(); ++j) {
      if (!results[j].error.empty()) continue;
      if (results[i].name != results[j].name) continue;
      for (std::size_t hex : {std::size_t{8}, std::size_t{12}, std::size_t{16}}) {
        const std::string keep = results[i].name.substr(
            0, results[i].name.size() > hex + 1 ? results[i].name.size() - hex - 1 : 0);
        results[i].name = keep + "_" + tool_name_hash(server, tools[i], hex);
        results[j].name = keep + "_" + tool_name_hash(server, tools[j], hex);
        results[i].hashed = true;
        results[j].hashed = true;
        if (results[i].name != results[j].name) break;
      }
      if (results[i].name == results[j].name) {
        // 16 位 hex（= 完整 64 位 hash）仍相同：两个不同 (server,tool) 的前 64 位
        // FNV-1a 完全一致。此时**没有**确定性的办法区分它们 ⇒ 拒绝注册，
        // 绝不「后写覆盖前写」（那会让一个工具静默消失）。
        results[i].error = "tool name collision cannot be resolved deterministically for \"" +
                           tools[i] + "\" (hash exhausted)";
        results[j].error = "tool name collision cannot be resolved deterministically for \"" +
                           tools[j] + "\" (hash exhausted)";
      }
    }
  }

  // 第二遍：与**宿主既有工具**比对。撞已占用的名字 ⇒ 可读错误，不覆盖。
  // ⚠️ 这里**不再**用 `name_belongs_to_server` 豁免「前缀看起来像自己的名字」：
  //   宿主里完全可以有一个插件工具就叫 `mcp__fs__x`（命名空间不是访问控制），
  //   豁免会让它被静默覆盖 —— 实测症状是 `ToolRegistry` 抛 already registered
  //   或直接吃掉宿主工具。「这个占用是不是我自己上一轮注册的」由调用方判断
  //   （`register_server_tools` 通过**不把上一轮的名字放进 taken** 来表达更新语义）。
  for (std::size_t i = 0; i < results.size(); ++i) {
    if (!results[i].error.empty()) continue;
    for (const auto& occupied : taken) {
      if (occupied == results[i].name) {
        results[i].error = "refusing to overwrite existing tool \"" + results[i].name +
                           "\" (it is not registered by this MCP refresh)";
        break;
      }
    }
  }
  for (std::size_t i = 0; i < results.size(); ++i) {
    if (!results[i].error.empty()) continue;
    for (std::size_t j = i + 1; j < results.size(); ++j) {
      if (!results[j].error.empty() || results[i].name != results[j].name) continue;
      results[i].error = "duplicate MCP tool name after naming: " + results[i].name;
      results[j].error = "duplicate MCP tool name after naming: " + results[j].name;
    }
  }
  return results;
}

bool name_belongs_to_server(const std::string& registered_name, const std::string& server) {
  const std::string prefix = "mcp__" + sanitize_name_part(server) + "__";
  return registered_name.size() >= prefix.size() &&
         registered_name.compare(0, prefix.size(), prefix) == 0;
}

}  // namespace mcp
}  // namespace agenticdsl
