// pdk/chat_session/src/chat_session.cpp
// ChatSession 实现 (PDK lift)
// 关联: agenticdsl/pdk/chat_session.h, docs/adr/adr-0060-agent-composition.md
// 日期: 2026-09-11
//
// Lift 溯源: examples/pdk_chat_demo/chat_session.cpp (namespace pdk_chat_demo)。
// 本次 lift 相对原实现的两处结构性变更 (§6.1 + A3):
//   1. std::cin/std::cerr 直连 → IInputSource/ILogger 注入 (可测试)
//   2. Self-pipe 所有权从 Impl 移到 IInputSource —
//      Impl 不再持有 pipe_read_fd_/pipe_write_fd_/pipe2(),
//      timer callback 改调 input_->wake() (幂等唤醒, 不关闭输入源)。
//      Sprint 31 语义保留: poll 多 fd + 100ms clamp + EINTR 重试仍在
//      StdinInputSource::read_line 内 (A3 禁止回退裸 getline)。
//
// 锁顺序契约 (per 2026-09-16 fix-loop-run-return-contract, 文档化 pre-existing):
//   1. steering_mutex_ /  follow_up_mutex_   (双队列锁, Impl 内部)
//   2. input_cv_mutex_                       (pop_next_input 等待)
//   3. cancellation_mutex_                   (chat() line 452, 494 — 本 change 触及路径)
//   4. SessionManager write_mutex_           (flush_append, 经 persist_turn)
//   5. SessionManager index_mutex_           (open/flush_append 内部路径, SessionManager 自身保证)
// 禁止反向持有。SessionManager 内部 index → write  反向路径属
// fix-session-manager-lock-order-inversion (archive) pre-existing known-issue,
// 本 change 不触碰。

#include "agenticdsl/pdk/chat_session.h"
#include "agenticdsl/policy/path_policy.h"   // 1.6：截断落盘根的 PathPolicy（ADR-0004）
#include "common/utils/path_expansion.h"     // `~` 展开（与 SessionManager 共用单一实现）
#include "core/session_writer.h"             // transcript（ADR-0079 D6；本文件的 enable_transcript 开关）
#include "core/compaction.h"                // 压缩 v2（ADR-0079 v1.3）：切点 / 摘要模板
#include "agenticdsl/contract/model_catalog.h"  // compaction_threshold_tokens / lookup_model
#include "request_assembly.h"                // Phase 2.1：#7/#8/#9/#10 请求组装（system 分段 + AGENTS.md）
#include "common/llm/llm_types.h"            // ILLMProvider（set_llm_provider 的 L1 入口）
#include "common/llm/turn_provider_adapter.h" // L1 → L3 适配器
#include "common/runtime/run_ledger.h"        // ADR-0096 D3/D4：run 级单账本

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <queue>
#include <thread>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <utility>

#include <core/engine.h>
#include <core/types/tool_result.h>
#include <agenticdsl/types/layered_context.h>
#include <agenticdsl/contract/itool_registry.h>
#include "agent_harness.h"   // harness turn 体 (ADR-0090 §二.1)
#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/event_builder.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/contract/ilogger.h>
#include <agenticdsl/contract/iinput_source.h>
#include <agenticdsl/contract/timer_service.h>
#include <modules/budget/budget_controller.h>

// I/O 默认实现 (生产 fallback)
#include "common/io/stdin_input_source.h"
#include "common/io/stderr_logger.h"

namespace hydraforge::pdk {

namespace {

std::string ptr_to_str(void* p) {
    std::ostringstream ss;
    ss << reinterpret_cast<uintptr_t>(p);
    return ss.str();
}

// T1.2: 展开 ~ 为 HOME 目录 —— 委托给公共实现（common/utils/path_expansion.h）。
// 两处各写一份时曾漏展开（SessionManager 侧未展开 ⇒ cwd 下出现字面 `~/` 目录），
// 故收敛为单一实现；语义差异：`~user` 形式不再被误展开成 `$HOME` + "user/..."。
std::string expand_home(const std::string& path) {
    return agenticdsl::expand_home_path(path);
}

// T1.10: 创建目录权限 0700
bool ensure_dir_0700(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        const std::string msg = "[session] create_directories failed: " + dir.string()
                              + " (" + ec.message() + ")";
        detail::log_static_diag(agenticdsl::LogLevel::kError, msg);
        return false;
    }
    if (chmod(dir.c_str(), 0700) != 0) {
        const std::string msg = "[session] chmod 0700 failed: " + dir.string();
        detail::log_static_diag(agenticdsl::LogLevel::kError, msg);
    }
    return true;
}

constexpr int kSessionSchemaVersion = 1;
constexpr size_t kDefaultQueueCapacity = 32;

/// ADR-0096 D1：取消注册的 RAII 守卫 —— 正常返回 / 异常 / 取消三条路径都释放注册项。
/// 旧实现在异常路径下不 unregister ⇒ CancellationRegistry 残留活跃条目。
struct CancellationRegistrationGuard {
    hydraforge::pdk::CancellationRegistry* registry = nullptr;
    std::mutex* mutex = nullptr;
    std::stop_token* current_token = nullptr;
    std::string* current_id = nullptr;
    std::string id;

    void release() {
        if (id.empty()) return;
        if (registry != nullptr) registry->unregister(id);
        if (mutex != nullptr) {
            std::lock_guard<std::mutex> lock(*mutex);
            if (current_token != nullptr) *current_token = std::stop_token{};
            if (current_id != nullptr) current_id->clear();
        }
        id.clear();
    }
    ~CancellationRegistrationGuard() { release(); }
};

}  // namespace

// --- ChatConfig ---

ChatConfig ChatConfig::from_json(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) {
        throw std::runtime_error("Cannot open config: " + path);
    }
    nlohmann::json j;
    f >> j;
    ChatConfig cfg;

    cfg.schema_version = j.value("schema_version", "1.0");
    cfg.app_id = j.value("app_id", "pdk_chat_demo");

    if (j.contains("providers")) cfg.providers = j["providers"];
    if (j.contains("orchestration")) cfg.orchestration = j["orchestration"];
    if (j.contains("safety")) cfg.safety = j["safety"];

    if (j.contains("agent")) {
        auto& a = j["agent"];
        cfg.agent.loop_type = a.value("loop_type", "react");
        cfg.agent.provider = a.value("provider", "mock");
        cfg.agent.model = a.value("model", "test");
        cfg.agent.system_prompt = a.value("system_prompt", "");
        if (a.contains("tools")) {
            for (auto& t : a["tools"]) cfg.agent.tools.push_back(t.get<std::string>());
        }
        // harness turn 体开关 (ADR-0090 §二.1 / §二.7 / §二.10)
        cfg.agent.enable_turn_loop = a.value("enable_turn_loop", false);
        cfg.agent.fold_turns = a.value("fold_turns", true);
        cfg.agent.max_turns = a.value("max_turns", 50);
        cfg.agent.timeout_ms = a.value("timeout_ms", 300000);
        cfg.agent.budget_limit_usd = a.value("budget_limit_usd", 1.0);
        // 压缩 v2（ADR-0079 v1.3）：阈值 = contextWindow - reserve
        cfg.agent.compaction_enabled = a.value("compaction_enabled", true);
        cfg.agent.compaction_reserve_tokens =
            a.value("compaction_reserve_tokens", static_cast<std::int64_t>(16384));
        cfg.agent.compaction_keep_recent_tokens = a.value(
            "compaction_keep_recent_tokens", static_cast<std::size_t>(20000));
        // 请求组装（Phase 2.1）：上下文文件 + 技能 / prompt 模板同受该开关控制
        cfg.agent.load_context_files = a.value("load_context_files", false);
        cfg.agent.context_work_dir = a.value("context_work_dir", "");
        // Pi 4.3 / #60：配置文件**不是**信任来源（项目内文件是被审对象），
        // 这里只提供"宿主显式关闭"的通道；默认 true = 既有行为。
        // 生产入口 main.cpp 用它覆写为信任判定的结果。
        cfg.agent.include_project_scope = a.value("include_project_scope", true);
    }

    if (j.contains("plugins")) {
        for (auto& p : j["plugins"]) {
            PluginConfig pc;
            pc.id = p.value("id", "");
            pc.path = p.value("path", "");
            pc.type = p.value("type", "so");
            pc.lifecycle = p.value("lifecycle", "eager");
            pc.requires_isolation = p.value("requires_isolation", false);
            if (p.contains("activation_events")) {
                for (auto& e : p["activation_events"]) {
                    pc.activation_events.push_back(e.get<std::string>());
                }
            }
            cfg.plugins.push_back(std::move(pc));
        }
    }

    if (j.contains("observability")) {
        auto& o = j["observability"];
        cfg.observability.otel_enabled = o.value("otel_enabled", false);
        cfg.observability.endpoint = o.value("endpoint", "http://localhost:4318");
        cfg.observability.sample_rate = o.value("sample_rate", 1.0);
        cfg.observability.export_format = o.value("export_format", "otlp+http");
    }

    if (j.contains("session")) {
        auto& s = j["session"];
        cfg.session.persist_dir = s.value("persist_dir", "~/.hydraforge/sessions/");
        cfg.session.compact_threshold_tokens = s.value("compact_threshold_tokens", 0);
        cfg.session.branch_on_user_request = s.value("branch_on_user_request", true);
    }

    return cfg;
}

void ChatConfig::override_provider(const std::string& provider, const std::string& model) {
    this->agent.provider = provider;
    this->agent.model = model;
}

void ChatConfig::override_system_prompt(const std::string& overwrite,
                                        const std::string& append) {
  if (!overwrite.empty()) {
    agent.system_prompt = overwrite;
  }
  if (!append.empty()) {
    if (!agent.system_prompt.empty()) {
      agent.system_prompt += "\n";
    }
    agent.system_prompt += append;
  }
}

void ChatConfig::validate() const {
    if (schema_version != "1.0") {
        throw std::runtime_error("Unsupported schema_version: " + schema_version);
    }
    if (app_id.empty()) {
        throw std::runtime_error("app_id is required");
    }
    if (agent.provider.empty() || agent.model.empty()) {
        throw std::runtime_error("agent.provider and agent.model are required");
    }
    if (agent.max_turns <= 0) {
        throw std::runtime_error("agent.max_turns must be > 0");
    }
    if (agent.timeout_ms <= 0) {
        throw std::runtime_error("agent.timeout_ms must be > 0");
    }
}

// --- ChatSession::Impl ---

class ChatSession::Impl {
public:
    agenticdsl::DSLEngine* engine;
    std::shared_ptr<agenticdsl::IInteractionBus> bus;
    agenticdsl::IToolRegistry* registry;
    AgentConfig agent_cfg;
    SessionConfig session_cfg;
    std::vector<nlohmann::json> messages;
    std::string provider_mode;
    // harness turn 体 (ADR-0090): provider 经 ITurnProvider 契约持有
    std::shared_ptr<agenticdsl::ITurnProvider> turn_provider_;
    // ADR-0096 D2: L1 provider 句柄（非拥有；`set_llm_provider()` 设置 ⇒ run scope 的解析来源）。
    agenticdsl::ILLMProvider* llm_provider = nullptr;
    std::unique_ptr<AgentHarness> harness_;
    // ADR-0091 §二.7.4：装配期能力位（能力表 available_models() 的投影）。
    // nullopt = 未填 ⇒ harness run 启动即 fail-fast（错误信息点名 available_models()）。
    std::optional<bool> model_capabilities_;
    std::string persist_dir_expanded;

    // === Pi #57 残余：技能作用域（allowed-tools ⇒ 未列工具对模型不可见）===
    // 技能列表（懒发现一次）；作用域 = 当前生效技能的 `allowed-tools`（粘性：技能被读入后
    // 持续生效，直到读到另一个技能）。
    // Pi #71（批次 2）：「从某条 user message 开新分支」的暂存态。
    std::string pending_branch_from_;
    mutable std::mutex pending_branch_mutex_;
    // 本轮是否因 pending 暂存态而 fork 出了新分支（⇒ 轮末要重建投影）。
    bool branch_forked_this_turn_ = false;

    std::vector<SkillEntry> skills_;
    bool skills_discovered_ = false;
    std::optional<std::vector<std::string>> skill_scope_;

    // === 压缩 v2 (ADR-0079 v1.3 / Pi #30) ===
    CompactionGate compaction_gate_;
    CompactionSummarizer compaction_summarizer_;
    /// 最近一次投影的 entry id（与 `messages` 的已落盘前缀按下标对齐）。
    std::vector<std::string> last_projection_ids_;
    /// 本轮对话在 `messages` 里的起点（= 尚未落盘的那段尾巴的起点）。
    /// 压缩后重建 `messages` 时必须把这段尾巴接回去（否则会丢掉本轮输入）。
    std::size_t in_flight_from_index_ = 0;

    // Cancellation state (Phase B: chat-async-io-cancellation-chain)
    // current_cancellation_id_ / current_token_ 由 chat() 线程写, request_stop() 任意
    // 线程读 → 需 mutex 保护 (2026-09-14 TSan 暴露的 pre-existing data race,
    // baseline examples/pdk_chat_demo/chat_session.cpp:348/384 同缺陷)。
    std::shared_ptr<CancellationRegistry> cancellation_registry_;
    mutable std::mutex cancellation_mutex_;
    std::string current_cancellation_id_;
    std::stop_token current_token_;

    // Wave 3-A Phase C: pending model switch target (next turn will swap to this)
    std::string next_model_;
    mutable std::mutex next_model_mutex_;

    // Async queue infrastructure (Phase A)
    std::queue<std::string> steering_queue_;
    std::queue<std::string> follow_up_queue_;
    mutable std::mutex steering_mutex_;
    mutable std::mutex follow_up_mutex_;
    size_t capacity_ = kDefaultQueueCapacity;

