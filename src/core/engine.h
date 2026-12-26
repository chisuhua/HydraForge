// agenticdsl/core/engine.h
// 文件头注释
// 功能描述：DSLEngine 入口 —— 加载 DSL、运行图、暴露 session 级别的 cost 跟踪
// 设计依据：tech-debt-and-doc-cleanup 阶段 4 任务 4.3 (REQ-cost-tracker-integration)
//          + project-organization 计划 Stage 4 / Task 19 (engine.h 解耦第一阶段)
//          + Phase 1 Sprint 1b (S1b.T1): IInteractionBus 集成 (ADR-0019 P2)
//          + Phase 1 P1.T1-T1.4 (2026-06-18): IProviderFactory 注入, mock_provider.h 移除
//          + Phase 1 P1.T2 (2026-06-18): IToolRegistry 抽象接口
//          + Phase 1 P1.T4 (2026-06-18): tool_registry_ PIMPL-lite 化, 移除 tools/registry.h
// 作者：tech-debt-and-doc-cleanup change + Phase 1 P1
// 最后修改日期：2026-06-18 [Phase 1 P1.T4: tool_registry_ PIMPL-lite 化, 移除 tools/registry.h]

#ifndef AGENTICDSL_CORE_ENGINE_H
#define AGENTICDSL_CORE_ENGINE_H

// === Stage 4 / Task 19 + Phase 1 P1: COMPLETE decoupling (5 modules/ + 1 common/ 移除, 仅留 types 例外) ===
// 已移除：
//   - modules/scheduler/topo_scheduler.h (PIMPL-lite, 仅 .cpp 用)
//   - modules/parser/markdown_parser.h (PIMPL-lite, 仅 .cpp 用)
//   - modules/budget/budget_controller.h (PIMPL-lite, unique_ptr + 类外 accessor/destructor)
//   - modules/trace/trace_exporter.h (P1.T3: TraceRecord 上移到 include/agenticdsl/types/)
//   - common/llm/mock_provider.h (P1.T1: IProviderFactory 抽象, engine.h 改用接口)
//   - common/tools/registry.h (P1.T4: IToolRegistry 抽象, tool_registry_ 改 unique_ptr<IToolRegistry>)
// 改为 contract 抽象接口: IScheduler / IParser / IInteractionBus / IProviderFactory / IToolRegistry
//
// 当前保留 (1 头文件, types 头文件例外):
//   - common/llm/llm_types.h (ILLMProvider, ILLMTool, LLMParams 接口 — types 头文件)
//   - include/agenticdsl/types/trace_record.h (data-only struct, ADR-0019 §1.4 退出标准通过)

#include "common/llm/llm_types.h"      // ILLMProvider*, ILLMTool, LLMParams 接口 (types 头文件例外, 保留)
#include "common/llm/provider_wrapper.h"  // Phase 4.2 / #47: 整链最外 wrapper 的接缝类型 (零 PDK 依赖)
#include "agenticdsl/types/capture_mode.h"  // Phase 1: CaptureMode 迁移
#include "agenticdsl/contract/ischeduler.h" // IScheduler 抽象接口 (Stage 4 / Task 16)
#include "agenticdsl/contract/iparser.h"    // IParser 抽象接口 (Stage 4 / Task 16)
#include "agenticdsl/contract/iinteraction_bus.h" // Phase 1 Sprint 1b (S1b.T1): IInteractionBus 注入契约 (ADR-0019 P2)
#include "agenticdsl/types/context_compactor.h" // Wave 4: IContextCompactor 接口
// P1.T1 (2026-06-18): IProviderFactory contract 抽象 (替代 common/llm/mock_provider.h 直接 include)
// LLMProviderFactory 路由类在 src/common/llm/llm_provider_factory.h (PIMPL-lite, 完整类型仅 .cpp 可见)
#include "agenticdsl/contract/iprovider_factory.h" // IProviderFactory 抽象 (P1.T1, 替代 mock_provider.h)
// P1.T2 (2026-06-18): IToolRegistry contract 抽象 (替代 common/tools/registry.h 直接 include)
// ToolRegistry 完整类型仅在 .cpp 可见 (PIMPL-lite)
#include "agenticdsl/contract/itool_registry.h"

