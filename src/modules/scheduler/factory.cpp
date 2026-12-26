// modules/scheduler/factory.cpp
// C1 Day 8 (2026-06-27): TopoScheduler 工厂实现
#include "factory.h"
#include "topo_scheduler.h" // 引入完整 TopoScheduler 类型
#include "core/types/budget.h" // 引入 ExecutionBudget 完整类型
#include "agenticdsl/contract/ischeduler.h"
#include "agenticdsl/contract/itool_registry.h"
#include "modules/parser/markdown_parser.h" // 引入 ParsedGraph
#include <taskflow/taskflow.hpp> // C2 Day 1-2: factory.cpp 创建 unique_ptr<TopoScheduler>, 销毁时需 tf::Taskflow 完整类型
// Sprint 19 D-8: PIMPL-lite — execution_session.h 不再拖入 ResourceManager, factory.cpp
// 创建 unique_ptr<TopoScheduler> 销毁时需 ResourceManager 完整类型 (Sprint 17 C.4 同模式)
#include "modules/scheduler/resource_manager.h"
// Sprint 19 D-8: PIMPL-lite — get_last_traces() 内联函数 (topo_scheduler.h:62) 调用 TraceExporter::get_traces,
// factory.cpp 实例化该内联函数需 TraceExporter 完整类型
#include "modules/trace/trace_exporter.h"

namespace agenticdsl {
namespace scheduler {

std::unique_ptr<IScheduler> create(
    SchedulerConfig&& config,
    IToolRegistry& tools,
    ILLMProvider* provider,
    const std::vector<ParsedGraph>* dynamic_graphs)
{
    TopoScheduler::Config ts_config;
    ts_config.initial_budget = std::move(config.initial_budget);
    ts_config.approval_handler = config.approval_handler;
    ts_config.tool_coordinator = config.tool_coordinator;
    ts_config.execution_flags = config.execution_flags;
    ts_config.stream_sink = config.stream_sink;
    // 2026-12-18：脱敏闸口必须与 stream_sink 并列搬运 —— 漏搬 ⇒ TopoScheduler 恒 nullptr
    // ⇒ 敏感工具 + 无 redactor 的 fail-closed 在真实 run() 里完全失效（fail-open 泄漏）。
    ts_config.stream_redactor = config.stream_redactor;
    // ADR-0097 D1/D3: 子引擎契约上下文（漏搬 ⇒ 子引擎收口失效，宿主退化为 auto-approve）
    ts_config.subengine_ctx = std::move(config.subengine_ctx);
    // ADR-0099 D2/D3: 宿主侧父审批传播载荷（漏搬 ⇒ 生产 loop/* 路径永远看不到显式注入）
    ts_config.parent_approval = std::move(config.parent_approval);
    return std::make_unique<TopoScheduler>(
        std::move(ts_config),
        tools,
        provider,
        dynamic_graphs);
}

} // namespace scheduler
} // namespace agenticdsl