    // chat-async-io-consumer-loop §1.5: condition variable + atomic counter for blocking pop
    std::condition_variable input_cv_;
    std::mutex input_cv_mutex_;
    std::atomic<size_t> pending_input_count_{0};

    // chat-async-io-consumer-loop §5.3: stop_poll_ flag for interrupt_thread RAII GuardChatScope
    std::atomic<bool> stop_poll_{false};

    // Input thread (async producer)
    std::thread input_thread_;
    std::atomic<bool> stop_input_thread_{false};
    /// Pi #70：`dispose()` 之后的会话不再接受 `chat()`（幂等标记）。
    std::atomic<bool> disposed_{false};

    // === ADR-0096 E1 · AC-E1-2(d)：dispose() = 「请求取消 + 不等待在途 run」 ===
    //
    // `dispose()` 立即返回（不 join 在途 run），但**不得**在 run 仍在执行时销毁
    // `harness_`（run 内部还在用 `this` ⇒ UAF）。故：
    //   · `active_runs_`：当前在途 run 计数（进入 harness 分支 +1 / 离开 -1）；
    //   · `harness_reset_pending_`：dispose() 撞上在途 run 时置位 ⇒ 由最后一个
    //     离开的 run 执行实际释放（见 `leave_run()`）。
    std::atomic<int> active_runs_{0};
    std::atomic<bool> harness_reset_pending_{false};

    // === Sprint 30 timer (D9 lazy) ===
    agenticdsl::ITimerService* timer_ = nullptr;
    // fix-tsan-residual-2026-09-15: periodic_id_ 改 atomic。~Impl() (line 295) 与
    // input_thread_main TimerGuard 析构 (line 879) 并发 write-write race → TSan 报告。
    std::atomic<agenticdsl::ITimerService::TimerId> periodic_id_{0};
    std::atomic<bool> shutdown_check_pending_{false};
    // fix-tsan-residual-2026-09-15: timer callback `[this]` capture 在
    // timer_->cancel() 返回后仍可能 in-flight (per ITimerService contract line 86
    // "cancel 与 callback 不互斥")。~Impl() 必须 barrier wait 保证 callback 结束前
    // 不进入 step ② timer_=nullptr. 计数 + cv 同步模式。
    std::atomic<int> in_flight_callbacks_{0};
    std::mutex in_flight_mutex_;
    std::condition_variable in_flight_cv_;

    // === chat-session-pdk-lift C1: I/O 注入 (取代 Impl 自有 self-pipe + std::cin/cerr) ===
    std::unique_ptr<agenticdsl::IInputSource> input_;
    std::unique_ptr<agenticdsl::ILogger> logger_;

    // === chat-session-pdk-lift C2: SessionManager 集成 ===
    agenticdsl::SessionManager* session_manager_ = nullptr;
    /// 1.6：截断落盘根的 PathPolicy（把落盘锁在 persist_dir 内；nullptr = 未配置）
    std::shared_ptr<agenticdsl::PathPolicy> output_path_policy_;
    std::string current_branch_id_ = "main";
    std::string last_node_id_;   // 分支链尾, 供 append 挂 parent_id
    // Phase 4.2 / #48：最近一次**实际派发的物理模型**（压缩阈值按它算；空 = 未装配路由）。
    std::string last_physical_model_;
    std::string active_session_id_;  // SessionManager 侧 session_id (JSONL 文件名)

    // transcript（SessionWriter）：enable_transcript 开启时自持；`harness.*` 不经此路径
    // （ADR-0090 §二.6 裁决为否）。
    bool enable_transcript_ = false;
    std::string transcript_dir_expanded;
    std::unique_ptr<agenticdsl::SessionWriter> transcript_;

    /// 按当前 session_id 创建/重建 writer（load_from_disk 换 id 后必须重建，否则文件名仍是旧 id）。
    void reset_transcript_writer(const std::string& session_id) {
        if (!enable_transcript_ || !bus) return;
        if (transcript_) {
            transcript_->stop();
            transcript_.reset();
        }
        agenticdsl::SessionWriterConfig cfg;
        cfg.session_writer_enabled = true;  // 仅语义标注：SessionWriter ctor 不读此字段，gate 在 enable_transcript_
        cfg.session_id = session_id;
        cfg.writer_dir = transcript_dir_expanded.empty()
                             ? std::filesystem::path(persist_dir_expanded) / "transcripts"
                             : std::filesystem::path(transcript_dir_expanded);
        transcript_ = std::make_unique<agenticdsl::SessionWriter>(cfg, bus);
    }

    Impl(
        agenticdsl::DSLEngine* e,
        std::shared_ptr<agenticdsl::IInteractionBus> b,
        agenticdsl::IToolRegistry* r,
        const AgentConfig& a,
        const SessionConfig& s,
        std::shared_ptr<CancellationRegistry> registry_arg,
        agenticdsl::ITimerService* timer,
        std::unique_ptr<agenticdsl::IInputSource> input,
        std::unique_ptr<agenticdsl::ILogger> logger,
        agenticdsl::SessionManager* session_manager,
        std::optional<agenticdsl::ResumeToken> resume
    ) : engine(e), bus(std::move(b)), registry(r), agent_cfg(a), session_cfg(s),
        provider_mode(a.provider),
        persist_dir_expanded(expand_home(s.persist_dir)),
        timer_(timer),
        // §4.0.2/§4.0.9 NC3: shared registry if provided, else fallback self-owned
        cancellation_registry_(registry_arg ? registry_arg : std::make_shared<CancellationRegistry>()),
        // Pattern 5 fail-safe: 显式注入才用替身, 否则生产默认实现
        input_(input ? std::move(input) : std::make_unique<agenticdsl::StdinInputSource>()),
        logger_(logger ? std::move(logger) : std::make_unique<agenticdsl::StderrLogger>()),
        session_manager_(session_manager) {
        // transcript 开关（默认关）：gate 只在这里；SessionWriterConfig::session_writer_enabled
        // 目前不被 SessionWriter 读取，不要拿它当开关。
        enable_transcript_ = s.enable_transcript;
        transcript_dir_expanded = expand_home(s.transcript_dir);
        // harness turn 体 (ADR-0090): 与 ChatSession 同生命周期。
        // provider 未注入前 harness 不可用 ⇒ chat() 走既有 DSL 路径。
        if (registry) {
            harness_ = std::make_unique<AgentHarness>(*registry, bus.get());
            // Pi #20「工具批次后」检查点（ADR-0079 v1.3）：每轮 provider 调用前给压缩一次机会。
            // 返回非空 = 用压缩后的投影替换本次 run 的历史（run 内 conversation 不受影响）。
            harness_->set_turn_boundary_hook(
                [this](std::size_t request_tokens)
                    -> std::optional<std::vector<agenticdsl::ChatMessage>> {
                    // 决策用「本次请求体量」（含 run 内 tool 回填），压缩对象仍是已落盘投影 ——
                    // 若落盘部分本身没有合法切点，maybe_compact 会返回 0（不会反复空转）。
                    if (maybe_compact("turn_boundary", /*force=*/false, request_tokens) == 0) {
                        return std::nullopt;
                    }
                    return build_harness_history();
                });
            HarnessConfig hcfg;
            hcfg.max_turns = agent_cfg.max_turns;
            hcfg.fold_turns = agent_cfg.fold_turns;
            hcfg.tools = agent_cfg.tools;
            hcfg.model = agent_cfg.model;
            hcfg.thinking_level = agent_cfg.thinking_level;   // Pi #17：思考级别随请求下发
            hcfg.exposure_policy = agent_cfg.exposure_policy;   // 1.4b2：运行时暴露度策略
            // Pi #57 残余：技能作用域 ⇒ 未列工具对模型不可见（复用 1.4 暴露度机制）。
            hcfg.skill_scope_resolver = [this](const std::string& tool_name,
                                               const std::string& arguments) {
                return resolve_skill_scope(tool_name, arguments);
            };
            // 1.6 / ADR-0091 §二.2.5：截断后落盘到 <persist_dir>/<session_id>/，
            // 并用 PathPolicy 把落盘根锁在 persist_dir 内（ADR-0004 约束）。
            if (!persist_dir_expanded.empty()) {
                hcfg.tool_output_limit.dump_root = persist_dir_expanded;
                if (!output_path_policy_) {
                    auto policy = std::make_shared<agenticdsl::PathPolicy>();
                    policy->allowed_prefixes = {persist_dir_expanded};
                    output_path_policy_ = std::move(policy);
                }
                hcfg.tool_output_limit.policy = output_path_policy_.get();
            }
            harness_->set_config(hcfg);
            // #5 / #6：turn 边界取 steering；未 settled 终止时把剩余排队消息快照回吐宿主。
            // 两个回调都只碰本 Impl 的队列（锁内读写），不跨会话共享状态。
            harness_->set_steering_source([this]() -> std::optional<std::string> {
                std::lock_guard<std::mutex> lock(steering_mutex_);
                if (steering_queue_.empty()) return std::nullopt;
                std::string msg = std::move(steering_queue_.front());
                steering_queue_.pop();
                pending_input_count_.fetch_sub(1, std::memory_order_acq_rel);
                return msg;
            });
            harness_->set_pending_snapshot([this]() {
                // **只读快照**（不 pop）：消息仍留在队列里可被输入侧再读一次（ADR-0090 V5）。
                std::vector<std::string> pending;
                {
                    std::lock_guard<std::mutex> lock(steering_mutex_);
                    auto q = steering_queue_;
                    while (!q.empty()) { pending.push_back(q.front()); q.pop(); }
                }
                {
                    std::lock_guard<std::mutex> lock(follow_up_mutex_);
                    auto q = follow_up_queue_;
                    while (!q.empty()) { pending.push_back(q.front()); q.pop(); }
                }
                return pending;
            });
            // §二.5：harness 的 provider 调用计入同一 budget controller 的调用数上限
            if (engine) {
                agenticdsl::DSLEngine* eng = engine;
                harness_->set_llm_call_consumer(
                    [eng] { return eng->get_budget_controller().try_consume_llm_call(); });
            }
        }
        if (!persist_dir_expanded.empty()) {
            ensure_dir_0700(persist_dir_expanded);
        }
        if (resume.has_value() && session_manager_ != nullptr) {
            hydrate_from_resume(*resume);
        }
        if (session_cfg.enable_input_thread) {
            input_thread_ = std::thread([this]() { input_thread_main(); });
        }
    }

    ~Impl() {
        // ── chat-session-impl-dtor-race（2026-12-02）────────────────────────────
        // 顺序原则：**先停并 join input thread，再做 timer 收尾**。
        // `input_thread_main` 是 `timer_` 的唯一读者（:1351 读它决定是否注册 periodic，
        // :1381 把它交给 TimerGuard）；旧顺序先 cancel/写 `timer_` 再 join ⇒ writer 与
        // reader 并发（TSan: data race）。join 之后所有 `timer_` 访问都是单线程。
        // ───────────────────────────────────────────────────────────────────────

        // ① 停输入线程：置位 → close 源（唤醒阻塞 read）→ notify → join
        stop_input_thread_.store(true, std::memory_order_release);
        if (input_) {
            input_->close();
        }
        input_cv_.notify_all();
        if (input_thread_.joinable()) {
            input_thread_.join();
        }

        // ② cancel periodic timer
        //    （input thread 的 TimerGuard 通常已 cancel 并把 id 置 0；这里覆盖
        //      input thread 未启动 / 注册失败的路径。）
        auto id = periodic_id_.exchange(0, std::memory_order_acq_rel);
        if (id != 0 && timer_) {
            timer_->cancel(id);
        }

        // ③ barrier wait: ITimerService 的 cancel 与 callback 不互斥
        //    (contract line 86) ⇒ 等所有 in-flight callback 归零，
        //    否则 callback 会访问已进入析构的成员（shutdown_check_pending_ / input_）。
        {
            std::unique_lock<std::mutex> lock(in_flight_mutex_);
            in_flight_cv_.wait(lock, [this] {
                return in_flight_callbacks_.load(std::memory_order_acquire) == 0;
            });
        }

        // ④ timer_=nullptr（此时无并发读者、无 in-flight callback）
        timer_ = nullptr;
        // ⑤ input_/logger_ unique_ptr 自动析构
        //    (self-pipe fd 关在 ~StdinInputSource 内, Sprint 31 D4 语义保留)
    }

private:
    void input_thread_main();

public:
    // Change 2 (Task 3): 从 ResumeToken 恢复 messages (经 SessionManager)
    // 注: 这三个 helper 必须对 ChatSession 可见 (外层类无法访问嵌套类 private 成员),
    // 故放 public 段; Impl 本身是私有实现细节, 不对外暴露。
    void hydrate_from_resume(const agenticdsl::ResumeToken& token);

    // Change 2 (Task 4): 一轮对话落 JSONL (user + assistant 两节点)
    /// 1.5 JSONL 单写者：把**本轮新增**的消息本体逐条写入 JSONL 树。
    /// （旧实现只写「user + assistant 合成对」⇒ 与内存里的消息不同源，
    ///   harness 路径的 tool 结果消息会丢失。）
    void persist_messages(const std::vector<nlohmann::json>& messages, size_t from_index,
                          const std::string& session_id);

    /// 1.5：从 JSONL 树恢复会话（open + load_jsonl + build_context_entries）。
    /// @return true = 恢复成功且 history 非空。
    bool restore_from_jsonl(const std::string& session_id);

    // === 压缩 v2 (ADR-0079 v1.3) ===
    /// harness 路径的历史（system 段 + 已落库消息，**排除**末尾的本次用户输入）。
    /// 末尾排除是因为 `AgentHarness::assemble_messages()` 会自行追加本次输入。
    std::vector<agenticdsl::ChatMessage> build_harness_history() const;