namespace hydraforge { class PluginLoader; } // IToolRegistry 抽象 (P1.T2, 替代 tools/registry.h)
// P1.T3 (2026-06-18): TraceRecord data-only struct 上移到 types 头文件 (from modules/trace/trace_exporter.h)
#include "agenticdsl/types/trace_record.h" // TraceRecord data-only struct (P1.T3 迁移自 modules/trace/trace_exporter.h)
// Sprint 20 / migrate-context-to-layered: LayeredContext (5-层结构化, ADR-0008) + 桥接辅助
#include "agenticdsl/types/layered_context.h"
#include "agenticdsl/types/context_flatten.h"

// ADR-0033 Session Hierarchy: 三层会话模型 (Sprint 15 / C5)
#include "core/types/session.h"
#include "agenticdsl/types/session_registry_fwd.h"

// ADR-0031 (2026-07-31): Policy + ApprovalHandler 集成
#include "common/policy/policy_factory.h"
#include "common/policy/approval_handler.h"
#include "common/policy/approval_callbacks.h"
// ADR-0097 D1/D3: 子引擎安全契约（工具面 + 审批面 + 审计 sink）—— **内部头**，不进发布面
#include "common/policy/subengine_contract.h"

// SessionRegistry (C11 Phase 5 Stage 1)
#include "core/types/session_registry.h"

// Wave 2 P0 (2026-09-17): ExecutionFlag — run 模式控制
#include "agenticdsl/core/types/execution_flag.h"

#include <atomic>
#include <memory>
#include <string>

namespace agenticdsl {

class ILLMProvider; // C₁.4: 前向声明（已在 common/llm/llm_types.h 中前向声明）
class IToolRegistry; // P1.T2: 前向声明 (PIMPL-lite 解耦 — unique_ptr + 类外 accessor)
class IProviderFactory; // P1.T1: 前向声明 (PIMPL-lite 解耦 — unique_ptr + 类外构造)
class IBudgetController; // C1 Day 6.2 (2026-06-27): 抽象接口取代具体类 (ADR-0019 §1.4 延伸)
class ToolCoordinator; // C4 Sprint 14 (ADR-0031 P3-P4): 前向声明 (PIMPL-lite 保持)
class IStreamHandle; // ADR-0072 D1 生产接线（change tool-execution-update-streaming）

class DSLEngine {
public:
    static std::unique_ptr<DSLEngine> from_markdown(const std::string& markdown_content);
    static std::unique_ptr<DSLEngine> from_markdown(const std::string& markdown_content,
                                                      ILLMProvider& parent_provider);
    static std::unique_ptr<DSLEngine> from_file(const std::string& file_path);

    // Sprint 20 (2026-07-01) / OpenSpec migrate-context-to-layered:
    // 推荐签名 — 接受 LayeredContext (5-层结构化, ADR-0008)。
    ExecutionResult run(const LayeredContext& ctx);

    // Wave 2 P0 (2026-09-17): ExecutionFlag overload — 控制 run 行为 (Autonomous/None)
    ExecutionResult run(const LayeredContext& ctx, ExecutionFlag flag);

[[deprecated("use LayeredContext overload (Sprint 20 / ADR-0008)")]]
    ExecutionResult run(const Context& context = Context{});

    // ADR-0033 Session Hierarchy (Sprint 15 / C5): 会话感知接口
    // Context 版本（主入口）— message 写入 ctx["user_input"]
    ExecutionResult run(UserSession& user_sess, const std::string& message,
                        const Context& initial_ctx = Context{});
    // LayeredContext 桥接版本 — 委托到 Context 版本
    ExecutionResult run(UserSession& user_sess, const std::string& message,
                        const LayeredContext& initial_lctx);

    void continue_with_generated_dsl(const std::string& generated_dsl);
    void append_graphs(std::vector<ParsedGraph> new_graphs);

    // P1.T2 + C6: register_tool 模板改用 register_tool_function 虚函数 (避免模板 virtual)
    // C6: 增加 ToolMetadata 参数 — 所有调用点需补 ToolMetadata (BREAKING)
    template <typename Func>
    void register_tool(std::string_view name, ToolMetadata meta, Func&& func) {
        // 委托到 IToolRegistry::register_tool_function (类型擦除 std::function)
        tool_registry_->register_tool_function(
            std::string(name),
            std::move(meta),
            [fn = std::forward<Func>(func)](
                const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
                return fn(args);
            });
    }

