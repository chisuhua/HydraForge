# Coding Agent Phase 1 落地现状（as-built，2026-11-30）

> **定位**：Pi 对齐工程里，objective 写「目标」、roadmap 写「计划」、baseline 写「差距」，
> 三者之间缺的正是**「现在到底做到了什么」**这一层。本文件是该层的唯一权威。
> **口径**：代码状态截至 `6531536`（1.4b3 + 1.5 会话持久化统一）；每条结论都带 `path:line` 或测试路径证据。
> **复评依据**：baseline §三.1 的 Phase 1 换算表（16 条）——本次对这 16 条**逐条重新取证**
> （baseline 原文要求「每条在立项前必须重新取证」）。
> **不重复**：目标态见 `docs/architecture/2026-11-27-coding-agent-objective.md`；
> 排期见 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`；
> 70 条逐条证据见 `docs/research/2026-11-27-pi-capability-baseline.md`。

---

## 一、Phase 1 交付面（已落地）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **1.1** turn/run 循环 | harness turn 体（prompt → 组装 → provider → 工具 → 判断继续）；turn/run 边界；`agent_settled` 终态；`max_turns` 生效；事件族 `harness.*` 单点发射；`max_steps` 退役 | `pdk/chat_session/src/agent_harness.{h,cpp}`；`include/agenticdsl/contract/illm_turn.h`；`src/common/llm/turn_provider_adapter.{h,cpp}` | `test_agent_harness` |
| **1.2** 原生工具协议 | provider 承载 `messages`/`tools`/`tool_calls`（两个 adapter 的请求体 + 解析）；`role:"tool"` 回填；协议类型下沉 contract；`IToolRegistry::list_metadata()` 纯虚通路；声明集唯一入口；工具执行回路 | `src/common/llm/llm_types.h`、`cloud_adapter.cpp`、`http_adapter.cpp`；`include/agenticdsl/contract/llm_protocol.h`；`include/agenticdsl/tools/{tool_specs,tool_activity_set,tool_call_executor}.h` | `test_llm_tool_protocol`（14 cases / 130 assertions） |
| **1.3** 用量账本 | harness 逐 turn 累加 `tokens_used`/`cost_usd`（真实值，provider 无值时按字符估算并标 `estimated`）；`max_llm_calls` 计入 harness 直连调用 | `agent_harness.cpp:296-299`；`turn_provider_adapter.cpp`；`agent_harness.h:58` | `test_agent_harness` |
| **1.4a** 暴露度分层 | `ToolMetadata::exposure`（末尾追加）+ 声明集裁剪 + hidden 双闸口（harness 执行回路 + DSL act）+ 可见性计数 | `src/common/policy/execution_policy.h`；`include/agenticdsl/tools/tool_declarations.h`；`tool_call_executor.h` | `test_tool_exposure_tiering` |
| **1.4b1** deferred 按需激活 | 会话级激活集 `activated_`（不进 registry）；声明集**每轮重算**；`[available tools]` system 索引注入 | `agent_harness.cpp:269-272, 327-336` | `test_agent_harness` |
| **1.4b2** 发现闭环 | `tool_search`（harness 内建检索，**不进 registry**）+ `ToolExposurePolicy`（contract 层）+ `$HOME/.hydraforge/tools.json`（fail-fast）+ CLI `--tools/--no-tools` | `include/agenticdsl/contract/tool_exposure_policy.h`；`src/common/tools/tool_exposure_policy_file.{h,cpp}`；`agent_harness.cpp:78-136` | `test_tool_exposure_policy` + `test_agent_harness` |
| **1.4b3** `model_only` + 审批 | 4 档暴露度落地；`ToolApprovalGate` 缝（**未注入 ⇒ 默认拒绝**）；`PermissionDenied` 拒绝码；`tools_model_only` 计数 | `include/agenticdsl/contract/tool_approval.h`；`tool_call_executor.h`；`tool_declarations.h` | `test_tool_exposure_tiering` + `test_agent_harness` |
| **1.5** 会话持久化统一 | JSONL 单写者（`SessionManager` 是唯一写者；legacy JSON 快照不再产生、只作迁移来源）；JSONL 写入与内存消息**同源**；加载顺序 = JSONL → legacy 迁移 → JSONL | `src/core/session_manager.cpp`（`migrate_legacy_json` 支持 `history` 形态）；`pdk/chat_session/src/chat_session.cpp`（`persist_messages` / `restore_from_jsonl` / `load_from_disk` / `save_to_disk` / `list_sessions` / `cleanup_stale`） | `examples/pdk_chat_demo/tests/test_session_persistence.cpp`（+4 例：单写者 / JSONL 恢复 / legacy 迁移 / 两侧一致验收） |
| **1.6** 工具输出截断（#39） | 50KB / 2000 行先到者（可配）⇒ 截断回填文本 + 完整输出落盘（文件名净化 + `PathPolicy` 约束）+ `ToolResult.meta` 结构化记账 | `include/agenticdsl/tools/tool_output_truncation.h`；`tool_call_executor.h`；`pdk/chat_session/src/{agent_harness.h,chat_session.cpp}`（`dump_root = persist_dir`） | `tests/test_tool_output_truncation.cpp`（7 例 / 34 assertions） |
| **1.6b** 工具注解（#43） | `ToolMetadata` 末尾 4 个注解（readOnly/destructive/idempotent/openWorld）+ pdk fs/shell 7 个工具声明 + 审批门消费 + 审计 payload | `src/common/policy/execution_policy.h`；`pdk/{fs_tools,shell_tools}/src/pdk_entry.cpp`；`tool_call_executor.h`（`tool.execution.start` 的 `annotations`） | `tests/test_tool_annotations.cpp`（4 例 / 54 assertions） |
| **1.1 收尾**（#4/#5/#6） | `harness.turn.end` 载荷补 `text` + `tool_results`；steering 在 **turn 边界**注入（不再等下一次输入）；中止 / error / max_turns 时把未发送的排队消息**只读快照**回吐宿主 | `pdk/chat_session/src/agent_harness.{h,cpp}`；`chat_session.cpp`（队列接线）；`include/agenticdsl/pdk/chat_session.h`（`ChatResult::pending_messages`） | `test_agent_harness`（`[pi-4]`/`[pi-5]`/`[pi-6]`，4 例） |
| **1.2 收尾**（#37/#38） | `ToolResult` 末尾追加 `usage` / `details` / `chain_id`；工具调用链 ID（顶层 `<session>:<tool_call_id>`，嵌套继承）+ 嵌套用量向父级累加 | `src/core/types/tool_result.{h,cpp}`；`include/agenticdsl/tools/tool_chain.h`；`tool_call_executor.h`；`node_executor.cpp` | `tests/test_tool_result_chain.cpp`（4 例） |

---

## 二、Pi 条目兑现表（Phase 1 的 16 条，逐条复评）

图例同 baseline：✅ 具备 · 🟡 部分/骨架 · ❌ 缺失。

> ⚠️ **本表是 2026-12-01 前后的历史快照**，其中 #17 / #33 / #35 / #52 / #53 的 ✅ 已在
> 2026-12-04 的口径订正中改为 🟡（见 §三.2）——**本表不回写**，以免掩盖当时的判断依据。

| # | 机制 | 基线 | 现状 | 证据 | 差距说明 |
|---|------|------|------|------|----------|
| 1 | turn = 一次 assistant 响应 + 其派生的全部 tool call/result | ❌ | **✅** | `agent_harness.cpp:296-297`（turn = provider 响应次数）；`:338-381`（工具执行后派生下一轮） | — |
| 2 | run 可含多个 turn | ❌ | **✅** | `agent_harness.cpp:242-249`（`max_turns` 循环 + `stop_reason=max_turns`） | — |
| 3 | 独立「已静止」终态 | 🟡 | **✅** | `agent_harness.cpp:322`（`stop_reason="settled"`）+ `harness.run.done` 主题 | — |
| 4 | `turn_start/end` 事件，end 带 message + toolResults | 🟡 | **✅** | 事件单点归 harness；`harness.turn.end` 载荷 = `turn` + `decision` + `text`（本轮 assistant 文本）+ `tool_results`（`{tool, ok, tool_call_id}` 摘要，含 `tool_search`）；`examples/pdk_chat_demo/tests/test_agent_harness.cpp`（`[pi-4]`） | — （摘要不含完整结果，符合「事件不重复承载工具输出」） |
| 5 | steering / follow-up 双队列，语义分层 | 🟡 | **✅** | steering 在 harness 的 **turn 边界**注入：`agent_harness.cpp::set_steering_source`（取到即作为下一轮 user 消息，且「本轮已 respond」不 settle）+ `chat_session.cpp` 队列接线；follow-up **不**在 run 内注入（留给下一次 run） | `test_agent_harness` 的 `[pi-5]`（harness + ChatSession 两级） | — |
| 6 | 中止 run 且把排队消息回吐 | 🟡 | **✅** | 中止 / error / max_turns 三条非 settled 路径把剩余队列的**只读快照**写入 `HarnessRunResult::pending_messages` → `ChatResult::pending_messages`（`set_pending_snapshot`；队列**不消费** ⇒ ADR-0090 V5「不丢」）；demo 打印 `[queued, not sent]` | `test_agent_harness` 的 `[pi-6]`（harness 快照 / settled 不回报 / ChatSession 回吐且仍可 peek） | — |
| 18 | 「不进上下文但计统计」的 usage entry | ❌ | 🟡 | 账本真实值：`agent_harness.cpp:298-299`（tokens/cost 逐 turn 累加）+ `agent_harness.h:58`；entry 形态：`SessionManager::append_usage_entry()` + 投影跳过（ADR-0079 v1.3 D18 / INV-4） | ⚠️ **2026-12-02 事实订正**：本行原注「`session_manager` 零 usage 写入 ⇒ 只能进程内统计」**已过期** —— 写侧 API 早于本行存在，**生产写入方**于 2026-12-02 补齐（chat 每轮落一条 usage entry；守卫 `examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp`）。本行状态仍为 🟡：Phase 1 的 16 条里 #18 已移出到 2.2，其**完整 AC** 归 ADR-0079 v1.3 D18 的「各自 change」 |
| 32 | 注册集合 ≠ 声明集合；活动集可变 | 🟡 | **✅** | 声明集唯一入口 `tool_declarations.h::build_tool_declarations`；每轮重算 + 激活集 `agent_harness.cpp:269-272` | — |
| 33 | 暴露度分层（direct/model-only/deferred/hidden） | ❌ | **✅** | `execution_policy.h:81`（4 档枚举）；`tool_declarations.h`（分档记账）；`tool_call_executor.h:96-120`（审批 + hidden 闸口） | — |
| 34 | 参数 JSON Schema 校验 + 宽松强制转换 + 错误回模型 | 🟡 | **✅** | `src/common/tools/coordinator_backend.{h,cpp}`（`ToolCoordinator` 作为 chat 主路径执行后端，4 步 pipeline 生效）+ `IToolExecutionBackend` 接缝；`tests/test_coordinator_backend.cpp` 5 例 / 30 assertions | — |
| 35 | 工具生命周期 start/update/end，每条必有 end | 🟡 | **✅** | start/end 两条路径都有（执行回路 + Coordinator 的 `ExecutionEndGuard`），且**覆盖全部退出路径**（校验/审批/layer 拒绝、异常）；`update` 于 **2026-12-09** 落地（`tool.execution.update`：`ToolCoordinator` / 执行回路同源发射，payload `tool`/`chunk`/`seq` + `tool_call_id?`；`shell/exec` 是首个逐块生产者） | ⚠️ 原备注「`update` = 不适用」**已过期**：change `2026-12-09-tool-execution-update-streaming` 用 `ToolCallContext::stream_chunk`（R1，context 传参）造出了真实生产者；`update` **不进** session jsonl（ADR-0068 附录 A v2.2） |
| 37 | 结果结构 content blocks + details + isError + usage + nestedCalls | 🟡 | **✅** | `src/core/types/tool_result.h`（末尾追加 `usage{tokens_in,tokens_out}` + `details`；`isError` 由 `ok`+`error_code` 表达）+ `tool_call_executor.h`（从工具 JSON 的 `usage`/`details` 键提升）；`tests/test_tool_result_chain.cpp` | 不采用 Anthropic 式 content blocks（OpenAI/DeepSeek 的 tool 消息只接受字符串）；嵌套清单由 `details` + `chain_id` 承载 |
| 38 | 嵌套工具调用（链 ID、不写 transcript、usage 累加） | 🟡 | **✅** | `include/agenticdsl/tools/tool_chain.h`（thread-local `Scope`）+ `tool_call_executor.h`（顶层 `<session>:<tool_call_id>`，嵌套继承；用量经作用域析构向父帧合并）+ `node_executor.cpp:dispatch_to_tool`（链内继承父链）；`tests/test_tool_result_chain.cpp` | — |
| 39 | 输出截断契约（行/字节上限 + 落盘路径） | 🟡 | **✅** | `include/agenticdsl/tools/tool_output_truncation.h`（50KB / 2000 行先到者，可配 + 落盘受 `PathPolicy` 约束）+ `execute_tool_calls(..., output_limit)`；`tests/test_tool_output_truncation.cpp` 7 例 / 34 assertions | — |
| 40 | 工具搜索（发现未声明工具并激活） | ❌ | **✅** | `agent_harness.cpp:78-136`（`tool_search` + 关键词打分 1000/500/200/50）；`:289-293`（随声明集下发）；`:327-336`（按名激活） | — |
| 43 | 工具注解（readOnly/destructive/idempotent/openWorld） | 🟡 | **✅** | `execution_policy.h`（`ToolMetadata` 末尾 4 个注解）+ pdk fs/shell 7 个工具逐个声明 + `tool.execution.start` 审计 payload + 审批门消费；`tests/test_tool_annotations.cpp` 4 例 / 54 assertions | ⚠️ **不下发到模型**（OpenAI/DeepSeek 无该字段）—— MCP 路线的注解下发归 4.1 |

---

## 二.1、Phase 2.0（最小模型目录）落地（2026-12-01）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **2.0** 最小模型目录（#51） | `ModelDescriptor`（`context_window` / `max_output` / 输入模态 / 价格 / **取值来源**）+ 内置静态表 + `lookup_model`（provider 自述覆盖）+ 未收录 ⇒ 保守默认 + 告警 + `compaction_threshold_tokens`（含下限保护）；`ContextCompactor` 新增按模型 id 构造的路径（阈值随模型变化） | `include/agenticdsl/contract/model_catalog.h`（header-only，L3）；`src/common/llm/model_catalog_adapter.{h,cpp}`（`ModelInfo`→`ModelDescriptor`）；`src/core/context_compactor.{h,cpp}`；`src/common/llm/cloud_adapter.cpp`（`available_models` 的 4096 占位值改为查目录） | `tests/test_model_catalog.cpp`（13 例 / 50 assertions） |

**关键口径**：

- **取值优先级 = provider 自述 > 静态表 > 保守默认**（#51 的语义是「按实际物理模型」⇒ 谁在跑听谁的）。
  前提是 provider 自述可信 ⇒ 同批修掉了 `cloud_adapter` 的 4096 占位值（它原本会让 `qwen-plus`
  的窗口从 131072 被覆盖成 4096）。
- **保守默认窗口 = 16384**；预留 16384 时阈值退化为半窗（下限保护）——
  否则 `4096 - 16384 < 0` 会让 `should_compact()` **恒真**（每轮都压缩）。
- **`0.0` 价格 = 未知，不是免费**；`currency` 区分 CNY/USD（不做汇率换算）。
- 本批次**没有**把阈值接进 chat 主路径 —— 那是 2.2（压缩 v2）的检查点批次。

---

## 二.2、Phase 2.1（请求组装）落地（2026-12-01）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **2.1** 请求组装（#7/#8/#9/#10/#62） | system prompt **具名分段**（`preamble/tools/rules/docs/project_context/skills/cwd`，顺序固定、空段跳过）+ **按名 patch**（`nullopt` 不动 / 空串删除 / 有值替换）；**上下文文件发现**（工作目录 + 祖先链，每目录 `AGENTS.override.md → AGENTS.md → AGENTS.MD → CLAUDE.md` 取首个，外层→内层，上界 = 最近 `.git`）；`SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加；`docs/security.md` 落实 #62 | `pdk/chat_session/src/request_assembly.{h,cpp}`（组装器）；`include/agenticdsl/pdk/chat_session.h`（`load_context_files` / `context_work_dir`）；`pdk/chat_session/src/chat_session.cpp`（harness 路径接线）；`examples/pdk_chat_demo/{cli_args_parser.*,cli_options.h,main.cpp}`（`--no-context-files`）；`docs/security.md`（新建） | `tests/test_pdk_chat_session_request_assembly.cpp`（14 例 / 37 assertions）+ `test_cli_args_parser`（表 14 项 + 解析） |

**关键口径**：

- **库侧默认关、CLI 侧默认开**：`AgentConfig::load_context_files` 默认 `false`（嵌入方不该在不知情时读文件），
  `main.cpp` 显式设 `true`，`--no-context-files` 关闭 —— 与 `enable_input_thread` 同模式（AGENTS.md 模式 #5）。
- **只在 harness 路径生效**（`enable_turn_loop`，本身默认 `false`）⇒ 既有「一次 chat 一次 DSL 执行」逐字不变。
- **祖先链止于 `.git`**：找不到 `.git` 就只用工作目录 —— 避免读到 `$HOME` 下无关的 `AGENTS.md`。
- **未在本批**：技能注入（#11）、prompt 模板展开（#12）、`context_edit`（#16）、model/thinking entry（#17）。
  `project_context` / `skills` 两段已在接口里留占位（空串 ⇒ 不渲染），后续批次填内容即可。

---

## 二.4、Phase 2.2（压缩 v2）落地（2026-12-01）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **2.2** 压缩 v2（#18/#19-#25/#27/#28/#30/**#31**） | **append-only 压缩**：`compaction` entry（`summary` / `first_kept_entry_id` / `tokens_before` / `usage` / `system_message`）+ **表驱动投影**（摘要置顶、跳过被压缩区、`context_edit` 只改投影、非消息类型不进上下文、未知 type 告警）；**切点**（尾部累计 `keepRecentTokens` + 白名单 + 禁止切在 tool result）；**迭代压缩**（从上一轮 `first_kept` 起算）；**chat 两处检查点**（新 prompt 前 / 每轮 provider 调用前）+ **一次溢出恢复**（`finish_reason=length`）；`usage` / `model_change` / `context_edit` / `branch_summary` entry；**P1** 计数器从文件 seed；**P2** 分支叶 = 文件序最后一条；`compact()` 退役 | `src/core/session_manager.{h,cpp}`（`type`/`meta` + `project_context` + 4 类 entry API + P1/P2）；`src/core/compaction.{h,cpp}`（切点 / 摘要模板 / token 估算）；`pdk/chat_session/src/chat_session.cpp`（`maybe_compact` / `compact_now` / `switch_branch_with_summary` / 投影恢复）；`pdk/chat_session/src/agent_harness.{h,cpp}`（turn 边界检查点 + `stop_reason=length`）；`include/agenticdsl/contract/illm_turn.h`（`finish_reason`，additive）；`examples/pdk_chat_demo/commands/compact_command.cpp` | `test_session_compaction_entries`（18 例）· `test_compaction_cut_point`（9）· `test_pdk_chat_session_compaction`（8）· `test_session_manager_preconditions`（5） |

**关键口径**：

- **原始 entry 永不改写**（INV-1）：压缩只追加一条 entry；旧的重写式 `compact()` 直接抛错（`[[deprecated]]`），
  因为它会把新 entry 的 `type` / `meta` 抹掉 —— 保留两套语义等于自相矛盾。
