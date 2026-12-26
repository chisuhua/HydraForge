// modules/scheduler/include/scheduler/factory.h
// C1 Day 8 (2026-06-27): TopoScheduler 工厂 — 抽象化调度器构造路径
//   配合 ADR-0019 §1.4: 减少 engine.cpp 对具体 TopoScheduler 类型的依赖
//   调用: `auto scheduler = agenticdsl::scheduler::create(config, *tools, provider.get(), &graphs);`
// 替代 engine.cpp:130-133 的直接构造
#ifndef AGENTICDSL_MODULES_SCHEDULER_FACTORY_H
#define AGENTICDSL_MODULES_SCHEDULER_FACTORY_H

#include "core/types/budget.h"  // C1 Day 8: std::optional<ExecutionBudget> 需要完整类型
#include "common/policy/execution_policy.h"  // ADR-0099 D2: ParentApprovalPropagation（宿主传播载荷）
#include <memory>
#include <optional>
#include <vector>

namespace agenticdsl {

class IScheduler;
class IToolRegistry;
class ILLMProvider;
struct ParsedGraph;
class ExecutionBudget;
// Sprint 19 (OpenSpec pimpl-node-executor-h): 改为 IApprovalHandler 抽象 (替代 ApprovalHandler)
class IApprovalHandler; // Sprint 19: 前向声明
class ToolCoordinator; // C4 Sprint 14 (ADR-0031 P3-P4): 前向声明
class IStreamHandle;   // ADR-0072 D1 生产接线（change tool-execution-update-streaming）
class IStreamRedactor;  // 2026-12-10: 流式脱敏闸口（forward decl，避免引入 contract 头）
struct SubEngineRuntimeContext;  // ADR-0097 D1/D3: 子引擎契约运行期载体（内部头，前向声明避免耦合）

namespace scheduler {

struct SchedulerConfig {
    std::optional<ExecutionBudget> initial_budget;
    // Sprint 19: 改用 IApprovalHandler 抽象 (依赖倒置, ADR-0019 §1.4)
    IApprovalHandler* approval_handler{nullptr}; // ADR-0031 (2026-07-31): 审批处理器
    ToolCoordinator* tool_coordinator{nullptr}; // C4 Sprint 14 (ADR-0031 P3-P4): ToolCoordinator
    int execution_flags{0}; // Wave 2 P0: DSLEngine::run flag 透传
    // ADR-0072 D1 生产接线：非 owning 可选流式出口（默认 nullptr = 关闭，行为不变）
    IStreamHandle* stream_sink{nullptr};
    // 2026-12-10（stream-redaction-gate）：流式脱敏闸口，与 stream_sink 并列传递。
    // 非拥有；调用方保证活过整个 run()。
    IStreamRedactor* stream_redactor{nullptr};
    // ADR-0097 D1/D3: 子引擎契约上下文（**共享所有权**；nullptr = 未注入契约 ⇒ 宿主路径行为不变）
    std::shared_ptr<SubEngineRuntimeContext> subengine_ctx{nullptr};
    // ADR-0099 D2/D3: 宿主侧父审批传播载荷（仅宿主显式注入两轴之一时非空；默认空 = 不传播）
    ::agenticdsl::ParentApprovalPropagation parent_approval{};
};

std::unique_ptr<IScheduler> create(
    SchedulerConfig&& config,
    IToolRegistry& tools,
    ILLMProvider* provider,
    const std::vector<ParsedGraph>* dynamic_graphs = nullptr);

} // namespace scheduler
} // namespace agenticdsl

#endif // AGENTICDSL_MODULES_SCHEDULER_FACTORY_H
