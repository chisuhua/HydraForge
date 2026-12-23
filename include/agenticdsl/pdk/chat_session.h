// include/agenticdsl/pdk/chat_session.h
// ChatSession — 多轮对话编排器 (PDK lift)
// 关联: docs/adr/adr-0060-agent-composition.md
//      docs/adr/adr-0033-session-hierarchy.md
//      docs/superpowers/specs/2026-09-11-chat-session-pdk-lift-design.md §4 (D6.1)
//
// Lift 溯源: examples/pdk_chat_demo/chat_session.h (namespace pdk_chat_demo)。
// 本 lift 移入 `hydraforge::pdk` (D6.1) 并引入 IInputSource/ILogger 注入 (§6.1)。
//
// 兼容: examples/pdk_chat_demo/chat_session.h 保留为转发 shim + namespace alias,
//   pdk_chat_demo::* 旧名继续可用 (1 个 Sprint 兼容期)。
//
// Sprint 32 教训保留: 用完整 include 而非 forward decl block —
//   forward decl 在 commands/*.cpp 被嵌套 include 时会变成 pdk_chat_demo::agenticdsl,
//   导致类型不可见 (Sprint 30 的 PIMPL void* workaround 根因)。
//
// === ChatSession PDK 入口 (how to use) ===
//
// 本头文件是 pdk/chat_session 的 canonical 入口, 也是 "如何在 PDK 应用中集成
// ChatSession" 的参考. 典型用法:
//
//   #include <agenticdsl/pdk/chat_session.h>
//   using hydraforge::pdk::ChatSession;
//   using hydraforge::pdk::AgentConfig;
//   using hydraforge::pdk::SessionConfig;
//   using hydraforge::pdk::ChatResult;
//
//   // 1. 构造: 必填 engine + bus + registry + 两个 config; 可选 cancellation/timer/i/o/logger/session_manager/resume
//   auto session = std::make_unique<ChatSession>(
//       engine.get(), bus, &engine->get_tool_registry(),
//       AgentConfig{},   // loop_type="react", provider="mock", model="test" 等默认
//       SessionConfig{}, // persist_dir="~/.hydraforge/sessions/", enable_input_thread=false (fail-safe)
//       /*cancellation_registry*/ nullptr,
//       /*timer*/                nullptr,  // D9 lazy: 默认 nullptr, input source 内部 100ms poll clamp
//       /*input*/                 nullptr,  // 默认 StdinInputSource (或 test 注入 InMemoryInputSource)
//       /*logger*/                nullptr,  // 默认 StderrLogger (或 test 注入 CapturingLogger)
//       /*session_manager*/       nullptr,  // 默认 nullptr: 不做 JSONL 持久化
//       /*resume*/                std::nullopt
//   );
//
//   // 2. 单轮对话
//   ChatResult result = session->chat("Hello, world!");
//   if (result.success) { /* render result.response */ }
//
//   // 3. 多轮 (可选 token cancellation)
//   ChatResult result2 = session->chat("Follow-up", cancel_token);
//
//   // 4. 持久化 (T1 Session 持久化)
//   if (session->save_to_disk()) { /* atomic tmp + rename */ }
//
// 完整示例参见 examples/pdk_chat_demo/main.cpp (生产 CLI app, 含 IInputSource/ILogger
// 注入, multi-turn chat + 命令系统 + 会话管理).
// 最小可运行示例: tests/test_pdk_chat_session.cpp (mock-first 单线程测试, 28 cases / 88 assertions).
//
// === 架构概览 ===
//
//   ┌─────────────────────────────────────────────────┐
//   │             ChatSession (public PIMPL)            │
//   ├─────────────────────────────────────────────────┤
//   │  • 持有 UserSession (ADR-0033 3 层 session)       │
//   │  • 每轮: emit user.input → loop/run tool → result │
//   │  • 持久化: load/save JSON + atomic rename          │
//   │  • 队列: steering/follow-up bounded (Phase A)    │
//   │  • 线程: input_thread + budget alert poll         │
//   └─────────────────────────────────────────────────┘
//                  ↓ uses ↓
//   ┌─────────────────────────────────────────────────┐
//   │  DSLEngine (loop/run → LLM 工具链)               │
//   │  IInteractionBus (事件总线)                       │
//   │  IToolRegistry (tool/register/loop)                │
//   │  IInputSource (stdin / mock / pipe, Phase 5 注入)│
//   │  ILogger (stderr / capturer, Phase 5 注入)       │
//   │  ITimerService (optional, input thread wake-up)    │
//   │  SessionManager (optional, JSONL persistence)     │
//   └─────────────────────────────────────────────────┘
//
// === 关键设计决策 (D6.x) ===
//
// D6.1 (Sprint 32): 从 examples 提升到 pdk/, 引入 IInputSource/ILogger 注入
// D6.2 (Sprint 33): agenticdsl::DSLEngine 集成, "loop/run" 工具路径
// D6.3 (Sprint 33+): ResumeToken 序列化恢复 (optional)
// D6.4 (Sprint 33): 输入线程生命周期 (启动时 input_thread_, 停止时 join)
// D6.5 (Sprint 33): Static logger injection for static-context 路径
//                    (ensure_dir_0700 / cleanup_stale 等无 Impl 实例处)
// D6.6 (Sprint 34+): chat-async-io-consumer-loop 队列 API (steering/follow-up)

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <stop_token>