    // === ADR-0096 E1 · AC-E1-2(d)：在途 run 登记（dispose() 延后释放 harness） ===
    /// 进入 harness 分支（在途 run +1）。
    void enter_run();
    /// 离开 harness 分支（在途 run -1）；最后一个离开者执行被延后的 harness 释放。
    void leave_run();
    /// Pi #57 残余：解析当前**技能作用域**（技能 `allowed-tools`）。
    ///
    /// 本仓的技能调用路径 = **模型读入技能的 SKILL.md**（`<available_skills>` 段只给
    /// name/description/location，全文按需读）⇒ 读到某个技能的 SKILL.md ⇒ 该技能的
    /// `allowed-tools` 成为作用域（**未列出的工具对模型不可见**）。
    ///
    /// 粘性：作用域持续生效，直到读到另一个技能（或技能未声明 allowed-tools ⇒ 解除）。
    std::optional<std::vector<std::string>> resolve_skill_scope(
        const std::string& tool_name, const std::string& arguments);

    /// 检查点：必要时压缩一次（D5 九步）。
    /// @param reason `before_prompt` | `turn_boundary` | `overflow` | `manual`
    /// @param force true = 跳过阈值判断（手动 `/compact`）
    /// @param request_tokens_hint 本次请求的体量估算（turn 边界检查点用；0 = 不看它）
    /// @return 落盘摘要字节数；0 = 未压缩
    std::size_t maybe_compact(const std::string& reason, bool force = false,
                              std::size_t request_tokens_hint = 0);

    /// 压缩成功后用投影重建 `messages`（INV-7 ④：禁止手工 push 摘要），并接回本轮尾巴。
    void rebuild_messages_from_projection();

    /// 发 `context.compact.failed`（#30：失败必须可见，不得静默）。
    void emit_compact_failed(const std::string& reason, std::size_t tokens_before,
                             const std::string& detail);

    /// 压缩事件里的 session_id（优先取 SessionManager 的当前会话 —— `active_session_id_`
    /// 只在断线恢复时被设置，全新会话下是空串）。
    std::string compaction_session_id() const;

    // A5.6: topic 分级发射 — persist=true 时标记 meta.persist 供 AppendOnlyEventLog 订阅者识别
    void emit_topic(const std::string& topic, nlohmann::json args, nlohmann::json meta,
                    bool persist);
};

// --- ChatSession ---

ChatSession::ChatSession(
    agenticdsl::DSLEngine* engine,
    std::shared_ptr<agenticdsl::IInteractionBus> bus,
    agenticdsl::IToolRegistry* registry,
    const AgentConfig& agent_cfg,
    const SessionConfig& session_cfg,
    std::shared_ptr<CancellationRegistry> registry_arg,
    agenticdsl::ITimerService* timer,
    std::unique_ptr<agenticdsl::IInputSource> input,
    std::unique_ptr<agenticdsl::ILogger> logger,
    agenticdsl::SessionManager* session_manager,
    std::optional<agenticdsl::ResumeToken> resume
) : impl_(std::make_unique<Impl>(engine, std::move(bus), registry, agent_cfg, session_cfg,
                                 registry_arg, timer, std::move(input), std::move(logger),
                                 session_manager, std::move(resume))) {
    // 生成 session ID (UUID 简化版)
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<uint64_t> dis;
    std::ostringstream oss;
    oss << "sess_" << std::hex << dis(gen) << dis(gen);
    session_id_ = oss.str();
    impl_->reset_transcript_writer(session_id_);  // transcript 关闭时 no-op

    // T1 线程安全: budget.checked 回调仅置 atomic flag, 不触 TUI
    if (impl_->bus) {
        impl_->bus->subscribe("budget.checked",
            [this](const agenticdsl::BusEvent&) {
                budget_alert_flag_.store(true, std::memory_order_release);
            });
    }
}

ChatSession::~ChatSession() = default;

void ChatSession::set_provider(std::shared_ptr<agenticdsl::ITurnProvider> provider) {
    // ADR-0096 D2：与 set_llm_provider() 互斥（后调用者覆盖先调用者）⇒ 仅注入 L3 时清除 L1 句柄
    impl_->llm_provider = nullptr;
    impl_->turn_provider_ = std::move(provider);
    if (impl_->harness_) {
        impl_->harness_->set_provider(impl_->turn_provider_);
    }
}

void ChatSession::set_llm_provider(agenticdsl::ILLMProvider& provider, bool enable_streaming) {
    set_provider(std::make_shared<agenticdsl::TurnProviderAdapter>(provider, enable_streaming));
    // ADR-0096 D2：保留 L1 句柄（非拥有）⇒ 本次 run 的根 scope 能解析到同一 L1 provider。
    // ⚠ 生命周期由**宿主**保证（既有契约：调用方传已装饰的 provider）。
    impl_->llm_provider = &provider;
}

agenticdsl::ILLMProvider* ChatSession::llm_provider_view() const {
    return impl_->llm_provider;
}

void ChatSession::set_model_capabilities(std::optional<bool> supports_native_tool_calls) {
    impl_->model_capabilities_ = supports_native_tool_calls;
    if (impl_->harness_) {
        impl_->harness_->set_model_capabilities(supports_native_tool_calls);
    }
}

void ChatSession::set_tool_backend(agenticdsl::IToolExecutionBackend* backend) {
    if (impl_->harness_) {
        impl_->harness_->set_tool_backend(backend);
    }
}

void ChatSession::set_extension_registry(agenticdsl::IExtensionRegistry* registry) {
    if (impl_->harness_) {
        impl_->harness_->set_extension_registry(registry);
    }
}

void ChatSession::set_approval_gate(agenticdsl::ToolApprovalGate gate) {
    if (impl_->harness_) {
        impl_->harness_->set_approval_gate(std::move(gate));
    }
}

void ChatSession::request_stop() {
  // 锁内只复制 id, 锁外做 resolve/request_stop/notify (避免持锁回调)
  std::string cancellation_id;
  {
    std::lock_guard<std::mutex> lock(impl_->cancellation_mutex_);
    cancellation_id = impl_->current_cancellation_id_;
  }
  if (cancellation_id.empty()) return;
  auto source = impl_->cancellation_registry_->resolve_source(cancellation_id);
  if (source) source->request_stop();
  // §2.3: wake any blocked pop_next_input (cheap, idempotent)
  impl_->input_cv_.notify_all();
  impl_->emit_topic("session.disconnected",
                    nlohmann::json{{"session_id", session_id_},
                                   {"reason", "request_stop"}},
                    nlohmann::json{{"session_id", session_id_}}, /*persist=*/true);
}

void ChatSession::dispose() {
  // 幂等：第二次调用直接返回（`exchange` 保证只有第一个调用者做清理）。
  if (impl_->disposed_.exchange(true, std::memory_order_acq_rel)) return;

  // ① 取消在途 run（若正在跑），让 provider 的 stop_token 生效
  request_stop();

  // ② 关输入线程（与 ~Impl 的 ③④⑤ 同序：置位 → close 源 → notify → join）
  impl_->stop_input_thread_.store(true, std::memory_order_release);
  if (impl_->input_) impl_->input_->close();
  impl_->input_cv_.notify_all();
  if (impl_->input_thread_.joinable()) impl_->input_thread_.join();

  // ③ 释放运行时引用：宿主随后可以卸载插件 .so（harness / provider 可能持有
  //    plugin 内的 function pointer，先于 dlclose 释放才不会悬垂）。
  //
  //    ADR-0096 E1 · AC-E1-2(d)：dispose() = 「请求取消 + **不等待**在途 run」。
  //    ⇒ 在途 run 仍在 `harness_->run()` 内执行时**不得**析构 harness（UAF）。
  //    故：撞上在途 run ⇒ 置位延后释放，由最后一个离开的 run 执行（`leave_run()`）。
  if (impl_->active_runs_.load(std::memory_order_acquire) > 0) {
    impl_->harness_reset_pending_.store(true, std::memory_order_release);
  } else {
    impl_->harness_.reset();
  }
  impl_->turn_provider_.reset();
  impl_->llm_provider = nullptr;

  impl_->emit_topic("session.disposed",
                    nlohmann::json{{"session_id", session_id_}},
                    nlohmann::json{{"session_id", session_id_}}, /*persist=*/false);
}

bool ChatSession::request_model_switch(const std::string& provider_name) {
  if (provider_name.empty()) return false;
  if (impl_->provider_mode == "mock" && provider_name != "mock") {
    impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                        "[chat] mock mode rejects provider: " + provider_name);
    return false;
  }
  std::lock_guard<std::mutex> lock(impl_->next_model_mutex_);
  impl_->next_model_ = provider_name;
  return true;
}

std::string ChatSession::next_model() const {
  std::lock_guard<std::mutex> lock(impl_->next_model_mutex_);
  return impl_->next_model_;
}

ChatResult ChatSession::chat(const std::string& user_input) {
    return chat(user_input, std::stop_token{});
}

