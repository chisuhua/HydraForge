// examples/pdk_chat_demo/rpc_handler.cpp
// Pi #67 / #68：RPC 命令面 + id 关联实现。协议说明见 rpc_handler.h 顶部。
#include "rpc_handler.h"

#include "commands/command_globals.h"
#include "tui/tree_renderer.h"

#include <chrono>
#include <deque>
#include <utility>

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/itool_registry.h>
#include <common/tools/tool_coordinator.h>
#include <core/session_manager.h>
#include <core/types/tool_result.h>

namespace pdk_chat_demo {

namespace {

/// 需要排队（会改会话状态）的命令 —— 由 worker 线程**串行**执行。
bool is_queued_method(const std::string& method) {
    return method == "prompt" || method == "get_messages" || method == "compact" ||
           method == "set_model" || method == "get_tree" || method == "fork" ||
           method == "clone";
}

}  // namespace

class RpcHandler::Impl {
public:
    struct Queued {
        std::string id;
        std::string method;
        nlohmann::json params;
    };

    hydraforge::pdk::ChatSession& session;
    std::shared_ptr<agenticdsl::IInteractionBus> bus;
    std::ostream* out;
    std::function<bool()> stop_requested;

    /// stdout 写保护：读线程（带外响应）与 worker（排队响应）与总线回调线程都会写。
    std::mutex out_mutex_;
    /// 队列保护（读线程 push / worker pop）。
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<Queued> queue_;
    bool worker_done_ = false;

    std::atomic<bool> stop_{false};
    /// 停止来源：命令（`shutdown`）vs 信号/外部 vs EOF。用于收尾行的 `reason`。
    std::atomic<int> stop_reason_{0};   // 0 = 未停 / EOF，1 = shutdown 命令，2 = 外部信号
    std::atomic<bool> in_flight_{false};
    /// worker 正在执行的命令数（drain 的判据之一：队列空 ≠ 命令已完成）。
    std::atomic<int> active_{0};
    std::uint64_t seq_ = 0;
    std::vector<size_t> sub_ids_;

    Impl(hydraforge::pdk::ChatSession& s, std::shared_ptr<agenticdsl::IInteractionBus> b,
         std::ostream* o, std::function<bool()> stop)
        : session(s), bus(std::move(b)), out(o), stop_requested(std::move(stop)) {
        if (bus) {
            const auto topics = {
                "conversation.user_message",
                "conversation.assistant_message",
                "tool.execution.start",
                "tool.execution.end",
                "harness.turn.start",
                "harness.turn.decision",
                "harness.turn.end",
                "harness.run.done",
                "harness.run.error",
                "session.persisted",
            };
            for (const auto& topic : topics) {
                auto id = bus->subscribe(
                    topic, [this, topic](const agenticdsl::BusEvent& event) {
                        nlohmann::json data = event.payload.data;
                        if (event.payload.meta.is_object()) {
                            for (auto it = event.payload.meta.begin();
                                 it != event.payload.meta.end(); ++it) {
                                if (!data.contains(it.key())) data[it.key()] = it.value();
                            }
                        }
                        // 事件行**没有 id**（只有 `type == "event"`）⇒ 与响应行可判别。
                        write(nlohmann::json{{"type", "event"}, {"topic", topic}, {"data", data}});
                    });
                sub_ids_.push_back(id);
            }
        }
    }

    ~Impl() {
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            stop_.store(true, std::memory_order_release);
        }
        queue_cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        if (bus) {
            for (auto id : sub_ids_) bus->unsubscribe(id);
        }
    }

    /// 写一行协议（加 seq / ts_ms；`dump()` 保证行内无裸换行 ⇒ 严格 JSONL）。
    void write(nlohmann::json line) {
        if (!out) return;
        std::lock_guard<std::mutex> lock(out_mutex_);
        line["seq"] = seq_++;
        line["ts_ms"] = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        (*out) << line.dump() << '\n';
        out->flush();
    }

    void write_ok(const std::string& id, nlohmann::json result) {
        write(nlohmann::json{{"id", id}, {"ok", true}, {"result", std::move(result)}});
    }

    void write_err(const std::string& id, const std::string& code, const std::string& message) {
        write(nlohmann::json{{"id", id},
                              {"ok", false},
                              {"error", nlohmann::json{{"code", code}, {"message", message}}}});
    }

    // ── 命令实现 ────────────────────────────────────────────────────────────

