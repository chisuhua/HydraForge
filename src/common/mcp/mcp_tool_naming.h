// src/common/mcp/mcp_tool_naming.h
// 功能描述：MCP 工具**注册名**的纯函数（design D4.3 + 硬约束 7）。
//          之所以做成纯函数集：命名规则必须**可复现**（同输入 ⇒ 同输出），
//          且不得依赖注册顺序（否则两次启动给同一工具分到不同名字，
//          会话历史与审计里的工具名就会漂）。
//
// 交接要求「必须同时定死」的 5 点，逐条落在此处：
//  1. **hash 算法与位宽**：FNV-1a 64 位，取十六进制的**低 8 个字符**（= 高 32 位，
//     FNV-1a 的扩散集中在高位）作为短 hash；冲突时按 8 → 12 → 16 逐级**加长**，
//     加长用的是同一个 64 位值的前 N 个十六进制字符 ⇒ 仍是纯函数。
//  2. **长度阈值**：`kMaxRegisteredToolNameLength = 64`。
//     ⚠️ 取的是 **provider 侧上限**（OpenAI/DeepSeek 兼容端点的 function name ≤ 64），
//     **不是** MCP 规范对 `tools/list` 里那个名字的 SHOULD 1–128 ——
//     两个名字面不是同一个东西：规范管的是 server 内部名，我们的注册名要**下发给 provider**。
//     128 那个值只用于校验 server 自己给的名字是否越界（越界 ⇒ 也走 hash）。
//  3. **hash 输入 = 清洗前的原始 `server + '\0' + tool`**。
//     用 \0 分隔（原始名里不可能出现）⇒ `("a_b","c")` 与 `("a","b_c")` 不会撞同一个输入；
//     取清洗**前**：清洗是有损映射，用清洗后的串会把本来不同的工具塌成同一个 hash。
//  4. **不同 `(server,tool)` 得到同一短名** ⇒ **不静默覆盖**：先加长 hash；
//     16 位仍相同（即两个不同输入的前 64 位 hash 完全一致）⇒ 返回**可读错误**，
//     由调用方决定（拒绝注册），绝不后写覆盖前写。
//  5. **与宿主既有非 MCP 工具重名** ⇒ **可读错误**，不覆盖宿主工具。
//     同一 `(server,tool)` 的**重复注册**（重握手后刷新工具集）⇒ 允许，视为更新。
//
// 设计依据：design D4.3；作者：Phase 4.1 T4.2
// 最后修改日期：2026-12-05
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace agenticdsl {
namespace mcp {

/// provider 侧的注册名上限（见文件头第 2 点）。
inline constexpr std::size_t kMaxRegisteredToolNameLength = 64;

/// MCP 规范对 server 自报名字的 SHOULD 上限（design D4.3）。超它也要走 hash。
inline constexpr std::size_t kSpecRecommendedNameLength = 128;

/// 一个待注册工具的命名输入。
struct McpNameInput {
  std::string server;  ///< 配置里的 server 名（原始，未清洗）
  std::string tool;    ///< server 自报的工具名（原始，未清洗）
};

/// 命名结果：最终名 + 是否发生了截断/hash + 失败原因。
struct McpAssignedName {
  std::string name;
  bool hashed = false;  ///< true ⇒ 追加了 hash 后缀（截断或冲突）
  std::string error;    ///< 非空 ⇒ 该名字**无法**安全分配（不得注册）
};

/// 字符白名单清洗：只保留 `A-Z a-z 0-9 _ - .`，其余（含空格/逗号/非 ASCII）→ `_`。
/// 空输入 ⇒ "tool"（规范名不能为空，空名无法调用）。
std::string sanitize_name_part(const std::string& text);

/// 短 hash 十六进制（FNV-1a 64，输入 = server + '\0' + tool，**原始**值）。
/// `hex_chars` ∈ {8, 12, 16}；其它值按 [1,16] 夹紧。
std::string tool_name_hash(const std::string& server, const std::string& tool,
                          std::size_t hex_chars = 8);

/// 单工具的基础名（不查冲突）：`mcp__<server>__<tool>`，已清洗、必要时截断+hash。
/// 纯函数：同一输入恒得同一输出（守卫 T4.6③ 断言这点）。
McpAssignedName base_tool_name(const McpNameInput& input,
                              std::size_t max_length = kMaxRegisteredToolNameLength);

/// **整批**分配名字（顺序无关：同名的一组**全部**加 hash，而不是只给后来者加）。
/// `taken` = 宿主里已被占用的名字（非 MCP 工具）⇒ 撞上即写 `error`，不覆盖。
/// 返回与 `inputs` 等长、同序。
std::vector<McpAssignedName> assign_tool_names(const std::string& server,
                                              const std::vector<std::string>& tools,
                                              const std::vector<std::string>& taken,
                                              std::size_t max_length =
                                                  kMaxRegisteredToolNameLength);

/// 判断一个已注册名是否属于某个 `(server, tool)` —— 用于「重握手后撤销失效名」：
/// 只有**本 server 的 MCP 名**才允许被 MCP 覆盖/注销，宿主工具永不动。
bool name_belongs_to_server(const std::string& registered_name, const std::string& server);

}  // namespace mcp
}  // namespace agenticdsl