ChatResult ChatSession::chat(const std::string& user_input, std::stop_token token) {
    ChatResult result;

    // Pi #70：dispose 之后不再接受新 run（幂等、不产生事件）。
    if (impl_->disposed_.load(std::memory_order_acquire)) {
        result.success = false;
        result.error_message = "session disposed";
        return result;
    }

    // Pi #12：prompt 模板在「变成 user message 之前」展开（`/name args` ⇒ 模板正文，
    // `$ARGUMENTS` 被替换）。模板来自 `<work_dir>/.hydraforge/prompts/*.md` 与
    // `~/.hydraforge/prompts/*.md`（项目级覆盖用户级）。
    // ⚠ 与内建命令（`/compact` / `/model` …）不冲突：内建命令在 CommandRegistry 层被消费，
    //   到不了这里；模板没命中 ⇒ 原文透传（不报错、不改写）。
    // 与上下文文件**同受** `load_context_files` 控制（都是「读用户/项目目录下的文件」）。
    std::string effective_input = user_input;
    if (impl_->agent_cfg.load_context_files) {
        // Pi #56：追加的资源目录（宿主注入；通常来自 `HYDRAFORGE_RESOURCE_DIRS`）
        // ⇒ 用户不改代码即可让新目录里的模板被扫描。
        PromptTemplateOptions tpl_opts;
        tpl_opts.work_dir = impl_->agent_cfg.context_work_dir;
        tpl_opts.extra_roots = impl_->agent_cfg.resource_roots;
        tpl_opts.include_project_scope = impl_->agent_cfg.include_project_scope;  // Pi 4.3 / #60
        const auto templates = discover_prompt_templates(tpl_opts);
        if (auto expanded = expand_prompt_template(user_input, templates)) {
            effective_input = std::move(*expanded);
        }
    }

    // D8 锁顺序契约 (chat-session-pdk-lift Change 2 acceptance):
    //   1. steering_mutex_ / follow_up_mutex_  (双队列锁)
    //   2. input_cv_mutex_                     (pop_next_input 等待)
    //   3. SessionManager write_mutex_         (flush_append, 经 persist_turn)
    // 禁止反向持有。SessionManager 内部另有 index_mutex_, 其自身顺序为
    // write_mutex_ → index_mutex_ (open/flush_append 路径); 反向路径
    // (index → write) 仅存在于 migrate_legacy_json 的 branch-meta 写入,
    // 属 baseline pre-existing (见 plan Task 11.4 known-issue), 本 change 不触碰。

    // A5.6 分级: turn/steering/followup/resumed/disconnected = slow-path (persist=true),
    // 由 AppendOnlyEventLog 订阅者按 meta.persist 落地。
    impl_->emit_topic("chat.turn.start",
               nlohmann::json{{"session_id", session_id_},
                              {"turn_count", static_cast<int>(impl_->messages.size() / 2)}},
               nlohmann::json{{"session_id", session_id_}}, /*persist=*/true);

    // §4.0.5: ALWAYS build stop_source + register, regardless of token.stop_possible()
    std::string cancellation_id;
    auto source = std::make_shared<std::stop_source>();
    cancellation_id = impl_->cancellation_registry_->register_source(source);
    {
        std::lock_guard<std::mutex> lock(impl_->cancellation_mutex_);
        impl_->current_cancellation_id_ = cancellation_id;
        // L-C9: harness must receive the registered source's token so request_stop() works.
        impl_->current_token_ = source->get_token();
    }
    // ADR-0096 D1：正常返回 / 取消 / 异常三条路径都必须释放注册项（异常路径旧实现漏 unregister）。
    CancellationRegistrationGuard cancellation_guard;
    cancellation_guard.registry = impl_->cancellation_registry_.get();
    cancellation_guard.mutex = &impl_->cancellation_mutex_;
    cancellation_guard.current_token = &impl_->current_token_;
    cancellation_guard.current_id = &impl_->current_cancellation_id_;
    cancellation_guard.id = cancellation_id;

    // ADR-0096 D1/D2：run 级执行作用域（provider 解析器 + 取消域）。
    // 作用域生命周期 = 本次 chat() 调用 ⇒ 子调用全部 join 后才释放。
    agenticdsl::RunScope run_scope;
    run_scope.cancel_token = source->get_token();
    if (impl_->llm_provider != nullptr) {
        agenticdsl::ILLMProvider* l1 = impl_->llm_provider;
        run_scope.llm_provider = [l1] { return l1; };
    }
    // Link the caller-supplied stop_token onto the same cancellation source (external cancel
    // must keep working on both harness and legacy paths). Kept alive until chat() returns.
    std::unique_ptr<std::stop_callback<std::function<void()>>> external_stop_bridge;
    if (token.stop_possible()) {
        external_stop_bridge = std::make_unique<std::stop_callback<std::function<void()>>>(
            token, [source]() { source->request_stop(); });
        if (token.stop_requested()) {
            source->request_stop();
        }
    }

    // 1.5：本轮新增消息的起点（JSONL 单写者只写本轮新增的部分）
    const size_t messages_before = impl_->messages.size();

    // 2. 追加用户消息到历史
    nlohmann::json user_msg = {
        {"role", "user"},
        {"content", effective_input},
        {"timestamp", std::chrono::system_clock::now().time_since_epoch().count()}
    };
    // 压缩 v2（Pi #20「新 prompt 前」检查点 / ADR-0079 v1.3）：
    // 在把本次输入算进上下文**之前**压缩 —— 此时文件里的叶仍是上一轮的，切点不会把
    // 本次输入切掉。`in_flight_from_index_` 记录「尚未落盘的尾巴」的起点，
    // 压缩后重建 messages 时据此把本轮输入接回去。
    impl_->in_flight_from_index_ = impl_->messages.size();
    impl_->maybe_compact("before_prompt");
    impl_->messages.push_back(user_msg);

    // 2. emit "user.input" 事件 (ADR-0068 §4 — args=业务字段, meta=trace context)
    impl_->bus->emit(agenticdsl::EventBuilder("user.input")
        .args(nlohmann::json{{"input", effective_input}})
        .meta(nlohmann::json{{"session_id", session_id_}})
        .build());

    // 2b. transcript 的对话行（ADR-0079 v1.1 D6：`conversation.user_message`）。
    // payload 必须自带 session_id —— SessionWriter 只写 `payload.data`，meta 不落盘。
    impl_->bus->emit(agenticdsl::EventBuilder("conversation.user_message")
        .args(nlohmann::json{{"session_id", session_id_}, {"content", effective_input}})
        .meta(nlohmann::json{{"session_id", session_id_}})
        .build());

    // 3. 获取 LLM 响应
    //    3a. harness turn 体 (ADR-0090 §二.1): enable_turn_loop 开启且 provider 已注入
    //    3b. 既有路径: 统一经 Loop Agent 工具 (loop/run) 执行 —— 一次 chat 一次 DSL 执行
    //        (provider=="mock" 时显式 mock_fallback=true；缺 parent provider 且未显式
    //         mock_fallback 时 loop/run 返回 ProviderNotConfigured，不再假成功)
    //
    //    开关默认关闭（阶段 B 之前）⇒ 显式 legacy 路径保持兼容。
    // ADR-0095 D1 阶段 A（2026-12-21）：显式 enable_turn_loop=true 即要求 harness；
    // 缺 provider / harness 时 fail-fast，**不再静默回退** legacy loop/run。
    // 默认值翻转（阶段 B）仍按 ADR 的时间窗另做，本条不改默认。
    const bool harness_requested = impl_->agent_cfg.enable_turn_loop;
    const bool use_harness = harness_requested &&
                             impl_->turn_provider_ && impl_->harness_;

    // ADR-0095 D2 / V3：有效开关为 false ⇒ 隐式 legacy loop/run（弃用对象）。
    // 弃用信号（总线事件，**不改变** success / error_message / error_code / 路由；
    // 不复活 `loop.*` 主题；判据按「有效值是否为 false」写 —— D1 的 bool 不区分未设置/显式 false）。
    if (!harness_requested) {
        impl_->emit_topic(
            "chat.turn_loop.deprecated",
            nlohmann::json{{"enable_turn_loop", false},
                           {"hint", "enable_turn_loop=false selects the legacy loop/run path "
                                    "(deprecated); set enable_turn_loop=true with a turn provider"}},
            nlohmann::json{{"session_id", session_id_}}, /*persist=*/false);
    }
    if (harness_requested && !use_harness) {
        result.success = false;
        result.error_message =
            !impl_->turn_provider_
                ? "turn loop enabled (enable_turn_loop=true) but no turn provider configured; "
                  "call set_provider()/set_llm_provider(), or set enable_turn_loop=false "
                  "explicitly for legacy loop/run"
                : "turn loop enabled (enable_turn_loop=true) but harness is not available";
        const std::string fail_code =
            !impl_->turn_provider_ ? "ProviderNotConfigured" : "Unknown";
        impl_->bus->emit(agenticdsl::EventBuilder("harness.run.error")
            .args(nlohmann::json{{"error_code", fail_code},
                                 {"message", result.error_message}})
            .meta(nlohmann::json{{"session_id", session_id_}})
            .build());
    }
    try {
        if (use_harness) {
            // ---- 3a. harness turn 体 ----
            // 历史 = system 提示(若有) + 已落库的既有消息（末尾的本次输入由 harness 自行追加）。
            std::stop_token turn_token;
            {
                std::lock_guard<std::mutex> lock(impl_->cancellation_mutex_);
                turn_token = impl_->current_token_;
            }
            // ADR-0096 E1 · AC-E1-2(d)：登记「在途 run」⇒ dispose() 撞上在途 run 时
            // 延后释放 harness（不等待在途 run，也不在其脚下析构 ⇒ 无 UAF）。
            // RAII：异常路径也一定 leave_run()。
            struct ActiveRunGuard {
                ChatSession::Impl* impl;
                ~ActiveRunGuard() { impl->leave_run(); }
            } active_run_guard{impl_.get()};
            impl_->enter_run();
            // ADR-0096 D1/D3：每 run 一个**唯一权威用量账本**（run 级单账本）。
            // - 生命周期 = 本次 chat() 调用（结束即 close）；
            // - 限额来自 AgentConfig（≤0 = 不限 ⇒ 默认关闭，零行为变化）；
            // - 挂到引擎的 BudgetController ⇒ CostTracker 不再独立累加 token
            //   （否则同一响应被计两次 = 双写）。
            auto run_ledger = std::make_shared<agenticdsl::RunLedger>(session_id_);
            {
                agenticdsl::RunLimits limits;
                limits.max_llm_calls = impl_->agent_cfg.max_llm_calls;
                limits.max_nodes = impl_->agent_cfg.max_nodes;
                limits.max_duration_sec = impl_->agent_cfg.max_duration_sec;
                limits.max_cost_usd_micro =
                    impl_->agent_cfg.max_cost_usd > 0.0
                        ? static_cast<std::int64_t>(
                              std::llround(impl_->agent_cfg.max_cost_usd * 1e6))
                        : -1;
                run_ledger->set_run_limits(limits);
            }
            if (impl_->engine) {
                impl_->engine->get_budget_controller().set_run_ledger(run_ledger);
            }
            auto hres = impl_->harness_->run(effective_input, impl_->build_harness_history(),
                                             session_id_, turn_token, &run_scope, run_ledger);
            // Pi #27（ADR-0079 v1.3）：输出被截断是**可恢复**的 —— 丢掉本轮未完成的
            // assistant 消息，压缩一次，再跑一次；第二次仍截断则不再重试。
            if (hres.ok && hres.stop_reason == "length") {
                if (impl_->messages.size() > messages_before + 1) {
                    impl_->messages.resize(messages_before + 1);  // 只留本次 user
                }
                if (impl_->maybe_compact("overflow") > 0) {
                    hres = impl_->harness_->run(effective_input, impl_->build_harness_history(),
                                                session_id_, turn_token, &run_scope, run_ledger);
                }
            }
            // ADR-0096 D4：ChatResult 是账本的**只读投影**（逐维度；不跨维度相加）。
            {
                const auto total = run_ledger->total();
                result.input_tokens = static_cast<int>(
                    total.input_tokens.value > 0 ? total.input_tokens.value : 0);
                result.output_tokens = static_cast<int>(
                    total.output_tokens.value > 0 ? total.output_tokens.value : 0);
            }
            result.constraint_scope = hres.constraint_scope;
            result.constraint_kind = hres.constraint_kind;
            result.constraint_also = hres.constraint_also;
            result.stop_reason = hres.stop_reason;
            if (!hres.error_code.empty()) result.error_code = hres.error_code;
            // run 结束 ⇒ 账本关闭（此后提交/修订一律被拒）。
            run_ledger->close();
            if (impl_->engine) {
                impl_->engine->get_budget_controller().set_run_ledger(nullptr);
            }

            result.success = hres.ok;
            result.response = hres.response;
            result.total_steps = hres.turns;
            result.total_tokens = static_cast<int>(hres.tokens_used);
            result.cost_usd = hres.cost_usd;
            result.pending_messages = hres.pending_messages;  // #6：未发送消息回吐给宿主
            // Phase 4.2 / #48：路由结果透传（未装配路由 ⇒ 全空 ⇒ 逐字等价）。
            result.routing = hres.routing;
            if (!hres.routing.physical_model.empty()) {
                impl_->last_physical_model_ = hres.routing.physical_model;  // 压缩阈值用物理模型
            }
            if (!result.success) {
                result.error_message = hres.error_message;
            } else if (hres.stop_reason == "length") {
                // 恢复后仍被截断 ⇒ 明确告知（不假装成功、不无限重试）
                result.error_message =
                    "output truncated (finish_reason=length) after one compaction retry";
            }
            if (result.success) {
                // 折叠模式 = 一条 assistant 消息 (ADR-0090 §二.7)；
                // 关闭折叠 = 逐 turn 消息（assistant / tool 各保留自己的 role）。
                for (const auto& am : hres.messages) {
                    nlohmann::json msg = {
                        {"role", am.role},
                        {"content", am.content},
                        {"timestamp", std::chrono::system_clock::now().time_since_epoch().count()},
                        {"steps", result.total_steps},
                        {"tokens", result.total_tokens}};
                    if (!am.tool_call_id.empty()) msg["tool_call_id"] = am.tool_call_id;
                    if (!am.tool_name.empty()) msg["tool_name"] = am.tool_name;
                    // Phase 4.2 / #48：折叠进会话的 assistant 消息记录**物理模型**
                    // （空 = 未装配路由 ⇒ **不写该键** ⇒ 逐字等价）。
                    if (!am.model.empty()) msg["model"] = am.model;
                    impl_->messages.push_back(std::move(msg));
                }
            }
            // 取消状态清理 (与 3b 同款)
            cancellation_guard.release();
            // 事件由 harness 单点发射 (harness.turn.* / harness.run.*) —— 此处不重复发
        } else if (harness_requested) {
            // ADR-0095 阶段 A：显式要求 harness 但装配缺失 ⇒ 已 fail-fast，绝不落到 legacy。
            cancellation_guard.release();
        } else {
        // Loop Agent 工具 — 唯一 ReAct 执行路径
        std::unordered_map<std::string, std::string> loop_args;
        loop_args["loop_type"] = impl_->agent_cfg.loop_type;
        loop_args["prompt"] = effective_input;
        loop_args["system_prompt"] = impl_->agent_cfg.system_prompt;
        loop_args["history"] = nlohmann::json(impl_->messages).dump();
        loop_args["tools"] = nlohmann::json(impl_->agent_cfg.tools).dump();
        // 将 bus 与会话 ID 透传给 loop_agent, 用于真实事件发射
        loop_args["bus_ptr"] = ptr_to_str(impl_->bus.get());  // AUDIT: ptr_to_str 唯一合法使用点, 禁止扩展
        loop_args["session_id"] = session_id_;
        loop_args["cancellation_id"] = cancellation_id;
        // Wave 2 P0 Option A: mock provider → mock_fallback (不走真 DSL, 避免
        // react.agent.md 需要多步 mock LLM 响应)
        loop_args["mock_fallback"] = (impl_->agent_cfg.provider == "mock") ? "true" : "false";

        nlohmann::json loop_result = impl_->registry->call_tool("loop/run", loop_args);

        // Cleanup cancellation state
        cancellation_guard.release();

        // C3 三层 fallback (per openspec/changes/2026-09-16-fix-loop-run-return-contract):
        //   1. 新契约: 优先读 "ok" 字段
        //   2. 旧 loop/run: 缺 "ok" 时回落到 "success" 字段
        //   3. Registry 错误信封: 两者都缺时,若含 "error" 字段则视为失败
        //   4. 真正兼容: 缺所有字段时视为成功, 保持 legacy happy path
        bool loop_ok = loop_result.value(
            "ok",
            loop_result.value(
                "success",
                !loop_result.contains("error")));
        result.response = loop_result.value("response", "");
        result.total_steps = loop_result.value("steps", 0);
        result.total_tokens = loop_result.value("tokens_used", 0);
        result.cost_usd = loop_result.value("cost_usd", 0.0);
        result.success = loop_ok;
        if (!loop_ok) {
            result.error_message = loop_result.value("error", "Unknown loop failure");
        }

        if (result.success) {
            // 4. 追加 assistant 消息到历史
            nlohmann::json assistant_msg = {
                {"role", "assistant"},
                {"content", result.response},
                {"timestamp", std::chrono::system_clock::now().time_since_epoch().count()},
                {"steps", result.total_steps},
                {"tokens", result.total_tokens}
            };
            impl_->messages.push_back(assistant_msg);

            // T1 Budget 告警: 每轮后轮询 engine budget controller
            // M5 修正: budget 信息只进 budget.checked 事件, 不覆盖 result.success/error_message
            // (成功路径下 budget 超额仍标 success=true, 仅通过事件事件告知 UI)
            if (impl_->engine) {
                const auto& bc = impl_->engine->get_budget_controller();
                if (bc.exceeded()) {
                    double used = bc.get_total_cost_usd();
                    double limit = impl_->agent_cfg.budget_limit_usd;
                    impl_->bus->emit(agenticdsl::EventBuilder("budget.checked")
                        .args(nlohmann::json{
                            {"limit", limit},
                            {"used", used},
                            {"unit", "llm_calls"},
                            {"reason", "cost_limit"},
                            {"ok", false}
                        })
                        .meta(nlohmann::json{{"session_id", session_id_}})
                        .build());
                }
            }

            // 6. 持久化 (异步, 简化版 fire-and-forget)
            if (impl_->session_cfg.persist_dir != "") {
                impl_->bus->emit(agenticdsl::EventBuilder("session.persist_request")
                    .args(nlohmann::json{{"messages", nlohmann::json(impl_->messages)}})
                    .meta(nlohmann::json{{"session_id", session_id_}})
                    .build());
                // T1: 同步落盘 (原子写入) - 确保跨进程可恢复
                save_to_disk();
            }
        } else {
            // C3 新增: 错误路径分支 (loop_result.ok == false)
            // 不追加 assistant 消息 (保持 history 干净)
            // 事件面：旧 run 错误主题已按 ADR-0090 §2.6 退役（run 边界事件由 harness 单点发射）；
            // 该分支只负责把错误写回 ChatResult，不再发事件。

            // 错误路径下也检查 budget, 但不覆盖 result.error_message (M5)
            // (budget 信息独立事件化, 不污染 loop 错误主因)
            if (impl_->engine) {
                const auto& bc = impl_->engine->get_budget_controller();
                if (bc.exceeded()) {
                    double used = bc.get_total_cost_usd();
                    double limit = impl_->agent_cfg.budget_limit_usd;
                    impl_->bus->emit(agenticdsl::EventBuilder("budget.checked")
                        .args(nlohmann::json{
                            {"limit", limit},
                            {"used", used},
                            {"unit", "llm_calls"},
                            {"reason", "cost_limit"},
                            {"ok", false}
                        })
                        .meta(nlohmann::json{{"session_id", session_id_}})
                        .build());
                }
            }
        }  // end of 3b (legacy loop/run 路径)
        }
    } catch (const std::exception& e) {
        // 旧 run 错误主题已按 ADR-0090 §2.6 退役。harness 分支的异常由 ChatSession 兜底成
        // `harness.run.error`（与 harness 自身错误同一主题，不新增第二套事件源）；
        // legacy loop/run 路径只把错误写回 ChatResult。
        result.success = false;
        if (result.error_message.empty()) {
            result.error_message = e.what();
        }
        if (use_harness) {
            impl_->bus->emit(agenticdsl::EventBuilder("harness.run.error")
                .args(nlohmann::json{
                    {"error_code", "Unknown"},
                    {"message", result.error_message}
                })
                .meta(nlohmann::json{{"session_id", session_id_}})
                .build());
        }
    }

    // Change 2 (Task 4): 一轮结束落 JSONL (经 SessionManager) — 断线恢复的持久化来源
    // 1.5：写入本轮**新增的全部消息**（user + assistant + tool 结果），与内存同源
    if (impl_->session_manager_ != nullptr) {
        impl_->persist_messages(impl_->messages, messages_before, session_id_);
        // 落盘后本轮尾巴结束 ⇒ 下一次压缩重建 messages 时不应再保留任何 in-flight 尾巴
        impl_->in_flight_from_index_ = impl_->messages.size();
        // Pi #71（批次 2）：本轮为 pending 暂存态新建了分支 ⇒ 上下文回到**分支点**
        // （被弃路径不再在上下文里，与 Pi「从该 entry 派生另一条分支」同义）。
        if (impl_->branch_forked_this_turn_) {
            impl_->branch_forked_this_turn_ = false;
            impl_->rebuild_messages_from_projection();
            impl_->in_flight_from_index_ = impl_->messages.size();
        }
        // Pi #18：用量落成 `usage` entry（**不进上下文但计统计**，ADR-0079 v1.3 D18 / INV-4）。
        // 形状按 D18：`{kind, provider?, model?, usage}`；`usage` 内是本轮的用量数字。
        // ⚠️ 此前该 entry 类型只有写侧 API、**零生产调用方** ⇒ 会话文件里从来没有 usage entry，
        //    「可回放、可审计」不成立 ⇒ 本处补上生产者（与 #16 / #17 / #28 同一落点层）。
        // 无用量（tokens=0 且 cost=0 ⇒ 本轮没发生 LLM 调用，如纯 DSL 路径）⇒ 不写，避免噪声。
        if (result.total_tokens > 0 || result.cost_usd > 0.0) {
            // Phase 4.2 / #48：usage entry **additive** 增路由结果（非空才加键 ⇒
            // 未装配路由时逐字等价）。⚠️ `model` 仍是**请求的**模型名（可能是虚拟名）⇒
            // 实际派发看 `physical_model`。
            nlohmann::json usage_entry{{"kind", "turn"},
                                       {"provider", impl_->agent_cfg.provider},
                                       {"model", impl_->agent_cfg.model},
                                       {"usage", nlohmann::json{{"tokens", result.total_tokens},
                                                                {"cost_usd", result.cost_usd}}}};
            if (!result.routing.physical_model.empty()) {
                usage_entry["physical_model"] = result.routing.physical_model;
                usage_entry["routing"] = nlohmann::json{
                    {"virtual_model", result.routing.virtual_model},
                    {"reason", result.routing.reason},
                    {"state", result.routing.state}};
            }
            const std::string usage_id =
                impl_->session_manager_->append_usage_entry(std::move(usage_entry));
            // usage entry 不进上下文 ⇒ **不**进 `last_projection_ids_`（那与 messages 按下标对齐）；
            // 只推进链尾，让下一条消息挂在它之后（与 `set_model` 落 model_change 的做法一致）。
            impl_->last_node_id_ = usage_id;
        }
    }

    // transcript 的 assistant 行（ADR-0079 v1.1 D6）：仅成功且文本非空白时写；
    // 失败轮只留 user 行（不把错误当对话写入）。
    if (result.success) {
        const bool non_blank = std::any_of(result.response.begin(), result.response.end(),
                                           [](unsigned char c) { return !std::isspace(c); });
        if (non_blank) {
            impl_->bus->emit(agenticdsl::EventBuilder("conversation.assistant_message")
                .args(nlohmann::json{{"session_id", session_id_},
                                     {"content", result.response},
                                     {"steps", result.total_steps},
                                     {"tokens", result.total_tokens}})
                .meta(nlohmann::json{{"session_id", session_id_}})
                .build());
        }
    }

    impl_->emit_topic("chat.turn.end",
               nlohmann::json{{"session_id", session_id_},
                              {"turn_count", static_cast<int>(impl_->messages.size() / 2)},
                              {"ok", result.success}},
               nlohmann::json{{"session_id", session_id_}}, /*persist=*/true);

    return result;
}

