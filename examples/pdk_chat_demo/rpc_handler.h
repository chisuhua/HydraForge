// examples/pdk_chat_demo/rpc_handler.h
// Pi #67 / #68：RPC 命令面 + 命令-响应 id 关联（`--mode rpc`）
//
// 协议（严格 JSONL：按 LF 切分，一行一个对象）：
//
//   请求（stdin）：{"id": "<任意字符串>", "method": "<命令名>", "params": { ... }}
//   响应（stdout）：{"id": "<原样回显>", "ok": true,  "result": { ... }}
//                   {"id": "<原样回显>", "ok": false, "error": {"code": "...", "message": "..."}}
//   事件（stdout）：{"type": "event", "topic": "...", "data": { ... }, "seq": N, "ts_ms": T}
//
// 判别：**响应行必有 `id`**；事件行**没有 `id`**、只有 `type == "event"`。
// `id` 由消费方给定（Pi 的做法），本实现**原样回显**（#68）⇒ 并发请求不串话。
//
// 并发模型（为什么这样分）：
//   - **带外（out-of-band）**：读命令的线程**立即**处理并立即回响应 ——
//     `abort` / `shutdown` / `get_state` / `steer` / `follow_up` / `clear_queue` /
//     `get_available_models` / `get_commands`。
//     这几个必须能在一次长跑的 `prompt` **进行中**生效（否则没法取消/插话）。
//     它们只碰**自带锁**的会话面（取消、steering/follow-up 队列）或**只读快照**。
//   - **排队（queued）**：交给**单个 worker 线程**串行执行 ——
//     `prompt` / `get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` /
//     `new_session` / `switch_session` / `cycle_model` / `set_session_name` /
//     `get_session_stats` / `get_entries` / `get_fork_messages` / `get_last_assistant_text`。
//     这些会读写会话状态（`messages` / 分支树 / 模型名），必须**串行**（ChatSession 不是可重入的）。
//
// ⇒ 因此「两个并发请求」是真实存在的：`{"id":"1","method":"prompt"}` 还在跑时，
// `{"id":"2","method":"get_state"}` 会**立刻**回响应（id=2），与 id=1 的响应互不串扰。
//
// 命令面清单（33 条 Pi RPC 命令 + 逐条 N/A 理由）见
// `docs/research/2026-12-03-pi-rpc-command-inventory.md`。
//
// stdout 只放协议（诊断走 stderr），与 `--mode json` 的纪律一致（Pi #65/#66）。
#pragma once

#include <agenticdsl/contract/iinteraction_bus.h>
#include <agenticdsl/pdk/chat_session.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <istream>
#include <iostream>
#include <memory>
#include <mutex>
#include <ostream>
#include <queue>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

namespace pdk_chat_demo {

/// 模型目录条目（Pi 的 Model object 的**本仓子集**）。
///
/// 为什么是**快照**而不是 provider 指针：RPC 模式不持有 `ILLMProvider`
/// （`ITurnProvider` 只有 `generate` 一个虚函数，没有 `available_models()`）⇒
/// 由**装配期**从 provider 的 `available_models()` 快照过来（见 `main.cpp`）。
struct RpcModel {
  std::string name;             ///< 模型标识（= `LLMParams::model`）
  std::string provider;         ///< 提供方（mock / openai / …）
  std::int64_t context_window = 0;   ///< 上下文窗口（tokens）
  std::vector<std::string> capabilities;  ///< 能力标签（Pi 的 Model object 无此字段）
};

class RpcHandler {
 public:
    /// @param session 会话（RPC 命令的执行对象）
    /// @param bus     事件总线（RPC 模式把 bus 事件转成 `type:"event"` 行）
    /// @param out     协议输出流（默认 stdout）
    /// @param stop_requested 外部停止信号（信号处理 / shutdown 标志）；返回 true ⇒ 读循环退出
    /// @param models  模型目录快照（`get_available_models` / `cycle_model` 用；空 ⇒ 这两条命令
    ///                回空目录 / 明确错误）
    /// @param initial_model 当前模型名（`cycle_model` 的起点）
    RpcHandler(hydraforge::pdk::ChatSession& session,
               std::shared_ptr<agenticdsl::IInteractionBus> bus,
               std::ostream* out = &std::cout,
               std::function<bool()> stop_requested = {},
               std::vector<RpcModel> models = {},
               std::string initial_model = {});

    ~RpcHandler();

    RpcHandler(const RpcHandler&) = delete;
    RpcHandler& operator=(const RpcHandler&) = delete;

    /// 处理**一行**请求。
    /// - 带外命令立即回响应；
    /// - 排队命令入队（由 worker 串行执行）。
    /// 非法 JSON / 缺 method ⇒ 回一条 `ok:false` 的错误响应（**不抛**）。
    void submit_line(const std::string& line);

    /// 等待排队命令全部处理完（测试用；`run()` 退出前也会调）。
    void drain();

    /// 运行 RPC 循环：逐行读 `in`，直到 EOF / `shutdown` 命令 / 外部停止信号。
    /// @return 进程退出码（0 正常 / 1 有命令失败）
    int run(std::istream& in);

    /// 请求停止（读循环会在下一次检查点退出；在途 prompt 会被 abort）。
    void request_stop();

 private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace pdk_chat_demo