#include <nlohmann/json.hpp>

#include <agenticdsl/contract/ilogger.h>
#include <agenticdsl/contract/iinput_source.h>
#include <agenticdsl/contract/llm_protocol.h>  // Phase 4.2 / #48: RoutingOutcome
#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/contract/iextension_registry.h>   // IExtensionRegistry（Pi #53）
#include <agenticdsl/contract/tool_exposure_policy.h>
#include <agenticdsl/contract/tool_approval.h>   // ToolApprovalGate（1.4b3）
#include <agenticdsl/tools/tool_execution_backend.h>   // IToolExecutionBackend（#34）
#include <agenticdsl/contract/illm_turn.h>   // harness turn 体的 provider 契约 (ADR-0090 §二.4)
#include <agenticdsl/contract/model_catalog.h>   // ThinkingLevel（Pi #17）
#include <agenticdsl/contract/resume_token.h>
#include <agenticdsl/contract/timer_service.h>
#include <agenticdsl/pdk/cancellation_registry.h>
#include <agenticdsl/pdk/resource_roots.h>   // Pi #56：资源目录可扩展

#include <cstddef>
#include <functional>

// === 2026-12-14：去掉 <core/engine.h> + <core/session_manager.h>（SDK 打包前置）===
//
// 动机：这两个是 **monorepo 内部头**（`src/` 下）。它们一旦进入 PDK/SDK 的公开面，
// 内部头就变成公共 ABI（改名 / 改布局 = 破坏下游）。本头里 DSLEngine 与 SessionManager
// **只作指针**（构造参数）⇒ 不必拖进公开面。
//
// ⚠️ 关于本文件 :13-15「Sprint 32 教训：用完整 include 而非 forward decl block」——
// 那条教训针对的是 **forward decl block 被嵌套在别的 namespace 里**（当时变成
// `pdk_chat_demo::agenticdsl` ⇒ 类型不可见）。此处的前向声明写在**全局作用域**
// （`namespace agenticdsl { ... }`，不在 `hydraforge::pdk` 内）⇒ 不落那个坑。
// ⇒ 「用完整 include」这条原则仍然有效：凡**真的用到** DSLEngine / SessionManager
//   成员或类型的 TU，必须**自己**显式 include 内部头，不得依赖本文件传递。
namespace agenticdsl {
class DSLEngine;
class ILLMProvider;
class SessionManager;
}  // namespace agenticdsl

namespace hydraforge::pdk {

/// 压缩检查点的一次请求（Pi #30：宿主据此决定是否放行）。
struct CompactionRequest {
    std::string session_id;
    std::size_t tokens_before = 0;
    std::size_t threshold = 0;
    /// `before_prompt` | `turn_boundary` | `overflow` | `manual`
    std::string reason;
};

/// 宿主对压缩的裁决（#30：可拦截 / 取消）。
enum class CompactionDecision { kProceed, kCancel };

/// 压缩前门控（返回 kCancel ⇒ 本次不压缩，发 `context.compact.failed`）。
using CompactionGate = std::function<CompactionDecision(const CompactionRequest&)>;
/// 摘要生成的可替换实现（返回空串 ⇒ 视为失败，不发 compaction entry）。
using CompactionSummarizer = std::function<std::string(const std::string& prompt)>;

namespace detail {
// 路由 helper (Oracle C2 抽离): 静态上下文统一入口。set 时走 ILogger, 未 set 时
// fallback std::cerr。测试通过此公开声明直接单测路由逻辑 (无需 chmod/root 失败注入)。
void log_static_diag(agenticdsl::LogLevel level, const std::string& msg);
}  // namespace detail

struct AgentConfig {
    std::string loop_type = "react";
    std::string provider = "mock";
    std::string model = "test";
    /// 思考级别（Pi #17；**空 = 不请求**）。见 `agenticdsl::TurnRequest::thinking_level`。
    std::optional<agenticdsl::ThinkingLevel> thinking_level;
    std::string system_prompt;
    std::vector<std::string> tools;
    // === harness turn 体开关 (ADR-0090 §二.1 / §二.7 / §二.10) ===
    /// turn 循环总开关。默认 **false** —— 关闭时保持「一次 chat 一次 DSL 执行」的既有行为；
    /// §二.1 硬要求该开关存在（回滚路径第 1 步依赖它）。
    bool enable_turn_loop = false;
    /// 消息折叠（§二.7）：一次 chat 内的全部 turn 折叠为一条 assistant 消息 = 今天的语义。
    /// 与 enable_turn_loop 是**两个不同开关**（§二.1 明确区分）。
    bool fold_turns = true;
    /// harness turn 上限（ADR-0090 §二.10：取代旧的 agent 步数上限）。用尽**不是失败**：
    /// 返回 stop_reason=max_turns + 已完成的部分结果。
    int max_turns = 50;
    /// 运行时暴露度策略（1.4b2）：覆盖工具自身的 `ToolMetadata::exposure`，
    /// 并支持排除名单（`excludes`）。nullptr = 纯用元数据默认。
    std::shared_ptr<const agenticdsl::ToolExposurePolicy> exposure_policy;