- **消息行逐字节不变**：`type` 仅在非 `message` 时写出、`meta` 仅在非 `null` 时写出 ⇒ 老读取器零迁移可读，
  新文件被老读取器读 = 全量原始历史（`content` 为 `null` 的 entry 被 `is_object()` 过滤）。
- **摘要以 `user` 角色进入上下文**（Pi 同款），`meta.system_message` 才是 system 且排在摘要**之前**。
- **投影是唯一真相**：压缩的输入是投影、压缩后内存历史由投影重算（禁止手工 push 摘要）；
  `restore_from_jsonl` 与 `hydrate_from_resume` **两条**恢复路径都已改接投影。
- **诚实边界**：V19（摘要质量可查）依赖真实 LLM，属出口验收脚本；#28 的交互触发点（`/tree`）仍是 stub
  （`switch_branch_with_summary()` 已提供并被测试）。
- **#31（压缩不删除原始 entry）在此批一并达成**（2026-12-03 复审订正，见 §三.2）：
  基线记 ⚠（「`SessionManager::compact()` 会重写文件（需核实是否丢历史）」）—— 现已**核实并关闭**：
  重写式 `compact()` **退役**（`src/core/session_manager.cpp:665-678` 直接抛 `std::runtime_error`，
  `[[deprecated]]` 于 `session_manager.h:333-334`），压缩改为**追加**一条 `compaction` entry
  （`append_compaction_entry()`，`session_manager.cpp:707-720`）+ **投影**（`project_context_entries()`，
  `:766-803`）⇒ **原始 entry 永不改写**（ADR-0079 v1.3 D15 / INV-1）。
  守卫：`tests/test_session_compaction_entries.cpp`（18 例）+ `tests/test_session_manager_preconditions.cpp:135`
  （「compact() refuses to rewrite the file」）。⚠️ 唯一残留路径 `compact()` 是**抛错**而非重写 ⇒ 无残留删史风险。
- **`usage` entry 的生产写入方于 2026-12-02 补齐**（此前只有写侧 API + 单测 ⇒ 会话文件里从来没有 usage entry）：
  chat 每轮落一条 `{kind, provider, model, usage:{tokens, cost_usd}}`，且**不进上下文**（投影仍只有 user + assistant）。
  守卫 `examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp`。
  **真实 LLM 实跑**（DashScope `qwen-plus`，`scripts/acceptance/phase2-compaction.sh` 6/6 PASS）：
  会话文件里确有 4 条 usage entry（`{"kind":"turn","provider":"qwen","model":"qwen-plus","usage":{...}}`），
  且**压缩路径不受影响**（2 次 compaction / `first_kept=node_8` / 原始 entry 未丢）⇒ 切点算法正确跳过非消息 entry。

---

## 二.3、Phase 2.3（真实流式）落地（2026-12-01）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **2.3** 真实流式 | **provider 层真增量**：`CloudStreamingGenerationStream` 用 httplib 的 `ContentReceiver` 在字节到达时喂 `SSEDecoder`（请求跑在 worker 线程，`next()` 从 mutex+cv 缓冲取）；**取消**先置 `cancel_` 再 join；**非 2xx ⇒ `error()`**（不再静默空流）；**UTF-8 按码点切分**（`utf8_chunks`）+ `node_executor` 两处改用；**sink 所有权契约**写死 | `src/common/llm/cloud_adapter.{h,cpp}`；`include/agenticdsl/stream/utf8_chunk.h`（新建）；`src/modules/executor/node_executor.{h,cpp}` | `tests/test_streaming_real_delta.cpp`（4 例 / 16 assertions：首 delta < 总时长 30% / CJK 跨分片 / 取消 / 非 2xx）+ `tests/test_utf8_chunk.cpp`（8 例 / 71 assertions） |

**关键口径**：

- **为什么必须 worker 线程**：`IGenerationStream::next()` 是 pull 语义，而 httplib 同步 POST 在调用线程阻塞读完
  ⇒ 不换线程就还是「等全文」。这是本批唯一的架构性取舍。
- **流式路径不重试**：一旦吐过 delta，重放会重复内容 ⇒ 失败只以 `error()` 暴露（非流式路径的重试一字未改）。
- **sink 改 `shared_ptr` 未做**（roadmap 的「`shared_ptr` **或**明确 owner」取后者）：`set_stream_sink`
  零生产调用方 ⇒ 不为不存在的消费者改签名；契约已写死，将来有跨执行消费者（3.1 的 JSON 模式）再改。
- **`message_update` 未做**：仓库里不存在该主题，它是 `--mode json`（3.1 / #66）的事件面 —— 现在造会是死代码。
- **不计覆盖率**：Pi 未单列流式条目 ⇒ 加权停在 47.9%。

---

## 二.5、Phase 2.1 尾巴（技能 / 模板 / 上下文编辑 / 模型 entry）落地（2026-12-01）

| 批次 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **2.1 尾巴**（#11 / #12 / #16 / #17） | **技能注入**：`<cwd>/.hydraforge/skills/*/SKILL.md` + `~/.hydraforge/skills/*/SKILL.md`，只注入 `name`/`description`/`location`（全文按需读）；**prompt 模板**：`prompts/*.md`，`/name args` 在 user message 构造**之前**展开（`$ARGUMENTS`）；**`context_edit`**：`history_entry_ids()` + `edit_context()`（只改投影）；**模型变更 entry**：`set_model()` 落 `model_change` 并让下一轮请求生效 | `pdk/chat_session/src/request_assembly.{h,cpp}`；`pdk/chat_session/src/chat_session.cpp`；`pdk/chat_session/src/agent_harness.{h,cpp}`；`include/agenticdsl/pdk/chat_session.h`；`src/core/session_manager.{h,cpp}`（`project_context_entries`）；`examples/pdk_chat_demo/main.cpp` | `test_pdk_chat_session_request_assembly`（20 例 / 71 assertions）· `test_pdk_chat_session_compaction`（12 例 / 73 assertions） |

**关键口径**：

- **技能只给元数据**：技能正文进上下文会让「技能数量」直接变成 token 成本 —— Pi 的
  `<available_skills>` 设计目的就是让模型**按需**读文件。
- **模板展开在 chat 入口**：事件、持久化、harness 请求看到的都是展开后的文本（不是「先发原文再补一轮」）。
- **`context_edit` 只改投影**：原始 entry 与计费不变（INV-3），`nullopt` = 该消息彻底不进上下文。
- **`set_model` ≠ provider 切换**：只改实际生效的模型名并留审计 entry；provider 运行时切换仍未接线。

---

## 二.6、Phase 2 出口验收脚本（压缩后仍完成 / V19）（2026-12-01）

| 项 | 内容 | 落点 |
|----|------|------|
| **V19 机判** | 4 轮对话（首轮给口令 + 两段大体量背景，末轮追问口令）⇒ 判据：① 发生过压缩（`compaction` entry + `first_kept_entry_id`）② 原始 entry 未丢（`first_kept` 行仍在 compaction 行之前）③ 压缩后仍 settled ④ **摘要正文含口令**（关键决定可查）⑤ 末轮回复含口令（压缩后仍可检索）⑥ 无 `run.error` | `scripts/acceptance/phase2-compaction.sh` |

**实跑记录（2026-12-01，DashScope `qwen-plus`）**：`compactions=2 / first_kept=node_6`、
摘要含 `COD-7F3A`、末轮回复 `COD-7F3A`、`stop=settled`、0 条 `run.error` ⇒ **6/6 PASS**。

**跑出来的两个真实缺陷（已同批修）**：

1. **阈值用了模型窗口**：`qwen-plus` 的 131072 窗口 ⇒ `window - 15000` 仍是 116k，
   验收场景（≈2300 token）永远不触发。⇒ `SessionConfig::compact_threshold_tokens` 从
   「未使用的 8000」改为「**显式覆盖，0 = 由模型推导**」。
2. **turn 边界检查点只量已落盘投影**：折叠模式下 tool 结果不进历史 ⇒
   「单次 run 内被工具输出撑爆」量不到。⇒ `turn_boundary_hook` 现在接收**本次请求体量**
   （历史 + 输入 + run 内回填），决策取 `max(已落盘, 本次请求)`。

---

## 二.7、Phase 3.1 前半：print / json / 有序关闭 / SDK dispose（2026-12-01）

| 条目 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **#65 三种接口共用同一 agent/session** | `interactive` / `print` / `json` 共用同一 `ChatSession`、同一事件总线、同一持久化路径；模式差异只有「输入从哪来、结果写到哪」。非 TTY 自动降级到 `print`；死 flag `--offline` 删除 | `examples/pdk_chat_demo/{cli_options.h,cli_args_parser.{h,cpp},main.cpp}` | `test_cli_args_parser`（24 例）· `test_pdk_chat_demo_modes`（7 例） |
| **#66 严格 JSONL 事件流** | 首行 session header；`seq` 连续；`message_update` **delta-only**；`result` / `shutdown` 前 `wait_for_drain()` 保证同轮事件先落地；stdout 只放协议 | `examples/pdk_chat_demo/json_event_handler.{h,cpp}` | 同上 |
| **#69 有序关闭** | EOF ⇒ `reason=eof`；第一次信号 ⇒ 优雅退出（`reason=signal`）；**第二次信号 ⇒ `_Exit(130)`** | `examples/pdk_chat_demo/main.cpp`（`signal_handler`） | 同上（E2E 断言 `shutdown` 行） |
| **#70 SDK `dispose()`** | 幂等；取消在途 run、关输入线程、释放 provider/harness；之后 `chat()` 恒失败且不再调 provider；demo 在 `dlclose` 插件前显式调用 | `include/agenticdsl/pdk/chat_session.h` · `pdk/chat_session/src/chat_session.cpp` | `test_pdk_chat_session_dispose`（4 例 / 13 assertions） |

**关键口径**：

- **不是四套实现**：`print` / `json` 只是「输入出口不同」，engine / 插件 / `ToolCoordinator` /
  harness / 压缩逐字共用 —— 基线 #65 的判据就是这个。
- **`message_update` 是 delta-only 的诚实版**：一轮一条 `delta`（消费方累加即得全文，绝不重发历史）。
  真·增量需要把 provider 层流式（2.3 ship 但**零生产调用方**）穿透到 harness —— 独立改进项。
- **顺序不靠运气**：`InMemoryBus` 是异步派发，不 drain 时 `result` 会拿到比 `message_update` 更小的
  `seq`（实测）。写 `result` / `shutdown` 前调 `bus->wait_for_drain()`。
- **`dispose()` 不等待在途 `chat()`**：等它就是死锁风险（`chat()` 可能在宿主自己的线程上）。
  文档明写调用方保证无并发 chat。

---

## 二.8、Phase 3.1 后半：RPC 命令面（#67 / #68）

| 条目 | 内容 | 代码落点 | 守卫 |
|------|------|----------|------|
| **#67 RPC 命令面** | `--mode rpc`：stdin 逐行 JSON 请求 → stdout JSONL 响应/事件；**12 个命令**：`prompt` / `steer` / `follow_up` / `abort` / `get_state` / `get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` / `shutdown` | `examples/pdk_chat_demo/rpc_handler.{h,cpp}`（新建）；`examples/pdk_chat_demo/main.cpp`（`run_non_interactive` 的 rpc 分支）；`examples/pdk_chat_demo/cli_args_parser.cpp`（`--mode rpc`）；`include/agenticdsl/pdk/chat_session.h`（**新增** `push_steering` / `push_follow_up`） | `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`（8 例 / 43 assertions；**TSan 0 warning**） |
| **#68 id 关联** | 请求 `{"id","method","params"}` ⇒ 响应 **原样回显 `id`**（`ok:true` + `result` / `ok:false` + `error{code,message}`）；事件行**无 `id`**（只有 `type:"event"`）⇒ 消费方可判别 | 同上 | 同上（`id 回显正确` / `未知 method 仍回显 id` / `非法输入不抛且回错误`） |

**关键口径**：

- **带外 vs 排队**（并发模型的唯一设计点）：
  - **带外**（读命令的线程**立即**处理并立即回响应）：`abort` / `shutdown` / `get_state` / `steer` / `follow_up`
    —— 这几个必须能在一次长跑的 `prompt` **进行中**生效（否则没法取消/插话），
    且它们只碰**自带锁**的会话面（取消、steering/follow-up 队列），**不碰 `messages`**。
  - **排队**（单个 worker 线程**串行**执行）：`prompt` / `get_messages` / `compact` / `set_model` /
    `get_tree` / `fork` / `clone` —— 这些会读写会话状态（`messages` / 分支树），
    `ChatSession` **不是可重入的** ⇒ 必须串行。
  - ⇒ 「两个并发请求」是**真实存在**的：`prompt` 还在跑时 `get_state` 已被回答，
    且两条响应**各自带着自己的 id**（顺序可判：带外的那条先出现）。
- **`get_state` 刻意不读 `history()`**：`messages` 在 `prompt` 执行中会被改 ⇒ 读它就是 data race。
  `get_state` 只报自带锁的面（session_id / 队列长度 / handler 自己的状态）。
- **`push_steering` / `push_follow_up` 是新增的公开 API**（additive）：此前只有
  `try_push_*_for_test`。RPC 模式下「stdin 命令通道」是**正当的生产输入源**
  （与交互模式的输入线程同位）⇒ 不该借用 `_for_test` 名字。
  ⚠️ **未做**：standalone PDK 仓库的双仓同步（ADR-0021 §7，需 `git push` ⇒ 等用户确认）。
- **诚实边界**：Pi 的 RPC 有 **33 个命令**，本批只落地 **12 个**（提案的「最小命令集」）
  ⇒ **#67 记 🟡（部分），不是 ✅**；#68（id 关联 + 异步）记 ✅。

---

## 二.9、Phase 3.2a：hook 通路接通（#36 / D3-B，2026-12-02）

**问题**：`ToolCoordinator` 的 pre/post hook（ADR-0069）自 2026-08-04 起存在，但**生产链路上从未执行**：
loader 的 dlsym 清单不含 `pdk_register_hooks`，且 `set_hook_registry` 全仓零调用方。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 0 | loader 接收宿主 registry（非拥有）+ 报告「有插件导出 hook 符号」 | `include/agenticdsl/plugin/plugin_loader.h`、`src/modules/plugin/plugin_loader.cpp` | `tests/test_hook_wiring_e2e.cpp`（注入/未注入两态） |
| 1 | canonical ABI 声明 `pdk_register_hooks` 进既有 contract 头 | `include/agenticdsl/contract/itool_hook_registry.h` | 插件 `pdk/budget_agent/src/hooks.cpp` 直接 include |
| 2 | loader `dlsym(handle, "pdk_register_hooks")` + 宿主转发实参 | `src/modules/plugin/plugin_loader.cpp:420-440` | 三腿 grep + E2E |
| 3 | `CoordinatorBackend` hook registry 透传（chat 路径入口） | `src/common/tools/coordinator_backend.{h,cpp}` | 与 engine coordinator 共享 registry 的行为用例 |
| 4 | 宿主把**同一个** registry 注入 loader / backend / engine coordinator + 自检 | `examples/pdk_chat_demo/main.cpp:384/694/725/896`、`src/common/tools/hook_wiring.*` | `tests/test_hook_wiring.cpp`（两个触发条件）、`test_hook_wiring_e2e.cpp` |
| 5 | E2E：真实加载 `budget_agent` → 超限 Deny（带 hook 归因） | 同上 | `tests/test_hook_wiring_e2e.cpp`（5 例） |
| 6 | hook 寿命 × `dlclose`：`IToolHookRegistry::clear()` + demo 卸载前清空 | `itool_hook_registry.h`、`tool_hook_registry.h`、`main.cpp` | E2E `clear() drops hooks before plugin unload` |

**关键口径**：

- **registry 归属 = 宿主**（ADR-0069 §8.1）：loader 只 dlsym 并转发，**不自建** registry；
  未注入 ⇒ 零行为变化（E2E 有「不注入时预算 0 也照常执行」用例）。
- **两处 coordinator 必须共享同一个 registry**：`CoordinatorBackend` 内部的 coordinator 外部不可达
  ⇒ 只注入 engine 那个会让 chat 主路径零 hook（治理倒置）。行为判据：一个 hook 令两路径**各** Deny 一次。
- **Deny 与「工具未注册」比 `error_code`**：Deny = `PermissionDenied`；未注册 = `Unknown`
  （两者都让「调用计数不变」成立 ⇒ 只数事件会误判）。
- **post-hook 改写的可见性**：断言的是**下一轮 `role:"tool"` 消息内容**，不是 hook 返回值
  （`tests/test_pdk_chat_session_hook_result_rewrite.cpp`）。
- **卸载顺序**：`clear()` 必须在**任何** `dlclose` 之前（`guard.reset_engine()` 内部就会 unload
  ⇒ 实操踩过一次 SIGSEGV）；demo 的 registry 声明在 loader **之后**，保证先于 loader 析构。
- **顺带修复**：`manifest_validator` 在 `entry_tool` 非法后不再提前 return，后续可选字段仍被校验；
  末尾 `valid = errors.empty()`（否则「继续校验」会把非法 manifest 判成有效）。

**诚实边界**：

- loader 在「符号存在但未注入 registry」时只打 `LOG_WARN`，**不 fail**（不注入是合法零 hook 配置）。
- 本段只接 hook 面；command / agent 面仍按 D3-A（3.2b）待做。
- 并行批次下 hook 的并发契约**尚无 ADR 归属**（architect 待办，见 roadmap §五 出口注）。

---

## 二.10、ADR-0091 §二.7.4：V8 能力表驱动的 fallback（2026-12-02）

**问题**：ADR-0091 §二.4 裁决「能力表是 fallback 的唯一触发源」，但落地被两件事卡住：
① harness **物理上拿不到**能力表（`ITurnProvider` 只有一个虚函数 `generate`，`available_models()` 在 L1）；
② free_text 解析器只存在于插件的**匿名 namespace**（`pdk/loop_agent`）⇒ harness 路径无路可走。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | 装配期能力位（`optional<bool>`）+ fail-fast | `pdk/chat_session/src/agent_harness.{h,cpp}`（`HarnessConfig::supports_native_tool_calls` / `set_model_capabilities`） | `test_agent_harness_capability` V8-3 |
| 2 | 宿主装配入口（中间入口：宿主不能直接构造 `HarnessConfig`） | `include/agenticdsl/pdk/chat_session.h`、`chat_session.cpp` | 同上 |
| 3 | 能力位的**唯一**产生方式（能力表 → 布尔） | `src/common/llm/llm_types.h::native_tool_capability()` | V8-4（三口径） |
| 4 | free_text 解析器**下沉为公共单一实现**（插件 + harness 共用） | `include/agenticdsl/tools/free_text_tool_call.h`（新）、`src/common/tools/free_text_tool_call.cpp`（新）、`pdk/loop_agent/src/pdk_entry.cpp`（改为委托） | 插件既有用例零回归 + V8-2 |
| 5 | harness 的 free_text 路径（不下发 `tools` / system 消息列工具名 / 自由文本还原成调用并执行） | `pdk/chat_session/src/agent_harness.cpp`（turn 体） | V8-1 / V8-2 |
| 6 | 宿主装配点接线 | `examples/pdk_chat_demo/main.cpp` | demo 冒烟 exit 0 |

**关键口径**：

- **能力位不是配置项**：`nullopt` ⇒ run 起点 fail-fast（错误信息点名 `available_models`）。
  裸 `bool` 被 ADR 明确否决（`= false` 会让「宿主忘装配」静默退化成 free_text）。