std::vector<nlohmann::json> ChatSession::history() const {
    return impl_->messages;
}

void ChatSession::flush_transcript() {
    if (!impl_->transcript_) return;
    // 事件经 bus 异步分发 ⇒ 先等分发线程排空，再同步刷盘；否则刚 emit 的行可能还没进 writer 缓冲。
    if (impl_->bus) impl_->bus->wait_for_drain();
    impl_->transcript_->flush_sync();
}

// === T1: Session 持久化实现 ===

namespace {

std::filesystem::path session_file_path(const std::string& dir, const std::string& id) {
    return std::filesystem::path(dir) / (id + ".json");
}

}  // namespace

bool ChatSession::reset_session(const std::string& session_id) {
  // Pi #67 `new_session`：新会话是**空**的 ⇒ 不能走 load_from_disk（空 JSONL ⇒ 恢复失败 ⇒
  // 上下文原样保留）。这里无条件清空内存上下文并切换落点。
  if (session_id.empty()) return false;
  impl_->messages.clear();
  impl_->last_projection_ids_.clear();
  impl_->last_node_id_.clear();
  impl_->in_flight_from_index_ = 0;
  impl_->current_branch_id_ = "main";
  session_id_ = session_id;
  impl_->reset_transcript_writer(session_id_);
  return true;
}

bool ChatSession::load_from_disk(const std::string& session_id) {
    // 1.5 JSONL 单写者：注入了 SessionManager 时，**JSONL 树是唯一的持久化来源**。
    //   顺序：JSONL 直接恢复 → 否则（存在 legacy JSON 快照）先迁移进 JSONL 再恢复。
    if (impl_->session_manager_ != nullptr) {
        if (session_id.empty()) return false;
        if (impl_->restore_from_jsonl(session_id)) {
            session_id_ = session_id;
            impl_->reset_transcript_writer(session_id_);
            return true;
        }
        if (!impl_->persist_dir_expanded.empty()) {
            namespace fs = std::filesystem;
            const auto legacy_path = session_file_path(impl_->persist_dir_expanded, session_id);
            std::error_code ec;
            if (fs::exists(legacy_path, ec)) {
                try {
                    // migrate_legacy_json 内部会 open(session_id) 并把 legacy 消息写进 JSONL
                    impl_->session_manager_->migrate_legacy_json(legacy_path);
                } catch (const std::exception& e) {
                    if (impl_->logger_) {
                        impl_->logger_->log(
                            agenticdsl::LogLevel::kWarn,
                            std::string("[session/load] legacy migrate failed: ") + e.what());
                    }
                    return false;
                }
                if (impl_->restore_from_jsonl(session_id)) {
                    session_id_ = session_id;
                    impl_->reset_transcript_writer(session_id_);
                    return true;
                }
            }
        }
        return false;
    }

    // 无 SessionManager（宿主未注入）⇒ 保留 legacy JSON 快照的纯读写（向后兼容）
    namespace fs = std::filesystem;
    auto path = session_file_path(impl_->persist_dir_expanded, session_id);

    std::error_code ec;
    if (!fs::exists(path, ec)) {
        return false;
    }

    std::ifstream f(path);
    if (!f.is_open()) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[session/load] cannot open: " + path.string());
        return false;
    }

    nlohmann::json j;
    try {
        f >> j;
    } catch (const nlohmann::json::parse_error& e) {
        (void)e;
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[session/load] invalid JSON: " + path.string());
        return false;
    } catch (const std::exception& e) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[session/load] error: " + path.string() + ": " + e.what());
        return false;
    }

    // schema 版本校验
    int sv = j.value("schema_version", 0);
    if (sv != kSessionSchemaVersion) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[session/load] unsupported schema_version "
                            + std::to_string(sv) + " (expected "
                            + std::to_string(kSessionSchemaVersion) + "): " + path.string());
        return false;
    }

    // T1.7 provider_mode reconcile: 恢复 history 但用本次 provider
    session_id_ = j.value("session_id", session_id);
    impl_->reset_transcript_writer(session_id_);
    impl_->messages.clear();
    if (j.contains("history") && j["history"].is_array()) {
        for (const auto& msg : j["history"]) {
            impl_->messages.push_back(msg);
        }
    }
    // provider_mode 不恢复 - 保持本次构造时的 provider
    return true;
}

bool ChatSession::save_to_disk() {
    // 1.5 JSONL 单写者：注入了 SessionManager 时，会话已由 JSONL 树持久化
    // （每轮 persist_messages 落盘，flush_append 内部 fsync）⇒ **不再写 legacy JSON 快照**。
    // 返回 true = 「会话已持久化」（由 JSONL 单写者完成）。
    if (impl_->session_manager_ != nullptr) {
        return true;
    }

    // 未注入 SessionManager（嵌入方）⇒ 保留 legacy JSON 快照写（该宿主唯一的持久化来源）
    namespace fs = std::filesystem;
    if (impl_->persist_dir_expanded.empty()) return false;

    if (!ensure_dir_0700(impl_->persist_dir_expanded)) return false;

    auto path = session_file_path(impl_->persist_dir_expanded, session_id_);
    auto tmp = path;
    tmp += ".tmp";

    nlohmann::json j;
    j["schema_version"] = kSessionSchemaVersion;
    j["session_id"] = session_id_;
    auto now = std::chrono::system_clock::now();
    auto epoch = now.time_since_epoch().count();
    j["created_at"] = epoch;
    j["updated_at"] = epoch;
    j["provider_mode"] = impl_->provider_mode;
    j["budget"] = {
        {"total", impl_->agent_cfg.budget_limit_usd},
        {"used", impl_->engine ? impl_->engine->get_budget_controller().get_total_cost_usd() : 0.0}
    };
    j["history"] = nlohmann::json(impl_->messages);

    {
        std::ofstream f(tmp);
        if (!f.is_open()) {
            impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                                "[session/save] cannot write tmp: " + tmp.string());
            return false;
        }
        f << j.dump(2);
    }

    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[session/save] rename failed: " + ec.message());
        std::error_code rm_ec;
        fs::remove(tmp, rm_ec);
        return false;
    }

    // ADR-0068 §4 — 仅在原子 rename 成功后 emit session.persisted
    if (impl_->bus) {
        impl_->bus->emit(agenticdsl::EventBuilder("session.persisted")
            .args(nlohmann::json{
                {"session_id", session_id_},
                {"path", path.string()}
            })
            .meta(nlohmann::json{{"session_id", session_id_}})
            .build());
    }
    return true;
}