    // === 资源发现目录（Pi #56 / 3.2b）===
    /// **追加**的资源目录（prompts / skills）。默认目录（用户级 + 项目级）保持不变；
    /// 追加目录扫在默认目录**之后** ⇒ 同名时追加目录胜。
    /// 宿主通常由 `hydraforge::pdk::resource_roots_from_env()`（环境变量
    /// `HYDRAFORGE_RESOURCE_DIRS`）填充 ⇒ 用户**不改代码**即可扩展资源目录。
    std::vector<hydraforge::pdk::ResourceRoot> resource_roots;
    int timeout_ms = 300000;
    double budget_limit_usd = 1.0;

    // === 请求组装（Phase 2.1 / Pi #7 #8 #9 #10）===
    /// 是否读取上下文文件（`AGENTS.md` 族 + `SYSTEM.md` / `APPEND_SYSTEM.md`）。
    ///
    /// ⚠️ **库侧默认 false**（fail-safe，AGENTS.md 模式 #5）：库被嵌进别的程序时，
    /// 不该在用户不知情时读取工作目录及其祖先的文件。生产入口 `main.cpp` 显式置 true
    /// （`--no-context-files` 关闭）。仅在 harness 路径（`enable_turn_loop`）生效。
    bool load_context_files = false;
    /// 上下文文件的工作目录（空 = 当前工作目录）。祖先链止于最近的含 `.git` 的目录。
    std::string context_work_dir;

    // === 项目信任（Pi 4.3 / #60 #61，ADR-0092 之后）===
    /// 项目级可执行资源（`<work_dir>/.hydraforge/{skills,prompts}` 与 `./plugins/`）是否加载。
    ///
    /// ⚠️ **库侧默认 true = 保持既有行为**（本字段引入本身不改变任何嵌入方）；
    /// **宿主** MUST 按项目信任判定显式传入（`trust::resolve_project_trust` 的结果）。
    /// 生产入口 `main.cpp` 会传入判定值 —— 未信任时项目级技能/模板/插件均不加载。
    ///
    /// 为什么默认 true 而不是 false：与 `load_context_files` 的 fail-safe 默认相反，
    /// 因为这里的默认值决定的是「嵌入方升级后资源突然消失」还是「嵌入方显式接管安全策略」。
    /// 后者是**行为破坏**，必须由宿主主动选择（design D3 / proposal §Impact 的兼容性段）。
    bool include_project_scope = true;

    // === 压缩 v2（Phase 2.2 / ADR-0079 v1.3 / Pi #19 #20 #27）===
    /// 自动压缩总开关。默认 **true**（与 Pi 一致：长会话必须能自己压缩），
    /// 但只在 harness 路径（`enable_turn_loop` + 已注入 provider）且 `session_manager` 可用时生效。
    /// 回滚路径：置 false ⇒ 不再自动压缩（历史文件无需迁移）。
    bool compaction_enabled = true;
    /// `contextWindow - reserve` 里的 reserve（Pi 默认 16384）。
    std::int64_t compaction_reserve_tokens = 16384;
    /// 保留区目标（Pi 默认 20000）：切点从链尾累计到此值。
    std::size_t compaction_keep_recent_tokens = 20000;