    /// 带外命令：读线程立即执行 + 立即回响应。
    void handle_out_of_band(const std::string& id, const std::string& method,
                            const nlohmann::json& params) {
        if (method == "abort") {
            session.request_stop();
            write_ok(id, nlohmann::json{{"aborted", true}});
            return;
        }
        if (method == "shutdown") {
            write_ok(id, nlohmann::json{{"shutdown", true}});
            stop_reason_.store(1, std::memory_order_release);
            stop_.store(true, std::memory_order_release);
            return;
        }
        if (method == "get_state") {
            // 只报**自带锁**的面（会话 id / 队列长度 / handler 自己的状态）。
            // 刻意**不**读 `history()`（`messages` 在 prompt 执行中会被改 ⇒ 读它就是 data race）。
            std::lock_guard<std::mutex> lock(queue_mutex_);
            write_ok(id, nlohmann::json{
                             {"session_id", session.session_id()},
                             {"shutdown_requested", stop_.load(std::memory_order_acquire)},
                             {"inflight", in_flight_.load(std::memory_order_acquire)},
                             {"pending_commands", static_cast<int>(queue_.size())},
                             {"queued_steering",
                              static_cast<int>(session.queue_size(
                                  hydraforge::pdk::QueueKind::Steering))},
                             {"queued_follow_up",
                              static_cast<int>(session.queue_size(
                                  hydraforge::pdk::QueueKind::FollowUp))},
                         });
            return;
        }
        if (method == "steer" || method == "follow_up") {
            const std::string text = params.value("text", std::string{});
            if (text.empty()) {
                write_err(id, "invalid_params", "steer/follow_up requires a non-empty 'text'");
                return;
            }
            const bool ok = (method == "steer") ? session.push_steering(text)
                                                : session.push_follow_up(text);
            write_ok(id, nlohmann::json{{"queued", ok}});
            return;
        }
        write_err(id, "unknown_method", "no such method: " + method);
    }

    /// 排队命令：worker 线程串行执行。
    void handle_queued(const Queued& cmd) {
        const std::string& id = cmd.id;
        const std::string& method = cmd.method;
        const nlohmann::json& params = cmd.params;

        if (method == "prompt") {
            const std::string text = params.value("text", std::string{});
            if (text.empty()) {
                write_err(id, "invalid_params", "prompt requires a non-empty 'text'");
                return;
            }
            in_flight_.store(true, std::memory_order_release);
            const auto result = session.chat(text);
            in_flight_.store(false, std::memory_order_release);
            nlohmann::json r{{"text", result.response},
                              {"steps", result.total_steps},
                              {"tokens", result.total_tokens},
                              {"cost_usd", result.cost_usd}};
            if (!result.success) {
                r["error"] = result.error_message;
            }
            write_ok(id, std::move(r));
            return;
        }
        if (method == "get_messages") {
            write_ok(id, nlohmann::json{{"messages", session.history()}});
            return;
        }
        if (method == "compact") {
            write_ok(id, nlohmann::json{{"compacted", static_cast<int>(session.compact_now())}});
            return;
        }
        if (method == "set_model") {
            const std::string model = params.value("model", std::string{});
            if (model.empty()) {
                write_err(id, "invalid_params", "set_model requires a non-empty 'model'");
                return;
            }
            const bool ok = session.set_model(model);
            if (!ok) {
                write_err(id, "set_model_failed", "set_model rejected (no session manager?)");
                return;
            }
            write_ok(id, nlohmann::json{{"model", model}});
            return;
        }
        if (method == "get_tree") {
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            const std::string leaf =
                g_session_manager->get_branch_leaf(g_session_manager->current_branch());
            write_ok(id, nlohmann::json{{"tree", render_session_tree(*g_session_manager, leaf)}});
            return;
        }
        if (method == "fork" || method == "clone") {
            if (g_command_coordinator == nullptr || g_session_manager == nullptr) {
                write_err(id, "not_initialized", "fork/clone require coordinator + session manager");
                return;
            }
            agenticdsl::ToolCallContext tctx;
            tctx.session_id = tctx.session_id.empty() ? "main" : tctx.session_id;
            tctx.caller_layer = "workflow";
            agenticdsl::ToolMetadata meta;
            meta.name = (method == "fork") ? "session/fork" : "session/clone";
            meta.description = meta.name;
            meta.domain = "plugin";
            std::unordered_map<std::string, std::string> args;
            if (method == "fork") {
                std::string node_id = params.value("node_id", std::string{});
                if (node_id.empty()) {
                    node_id = g_session_manager->get_branch_leaf(g_session_manager->current_branch());
                }
                args["node_id"] = node_id;
                args["branch_name"] = params.value("branch_name", std::string{"rpc-fork"});
            } else {
                std::string branch_id = params.value("branch_id", std::string{});
                if (branch_id.empty()) branch_id = g_session_manager->current_branch();
                args["branch_id"] = branch_id;
            }
            const auto r = g_command_coordinator->execute(meta, tctx, args);
            if (!r.ok) {
                write_err(id, method + "_failed", r.meta.dump());
                return;
            }
            nlohmann::json res = r.data;
            write_ok(id, std::move(res));
            return;
        }
        write_err(id, "unknown_method", "no such method: " + method);
    }