    void register_llm_tool(std::string name, std::unique_ptr<ILLMTool> tool, const LLMParams& default_params = {});

    // P1.T4: get_tool_registry() 返回 IToolRegistry& (PIMPL-lite 化后)
    // SimpleCognitiveOrchestrator 已改为 IToolRegistry* (P1.T2 依赖倒置), 6 个调用点零修改
    IToolRegistry& get_tool_registry() { return *tool_registry_; }
    const IToolRegistry& get_tool_registry() const { return *tool_registry_; }

    // C11: SessionRegistry 访问器
    SessionRegistry* get_session_registry();
    const SessionRegistry* get_session_registry() const;

    std::vector<TraceRecord> get_last_traces() const { return last_traces_; }

    // C₁.4 迁移：从 LlamaAdapter* 改为 ILLMProvider*
    // loop-agent-dsl-execution: 双字段路由 — borrowed > owned
    ILLMProvider* get_llm_provider() { return borrowed_provider_ ? borrowed_provider_ : owned_provider_.get(); }

    // C₁.4: 注入自定义 LLM provider（默认是 MockLLMProvider，可被替换为真实 provider）
    // Phase 5 REQ-ICC-008: set_llm_provider MUST 重新包装 Decorator 链 (避免自定义 provider 绕过计费)
    void set_llm_provider(std::unique_ptr<ILLMProvider> provider) {
        owned_provider_ = decorate_provider(std::move(provider));
        borrowed_provider_ = nullptr; // 清除 borrowed 引用，owned 接管
    }

    // loop-agent-dsl-execution: 非拥有借用 setter — 用于子引擎从父引擎借用 provider
    // 调用后 get_llm_provider() 返回 borrowed_provider_（优先于 owned_provider_）
    // ⚠️ Phase 4.2：`provider_wrapper_` 只作用于 **owned 链**；借用链的路由由
    //    **父引擎**决定（父引擎已套 wrapper ⇒ 子引擎自动继承；父引擎没套 ⇒ 子引擎也没有）。
    void set_borrowed_provider(ILLMProvider& provider) {
        provider_wrapper_applied_ = false;  // owned 链被释放 ⇒ 链上不再有 wrapper
        owned_provider_.reset();           // 释放可能持有的 MockLLMProvider
        borrowed_provider_ = &provider;    // 不转移所有权
    }

    // === Phase 4.2 / #47（additive）: 整链最外的 provider wrapper ===
    // 用于虚拟模型路由（`common/llm/routing_provider.h::make_routing_wrapper`）：
    // `decorate_provider` 在**两个装配点**（构造函数 / `set_llm_provider`）末尾都会套上它
    // ⇒ CostTracking 等内层看到的是**物理模型名**（记账正确），且不占 `wrap_chain` 的 4 个槽。
    // ⚠️ 未注入（`validate` / `wrap` 都为空）⇒ 不包装 ⇒ 行为逐字不变。
    // ⚠️ **两段式**：先 `validate`（非拥有探针）再 `wrap`（转移所有权）⇒ 校验失败时
    //    engine 的链**原封不动**（不会因异常丢失 provider）。
    // ⚠️ 在 provider 已存在之后注入 ⇒ 立即套在最外一层（一次性）；
    //    已套上后再替换 ⇒ **不会自动生效**，需再次调用 `set_llm_provider()`（并有告警）。
    // ⚠️ wrapper **不得丢弃 inner**（否则内层的 CostTrackingDecorator 被绕过 ⇒ 用量不计费）。
    void set_provider_wrapper(ProviderWrapper wrapper);

    // === Phase 5 (Section 2 / REQ-IPD-003, REQ-IPD-004): opt-in decorator flags ===
    // 默认 OFF (per spec REQ-IPD-003/004 default disabled), 单租户场景无意义
    void set_compliance_enabled(bool enabled) { compliance_enabled_ = enabled; }
    bool is_compliance_enabled() const { return compliance_enabled_; }
    void set_rate_limit_enabled(bool enabled, int tokens_per_minute = 10000) {
        rate_limit_enabled_ = enabled;
        rate_limit_tokens_per_minute_ = tokens_per_minute;
    }
    bool is_rate_limit_enabled() const { return rate_limit_enabled_; }