    // === ADR-0096 D3 / E2：run 级限额字段（默认关闭；<=0 = 不限）===
    // ⚠ 不把 budget_limit_usd（默认 1.0，仅告警）升级为硬上限；
    //    timeout_ms 不映射 max_duration_sec。
    double max_cost_usd = -1.0;   ///< run 级成本硬上限（≤0 = 不限）
    int max_llm_calls = -1;       ///< run 级 LLM 调用数上限（≤0 = 不限）
    int max_nodes = -1;           ///< run 级节点数上限（≤0 = 不限）
    int max_duration_sec = -1;    ///< run 级时长上限（≤0 = 不限）
};

struct SessionConfig {
    std::string persist_dir = "~/.hydraforge/sessions/";
    /// 压缩阈值**显式覆盖**。`0`（默认）⇒ 由模型窗口推导
    /// （`compaction_threshold_tokens(lookup_model(model), compaction_reserve_tokens)`）。
    /// 非 0 ⇒ 直接用它（运维/验收需要一个与模型无关的确定性阈值时用）。
    int compact_threshold_tokens = 0;
    bool branch_on_user_request = true;
    // ⚠️ 2026-09-09 默认值从 true 改为 false (fail-safe, AGENTS.md 模式 #5):
    // 默认 true 会让所有 SessionConfig{} 构造的 ChatSession 启动 stdin 读取线程,
    // 在交互终端 (stdin=TTY) 下永久阻塞 → ctest TIMEOUT kill。
    // 生产入口 main.cpp 显式置 true; 需要 stdin 的测试显式置 true。
    bool enable_input_thread = false;  // single-reader mode (chat-async-io-consumer-loop)

    // transcript（SessionWriter）—— 默认关（fail-safe，AGENTS.md 模式 #5）。
    // 开启后会把 D6 白名单 13 个主题（conversation.* / llm.* / tool.execution.* 等）写入
    // `<transcript_dir>/<session_id>.v1.jsonl`。⚠️ `harness.*` **不在**白名单内（ADR-0090 §二.6，2026-11-30 裁决为否）。
    bool enable_transcript = false;
    // 空 = `<persist_dir>/transcripts/`（与 session 树 <id>.jsonl 分离，避免 list_sessions/cleanup_stale 误伤）。
    std::string transcript_dir;
};

struct PluginConfig {
    std::string id;
    std::string path;
    std::string type = "so";      // so | skill | dsl | wasm
    std::string lifecycle = "eager";  // eager | lazy
    std::vector<std::string> activation_events;
    bool requires_isolation = false;
};

struct ObservabilityConfig {
    bool otel_enabled = false;
    std::string endpoint = "http://localhost:4318";
    double sample_rate = 1.0;
    std::string export_format = "otlp+http";
};

struct ChatConfig {
    std::string schema_version = "1.0";
    std::string app_id = "pdk_chat_demo";

    nlohmann::json providers;
    AgentConfig agent;
    std::vector<PluginConfig> plugins;
    nlohmann::json orchestration;
    ObservabilityConfig observability;
    SessionConfig session;
    nlohmann::json safety;

    // 从 JSON 文件加载
    static ChatConfig from_json(const std::string& path);

    // 切换到 mock provider (--mock flag)
    void override_provider(const std::string& provider, const std::string& model);

    void override_system_prompt(const std::string& overwrite,
                                const std::string& append);

    // 校验 manifest（schema 必填字段）
    void validate() const;
};

struct ChatResult {
    std::string response;
    int total_steps = 0;
    int total_tokens = 0;
    double cost_usd = 0.0;
    bool success = true;
    std::string error_message;
    /// #6：未 settled 终止（cancelled / error / max_turns）时仍排在输入队列里的消息**快照**。
    /// 队列本身未被消费 —— 宿主可把它们回吐给输入侧再读一次（不静默丢弃）。
    std::vector<std::string> pending_messages;
    /// Phase 4.2 / #48：本轮**实际派发的物理模型**等路由结果。
    /// ⚠️ 未装配路由 ⇒ 全空（宿主据此不写 model 字段 ⇒ 逐字等价）。
    agenticdsl::RoutingOutcome routing;
    // === ADR-0096 D3/D4 / E2（additive）===
    /// 约束三元组（真值表列；默认 none）；见 design.md §D5。
    std::string constraint_scope = "none";
    std::string constraint_kind = "none";
    std::string constraint_also;
    /// harness stop_reason 透传（settled | max_turns | cancelled | error）；空 = 未设置。
    std::string stop_reason;
    /// ADR-0096 D4：run 级单账本的**只读投影**（逐维度；**禁止跨维度相加**）。
    /// total_tokens = input_tokens + output_tokens（token 维内部相加）；cost 维独立。
    int input_tokens = 0;
    int output_tokens = 0;
    /// 机器可读错误码（如 "BudgetExhausted" / "ProviderError"）；空 = 无。
    std::string error_code;
};

// QueueKind 标识 steering vs follow-up 队列
enum class QueueKind { Steering, FollowUp };

// InputMessage: 从队列取出的消息包装 (chat-async-io-consumer-loop §1.1)
struct InputMessage {
    QueueKind kind;
    std::string text;
};

// ChatSession: 多轮对话编排器
// - 持有 UserSession (ADR-0033)
// - 每轮：emit user.input -> call_tool("loop/run") -> 收集 result
// - 持久化 (load_from_disk/save_to_disk) + Budget 告警轮询
//
// 2026-09-14 实施偏差 (vs plan Task 7.1): 新增 input/logger 参数**追加在末尾**,
// 不插入中间。plan 原设计把新参数插在 cancellation_registry 之前/之后,
// 会让既有 20+ 个调用点 (5-7 参形态) 形参错位 → 全部编译失败。
class ChatSession {
public:
    ChatSession(
        agenticdsl::DSLEngine* engine,
        std::shared_ptr<agenticdsl::IInteractionBus> bus,
        agenticdsl::IToolRegistry* registry,
        const AgentConfig& agent_cfg,
        const SessionConfig& session_cfg,
        std::shared_ptr<CancellationRegistry> registry_arg = nullptr,
        // Sprint 31-32: ITimerService* (nullptr = D9 lazy)。
        // C1 lift 后 timer 仅用于周期性唤醒 input source, self-pipe 归 IInputSource 所有。
        agenticdsl::ITimerService* timer = nullptr,
        // chat-session-pdk-lift C1 (§6.1): I/O 注入。
        // nullptr → Impl 内部 fallback 到 StdinInputSource / StderrLogger,
        // 保持 lift 前行为 (Pattern 5 fail-safe: 显式注入才启用测试替身)。
        std::unique_ptr<agenticdsl::IInputSource> input = nullptr,
        std::unique_ptr<agenticdsl::ILogger> logger = nullptr,
        // Change 2 (§4, Task 0): 观察者指针, nullptr = 不做 JSONL 持久化/恢复。
        // 生命周期由调用方保证 (ChatSession 不持有)。
        agenticdsl::SessionManager* session_manager = nullptr,
        // Change 2 (§6.3): 断线恢复上下文。nullopt = 全新会话。
        std::optional<agenticdsl::ResumeToken> resume = std::nullopt
    );

