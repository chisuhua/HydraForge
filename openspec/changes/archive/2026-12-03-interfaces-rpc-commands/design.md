# 设计 — RPC 命令面补齐（#67）

> 决策依据：Pi `rpc-commands.md`（33 条命令本体）+ 本仓既有并发模型判据
> （`coding-agent-interfaces` 3.1b 段）+ ADR-0090（turn 循环归属）。
> 本设计**不反转**任何既有决策。

## D1 — 第一交付物是清单，不是代码

baseline #67 只有「33 命令，id 关联」六个字 ⇒ 没有清单就没有「补齐」这个动作的边界。
handoff 明确要求：**先产出「清单 + 显式 N/A 集（逐条理由）」，据清单重估工时再动手**。

清单本体：`docs/research/2026-12-03-pi-rpc-command-inventory.md`（从 Pi 文档逐条抄录）。
**N/A 的判据**：不是「没时间做」，而是「本仓**没有对应的数据模型 / 机制 / 落点**」；
要支持 = 新增能力或新协议决策 ⇒ 另立提案 / ADR，不在命令面补齐里夹带。

**清单 ⇒ 目标集**：33 − 已落地 11 − 显式 N/A 11 = **本批实现 11**。

## D2 — 线格式不追 Pi，语义追 Pi

Pi 用 `{"type":"<cmd>"}` + `{"type":"response","command":...,"success":...,"data":...}`；
本仓用 `{"id","method","params"}` + `{"id","ok","result"}`。本仓的 `id` 原样回显（#68）是
**独立贡献**（并发请求不串话），改线格式会破坏它 ⇒ **保持本仓形状**，只对齐**语义**。

参数名的差异（`message` vs `params.text`、`sessionPath` vs `session_id`、`entryId` vs `node_id`）
逐条登记在清单文档 §三 ⇒ 不假装等价。

## D3 — 两处 additive 的 ChatSession API

| 需求 | 既有 API 的不足 | 新增（additive） |
|------|----------------|------------------|
| `clear_queue` 要**返回被清的文本**（客户端放回编辑框） | `try_clear_queue(kind)` 只回**计数** | `drain_queue(kind)` → `std::vector<std::string>`（计数不变量与 `try_clear_queue` 一致：`pending_input_count_` 同步扣减） |
| `new_session` 要切到**空**会话 | `load_from_disk(id)` 要求目标**已有内容**（空 JSONL ⇒ 恢复失败 ⇒ 上下文原样保留） | `reset_session(id)`：无条件清空内存上下文 + 切 transcript 落点 |

既有调用点零修改（两个方法都是新增）。

## D4 — 模型目录：装配期快照，不持 provider

`ITurnProvider`（`include/agenticdsl/contract/illm_turn.h`）只有 `generate` 一个虚函数 ⇒
RPC 侧**拿不到** `available_models()`。而 `ILLMProvider::available_models()` 是纯虚、
每个 provider 都实现了 ⇒ **装配期**（`main.cpp` 持有 `engine->get_llm_provider()`）取一次快照，
经 `RpcHandler` 的**末尾带默认值**参数传入 ⇒ 既有调用点零修改、RPC 侧不持 provider 指针。

快照的元素是 `RpcModel`（demo 自己的小结构：name / provider / context_window / capabilities），
不把 `ILLMProvider::ModelInfo`（src/common 内部头）漏进 demo 的公开头。

`cycle_model` 的起点 = 装配时传入的 `initial_model`（+ `set_model` 后更新）⇒ 目录只有一个模型时
循环到自己（Pi 的语义：只有一个模型时返回 null data；本仓返回当前模型 ⇒ 差异登记在清单 §三）。

## D5 — 并发模型：按既有判据，不逐条重争

判据（`coding-agent-interfaces` 3.1b 段）：**改的是不是自带锁的独立面**
—— `steering_mutex_` / `follow_up_mutex_` / `cancellation_mutex_` / handler 原子量 ⇒ **带外**；
无锁的 `Impl::messages` / 分支树 ⇒ **排队**。

本批归类：

- **带外**（读线程立即回响应，长跑中的 prompt 期间也生效）：`clear_queue`（队列自带锁）、
  `get_available_models`（只读快照）、`get_commands`（只读 registry）。
- **排队**（单 worker 串行）：`new_session` / `switch_session` / `cycle_model` /
  `set_session_name` / `get_session_stats` / `get_entries` / `get_fork_messages` /
  `get_last_assistant_text`（都读写会话状态）。

**可观测性**：`get_state` **刻意不读** `history()`（prompt 执行中会被改 ⇒ 读它就是 data race）
⇒ Pi 的 `messageCount` **键缺席**（不伪造默认值）；本批补的 Pi 同名键只有
`model` / `isStreaming` / `pendingMessageCount` / `sessionFile`。

## D6 — 异常兜底（worker / 读线程）

worker 线程里任何未捕获异常 ⇒ `std::terminate`（**整个进程死**，不只是这条命令失败）。
本批在两处入口（`handle_queued` / `handle_out_of_band`）统一兜住 ⇒ 转成
`ok:false` + `error.code="command_failed"` 的**可诊断**响应。

（与 V5 的 `execute_one_call_guarded` 同纪律：**并行/后台路径上不允许异常逃逸**。）

## D7 — 表驱动测试（不是 11 个复制粘贴的 TEST_CASE）

一张 `{method, params, expect_ok, expect_key, expect_error_code, out_of_band}` 表 + 一个循环：

- 每条命令断言：`id` 回显、`ok`、result 里有预期键（失败时错误码正确）；
- **带外命令额外断言**：`submit_line` 之后**不 drain** 就能看到响应 ⇒ 归类可判
  （排队命令做不到这一点 —— 它必须等 worker）。
- 另有 8 个**定向**用例覆盖需要准备状态的命令（队列文本、环形 cycle、上下文清空、
  `since` 游标、统计、最后一条 assistant 文本、命令列表）。

## D8 — 诚实边界

| 边界 | 事实 | 处置 |
|---|---|---|
| `get_state.messageCount` | 读 `history()` 在 prompt 执行中是 data race | **键缺席**（不伪造） |
| `compact` / `get_tree` 的返回形状 | 本仓返回条数 / TUI 文本，Pi 返回结构化对象 | 保持本仓形状，差异登记在清单 §三 |
| `get_commands` 只列 slash 命令 | 本仓无 Pi 的 prompt 模板 / skill 会话级注册面 | 只列 `source:"extension"`，**不伪造**另两类 |
| 11 条显式 N/A | 见清单 §二（逐条理由 + 代码位置） | 不在本批夹带；#67 评分由 roadmap / 作者裁决 |