    // === 阶段 4 任务 4.3: 暴露 session cost API ===
    // 返回自 DSLEngine 创建（或上次 reset）以来 LLM 调用的累计成本（USD）
    double get_session_cost() const;

    // 访问 session BudgetController（用于更细粒度查询或测试）
    // Stage 4 / Task 19: 类外定义 — 头文件中仅有前向声明，完整类型仅在 engine.cpp 可见
    IBudgetController& get_budget_controller();
    const IBudgetController& get_budget_controller() const;

    // === Phase 1 Sprint 1b (S1b.T1): IInteractionBus 注入 API (ADR-0019 P2) ===
    // 注入/访问 IInteractionBus 实例；nullptr 表示未注入（emit/subscribe 走静默 no-op）
    void set_interaction_bus(std::shared_ptr<IInteractionBus> bus);
    std::shared_ptr<IInteractionBus> get_interaction_bus() const;

    // 订阅事件 topic：透传到注入 bus 的 subscribe()，返回 token（0 表示未注入 bus）
    size_t subscribe(const std::string& topic,
                     std::function<void(const ToolResult&)> cb);

    // ADR-0031 (2026-07-31): 设置执行策略模式 (Plan/Agent/Yolo)
    void set_execution_policy(PolicyMode mode);

    // ADR-0098 D3（2026-12-25）：宿主直接 handler 路径的**唯一**显式 transport 注入 API。
    //
    // - 注入非空 callback ⇒ 需审批调用走该 callback；注入空 callback ⇒ 重置为「无通道」。
    // - 契约绑定的引擎（apply_subengine_contract 已生效）上调用 ⇒ **失败且不改状态**
    //   （否则重建 handler 会让契约的 policy/transport 与 SubEngineRuntimeContext 脱节）。
    // - 有在途 run() 时调用 ⇒ **失败且不改状态**（生命周期竞态）。
    // - 重复注入 = 覆盖。
    // @return true=已应用；false=拒绝且状态未改。
    bool set_approval_callback(ApprovalCallback callback);

    // ADR-0097 D1/D3（E3 = loop-subengine-policy-audit）：**子引擎**安全契约注入（additive）
    //
    // - 只做三件事：① 用契约的 `policy` + `transport` 重建 `approval_handler_`
    //   （transport 空 ⇒ 不可答复 ⇒ 需审批调用 fail-closed）；② 记录 `audit_sink` / `origin` /
    //   `tool_face`；③ 置位「已注入契约」。
    // - **全局默认已收紧**（ADR-0098 D1，2026-12-25）：构造器与 `set_execution_policy()` 的
    //   默认审批 callback **均为空** ⇒ 需审批调用 fail-closed（归因 no_transport）；
    //   显式 opt-in 走 `set_approval_callback()`（本接口是宿主直接路径的唯一入口）。
    // - 契约非法（工具面非 `isolated` / 缺审计 sink / 继承模式但无策略）⇒ 返回 false 且
    //   **不改动引擎状态**（调用方 MUST 拒绝创建子引擎）。
    // - ADR-0099 D1：`out_reason`（非发布面、可选、源码兼容）回传拒绝原因字符串
    //   （`missing_audit_sink` / `no_policy`）；loop/* 据此分支 `PermissionDenied` + `reason`。
    bool apply_subengine_contract(const SubEngineContract& contract,
                                  std::string* out_reason = nullptr);

// C4 Sprint 14 (ADR-0031 P3-P4, Oracle §决策 5): 获取 ToolCoordinator (opt-in, 可能返回 nullptr)
ToolCoordinator* get_tool_coordinator() { return tool_coordinator_.get(); }

// ADR-0072 D1 生产接线（change 2026-12-09-tool-execution-update-streaming）：可选流式出口。
//
// - 默认 `nullptr`（关闭）⇒ `stream: true` 节点只打 WARN 后照常同步执行（与接线前一致）。
// - 注入后：`stream: true` 的 tool_call 节点会把工具**执行中的增量**直接推给该 sink；
//   工具不产出增量时回退既有的「完成后切片回放」语义。
// - ⚠️ 所有权：引擎**不拥有** sink，也不延长生命周期 —— 调用方 MUST 保证它在
//   整次 `run()` 期间存活；执行结束（或更换）时显式 `set_stream_sink(nullptr)`。
void set_stream_sink(IStreamHandle* sink) { stream_sink_ = sink; }
IStreamHandle* get_stream_sink() const { return stream_sink_; }

// 2026-12-10（stream-redaction-gate）：流式脱敏闸口。
// - 注入后：所有工具的 chunk 都过闸（**不只敏感工具**）；redactor 拒绝的块不出现。
// - 未注入：敏感工具**不产流**（fail-closed，见该 change 的 design D4），非敏感工具行为不变。
// - ⚠️ 所有权：引擎不拥有 redactor，调用方 MUST 保证它活过整次 run()。
void set_stream_redactor(IStreamRedactor* redactor) { stream_redactor_ = redactor; }
IStreamRedactor* get_stream_redactor() const { return stream_redactor_; }

// C4 Sprint 14 (ADR-0031 P3-P4, Oracle §决策 5): 显式激活 ToolCoordinator (opt-in, 向后兼容)
void set_tool_coordinator(std::unique_ptr<ToolCoordinator> coordinator);

// Wave 4: 上下文压缩器注入 (context-compactor Task 8)
void set_context_compactor(std::unique_ptr<IContextCompactor> compactor);
void check_and_compact(LayeredContext& ctx);