    ~ChatSession();

    /// 注入 harness turn 体使用的 provider（ADR-0090 §二.4）。
    ///
    /// 必须是**已装饰**（CostTrackingDecorator）的实例 —— 否则用量不经 BudgetController
    /// 记账，§二.5 的「tokens_used > 0」不可达。
    /// 与 `enable_turn_loop` 无关：未开启 turn 循环时注入无副作用。
    void set_provider(std::shared_ptr<agenticdsl::ITurnProvider> provider);

    /// 注入 L1 `ILLMProvider` 并选择是否开启流式桥接（SDK 公共面 streaming 开启入口）。
    ///
    /// 等价于宿主自己构造 `TurnProviderAdapter(provider, enable_streaming)` 后调用
    /// `set_provider()`，但消费方**不必** include `common/llm/turn_provider_adapter.h`
    /// （ADR-AF-005-U3 的上游处置）。
    ///
    /// ⚠️ 适配器持有 `provider` 的**引用**（不拥有）：`provider` 生命周期必须覆盖本会话
    /// 的每次 `chat()`（与 `set_provider` 的装饰器链前置条件相同）。宿主仍应调用
    /// `set_model_capabilities(...)` 装配能力位（ADR-0091 §二.7.4 fail-fast）。
    /// 与 `set_provider()` 互斥：后调用者覆盖先调用者。
    ///
    /// ADR-0096 D2：本方法**同时保留 L1 句柄（非拥有）** ⇒ 本次 `chat()` 的根 run scope
    /// 能解析到同一 L1 provider（`loop/meta_loop` 等 scope 消费者以它为准）。
    void set_llm_provider(agenticdsl::ILLMProvider& provider, bool enable_streaming = false);

    /// ADR-0096 D2：run 级执行作用域的 L1 provider 视图（非拥有）。
    /// 仅在 `set_llm_provider()` 后非空；只 `set_provider(ITurnProvider)` 时为 nullptr
    /// （⇒ 子引擎/scope 消费者返回 `ProviderNotConfigured`，不反向适配 L3→L1）。
    agenticdsl::ILLMProvider* llm_provider_view() const;

    /// ADR-0091 §二.7.4：**装配期能力位**入口（能力表 `available_models()` 的投影）。
    ///
    /// 宿主在**持有 `ILLMProvider` 的装配点**读 `available_models()` ⇒ 用
    /// `agenticdsl::native_tool_capability()`（`src/common/llm/llm_types.h`）得出结论
    /// ⇒ 调用本方法。harness 据此决定走原生协议（`true`）还是自由文本 fallback（`false`）。
    ///
    /// ⚠️ **不调用 ⇒ harness `run()` 启动即 fail-fast**（错误信息点名 `available_models()`）——
    /// 这是刻意的：静默退化成 free_text = 「有能力却不用」的静默退化（ADR-0091 §二.6）。
    ///
    /// ⚠️ **不得**从配置文件 / 环境变量直填本值：能力表是唯一触发源（§二.4）。
    /// ⚠️ 运行期 provider 切换接线后**必须**重算本值或重建会话（否则退化为静态猜测）。
    void set_model_capabilities(std::optional<bool> supports_native_tool_calls);

