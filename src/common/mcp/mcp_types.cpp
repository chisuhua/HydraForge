// src/common/mcp/mcp_types.cpp
// 功能描述：MCP 值类型的少量非内联实现（exposure 允许集合的解析与打印）。
//          设计依据：design D5 + 硬约束 8c。
// 作者：Phase 4.1 T1.1
// 最后修改日期：2026-12-05
#include "common/mcp/mcp_types.h"

namespace agenticdsl {
namespace mcp {

bool parse_server_exposure(const std::string& text, ToolExposure& out, std::string& error) {
  // 硬约束 8c：允许集合**只有** model_only / hidden。
  // direct / deferred 会让工具走 `coordinator_backend.cpp` 的 `!= kModelOnly` 分支
  // （缺省 `return true` 放行）⇒ 绕过审批门，与 design D4.4 规则 3 和 spec
  // 「注解 MUST NOT 让审批要求变松」直接冲突 ⇒ 这里**可读拒绝**，不静默改成 model_only：
  // 静默改写会让配置作者以为自己的 `direct` 生效了。
  if (text == "model_only") {
    out = ToolExposure::kModelOnly;
    return true;
  }
  if (text == "hidden") {
    out = ToolExposure::kHidden;
    return true;
  }
  error = "server exposure \"" + text +
          "\" is not allowed for MCP tools (permitted: model_only, hidden); "
          "direct/deferred would bypass the approval gate";
  return false;
}

const char* exposure_to_string(ToolExposure exposure) {
  switch (exposure) {
    case ToolExposure::kDirect: return "direct";
    case ToolExposure::kDeferred: return "deferred";
    case ToolExposure::kHidden: return "hidden";
    case ToolExposure::kModelOnly: return "model_only";
  }
  return "unknown";
}

}  // namespace mcp
}  // namespace agenticdsl
