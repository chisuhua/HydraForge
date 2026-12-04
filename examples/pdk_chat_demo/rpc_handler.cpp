// examples/pdk_chat_demo/rpc_handler.cpp
// Pi #67 / #68：RPC 命令面 + id 关联实现。协议说明见 rpc_handler.h 顶部。
#include "rpc_handler.h"

#include "commands/command_globals.h"
#include "tui/tree_renderer.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <unordered_map>
#include <utility>

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/itool_registry.h>
#include <common/tools/command_registry.h>
#include <common/tools/tool_coordinator.h>
#include <core/session_manager.h>
#include <core/types/tool_result.h>

namespace pdk_chat_demo {

namespace {

/// 需要排队（会改会话状态）的命令 —— 由 worker 线程**串行**执行。
bool is_queued_method(const std::string& method) {
    // 判据（沿用 coding-agent-interfaces 3.1b 段，**不逐条重争**）：改会话状态（messages /
    // 分支树 / 模型名 / 会话 id）⇒ 排队（单 worker 串行）；只碰**自带锁**的独立面或只读快照
    // ⇒ 带外（读线程立即处理，长跑中的 prompt 期间也要能生效）。
    return method == "prompt" || method == "get_messages" || method == "compact" ||
           method == "set_model" || method == "get_tree" || method == "fork" ||
           method == "branch" ||  // Pi #71：会话内开分支（改分支树）⇒ 与 fork/clone 同类
           method == "clone" || method == "new_session" || method == "switch_session" ||
           method == "cycle_model" || method == "set_session_name" ||
           method == "get_session_stats" || method == "get_entries" ||
           method == "get_fork_messages" || method == "get_last_assistant_text";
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
    /// 模型目录快照（装配期从 provider 的 `available_models()` 取；见 `RpcModel`）。
    std::vector<RpcModel> models;
    /// 当前模型名（`set_model` / `cycle_model` 会更新；`cycle_model` 以它为起点）。
    std::string current_model;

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
         std::ostream* o, std::function<bool()> stop, std::vector<RpcModel> mdl,
         std::string init_model)
        : session(s),
          bus(std::move(b)),
          out(o),
          stop_requested(std::move(stop)),
          models(std::move(mdl)),
          current_model(std::move(init_model)) {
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

    /// 模型目录条目 → JSON（Pi 的 Model object 的本仓子集）。
    static nlohmann::json model_json(const RpcModel& m) {
        return nlohmann::json{{"name", m.name},
                              {"provider", m.provider},
                              {"contextWindow", m.context_window},
                              {"capabilities", m.capabilities}};
    }

    /// 当前会话文件路径（无 SessionManager ⇒ 空串）。
    std::string session_file_path() const {
        if (g_session_manager == nullptr) return {};
        try {
            const auto dir = g_session_manager->dir();
            const auto sid = g_session_manager->current_session_id();
            if (sid.empty()) return dir.string();
            return (dir / (sid + ".jsonl")).string();
        } catch (const std::exception&) {
            return {};
        }
    }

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
                             // Pi 同名键（补齐可得的部分；见清单文档 §三）：
                             // ⚠️ `messageCount` **刻意缺席** —— `history()` 在 prompt 执行中会被改，读它就是
                             // data race（本命令只报「自带锁的面」的原因）。
                             {"model", current_model},
                             {"isStreaming", in_flight_.load(std::memory_order_acquire)},
                             {"pendingMessageCount",
                                              static_cast<int>(session.queue_size(
                                                                      hydraforge::pdk::QueueKind::Steering) +
                                                               session.queue_size(
                                                                   hydraforge::pdk::QueueKind::FollowUp))},
                             {"sessionFile", session_file_path()},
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
        if (method == "clear_queue") {
            // Pi：清空 steering / follow-up 并**返回被清的文本**（客户端要放回编辑框）。
            const auto steering = session.drain_queue(hydraforge::pdk::QueueKind::Steering);
            const auto follow_up = session.drain_queue(hydraforge::pdk::QueueKind::FollowUp);
            write_ok(id, nlohmann::json{{"steering", steering}, {"followUp", follow_up}});
            return;
        }
        if (method == "get_available_models") {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& m : models) arr.push_back(model_json(m));
            write_ok(id, nlohmann::json{{"models", arr}});
            return;
        }
        if (method == "get_commands") {
            // 本仓的可发现命令面 = `CommandRegistry`（slash 命令）⇒ source="extension"。
            // Pi 还列 prompt 模板与 skill（`source:"prompt"` / `"skill"`）—— 本仓**无**这两个
            // 会话级注册面（技能是 PDK 插件）⇒ 不伪造该两类键，见清单文档 §三。
            nlohmann::json arr = nlohmann::json::array();
            if (g_command_registry != nullptr) {
                for (const auto& spec : g_command_registry->list_commands()) {
                    arr.push_back(nlohmann::json{{"name", spec.name},
                                                 {"description", spec.description},
                                                 {"source", "extension"}});
                }
            }
            write_ok(id, nlohmann::json{{"commands", arr}});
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
            current_model = model;   // cycle_model 以它为起点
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
        // Pi #71：`fork` = 派生**新会话**（Pi 语义）；会话内开分支 ⇒ `branch` 方法。
        // 旧语义（`fork` 建分支）已移除 —— 不提供别名（见 openspec tasks.md T3.3）。
        if (method == "fork" || method == "branch" || method == "clone") {
            if (g_command_coordinator == nullptr || g_session_manager == nullptr) {
                write_err(id, "not_initialized", "fork/branch/clone require coordinator + session manager");
                return;
            }
            agenticdsl::ToolCallContext tctx;
            tctx.session_id = tctx.session_id.empty() ? "main" : tctx.session_id;
            tctx.caller_layer = "workflow";
            agenticdsl::ToolMetadata meta;
            meta.name = (method == "fork")     ? "session/fork"
                        : (method == "branch") ? "session/new_branch"
                                               : "session/clone";
            meta.description = meta.name;
            meta.domain = "plugin";
            // 参数口径（Pi #71）：`fork` 只认 `node_id`（派生新会话，不再建分支）；
            // `branch` = 会话内开分支（`node_id` + 可选 `branch_name`）；`clone` 认 `branch_id`。
            std::unordered_map<std::string, std::string> args;
            if (method == "clone") {
                std::string branch_id = params.value("branch_id", std::string{});
                if (branch_id.empty()) branch_id = g_session_manager->current_branch();
                args["branch_id"] = branch_id;
            } else {
                std::string node_id = params.value("node_id", std::string{});
                if (node_id.empty()) {
                    node_id = g_session_manager->get_branch_leaf(g_session_manager->current_branch());
                }
                args["node_id"] = node_id;
                if (method == "branch") {
                    args["branch_name"] = params.value("branch_name", std::string{"rpc-branch"});
                }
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
        if (method == "new_session" || method == "switch_session") {
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            std::string sid = params.value("session_id", std::string{});
            try {
                if (method == "new_session") {
                    if (sid.empty()) {
                        sid = "rpc-" + std::to_string(
                                          std::chrono::system_clock::now().time_since_epoch().count());
                    }
                    g_session_manager->open(sid);   // 创建/打开会话文件
                    session.reset_session(sid);      // 新会话 = **空**上下文（Pi 语义）
                    write_ok(id, nlohmann::json{{"session_id", sid}, {"cancelled", false}});
                    return;
                }
                if (sid.empty()) {
                    write_err(id, "invalid_params",
                              "switch_session requires a non-empty 'session_id'");
                    return;
                }
                if (!session.load_from_disk(sid)) {
                    write_err(id, "session_not_found", "no restorable session: " + sid);
                    return;
                }
                write_ok(id, nlohmann::json{{"session_id", sid}, {"cancelled", false}});
            } catch (const std::exception& e) {
                write_err(id, method + "_failed", e.what());
            }
            return;
        }
        if (method == "cycle_model") {
            if (models.empty()) {
                write_err(id, "no_models", "model catalog is empty (provider exposes no models)");
                return;
            }
            std::size_t idx = 0;
            for (std::size_t i = 0; i < models.size(); ++i) {
                if (models[i].name == current_model) {
                    idx = i;
                    break;
                }
            }
            const RpcModel& next = models[(idx + 1) % models.size()];
            if (!session.set_model(next.name)) {
                write_err(id, "set_model_failed", "set_model rejected (no session manager?)");
                return;
            }
            current_model = next.name;
            write_ok(id, nlohmann::json{{"model", model_json(next)}});
            return;
        }
        if (method == "set_session_name") {
            const std::string name = params.value("name", std::string{});
            if (name.empty()) {
                write_err(id, "invalid_params", "set_session_name requires a non-empty 'name'");
                return;
            }
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            try {
                g_session_manager->rename_session(name);
            } catch (const std::exception& e) {
                write_err(id, "rename_failed", e.what());
                return;
            }
            write_ok(id, nlohmann::json{{"name", name}});
            return;
        }
        if (method == "get_session_stats") {
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            const auto nodes = g_session_manager->list_all_nodes();
            int user_messages = 0;
            int assistant_messages = 0;
            int tool_calls = 0;
            int tool_results = 0;
            long long tokens = 0;
            double cost = 0.0;
            for (const auto& node : nodes) {
                if (node.type == "usage") {
                    // usage entry 的形状：`{kind, provider?, model?, usage:{tokens, cost_usd}}`
                    const auto& meta = node.meta;
                    if (meta.is_object()) {
                        const auto& u =
                            (meta.contains("usage") && meta["usage"].is_object()) ? meta["usage"] : meta;
                        tokens += u.value("tokens", 0LL);
                        cost += u.value("cost_usd", 0.0);
                    }
                    continue;
                }
                if (node.type != "message") continue;
                const std::string role = node.content.value("role", std::string{});
                if (role == "user") {
                    ++user_messages;
                } else if (role == "assistant") {
                    ++assistant_messages;
                } else if (role == "tool") {
                    ++tool_results;
                }
                if (node.content.contains("tool_calls") && node.content["tool_calls"].is_array()) {
                    tool_calls += static_cast<int>(node.content["tool_calls"].size());
                }
            }
            write_ok(id, nlohmann::json{
                             {"sessionId", g_session_manager->current_session_id()},
                             {"sessionFile", session_file_path()},
                             {"userMessages", user_messages},
                             {"assistantMessages", assistant_messages},
                             {"toolCalls", tool_calls},
                             {"toolResults", tool_results},
                             {"totalMessages", static_cast<int>(nodes.size())},
                             {"tokens", nlohmann::json{{"total", tokens}}},
                             {"cost", cost},
                         });
            return;
        }
        if (method == "get_entries") {
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            const auto nodes = g_session_manager->list_all_nodes();
            const std::string since = params.value("since", std::string{});
            std::size_t start = 0;
            if (!since.empty()) {
                bool found = false;
                for (std::size_t i = 0; i < nodes.size(); ++i) {
                    if (nodes[i].id == since) {
                        start = i + 1;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    write_err(id, "invalid_params", "unknown 'since' entry id: " + since);
                    return;
                }
            }
            nlohmann::json entries = nlohmann::json::array();
            for (std::size_t i = start; i < nodes.size(); ++i) {
                const auto& node = nodes[i];
                nlohmann::json entry{{"type", node.type},
                                      {"id", node.id},
                                      {"parentId", node.parent_id},
                                      {"branchId", node.branch_id},
                                      {"message", node.content}};
                if (!node.meta.is_null()) entry["meta"] = node.meta;
                entries.push_back(std::move(entry));
            }
            write_ok(id, nlohmann::json{{"entries", entries},
                                        {"leafId", g_session_manager->last_entry_id()}});
            return;
        }
        if (method == "get_fork_messages") {
            if (g_session_manager == nullptr) {
                write_err(id, "no_session_manager", "SessionManager not injected");
                return;
            }
            const auto nodes = g_session_manager->list_all_nodes();
            std::unordered_map<std::string, agenticdsl::SessionNode> by_id;
            by_id.reserve(nodes.size());
            for (const auto& node : nodes) by_id.emplace(node.id, node);
            // 从当前分支的叶往根回溯 ⇒ 列出**可分叉**的用户消息（Pi 语义）
            std::string node_id =
                g_session_manager->get_branch_leaf(g_session_manager->current_branch());
            std::vector<nlohmann::json> messages;
            while (!node_id.empty()) {
                const auto it = by_id.find(node_id);
                if (it == by_id.end()) break;
                const auto& node = it->second;
                if (node.type == "message" &&
                    node.content.value("role", std::string{}) == "user") {
                    messages.push_back(nlohmann::json{
                        {"entryId", node.id},
                        {"text", node.content.value("content", std::string{})}});
                }
                node_id = node.parent_id;
            }
            std::reverse(messages.begin(), messages.end());   // 最早在前
            write_ok(id, nlohmann::json{{"messages", messages}});
            return;
        }
        if (method == "get_last_assistant_text") {
            // 排队命令 ⇒ 与 prompt 串行 ⇒ 读 `history()` 安全（带外命令不敢读，见 get_state）
            const auto hist = session.history();
            std::string text;
            for (const auto& message : hist) {
                if (message.value("role", std::string{}) != "assistant") continue;
                const std::string candidate = message.value("content", std::string{});
                if (candidate.empty()) continue;
                text = candidate;
            }
            write_ok(id, nlohmann::json{
                             {"text", text.empty() ? nlohmann::json(nullptr) : nlohmann::json(text)},
                         });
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
            try {
                handle_queued(cmd);
            } catch (const std::exception& e) {
                // worker 线程里未捕获的异常 ⇒ `std::terminate`（整个进程死）⇒ 必须兜住，
                // 把它变成一条**可诊断**的错误响应（与 V5 的 `execute_one_call_guarded` 同纪律）。
                write_err(cmd.id, "command_failed", e.what());
            } catch (...) {
                write_err(cmd.id, "command_failed", "unknown exception in RPC command handler");
            }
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
                       std::function<bool()> stop_requested, std::vector<RpcModel> models,
                       std::string initial_model)
    : impl_(std::make_unique<Impl>(session, std::move(bus), out, std::move(stop_requested),
                                   std::move(models), std::move(initial_model))) {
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
    // 读线程同样兜住异常（未捕获 ⇒ 进程死）⇒ 转成错误响应。
    try {
        impl_->handle_out_of_band(id, method, params);
    } catch (const std::exception& e) {
        impl_->write_err(id, "command_failed", e.what());
    } catch (...) {
        impl_->write_err(id, "command_failed", "unknown exception in RPC command handler");
    }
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
