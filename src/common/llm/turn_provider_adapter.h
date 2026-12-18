// src/common/llm/turn_provider_adapter.h
// `ILLMProvider`（L1 原生 provider + 装饰器链）→ `ITurnProvider`（L3 契约）适配器。
//
// 存在理由：ADR-0090 §二.4 —— harness（L4）必须经契约层持有 provider，不得直接
// include `common/llm/*`；而真实 provider 实现（Mock / Cloud / Decoration 链）都在 L1。
// 本适配器是**唯一的跨层点**。
//
// ADR-0090 §二.5：harness 直连 provider 的调用必须经 `CostTrackingDecorator` 链
// ⇒ 注入本适配器的 provider 应是**已装饰**实例（装饰责任在注入方）。
#pragma once

#include "agenticdsl/contract/illm_turn.h"
#include "agenticdsl/contract/iturn_provider_tool_call_delta.h"
#include "common/llm/llm_types.h"

#include <stop_token>
#include <utility>

namespace agenticdsl {

class TurnProviderAdapter : public ITurnProvider,
                            public ITurnProviderToolCallDelta {
 public:
  /// @param enable_streaming opt-in 流式桥接（默认 false ⇒ 行为逐字不变）：
  ///        启用后，`generate_stream()` 经 `ILLMProvider::generate_stream` 产出文本增量
  ///        （仅当请求**不带 tools** 时 —— provider 流式口不承载原生 tool_calls）。
  explicit TurnProviderAdapter(ILLMProvider& provider, bool enable_streaming = false)
      : provider_(provider),
        enable_streaming_(enable_streaming),
        tool_streaming_capable_(
            native_tool_streaming_capability(provider.available_models())) {}

  TurnResponse generate(const TurnRequest& request, std::stop_token token) override;

  bool generate_stream(const TurnRequest& request, std::stop_token token,
                       const TurnStreamCallback& on_delta, TurnResponse& out) override;

  /// `ITurnProviderToolCallDelta`（可选接口；harness 在调用 generate_stream 前注册、后清除）。
  void set_tool_call_delta_callback(ToolCallDeltaCallback cb) override {
    tool_call_delta_cb_ = std::move(cb);
  }

 private:
  ILLMProvider& provider_;
  bool enable_streaming_ = false;
  /// 构造期读取并缓存（AC-1：不得每轮调 available_models()）。
  bool tool_streaming_capable_ = false;
  /// tool_call 片段实时回调（空 = 不发）。
  ToolCallDeltaCallback tool_call_delta_cb_;
};

}  // namespace agenticdsl
