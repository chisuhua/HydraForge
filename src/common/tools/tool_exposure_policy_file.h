// src/common/tools/tool_exposure_policy_file.h
// 工具暴露度策略的**文件加载**（1.4b2）—— 宿主级策略来源。
//
// 文件位置（默认）：`$HOME/.hydraforge/tools.json`
//
// 格式：
// ```json
// {
//   "version": 1,
//   "tools": { "fs/read": {"exposure": "deferred"}, "shell/*": {"exposure": "hidden"} },
//   "exclude": ["internal/*"]
// }
// ```
// 语义：
//  - `tools` 的键 = 工具名或前缀（`*` 结尾）；值里的 `exposure` ∈ {direct, deferred, hidden}；
//    **按 JSON 对象中的出现顺序**解析，后出现的规则覆盖先出现的。
//  - `exclude` = 排除名单（名字或前缀）⇒ 视同 hidden。
//  - 未知顶层键**忽略**（前向兼容）；`version` ≠ 1 ⇒ 报错。
//
// 失败语义：**非法 JSON / 非法 exposure / 不支持的 version ⇒ ok=false + error**
// （不静默忽略：策略文件是用户显式写的，静默忽略会让「以为生效了」与「实际没生效」不一致）。
#pragma once

#include "agenticdsl/contract/tool_exposure_policy.h"

#include <string>

namespace agenticdsl {

struct ToolExposurePolicyLoadResult {
  bool ok = true;              ///< false ⇒ 文件存在但内容非法（调用方应 fail-fast）
  bool file_exists = false;    ///< 文件不存在（⇒ 空策略，非错误）
  ToolExposurePolicy policy;   ///< 解析出的策略（file_exists=false 时为空）
  std::string error;           ///< 可读错误（ok=false 时非空）
};

/// @brief 从 JSON 文件加载暴露度策略。文件不存在 ⇒ ok=true + file_exists=false + 空策略。
ToolExposurePolicyLoadResult load_tool_exposure_policy_file(const std::string& path);

/// @brief 默认策略文件路径：`$HOME/.hydraforge/tools.json`（HOME 未设置 ⇒ 空串）。
std::string default_tool_exposure_policy_path();

}  // namespace agenticdsl
