// src/common/llm/routing_provider.h
// 功能描述：虚拟模型路由装饰器（Phase 4.2 / Pi #47 #48）——
//          请求的 `model` 命中**虚拟模型** ⇒ 用 `IModelRouter` 选出物理模型再向下派发；
//          非虚拟 ⇒ 原样透传（`reason = "direct"`）。路由结果写进 `GenerationResult::routing`。
//
// 设计依据：openspec/changes/2026-12-04-phase4-model-metadata-routing/design.md D4
//   - 装配在 engine 的装饰链**最外**（`decorate_provider` 末尾）⇒ 两个装配点自动覆盖（HC-1）
//   - **不占** `wrap_chain` 的 4 个槽（否则全 opt-in 时抛 `DecoratorChainTooDeep`）
//   - 持有 `std::unique_ptr<ILLMProvider>`（**禁止**引用成员，对齐 CostTrackingDecorator，HC-2）
//   - `reason` 本期只 `user` / `direct`（continuation/retry 是 turn 循环概念，见 D4.3）
//   - 候选必须**下游能服务**（provider 家族过滤，见 D4.3「可用候选」落点）
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-04

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "agenticdsl/contract/model_catalog.h"
#include "agenticdsl/pdk/model_router.h"
#include "common/llm/llm_types.h"
#include "common/llm/provider_wrapper.h"

namespace agenticdsl {

class RoutingProvider : public ILLMProvider {
 public:
  RoutingProvider(std::unique_ptr<ILLMProvider> inner,
                  std::shared_ptr<pdk::IModelRouter> router,
                  VirtualModelCatalog catalog,
                  std::function<pdk::RoutingContext()> ctx_factory = nullptr);

  std::expected<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token token) override;

  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest& req, std::stop_token token) override;

  std::vector<ILLMProvider::ModelInfo> available_models() const override;

 private:
  /// 路由后的请求 + 结果（失败 = 可读错误，不静默回退）。
  std::expected<std::pair<GenerationRequest, RoutingOutcome>, LLMError>
  route_request(const GenerationRequest& req) const;

  /// 虚拟条目 → `IModelRouter` 需要的候选能力表（按目录补窗口/输出上限/价格）。
  std::vector<pdk::ModelCapability> candidates_of(
      const VirtualModelDescriptor& v) const;

  /// **下游能服务**的候选（provider 家族过滤）：
  ///   下游 `available_models()` 宣告的 id ∪ 与下游同 provider 家族的候选。
  ///   ⚠️ 下游模型表为空 ⇒ 能力未知 ⇒ **不过滤**（不误杀）。
  std::vector<pdk::ModelCapability> servable_candidates(
      const VirtualModelDescriptor& v) const;

  std::unique_ptr<ILLMProvider> inner_;        ///< 下游（只持 unique_ptr，HC-2）
  std::shared_ptr<pdk::IModelRouter> router_;  ///< 策略（stateless，可共享）
  VirtualModelCatalog catalog_;                ///< 虚拟模型表（值拷贝 ⇒ 生命周期自足）
  std::function<pdk::RoutingContext()> ctx_factory_;  ///< 装配层注入（本期可空）
};

/// 构造虚拟模型路由 wrapper。
///
/// `router == nullptr` ⇒ 返回**空** wrapper（`validate` / `wrap` 都为空）⇒ engine 不包装
/// （pass-through，行为逐字不变）。
///
/// ⚠️ **装配期校验**（spec「候选能力不一致 ⇒ 拒绝该虚拟条目」/「虚拟 id 撞物理 id ⇒ 加载期错误」）：
/// `validate` 在**拿到实际 provider 链之后**才运行 ⇒ 此时可以用 provider 的 `available_models()`
/// 得到「真实的物理 id 集」与「每个模型的工具调用能力」⇒ 校验不通过时**返回可读错误**
/// （engine 据此 fail-fast，**不包装**）。校验能力未知的候选**不误杀**。
inline ProviderWrapper make_routing_wrapper(
    std::shared_ptr<pdk::IModelRouter> router, VirtualModelCatalog catalog,
    std::function<pdk::RoutingContext()> ctx_factory = nullptr) {
  ProviderWrapper out;
  if (!router) {
    return out;
  }
  out.validate = [catalog](ILLMProvider& inner) -> std::string {
    std::vector<std::string> physical_ids;
    std::function<std::optional<bool>(const std::string&)> tool_use_of;
    const auto models = inner.available_models();
    physical_ids.reserve(models.size());
    for (const auto& mi : models) {
      physical_ids.push_back(mi.name);
    }
    tool_use_of = [models](const std::string& id) -> std::optional<bool> {
      for (const auto& mi : models) {
        if (mi.name != id) continue;
        for (const auto cap : mi.capabilities) {
          if (cap == ILLMProvider::ModelCapability::ToolUse) return true;
        }
        return false;  // 模型在表里但没宣告 ToolUse
      }
      return std::nullopt;  // 不在表里 ⇒ 能力未知
    };
    const auto issues = validate_virtual_models(catalog, tool_use_of, physical_ids);
    if (issues.empty()) {
      return {};
    }
    std::string msg = "invalid virtual model catalog:";
    for (const auto& issue : issues) {
      msg += "\n  - [" + issue.id + "] " + issue.message;
    }
    return msg;
  };
  out.wrap = [router = std::move(router), catalog = std::move(catalog),
              ctx_factory = std::move(ctx_factory)](std::unique_ptr<ILLMProvider> inner) {
    return std::unique_ptr<ILLMProvider>(std::make_unique<RoutingProvider>(
        std::move(inner), router, catalog, ctx_factory));
  };
  return out;
}

}  // namespace agenticdsl