- **fallback 必须正向可用**：不下发 `tools` 的同时，用 system 消息告知工具名 ——
  否则模型无从知道能调用什么，「能力表判定不支持」就等于「工具全废」。
- **解析器只有一份**：下沉到公共层后，`pdk/loop_agent` 的 `parse_react_decision` 与 harness
  共用同一实现 ⇒ metis 命中的「同一解析器两份、需要退出判据」隐患**不存在**。
- **原生路径绝不碰自由文本解析器**（`!native_mode` 守卫）= ADR-0091 §二.6「不得静默降级」
  的可观测形式（V7 会用 spy 断言它）。

**覆盖计数**：本段**不改变** Pi 条目覆盖计数（fallback 是 HydraForge 侧的本地推理兜底，
Pi 侧无对应条目）；O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**。

**诚实边界**：

- 能力位是**装配期**事实：运行期 provider 切换接线后 MUST 重算或重建会话（ADR-0091 §二.7.4 登记的义务）。
- free_text 路径的**参数无 schema 校验**（模型自由给出 ⇒ 由执行回路按既有规则处理）；
  原生路径的 schema 校验（V2）不在 free_text 路径生效。
- V7（`meta["protocol"]` 标注）与 V5（并行执行）仍未落地 —— 顺序见 roadmap §五。

---

## 二.11、ADR-0091 §二.7.3：V7 协议标注（2026-12-02）

**问题**：ADR-0091 §二.7.3（作者裁决 Q3-A）已把标注键写死，但**全仓零命中** ⇒
消费者无法回答「这条工具结果从哪条协议来」；「provider 支持但调用失败 ⇒ 不得降级」
这条禁令也**不可观测**。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | 协议枚举 + 键名 + 取值（`kUnset` ⇒ 键缺席） | `include/agenticdsl/tools/tool_call_executor.h` | `test_pdk_chat_session_protocol_labeling` V7-3 |
| 2 | 打标点 = **执行回路收尾处唯一一次**（结果产出后、截断前） | 同上（`execute_tool_calls`） | V7-1（成功 / 未注册 / 审批拒绝 / hidden 四条路径） |
| 3 | harness 按能力位传协议 | `pdk/chat_session/src/agent_harness.cpp` | V7-4（native）/ V7-6（free_text） |
| 4 | 「不得降级」的可观测形式 = 解析器调用计数 | `include/agenticdsl/tools/free_text_tool_call.h`、`src/common/tools/free_text_tool_call.cpp` | V7-5（capability=true + `InvalidRequest` ⇒ 计数不变） |
| 5 | 阶段 F **不适用**（阶段 A 已落地 ⇒ F 从未实现） | —— | V7-7（无 `protocol_stage` 键） |

**关键口径**：

- **只有一个打标点** ⇒ 不漏标（metis 命中的「两份物理代码」风险被规避）：
  执行回路的 `local_reject`（hidden / 审批拒绝 / 未注册）与 Coordinator 侧拒绝分支
  产出的是**同一种结果对象** ⇒ 收尾处一次打标全覆盖。
- **只打一次** ⇒ 不会「重标覆盖」（metis 命中的第二个风险）。
- **键缺席 ≠ native**：回路之外（DSL / `loop_agent` 路径）的结果不带该键 ⇒ 消费者读作「不适用」。
- **协议参数是末尾带默认值** ⇒ 既有调用点零修改即保持「键缺席」语义。

**覆盖计数**：本段**不改变** Pi 条目覆盖计数（协议标注是内部可观测性，不是 Pi 条目）；
O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**。

---

## 二.12、ADR-0091 §二.3 / §二.7.1 / §二.7.2：V5 并行工具执行（2026-12-03）

**问题**：ADR-0091 §二.3 已裁决「同一响应里的多个工具调用允许并行、回填顺序必须与调用顺序一致」，
但执行回路是**串行**的 ⇒ N 个慢工具耗时 = N × 单个耗时；且并行会暴露三处共享状态不安全
（事件无法配对 / `current_call_` 是数据成员 / 嵌套守卫的 per-thread 状态每代清零）。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | 并行形态 = 轻量 `std::jthread` + **index 槽位**（原子游标认领；每调用写自己的槽位 ⇒ 回填顺序 == 调用顺序） | `include/agenticdsl/tools/tool_call_executor.h` | V5-1 / V5-2 |
| 2 | 事件配对键 `tool_call_id`（= provider 的 `ToolCall.id`，**不是** `request_id`）；两个发射点都带 | `src/common/policy/execution_policy.h`（ctx 字段）+ `tool_coordinator.cpp` + 回路 `emit_tool_event` | V5-3 |
| 3 | 跨调用**发射顺序不再是契约** ⇒ 断言改为按 call id 配对 + 计数 | `tests/test_coordinator_backend.cpp` | V5-3（用例名与断言同步订正） |
| 4 | §二.7.2 条款 1：`current_call_` ⇒ **namespace 作用域 `thread_local` 指针 + RAII save/restore**；审批回调用 **`std::recursive_mutex`** 覆盖 `gate_` + `host_callback_`；超时不含等锁时间（回调内刷新 `created_at`） | `src/common/tools/coordinator_backend.{h,cpp}` | V5-5 |
| 5 | §二.7.2 末条：嵌套守卫**跨代际播种**（worker 继承父线程深度预算与调用栈） | `include/agenticdsl/tools/tool_coordinator_seed.h`（新增）+ `tool_coordinator.cpp` | V5-6 |
| 6 | 链帧跨线程播种（链 ID 继承 + 嵌套用量向父级累加，#37/#38 的并行对应） | `include/agenticdsl/tools/tool_chain.h`（`WorkerScope`） | V5-6（间接） |
| 7 | 逃生阀：`parallel=false`（末尾带默认值）⇒ 宿主工具非线程安全时可退回串行 | `execute_tool_calls` | V5-1（消融对照） |

**关键口径**：

- **槽位决定顺序，不决定时机**：结果按调用下标收集 ⇒ 完成先后**不影响**回填顺序（V5-2 用
  「慢调用在前、快调用在后」锁定）。
- **事件按 `tool_call_id` 配对，不按发射顺序**：§二.7.1 明文 ⇒ 全仓唯一一处断言跨调用顺序的
  地方（`test_coordinator_backend.cpp`）改为配对 + 计数，**没有整段删掉**。
- **并行把「调用方回调的线程安全要求」显性化**：审批门 / hidden 谓词 / backend 会被多个 worker
  同时调用 ⇒ 回路层的审批另加**批次级递归互斥**（不会出现两个并发审批提示），宿主的 gate 与
  hidden 谓词仍须自身可并发调用（已写入 `execute_tool_calls` 的参数注释）。
- **诚实边界**：hook 回调自身的并发契约**无 ADR 归属**（并行批次里 hook 会被并发调用）⇒ 登记在
  extension-surface 提案，本 change 不擅自替 ADR 定契约。

**覆盖计数**：本段**不改变** Pi 条目覆盖计数（并行工具执行不是 baseline 里的独立 Pi 条目；
baseline 记录的「并行」缺口是 DSL fork 分支串行，与本项不同）。
O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**（Phase 3 出口 ≥75% / O1 ≥53 仍未达成）。

---

## 二.13、Pi #67：RPC 命令面补齐（3.1b，2026-12-03）

**问题**：baseline #67「RPC 命令面（33 命令，id 关联）」只有六个字、**无清单** ⇒
「补齐」没有边界；本仓只落 12 条 ⇒ #67 长期 🟡，而 Phase 3 出口（O1 ≥ 53）卡在这条。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **清单本体**（第一交付物）：33 条逐条（Pi `rpc-commands.md` 抄录）+ **11 条显式 N/A 集**（逐条理由 + 可核对位置） | `docs/research/2026-12-03-pi-rpc-command-inventory.md` | 文档本身（§四验收口径） |
| 2 | 本批 **11 条命令**：clear_queue / new_session / cycle_model / get_available_models / switch_session / get_session_stats / get_fork_messages / get_entries / get_last_assistant_text / set_session_name / get_commands | `examples/pdk_chat_demo/rpc_handler.{h,cpp}` | `test_pdk_chat_demo_rpc_commands`（**表驱动** + 8 定向，10 例 / 91 断言） |
| 3 | 两处 **additive** 的 ChatSession API：`drain_queue`（清队列并**归还文本**）/ `reset_session`（切到**空**会话） | `include/agenticdsl/pdk/chat_session.h` + `pdk/chat_session/src/chat_session.cpp` | V5-? 同文件（clear_queue / new_session 定向用例） |
| 4 | 模型目录 = **装配期快照**（RPC 侧不持 provider；`ITurnProvider` 只有 `generate`） | `examples/pdk_chat_demo/main.cpp` → `RpcHandler`（末尾带默认值的参数） | cycle_model / get_available_models 定向用例 |
| 5 | **异常兜底**：worker / 读线程的未捕获异常 ⇒ `ok:false` + `command_failed`（此前会 `std::terminate` 整进程） | `rpc_handler.cpp` | 表驱动里的失败分支 |
| 6 | `get_state` 补 Pi 同名键（model / isStreaming / pendingMessageCount / sessionFile）；`messageCount` **键缺席**（读 `history()` 是 data race） | `rpc_handler.cpp` | 表驱动（get_state 不在本批表内 ⇒ 由既有 `rpc_mode` 用例覆盖） |

**关键口径**：

- **线格式不追 Pi，语义追 Pi**：Pi 用 `{"type":...}` + `success/data`；本仓用
  `{"id","method","params"}` + `ok/result`（`id` 原样回显是 #68 的独立贡献）⇒ 参数名差异
  逐条登记在清单 §三，不假装等价。
- **归类按既有判据**（不逐条重争）：改会话状态 ⇒ 排队；只碰自带锁的独立面 / 只读快照 ⇒ 带外。
  带外命令额外断言「不 drain 也能看到响应」⇒ **归类可机判**。
- **N/A 是显式的**：11 条不适用命令的理由都能核到代码位置（无数据模型 / 无机制 / 无落点），
  不是「没时间」⇒ 「目标集 = 清单 − N/A」可复核。

**覆盖计数**：#67 的命令面从 **12/33 → 22/33**（另 11 条显式 N/A）。
⚠️ **#67 是否升 ✅、Phase 3 出口的 O1 算式（53 vs 52）待作者 / roadmap 裁决** ——
本仓登记事实，不自行改写 baseline 评分（裁决请求见 roadmap §十）。

---

## 二.14、Agent Skills frontmatter 规范化（Pi #57 / 3.2c，2026-12-03）

**问题**：skills 段的「只注入 name/description/path」已在 2.1 尾巴落地，但 frontmatter
**只解析了两个键** ⇒ Agent Skills 的 `allowed-tools`（技能能用哪些工具）与
`disable-model-invocation`（技能是否对模型可见）被**静默忽略**。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **公共 frontmatter 解析点**（四键；`allowed-tools` 两种写法；「未声明 ≠ 空列表」） | `include/agenticdsl/skill/skill_frontmatter.h`（新增） | `test_skill_frontmatter`（5 例 / 23 断言） |
| 2 | `disable-model-invocation: true` ⇒ **不注入** `<available_skills>` 段 | `pdk/chat_session/src/request_assembly.cpp` | 「隐藏技能不注入」用例 |
| 3 | `allowed-tools` ⇒ **执行期**工具白名单（声明则替换；未声明则**保留基线** ⇒ 不放宽沙箱） | `include/agenticdsl/skill/skill_interpreter.h` + `examples/pdk_chat_demo/main.cpp` | 「声明收紧能力面」用例 |
| 4 | 消除重复解析：`request_assembly.cpp` 的本地两键解析删除，改用公共点 | 同上 | 单测覆盖 |

**诚实边界**：「`allowed-tools` 与 1.4 暴露度策略对接 ⇒ **未列工具对模型不可见**」当时**未做**
（= harness 侧 per-turn 工具暴露面）⇒ 当时 #57 仍记 🟡。**该残余已于同日补齐，见 §二.23。**

**覆盖计数**：不变（#57 仍 🟡）⇒ O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**。

---

## 二.15、Phase 3 验收债收口（2 个守卫缺口，2026-12-03）

verifier 验收（`.rddf/reviews/pi-alignment-verify.md`）判「通过（有条件）」，留了 2 个
**「承诺 > 证据」**的守卫缺口。两者都**不是行为缺陷**，是**回归守卫缺失**。

| 缺口 | 承诺来源 | 缺什么 | 本次补什么 |
|------|---------|--------|-----------|
| **GAP-1** | 归档 change `2026-12-03-interfaces-rpc-commands` 的 Requirement「后台路径 MUST NOT 让异常逃逸」 | 实现已在（`rpc_handler.cpp` 的 worker / 读线程两处 `try/catch`）⇒ 但**全仓零断言** | 新增 `test_pdk_chat_demo_rpc_error_containment`（2 例 / 10 断言）：用**真实产品路径**制造异常（`SessionManager` 未 `open()` ⇒ `flush_append` 抛「no session opened」）⇒ 断言 `ok:false` + `error.code="command_failed"` + 错误信息可读 + **进程存活** + 失败不毒死队列 |
| **GAP-2** | `test_skill_frontmatter.cpp` 的**头注释**声称覆盖「越权工具在子进程侧被拒」 | 那 5 个用例只测到 **capability 派生**（派生 ≠ 拒绝） | `test_skill_interpreter` 新增用例 **7.4b**：frontmatter ⇒ 派生 ⇒ 子进程拒绝**整条链**，断言「越权工具**未执行**」+「拒绝原因可见」；同时把头注释订正到与证据一致 |

**翻转验证**（守卫必须能红，否则是假绿）：

| 变异 | 期望 | 实测 |
|------|------|------|
| 删掉 `dispatch_call_tool` 的白名单检查 | 7.4b 红 | ✅ 红（`"shell/exec" != "shell/exec"`） |
| 删掉 `worker_loop` 的 `try/catch` | RPC 守卫红（进程被 `std::terminate` 杀） | ✅ 红（SIGABRT） |

**诚实边界（带外路径）**：`handle_out_of_band` 的 8 条命令（abort / shutdown / get_state /
steer / follow_up / clear_queue / get_available_models / get_commands）调用的都是
**不落盘、不抛异常**的会话面 ⇒ **当前没有可达的抛异常点** ⇒ 那侧 `try/catch` 是
**防御性代码**，本次用**代码审阅结论**记录，**不假装有断言**；待 3.2b 的 command 面 ABI
把扩展命令接进 RPC 后（插件命令抛异常）补一条带外用例。

**覆盖计数**：不变（两个缺口都**不改变** Pi 条目的覆盖状态，只是把「已承诺」变成「可回归」）
⇒ O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**。

---

## 二.16、缺陷 B：链接层双析构（`g_cancellation_registry`）——已修（2026-12-03）

**与 Pi 条目无关**（是 `pdk/chat_session` 的生命周期质量缺陷），但落在 Phase 3 的验证清单里
（TSan 0 warning 判据对 demo 路径未达成）。

**根因（TSan 双栈 + 符号表取证，报告见 `.rddf/reviews/chat-session-impl-dtor-race.md` §2）**：

1. `pdk_chat_session` 是 **STATIC** 库 ⇒ 同一份 `cancellation_globals.o` 被链进
   **可执行文件**（demo）与 **`libLoopAgent.so`**（`pdk/loop_agent` PRIVATE 链它）
   ⇒ **两个**静态析构器；
2. 宿主用 `-Wl,--export-dynamic` ⇒ **ELF 符号插入**让 .so 的引用绑定到**宿主那个对象**
   ⇒ `dlclose` 时 .so 的析构器析构**宿主的 shared_ptr**（计数 2→1）；
3. `~Impl` 成员析构（1→0）**释放控制块**；
4. 进程退出时宿主 atexit 析构器**再对已释放的控制块减计数** ⇒ **heap-use-after-free**。

**修法 = 结构消除（不是打补丁）**：全局 `g_cancellation_registry` 由
`std::shared_ptr<CancellationRegistry>` 改为**非拥有观察指针**（裸指针）⇒
**平凡可析构** ⇒ 根本不注册静态析构器 ⇒ 该类双析构**不可能再发生**。
所有权回到**宿主**（demo 的局部 `shared_ptr` + `ChatSession` 的成员副本），**插件侧零改动**。

**守卫**：

| 层 | 守卫 | 抓什么 |
|----|------|--------|
| 编译期 | `static_assert(std::is_trivially_destructible_v<decltype(g_cancellation_registry)>)` | 有人把全局改回智能指针 ⇒ **编译失败** |
| 端到端（TSan） | `--mode json` / `--mode rpc` 各 0 告警 | 双析构的真实后果（UAF） |

**实测**：修复前 `--mode json` 每次 **1 条** `heap-use-after-free`（TSan）；
修复后 **K=20 次 0 告警 / 0 异常退出**，`--mode rpc` 同样 0 告警。
TSan 定向 23/24（唯一失败 = `must_realllm` 真实 LLM 用例，环境余额问题，非本改动）。

⚠️ **诚实边界**：① 树外第三方插件若自带旧头（`shared_ptr` 布局）编译 ⇒ **需重编**；
② 第三方宿主若在插件存活期释放 registry ⇒ 观察指针悬垂（契约：宿主持有、插件只读）。

**覆盖计数**：不变（不是 Pi 条目）⇒ O1 与加权覆盖率维持 **45 / 49.0 = 70.0%**。

---

## 二.17、Pi #58：prompt 模板占位符规范（3.2b，2026-12-03）

