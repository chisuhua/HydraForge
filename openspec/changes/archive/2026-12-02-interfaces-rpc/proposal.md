# Proposal — Phase 3.1 后半（interfaces-rpc）：`--mode rpc` 命令面 + id 关联

## Why

基线 §I 的 6 条里 **#67 / #68 仍是 ❌**（3.1 前半只交付了 `interactive` / `print` / `json`）：

| 缺口 | 现状（开工前） | 后果 |
|------|----------------|------|
| **#67 RPC 命令面**（Pi 33 命令） | 无 RPC；`--mode` 只认 `interactive\|print\|json`（`cli_args_parser.cpp:14-16`） | IDE / 其它语言无法驱动 agent；长跑任务无法**中途**取消或插话 |
| **#68 命令-响应 id 关联** | — | 即使有命令面，也没有「哪条响应属于哪条请求」的机制 |
| steering / follow-up 的**生产注入入口** | 只有 `ChatSession::try_push_steering_for_test()`（头注释写「production code uses input thread」） | RPC 的 stdin 命令通道是**正当的生产输入源**，却只能借 `_for_test` API |

D5（接口优先级：先 JSON 后 RPC）已于 2026-12-01 由作者批准（`archive/2026-12-01-interfaces-json/`）
⇒ 本 change 是 D5 的**后半**，不需要新 ADR。

## What Changes

1. **`--mode rpc`**（#67）：stdin 逐行 JSON 请求 → stdout JSONL 响应/事件；
   **12 个命令**：`prompt` / `steer` / `follow_up` / `abort` / `get_state` / `get_messages` /
   `compact` / `set_model` / `get_tree` / `fork` / `clone` / `shutdown`。
2. **`id` 原样回显**（#68）：响应 `{"id", "ok", "result"| "error"{code,message}}`；
   事件行**没有 `id`**（只有 `type:"event"`）⇒ 消费方可判别响应 vs 事件。
3. **带外 / 排队并发模型**：`abort` / `shutdown` / `get_state` / `steer` / `follow_up` 由读命令的
   线程**立即**处理；其余命令由**单个 worker 线程串行**执行（`ChatSession` 不可重入）。
4. **新增公开 API** `ChatSession::push_steering()` / `push_follow_up()`（additive）：
   与 `try_push_*_for_test` **同一实现**（同一把锁、同一套容量与唤醒语义），只是不再借 test 名字。
5. **有序关闭**：`shutdown` 命令 / EOF / 外部信号三种停止来源在收尾行里**可判别**
   （`reason = "command" | "eof" | "signal"`）。

## Out of Scope

- **剩余 21 个 RPC 命令**：Pi 有 33 个，本批落 12 个（提案 `coding-agent-interfaces` 的「最小命令集」）
  ⇒ **#67 记 🟡（部分），不记 ✅**。补齐 33 个属后续 change。
- **真·增量 `message_update`**：harness 的 `ITurnProvider::generate` 仍是同步契约；
  2.3 的 provider 层流式至今**零生产调用方**（沿用前半的诚实边界）。
- **RPC 鉴权 / 多会话**：单进程单会话，无鉴权（stdin 是本进程私有通道）。
- **3.2 扩展事件面**（#36 / #52–#58）：需 D3 签批。

## 验收标准

- [ ] `--mode rpc` 被 CLI 接受；非法值仍被拒且错误文案列出 `interactive|print|json|rpc`。
- [ ] 每条响应的 `id` 与请求**逐字相同**；非法 JSON / 缺 `method` / 缺必填参数 ⇒ `ok:false` +
      可读 `error.code`，且**不抛异常**。
- [ ] **并发两个请求不串话**：`prompt` 在途时 `get_state` 能被回答，且 `get_state` 的响应行
      **排在** `prompt` 的响应行**之前**（全串行实现会得到相反顺序 ⇒ 判据有区分度）。
- [ ] `abort` 在 `prompt` 在途时生效且响应先于该 prompt 的结果。
- [ ] `steer` / `follow_up` 落到对应队列（`queue_size()` 可观测）。
- [ ] `shutdown` 后循环停止：后续命令**不被执行**；收尾行 `reason` 正确。
- [x] 新增并发代码 TSan **0 warning**。（`build-tsan` 树 `test_pdk_chat_demo_rpc_mode`：8 例 / 43 assertions PASS，0 条 ThreadSanitizer 告警）
- [ ] 回归：`ctest -LE must_realllm`（core + examples）不降。

## 关联

- 提案：`.rddf/improvements/coding-agent-interfaces.md`（第 3 项）
- roadmap：`.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五 3.1
- 前置：`archive/2026-12-01-interfaces-json/`（D5 签批 + json 模式基线）
- 条目映射：`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.8