    void worker_loop() {
        for (;;) {
            Queued cmd;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                queue_cv_.wait(lock, [this] {
                    return worker_done_ || stop_.load(std::memory_order_acquire) ||
                           !queue_.empty();
                });
                if (queue_.empty()) {
                    // 退出条件：**必须**同时看 worker_done_ 与 stop_ —— 析构路径只置 stop_
                    // （run() 正常收尾才置 worker_done_）⇒ 漏掉 stop_ 会让 worker 永久阻塞在 cv 上
                    // ⇒ RpcHandler 析构时 join 永不返回（实测 hang）。
                    if (worker_done_ || stop_.load(std::memory_order_acquire)) return;
                    continue;
                }
                cmd = std::move(queue_.front());
                queue_.pop_front();
                active_.fetch_add(1, std::memory_order_acq_rel);
            }
            handle_queued(cmd);
            active_.fetch_sub(1, std::memory_order_acq_rel);
            // ⚠️ **必须**通知：drain() 等的是「队列空 **且** 无在途命令」，
            //    而 worker 弹出命令后队列已空、命令还在执行 —— 不通知的话 drain 会
            //    在 cv 上永久睡死（谓词已真但没人唤醒它去重新检查）⇒ 实测 hang。
            {
                std::lock_guard<std::mutex> lock(queue_mutex_);
            }
            queue_cv_.notify_all();
        }
    }

    std::thread worker_;
};

RpcHandler::RpcHandler(hydraforge::pdk::ChatSession& session,
                       std::shared_ptr<agenticdsl::IInteractionBus> bus, std::ostream* out,
                       std::function<bool()> stop_requested)
    : impl_(std::make_unique<Impl>(session, std::move(bus), out, std::move(stop_requested))) {
    impl_->worker_ = std::thread([this] { impl_->worker_loop(); });
}

RpcHandler::~RpcHandler() = default;

void RpcHandler::submit_line(const std::string& line) {
    if (line.empty()) return;
    nlohmann::json req = nlohmann::json::parse(line, nullptr, /*allow_exceptions=*/false);
    if (req.is_discarded() || !req.is_object()) {
        impl_->write_err("", "invalid_json", "request is not a JSON object");
        return;
    }
    const std::string id = req.value("id", std::string{});
    const std::string method = req.value("method", std::string{});
    if (method.empty()) {
        impl_->write_err(id, "invalid_params", "request requires a 'method'");
        return;
    }
    nlohmann::json params = req.contains("params") && req["params"].is_object()
                                 ? req["params"]
                                 : nlohmann::json::object();

    if (is_queued_method(method)) {
        {
            std::lock_guard<std::mutex> lock(impl_->queue_mutex_);
            impl_->queue_.push_back(Impl::Queued{id, method, std::move(params)});
        }
        impl_->queue_cv_.notify_one();
        return;
    }
    impl_->handle_out_of_band(id, method, params);
}

void RpcHandler::drain() {
    std::unique_lock<std::mutex> lock(impl_->queue_mutex_);
    // 判据 = 「队列空 **且** 无在途命令」—— 只看队列空会在命令还在执行时提前返回。
    impl_->queue_cv_.wait(lock, [this] {
        return impl_->queue_.empty() && impl_->active_.load(std::memory_order_acquire) == 0;
    });
}

void RpcHandler::request_stop() {
    impl_->stop_.store(true, std::memory_order_release);
}

int RpcHandler::run(std::istream& in) {
    impl_->write(nlohmann::json{{"type", "ready"},
                                {"protocol", 1},
                                {"session_id", impl_->session.session_id()}});
    std::string line;
    while (std::getline(in, line)) {
        if (impl_->stop_.load(std::memory_order_acquire)) break;
        if (impl_->stop_requested && impl_->stop_requested()) {
            impl_->stop_reason_.store(2, std::memory_order_release);
            impl_->stop_.store(true, std::memory_order_release);
            break;
        }
        submit_line(line);
    }
    // 退出前：在途 prompt 收尾（abort）+ 排队命令跑完 ⇒ 有序关闭。
    impl_->session.request_stop();
    {
        std::lock_guard<std::mutex> lock(impl_->queue_mutex_);
        impl_->worker_done_ = true;
    }
    impl_->queue_cv_.notify_all();
    if (impl_->worker_.joinable()) impl_->worker_.join();
    drain();
    const char* reason = "eof";
    switch (impl_->stop_reason_.load(std::memory_order_acquire)) {
        case 1: reason = "command"; break;
        case 2: reason = "signal"; break;
        default: reason = "eof"; break;
    }
    impl_->write(nlohmann::json{{"type", "shutdown"},
                                {"reason", reason},
                                {"exit_code", 0}});
    return 0;
}

}  // namespace pdk_chat_demo