**问题**：Phase 2.1 落的 #12 只有 `$ARGUMENTS`（**整段原始参数串**替换）⇒ 模板作者
**无法按位置**引用参数、**没有默认值**、**没有引号语义** ⇒ 模板这一扩展面基本不可用。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **公共单一实现**（**header-only**，无链接依赖）：`parse_template_args`（shell 风格切分：引号外空白分隔、`"…"` 保留空白、`'…'` 全字面、`\` 转义、空引号 ⇒ 一个空参数、未闭合引号 ⇒ 不报错）+ `expand_template_placeholders`（`$N`（**多位**）/ `$@` / `${N}` / `${N:-default}` / `$$`；未知 `$x` 与未闭合 `${` **原样保留**）+ `has_template_placeholder` | `include/agenticdsl/pdk/prompt_template.h`（**新增**） | `test_prompt_template`（10 例 / 43 断言） |
| 2 | 接线：chat 主路径实际调用的 `expand_prompt_template` 改用上述实现 ⇒ `/命令 args` 立刻获得新语义 | `pdk/chat_session/src/request_assembly.cpp` | 同上（AC 正例：`/review src/a.cpp` ⇒ `$1` → `src/a.cpp`） |
| 3 | **历史兼容**：`$ARGUMENTS` = **原始**串、**仅首个**替换；正文**无任何占位符** ⇒ 参数追加到末尾 ⇒ 既有模板展开结果**逐字节不变** | 同上 | **既有** core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp` 独立锁定（零回归证据） |

**落点理由**：放 **PDK 公开头**而非 contract 集 ⇒ ① 模板规范是**面向扩展作者**的 API
（与 `tool_macros.h` 同层）；② header-only ⇒ core / PDK / 插件任一层可用；
③ **不动 contract 清单**（`PDK_CONTRACT_DEPS` 16 头）⇒ 不触发 sync-pdk 的连锁。

**诚实边界**：① 「可扩展**目录来源**」属 **#56** 的范围（`discover_prompt_templates` 的目录
可扩展）—— 本项的展开入口本来就接受**外部传入的模板表** ⇒ 换目录来源不改展开逻辑；
② **有意的行为变化**：正文含 `$1`（新语法）时**不再**追加参数
（仓内**无**既有 `.hydraforge/prompts/` 模板 ⇒ 无实际影响；用 `$ARGUMENTS` 的既有模板不受影响）。

**覆盖计数**：#58 **❌→✅** ⇒ **O1 46**、加权 **50.0/70 = 71.4%**
（Phase 3 出口 ≥75% / O1 ≥53 仍未达成）。

---

## 二.18、Pi #56：资源发现目录可扩展（3.2b，2026-12-03）

**问题**：资源目录是**硬编码**的两级约定
（`<home>/.hydraforge/{prompts,skills}` + `<work_dir>/.hydraforge/{prompts,skills}`）
⇒ 宿主 / 插件**无法**把资源放到别处；用户想加一个模板目录**只能改代码**。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **公共约定**（新公开头，**header-only**）：`ResourceKind`（**开放枚举**）/ `ResourceRoot` / `parse_resource_roots`（`kind=path`、裸 path ⇒ 全部类别、未知 kind ⇒ 忽略）/ `resource_roots_from_env`（环境变量 `HYDRAFORGE_RESOURCE_DIRS`，**单一真源**） | `include/agenticdsl/pdk/resource_roots.h`（**新增**） | `test_resource_roots`（6 例 / 24 断言） |
| 2 | 发现函数支持追加目录（**additive** 选项字段，默认空 ⇒ 行为不变）；追加目录扫在默认目录**之后** ⇒ **同名时追加目录胜** | `pdk/chat_session/src/request_assembly.{h,cpp}` | 同上（优先级用例） |
| 3 | 宿主接线：`AgentConfig::resource_roots` + demo 用 `resource_roots_from_env()` 填充 ⇒ **用户只 export 环境变量即可扩展目录，不改代码**；demo 的「未知命令」提示路径用**同一批**目录 | `include/agenticdsl/pdk/chat_session.h` + `pdk/chat_session/src/chat_session.cpp` + `examples/pdk_chat_demo/main.cpp` | **真实进程 e2e**：`HYDRAFORGE_RESOURCE_DIRS=prompts=… ./pdk_chat_demo --mock --mode rpc` ⇒ `/rev src/a.cpp alice` 展开为「审查目标: src/a.cpp / 作者: alice」 |

**落点理由**：环境变量由**宿主**读、库保持确定性（输入决定输出）⇒
库函数不隐式 `getenv`（可测、可并行、不会在用户不知情时读目录）。

**诚实边界**：**themes 未实现** —— 本仓**没有** theme 的内容格式与消费者
（`grep theme` 在 src/include/pdk 零命中）⇒ 该类别**不存在**
（按 #35 / #41 同口径：无适用对象 ⇒ 不造死代码；**不声称已实现 themes**）。
机制已 **kind-可扩展** ⇒ 将来加 themes 只需「枚举加一项 + 一处扫描函数 + 一个内容格式定义」。

**覆盖计数**：#56 **🟡→✅** ⇒ **O1 47**、加权 **50.5/70 = 72.1%**
（Phase 3 出口 ≥75% / O1 ≥53 仍未达成）。

---

## 二.19、Pi #53：扩展事件目录与门控面（3.2b 第一段，2026-12-03）

**问题**：`IInteractionBus` 是**单向广播**（回调返回 `void`）⇒ 订阅方**无法影响执行**
（不能拒绝、不能改写、不能修剪上下文）；且「插件能订阅哪些主题」没有**机器可读目录**
⇒ 插件作者只能读源码猜主题名。⇒ 插件只能旁观，不能参与。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **contract 头**（新增，⇒ `PDK_CONTRACT_DEPS` 16 → **17** 头）：`extension_event_catalog()`（**目录单一真源**，15 个已接线主题 × 7 类别 × 通知/门控两类）+ `IExtensionRegistry`（订阅 / 退订 / 派发 / 上下文变换）+ canonical ABI `pdk_register_extension` | `include/agenticdsl/contract/iextension_registry.h` | `test_extension_registry`（12 例 / 48 断言） |
| 2 | **参考实现**：订阅表加锁；handler **锁外**调用（可再订阅不自锁）；**通知类异常 ⇒ fail-open**、**门控类异常 ⇒ fail-closed**（门控点不存在「插件抛异常就放行」的窗口） | `src/common/extensions/extension_registry.{h,cpp}` | 同上 |
| 3 | **loader 接线**：`set_extension_registry` + `dlsym("pdk_register_extension")` + 转发（**不自建 registry**，ADR-0069 §8.1）+ `any_loaded_plugin_exports_extension()` 自检 | `include/agenticdsl/plugin/plugin_loader.h` + `src/modules/plugin/plugin_loader.cpp` | `test_extension_registry_e2e`（真实 `.so`） |
| 4 | **harness 接线**：10 个派发点位（`session.start` / `input.received` / `turn.start` / `message.assembled`（门控）/ `model.selected` / `model.response` / `turn.decision`（门控）/ `tool.before_call`（门控，逐调用）/ `tool.after_call` / `session.end`） | `pdk/chat_session/src/agent_harness.{h,cpp}` + `chat_session.{h,cpp}` | `test_pdk_chat_session_extension_events`（4 例） |
| 5 | 两条能力：`transform_context`（请求发出前**就地**剔除消息 ⇒ 该消息**不出现在 provider 请求里**）；`tool.before_call` 门控（**阻断一次工具调用**，被拒调用仍回填错误结果 ⇒ 协议不断裂） | 同上 | 同上 |

**关键口径**：

- **目录只列已接线的主题** ⇒ 插件不会订阅到一个**永远沉默**的主题（扩展面最常见的假绿来源）；
  「计划中未接线」（`session.before_fork` / `_switch`）**不进目录**。
- **通知类的取消请求被丢弃** ⇒ 通知的语义是「知情」，不是「否决」；
  只有门控类能拒绝事件。
- **门控被拒时的行为**分两种：`message.assembled` / `turn.decision` 被拒 ⇒ 本次 run 以
  `stop_reason=error` + `error_code=ExtensionDenied` 结束；`tool.before_call` 被拒 ⇒
  **该调用**不进执行回路，但**仍占一个回填位**（`role:"tool"` 必须能回溯到请求它的
  assistant 消息 ⇒ 调用计数仍为 1）。
- **扩展通道 vs bus 通道是两套命名**（扩展 = **控制面**，同步、可拒绝；bus = **观测面**，
  异步、只读）⇒ 主题名必须能区分；**单点发射纪律未被违反**（两个通道的发射点是同一处代码）。
- **归属**：registry 由**宿主**拥有；demo 把**同一个**实例注入 loader（插件订阅）与
  chat 会话（派发点）⇒ 两侧是同一张表；卸载插件前 `clear()`（handler 是 `.so` 内的可调用体）。

**诚实边界**：

- 五类组合语义（通知/变更/链式/门控/覆盖）+ per-subscription 失败策略 + 语义文档
  ⇒ **#54**（下一段）；本段只落地「通知 / 门控」两类。
- 扩展可持久化自定义状态 ⇒ **#55**；统一注册对象（tool/command/provider/UI）⇒ **#52**。
- **hook / 扩展 handler 的并发契约无 ADR 归属**（与 hook 面同一问题）⇒ architect 待办
  （已登记在 `coding-agent-extension-surface`）；本段给出的是**可观测行为**（并行批次里
  handler 可能并发执行），不是契约。

**覆盖计数**：#53 **🟡→✅** ⇒ **O1 48**、加权 **51.0/70 = 72.9%**
（Phase 3 出口 ≥75% / O1 ≥53 仍未达成）。

---

## 二.20、Pi #54：扩展 handler 组合语义与失败策略（3.2b 第二段，2026-12-03）

**问题**：#53 落地后扩展面已能订阅与派发，但**多个 handler 订阅同一主题时怎么叠加**未定义
（谁赢？能否决？崩了放行还是拒绝？）⇒ 多插件场景下行为不可预测。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **两层模型**：主题级（`ExtensionEventKind` 通知/门控，**目录固定**）× 订阅级（`ExtensionHandlerKind` 五类，**每个订阅自己声明**） | `include/agenticdsl/contract/iextension_registry.h` | `test_extension_registry`（21 例 / 96 断言） |
| 2 | **五类组合语义**：通知（payload 改写**回滚**）/ 就地变更（**累积**）/ 链式（`chain_resolved` **认领** ⇒ 后续不执行）/ 门控（可否决）/ 覆盖（**最后一个实际写入者**胜出） | `src/common/extensions/extension_registry.cpp` | 同上（5 个用例各 1 条） |
| 3 | **逐订阅失败策略**（`ExtensionFailurePolicy`）：fail-open（跳过该 handler）/ fail-closed（门控类主题上**拒绝事件**；通知类主题上退化为「无效果」） | 同上 | 同上（3 个用例） |
| 4 | 规则集 **R1–R6**：R1 主题级否决权 / R2 订阅级组合 / R3 失败策略 / R4 链式认领 / R5 门控理由（**首条保留**、其余进 warnings）/ R6 **失败 handler 无效果**（已做改写回滚） | 同上 | 同上 |
| 5 | **语义规范文档**（新增）：两层模型 + 规则集 + 五类语义表 + 失败策略表 + **派发算法**（与实现逐条对应）+ 点位表 + 与 hook 面正交 + 并发说明 + 扩展作者示例 | `docs/specs/extension-events.md`（**新增**） | 文档存在性（人工核对；文档内小节与实现一一对应） |

**关键口径**：

- **两层正交**：主题级回答「这个点位**允许**被否决吗」，订阅级回答「同一主题上多个
  handler **怎么叠加**」。合成一层 ⇒ 要么任何插件都能在纯观测点位装否决器，要么
  一个主题无法同时存在「累积」与「最后胜出」两种诉求。
- **「覆盖」以「实际写入」为准**：什么都不做的 handler **不**抹掉前一个的改写
  ⇒ 「最后一个**写入者**胜出」比「最后一个**执行者**胜出」更符合直觉。
- **「通知」要回滚 payload**：否则「谁改了什么」取决于订阅顺序 ⇒ 不可预测。
- **失败策略逐订阅可配**（而非主题级）：插件作者可为某个订阅选 fail-open
  （只想记录不想阻断）；缺省由主题推导 ⇒ **#53 的行为逐字不变**。
- **R6（失败 handler 无效果）**：抛异常的 handler 已做的改写**回滚** ⇒ 「没有发生」。

**诚实边界**：

- **并发契约仍无 ADR 归属**（与 hook 面同一问题）：并行工具批次里 handler 可能并发执行
  ⇒ handler 须线程安全；本段给的是**可观测行为**，不是契约。
- 扩展可持久化自定义状态 ⇒ **#55**；统一注册对象（tool/command/provider/UI）⇒ **#52**。

**覆盖计数**：#54 **❌→✅** ⇒ **O1 49**、加权 **52.0/70 = 74.3%**
（Phase 3 出口 ≥75% / O1 ≥53 仍未达成）。

---

## 二.21、Pi #55：扩展可持久化自定义状态（3.2b 第三段，2026-12-03）

**问题**：扩展面已能订阅 / 改写 / 阻断，但扩展**没有任何自己的持久化**
⇒ 扩展每次运行都从零开始（记不住 todo / 计数 / 游标）⇒ 插件只能是「无状态反应器」。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | 契约：`IExtensionStateStore`（追加 / 按扩展 id 读 / 读全部）+ `IExtensionRegistry::extension_state()`（未注入 ⇒ nullptr ⇒ 扩展面**无状态能力**） | `include/agenticdsl/contract/iextension_registry.h` | `test_extension_state_store`（5 例 / 16 断言） |
| 2 | **落点 = 会话 entry 层**：写 ⇒ 追加一条 `type: "custom"` 的 entry（`meta` = `{extension_id, payload}`）⇒ **复用** ADR-0079 v1.3 D18 的 append-only entry + 表驱动投影（**不新造持久化**） | `src/core/extension_state_store.{h,cpp}`（**新增**；放 core 而非 common：它依赖 `SessionManager` ⇒ 放 common 会让 PDK .so 出现未定义符号） | 同上 |
| 3 | 读：沿当前分支的 entry 链（`build_context_entries(last_entry_id())`）过滤 `type == "custom"` + `extension_id` 匹配 ⇒ 按扩展 id 聚合（**追加顺序**）⇒ **重启后读回** | 同上 | 同上（「重启」= `open` + `load_jsonl`，与 `ChatSession::hydrate_from_resume` 同路径） |
| 4 | **不进模型上下文**：投影只放行消息类 entry ⇒ 扩展状态不污染模型对话 | 同上 | 同上（`project_context` 断言） |
| 5 | **投影对齐**：把 `custom` / `custom_message` 认作**已知** entry 类型（ADR-0079 v1.3 D18 的类型清单已含）⇒ 静默跳过，不再落进「未知 type ⇒ WARN」分支（否则每写一条扩展状态就产生一条**假告警**） | `src/core/session_manager.cpp::project_path` | 同上（无 WARN ⇒ 用例输出可判） |
| 6 | 宿主接线：会话就绪后创建 `ExtensionStateStore` 并注入扩展注册对象 | `examples/pdk_chat_demo/main.cpp` | demo 冒烟 |

**关键口径**：

- **为什么落会话 entry 层而不是另起状态文件**：另起文件 ⇒ 「状态在哪、怎么恢复、怎么和
  会话对齐」会有**两个答案**；落 entry 层 ⇒ 与会话同生命周期、复用既有 append-only 与投影。
- **为什么状态不进上下文**：与 `usage` / `compaction` 同口径（`custom` 类型存在的意义
  正是「不进上下文但可持久」）。
- **实现放 `src/core/`**：`ExtensionStateStore` 依赖 `SessionManager`（core 层符号）⇒
  放 `agenticdsl_common` 会让**链接 common 的 PDK .so** 出现未定义符号。

**诚实边界**：扩展状态**不跨会话**（与会话同生命周期）—— 「跨会话的扩展全局状态」
需另立设计（当前明确不做）。

**覆盖计数**：#55 **❌→✅** ⇒ **O1 50**、加权 **53.0/70 = 75.7%**
（**加权阈值 ≥75% 达成**；O1 门 ≥53 仍差 3：#52 / #57 / #67）。

---

## 二.22、Pi #52：统一注册对象（3.2b 第四段，2026-12-03）

**问题**：扩展面在「事件 + 状态」上已统一（`IExtensionRegistry` 一个对象），但**注册面**
仍分散在各面各自的 ABI：工具走 `pdk_register_tools`、命令**无 ABI**、provider 走
`pdk_create_llm_provider` ⇒ 插件要记**三套**注册方式，且**命令面根本注册不了**
⇒ 「进程内扩展模型」仍缺一个**统一 API 对象**。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **统一注册面**（`IExtensionRegistry` 新增 4 个方法，**带默认实现** ⇒ 无 ABI 破坏）：`register_extension_tool` / `register_extension_command` / `register_extension_provider` / `extension_provider_factory` | `include/agenticdsl/contract/iextension_registry.h` | `test_extension_registry`（25 例） |
| 2 | 工具注册**转发**宿主 `IToolRegistry`（与既有 `pdk_register_tools` **同一份存储** ⇒ 不是第二套工具表）；命令注册**转发**宿主 `ICommandRegistry` ⇒ **命令面 ABI 由此诞生**（此前无规范、无通路） | `src/common/extensions/extension_registry.{h,cpp}` | 同上 + E2E |
| 3 | provider 工厂按名存取（`ExtensionProviderFactory` 形态与 legacy `pdk_create_llm_provider` **刻意一致** ⇒ 迁移只改调用点） | 同上 | 同上 |
| 4 | `PluginLoader::create_llm_provider`：**统一路径优先**，未注册 ⇒ 回退 legacy 符号 ⇒ 两条路径**同一份语义**（按插件名取工厂），**不是两套存储** | `src/modules/plugin/plugin_loader.cpp` | E2E（探针工厂计数 +1 ⇒ 证明走统一路径） |
| 5 | 宿主注入转发目标（`set_tool_registry` / `set_command_registry`，**非拥有**）⇒ 归属规则仍是「宿主拥有、loader 只转发」（ADR-0069 §8.1） | 同上 + demo | 同上 |
| 6 | **装配顺序修正**：插件在**加载期**注册命令 ⇒ 命令注册表必须**早于插件加载**存在 ⇒ demo 把 `CommandRegistry` 提前构造，coordinator 晚些经**新增**的 `CommandRegistry::set_coordinator()` 注入 | `src/common/tools/command_registry.h` + `examples/pdk_chat_demo/main.cpp` | examples 44/44（demo 装配顺序回归） |

**关键口径**：

- **统一对象 = `IExtensionRegistry`**（不新建第 5 个 registry）：仓库已有 4 个名字带
  registry 的类型 ⇒ 再加一个 = 混淆源。
- **工具注册是转发不是复制** ⇒ 「两套工具表」的风险为零。
- **不用独立的 `pdk_register_commands` 符号**：那会多一套符号 + 实参转发 ⇒ 插件仍要记
  两套注册方式（正是 #52 要消灭的东西）。
- **agent 面不在本 change**：其签名归 **ADR-0053 §决策 3**（ADR-0069 §8.3 明文
  「不另写一份签名、不取代它」）⇒ 本 change **不动** agent 面。
- **UI 面 = 显式 N/A**：本仓**无 UI 扩展消费面**（`grep ui/panel/widget/status_line`
  在 contract / pdk / core 零命中）⇒ 按 #56（themes）同口径**不造死代码**；
  机制保持可扩展（加一类 = 加一个方法 + 宿主转发）。
- **未注入 ⇒ 注册被拒**（false）：静默丢 = 插件以为注册成功 ⇒ 运行时才炸。

**覆盖计数**：#52 **🟡→✅** ⇒ **O1 51**、加权 **53.5/70 = 76.4%**
（O1 门 ≥53 仍差 2：#57 / #67）。

---

## 二.23、Pi #57 残余：技能作用域（3.2c 收尾，2026-12-03）

**问题**：3.2c 已把 frontmatter 四键解析通了，`allowed-tools` 也只接到**执行期**
（子进程越权调用被拒）。但「**未列出的工具对模型不可见**」没做 —— 模型的声明集仍是全部工具，
技能对**搜索空间**的收窄为零（模型先看到、再决策、最后才在执行期被拒）。

| 件 | 内容 | 代码落点 | 守卫 |
|----|------|----------|------|
| 1 | **harness seam**：`SkillScopeResolver`（上一轮最后一次工具调用 ⇒ 当前作用域；`nullopt` = 无作用域） | `pdk/chat_session/src/agent_harness.h` | `test_pdk_chat_session_skill_scope`（5 例 / 24 断言） |
| 2 | **每轮应用作用域**：作用域外的**已注册**工具进 `ToolExposurePolicy::excludes` ⇒ **复用 1.4 机制**（不下发 / 不进索引 / 按名调用被拒），不另造可见性开关 | `agent_harness.cpp` | 同上（收窄 / 空作用域全隐藏 / 零回归） |
| 3 | **按名调用闸口**：`is_hidden_tool` 同时认**策略排除**（此前只认元数据 `kHidden`）⇒ 模型幻觉式点名被拒（按「未注册」回，不暴露「它被隐藏」） | `agent_harness.cpp` | 「作用域外按名调用被拒」用例（负向探针验证） |
| 4 | 技能条目携带 `allowed-tools`（**空列表 ≠ 未声明**） | `pdk/chat_session/src/request_assembly.{h,cpp}` | 同上 |
| 5 | **会话侧解析**：本仓的技能调用路径 = 模型读入 `SKILL.md` ⇒ 「文件读 + 路径命中某技能 location」时把该技能 `allowed-tools` 设为作用域（**粘性**；未声明 ⇒ 解除；`disable-model-invocation` 的技能不参与） | `pdk/chat_session/src/chat_session.cpp` | **会话 E2E**：读入后下一轮声明集只剩 `allowed-tools` |

**关键口径**：

- **可见性复用暴露度策略**（不新造开关）：`excludes` 的三处一致性（不下发 / 索引 / 按名拒绝）
  已由 1.4 统一过 ⇒ 这里只做映射。
- **harness 不判断「什么是技能」**：技能发现/覆盖规则是宿主概念（ADR-0090 的通用 turn 循环
  不该依赖 `request_assembly`）⇒ harness 只收作用域。
- **粘性**：读完技能后模型往往连续多轮只用该技能的工具；每轮重算会把作用域丢在第 2 轮。
- **启发式边界（诚实）**：「工具调用是文件读」按**元数据**判定（`read_only` + `domain ∈ {fs, file}`），
  退化才看名字（`read` / `*/read`）⇒ 自定义工具若以别的 domain 实现「读文件」**不会触发**作用域。
- **与执行期白名单的关系**：同一份 frontmatter，**两个消费面**（模型侧软约束 / 子进程硬约束），
  **不合并**。

**覆盖计数**：#57 **🟡→✅** ⇒ **O1 52**、加权 **54.0/70 = 77.1%**
（O1 门 ≥53 仍差 1：**#67**）。

---

## 三、覆盖率复算与 Phase 1 出口判据

**口径不变**（baseline §三）：✅ = 1，🟡 = 0.5，⚠ = 0。

| | ✅ | 🟡 | ❌ | ⚠ | 加权覆盖 |
|---|----|----|----|----|----------|
| 基线（2026-11-27） | 3 | 31 | 32 | 4 | 18.5/70 = 26.4% |
| **现状（2026-11-30，含 #34/#35/#39/#43/#4/#5/#6/#37/#38）** | **18** | **21** | **27** | **4** | **28.5/70 = 40.7%** |
| **现状（2026-12-01，+ Phase 2.0 的 #51）** | **19** | **21** | **26** | **4** | **29.5/70 = 42.1%** |
| **现状（2026-12-01，+ Phase 2.1 的 #7/#8/#9/#10/#62）** | **24** | **19** | **24** | **3** | **33.5/70 = 47.9%** |
| **现状（2026-12-01，+ Phase 2.2 的 #18/#19-#25/#27/#28/#30）** | **35** | **13** | **19** | **3** | **41.5/70 = 59.3%** |
| **现状（2026-12-01，+ Phase 2.1 尾巴的 #11/#12/#16/#17）** | **39** | **11** | **17** | **3** | **44.5/70 = 63.6%** |
| **现状（2026-12-01，+ Phase 3.1 前半的 #65/#66/#69/#70）** | **43** | **8** | **16** | **3** | **47.0/70 = 67.1%** |
| **现状（2026-12-02，+ Phase 3.1 后半的 #67/#68）** | **44** | **9** | **14** | **3** | **48.5/70 = 69.3%** |
| **现状（2026-12-03，+ Phase 3.2a 的 #36）** | **45** | **8** | **14** | **3** | **49.0/70 = 70.0%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #58）** | **46** | **8** | **13** | **3** | **50.0/70 = 71.4%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #56）** | **47** | **7** | **13** | **3** | **50.5/70 = 72.1%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #53）** | **48** | **6** | **13** | **3** | **51.0/70 = 72.9%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #54）** | **49** | **6** | **12** | **3** | **52.0/70 = 74.3%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #55）** | **50** | **6** | **11** | **3** | **53.0/70 = 75.7%** |
| **现状（2026-12-03，+ Phase 3.2b 的 #52）** | **51** | **5** | **11** | **3** | **53.5/70 = 76.4%** |
| **现状（2026-12-03，+ Phase 3.2c 的 #57）** | **52** | **4** | **11** | **3** | **54.0/70 = 77.1%** |
| **现状（2026-12-03，gap 复审后：#31 ⚠→✅、#50 ❌→🟡）** | **53** | **5** | **10** | **2** | **55.5/70 = 79.3%** |
| **现状（2026-12-04，新增 #71「会话树 UX」⇒ 分母 71）** | **53** | **6** | **10** | **2** | **56.0/71 = 78.9%** |
| **现状（2026-12-04，+ Phase 4.3 子项 tree UX 的 #71）** | **54** | **5** | **10** | **2** | **56.5/71 = 79.6%** |
| **现状（2026-12-04 二次口径变更：+K 组 #72–#81，且 5 条 ✅→🟡）** | **49** | **15** | **15** | **2** | **56.5/81 = 69.8%** |
| **现状（2026-12-05，+ Phase 4.2 的 #13/#45/#46/#47/#48/#50）** | **55** | **12** | **12** | **2** | **61.0/81 = 75.3%** |
| **现状（2026-12-05，+ Phase 4.1 的 #42 ❌→🟡，只完成全局部分）** | **55** | **13** | **11** | **2** | **61.5/81 = 75.9%** |
| **现状（2026-12-07，+ #63 🟡→✅，见下复算）** | **56** | **12** | **11** | **2** | **62.0/81 = 76.5%** |
| **现状（2026-12-07，+ Phase 4.3 的 #60/#61/#64 ❌→✅）** | **59** | **12** | **8** | **2** | **65.0/81 = 80.2%** |
| **现状（2026-12-08，+ Phase 4.4 的 #42 🟡→✅）** | **60** | **11** | **8** | **2** | **65.5/81 = 80.9%** |
| **现状（2026-12-09，+ #17 🟡→✅：思考级别变更落 entry）** | **61** | **10** | **8** | **2** | **66.0/81 = 81.5%** |
| **现状（2026-12-09，+ #35 🟡→✅：`tool.execution.update` + 真流式）** | **62** | **9** | **8** | **2** | **66.5/81 = 82.1%** |


> **2026-12-01 算术修正**：Phase 2.1 尾巴行此前记作 `45.0/70 = 64.3%`，与同一行的
> `39 ✅ / 10 🟡` 不自洽（`39 + 10×0.5 = 44.0`）。已改为 **62.9%**；Phase 2 出口判据
> （≥61% / O1 ≥39）结论不变。Phase 3.1 前半 +4 条（#65/#66/#69/#70）⇒ **46.5/70 = 66.4%**。
>
> **2026-12-02 算术**：Phase 3.1 后半（#67/#68）⇒ #68 ❌→✅（+1）、#67 ❌→🟡（+0.5）
> ⇒ `44 + 8×0.5 = 48.0` ⇒ **68.6%**，O1 **44**。
> ⚠️ **#67 记 🟡 的理由**：Pi 的 RPC 命令面是 **33 个命令**，本批只落地 **12 个**
> （提案 `coding-agent-interfaces` 的「最小命令集」）⇒ **部分具备，不是 ✅**。
> Phase 3 出口（≥75% / O1 ≥53）**尚未达成**。
>
> **2026-12-02 3.2a 算术**：#36 🟡→✅（+0.5）⇒ `44 + 1 + 7×0.5 = 48.5` ⇒ **69.3%**，O1 **45**。
> 余下 Phase 3 条目：#52/#53/#56/#57/#67（🟡）+ #54/#55/#58（❌）。
> ⚠️ 出口 O1 无缓冲：3.2 全做完且 #67 补齐 21 个 RPC 命令才刚好 53（见 roadmap §五 出口注）。
>
> **2026-12-03 算术订正（本表的 🟡/❌ 拆分与加权此前系统性偏低）**：
> 本表自「+ Phase 2.2」行起的 🟡/❌ 拆分**差一对**，根因是**两处条目归属误判**：
> (i) **2.2 行把 #18 重复计了一次** —— #18 在「2026-11-30」行已因「移出 Phase 1」做过
> **❌→🟡**，2.2 行又按 **❌→✅** 计入 ⇒ 该行 🟡 少 1 / ❌ 多 1；
> (ii) **2.1 尾巴行把 #11 / #16 当成 🟡** —— baseline 逐条状态是 **❌**（`#11` 技能注入、
> `#16` context_edit 在 2026-11-27 快照里都是 ❌）⇒ 该行 🟡 多 2 / ❌ 少 2。
> ⇒ **逐条复算（baseline 70 条 + as-built §二 的落地记录）后的正确值**：
> **订正后的现状**（2026-12-03，含 3.2b 的 #58 与 #56）= **47 ✅ / 7 🟡 / 13 ❌ / 3 ⚠ =
> 50.5/70 = 72.1%**，O1 **47**（O1 只数 ✅，不受 🟡/❌ 拆分影响）。
> **可审计的现状清单**（便于复核，不用重算）：
> 🟡 = `#47 #48 #52 #53 #57 #63 #67`（7）；
> ❌ = `#13 #26 #42 #45 #46 #49 #50 #54 #55 #59 #60 #61 #64`（13）；
> ⚠ = `#29 #31 #41`（3）；✅ = 其余 47 条。
>
> **2026-12-03（#53 落地后）**：#53 **🟡→✅** ⇒ **48 ✅ / 6 🟡 / 13 ❌ / 3 ⚠ =
> 51.0/70 = 72.9%**，O1 **48**。
> 现状清单更新：🟡 = `#47 #48 #52 #57 #63 #67`（6）；❌ 不变（13）；⚠ 不变（3）。
>
> **2026-12-03（#54 落地后）**：#54 **❌→✅** ⇒ **49 ✅ / 6 🟡 / 12 ❌ / 3 ⚠ =
> 52.0/70 = 74.3%**，O1 **49**。
> 现状清单更新：🟡 = `#47 #48 #52 #57 #63 #67`（6）；
> ❌ = `#13 #26 #42 #45 #46 #49 #50 #59 #60 #61 #64`（**12**，#54 移出）；⚠ 不变（3）。
>
> **2026-12-03（#55 落地后）**：#55 **❌→✅** ⇒ **50 ✅ / 6 🟡 / 11 ❌ / 3 ⚠ =
> 53.0/70 = 75.7%**，O1 **50**。
> 现状清单更新：🟡 = `#47 #48 #52 #57 #63 #67`（6）；
> ❌ = `#13 #26 #42 #45 #46 #49 #50 #59 #60 #61 #64`（**11**，#55 移出）；⚠ 不变（3）。
> ⇒ **加权阈值（≥75%）达成**；O1 门（≥53）仍差 3 条（#52 / #57 / #67）。
>
> **2026-12-03（#52 落地后）**：#52 **🟡→✅** ⇒ **51 ✅ / 5 🟡 / 11 ❌ / 3 ⚠ =
> 53.5/70 = 76.4%**，O1 **51**。
> 现状清单更新：🟡 = `#47 #48 #57 #63 #67`（5）；
> ❌ = `#13 #26 #42 #45 #46 #49 #50 #59 #60 #61 #64`（11）；⚠ 不变（3）。
> ⇒ O1 门（≥53）仍差 **2** 条（#57 / #67）。
>
> **2026-12-03（#57 落地后）**：#57 **🟡→✅** ⇒ **52 ✅ / 4 🟡 / 11 ❌ / 3 ⚠ =
> 54.0/70 = 77.1%**，O1 **52**。
> 现状清单更新：🟡 = `#47 #48 #63 #67`（4）；
> ❌ = `#13 #26 #42 #45 #46 #49 #50 #59 #60 #61 #64`（11）；⚠ 不变（3）。
> ⇒ **加权阈值（≥75%）达成**；O1 门（≥53）仍差 **1** 条（**#67**）。
>
> **✅ 2026-12-03 作者裁决（#67 口径）**：记 **🟡** —— 只认命令面 **22/33** 实做，
> **11 条显式 N/A 不计覆盖**（逐条理由见 `docs/research/2026-12-03-pi-rpc-command-inventory.md`）。
> ⇒ **Phase 3 出口 O1 门（≥53）未达成，差 1 条**；加权门（≥75%）**已达成**。
> 后续路径：① 从 Phase 4 取 1 条转 ✅（`#47` / `#48`，属范围扩展）；② 调出口阈值（需 architect）。
> **对出口判据的影响**：加权阈值（≥75%）**两种口径都过**（订正后 70.0% → 3.2 全做完 77.1%）；
> **O1 门（≥53）的结论不变**：3.2 全做完（#52–#58 共 7 条全 ✅）⇒ O1 **52**；
> 再加 #67 记 ✅ ⇒ O1 **53** ⇒ 出口达成 ⇒ **裁决请求不变**（见 roadmap §十）。
>
> **✅ 2026-12-03 复审订正（gap 重新调研后）：O1 = 53 ⇒ Phase 3 出口达成。**
> 复审（`docs/research/2026-12-03-pi-gap-reaudit.md`）逐条核对了 70 条的现状，发现**两处记账偏差**
> （**不是**新增实现，而是**已落地的能力没被记进 ✅**）：
> - **#31 ⚠ → ✅**：基线 #31 的差距写「需核实是否丢历史」—— 已核实并关闭：重写式
>   `SessionManager::compact()` **退役**（抛错），压缩改为**追加** `compaction` entry + 投影
>   ⇒ **原始 entry 永不改写**（ADR-0079 v1.3 D15 / INV-1；见 §二.4）。
> - **#50 ❌ → 🟡**：`model_change` entry 已把 **provider + model** 持久化进**会话分支**
>   （`session_manager.cpp:733-739` + 生产写入方 `chat_session.cpp:1922-1931`）⇒「模型选择状态随分支保存」
>   这一半已落地（与 #17 同源），缺的只是「路由 state / 物理派发结果」⇒ 按 Pi 判据仍非 ✅，但**不应记 ❌**。
> ⇒ **现状 = 53 ✅ / 5 🟡 / 10 ❌ / 2 ⚠ = 55.5/70 = 79.3%**，**O1 = 53**。
>
> **2026-12-04 口径变更（新增 #71 ⇒ 分母 70 → 71）**：作者裁定在 baseline 补 1 条
> **「会话树 UX」**（Pi 的 `/tree` / `/fork` / `/clone` **命令语义**此前不在 70 条机制清单内 ⇒
> 覆盖率口径**看不到**这块缺口；机制层 #14/#15/#16/#28 已 ✅，但**命令语义三处不符**，
> 详见 §三.2 的 #71 行与 §四.1）。
> ⇒ **现状 = 53 ✅ / 6 🟡（含 #71）/ 10 ❌ / 2 ⚠ = 56.0/71 = 78.9%**，**O1 = 53**（不变）。
>
> **2026-12-04（晚）Phase 4.3 子项 tree UX 落地 ⇒ #71 🟡 → ✅**：`/tree <id>` 真切枝
> （接 `switch_branch_with_summary()`，此前 `(void)match;` ⇒ 该方法**零调用方**）+
> `/tree <user msg>` 回填 follow-up 并由下一轮首条 user 消息触发建分支；
> `/fork` 改为 **Pi 语义（派生新会话）**、会话内开分支改名 `/branch`（`session/new_branch`）；
> `/clone` 改为**只拷 active branch**（`SessionManager::export_branch_to_session`）。
> 守卫 = `test_session_tree_commands`（16 例 / 80 断言，含 5 次负向探针验证）。
> ⇒ **现状 = 54 ✅ / 5 🟡 / 10 ❌ / 2 ⚠ = 56.5/71 = 79.6%**，**O1 = 54**。
> ⚠️ **Phase 3 出口判定仍不变**（出口按当时的 53/53 判；本条只提高现状值）。
> ⚠️ `/tree` 的**交互式选择器**仍是降级实现（参数式 `当前`），留 `session-tree-tui`。
>
> **2026-12-04（二次复核）分母 71 → 81**：作者裁定按穷举底重扫 Pi 的能力面，补入 **K 组
> #72–#81**（斜杠命令 / CLI 参数 / 会话管理命令 / 导出分享 / 用户 `!` bash / agent 级重试 /
> 设置面 / 键位面 / 主题与终端显示 / 扩展 UI），并**同批订正 5 条「部分达成却记 ✅」**
> （#17 无 thinking level entry · #33 暴露度 4/5 档 · #35 无 `tool.execution.update` ·
> #52 扩展 UI 零实现 · #53 事件面不「完整」）；`#67` 的 11 条 N/A 按作者裁定拆成
> **5 无对象 + 6 未实现**（未实现者与 #75/#76 同源）。
> ⇒ **现状 = 49 ✅ / 15 🟡 / 15 ❌ / 2 ⚠ = 56.5/81 = 69.8%**，**O1 = 49**。
> ⚠️ 这是**口径修正**（此前把「本仓未实现」按「不适用」计入 ✅），不是能力退化。
> ⚠️ **2026-12-09 更新**：上面点名的 5 条里，**#17 已闭合**（思考级别 entry 落地 ⇒ 🟡→✅）、
> **#35 已闭合**（`tool.execution.update` + 真流式生产者 ⇒ 🟡→✅）
> ⇒ 现状 **62 ✅ / 9 🟡 / 8 ❌ / 2 ⚠ = 66.5/81 = 82.1%**，**O1 = 62**（见 §三.2 汇总表最后一行）。
> ⚠️ K 组**未排期**（roadmap §六「K 组」段）：K2/K3 部分已由 Phase 3 的 CLI/RPC 面顺带覆盖。
> ⚠️ **Phase 3 出口结论不变**（加权 78.9% ≥ 75% ✓；O1 53 ≥ 53 ✓）—— 分母变化不改变两个门禁的判定。
> ⚠️ 全库可计上限 = **76/81 = 93.8%**（不采用 3 + ⚠ 2 ⇒ 81−5）；Phase 4 的**剩余 11 条**全 ✅ ⇒
> **O1 = 60 / 加权 65.5/81 = 80.9%**（Phase 4 出口阈值已由 ≥88% 下调为 **≥80% / O1 ≥60**，作者 2026-12-04；K 组 #72–#81 不计入 Phase 4 出口）。
> ⇒ **Phase 3 出口两个门禁同时达成**（加权 79.3% ≥ 75%；O1 53 ≥ 53）⇒ **出口达成**，
> 且**与 #67 的口径无关**（#67 仍记 🟡，作者 2026-12-03 裁定不变）。
> ✅ **作者 2026-12-03 确认「Phase 3 出口达成」**（出口四判据：加权 ✓ · O1 ✓ · 验收任务
> print/json/rpc + 「插件能阻断一次危险工具调用」✓（objective §6.2 P2）· 回归（插件 ABI 不变 +
> 既有 12 个 `.so` 可加载）✓）。
> ⚠️ 口径提醒：O1 = 53 **依赖本轮两处记账修正**（历史漏记），引用时须与
> `docs/research/2026-12-03-pi-gap-reaudit.md` 一并引用。
> ⚠️ 逐条状态与证据见 **§三.2 逐条矩阵**；缺口的归属见 **§四.1**。
> 📄 **Phase 3 收口记录**：`docs/architecture/2026-12-04-pi-alignment-phase3-closure.md`
> （出口四判据 + 9 个已归档 change + 质量债 + Phase 4 指向）。

Phase 1 的 16 条里 **#18 已移出**（归 Phase 2/2.2）⇒ 现 15 条，**全部转为 ✅**
（#1 #2 #3 #4 #5 #6 #32 #33 #34 #35 #37 #38 #39 #40 #43）。基线加权 5.5 → 现状 **15.0**（+9.5）。
> **范围调整**：#18 已于 2026-11-30 移出 Phase 1（归 Phase 2 的 2.2）⇒ **Phase 1 现为 15 条**，
> 出口 O1 门相应改为 **≥ 18**（见 roadmap 1.3 / Phase 1 出口表）。

**出口判据对照**（roadmap §三「Phase 1 出口」）：

| 判据 | 阈值 | 实际 | 结论 |
|------|------|------|------|
| 加权覆盖率 | ≥ 39% | **40.7%** | ✅ 达成 |
| O1（✅ 累计） | **≥ 18**（#18 已移出 Phase 1，见 roadmap 1.3 的范围调整） | **18** | ✅ 达成 |
| 验收任务（三步工具链，turn ≥ 3） | objective §六.1 | **2026-11-30 实跑通过**（`scripts/acceptance/phase1-coding-agent.sh`，DashScope qwen-plus）：`turns=6 / settled / 9 次工具调用 / tokens=11673 / DONE.txt 含 FIXED / 验收侧 ctest 通过` —— 7/7 判据 | ✅ **达成** |
| 回归 | ctest 不降 | 279/279 PASS（`-E test_skill_interpreter`；该 binary 为已知高负载 flaky） | ✅ |
| 新增 case | ≥ 12（真实 LLM ≥ 2） | mock 侧远超（Phase 1 新增 30+ 例）；**真实 LLM = 2**（`tests/test_pdk_chat_session_harness_real_llm.cpp`，标签 `must_realllm`；qwen-plus 实测：无工具 `turns=1`／带工具 `turns=2 + tool_calls=1 + settled`） | ✅ |

> **结论：Phase 1 出口五项判据全部达成**（18 ≥ 18；40.7% ≥ 39%；验收任务（objective §六.1）真跑通过；
> 回归不降；新增 case 的**真实 LLM 用例 = 2**）。上一版唯一未满项已于 2026-12-01 关闭（见 §三.1）。

## 三.1 出口剩余项（诚实边界）

**2026-12-01：无剩余项。** 上一版唯一未满项「真实 LLM 的 ctest case ≥ 2」已由
`2026-11-30-phase1-real-llm-ctest` 关闭：

| 项 | 状态 | 说明 |
|---|---|---|
| 真实 LLM 的 ctest case ≥ 2 | ✅ | `tests/test_pdk_chat_session_harness_real_llm.cpp`（`must_realllm`）2 例：① turn 循环（`turns` = provider 响应次数、`settled`、usage > 0、未声明工具时 `tools` 为空）；② 工具协议（声明集带完整 `input_schema` 下发；模型调用后 `role:"tool"` 回填下一轮）。helper 新增 `HYDRAFORGE_REAL_LLM_PROVIDER`（**qwen 仅显式 opt-in，不进隐式链**）。实测 qwen-plus：case 1 `turns=1`；case 2 `turns=2 / tool_calls=1 / settled` |


---

## 三.2 逐条状态矩阵（70 条，2026-12-03 复审后）

> **为什么新增**：此前只有 **Phase 1 的 16 条**有逐条表（§二），其余条目只有**批次级**落地记录
> （且写成 `#19-#25` 这样的区间 ⇒ 机检查不到）⇒ 覆盖率无法**逐条机判**、缺口的**归属**也只散在
> roadmap §9.1。本表是 70 条的**唯一逐条权威**：状态 + 证据 + 归属。
> 复审过程与逐条取证见 `docs/research/2026-12-03-pi-gap-reaudit.md`。
> **基线列** = 2026-11-27 冻结快照（`docs/research/2026-11-27-pi-capability-baseline.md` §二）。

| # | 机制 | 基线 | 现状 | 证据 | 归属 / 差距 |
|---|------|------|------|------|-------------|
| 1 | turn = 一次 assistant 响应 + 派生 tool call/result | ❌ | **✅** | `agent_harness.cpp:296-297`, `:338-381` | — |
| 2 | run 可含多个 turn | ❌ | **✅** | `agent_harness.cpp:242-249`（`max_turns` 循环） | — |
| 3 | 独立「已静止」终态 | 🟡 | **✅** | `agent_harness.cpp:322`（`stop_reason="settled"`）+ `harness.run.done` | — |
| 4 | `turn_start/end` 事件，end 带 message + toolResults | 🟡 | **✅** | `harness.turn.end` 载荷 = turn+decision+text+tool_results；`test_agent_harness` `[pi-4]` | 摘要不含完整工具输出 |
| 5 | steering / follow-up 双队列 | 🟡 | **✅** | `set_steering_source`（turn 边界注入）+ chat 队列；`test_agent_harness` `[pi-5]` | follow-up 不在 run 内注入 |
| 6 | 中止 run 且把排队消息回吐 | 🟡 | **✅** | `set_pending_snapshot` → `pending_messages`；`[pi-6]` | — |
| 7 | 请求四要素（prompt + branch + 工具声明 + 模型设置） | 🟡 | **✅** | §二.2 + ADR-0091 V10（声明集唯一入口） | — |
| 8 | system prompt 分段 + 增量补丁 | ❌ | **✅** | `request_assembly.h:40,62`（`SystemPromptSections` / `apply_patch`） | — |
| 9 | 上下文文件发现（AGENTS.md 等） | ❌ | **✅** | §二.2 + `test_pdk_chat_session_request_assembly`（20 例） | — |
| 10 | `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加 | 🟡 | **✅** | §二.2 | — |
| 11 | 技能只注入 name/description/path | ❌ | **✅** | §二.5 + §二.14（四键 frontmatter）+ §二.23（作用域） | — |
| 12 | prompt 模板在 user message 构造前展开 | 🟡 | **✅** | §二.5 + §二.17（`$N`/`$@`/`${N:-default}`/引号） | — |
| 13 | 多模态：文件 / 图片 / 粘贴 / shell 输出进消息 | ❌ | **✅**（2026-12-05） | `llm_protocol.h`（`ContentBlock{type=text/image}` + `ChatMessage::content_blocks`，additive）+ `src/common/llm/multimodal.h`（4.5 MiB **解码后字节**上限 / base64 `(len*3)/4` 减 `=` 填充 / 远程 URL 豁免本地字节 / OpenAI `content: [...]` 编码）+ `cloud_adapter.cpp`（前置校验 ⇒ 超限**不发请求**；无块 ⇒ 字符串路径**逐字节不变**）+ 本地 `http_adapter` 含块 ⇒ 可读拒绝；守卫 `tests/test_multimodal_input.cpp`（5 例 / 27 断言，2 次负向探针） | **只做图片块**（文件 / 粘贴 / shell 输出以文本块承载）；**不缩放、不校验像素**（交 provider 400 透传，design D6） |
| 14 | append-only JSONL 树，entry 有 id/parentId | ✅ | **✅** | `src/core/session_manager.h` | 基线已 ✅（无工作项） |
| 15 | 上下文仅由 active branch 重建 | ✅ | **✅** | `build_context_entries()` + `test_session_build_context` | 基线已 ✅（无工作项） |
| 16 | `context_edit`：改未来上下文 | ❌ | **✅** | §二.5（只改投影，INV-3）+ `edit_context()` | — |
| 17 | 模型/思考级别变更落 entry | 🟡 | **✅** | §二.5（`set_model()` → `model_change` entry）+ `set_thinking_level()` → `thinking_level` entry（**2026-12-09**） | **2026-12-09 闭合**：思考级别**运行期可设**（`ChatSession::set_thinking_level` → `AgentConfig` → `HarnessConfig` → `TurnRequest::thinking_level` → `TurnProviderAdapter` → `params.thinking_level`）**且**落一条 `thinking_level` entry（可读名载荷、不进上下文、登记为已知类型）。守卫：`test_pdk_chat_session_compaction`（2 例）+ `test_session_compaction_entries`（1 例）+ `test_llm_tool_protocol`（3 例）。⚠️ 原按「无对象」记 ✅、2026-12-04 改记未实现 ⇒ 现按**已实现**记 ✅ |
| 18 | 「不进上下文但计统计」的 usage entry | ❌ | **✅** | §二.4（`append_usage_entry()` + 2026-12-02 生产写入方）+ `test_usage_entry_persistence` | — |
| 19 | 阈值：`contextTokens > contextWindow - reserveTokens` | 🟡 | **✅** | `chat_session.cpp:1772`（显式覆盖优先，否则 contextWindow − reserve）+ `model_catalog.h:131` | — |
| 20 | 三处检查点（工具批次后 / 新 prompt 前 / run 后溢出恢复） | 🟡 | **✅** | §二.4（chat 两处 + turn 边界 + `finish_reason=length` 恢复） | — |
| 21 | 跳过条件（批次终止且无排队） | ❌ | **✅** | `chat_session.cpp:1764/1765/1784`（未启用 / 无会话 / 未过阈值 ⇒ `return 0`） | — |
| 22 | 切点算法（尾部累计 + 白名单 + 禁止切在 toolResult） | 🟡 | **✅** | `src/core/compaction.cpp:85-107` + `test_compaction_cut_point`（9 例） | — |
| 23 | 压缩产物为可持久 entry | 🟡 | **✅** | `append_compaction_entry()` + 投影 + `test_session_compaction_entries`（18 例） | — |
| 24 | 迭代压缩从上轮 `firstKeptEntryId` 起算 | ❌ | **✅** | `chat_session.cpp:1840-1848`（迭代从上一轮 `first_kept_entry_id` 起算 ⇒ 切点单调后移） | — |
| 25 | 压缩边界带 system prompt / 工具 checkpoint | ❌ | **✅** | `session_manager.cpp:718`（`system_message`）+ `compaction.cpp:101-103`（tool 边界保护） | — |
| 26 | 超长单条 user span 双摘要合并 | ❌ | **❌（不采用）** | `context_compactor.cpp:93-111` 无该路径 | **明确不采用**（baseline §三.1 / roadmap §9.2） |
| 27 | overflow/length 恢复有序流程 | ❌ | **✅** | `agent_harness.cpp:610`（`stop_reason="length"`）+ `chat_session.cpp:812`（一次压缩重试） | — |
| 28 | 分支摘要（换枝时摘要弃枝） | ❌ | **✅** | §二.4（`switch_branch_with_summary()`） | `/tree` 交互触发点仍是 stub |
| 29 | 摘要关闭 prompt-cache 写入 | ⚠ | **⚠** | 无 prompt cache 机制（`cache_control`/`cache_creation` 零命中） | 无机制 ⇒ 该约束**无对象**（不计分） |
| 30 | 压缩可被拦截 / 取消 / 替换 | 🟡 | **✅** | `chat_session.cpp:1802/1893/1738`（`context.compact.before` / `.success` / `.failed`） | — |
| 31 | 压缩不删除原始 entry | ⚠ | **✅**（2026-12-03 复审订正） | `session_manager.cpp:665-678`（重写式 `compact()` **退役抛错**）+ `:707-720`（追加）+ 投影 ⇒ **原始 entry 永不改写**（ADR-0079 v1.3 D15 / INV-1）；守卫 `test_session_manager_preconditions.cpp:135` | — |
| 32 | 注册集合 ≠ 声明集合；活动集可变 | 🟡 | **✅** | `tool_declarations.h::build_tool_declarations` + 每轮重算 + 激活集（`agent_harness.cpp:269-272`） | — |
| 33 | 暴露度分层（direct/model-only/codemode/deferred/hidden） | ❌ | **🟡** | `execution_policy.h:81` = `kDirect`/`kDeferred`/`kHidden`/`kModelOnly` + `tool_declarations.h` 分档记账 | **2026-12-04 订正**：**4/5 档** —— 缺 `codemode` 档（与 #41 codemode ⚠ 同源；Pi 的 `codemode` 暴露 = 「只对 codemode 脚本可见，不向模型声明」） |
| 34 | 参数 JSON Schema 校验 + 宽松强制转换 | 🟡 | **✅** | `coordinator_backend.{h,cpp}`（chat 主路径执行后端）+ `test_coordinator_backend`（5 例） | — |
| 35 | 工具生命周期 start/update/end，每条必有 end | 🟡 | **✅** | 执行回路 + `ExecutionEndGuard`（每条必有 end ✅）+ `tool.execution.update`（2026-12-09：`ToolCoordinator` / 执行回路同源发射；`shell/exec` 逐块推送） | **2026-12-09 闭合**：change `2026-12-09-tool-execution-update-streaming`；守卫 `test_tool_stream_update` 7 cases / 47 assertions（AC-3/7/9 加载真实 `libShellTools.so`）+ AC-4/AC-5 突变体探针。`update` **不进** session jsonl（ADR-0068 附录 A v2.2） |
| 36 | 调用前可 block/改参，结果可改 | 🟡 | **✅** | §二.9（3.2a hook 通路）+ ADR-0091 §二.7.2 H1–H7（并发契约） | — |
| 37 | 结果结构：content blocks + details + isError + usage | 🟡 | **✅** | `tool_result.h`（`usage`/`details` 末尾追加）+ `tool_call_executor.h` 提升 | 不采用 Anthropic content blocks |
| 38 | 嵌套工具调用（链 ID / usage 累加） | 🟡 | **✅** | `tool_chain.h`（thread-local Scope）+ `test_tool_result_chain` | — |
| 39 | 输出截断契约（行/字节上限 + 落盘路径） | 🟡 | **✅** | `tool_output_truncation.h`（50KB / 2000 行）+ `test_tool_output_truncation`（7 例） | — |
| 40 | 工具搜索（发现未声明工具并激活） | ❌ | **✅** | `agent_harness.cpp:78-136`（关键词打分）+ `:327-336`（按名激活） | — |
| 41 | 脚本化调用层（codemode） | ⚠ | **⚠** | DSL 图为等价物（`docs/specs/dsl.md:778-834` `tool_call` 节点） | **范式差异**（非缺失，不计分） |
| 42 | MCP（stdio / streamable HTTP，`mcp__server__tool`） | ❌ | **✅**（2026-12-05 全局 + 2026-12-08 项目级） | `src/common/mcp/`：`mcp_client.cpp`（握手 `initialize`→版本校验→`notifications/initialized`，只支持 `2025-11-25`）+ `mcp_stdio_transport.cpp`（**换行分帧**、posix_spawn、单行上限、SIGPIPE 免疫）+ `mcp_http_transport.cpp`（单端点逐条 POST、SSE/单 JSON/数组三形态、`Mcp-Session-Id` 回带、404 重握手一次、3xx 拒绝）+ `mcp_tool_naming.cpp`（`mcp__<server>__<tool>` + FNV-1a 稳定 hash）+ `mcp_registry.cpp`（进**宿主** `IToolRegistry`，`exposure=kModelOnly`）+ `mcp_config.cpp`（`~/.hydraforge/mcp.json`）+ `mcp_manager.cpp`（并发拉取 + 全局预算）。守卫 8 binary / **122 cases / 703 断言**（逐个实测累加）+ 72 次负向探针拦住（另 1 次如实记为**不可探**）+ TSan 定向 8 binary 0 warning | **只完成全局配置那一段** ⇒ 不记 ✅：项目级 `.hydraforge/mcp.json` 属 **4.4**（依赖 4.3 项目信任 ⇒ 被 D4 门禁挡住）。**显式不做**：resources/prompts/sampling/elicitation/roots、legacy HTTP+SSE transport、GET 监听 / DELETE 终止、「可信 server」标记。⚠️ demo 侧审批门为空 ⇒ MCP 工具在 demo 路径上**默认拒绝**（接交互式审批属 D4 未签批）。**4.4 补上项目级**：`mcp_config.cpp` 的 `project_mcp_config_path` / `load_project_mcp_config_file` / `merge_mcp_configs`（`<项目根>/.hydraforge/mcp.json`，**仅项目被信任时加载**；同名项目级**整条覆盖** + 异名并集 + 被取代名字点名打印；相对 `command`/`cwd` 按**项目根**解析）；守卫 `tests/test_mcp_project_config.cpp`（8 cases）+ `examples/.../test_mcp_project_config_e2e.cpp`（5 cases，真进程） |
| 43 | 工具注解（readOnly/destructive/idempotent/openWorld） | 🟡 | **✅** | `execution_policy.h`（末尾 4 注解）+ pdk fs/shell 7 工具逐个声明 + `test_tool_annotations` | **不下发到模型**（OpenAI/DeepSeek 无该字段） |
| 44 | provider 抽象 + 认证优先级 | ✅ | **✅** | `llm_types.h` + `LLMProviderFactory` | 基线已 ✅（无工作项） |
| 45 | 思考级别一等公民（off..max，按模型裁剪） | ❌ | **✅**（2026-12-05） | `model_catalog.h`（`ThinkingLevel{off,low,medium,high}` + `ModelDescriptor::thinking_levels` + `thinking_request_fields` **四态**）+ `LLMConfig::thinking_level` + `cloud_adapter` 按映射下发（`kUnsupported` / `kUnknownProvider` ⇒ **不下发 + WARN 三要素**）+ 裁剪 **fail-fast 两态可读错误**（支持集合不含 / 未收录）；守卫 `tests/test_model_catalog.cpp` + `tests/test_model_thinking_level.cpp`（7 例 / 51 断言） | 只 **4 档**（Pi 的 `max` 未纳入；目录只对**可核验**的推理模型声明档位 ⇒ 不编造厂商能力）；Anthropic 原生 `thinking.budgetTokens` 未做（本仓走 OpenAI 兼容 adapter） |
| 46 | 按思考级别配置采样 | ❌ | **✅**（2026-12-05） | `ModelDescriptor::sampling_by_level`（目录声明）+ `src/common/llm/request_options.h` **四档单点**解析（请求覆盖 > 级别覆盖 > legacy 字段逐字 > 模型默认）+ legacy 非默认且被覆盖 ⇒ **WARN**；守卫 `tests/test_model_thinking_level.cpp` | 第 4 档（模型默认）当前**惰性**（目录未预置 per-model 默认采样 ⇒ 等价 legacy 默认）；`max_output` 是输出上限、**不是**默认采样值 |
| 47 | 虚拟模型路由（选择 → 派发） | 🟡 | **✅**（2026-12-05） | `src/common/llm/routing_provider.{h,cpp}`（`RoutingProvider` 装饰器：虚拟 id → **可服务候选过滤** → `IModelRouter::route()` → 改写 `params.model` 再派发；`RoutingOutcome{virtual_model, physical_model, reason, state}`）+ `provider_wrapper.h` 两段式 `{validate, wrap}` + `engine.set_provider_wrapper`（**构造函数 / set_llm_provider 两处装配点都覆盖**）+ demo 经 `model_router/*` **工具**适配（`examples/pdk_chat_demo/tools/tool_model_router.*`，**不** include 插件内部头）；守卫 `tests/test_model_virtual_routing.cpp`（20 例 / 89 断言）+ `examples/pdk_chat_demo/tests/test_tool_model_router.cpp`（3 例 / 9 断言） | `reason` 只 `user` / `direct`（`continuation` / `retry` 需 harness 传 additive 提示）；**L1→L3 依赖漂移**（`routing_provider.h` include `agenticdsl/pdk/model_router.h`，需 architect 裁定下沉 contract）；策略等值排序非 stable（tie-break 待独立 change） |
| 48 | 选择与派发分离记录（assistant 记实际物理模型） | 🟡 | **✅**（2026-12-05） | **五跳**：`GenerationResult.routing` → `TurnResponse.routing`（`TurnProviderAdapter` **一行整体拷贝** ⇒ 漏拷结构上不可能）→ `HarnessRunResult.routing` → assistant `ChatMessage.model`（**含折叠路径重建的那条**）→ `ChatResult.routing` → 会话 jsonl 的 assistant `model` 键 + usage entry 的 `physical_model` / `routing` + `model.response` 载荷 additive；**压缩阈值改用实际物理模型**（`last_physical_model_`）；守卫 `examples/pdk_chat_demo/tests/test_model_physical_observability.cpp`（6 例 / 43 断言：含 real adapter 逐字段拷贝 + legacy 无 model） | legacy `loop/run` 路径不携带 `TurnResponse` ⇒ **不写** model（§四.2）；`req.params.model` 为空 ⇒ 不记录（与「未装配」同口径但成因不同） |
| 49 | 缓存友好（continuation 用 previous / retry 用 failed） | ❌ | **❌（不采用）** | 无 prompt cache 协议接线（`cache_control`/`previous_response_id` 零命中） | **明确不采用**（baseline §三.1 / roadmap §9.2） |
| 50 | 路由状态持久化在会话分支 | ❌ | **✅**（2026-12-05） | `model_change` entry（provider + model）+ **本轮新增** usage entry 的 `meta.physical_model` / `meta.routing{virtual_model, reason, state}`（生产写入方 = `chat_session.cpp` 的每轮落盘处）⇒ 路由结果与模型选择同属会话**分支链**的 append-only entry；守卫 `test_model_physical_observability` 第 4 例（断言 entry 内容与 `meta` 嵌套形状） | 换枝可见性由 entry 归属保证（本期**未**单独构造换枝场景断言） |
| 51 | 按实际物理模型计算窗口 / 压缩阈值 | ❌ | **✅** | `model_catalog.h:54,131`（`context_window` + `compaction_threshold_tokens()`） | — |
| 52 | 进程内扩展模型（tool / command / provider / UI） | 🟡 | **🟡** | §二.22（统一注册对象 `IExtensionRegistry`：tool / command / provider 三面 ✅） | **2026-12-04 订正**：**UI 面零实现**（`ctx.ui` / `registerMessageRenderer` / `registerEntryRenderer` / `registerShortcut` / `registerFlag` 全零命中）⇒ 3/4 面；原按「显式 N/A」记 ✅ 现改记未实现（#81 单独承载该面） |
| 53 | 完整生命周期事件面（目录 + 门控） | 🟡 | **🟡** | §二.19（**15 主题**目录 + `transform_context` + `tool.before_call` 门控） | **2026-12-04 订正**：目录与门控机制 ✅，但「**完整**」过强 —— 缺 `session_before_tree` / `session_tree` / `session_compact` / `session_compact_failed` / `session_info_changed` / `tool_search` / `user_bash` / `agent_settled` / `models` / `resources_discover` |
| 54 | handler 组合语义（通知/变更/链式/门控/覆盖） | ❌ | **✅** | §二.20 + `docs/specs/extension-events.md`（R1–R6） | — |
| 55 | 扩展可持久化自定义状态 | ❌ | **✅** | §二.21（会话 `custom` entry + 重启读回） | 不跨会话 |
| 56 | 资源发现可扩展（skills/prompts/themes 路径） | 🟡 | **✅** | §二.18（`resource_roots.h` + `HYDRAFORGE_RESOURCE_DIRS`） | themes 类别不存在（显式 N/A） |
| 57 | Agent Skills 规范（frontmatter，按需全文） | 🟡 | **✅** | §二.14（四键）+ §二.23（技能作用域 ⇒ 未列工具对模型不可见） | — |
| 58 | prompt 模板规范（`$1`/`$@`/默认值/引号） | ❌ | **✅** | §二.17（`prompt_template.h`）+ `test_prompt_template`（10 例） | — |
| 59 | packages（npm/git/本地，版本钉住） | ❌ | **❌（不采用）** | objective §七 非目标表 + baseline §五 | **明确不采用**（非目标） |
| 60 | 项目信任门控资源加载 | ❌ | **✅**（2026-12-07，Phase 4.3） | `src/common/trust/project_trust.{h,cpp}`：`find_project_root`（逐级向上找 `.git` / `.hydraforge` 等标记）+ `resolve_project_trust`；**未信任 ⇒ 不加载** `.hydraforge/{skills,prompts}` 与 `<root>/plugins/*.so`（自动发现走 `PluginLoader::set_include_project_scope`，显式 `plugins[]` 走 `is_path_within_project` —— 两条路径都接，只接一条会漏） | 守卫 `tests/test_project_trust.cpp` |
| 61 | 信任决策顺序 + 持久化 | ❌ | **✅**（2026-12-07，Phase 4.3） | 顺序 = `--trust` → 已存决策 `~/.hydraforge/trust.json` → 交互询问（**无 TTY ⇒ 立即拒绝**，不挂起）；落盘记录含 `at`（ISO-8601；读侧忽略该键 ⇒ 旧文件仍可读）；**非法 `--trust` 值 main 侧 exit 1**（不静默当「没给」） | 守卫 `tests/test_project_trust.cpp`（含负向对照） |
| 62 | 上下文文件不受 trust 门控 | ⚠ | **✅** | `docs/security.md:32-61`（§二 专章） | — |
| 63 | 明确声明「无内置沙箱」 | 🟡 | **✅**（2026-12-07；三句已全 + 作者裁定位置） | 声明**已存在且现已完整**：`docs/security.md` §一 = ①无内置沙箱 ②`SkillInterpreter` 是进程隔离非沙箱（seccomp 白名单**确有**，无 namespace/cgroup；2026-12-03 已订正原文反向表述） **③扩展与插件同进程同权限**（2026-12-05 补：`dlopen(RTLD_NOW\|RTLD_LOCAL)` 无 fork/namespace/seccomp/cgroup 包裹 ⇒ 一个恶意扩展 = 宿主全权；manifest 校验是**准入**不是**隔离**；`dlclose` 双析构前科引 `2026-12-03-fix-cancellation-registry-double-destruction`；并写明 **MCP server 在宿主外、但其内容进上下文属不可信输入**，注解只收紧） | **已闭合**：作者 2026-12-07 裁定 —— 三句已在 `docs/security.md`（`:11` / `:30` / `:62`）⇒ **不在根 README 重复**（本仓从未有根 README，不新造仓库级文件）。 | Phase 4.3 ✅ |
| 64 | 凭证最小化（导出 / 分享警告） | ❌ | **✅**（2026-12-07，Phase 4.3，落点选 **(a)**） | 只扫**已存在的落盘面**，**不新造导出面**：`src/common/utils/credential_scan.{h,cpp}`（`sk-` / GitHub token / 私钥形态；**只告警不改 payload** ⇒ 落盘内容逐字节不变）+ `SessionManager::set_credential_warning_stream` 接线 2 处（JSONL 写入、`export_branch_from`）；同类只报一次、告警**不回显凭证本体** | 守卫 `tests/test_credential_scan.cpp` + `tests/test_session_manager_credential_warning.cpp` |
| 65 | 所有接口共用同一 agent/session 机制 | 🟡 | **✅** | §二.7（print / json / rpc / sdk 共用 `ChatSession`） | — |
| 66 | JSON 事件流（严格 JSONL，delta-only） | ❌ | **✅** | §二.7（`--mode json`） | — |
| 67 | RPC 命令面（33 命令，id 关联） | ❌ | **🟡** | **22 实做 / 5 无对象 / 6 未实现**（`docs/research/2026-12-03-pi-rpc-command-inventory.md`）；守卫 `test_pdk_chat_demo_rpc_commands`（表驱动 + 9 定向） | **作者 2026-12-03 裁定记 🟡**；**2026-12-04 按作者裁定拆分 N/A**：6 条「未实现」= `set_auto_compaction` `set_auto_retry` `abort_retry` `bash` `abort_bash` `export_html`（其中 bash/export 分别由 #76 / #75 承载）；5 条「无对象」= `set_thinking_level` `cycle_thinking_level` `get_available_thinking_levels` `set_steering_mode` `set_follow_up_mode` |
| 68 | 命令-响应关联（id 回显，异步） | ❌ | **✅** | §二.8（id 回显 + 带外/排队并发模型）+ `test_pdk_chat_demo_rpc_mode` | — |
| 69 | 有序关闭（EOF/信号，二次信号即退） | 🟡 | **✅** | §二.7 | — |
| 70 | SDK 边界（session 拥有模型/工具/队列/压缩） | 🟡 | **✅** | §二.7（`ChatSession::dispose()`，`chat_session.h:396-399`） | — |
| 71 | 会话树 UX：`/tree` 移动（选中 user message ⇒ 回填编辑器 ⇒ 建新分支）/ `/fork` **新会话** / `/clone` 拷 **active branch** | ❌（基线快照） | **✅** | **存储层**：`SessionManager` append-only 树 + `build_context_entries()` + `branch_summary` entry；**命令层（2026-12-04 落地）**：`/tree <branch>` 真切枝（`switch_branch_with_summary()`，此前零调用方）、`/tree <user msg>` 回填 follow-up + 下一轮 `persist_messages` 在首条 user 消息前 fork（被弃路径离开上下文）、`/fork` = **派生新会话**（`export_branch_from`）、`/branch` = 会话内开分支（旧语义改名保留）、`/clone` = **只拷 active branch**（`export_branch_to_session`）。守卫 `test_session_tree_commands`（16 例 / 80 断言；5 次负向探针）| 交互式**选择器**与 CLI `--fork` 仍留 `session-tree-tui`（Wave 2） |

| 72 | 斜杠命令面（Pi 26 条内置命令，可发现/可补全） | ❌（2026-12-04 补） | **🟡** | HF 8 条（`/help` `/compact` `/model` `/tree` `/fork` `/branch` `/clone` `/cancel`）；Pi 26 条中覆盖 5 条 ⇒ **缺 21**（`/settings` `/thinking` `/scoped-models` `/login` `/logout` `/llama` `/new` `/resume` `/name` `/session` `/import` `/copy` `/export` `/share` `/bug` `/trust` `/mcp` `/reload` `/hotkeys` `/changelog` `/quit`）；无补全/搜索 | roadmap §六 K 组（未排期） |
| 73 | CLI 参数面（模型/思考/会话目录/资源开关/导出/`@path`） | ❌（2026-12-04 补） | **🟡** | HF 14 项可用；缺 `--model` `--thinking` `--models` `--list-models` `--session-id` `--session-dir` `--agent-dir` `--no-session` `-c/--continue` `-r/--resume` `-e/--extension` `-ne` `--no-mcp` `--skill` `-ns` `--prompt-template` `-np` `--theme` `--use-theme` `--no-themes` `--tui-mode` `--verbose` `--export` `@path` `--`；**`--fork` 只校验不执行** | roadmap §六 K 组（未排期） |
| 74 | 会话管理命令（`/new` `/resume` `/name` `/session` `/import` `/delete`） | ❌（2026-12-04 补） | **🟡** | RPC 有 `new_session`/`switch_session`/`set_session_name`；缺 `/import`（保留 id+cwd）、删除入口、会话版本迁移 | roadmap §六 K 组（未排期） |
| 75 | 导出/分享/复制（`/copy` `/export` `/share` `--export` RPC `export_html`） | ❌（2026-12-04 补） | **❌** | 全库零命中（`export_html`/`exportHtml`/`/share`）；`#64` 的前提「导出面」即此处 | roadmap §六 K 组（未排期） |
| 76 | 用户 `!` bash（输出进上下文 + `abort_bash` + shell aliases） | ❌（2026-12-04 补） | **❌** | 只有模型侧 shell 工具；无 `!` 前缀、无 `BashExecutionMessage`、无 `abort_bash` | roadmap §六 K 组（未排期） |
| 77 | agent 级重试/退避（`retry.*` + `set_auto_retry`/`abort_retry`） | ❌（2026-12-04 补） | **🟡** | `cloud_adapter` 有 provider 层 `retry_after`/退避；无 agent 级自动重试、无 `abort_retry`、无 retry 设置 | roadmap §六 K 组（未排期） |
| 78 | 设置面（75 键 + `/settings` + 作用域 + `+/-` 工具语法） | ❌（2026-12-04 补） | **🟡** | `config.json` 少数键（provider/session/tools/压缩阈值）；无设置 UI、无作用域、无 `+/-` 语法 | roadmap §六 K 组（未排期） |
| 79 | 键位面（30 action，含 session.tree/fork/rename/delete 与 tree filter） | ❌（2026-12-04 补） | **❌** | 无键位系统（`grep keybind` 零命中） | roadmap §六 K 组（未排期） |
| 80 | 主题与终端显示面（theme/truecolor/hyperlink/inline image/fullscreen TUI） | ❌（2026-12-04 补） | **❌** | 无主题系统；`#56` 只覆盖 themes **路径**且未实现 | roadmap §六 K 组（未排期） |
| 81 | 扩展 UI / RPC 扩展 UI（`ctx.ui` 9 请求 + 4 类 renderer + shortcut/flag） | ❌（2026-12-04 补） | **❌** | 扩展只有 tool/command/provider + 事件；UI API 零命中 | roadmap §六 K 组（未排期） |

**复算（2026-12-05，Phase 4.2 落地后，分母 81）**：
✅ = **55**（1–12、**13**、14–16、18–25、27–28、30–32、34、36–40、43–**48**、50–51、54–58、62、65–66、68–71）·
🟡 = **12**（#17 #33 #35 #52 #53 #63 #67 + **#72 #73 #74 #77 #78**）·
❌ = **12**（#26 #42 #49 #59 #60 #61 #64 + **#75 #76 #79 #80 #81**）· ⚠ = 2（#29 #41）
⇒ **加权 = 55 + 12×0.5 = 61.0/81 = 75.3%**，**O1 = 55**。
（变化 = Phase 4.2 的 #13 #45 #46 #47 #48 #50 六条 ❌/🟡 → ✅：O1 49→55，加权 69.8%→75.3%。
**Phase 4 出口（≥80% / O1 ≥60）仍未达成** —— 余下 4.1（#42）/ 4.3（#60 #61 #63 #64）/ 4.4。）

**复算（2026-12-05，Phase 4.1 MCP client 落地后，分母 81）**：
✅ = **55**（同上，**不增加**）·
🟡 = **13**（#17 #33 #35 **#42** #52 #53 #63 #67 + **#72 #73 #74 #77 #78**）·
❌ = **11**（#26 #49 #59 #60 #61 #64 + **#75 #76 #79 #80 #81**）· ⚠ = 2（#29 #41）
⇒ **加权 = 55 + 13×0.5 = 61.5/81 = 75.9%**，**O1 = 55**（**不变**）。
⚠️ **#42 只记 🟡，不记 ✅**：本批改名即 `phase4-mcp-client`，但落地的是**全局配置那一段**
（`~/.hydraforge/mcp.json`）。项目级 `.hydraforge/mcp.json` 属 **4.4**，而 4.4 依赖 4.3 的
项目信任（#60/#61 被 D4 门禁挡住）⇒ **本批不可能合法 ✅**。
记 ✅ 会把 O1 与加权各虚增一档（O1 55→56、加权 75.9%→76.5%）。
（变化 = #42 一条 ❌→🟡：O1 不变、加权 +0.5 ⇒ 75.3%→75.9%。
**Phase 4 出口（≥80% / O1 ≥60）仍未达成** —— 余下 4.3（#60 #61 #63 #64，等 D4 签批）/ 4.4（#42 的项目级部分）。）
⚠️ 复算口径：**#63 是 🟡 不是 ❌**（只差「扩展同进程同权限」那一句文档，性质是文档项，
不要与 #60/#61/#64 三条 D4 门禁项混成同质阻塞）。

**复算（2026-12-07，`#63` 🟡→✅，分母 81）**：
✅ = **56**（+1 = #63）· 🟡 = **12**（#17 #33 #35 #42 #52 #53 #67 + #72 #73 #74 #77 #78）·
❌ = **11**（#26 #49 #59 #60 #61 #64 + #75 #76 #79 #80 #81）· ⚠ = 2（#29 #41）
⇒ **加权 = 56 + 12×0.5 = 62.0/81 = 76.5%**，**O1 = 56**。
**依据（可 grep）**：`docs/security.md:11` 无内置沙箱 / `:30` 扩展同进程同权限 /
`:62` 想要真正的隔离（当前不提供 + 可选路径）。**#63 的历史理由是"过期"而非"未做"** ——
2026-12-03 之前记的「README 无此声明」把规范位认错了（`docs/security.md` 才是声明的唯一真源，
其文件头写明「任何改变事实的改动 MUST 同步本文件」）。**裁定：不在根 README 重复**（一处真源 + 指针）。
⚠️ **#63 转 ✅ 不改变 Phase 4 的 D4 门禁**：仍有 #60 #61 #64（4.3）与 #42 项目级（4.4）等 D4 签批。
（#26 / #49 / #59 三条**明确不采用**，按基线口径计 0 ⇒ 与 ❌ 同分，不影响加权与 O1。
⚠️ **2026-12-04 分母两次变更**：新增 #71（70→71）→ 新增 K 组 #72–#81（71→**81**）。
⚠️ **Phase 3 出口的两个门禁判定不变**（出口按当时 53/53 判，已由作者 2026-12-03 确认）。）

**复算（2026-12-07，Phase 4.3 落地后，分母 81）**：
✅ = **59**（上一条的 56 + **#60 #61 #64**）·
🟡 = **12**（#17 #33 #35 **#42** #52 #53 #67 + #72 #73 #74 #77 #78 —— **#63 已不在 🟡**）·
❌ = **8**（#26 #49 #59 + **#75 #76 #79 #80 #81**）· ⚠ = 2（#29 #41）
⇒ **加权 = 59 + 12×0.5 = 65.0/81 = 80.2%**，**O1 = 59**。
（变化 = 4.3 的 #60 #61 #64 三条 ❌→✅：O1 56→59，加权 76.5%→80.2%。
**加权 ≥80% 达线；O1 ≥60 还差 1** ⇒ Phase 4 出口**未达成**，卡在 **#42 的项目级部分（4.4）**：
4.4 落地 ⇒ #42 🟡→✅ ⇒ **O1 60 / 65.5/81 = 80.9%** ⇒ 两个门同时达线。
⚠️ 4.3 的 #63 早在 2026-12-07 已单独翻 ✅（`9c3286be`），本行只是把它并入同一复算；**不重复计分**：
O1 59 = 56（含 #63）+ 3（#60/#61/#64）。）
⚠️ **4.3 落地带来的三个行为变更**（不是回归，见 `openspec/changes/archive/2026-12-07-phase4-session-ux-trust/`）：
① 未信任项目的 `.hydraforge/{skills,prompts}` 与 `<root>/plugins/*.so` **默认不加载**；
② headless（无 TTY）下需审批的工具**立即拒绝**（不再是挂 300s）；
③ `--yolo` **只**跳过 `force_approval_always == false` 的工具（危险度底线与 MCP 仍要批）。

**复算（2026-12-08，Phase 4.4 落地后，分母 81）**：
✅ = **60**（上一条的 59 + **#42**）·
🟡 = **11**（#17 #33 #35 #52 #53 #67 + #72 #73 #74 #77 #78 —— **#42 已不在 🟡**）·
❌ = **8**（#26 #49 #59 + #75 #76 #79 #80 #81，其中 3 条**明确不采用**）· ⚠ = 2（#29 #41，不计分）
⇒ **加权 = 60 + 11×0.5 = 65.5/81 = 80.9%**，**O1 = 60**。
⇒ **Phase 4 出口两门同时达线**（加权 **≥80%** / O1 **≥60**，阈值见 roadmap §一 与 §六）。
⚠️ **#42 升 ✅ 的口径**：4.1 落地的是**全局配置那一段**；4.4 补上**项目级**
（`<项目根>/.hydraforge/mcp.json`，**仅在项目被信任时加载**；合并 = 同名项目级**整条覆盖** +
异名并集；被取代的 server 名**点名打印**）。
⚠️ **仍未做**（属 4.1 的**显式不做清单**，不影响 #42 判定）：resources / prompts / sampling /
elicitation 主题、legacy HTTP+SSE transport、GET 监听 / DELETE 终止、「可信 server」标记。
⚠️ **4.4 带来的行为变更**（不是回归）：① 未信任项目的 `.hydraforge/mcp.json` **不加载也不解析**
（响亮告警）；② 信任一个项目 = 允许它定义**以宿主权限运行**的 MCP server；
③ 项目级配置**在仓库内** ⇒ 别把 `headers` / `env` 的凭证写进去（会随 clone 分发）。

## 四、已知缺口清单（按归属）

### 四.1 当前未达成条目（**19 条**，2026-12-09 #17/#35 闭合后）

> **✅ 2026-12-14 —— pi 对齐的「核心层」收官结论**：
> Phase 0–4 全部达成且出口门禁全绿（**加权 66.5/81 = 82.1%** · **O1 62** ≥ 60，见 §三）。
> 剩余 19 条里 **5 条明确不采用 / 不计分**（#26 #49 #59 不采用；#29 #41 ⚠），
> **3 条纯产品层**（#79 #80 #81），**4 条两半**（#72 #75 #76 #78）。
> ⇒ **「pi 对齐还欠 14 条」这个读法不再成立**：其中至少 5 条**只能由具备交互层的下游
> 承接**（本仓是引擎仓，不做 TUI）。层归属见 §四.1a B 的最后一列。
> ⚠️ 本结论只收敛**归属**，不改任何逐条状态；状态权威仍是 §三.2。

> **权威状态**：§三.2 逐条矩阵（81 行）｜ **归属**：roadmap §9.1 条目→提案映射。
> **口径**：🟡 **9** 条（部分具备）+ ❌ **8** 条（缺失，其中 3 条**明确不采用**）+ ⚠ 2 条（范式差异 / 无机制，不计分）⇒ **总数 19**。
> **2026-12-04 二次口径变更**：+5 条 ✅→🟡（#17 #33 #35 #52 #53）+ 10 条 K 组（#72–#81）。
> **已关闭（2026-12-04）**：**#71 会话树 UX** ⇒ ✅（命令语义三处对齐 Pi；交互式选择器与 CLI `--fork` 仍留 `session-tree-tui`）。
> **已关闭（2026-12-05，Phase 4.2）**：**#13 多模态**（图片 content block + 字节上限 + 请求序列化；
> 不缩放/不校验像素是**显式边界**）、**#45 思考级别**、**#46 按级别采样**、**#47 虚拟模型路由**
> （含 demo 经 `model_router/*` **工具**接线）、**#48 物理模型可观测**（五跳 + 折叠路径）、
> **#50 路由状态持久化**（usage entry 的 `meta.routing`）。
> **已关闭（2026-12-07，Phase 4.3）**：**#60 项目信任门控** / **#61 决策顺序 + 持久化**（`src/common/trust/`）、
> **#64 凭证最小化**（落点选 **(a)** 只扫已存在的落盘面，不新造导出面）、**#63 无内置沙箱声明**
> （三句已在 `docs/security.md`，作者裁定**不在根 README 重复**）。

> **已关闭（2026-12-08，Phase 4.4）**：**#42 MCP client**（4.1 全局段 + 4.4 项目级段；项目级**仅在信任后加载**，合并 = 同名整条覆盖 + 异名并集）。
> **已关闭（2026-12-09）**：**#17 思考级别落 entry**（运行期 setter + 传播链 + entry）、
> **#35 `tool.execution.update`**（工具增量通道 + 真流式生产者；`shell/exec` 逐块推送，事件不进会话投影）。
| 条目 | 状态 | 缺什么 | 归属（提案 / Phase） |
|------|------|--------|-------------------|
| **#26** 超长单条双摘要 | ❌（**不采用**） | —— | **不采用**（baseline §三.1 / roadmap §9.2） |
| **#29** 摘要关闭 prompt-cache | ⚠ | 无 prompt cache 机制 ⇒ 该约束**无对象** | 无归属（不计分） |
| **#41** 脚本化调用层 | ⚠ | DSL 图为等价物，非 Pi codemode 同形 | 无归属（范式差异，不计分） |
| **#49** 缓存友好 | ❌（**不采用**） | —— | **不采用**（provider 侧 prompt-cache 协议面） |
| **#59** packages | ❌（**不采用**） | —— | **不采用**（objective §七 非目标） |
| **#67** RPC 命令面 | 🟡 | 22/33 实做；11 条显式 N/A（无数据模型/机制） | `coding-agent-interfaces`（3.1b 已 ship）；**作者 2026-12-03 裁定记 🟡** |

#### 四.1a 2026-12-04 二次口径变更新增的 15 条

**A. 口径订正（原记 ✅，实测为部分达成 ⇒ 🟡）**

| 条目 | 状态 | 缺什么 | 证据 |
|------|------|--------|------|
| **#33** 暴露度分层 | 🟡 | **4/5 档**，缺 `codemode` 档 | `execution_policy.h:81` 只有 direct/deferred/hidden/model-only |
| **#35** 工具生命周期 start/update/end | ✅ **已关闭（2026-12-09）** | — | `tool.execution.update` 落地（change `2026-12-09-tool-execution-update-streaming`）；守卫 `test_tool_stream_update` 7 例 / 47 assertions |
| **#52** 扩展模型（含 UI） | 🟡 | **UI 面零实现**（tool/command/provider 三面 ✅） | `ctx.ui` / `registerMessageRenderer` 等零命中 |
| **#53** 完整生命周期事件面 | 🟡 | 缺 `session_before_tree`/`session_tree`/`session_compact(_failed)`/`session_info_changed`/`tool_search`/`user_bash` 等 | 目录 15 主题 |

**B. 新增 K 组（#72–#81，命令与交互面）**

> **2026-12-14 收官后的层归属（本表最后一列）**：pi 对齐的核心层已出口达线
> （Phase 0–4 全达成，**66.5/81 = 82.1%**、**O1 62**，见 §三），而 K 组此前一直以
> 「roadmap §六（未排期）」为唯一归属 ⇒ 读起来像「pi 对齐还欠 14 条」，实际其中
> **有相当一部分只有产品层能做**（本仓是引擎仓，不做 TUI）。
>
> **判据 = 「不依赖具体交互形态」**：凡是「引擎要提供一个能力，谁来呈现由宿主决定」
> ⇒ `core`（本仓）；凡是「必须有组件模型 / 键位 / 渲染循环才谈得上」⇒ `product`
> （下游 AgentForge）；两者都涉及 ⇒ `两半`（引擎出 API，宿主出交互）。
>
> ⚠️ 本列只改**归属**，不改状态与判据；状态仍以 §三.2 逐条矩阵为准。

| 条目 | 状态 | 缺什么 | 层归属（2026-12-14） |
|------|------|--------|------|
| **#72** 斜杠命令面 | 🟡 | Pi 26 条中覆盖 5 ⇒ 缺 21 条；无补全/搜索 | **两半** —— 命令**注册/执行**在 core（`DECLARE_COMMAND` + `ICommandRegistry` 已有）；**补全/搜索/呈现**在 product |
| **#73** CLI 参数面 | 🟡 | 缺 `--model/--thinking/--session-dir/--export/@path` 等 24 项；`--fork` 只校验不执行 | **core** |
| **#74** 会话管理命令 | 🟡 | 缺 `/import`（保留 id+cwd）、删除入口、会话版本迁移 | **core** |
| **#75** 导出/分享/复制 | ❌ | 导出面**完全缺失**（`#64` 的前提） | **两半** —— 序列化/导出**API** 在 core；触发入口与产物呈现 在 product |
| **#76** 用户 `!` bash | ❌ | 无 `!` 前缀 / 无 `BashExecutionMessage` / 无 `abort_bash` | **两半** —— `BashExecutionMessage` **entry 类型**在 core（会话模型的一部分）；`!` 前缀交互 在 product |
| **#77** agent 级重试/退避 | 🟡 | 仅 provider 层；无 agent 级重试、无 `abort_retry`、无 retry 设置 | **core** |
| **#78** 设置面 | 🟡 | 只 `config.json` 少数键；无 `/settings`、无作用域、无 `+/-` 语法 | **两半** —— 配置**模型/作用域/键语义**在 core；设置 **UI** 在 product |
| **#79** 键位面 | ❌ | 无键位系统（30 个 action 全缺） | **product** |
| **#80** 主题与终端显示 | ❌ | 无主题系统 / 无 truecolor·hyperlink·inline image·fullscreen TUI | **product** |
| **#81** 扩展 UI / RPC 扩展 UI | ❌ | 扩展只有 tool/command/provider + 事件，**无 UI API** | **product**（= #52 的 UI 面） |

**层归属统计**：`core` 3 条（#73 #74 #77）· `两半` 4 条（#72 #75 #76 #78）· `product` 3 条（#79 #80 #81）。
⇒ **纯产品层 3 条 + 部分产品层 4 条**，加上 §四.1a 的 **#52 UI 面**，共 5 条**只能由具备
交互层的下游承接**。其余 core 面（#53 / #73 / #74 / #77 的引擎侧）仍在 pi 路线图的
Phase 5 候选里，**不算 pi 核心层欠账**。

> **⚠️ 2026-12-15 订正 —— 层归属 ≠ 立项与否（8 条已写死为「当前不立项」）**：
> 上表的**层归属列（2026-12-14）只回答「谁来做」，不回答「做不做」** ⇒ 这 8 条
> （core 3：#73 #74 #77 · 两半 4：#72 #75 #76 #78 · 事件面 1：#53）此前落在
> **「有归属、无提案、无门禁」的第三态** ⇒ **2026-12-15 已写死为「当前不立项」+ 触发条件**
> （逐条理由与触发条件见 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md`
> §六「K 组剩余 8 条写死为『当前不立项』」小节；product 3 条的对应裁决见 AgentForge
> `docs/ADR-AF-001-design.md` 附段）。
> ⚠️ **本订正只改「立项与否」，不改任何条目的状态**：#72 🟡 · #73 🟡 · #74 🟡 · #75 ❌ ·
> #76 ❌ · #77 🟡 · #78 🟡 · #53 🟡 —— 分母仍 81、加权仍 **66.5/81 = 82.1%**、O1 仍 **62**；
> 这 8 条**不是「已交付」**，不得在任何覆盖率口径里记为 ✅。

⚠️ **这 32 条都不阻塞 Phase 3 出口**（出口按 §三.2 的加权与 O1 判定，2026-12-03 已达成；
2026-12-04 的 #71 口径变更不改变判定）；它们是 **Phase 4** 的工作面
（4.2 模型元数据与路由 / 4.1+4.4 MCP / 4.3 信任与 UX + **tree UX 子项**）+ 2 条不采用。**#71（tree UX）已于 2026-12-04 关闭**。

### 四.2 历史缺口（已关闭，保留作追溯）

| 缺口 | 归属 | 触发条件 |
|------|------|----------|
| #18 usage entry 持久化 | **✅ 已关闭（2026-12-02）** | 2.2 落地了 entry **类型 + 写侧 API + 投影跳过**（ADR-0079 v1.3 D18 / INV-4）；**生产写入方**于 2026-12-02 补齐（chat 每轮落一条 `{kind, provider, model, usage}`）⇒ 会话文件里真的有 usage entry 且它不进上下文。守卫：`examples/pdk_chat_demo/tests/test_usage_entry_persistence.cpp` |
| 压缩阈值未接进 chat 主路径 | **✅ 已关闭（2026-12-01，2.2）** | 2.2 把阈值接进了 chat 主路径（两处检查点：新 prompt 前 / 每轮 provider 调用前），并复用 2.0 的 `compaction_threshold_tokens()` / `ContextCompactorImpl(model_id, ...)`（**未另起一套阈值**）。见 §二.4 |
| `ModelInfo` 不携带 `max_output` / 价格 | **Phase 4 / 4.2 模型元数据与路由** | L1 适配器遇这两个字段只能留 0（未知）；2.0 用静态表兜底 |
| 技能注入 / prompt 模板展开 / `context_edit` / model 变更 entry | **✅ 已关闭（2026-12-01，2.1 尾巴）** | #11 技能注入（只给 `name`/`description`/`location`，全文按需读）、#12 prompt 模板展开（`$ARGUMENTS`，在 user message 构造**之前**）、#16 `context_edit`（只改投影）、#17 `model_change` entry —— 四项全部落地。见 §二.5 |
| **#17 的第二半：思考级别变更落 entry** | **✅ 已关闭（2026-12-09）** | #17 的定义是「模型**/思考级别**变更落 entry」两半：`model_change` 半边 2026-12-01 落地，**思考级别半边 2026-12-09 落地** —— `ChatSession::set_thinking_level()` 运行期可设（`AgentConfig` → `HarnessConfig` → `TurnRequest::thinking_level` → `TurnProviderAdapter` → `params.thinking_level`）**且**落一条 `thinking_level` entry（可读名载荷、不进上下文、登记为已知类型）。守卫 `test_pdk_chat_session_compaction` / `test_session_compaction_entries` / `test_llm_tool_protocol`。⚠️ 宿主侧**不**校验「模型是否支持该级别」⇒ 由 provider 侧按 #45 的口径可读拒绝 |
| 真实 LLM 的 ctest case ≥ 2 | ~~环境 / 出口剩余项~~ **✅ 已关闭（2026-12-01）** | 见 §三.1：`HYDRAFORGE_REAL_LLM_PROVIDER`（qwen 显式 opt-in）+ 2 个 `must_realllm` case。⚠ 仍存在：examples 树的 frozen helper 不认该 override ⇒ 那 4 个 `test_e2e_real_llm*` 在只有 DashScope 的机器上仍会因 DeepSeek 402 失败（环境问题，另行处理） |

---

## 五、契约与事件索引（实现者入口）

| 关注点 | 位置 |
|--------|------|
| turn 体（provider 契约 + 结果） | `include/agenticdsl/contract/illm_turn.h`；`src/common/llm/turn_provider_adapter.{h,cpp}` |
| 协议数据类型（`ChatMessage`/`ToolCall`/`ToolSpec`） | `include/agenticdsl/contract/llm_protocol.h` |
| 工具元数据 + 暴露度 | `src/common/policy/execution_policy.h`（`ToolMetadata` / `ToolExposure`） |
| 声明集（唯一入口） | `include/agenticdsl/tools/tool_declarations.h` |
| 暴露度策略 / 审批门（contract 层） | `include/agenticdsl/contract/tool_exposure_policy.h` / `tool_approval.h` |
| 工具执行回路 | `include/agenticdsl/tools/tool_call_executor.h` |
| 事件主题 | `harness.turn.start` / `harness.turn.decision` / `harness.turn.end` / `harness.run.done` / `harness.run.error` / `tool.execution.start` / `tool.execution.end`（均已在 ADR-0068 登记；`loop.*` 事件族已退役） |

---

## 六、风险与未验证项（诚实边界）

1. **真实 LLM 证据的覆盖面**：DeepSeek 账户余额不足（402）⇒ 端到端验收与 Phase 1 的 harness 契约用
   **DashScope qwen-plus**（`HYDRAFORGE_REAL_LLM_PROVIDER=qwen`）真跑；其余协议断言仍是 mock / Recording Provider 证据。
   ⇒ 「DeepSeek 上的行为」未验证；`test_plan_execute_realllm`（已软停用的 `PlanExecuteLoop` verify 阶段）
   在 qwen 上不通过 —— 该 loop 对模型输出形态有耦合，属**既有**欠账，不在 Phase 1 范围。
2. **standalone PDK 仓库未构建验证**：contract 头已进 `PDK_CONTRACT_DEPS`（**17 头**，2026-12-03 实测；
   1.4b3 的 `tool_approval.h` + 3.2b 的 `iextension_registry.h`；脚本与 `tests/test_sync_pdk_contract.sh` 两侧一致）
   并通过 DRY_RUN 漂移校验，但**未跑独立仓库的实际编译**。
   ⚠️ **2026-12-03 事实订正**：本条此前记「16 头」—— 3.2b 的 #53 新增 `iextension_registry.h` 后已 **17 头**。
3. ~~**`ToolCoordinator` 仍是两条路径**~~（**2026-12-03 事实订正**）：原文写「chat 主路径走执行回路
   （`tool_call_executor.h`），DSL/`loop_agent` 路径走 Coordinator ⇒ 校验与审计在 chat 主路径**尚未统一**」——
   **已过期**：chat 主路径自 **#34（2026-11-30，V2 接线）** 起**经 `CoordinatorBackend` 走 Coordinator**
   （`examples/pdk_chat_demo/main.cpp:687/724` 注入 backend，`:767` 实例化 `ToolCoordinator`）⇒
   schema 校验 + coercion 在 chat 主路径**已生效**（ADR-0091 V2，`tests/test_coordinator_backend.cpp`）。
   （**3.2a = #36 hook 通路**，2026-12-02 接通，与本条的 V2 接线是**两个不同 change**。）
   **剩余的真实差异**是**事件/审计族未统一**：`tool.execution.*` 已由 Coordinator 单点发射
   （`tool_call_executor.h:309`：仅「本地拒绝」由执行回路兜底，且**不带** `tool.audit.*`），
   `harness.turn.*` 在 harness 侧 ⇒ 归属 ADR-0091 §七.2。
4. **`ToolMetadata` 扩展空间受限**：新字段只能末尾追加（全仓 115 处 `ToolMetadata{...}` 位置聚合初始化依赖）。

5. **`ChatSession` 生命周期：缺陷 A 已修，缺陷 B（链接层）升级为独立 change**（2026-12-02）：
   - **A（已修）**：`~Impl` 曾在 join input thread **之前**写 `timer_ = nullptr`，而
     `input_thread_main` 启动时读 `timer_` ⇒ data race。修复：先停/join input thread，再做
     timer 收尾。验证：`test_chat_session_queues` TSan **20/20 次 0 告警**；新增
     `test_chat_session` 7.C32-1（建销 ×50）**10/10 次 0 告警**。
   - **B（未修，已定位）**：`--mode json` / `--mode rpc` 在 TSan 下仍报 1 条 `heap-use-after-free`。
     根因**不是** `~Impl` 顺序，而是**链接层双析构**：`pdk_chat_session` 是 STATIC 库，
     `cancellation_globals.cpp` 同时进入可执行文件与 `libLoopAgent.so`；`dlclose` 时 `.so` 的
     `__cxa_finalize` 析构了宿主的 `g_cancellation_registry`，进程退出时宿主的 atexit 再析构一次。
     完整取证（两段栈 + gdb refcount watchpoint）与候选方案见
     `.rddf/reviews/chat-session-impl-dtor-race.md`；**需独立 change 收敛**（属插件构建/ABI 归属），
     建议排在 ADR-0091 V5 之前。⚠️ **非阻塞主门禁**（TSan 非默认门禁）。

---

## 七、三层权威划分（避免同一缺口被重复登记）

| 层 | 权威文件 | 负责回答 |
|----|----------|----------|
| **判据层** | ADR `## 状态` + `§五 Verification` 勾选 | 「这份决策的验收判据兑现了没有」 |
| **条目映射层** | 本文件 §二（Pi 条目兑现）+ §四（缺口归属） | 「Pi 的哪条机制还没到位，归谁」 |
| **排期层** | `.rddf/improvements/coding-agent-*.md` 的 `## Status` | 「什么时候做、还剩什么」 |

> 三层各自只登记自己那一层的内容 ⇒ 缺口不会在三个文件里各写一份互相漂移的清单。

---

## 八、文档关系

| 文档 | 角色 |
|------|------|
| `docs/architecture/2026-11-27-coding-agent-objective.md` | **目标态**：架构重述 + 关键决策 + 非目标 |
| `docs/research/2026-11-27-pi-capability-baseline.md` | **差距态**：70 条逐条证据（2026-11-27 快照） |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` | **计划态**：Phase 排期、门禁、预算 |
| `.rddf/improvements/coding-agent-*.md` | **提案态**：11 份 5-segment 草稿 + 实施记录 |
| **本文件** | **现状态**：Phase 1 已落地什么、差什么、谁负责 |