    /// 注入工具执行后端（#34）：非空时**校验 / 审批 / 审计 / 事件**全部交给它
    /// （ADR-0091 §二.2.3「校验执行点 = ToolCoordinator pipeline」+ §二.2.4「单点发射」）。
    /// 生命周期由宿主保证（ChatSession 不持有）。空 = 内建执行回路（不校验 schema）。
    void set_tool_backend(agenticdsl::IToolExecutionBackend* backend);

    /// 注入扩展注册对象（Pi #53）：扩展事件订阅 + `transform_context` 的落点。
    ///
    /// - 生命周期由宿主保证（ChatSession / harness **不持有**）；空 = 无扩展面
    ///   （既有行为逐字不变）。
    /// - 宿主同时把它注入 `PluginLoader`（插件经 `pdk_register_extension` 订阅）——
    ///   **必须是同一个实例**，否则扩展订阅与派发点不在同一张表上。
    void set_extension_registry(agenticdsl::IExtensionRegistry* registry);

    /// 注入审批门控（1.4b3）：**仅当未注入 tool backend**（`set_tool_backend` 为空）时
    /// 由本地执行回路调用（该回路只对 `ToolExposure::kModelOnly` 的工具调用它）；
    /// **不注入 ⇒ 默认拒绝**（安全默认：没有审批人就不该执行「需审批」的工具）。
    /// 返回 true = 放行；false = 拒绝（`ErrorCode::PermissionDenied`，`tool.execution.end` 照发）。
    ///
    /// ⚠️ **注入 `set_tool_backend` 后本门不生效**：审批改由 backend 的审批链负责
    /// （`CoordinatorBackend`：`host_callback` → 传给它构造参数的 `gate` → 默认拒绝）。
    /// 只调本方法而不给 backend 传审批回调 ⇒ 需审批的工具会被默认拒绝（fail-closed），
    /// 而不是走这里注入的 gate。
    /// ⚠️ 审批判据与 `ToolExposure` 无关（ADR-0092 §D2 解耦）：`kModelOnly` 不再隐含审批语义。
    void set_approval_gate(agenticdsl::ToolApprovalGate gate);

    // === 压缩 v2（Phase 2.2 / ADR-0079 v1.3 / Pi #30）===
    /// 注入压缩前门控（空 = 一律放行）。返回 `kCancel` ⇒ 本次压缩被取消并记 `context.compact.failed`。
    void set_compaction_gate(CompactionGate gate);
    /// 替换摘要生成方式（空 = 用注入的 turn provider 生成）。返回空串视为失败。
    void set_compaction_summarizer(CompactionSummarizer summarizer);
    /// 手动触发一次压缩（`/compact` 用）。
    /// @return 落盘摘要的字节数；0 = 未压缩（未超阈值 / 无 provider / 被门控取消 / 失败）
    std::size_t compact_now();

    /// 换枝并留下分支摘要（Pi #28 / ADR-0079 v1.3 D18）。
    ///
    /// 语义：把**当前分支的叶**作为「被弃路径的叶」生成摘要，追加一条 `branch_summary`
    /// entry（`parent_id` = 换枝点、`branch_id` = 目标分支），再切到目标分支并用投影重建历史。
    /// ⇒ 换枝后新枝上下文含该摘要（`role == "user"`），旧枝在「文件序最后一条」口径下仍保有其叶。
    ///
    /// @param branch_id 目标分支（必须已存在）
    /// @return 落盘摘要的字节数；0 = 未换枝（无 SessionManager / 无 provider / 摘要失败）
    std::size_t switch_branch_with_summary(const std::string& branch_id);

    /// 运行期改模型并**落一条 `model_change` entry**（Pi #17 / ADR-0079 v1.3 D18）。
    ///
    /// 与 `request_model_switch()` 的区别：后者只是「记录偏好」（provider 切换尚未接线），
    /// 本方法改的是**实际生效的模型名**（下一轮 harness 请求就用它）并留下可审计的 entry。
    /// 未注入 SessionManager ⇒ 只改内存（不落 entry），返回 false。
    bool set_model(const std::string& model);

