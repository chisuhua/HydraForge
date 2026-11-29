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
#include "common/llm/llm_types.h"

#include <stop_token>

namespace agenticdsl {

class TurnProviderAdapter : public ITurnProvider {
 public:
  explicit TurnProviderAdapter(ILLMProvider& provider) : provider_(provider) {}

  TurnResponse generate(const TurnRequest& request, std::stop_token token) override;

 private:
  ILLMProvider& provider_;
};

}  // namespace agenticdsl