std::vector<std::string> ChatSession::list_sessions(const std::string& persist_dir) {
    namespace fs = std::filesystem;
    std::vector<std::string> ids;
    auto dir = expand_home(persist_dir);
    if (dir.empty()) return ids;

    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return ids;

    // 1.5：JSONL 树（<id>.jsonl）是主形态；legacy 快照（<id>.json）仅作兼容列举
    std::set<std::string> legacy_only;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file()) continue;
        const auto p = entry.path();
        if (p.extension() == ".jsonl") {
            ids.push_back(p.stem().string());
        } else if (p.extension() == ".json") {
            legacy_only.insert(p.stem().string());
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (const auto& id : legacy_only) {
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

void ChatSession::cleanup_stale(const std::string& persist_dir, long long max_age_seconds,
                                const std::string& keep_session_id) {
    namespace fs = std::filesystem;
    auto dir = expand_home(persist_dir);
    if (dir.empty()) return;

    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return;

    auto now = fs::file_time_type::clock::now();
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file()) continue;
        // 1.5：JSONL 树（<id>.jsonl）与 legacy 快照（<id>.json）都要清理
        const auto ext = entry.path().extension().string();
        if (ext != ".json" && ext != ".jsonl") continue;
        // 正在使用的会话不清理（否则「恢复一个旧会话」会把它自己的文件删掉）
        if (!keep_session_id.empty() && entry.path().stem().string() == keep_session_id) continue;

        auto lwt = entry.last_write_time(ec);
        if (ec) {
            const std::string msg = "[session/cleanup] stat failed: " + entry.path().string();
            detail::log_static_diag(agenticdsl::LogLevel::kWarn, msg);
            continue;
        }
        auto age = std::chrono::duration_cast<std::chrono::seconds>(now - lwt).count();
        if (age > max_age_seconds) {
            std::error_code rm_ec;
            fs::remove(entry.path(), rm_ec);
            if (rm_ec) {
                const std::string msg = "[session/cleanup] remove failed: " + entry.path().string()
                                      + ": " + rm_ec.message();
                detail::log_static_diag(agenticdsl::LogLevel::kWarn, msg);
            }
        }
    }
}

bool ChatSession::consume_budget_alert() {
    return budget_alert_flag_.exchange(false, std::memory_order_acq_rel);
}

// === Queue infrastructure (Phase A) ===

size_t ChatSession::queue_size(QueueKind kind) const {
    std::lock_guard<std::mutex> lock(
        kind == QueueKind::Steering ? impl_->steering_mutex_ : impl_->follow_up_mutex_);
    return (kind == QueueKind::Steering ? impl_->steering_queue_ : impl_->follow_up_queue_).size();
}

bool ChatSession::try_push_steering_for_test(const std::string& msg) {
  return push_steering(msg);
}

bool ChatSession::try_push_follow_up_for_test(const std::string& msg) {
  return push_follow_up(msg);
}

// Pi #67：生产级输入注入（RPC 命令面）。与 `_for_test` 同实现 —— 区别只是命名：
// RPC 模式下「stdin 命令通道」是正当的生产输入源，不该借用 `_for_test` 名字。
bool ChatSession::push_steering(const std::string& msg) {
    std::lock_guard<std::mutex> lock(impl_->steering_mutex_);
    if (impl_->steering_queue_.size() >= impl_->capacity_) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[chat] steering queue overflow, rejected length="
                            + std::to_string(msg.size()));
        return false;
    }
    impl_->steering_queue_.push(msg);
    // §2.5 NC2 fix: increment count atomically so pop_next_input predicate wakes
    impl_->pending_input_count_.fetch_add(1, std::memory_order_release);
    impl_->input_cv_.notify_one();
    return true;
}

bool ChatSession::push_follow_up(const std::string& msg) {
    std::lock_guard<std::mutex> lock(impl_->follow_up_mutex_);
    if (impl_->follow_up_queue_.size() >= impl_->capacity_) {
        impl_->logger_->log(agenticdsl::LogLevel::kWarn,
                            "[chat] follow_up queue overflow, rejected length="
                            + std::to_string(msg.size()));
        return false;
    }
    impl_->follow_up_queue_.push(msg);
    // §2.6 NC2 fix: increment count atomically so pop_next_input predicate wakes
    impl_->pending_input_count_.fetch_add(1, std::memory_order_release);
    impl_->input_cv_.notify_one();
    return true;
}

size_t ChatSession::try_clear_queue(QueueKind kind) {
    std::lock_guard<std::mutex> lock(
        kind == QueueKind::Steering ? impl_->steering_mutex_ : impl_->follow_up_mutex_);
    auto& q = (kind == QueueKind::Steering ? impl_->steering_queue_ : impl_->follow_up_queue_);
    size_t count = q.size();
    while (!q.empty()) q.pop();
    // §2.7 NC2 fix: fetch_sub(N) — preserves count invariant for the other queue
    impl_->pending_input_count_.fetch_sub(count, std::memory_order_acq_rel);
    return count;
}

std::vector<std::string> ChatSession::drain_queue(QueueKind kind) {
  std::lock_guard<std::mutex> lock(
      kind == QueueKind::Steering ? impl_->steering_mutex_ : impl_->follow_up_mutex_);
  auto& q = (kind == QueueKind::Steering ? impl_->steering_queue_ : impl_->follow_up_queue_);
  std::vector<std::string> drained;
  drained.reserve(q.size());
  while (!q.empty()) {
    drained.push_back(std::move(q.front()));
    q.pop();
  }
  // count invariant same as try_clear_queue (fetch_sub(N))
  impl_->pending_input_count_.fetch_sub(drained.size(), std::memory_order_acq_rel);
  return drained;
}

std::optional<InputMessage> ChatSession::try_pop_input() {
    // §2.1 priority: steering before follow-up
    {
        std::lock_guard<std::mutex> lock(impl_->steering_mutex_);
        if (!impl_->steering_queue_.empty()) {
            InputMessage msg{QueueKind::Steering, impl_->steering_queue_.front()};
            impl_->steering_queue_.pop();
            impl_->pending_input_count_.fetch_sub(1, std::memory_order_acq_rel);
            return msg;
        }
    }
    {
        std::lock_guard<std::mutex> lock(impl_->follow_up_mutex_);
        if (!impl_->follow_up_queue_.empty()) {
            InputMessage msg{QueueKind::FollowUp, impl_->follow_up_queue_.front()};
            impl_->follow_up_queue_.pop();
            impl_->pending_input_count_.fetch_sub(1, std::memory_order_acq_rel);
            return msg;
        }
    }
    return std::nullopt;
}

std::optional<InputMessage> ChatSession::pop_next_input(std::chrono::milliseconds timeout) {
    // §2.2 fast-path: skip wait if already pending (avoids spurious wakeup overhead)
    if (impl_->pending_input_count_.load(std::memory_order_acquire) > 0) {
        if (auto msg = try_pop_input()) {
            return msg;
        }
    }
    std::unique_lock<std::mutex> lock(impl_->input_cv_mutex_);
    // §2.2/§2.4 predicate uses stop_input_thread_ as shutdown signal + count, NOT queue.empty()
    bool woken = impl_->input_cv_.wait_for(lock, timeout, [this]() {
        return impl_->stop_input_thread_.load(std::memory_order_acquire) ||
               impl_->pending_input_count_.load(std::memory_order_acquire) > 0;
    });
    if (!woken) return std::nullopt;  // timeout
    if (impl_->stop_input_thread_.load(std::memory_order_acquire) &&
        impl_->pending_input_count_.load(std::memory_order_acquire) == 0) {
        return std::nullopt;  // shutdown with empty queues
    }
    return try_pop_input();
}

std::optional<InputMessage> ChatSession::try_peek_input() const {
    // §2.8 NH1 fix: peek only, never consume, never modify count
    {
        std::lock_guard<std::mutex> lock(impl_->steering_mutex_);
        if (!impl_->steering_queue_.empty()) {
            return InputMessage{QueueKind::Steering, impl_->steering_queue_.front()};
        }
    }
    {
        std::lock_guard<std::mutex> lock(impl_->follow_up_mutex_);
        if (!impl_->follow_up_queue_.empty()) {
            return InputMessage{QueueKind::FollowUp, impl_->follow_up_queue_.front()};
        }
    }
    return std::nullopt;
}

bool ChatSession::is_input_thread_shutdown() const {
    return impl_->stop_input_thread_.load(std::memory_order_acquire);
}

void ChatSession::Impl::input_thread_main() {
    // Sprint 30 (D2/D5) + Sprint 31 (D3): periodic timer (50ms) 唤醒 input 等待。
    // C1 lift 后改写: timer callback 不再直接写自有 pipe fd, 而是调 input_->wake()
    // 让 IInputSource 内部的 self-pipe 完成 poll 中断 (self-pipe 所有权已下沉)。
    // D9 fallback: timer_==nullptr 时不注册 (IInputSource 自身 100ms poll clamp 兜底)。
    // RAII guard cancels timer on all exit paths (EOF break / catch / normal return)。
    //
    // fix-tsan-residual-2026-09-15: timer callback 用 RAII 计数 + notify 追踪 in-flight
    // (per ITimerService contract line 86 "cancel 与 callback 不互斥"). ~Impl()
    // 在 timer_=nullptr 之前 wait in-flight == 0 保证 callback 结束前成员存活。
    if (timer_ != nullptr) {
        periodic_id_.store(timer_->register_periodic(
            std::chrono::milliseconds(50),
            [this] {
                in_flight_callbacks_.fetch_add(1, std::memory_order_acq_rel);
                // RAII: 即使 body 抛异常, 析构仍 decrement + notify (避免 deadlock)
                //
                // ⚠️ decrement 必须**持 in_flight_mutex_**（2026-12-13 修丢失唤醒，
                // 与 workflow_callback_channel.cpp 同一处修正）：~Impl() 的 barrier 是
                // `cv_.wait(lock, [&]{ return in_flight == 0; })` ⇒ 存在「pred() 已判假、
                // 尚未阻塞」的窗口。fetch_sub/notify 若不持同一把锁，callback 可在该窗口
                // 内完成并 notify —— 通知丢失，waiter 永久阻塞（并行负载放大窗口）。
                struct CallbackGuard {
                    std::atomic<int>* ctr;
                    std::condition_variable* cv;
                    std::mutex* mtx;
                    ~CallbackGuard() {
                        {
                            std::lock_guard<std::mutex> lk(*mtx);
                            ctr->fetch_sub(1, std::memory_order_acq_rel);
                        }
                        cv->notify_all();
                    }
                } guard{&in_flight_callbacks_, &in_flight_cv_, &in_flight_mutex_};
                shutdown_check_pending_.store(true, std::memory_order_release);
                if (input_) {
                    input_->wake();
                }
            }), std::memory_order_release);
    }
    struct TimerGuard {
        agenticdsl::ITimerService* timer;
        std::atomic<agenticdsl::ITimerService::TimerId>* id_ptr;
        ~TimerGuard() {
            auto id = id_ptr->load(std::memory_order_acquire);
            if (timer && id != 0) {
                timer->cancel(id);
                id_ptr->store(0, std::memory_order_release);
            }
        }
    } timer_guard{timer_, &periodic_id_};

    while (!stop_input_thread_.load(std::memory_order_acquire)) {
        // 阻塞读 (timeout 100ms) — 实际 poll 多 fd + EINTR 重试在 IInputSource 内
        auto line_opt = input_->read_line(std::chrono::milliseconds(100));
        if (!line_opt.has_value()) {
            if (input_->at_eof() || stop_input_thread_.load(std::memory_order_acquire)) {
                // §3.4 NH2 fix: EOF 必须 signal shutdown AND wake blocked pop_next_input
                stop_input_thread_.store(true, std::memory_order_release);
                input_cv_.notify_all();
                break;
            }
            continue;  // timeout / 仅 wake-up byte
        }
        std::string line = std::move(*line_opt);
        if (line.empty()) continue;

        if (line.front() == '/') {
            std::lock_guard<std::mutex> lock(steering_mutex_);
            if (steering_queue_.size() < capacity_) {
                steering_queue_.push(line);
                // §3.1 push + count + notify in same mutex scope (C3 ordering fix)
                pending_input_count_.fetch_add(1, std::memory_order_release);
                emit_topic("chat.steering.enqueued",
                           nlohmann::json{{"session_id", active_session_id_},
                                          {"line_preview", line.substr(0, 64)}},
                           nlohmann::json::object(), /*persist=*/false);
            } else {
                // §3.3 overflow: do NOT increment count, do NOT notify (no spurious wakeup)
                logger_->log(agenticdsl::LogLevel::kWarn,
                             "[chat] steering queue overflow, rejected length="
                             + std::to_string(line.size()));
                continue;
            }
        } else {
            std::lock_guard<std::mutex> lock(follow_up_mutex_);
            if (follow_up_queue_.size() < capacity_) {
                follow_up_queue_.push(line);
                pending_input_count_.fetch_add(1, std::memory_order_release);
                emit_topic("chat.followup.enqueued",
                           nlohmann::json{{"session_id", active_session_id_},
                                          {"line_preview", line.substr(0, 64)}},
                           nlohmann::json::object(), /*persist=*/false);
            } else {
                logger_->log(agenticdsl::LogLevel::kWarn,
                             "[chat] follow_up queue overflow, rejected length="
                             + std::to_string(line.size()));
                continue;
            }
        }
        // §3.1/§3.2 notify OUTSIDE mutex (avoids holding mutex during wake; reduces contention)
        input_cv_.notify_one();
    }
}

// === chat-session-pdk-lift Change 2: SessionManager 集成 ===

void ChatSession::Impl::hydrate_from_resume(const agenticdsl::ResumeToken& token) {
    // 真实 API (session_manager.h): open(session_id) → SessionHandle (struct),
    // load_jsonl() 无参填充索引, build_context_entries(leaf_node_id) 为 SessionManager 成员。
    session_manager_->open(token.session_id);
    session_manager_->load_jsonl();
    active_session_id_ = token.session_id;

    // ADR-0079 v1.3 INV-7 ②：ResumeToken 是**第二条活着的恢复路径** —— 必须同样走投影，
    // 否则压缩对断线恢复完全无效（旧实现直接 push 每条 content.is_object()）。
    last_projection_ids_.clear();
    messages.clear();
    for (auto& e : session_manager_->project_context_entries(token.leaf_node_id)) {
        last_projection_ids_.push_back(std::move(e.id));
        messages.push_back(std::move(e.message));
    }
    last_node_id_ = token.leaf_node_id;
    if (const auto* leaf = session_manager_->find_node(token.leaf_node_id);
        leaf != nullptr && !leaf->branch_id.empty()) {
        current_branch_id_ = leaf->branch_id;
    }

    // model 一致性: 记录 token.model, 不覆盖本次构造的 provider_mode (D4 裁决: 不持久化 provider)
    if (!token.model.empty()) {
        provider_mode = agent_cfg.provider;
    }

    if (bus) {
        bus->emit(agenticdsl::EventBuilder("session.resumed")
                      .args(nlohmann::json{{"session_id", token.session_id},
                                           {"leaf_node_id", token.leaf_node_id},
                                           {"messages_count",
                                            static_cast<int>(messages.size())}})
                      .meta(nlohmann::json{{"session_id", token.session_id}})
                      .build());
    }
    (void)token.budget_used;  // 由 BudgetController 承担, ChatSession 不重复记账
}