    // D5 (C14, decisions-2026-07-07.md): 显式加载 PDK plugin (删除默认注入)
    // 返回 true 表示加载成功; false 表示 .so 不存在或加载失败
    // 使用示例: engine->load_plugin("pdk/llama_engine");
    bool load_plugin(const std::string& plugin_name);

    // ADR-0080 v1.1 D12: opt-in 启用 AppendOnlyEventLog (默认 OFF)
    // 调用前置: engine.set_interaction_bus(bus) 已执行
    // agent_id 空字符串 throw (fail-closed, 多 agent 场景避免静默合并)
    void enable_event_log(const std::string& agent_id,
                          CaptureMode capture_mode = CaptureMode::Off,
                          std::size_t max_file_size = 100 * 1024 * 1024,
                          std::size_t max_rotation_files = 3);

    // ADR-0079 v1.1 + P5 session-writer-bridge: opt-in 启用 SessionWriter (默认 OFF)
    // 对称 enable_event_log: 独立互斥锁、独立 JSONL、过滤 D6 白名单 13 topic
    // 调用前置: engine.set_interaction_bus(bus) 已执行
    // session_id 空 throw (fail-closed)
    // writer_dir 空使用默认 ~/.hydraforge/sessions/
    void enable_session_writer(const std::string& session_id,
                               const std::filesystem::path& writer_dir = {});

    ~DSLEngine(); // Stage 4 / Task 19 + P1.T4: 显式声明 — 头文件外定义, 使 unique_ptr<IBudgetController> + unique_ptr<IToolRegistry> 析构在完整类型下进行
    DSLEngine();
    DSLEngine(std::vector<ParsedGraph> initial_graphs);
private:
    // ADR-0033 Session Hierarchy (Sprint 15 / C5): 内部执行委托
    ExecutionResult run_impl(TaskSession& task_sess, const std::string& message);

    // Phase 5 (REQ-ICC-008 / REQ-IPD-005): 私有 helper — 包装 ILLMProvider Decorator 链
    // 顺序(从外到内): CostTracking -> [Compliance opt-in] -> [RateLimit opt-in] -> inner
    // 链深度限制由 ILLMProviderDecorator::wrap_chain 强制 ≤ 4
    std::unique_ptr<ILLMProvider> decorate_provider(std::unique_ptr<ILLMProvider> base);

    // Phase 4.2 / #47: 整链最外的 wrapper（空 = 不包装）+ 是否已套在当前链上
    ProviderWrapper provider_wrapper_;
    bool provider_wrapper_applied_ = false;

    // Phase 5 (Section 2): opt-in decorator flags
    bool compliance_enabled_ = false;
    bool rate_limit_enabled_ = false;
    int rate_limit_tokens_per_minute_ = 10000;

