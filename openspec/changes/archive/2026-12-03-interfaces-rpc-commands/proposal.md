# 提案 — Pi #67：补齐 RPC 命令面（33 命令清单 + 本批 11 条）

## Why

baseline #67「RPC 命令面（33 命令，id 关联）」此前只有六个字、**无清单**；本仓在 Phase 3.1
只落了 **12** 条命令 ⇒ #67 长期记 🟡，而 Phase 3 出口判据（O1 ≥ 53）**卡在这条**。

3.1b 的第一交付物本应是「清单 + 显式 N/A 集」，但 Pi 的 RPC 文档（`rpc-commands.md`）在本仓
**不存在** ⇒ 任何「逐条核 `get_commands` 接口」的写法都是未证实的猜测（handoff 已警告）。

## What Changes

1. **清单本体**（第一交付物）：`docs/research/2026-12-03-pi-rpc-command-inventory.md`
   —— 从 Pi 的 `rpc-commands.md` 逐条抄出 **33 条**命令（分 10 组），给出每条的
   **本仓落点 / 状态 / 理由**，并把「本仓没有对应数据模型或机制」的 **11 条**列为
   **显式 N/A**（逐条理由 + 可核对的代码位置）。
2. **本批实现 11 条命令**（清单 − 已落地 − N/A）：
   `clear_queue` / `new_session` / `cycle_model` / `get_available_models` /
   `switch_session` / `get_session_stats` / `get_fork_messages` / `get_entries` /
   `get_last_assistant_text` / `set_session_name` / `get_commands`。
3. **两处 ChatSession 的 additive API**（缺了就没法忠实实现）：
   - `drain_queue(QueueKind)` —— 清空队列并**返回被清的文本**（Pi `clear_queue` 的语义：
     客户端要拿回文本放回编辑框）；既有 `try_clear_queue`（只回计数）保留不动；
   - `reset_session(session_id)` —— 切到**空**的新会话（`load_from_disk` 要求目标会话
     已有内容，空会话会恢复失败 ⇒ 上下文原样保留）。
4. **模型目录快照**：RPC 模式不持有 `ILLMProvider`（`ITurnProvider` 只有 `generate`）⇒
   `get_available_models` / `cycle_model` 的目录由**装配期**从 `provider->available_models()`
   快照传入（`RpcHandler` 的新参数，既有调用点零修改）。
5. **并发模型不变**：带外（读线程立即回响应）/ 排队（单 worker 串行）两条路径按既有判据归类
   （「改的是不是自带锁的独立面」），**不逐条重争**。
6. **异常兜底**：worker 线程与读线程的未捕获异常此前会让 `std::terminate`（整个进程死）⇒
   统一转成可诊断的错误响应。

## Acceptance

- [x] **清单本体**：33 条命令逐条列出（Pi 文档逐条抄录），11 条显式 N/A 附**可核对的理由**。
- [x] **本批 11 条命令**全部实现：`id` 回显、参数校验有可读错误、响应带 `result`。
- [x] **表驱动测试**：一张 `{method, params, 期望}` 表 + 一个循环；带外命令额外断言
      「`submit_line` 后**立即**回响应」（排队命令做不到 ⇒ 归类可判）。
- [x] `clear_queue` 返回被清的文本；`cycle_model` 在目录里**环形**循环；
      `new_session` 清空上下文并换会话 id；`get_entries` 支持 `since` 游标且未知游标报错；
      `get_fork_messages` 列出当前分支的用户消息；`get_session_stats` 统计消息与用量；
      `get_last_assistant_text` 返回最后一条 assistant 文本；`set_session_name` 改名；
      `get_commands` 列出注册命令；`get_available_models` 返回目录快照。
- [x] **门禁**：core **301/301** + examples **40/40**；`build-tsan` 定向 2 个二进制 **0 warning**。
- [x] `openspec validate --strict` ⇒ valid。

## Capabilities

- agent-interfaces：RPC 命令面从 12/33 扩到 **22/33**（另 11 条显式 N/A，理由逐条可核）。
- 公开 API：`ChatSession` 增两个 **additive** 方法（`drain_queue` / `reset_session`）⇒ 既有调用点零修改。
- `RpcHandler` 构造增两个**末尾带默认值**的参数（模型目录 / 初始模型）⇒ 既有调用点零修改。

## Impact

- 受影响文件：`examples/pdk_chat_demo/rpc_handler.{h,cpp}`（11 条命令 + 模型目录 +
  异常兜底）、`examples/pdk_chat_demo/main.cpp`（装配期取目录快照）、
  `include/agenticdsl/pdk/chat_session.h` + `pdk/chat_session/src/chat_session.cpp`
  （`drain_queue` / `reset_session`）、
  `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_commands.cpp`（新增，表驱动）、
  `examples/pdk_chat_demo/tests/CMakeLists.txt`（注册）、
  `docs/research/2026-12-03-pi-rpc-command-inventory.md`（清单本体）。
- 关联：baseline #67（RPC 命令面）/ `.rddf/improvements/coding-agent-interfaces.md`（3.1b 段）。
- **评分口径**：#67 的 ✅/🟡 由 roadmap / 作者裁决（本 change 只登记「22/33 + 11 条显式 N/A」
  的事实，不自行改写 baseline 评分）。
