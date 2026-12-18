// include/agenticdsl/contract/iturn_provider_tool_call_delta.h
// 功能描述：harness turn 体 provider 的**可选** tool_call 进度回调契约（L3）。
//
// 存在理由：`harness.tool_call.delta` 总线事件（`coding-agent-toolcall-delta-progress`）
// 需要 provider 在参数生成期间把 tool_call 片段实时上报；既有 `ITurnProvider` 的
// `generate_stream` 只承载文本 delta（`TurnStreamCallback`），且 `illm_turn.h` ∈
// `PDK_CONTRACT_DEPS`（发布面）⇒ 不改既有签名，改用**独立可选接口**（先例：
// `itool_registry_streaming.h`）。
//
// ⚠️ **本头不进 `PDK_CONTRACT_DEPS`**：可选扩展点；未实现者零行为变化（调用方用
//    `dynamic_cast` 探测）。
#ifndef AGENTICDSL_CONTRACT_ITURN_PROVIDER_TOOL_CALL_DELTA_H
#define AGENTICDSL_CONTRACT_ITURN_PROVIDER_TOOL_CALL_DELTA_H

#include <functional>
#include <string>

namespace agenticdsl {

/// 一个 tool_call 参数片段（原始 delta，不聚合不重组）。
struct ToolCallDelta {
  int index = 0;                ///< tool_call 槽位索引
  std::string arguments_delta;  ///< 原始 arguments 片段（可空串）
  std::string tool_call_id;     ///< 可空（首片可能缺席）
  std::string name;             ///< 可空（首片给一次即可）
};

/// tool_call 进度回调：按到达顺序调用（单线程，在调用 `generate_stream` 的线程上同步触发）。
using ToolCallDeltaCallback = std::function<void(const ToolCallDelta&)>;

/// 可选实现：调用方（harness）用 `dynamic_cast` 探测；未实现者零行为变化。
class ITurnProviderToolCallDelta {
 public:
  virtual ~ITurnProviderToolCallDelta() = default;

  /// 注册回调（空 function = 取消）。
  virtual void set_tool_call_delta_callback(ToolCallDeltaCallback cb) = 0;
};

}  // namespace agenticdsl

#endif  // AGENTICDSL_CONTRACT_ITURN_PROVIDER_TOOL_CALL_DELTA_H
