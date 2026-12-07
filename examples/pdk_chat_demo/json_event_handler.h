// json_event_handler.h - Pi #66：严格 JSONL 事件流（`--mode json` 的协议输出）
//
// 与 `EventHandler`（人类可读的 `[HH:MM:SS] topic: summary`）互补：两者订阅同一份 bus 事件，
// 但本类只写**协议**，一行一个 JSON 对象，stdout 不放任何诊断。
//
// 协议约定（详见 openspec/changes/archive/2026-12-01-interfaces-json/specs/interfaces-json/spec.md）：
//   - 严格 JSONL：按 LF 切分，一行一个对象，行内不含裸换行（JSON 字符串已转义）；
//   - 每条都带 `seq`（单调递增）与 `ts_ms`（epoch 毫秒）；
//   - assistant 文本只以 `message_update` 的 `delta` 出现 —— **只带增量，从不重发全文**，
//     消费方按累加语义处理即可（非流式 provider 下一条 `message_update` = 该轮全部文本）。
#pragma once

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>

namespace agenticdsl {
class IInteractionBus;
}

namespace pdk_chat_demo {

class JsonEventHandler {
public:
    /// @param bus 事件总线（订阅 `conversation.*` / `tool.execution.*` / `harness.*`）
    /// @param out 协议输出流（`--mode json` 下是原始 stdout；每条写完即 flush）
    /// @param warn 凭证告警流（Pi 4.3 / #64）。**必须与 `out` 分离** ——
    ///             `--mode json` 的 stdout 是严格 JSONL 协议面，任何诊断混进去都会破坏消费方解析。
    ///             传 `nullptr` 可静音（扫描照做）。
    explicit JsonEventHandler(std::shared_ptr<agenticdsl::IInteractionBus> bus,
                              std::ostream* out = &std::cout,
                              std::ostream* warn = &std::cerr);

    ~JsonEventHandler();

    JsonEventHandler(const JsonEventHandler&) = delete;
    JsonEventHandler& operator=(const JsonEventHandler&) = delete;

    /// 会话头（必须是**第一行**）。返回写入的 `seq`。
    void emit_session_header(const std::string& session_id, const std::string& provider,
                             const std::string& model, const std::string& cwd);

    /// 输入回显（`--mode json` 由宿主在读入一行后调用）。
    void emit_input(const std::string& text);

    /// 一轮结束的机器可读结果（来自 `ChatResult`，不依赖事件是否完整）。
    void emit_result(bool ok, const std::string& text, int steps, int tokens,
                     double cost_usd, const std::string& error);

    /// 退出（EOF / 信号 / 显式 shutdown）。
    void emit_shutdown(const std::string& reason, int exit_code);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pdk_chat_demo