void ChatSession::Impl::persist_messages(const std::vector<nlohmann::json>& msgs,
                                         size_t from_index, const std::string& sid) {
    // 1.5 JSONL 单写者：写入**消息本体**（node.content == 内存里的那条 message），
    // ⇒ SessionManager::build_context_entries() 与 impl_->messages 逐条同源，
    //    恢复路径（restore_from_jsonl）不需要任何字段猜测。
    // 旧的「user + assistant 合成对」写法会丢掉 harness 路径的 tool 结果消息。
    (void)sid;

    // Pi #71（批次 2）：若「预备从某节点开新分支」且本轮首条是 **user 消息** ⇒ 先 fork。
    // ⇒ 该消息（及其后的 assistant）落在**新分支**上；**原分支的 entry 链不变**。
    // ⚠️ fork 失败 ⇒ 留在当前分支（**不半切**：不 fork、不改叶）。
    {
        std::string origin;
        {
            std::lock_guard<std::mutex> lock(pending_branch_mutex_);
            if (!pending_branch_from_.empty() && from_index < msgs.size() &&
                msgs[from_index].value("role", std::string()) == "user") {
                origin = pending_branch_from_;
                pending_branch_from_.clear();
            }
        }
        if (!origin.empty()) {
            try {
                const std::string branch_id =
                    session_manager_->fork(origin, "branch-" + origin.substr(0, 8));
                current_branch_id_ = branch_id;  // ChatSession 侧与 SessionManager 侧同步
                last_node_id_ = origin;         // 新分支从该节点继续（父 = 分支点）
                branch_forked_this_turn_ = true;
            } catch (const std::exception&) {
                // 分支建不出来 ⇒ 维持当前分支（消息照常落当前分支）。
            }
        }
    }

    for (size_t i = from_index; i < msgs.size(); ++i) {
        const std::string node_id = session_manager_->next_node_id();
        agenticdsl::SessionNode node;
        node.id = node_id;
        node.parent_id = last_node_id_;
        node.branch_id = current_branch_id_.empty() ? "main" : current_branch_id_;
        node.content = msgs[i];
        session_manager_->flush_append(node);
        last_node_id_ = node_id;
        // 与 `messages` 按下标对齐的 entry id 缓存（Pi #16 的编辑入口靠它定位）
        last_projection_ids_.push_back(node_id);
    }
}

bool ChatSession::Impl::restore_from_jsonl(const std::string& sid) {
    if (session_manager_ == nullptr) return false;
    try {
        session_manager_->open(sid);
        // load_jsonl() 返回**本文件刚读入**的节点（文件序）；append-only ⇒ 末节点即叶。
        // 用它的返回值而不是 get_branch_leaf(current_branch())：
        // 后者扫的是全局索引，若宿主此前 open 过别的会话，索引里混着别的会话的节点。
        const auto loaded = session_manager_->load_jsonl();
        if (loaded.empty()) return false;
        // ADR-0079 v1.3 INV-7 ①：恢复路径**必须**走投影（否则压缩摘要不进上下文、
        // 被压缩区仍被逐条塞回去）。`build_context_entries()` 仍保留给 /tree 与回放。
        auto projected = session_manager_->project_context_entries(loaded.back().id);
        if (projected.empty()) return false;

        last_projection_ids_.clear();
        messages.clear();
        for (auto& e : projected) {
            last_projection_ids_.push_back(std::move(e.id));
            messages.push_back(std::move(e.message));
        }
        last_node_id_ = loaded.back().id;
        if (!loaded.back().branch_id.empty()) current_branch_id_ = loaded.back().branch_id;
        return true;
    } catch (const std::exception& e) {
        if (logger_) {
            logger_->log(agenticdsl::LogLevel::kWarn,
                         std::string("[session/restore] jsonl restore failed: ") + e.what());
        }
        return false;
    }
}

void ChatSession::Impl::emit_topic(const std::string& topic, nlohmann::json args,
                                   nlohmann::json meta, bool persist) {
    if (!bus) return;
    // A5.6 分级: fast-path (steering/followup enqueue) 只走 bus 内存分发;
    // slow-path 额外标记 meta.persist=true, 供 AppendOnlyEventLog 订阅者识别并落地。
    if (persist) {
        meta["persist"] = true;
    }
    bus->emit(agenticdsl::EventBuilder(topic).args(std::move(args)).meta(std::move(meta)).build());
}

// === 压缩 v2 (ADR-0079 v1.3): 检查点 / 摘要 / 重建 ===

std::string ChatSession::Impl::compaction_session_id() const {
    if (session_manager_ != nullptr) {
        const std::string sid = session_manager_->current_session_id();
        if (!sid.empty()) return sid;
    }
    return active_session_id_;
}

// === Pi #57 残余：技能作用域 ===

namespace {

/// 该工具是否是「读文件」类（读入技能 SKILL.md 的入口）。
///
/// 判定优先看**元数据**（domain == "fs" 且 read_only），退化才看**名字约定**
/// （`*/read`）⇒ 不把「某个工具叫 read 就一定是文件读」写死。
bool looks_like_file_read(const agenticdsl::IToolRegistry* registry,
                          const std::string& tool_name) {
  if (registry != nullptr) {
    for (const auto& [name, meta] : registry->list_metadata()) {
      if (name != tool_name) continue;
      if (meta.read_only && (meta.domain == "fs" || meta.domain == "file")) return true;
      break;
    }
  }
  return tool_name == "read" || tool_name.size() > 5 &&
                             tool_name.compare(tool_name.size() - 5, 5, "/read") == 0;
}

/// 从工具参数（JSON 字符串）里取路径参数。
std::string extract_path_argument(const std::string& arguments) {
  if (arguments.empty()) return {};
  try {
    const auto j = nlohmann::json::parse(arguments);
    if (j.is_object()) {
      for (const char* key : {"path", "file", "filename"}) {
        if (j.contains(key) && j[key].is_string()) return j[key].get<std::string>();
      }
    }
  } catch (const std::exception&) {
    // 参数不是合法 JSON ⇒ 不判定（视为「不是技能读取」）。
  }
  return {};
}

}  // namespace

std::optional<std::vector<std::string>> ChatSession::Impl::resolve_skill_scope(
    const std::string& tool_name, const std::string& arguments) {
  // 技能列表：懒发现一次（与 system prompt 的发现同口径：work_dir + 追加资源目录）。
  if (!skills_discovered_) {
    SkillDiscoveryOptions opts;
    opts.work_dir = agent_cfg.context_work_dir;
    opts.extra_roots = agent_cfg.resource_roots;
    opts.include_project_scope = agent_cfg.include_project_scope;  // Pi 4.3 / #60
    skills_ = discover_skills(opts);
    skills_discovered_ = true;
  }

  if (looks_like_file_read(registry, tool_name)) {
    const std::string path = extract_path_argument(arguments);
    if (!path.empty()) {
      for (const auto& skill : skills_) {
        // 模型看不见的技能（disable-model-invocation）不会被读入 ⇒ 不参与作用域。
        if (skill.disable_model_invocation) continue;
        if (skill.location.empty()) continue;
        // 路径匹配：读到的文件就是该技能的 SKILL.md（绝对路径比较 + 后缀比较兜底）。
        const bool same = path == skill.location ||
                          (path.size() > skill.location.size() &&
                           path.compare(path.size() - skill.location.size(),
                                        skill.location.size(), skill.location) == 0);
        if (!same) continue;
        if (!skill.has_allowed_tools) {
          // 未声明 allowed-tools ⇒ 不收窄（解除作用域）。
          skill_scope_.reset();
        } else {
          skill_scope_ = skill.allowed_tools;
        }
        break;
      }
    }
  }
  return skill_scope_;
}

// === ADR-0096 E1 · AC-E1-2(d)：在途 run 登记与延后释放 =========================
//
// `enter_run()` / `leave_run()` 成对使用；`leave_run()` 由 RAII 守卫保证
// 异常路径也一定调用（否则 `active_runs_` 泄漏 ⇒ `dispose()` 永远延后释放）。
void ChatSession::Impl::enter_run() {
  active_runs_.fetch_add(1, std::memory_order_acq_rel);
}

void ChatSession::Impl::leave_run() {
  if (active_runs_.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
  // 最后一个离开的 run：若 dispose() 撞上了在途 run ⇒ 在此刻真正释放 harness
  // （此刻已无 run 在用 `harness_` ⇒ 无 UAF）。
  if (harness_reset_pending_.exchange(false, std::memory_order_acq_rel)) {
    harness_.reset();
  }
}

std::vector<agenticdsl::ChatMessage> ChatSession::Impl::build_harness_history() const {
    std::vector<agenticdsl::ChatMessage> history;
    // system 段由请求组装模块产出（Phase 2.1）——与 chat() 的既有语义逐字一致：
    // load_context_files=false 且 system_prompt 为空 ⇒ 空串 ⇒ 不插 system 消息。
    {
        AssembleOptions sys_opts;
        sys_opts.work_dir = agent_cfg.context_work_dir;
        sys_opts.load_context_files = agent_cfg.load_context_files;
        sys_opts.user_system_prompt = agent_cfg.system_prompt;
        sys_opts.resource_roots = agent_cfg.resource_roots;   // Pi #56：追加的资源目录
        sys_opts.include_project_scope = agent_cfg.include_project_scope;  // Pi 4.3 / #60
        const std::string system_text = assemble_chat_system_prompt(sys_opts);
        if (!system_text.empty()) {
            history.push_back(agenticdsl::ChatMessage{"system", system_text});
        }
    }
    if (messages.empty()) return history;
    // 排除末尾的**本次用户输入**：harness 的 assemble_messages() 会自行追加。
    const std::size_t n = messages.size() - 1;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& m = messages[i];
        if (!m.is_object()) continue;
        history.push_back(agenticdsl::ChatMessage{m.value("role", "user"),
                                                  m.value("content", std::string{})});
    }
    return history;
}

void ChatSession::Impl::emit_compact_failed(const std::string& reason,
                                            std::size_t tokens_before,
                                            const std::string& detail) {
    if (!bus) return;
    nlohmann::json args{{"session_id", compaction_session_id()},
                        {"reason", reason},
                        {"tokens_before", tokens_before}};
    if (!detail.empty()) args["detail"] = detail;
    bus->emit(agenticdsl::EventBuilder("context.compact.failed")
                  .args(std::move(args))
                  .meta(nlohmann::json{{"session_id", compaction_session_id()}})
                  .build());
}

void ChatSession::Impl::rebuild_messages_from_projection() {
    // INV-7 ④：压缩后一律由投影重算，**禁止**手工 push 摘要。
    // 本轮尚未落盘的尾巴（`in_flight_from_index_` 起的消息）必须接回去 —— 否则
    // 本次用户输入会从内存历史里消失（它还没进文件，投影里没有）。
    std::vector<nlohmann::json> tail;
    if (in_flight_from_index_ < messages.size()) {
        tail.assign(messages.begin() + static_cast<std::ptrdiff_t>(in_flight_from_index_),
                    messages.end());
    }
    last_projection_ids_.clear();
    messages.clear();
    for (auto& e : session_manager_->project_context_entries(last_node_id_)) {
        last_projection_ids_.push_back(std::move(e.id));
        messages.push_back(std::move(e.message));
    }
    for (auto& m : tail) messages.push_back(std::move(m));
}

