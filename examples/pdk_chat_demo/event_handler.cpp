// event_handler.cpp - 事件订阅实现
// 关联: event_handler.h

#include "event_handler.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

#include <agenticdsl/contract/bus_event.h>
#include <agenticdsl/contract/iinteraction_bus.h>
#include <core/types/tool_result.h>

namespace pdk_chat_demo {

class EventHandler::Impl {
public:
    std::shared_ptr<agenticdsl::IInteractionBus> bus;
    std::ostream* out;

    // Bus subscription handles（用于 unsubscribe）
    std::vector<size_t> sub_ids;

    // `tool.execution.update` 的「流式中」标记：key = tool_call_id（无则 tool）。
    // 用于在 end 到达时补一个换行，避免增量输出与后续事件粘在同一行。
    std::set<std::string> streaming_tools;

    Impl(std::shared_ptr<agenticdsl::IInteractionBus> b, std::ostream* o)
        : bus(std::move(b)), out(o) {}

    std::string now_str() {
        auto t = std::chrono::system_clock::now();
        auto tt = std::chrono::system_clock::to_time_t(t);
        std::tm tm;
#ifdef _WIN32
        localtime_s(&tm, &tt);
#else
        localtime_r(&tt, &tm);
#endif
        std::ostringstream oss;
        oss << std::put_time(&tm, "%H:%M:%S");
        return oss.str();
    }

    void print_event(const std::string& topic, const nlohmann::json& payload) {
        if (!out) return;

        // 工具执行中的增量：**逐块原样写出**（不加每块的时间戳前缀，否则滚动输出被打碎）。
        // 首块（seq==0）先补一行头；`tool.execution.end` 到达时再补换行（见下）。
        if (topic == "tool.execution.update") {
            const std::string key = payload.contains("tool_call_id")
                                        ? payload.value("tool_call_id", std::string{})
                                        : payload.value("tool", std::string{"?"});
            if (payload.value("seq", -1) == 0) {
                streaming_tools.insert(key);
                (*out) << "[" << now_str() << "] tool.execution.update: "
                       << payload.value("tool", "?") << ": ";
            }
            (*out) << payload.value("chunk", std::string{});
            (*out).flush();
            return;
        }

        std::string summary;
        if (topic == "user.input") {
            summary = payload.value("input", "");
            // 截断过长的输入
            if (summary.size() > 80) summary = summary.substr(0, 77) + "...";
        } else if (topic == "harness.turn.start") {
            summary = "turn=" + std::to_string(payload.value("turn", 0)) +
                      ", step=" + std::to_string(payload.value("step", 0));
        } else if (topic == "llm.request") {
            summary = "model=" + payload.value("model", "?");
        } else if (topic == "llm.response") {
            const auto tokens = payload.value("tokens", 0);
            const auto duration = payload.value("duration_ms", 0);
            const bool ok = payload.value("ok", true);
            summary = "tokens=" + std::to_string(tokens) +
                      ", completion=" + std::to_string(payload.value("completion_tokens", 0)) +
                      ", duration=" + std::to_string(duration) + "ms" +
                      ", ok=" + std::string(ok ? "true" : "false");
            if (!ok && payload.contains("error_message")) {
                summary += ", err=" + payload.value("error_message", std::string{});
            }
        } else if (topic == "harness.turn.decision") {
            summary = payload.value("decision", "?");
            if (payload.contains("tool")) {
                summary += " (tool=" + payload.value("tool", std::string{"?"}) + ")";
            }
        } else if (topic == "tool.execution.start") {
            // payload 字段是 "tool"（见 tool_call_executor.h 的 emit_tool_event）；
            // 旧代码读 "name" ⇒ 真实验收日志里永远是 "?"，把排查成本抬得很高。
            summary = payload.value("tool", "?");
        } else if (topic == "tool.execution.end") {
            const std::string key = payload.contains("tool_call_id")
                                        ? payload.value("tool_call_id", std::string{})
                                        : payload.value("tool", std::string{"?"});
            if (streaming_tools.erase(key) > 0) (*out) << std::endl;  // 增量输出收尾换行
            summary = "ok=" + std::string(payload.value("ok", false) ? "true" : "false") +
                      ", duration=" + std::to_string(payload.value("duration_ms", 0)) + "ms";
        } else if (topic == "harness.run.done") {
            summary = "turns=" + std::to_string(payload.value("turns", 0)) +
                      ", tool_calls=" + std::to_string(payload.value("tool_calls", 0)) +
                      ", stop=" + payload.value("stop_reason", std::string{"?"});
        } else if (topic == "harness.run.error") {
            summary = payload.value("error_code", std::string{"?"}) + " — " +
                      payload.value("message", std::string{"?"});
        } else if (topic == "session.persisted") {
            summary = "ok=" + std::string(payload.value("ok", false) ? "true" : "false");
        } else if (topic == "budget.checked") {
            summary = "remaining=$" + std::to_string(payload.value("remaining_usd", 0.0));
        } else if (topic == "session.persist_request") {
            return;
        }
        std::string trace_suffix;
        if (payload.contains("trace_id")) {
            trace_suffix = " [trace=" + payload.value("trace_id", std::string{}) + "]";
        }
        (*out) << "[" << now_str() << "] " << topic << ": " << summary << trace_suffix << std::endl;
    }
};

EventHandler::EventHandler(
    std::shared_ptr<agenticdsl::IInteractionBus> bus,
    std::ostream* out
) : impl_(std::make_unique<Impl>(std::move(bus), out)) {
    auto topics = {
        "user.input",
        "harness.turn.start",
        "harness.turn.end",
        "llm.request",
        "llm.response",
        "harness.turn.decision",
        "tool.execution.start",
        "tool.execution.end",
        "tool.execution.update",
        "harness.run.done",
        "harness.run.error",
        "session.persisted",
        "budget.checked"
    };

    for (const auto& topic : topics) {
        auto id = impl_->bus->subscribe(topic, [this, topic](const agenticdsl::BusEvent& event) {
            nlohmann::json merged = event.payload.data;
            if (event.payload.meta.is_object()) {
                for (auto it = event.payload.meta.begin(); it != event.payload.meta.end(); ++it) {
                    if (!merged.contains(it.key())) merged[it.key()] = it.value();
                }
            }
            impl_->print_event(topic, merged);
        });
        impl_->sub_ids.push_back(id);
    }
}

EventHandler::~EventHandler() {
    for (auto id : impl_->sub_ids) {
        impl_->bus->unsubscribe(id);
    }
}

void EventHandler::enable_otel_export(const std::string& endpoint) {
    // Phase 2: 实现 ADR-0063 OpenTelemetryExporter
    (void)endpoint;
}

}  // namespace pdk_chat_demo