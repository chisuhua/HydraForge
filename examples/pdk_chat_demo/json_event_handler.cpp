// json_event_handler.cpp - Pi #66：严格 JSONL 事件流实现
#include "json_event_handler.h"

#include <chrono>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/utils/credential_scan.h"   // Pi 4.3 / #64: 协议输出前凭证告警

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/iinteraction_bus.h>

namespace pdk_chat_demo {

class JsonEventHandler::Impl {
public:
    std::shared_ptr<agenticdsl::IInteractionBus> bus;
    std::ostream* out;
    std::vector<size_t> sub_ids;
    std::uint64_t seq = 0;
    /// Pi 4.3 / #64：协议行写出去就等于「会话可能被分享」⇒ 写前扫一遍，只告警不改内容。
    /// 去重按 (种类, 位置) —— 位置恒为 "--mode json"，故每种只报一次。
    agenticdsl::credential::WarningSink warn_sink;

    Impl(std::shared_ptr<agenticdsl::IInteractionBus> b, std::ostream* o, std::ostream* w)
        : bus(std::move(b)), out(o) {
        // 默认构造已指向 std::cerr；这里按注入值覆盖（nullptr ⇒ 静音）
        warn_sink.set_stream(w);
    }

    void write(nlohmann::json line) {
        if (!out) return;
        line["seq"] = seq++;
        line["ts_ms"] = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        // `dump()` 保证行内无裸换行（字符串已转义）⇒ 严格 JSONL
        const std::string serialized = line.dump();
        // Pi 4.3 / #64：扫**即将写出的字节**（与落盘形态一致）；只告警，不改协议行。
        warn_sink.observe(agenticdsl::credential::scan(serialized), "--mode json");
        (*out) << serialized << '\n';
        out->flush();
    }

    void on_event(const std::string& topic, const nlohmann::json& payload) {
        if (topic == "conversation.user_message") {
            // 用户消息（**模板展开后**的文本，Pi #12）—— 消费方看到的就是模型看到的
            write({{"type", "message"},
                   {"role", "user"},
                   {"text", payload.value("content", std::string{})}});
        } else if (topic == "conversation.assistant_message") {
            // delta-only：只带本轮新增文本，从不重发历史
            write({{"type", "message_update"},
                   {"role", "assistant"},
                   {"delta", payload.value("content", std::string{})}});
        } else if (topic == "tool.execution.start") {
            write({{"type", "tool_execution_start"},
                   {"tool", payload.value("tool", std::string{"?"})}});
        } else if (topic == "tool.execution.end") {
            write({{"type", "tool_execution_end"},
                   {"tool", payload.value("tool", std::string{"?"})},
                   {"ok", payload.value("ok", false)},
                   {"duration_ms", payload.value("duration_ms", 0)}});
        } else if (topic == "harness.turn.start") {
            write({{"type", "turn_start"},
                   {"turn", payload.value("turn", 0)},
                   {"step", payload.value("step", 0)}});
        } else if (topic == "harness.turn.decision") {
            write({{"type", "turn_decision"},
                   {"decision", payload.value("decision", std::string{"?"})},
                   {"tool", payload.value("tool", std::string{})}});
        } else if (topic == "harness.turn.end") {
            write({{"type", "turn_end"}});
        } else if (topic == "harness.run.done") {
            write({{"type", "run_end"},
                   {"turns", payload.value("turns", 0)},
                   {"tool_calls", payload.value("tool_calls", 0)},
                   {"stop_reason", payload.value("stop_reason", std::string{"?"})}});
        } else if (topic == "harness.run.error") {
            write({{"type", "error"},
                   {"code", payload.value("error_code", std::string{"Unknown"})},
                   {"message", payload.value("message", std::string{})}});
        } else if (topic == "session.persisted") {
            write({{"type", "session_persisted"},
                   {"ok", payload.value("ok", false)}});
        }
    }
};

JsonEventHandler::JsonEventHandler(std::shared_ptr<agenticdsl::IInteractionBus> bus,
                                   std::ostream* out, std::ostream* warn)
    : impl_(std::make_unique<Impl>(std::move(bus), out, warn)) {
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
        auto id = impl_->bus->subscribe(
            topic, [this, topic](const agenticdsl::BusEvent& event) {
                nlohmann::json merged = event.payload.data;
                if (event.payload.meta.is_object()) {
                    for (auto it = event.payload.meta.begin();
                         it != event.payload.meta.end(); ++it) {
                        if (!merged.contains(it.key())) merged[it.key()] = it.value();
                    }
                }
                impl_->on_event(topic, merged);
            });
        impl_->sub_ids.push_back(id);
    }
}

JsonEventHandler::~JsonEventHandler() {
    for (auto id : impl_->sub_ids) {
        impl_->bus->unsubscribe(id);
    }
}

void JsonEventHandler::emit_session_header(const std::string& session_id,
                                           const std::string& provider,
                                           const std::string& model,
                                           const std::string& cwd) {
    impl_->write({{"type", "session"},
                  {"session_id", session_id},
                  {"provider", provider},
                  {"model", model},
                  {"cwd", cwd},
                  {"protocol", 1}});
}

void JsonEventHandler::emit_input(const std::string& text) {
    impl_->write({{"type", "input"}, {"text", text}});
}

void JsonEventHandler::emit_result(bool ok, const std::string& text, int steps,
                                   int tokens, double cost_usd,
                                   const std::string& error) {
    nlohmann::json line = {{"type", "result"},
                           {"ok", ok},
                           {"text", text},
                           {"steps", steps},
                           {"tokens", tokens},
                           {"cost_usd", cost_usd}};
    if (!error.empty()) line["error"] = error;
    impl_->write(std::move(line));
}

void JsonEventHandler::emit_shutdown(const std::string& reason, int exit_code) {
    impl_->write({{"type", "shutdown"}, {"reason", reason}, {"exit_code", exit_code}});
}

}  // namespace pdk_chat_demo