std::size_t ChatSession::Impl::maybe_compact(const std::string& reason, bool force,
                                             std::size_t request_tokens_hint) {
    if (!force && !agent_cfg.compaction_enabled) return 0;
    if (session_manager_ == nullptr || last_node_id_.empty()) return 0;

    // 1) 投影 = 压缩输入（INV-2：投影是唯一真相）
    const auto projection = session_manager_->project_context(last_node_id_);
    std::size_t tokens_before = 0;
    for (const auto& m : projection) tokens_before += agenticdsl::compaction::estimate_tokens(m);

    // 2) 阈值：显式覆盖优先，否则 contextWindow - reserve（Pi #19）；手动触发跳过
    std::size_t threshold = 0;
    if (session_cfg.compact_threshold_tokens > 0) {
        threshold = static_cast<std::size_t>(session_cfg.compact_threshold_tokens);
    } else {
        // Phase 4.2 / #48（T4.6b）：阈值按**实际派发的物理模型**算（虚拟模型不在目录里
        // ⇒ 会退到保守默认 16384 ⇒ 提前压缩）。未装配路由 ⇒ 仍用请求的模型名（逐字等价）。
        const std::string& threshold_model =
            last_physical_model_.empty() ? agent_cfg.model : last_physical_model_;
        const auto model = agenticdsl::lookup_model(threshold_model, {}, nullptr);
        threshold = static_cast<std::size_t>(
            agenticdsl::compaction_threshold_tokens(model, agent_cfg.compaction_reserve_tokens));
    }
    // 决策体量 = max(已落盘投影, 本次请求体量) —— 单次 run 内被 tool 输出撑爆时，
    // 落盘量可能远小于实际请求量（折叠模式下 tool 结果不进历史）。
    const std::size_t decision_tokens = std::max(tokens_before, request_tokens_hint);
    if (!force && decision_tokens <= threshold) return 0;

    // 3) 摘要能力：无 provider 且无自定义 summarizer ⇒ 明确失败（不静默、不伪造摘要）
    if (!turn_provider_ && !compaction_summarizer_) {
        emit_compact_failed("no_provider", tokens_before, "no turn provider / summarizer");
        return 0;
    }

    // 4) 门控（#30：可拦截 / 取消）
    if (compaction_gate_) {
        CompactionRequest req{compaction_session_id(), tokens_before, threshold, reason};
        if (compaction_gate_(req) == CompactionDecision::kCancel) {
            emit_compact_failed("cancelled", tokens_before, "cancelled by host gate");
            return 0;
        }
    }

    if (bus) {
        bus->emit(agenticdsl::EventBuilder("context.compact.before")
                      .args(nlohmann::json{{"session_id", compaction_session_id()},
                                           {"tokens_before", tokens_before},
                                           {"threshold", threshold},
                                           {"reason", reason}})
                      .meta(nlohmann::json{{"session_id", compaction_session_id()}})
                      .build());
    }

    // 5) 摘要（固定模板；自定义 summarizer 优先）
    const std::string prompt = agenticdsl::compaction::build_summary_prompt(projection);
    std::string summary;
    nlohmann::json usage = nullptr;
    if (compaction_summarizer_) {
        summary = compaction_summarizer_(prompt);
    } else {
        agenticdsl::TurnRequest treq;
        treq.messages = {agenticdsl::ChatMessage{"user", prompt}};
        treq.model = agent_cfg.model;
        treq.thinking_level = agent_cfg.thinking_level;  // Pi #17：摘要请求同样带级别（对称于 model）
        const auto resp = turn_provider_->generate(treq, std::stop_token{});
        if (!resp.ok) {
            emit_compact_failed("summary_failed", tokens_before,
                                resp.error_message.empty() ? "provider error" : resp.error_message);
            return 0;
        }
        summary = resp.text;
        usage = nlohmann::json{{"prompt_tokens", resp.usage.prompt_tokens},
                               {"completion_tokens", resp.usage.completion_tokens}};
    }
    if (summary.empty()) {
        emit_compact_failed("summary_failed", tokens_before, "empty summary");
        return 0;
    }
    // D16 S1：摘要 ≤ 2 KiB（单条 entry 远小于 PIPE_BUF ⇒ 单次 write 原子）
    if (summary.size() > agenticdsl::compaction::kMaxSummaryBytes) {
        summary.resize(agenticdsl::compaction::kMaxSummaryBytes);
    }

    // 6) 切点（#22 / #24）：迭代压缩从上一轮 first_kept 起算 ⇒ 切点单调后移
    std::vector<agenticdsl::SessionNode> path = session_manager_->build_context_entries(last_node_id_);
    std::size_t window_begin = 0;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i].type != "compaction") continue;
        const std::string prev_kept =
            path[i].meta.is_object() && path[i].meta.contains("first_kept_entry_id") &&
                    path[i].meta["first_kept_entry_id"].is_string()
                ? path[i].meta["first_kept_entry_id"].get<std::string>()
                : std::string{};
        for (std::size_t j = 0; j < i; ++j) {
            if (path[j].id == prev_kept) {
                window_begin = j;
                break;
            }
        }
    }
    std::vector<agenticdsl::SessionNode> window(
        path.begin() + static_cast<std::ptrdiff_t>(window_begin), path.end());
    const auto cut = agenticdsl::compaction::select_cut_point(
        window, agent_cfg.compaction_keep_recent_tokens);
    if (cut.first_kept_entry_id.empty()) {
        emit_compact_failed("no_cut_point", tokens_before, "no legal cut point");
        return 0;
    }

    // 7) 追加 compaction entry（INV-1：永不重写文件），再推进叶（INV-7 ③）
    agenticdsl::CompactionSpec spec;
    spec.summary = summary;
    spec.first_kept_entry_id = cut.first_kept_entry_id;
    spec.tokens_before = tokens_before;
    spec.usage = usage;
    // #25：压缩边界的 system 快照（与下一轮请求的 system 段同源 ⇒ V20）
    {
        AssembleOptions sys_opts;
        sys_opts.work_dir = agent_cfg.context_work_dir;
        sys_opts.load_context_files = agent_cfg.load_context_files;
        sys_opts.user_system_prompt = agent_cfg.system_prompt;
        sys_opts.resource_roots = agent_cfg.resource_roots;   // Pi #56：追加的资源目录
        sys_opts.include_project_scope = agent_cfg.include_project_scope;  // Pi 4.3 / #60
        spec.system_message = assemble_chat_system_prompt(sys_opts);
    }
    const std::string entry_id = session_manager_->append_compaction_entry(spec);
    last_node_id_ = entry_id;

    // 8) 由投影重算内存历史（INV-7 ④）
    rebuild_messages_from_projection();

    // 9) 成功事件
    if (bus) {
        std::size_t tokens_after = 0;
        for (const auto& m : messages) {
            tokens_after += agenticdsl::compaction::estimate_tokens(m);
        }
        bus->emit(agenticdsl::EventBuilder("context.compact.success")
                      .args(nlohmann::json{{"session_id", compaction_session_id()},
                                           {"tokens_before", tokens_before},
                                           {"tokens_after", tokens_after},
                                           {"summary_length", summary.size()},
                                           {"first_kept_entry_id", cut.first_kept_entry_id},
                                           {"reason", reason}})
                      .meta(nlohmann::json{{"session_id", compaction_session_id()}})
                      .build());
    }
    return summary.size();
}

void ChatSession::set_compaction_gate(CompactionGate gate) {
    impl_->compaction_gate_ = std::move(gate);
}

void ChatSession::set_compaction_summarizer(CompactionSummarizer summarizer) {
    impl_->compaction_summarizer_ = std::move(summarizer);
}

std::size_t ChatSession::compact_now() {
    return impl_->maybe_compact("manual", /*force=*/true);
}

std::vector<std::string> ChatSession::history_entry_ids() const {
    return impl_->last_projection_ids_;
}

bool ChatSession::set_model(const std::string& model) {
    if (model.empty()) return false;
    impl_->agent_cfg.model = model;
    if (impl_->harness_) impl_->harness_->set_model(model);
    if (impl_->session_manager_ == nullptr) return false;
    // Pi #17：模型变更落成 entry（不进上下文，但可审计 / 可回放）
    const std::string id = impl_->session_manager_->append_model_change_entry(
        impl_->agent_cfg.provider, model);
    impl_->last_node_id_ = id;
    return true;
}

bool ChatSession::set_thinking_level(agenticdsl::ThinkingLevel level) {
    // Pi #17 的第二半：思考级别变更落成 entry（与 `set_model` 同型）。
    // ① 内存生效（会话配置）② 传给 harness（下一轮请求用）③ 落 entry。
    impl_->agent_cfg.thinking_level = level;
    if (impl_->harness_) impl_->harness_->set_thinking_level(level);
    if (impl_->session_manager_ == nullptr) return false;  // 未落 entry，但级别已生效
    const std::string id =
        impl_->session_manager_->append_thinking_level_entry(level);
    impl_->last_node_id_ = id;
    return true;
}

bool ChatSession::edit_context(const std::string& entry_id,
                               std::optional<std::string> replacement) {
    if (impl_->session_manager_ == nullptr || entry_id.empty()) return false;
    if (impl_->session_manager_->find_node(entry_id) == nullptr) return false;
    nlohmann::json rep = replacement.has_value()
                             ? nlohmann::json{{"content", *replacement}}
                             : nlohmann::json(nullptr);
    const std::string id =
        impl_->session_manager_->append_context_edit_entry(entry_id, std::move(rep));
    impl_->last_node_id_ = id;
    impl_->rebuild_messages_from_projection();
    return true;
}

std::size_t ChatSession::switch_branch_with_summary(const std::string& branch_id) {
    if (impl_->session_manager_ == nullptr || branch_id.empty()) return 0;
    if (!impl_->turn_provider_ && !impl_->compaction_summarizer_) {
        impl_->emit_compact_failed("no_provider", 0, "switch_branch_with_summary");
        return 0;
    }
    // 换枝点 = 目标分支的 fork 起点；被弃路径的叶 = 当前分支的文件序最后一条。
    std::string switch_point;
    for (const auto& bm : impl_->session_manager_->list_branches()) {
        if (bm.branch_id == branch_id) {
            switch_point = bm.forked_from_node;
            break;
        }
    }
    const std::string from_leaf = impl_->session_manager_->get_branch_leaf(
        impl_->current_branch_id_.empty() ? "main" : impl_->current_branch_id_);

    // 摘要输入 = 当前分支的投影（INV-2）
    const auto projection = impl_->session_manager_->project_context(impl_->last_node_id_);
    const std::string prompt = agenticdsl::compaction::build_summary_prompt(projection);
    std::string summary;
    nlohmann::json usage = nullptr;
    if (impl_->compaction_summarizer_) {
        summary = impl_->compaction_summarizer_(prompt);
    } else {
        agenticdsl::TurnRequest treq;
        treq.messages = {agenticdsl::ChatMessage{"user", prompt}};
        treq.model = impl_->agent_cfg.model;
        treq.thinking_level = impl_->agent_cfg.thinking_level;  // Pi #17：摘要请求同样带级别
        const auto resp = impl_->turn_provider_->generate(treq, std::stop_token{});
        if (!resp.ok) {
            impl_->emit_compact_failed("summary_failed", 0, "switch_branch_with_summary");
            return 0;
        }
        summary = resp.text;
        usage = nlohmann::json{{"prompt_tokens", resp.usage.prompt_tokens},
                               {"completion_tokens", resp.usage.completion_tokens}};
    }
    if (summary.empty()) {
        impl_->emit_compact_failed("summary_failed", 0, "switch_branch_with_summary");
        return 0;
    }
    if (summary.size() > agenticdsl::compaction::kMaxSummaryBytes) {
        summary.resize(agenticdsl::compaction::kMaxSummaryBytes);
    }

    // 先追加 entry（写入顺序：先落盘，再切内存状态 —— INV-6）
    impl_->session_manager_->switch_branch(branch_id);  // 校验分支存在（不存在会抛）
    const std::string entry_id = impl_->session_manager_->append_branch_summary_entry(
        from_leaf, summary, usage, switch_point);
    impl_->current_branch_id_ = branch_id;
    impl_->last_node_id_ = entry_id;
    impl_->rebuild_messages_from_projection();
    return summary.size();
}

// === Pi #71（批次 2）：从某条 user message 开新分支 ===

namespace {

/// 节点内容 ⇒ (是否 user 消息, 文本)。
/// - `{"role":"user","content":…}` ⇒ 生产路径（`persist_messages` 写的形态）；
/// - `{"message":…}`（无 role）⇒ `SessionManager::append_to_branch` 的简化形态 ⇒ 视为用户输入。
std::pair<bool, std::string> user_node_text(const nlohmann::json& content) {
    if (!content.is_object()) return {false, {}};
    if (content.contains("role")) {
        const auto role = content.value("role", std::string());
        if (role != "user") return {false, {}};
        return {true, content.value("content", std::string())};
    }
    if (content.contains("message")) {
        return {true, content.value("message", std::string())};
    }
    return {false, {}};
}

}  // namespace

bool ChatSession::prepare_branch_from(const std::string& node_id, std::string* error) {
    auto fail = [&](const std::string& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (impl_->session_manager_ == nullptr) return fail("no session manager");
    if (node_id.empty()) return fail("empty node id");
    const auto* node = impl_->session_manager_->find_node(node_id);
    if (node == nullptr) return fail("node not found: " + node_id);
    // 必须是 **user 消息**（Pi：选中 user message 才能「把它的文本放回编辑器」）。
    // ⚠️ 树里有**两种**消息内容形态：生产路径（`persist_messages`）写
    // `{"role":"user","content":…}`；`SessionManager::append_to_branch` 的简化形态写
    // `{"message":…}`（无 role ⇒ 视为用户输入，见 `user_node_text`）。
    const auto [is_user, text] = user_node_text(node->content);
    if (!is_user) return fail("node is not a user message: " + node_id.substr(0, 8));
    {
        std::lock_guard<std::mutex> lock(impl_->pending_branch_mutex_);
        impl_->pending_branch_from_ = node_id;
    }
    return true;
}

std::string ChatSession::pending_branch_from() const {
    std::lock_guard<std::mutex> lock(impl_->pending_branch_mutex_);
    return impl_->pending_branch_from_;
}

void ChatSession::clear_pending_branch_from() {
    std::lock_guard<std::mutex> lock(impl_->pending_branch_mutex_);
    impl_->pending_branch_from_.clear();
}

// === chat-session-static-logger-injection: 进程级 default logger (Meyers singleton) ===

std::unique_ptr<agenticdsl::ILogger>& ChatSession::default_logger_slot() {
    static std::unique_ptr<agenticdsl::ILogger> slot;  // C++11 magic statics 线程安全初始化
    return slot;
}

void ChatSession::set_default_logger(std::unique_ptr<agenticdsl::ILogger> logger) {
    default_logger_slot() = std::move(logger);
}

agenticdsl::ILogger* ChatSession::get_default_logger() {
    return default_logger_slot().get();
}

void ChatSession::clear_default_logger() {
    default_logger_slot().reset();
}

namespace detail {
void log_static_diag(agenticdsl::LogLevel level, const std::string& msg) {
    if (auto* logger = ChatSession::get_default_logger()) {
        logger->log(level, msg);
    } else {
        std::cerr << msg << std::endl;
    }
}
}

}  // namespace hydraforge::pdk