    /// 运行期改**思考级别**并落一条 `thinking_level` entry（Pi #17 的第二半）。
    ///
    /// 与 `set_model()` 同型：改**实际生效**的级别（下一轮请求就用它）并留下可审计的 entry。
    /// 两种返回值的语义（⚠️ 与 `set_model` 一致，**不可**用来判断「级别是否设置成功」）：
    /// - `true`  ⇒ 级别已生效**且**落了一条 entry；
    /// - `false` ⇒ **未落 entry**（未注入 SessionManager）—— 但级别**已在内存生效**。
    ///
    /// ⚠️ 本方法**不**校验「当前模型是否支持该级别」：级别目录在模型目录里、
    /// ChatSession 层拿不到 ⇒ 宿主侧再写一份校验就是第二套判据。
    /// 不被支持时由 provider 侧按既有口径**可读拒绝**（#45 的裁剪语义）。
    bool set_thinking_level(agenticdsl::ThinkingLevel level);

    /// 历史中**已落盘**部分的 entry id（与 `history()` 按下标对齐；未落盘的尾巴不在其中）。
    /// Pi #16 的编辑入口靠它定位目标。
    std::vector<std::string> history_entry_ids() const;

    /// 编辑上下文（Pi #16）：追加一条 `context_edit` entry，只影响**投影**。
    ///
    /// - 原始 entry 不改、计费不改（INV-3）
    /// - `replacement` 为空 ⇒ 该消息**完全不进上下文**
    /// - 同一目标多次编辑 ⇒ **后者胜**
    ///
    /// @return 是否成功（无 SessionManager / entry_id 不存在 ⇒ false）
    bool edit_context(const std::string& entry_id,
                      std::optional<std::string> replacement);

    // Request cancellation of any in-flight chat operation.
    void request_stop();

    /// 释放会话持有的运行时资源（**幂等**）。Pi #70 的 SDK 边界：
    /// - 取消在途 run（`request_stop()`）并关闭输入线程；
    /// - 释放 provider / harness 引用 ⇒ 宿主可安全卸载插件 `.so`；
    /// - 之后 `chat()` 一律返回失败（`error_message == "session disposed"`），不再产生事件。
    ///
    /// ⚠ 调用方保证**没有并发的 `chat()`**（本方法不等待在途 run 结束，只请求取消）。
    void dispose();

    // Wave 3-A Phase C: request model switch for next turn.
    // Returns true if accepted, false if rejected (e.g., mock mode + non-mock provider).
    bool request_model_switch(const std::string& provider_name);

    // Wave 3-A Phase C: get pending model switch target (empty = no pending switch).
    std::string next_model() const;

    // Existing API: now with optional stop_token
    ChatResult chat(const std::string& user_input);
    ChatResult chat(const std::string& user_input, std::stop_token token);

    const std::string& session_id() const { return session_id_; }

    /// 把 transcript（`SessionWriter`）的缓冲区同步刷到磁盘。未启用 transcript 时为 no-op。
    /// 供宿主在关键节点（退出 / 测试读取前）保证可读；正常读取也可先析构（析构会 drain + flush）。
    void flush_transcript();

    std::vector<nlohmann::json> history() const;

    // === Queue infrastructure (Phase A: steering + follow-up bounded queues) ===
    // queue_size returns current entry count (thread-safe, O(1))
    size_t queue_size(QueueKind kind) const;

    // try_clear_queue atomically empties the queue, returns count cleared
    size_t try_clear_queue(QueueKind kind);

    /// 清空队列并**返回被清掉的文本**（Pi #67 的 `clear_queue` 语义：客户端要拿回被丢弃的
    /// 文本好放回编辑框）。
    ///
    /// 与 `try_clear_queue`（只回计数）并存：后者保留给既有调用点。
    /// 计数不变量与 `try_clear_queue` 一致（`pending_input_count_` 同步扣减）。
    std::vector<std::string> drain_queue(QueueKind kind);

    // Test-only injection helpers (production code uses input thread)
    bool try_push_steering_for_test(const std::string& msg);
    bool try_push_follow_up_for_test(const std::string& msg);

    /// 生产级输入注入（Pi #67 RPC 命令面用）。
    ///
    /// 与 `try_push_*_for_test` 是**同一实现**（同一把队列锁、同一套容量与唤醒语义），
    /// 区别只是命名：RPC 模式下「stdin 命令通道」就是**正当的生产输入源**
    /// （与交互模式的输入线程同位），不该借用 `_for_test` 名字。
    /// 线程安全：可在一次 `chat()` **进行中**调用（steering 会在下一个 turn 边界注入）。
    /// @return true = 已入队；false = 队列满（丢弃）。
    bool push_steering(const std::string& msg);
    bool push_follow_up(const std::string& msg);

    // === Pi #71（批次 2）：从某条 user message 开新分支 ===

