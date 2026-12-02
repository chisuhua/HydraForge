// src/common/tools/coordinator_backend.cpp
#include "common/tools/coordinator_backend.h"

#include <chrono>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "agenticdsl/policy/approval_types.h"   // ApprovalRequest（request_approval 兜底分支）

#include "agenticdsl/tools/tool_call_executor.h"   // apply_tool_arguments（唯一展平点）

namespace agenticdsl {
namespace {

/// 当前线程正在执行的那次调用（**namespace 作用域** thread_local —— ADR-0091 §二.7.2）。
thread_local const ToolCall* g_current_call = nullptr;

/// RAII：进入时保存旧值、析构时**恢复**旧值（不是置 nullptr）。
///
/// 恢复语义修掉三个潜伏面（ADR §二.7.2 明文）：同线程嵌套覆写、`execute` 抛异常后留
/// stale 指针、同一次 execute 内二次读。
class CurrentCallScope {
 public:
  explicit CurrentCallScope(const ToolCall& call) : previous_(g_current_call) {
    g_current_call = &call;
  }
  ~CurrentCallScope() { g_current_call = previous_; }

  CurrentCallScope(const CurrentCallScope&) = delete;
  CurrentCallScope& operator=(const CurrentCallScope&) = delete;

 private:
  const ToolCall* previous_;
};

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

const ToolCall* current_thread_tool_call() { return g_current_call; }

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
                     // 条款 1：`gate_` 与 `host_callback_` **两条**路径共用一把递归锁。
                     // 递归是必须的 —— 嵌套调用在同线程重入本回调（depth ≤ 2 被嵌套守卫允许）。
                     std::lock_guard<std::recursive_mutex> approval_lock(approval_mutex_);

                     // 条款 2：审批超时从**回调被调用时**起算，不含等锁时间。
                     // `ApprovalRequest::created_at` 在 `ApprovalHandler::process_request`
                     // 里构造时就被打了时间戳（早于拿锁）⇒ 这里刷成本次回调进入的时刻，
                     // 宿主按 `created_at + timeout` 判超时也不会把排队时间算进去。
                     ApprovalRequest fresh = req;
                     fresh.created_at = std::chrono::steady_clock::now();

                     if (fresh.meta.exposure != ToolExposure::kModelOnly) {
                       return host_callback_ ? host_callback_(fresh, timeout_ms) : true;
                     }
                     const ToolCall* call = current_thread_tool_call();
                     if (!gate_ || call == nullptr) return false;   // 默认拒绝
                     return gate_(*call, fresh.meta);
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
  // ADR-0091 §二.7.1：事件配对键 = provider 给的 ToolCall.id（**不是** Coordinator 的 request_id）
  ctx.tool_call_id = call.id;

  // ADR-0091 §二.7.2：本次调用放进**本线程**的 tls（并行批次里多个 worker 同时执行）；
  // 离开作用域恢复旧值 ⇒ 嵌套返回后外层仍看得到自己的调用。
  CurrentCallScope current_call(call);
  return coordinator_.execute(meta, ctx, args);
}

}  // namespace agenticdsl
