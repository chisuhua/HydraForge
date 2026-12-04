// examples/pdk_chat_demo/tools/tool_model_router.h
// 功能描述：把 **PDK 插件注册的路由策略工具**（`model_router/<strategy>`）适配成
//          `agenticdsl::pdk::IModelRouter`（Phase 4.2 / #47 的宿主侧接线）。
//
// 为什么经**工具**而不直接 include 策略类：
//   策略实现（`CostModelRouterPolicy` / ...）在 `pdk/model_router/*_strategy/*.h` ——
//   那是**插件内部头**；宿主（L4）include 它违反架构文档 §2.4 的 R1（L4 不得 include L2 插件内部头）。
//   插件已经把策略注册成工具（`model_router/cost` 等）⇒ 宿主经工具调用复用同一实现，
//   不复制策略逻辑（避免「同一概念双轨实现」）。
//
// 作者：HydraForge pi-alignment Phase 4.2
// 最后修改日期：2026-12-05

#pragma once

#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/pdk/model_router.h>

#include <string>
#include <vector>

namespace pdk_chat_demo {

class ToolModelRouter : public agenticdsl::pdk::IModelRouter {
 public:
  /// @param registry 已加载插件的工具注册表（**生命周期须长于本对象**）
  /// @param tool_name 策略工具名（默认 `model_router/cost`）
  ToolModelRouter(agenticdsl::IToolRegistry& registry, std::string tool_name);

  /// 路由：把 `RoutingContext` + 候选表编码成工具参数 → 调工具 → 解析 `model_id`。
  /// ⚠️ 失败**抛** `ModelRoutingError`（契约：`route()` 用异常表达「无可行模型」）。
  std::string route(const agenticdsl::pdk::RoutingContext& ctx,
                    const std::vector<agenticdsl::pdk::ModelCapability>& candidates) override;

  /// 策略名（= 工具名的策略段，如 `cost`）—— 会写进 `RoutingOutcome.state`。
  std::string name() const override { return strategy_; }

 private:
  agenticdsl::IToolRegistry& registry_;
  std::string tool_name_;
  std::string strategy_;
};

}  // namespace pdk_chat_demo