    /// 预备「从 `node_id` 开一条新分支」（Pi 的 `/tree` 选中 user message 的语义）。
    ///
    /// 校验：`node_id` 必须是**本会话树里的一条 user 消息** ⇒ 否则返回 false 并给出可读原因
    /// （**零状态改动**）。成功 ⇒ 记住该起点；**下一条 user 消息落盘时**先 fork 出新分支
    /// （⇒ 该消息落在新分支，**原分支不变**），随后暂存态被清除。
    ///
    /// ⚠️ 与 `switch_branch_with_summary()` 的区别：那是**换到已有分支**（并写分支摘要）；
    /// 本方法是**从某个历史点派生新分支**（Pi 的「编辑并提交 ⇒ 创建另一条分支」）。
    bool prepare_branch_from(const std::string& node_id, std::string* error = nullptr);

    /// 暂存态查询（可观测 / 测试用）。
    std::string pending_branch_from() const;

    /// 清除暂存态（放弃「从某点开新分支」的预备）。
    void clear_pending_branch_from();

    // === chat-async-io-consumer-loop §1.x consumer API ===
    // try_pop_input: non-blocking priority pop (steering > follow-up); returns nullopt if both empty
    std::optional<InputMessage> try_pop_input();

    // pop_next_input: blocking pop with timeout; returns nullopt on timeout OR shutdown
    std::optional<InputMessage> pop_next_input(std::chrono::milliseconds timeout);

    // try_peek_input: non-blocking peek at front (steering > follow-up); does NOT consume
    std::optional<InputMessage> try_peek_input() const;

    // §7.4 fix: distinguish timeout vs shutdown (true after EOF / signal)
    bool is_input_thread_shutdown() const;

    // === T1: Session 持久化 (design.md §Session 持久化) ===
    //
    // 1.5 起：**JSONL 树（SessionManager）是唯一写者**。
    //   - 注入了 SessionManager 时：会话由 `persist_messages` 逐轮写入 `<persist_dir>/<id>.jsonl`；
    //     本类不再写 legacy JSON 快照（两个写者 = 本批要消灭的漂移）。
    //   - 未注入 SessionManager（嵌入方）：保留 legacy JSON 快照（`<persist_dir>/<id>.json`）读写。
    //
    // 加载 session：
    //   1) 优先从 JSONL 树恢复（open + load_jsonl + build_context_entries）；
    //   2) JSONL 为空但存在 legacy JSON ⇒ 先 `SessionManager::migrate_legacy_json` 迁移再恢复；
    //   3) 都没有 ⇒ 返回 false（不抛异常）。
    bool load_from_disk(const std::string& session_id);

    /// 切到**空**的新会话（Pi #67 的 `new_session` 语义）。
    ///
    /// 与 `load_from_disk` 的区别：后者要求目标会话**已有内容**（JSONL 为空 ⇒ 恢复失败 ⇒
    /// 上下文原样保留）；本方法**无条件清空**内存上下文并把落点切到新会话 ⇒ 适合「开新会话」。
    /// @return false = `session_id` 为空（参数非法）；成功时内存上下文为空、transcript 落点已切。
    bool reset_session(const std::string& session_id);

    // 保存当前 session 到磁盘。
    //   注入了 SessionManager ⇒ **不写文件**（JSONL 单写者已落盘），返回 true = 「会话已持久化」。
    //   未注入 ⇒ 写 legacy JSON 快照（原子写入: tmp + rename）。
    bool save_to_disk();

    // 列出 persist_dir 下的所有 session_id（主形态 *.jsonl；兼容列举 legacy *.json）
    static std::vector<std::string> list_sessions(const std::string& persist_dir);

    // 清理 >24h 未活跃的 session 文件（启动时调用）。
    // 覆盖 *.jsonl（JSONL 树）与 *.json（legacy 快照）。
    // @param keep_session_id 正在使用的会话 id —— 不清理（否则「恢复旧会话」会删掉自己的文件）
    static void cleanup_stale(const std::string& persist_dir, long long max_age_seconds = 86400,
                              const std::string& keep_session_id = "");

    // === T1: Budget 告警线程安全 (design.md §线程模型) ===
    // bus 回调置位此 flag; 主循环检查后渲染告警并重置
    std::atomic<bool> budget_alert_flag_{false};

    // 检查并消费 budget alert (主线程调用, 返回 true 表示有告警需渲染)
    bool consume_budget_alert();

    // chat-session-static-logger-injection: 进程级 default logger, 用于 ensure_dir_0700
    // / cleanup_stale 等无 Impl 实例的静态上下文。线程安全约束: main 启动期 set 一次,
    // 之后只读; 测试串行 set/clear。Meyers singleton per-binary (每个 link 单元独立副本)。
    static void set_default_logger(std::unique_ptr<agenticdsl::ILogger> logger);
    static agenticdsl::ILogger* get_default_logger();
    static void clear_default_logger();  // 显式 reset (测试 teardown)

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
    std::string session_id_;

    static std::unique_ptr<agenticdsl::ILogger>& default_logger_slot();
};

}  // namespace hydraforge::pdk
