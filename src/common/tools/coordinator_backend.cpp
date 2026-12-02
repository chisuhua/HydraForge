// src/common/tools/coordinator_backend.cpp
#include "common/tools/coordinator_backend.h"

#include <string>
#include <utility>
#include <vector>

#include "agenticdsl/policy/approval_types.h"   // ApprovalRequest（request_approval 兜底分支）

#include "agenticdsl/tools/tool_call_executor.h"   // apply_tool_arguments（唯一展平点）

namespace agenticdsl {
namespace {

/// 把内层策略包一层：`kModelOnly` 的工具**强制**需要审批（即使内层策略认为不必）。
///
/// 理由：`model_only` 是**暴露度**语义（模型可见但执行前需授权），不是"执行策略"语义
/// （Agent/Plan/Yolo 决定要不要问用户）。若只靠内层策略，一个 auto-approve 的 AgentModePolicy
/// 会让 `model_only` 静默失效 ⇒ 1.4b3 的「默认拒绝」被绕过。
class ExposureAwarePolicy : public IExecutionPolicy {
 public:
  explicit ExposureAwarePolicy(std::shared_ptr<IExecutionPolicy> inner)
      : inner_(std::move(inner)) {}

  bool requires_approval(const ToolMetadata& meta, const ToolCallContext& ctx) const override {
    if (meta.exposure == ToolExposure::kModelOnly) return true;
    return inner_ ? inner_->requires_approval(meta, ctx) : false;
  }
  bool should_execute(const ToolMetadata& meta, const ToolCallContext& ctx) const override {
    return inner_ ? inner_->should_execute(meta, ctx) : true;
  }
  bool can_skip(const ToolMetadata& meta, const ToolCallContext& ctx) const override {
    if (meta.exposure == ToolExposure::kModelOnly) return false;   // 强制走审批
    return inner_ ? inner_->can_skip(meta, ctx) : false;
  }
  LayerProfile get_layer(const ToolMetadata& meta) const override {
    return inner_ ? inner_->get_layer(meta) : meta.min_layer;
  }
  bool request_approval(const ToolMetadata& meta, const ToolCallContext& ctx,
                        const ToolPreview& preview, ApprovalCallback callback) const override {
    // 审批的**终审**在 ToolCoordinator 的 ApprovalHandler（它会调用我们构造时给的 callback），
    // 这里只把请求原样下传给内层策略（保持其既有语义）。
    return inner_ ? inner_->request_approval(meta, ctx, preview, std::move(callback))
                  : (callback ? callback(ApprovalRequest{meta.name, meta, ctx, preview, {}}, 300000)
                              : false);
  }

 private:
  std::shared_ptr<IExecutionPolicy> inner_;
};

}  // namespace

CoordinatorBackend::CoordinatorBackend(IToolRegistry& registry,
                                       std::shared_ptr<IExecutionPolicy> policy,
                                       ToolApprovalGate gate,
                                       std::shared_ptr<IInteractionBus> bus,
                                       std::string session_id, std::string caller_layer,
                                       ApprovalCallback host_callback)
    : registry_(registry),
      gate_(std::move(gate)),
      bus_(std::move(bus)),
      session_id_(std::move(session_id)),
      caller_layer_(std::move(caller_layer)),
      host_callback_(std::move(host_callback)),
      coordinator_(registry, std::make_shared<ExposureAwarePolicy>(std::move(policy)),
                   // 审批回调：model_only ⇒ harness 的 gate（空 ⇒ 默认拒绝）；
                   // 其余 ⇒ 宿主回调（默认放行，与接线前行为一致）
                   [this](const ApprovalRequest& req, int timeout_ms) {
                     if (req.meta.exposure != ToolExposure::kModelOnly) {
                       return host_callback_ ? host_callback_(req, timeout_ms) : true;
                     }
                     if (!gate_ || current_call_ == nullptr) return false;   // 默认拒绝
                     return gate_(*current_call_, req.meta);
                   },
                   // ⚠️ 必须用已初始化的 `bus_`，不能再用参数 `bus` —— 成员按声明顺序初始化，
                   // `bus_(std::move(bus))` 已经把参数搬空；再 std::move(bus) 会给 Coordinator
                   // 一个空 shared_ptr ⇒ 一个事件都不发（单点发射测试抓到的真 bug）。
                   bus_) {}

void CoordinatorBackend::set_hook_registry(IToolHookRegistry* registry) {
  coordinator_.set_hook_registry(registry);
}

ToolResult CoordinatorBackend::execute(const ToolCall& call, const ToolMetadata& meta) {
  // 1) 参数展平（协议 JSON 对象 → 扁平 string map）；非法 JSON ⇒ InvalidParams 回模型
  std::unordered_map<std::string, std::string> args;
  std::string arg_error;
  if (!apply_tool_arguments(call.arguments, args, arg_error)) {
    ToolResult r = ToolResult::error(ErrorCode::InvalidParams, arg_error);
    r.meta["error_code"] = "InvalidParams";
    return r;
  }

  // 2) 交 Coordinator 执行：它负责 4 步校验 / layer / 审批 / 审计 / `tool.execution.*` 事件
  ToolCallContext ctx;
  ctx.session_id = session_id_;
  ctx.caller_layer = caller_layer_;

  current_call_ = &call;
  ToolResult result = coordinator_.execute(meta, ctx, args);
  current_call_ = nullptr;
  return result;
}

}  // namespace agenticdsl