    std::vector<ParsedGraph> full_graphs_;
    // D5 (C14): 显式 plugin 加载器 — DSLEngine 不再默认注入 plugin
    // ⚠️ 声明顺序: plugin_loader_ 在 tool_registry_ 之前 → 析构时最后释放 → dlclose 在 ToolRegistry lambdas 清理之后
    //  (C++ 逆声明顺序析构; Sprint 17 C7 destruction order bug fix: PluginLoader 必须晚于 ToolRegistry 释放)
    std::unique_ptr<hydraforge::PluginLoader> plugin_loader_;

    std::unique_ptr<IToolRegistry> tool_registry_; // P1.T4: PIMPL-lite 化 (从 ToolRegistry 值成员改为 unique_ptr<IToolRegistry>)
    std::unique_ptr<SessionRegistry> session_registry_; // C11: PIMPL-lite, 与 tool_registry_ 模式一致
    std::unique_ptr<ILLMProvider> owned_provider_;       // C₁.4: 默认 MockLLMProvider (set_llm_provider 路径)
    ILLMProvider* borrowed_provider_ = nullptr;           // 非拥有借用 (from_markdown + ILLMProvider& 路径)，优先于 owned_provider_
    std::unique_ptr<IProviderFactory> provider_factory_; // P1.T1: 默认 LLMProviderFactory (PIMPL-lite)
    std::vector<TraceRecord> last_traces_; // ← 存储 Trace
    std::unique_ptr<IBudgetController> budget_controller_; // C1 Day 6.2: IBudgetController 抽象接口 (持有 CostTracker)

    // Phase 1 Sprint 1b (S1b.T1): 默认 nullptr；持有所有权（shared_ptr 允许多 consumer 共享）
    std::shared_ptr<IInteractionBus> bus_;

    // ADR-0031 (2026-07-31): 执行策略 + 审批处理器 (shared_ptr 被 ApprovalHandler 共享)
    std::shared_ptr<IExecutionPolicy> policy_;
    std::unique_ptr<ApprovalHandler> approval_handler_;

    // ADR-0098 D3：引擎侧另存**显式** callback 副本 ——
    // `set_execution_policy()` 重建 handler 时回填（规则 2：不得覆盖已有显式 callback）。
    // 非发布面私有位；**不扩 `IApprovalHandler` 抽象接口**（避免扩大签名破坏面）。
    ApprovalCallback explicit_approval_callback_;
    bool has_explicit_approval_callback_ = false;
    // ADR-0099 D3（2026-12-26）：策略轴的显式 provenance — **仅**由显式调用
    // `set_execution_policy(PolicyMode)` 置位（构造器默认 `PolicyFactory::create(Agent)` 不算显式）。
    // transport 轴 provenance 复用 `has_explicit_approval_callback_`（ADR-0098 D3 的唯一显式
    // callback 注入 API 置位；空 callback = 重置并清 false）。
    // `propagation_requested = policy_explicit_ || has_explicit_approval_callback_`。
    bool policy_explicit_ = false;
    // ADR-0098 D3 规则 4：只允许在无在途 `run()` 时修改审批通道（生命周期竞态防护）。
    std::atomic<bool> run_in_flight_{false};

    // ADR-0097 D1/D3: 子引擎运行时上下文（**共享所有权**；nullptr = 未注入契约 ⇒ 宿主路径行为不变）
    std::shared_ptr<SubEngineRuntimeContext> subengine_ctx_;

    // C4 Sprint 14 (ADR-0031 P3-P4, Oracle §决策 5): ToolCoordinator
    std::unique_ptr<ToolCoordinator> tool_coordinator_;
    /// ADR-0072 D1 生产接线：非 owning 可选流式出口（默认 nullptr = 关闭）
    IStreamHandle* stream_sink_{nullptr};
    IStreamRedactor* stream_redactor_{nullptr};  // 非拥有（2026-12-10，stream-redaction-gate）

    // Wave 4: 上下文压缩器 (context-compactor Task 8)
    std::unique_ptr<IContextCompactor> context_compactor_;

    // ADR-0080 v1.1 D12: opt-in EventLog 写入器（nullptr = 未启用）
    std::unique_ptr<class EventLogWriter> event_log_;

    // P5 session-writer-bridge: opt-in SessionWriter (nullptr = 未启用)
    std::unique_ptr<class SessionWriter> session_writer_;
};

} // namespace agenticdsl

#endif
