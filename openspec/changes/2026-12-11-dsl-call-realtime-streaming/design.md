# Design — `dsl_call` 真流式（工作项 ③）

## D0. 事实基线（2026-12-11 实测）

```bash
sed -n '139,180p' src/modules/executor/node_executor.cpp   # dsl_call 流式分支
sed -n '28,40p' src/common/llm/llm_tool.h                   # ILLMTool：只有 generate()
grep -n "call_llm_tool" -A 20 src/common/tools/registry.cpp # registry 调 tool->generate()
sed -n '10,30p' src/common/llm/llama_tool.h                 # LlamaTool 持有 LlamaAdapter
```

| 事实 | 证据 |
|---|---|
| `dsl_call` 的流式分支是**回放** | 同步 `call_llm_tool` 拿到全文 → `text.dump()` → `utf8_chunks` 切片推 sink |
| `ILLMTool` **只有 `generate()`**（一次性） | `llm_tool.h:28-34` |
| `ToolRegistry::call_llm_tool` 直接调 `tool->generate(...)` | `registry.cpp:316` |
| `LlamaTool` 持有 `LlamaAdapter`（provider 适配器） | `llama_tool.h:19` ⇒ **provider 层已有 `generate_stream`** |
| `IToolRegistry` 属 `PDK_CONTRACT_DEPS`（17 头之一） | `sync-pdk.sh:67` ⇒ 改它要考虑独立仓 |

⇒ **真流式的瓶颈不在 provider，而在 LLM 工具层没有流式接口**。

## D1. 接口扩展（两处，**都必须是默认实现** ⇒ 既有实现与插件零改动）

| # | 位置 | 扩展 | 兼容性 |
|---|---|---|---|
| 1 | `ILLMTool`（`src/common/llm/llm_tool.h`，**不在** PDK 清单） | 加 `virtual void generate_stream(const std::string& prompt, const LLMParams& params, const std::function<void(std::string)>& on_chunk)`，**默认实现** = 调 `generate()` 后**一次性**交出全文 | 既有实现（`LlamaTool` / examples / 测试 mock）**零改动** ⇒ 自动退化为「一次性交出」 |
| 2 | `IToolRegistry`（**在** PDK 清单） | **待作者裁决**（见下方「ABI 方案」）：① 新增**独立可选接口**（不动既有 vtable）或 ② 在既有接口加虚方法 | ⚠️ **初稿的「非纯虚 ⇒ 旧插件零破坏」是错的（oracle 证伪）**：非纯虚**只保证源码兼容，不保证 vtable 安全** |

### ABI 方案（**待作者裁决**）

- 追加虚函数会改 **vtable 布局** ⇒ **旧实现对象被调用新方法** ⇒ 越界 / 错误分派；
  「旧插件调用旧方法」在特定 ABI + 纯追加下可能继续工作，但**不能**一概说成安全。
- 若把新方法插在 `call_llm_tool`（`itool_registry.h:212`）之后 ⇒ **`set_cost_callback`（`:225`）的槽位移动** ⇒ 更糟。
- `PluginInfo` 的 ABI V1/V2（`plugin_loader.cpp:250-255`）**不描述 C++ vtable 版本**；
  `tests/test_sync_pdk_contract.sh` 只查 17 头 + include 清单，**不查**跨版本二进制兼容。
- `ILLMTool` 也**不**因「不在 17 头清单」就 ABI 无关 —— `itool_registry.h:12` 直接 include 它，
  并在注册签名里暴露 `unique_ptr<ILLMTool>`（`:206-209`）。

⇒ **①（oracle 推荐）新增独立可选接口**：既有 `IToolRegistry` 的 vtable **一个槽位都不动** ⇒
旧实现自然降级；调用侧用探测 helper 判断是否可用。
⇒ **② 既有接口加虚方法** ⇒ 必须同时把兼容性承诺改成「**源码兼容，但二进制需全量重建**」，
并建立插件 ABI 升级策略（**不能再声称**独立仓旧插件零破坏）。

⚠️ **为什么不用纯虚**：纯虚会**破坏**所有既有实现（含独立仓插件）⇒ 破坏性变更；默认实现把
「不支持流式」表达为「一次性交出」⇒ 语义退化为今天的回放，**行为不变**。

## D2. 真流式实现目标 = **真正持有 `ILLMProvider` 的桥接实现**

> ⚠️ **初稿写错了（oracle 证伪）**：初稿说「`LlamaTool` 覆盖为真流式 → `adapter_->generate_stream`」
> ⇒ **`LlamaAdapter` 没有 `generate_stream`**（`llama_adapter.h` 只有同步 `generate()`）⇒ **编译不过**。
> 且「**有流接口 ≠ 真流式**」在仓内有多处实证。

**可达路径矩阵**（2026-12-11 实测；验收必须按这张表**逐格**判，而不是按「方法是否存在」）：

| LLM 工具 / 适配器 | 持有 | 流式来源 | 真流式？ |
|---|---|---|---|
| `LlamaTool`（`src/common/llm/llama_tool.h`） | `LlamaAdapter`（**只有同步 `generate`**） | **无** | ❌ **物理不成立** |
| `LlamaAdapterProvider` | provider | `generate_stream` = **先同步取全文再按 8 字符切片**（`llama_adapter_provider.cpp:122-132`） | ❌ 是**回放** |
| `HttpLLMAdapter` | — | 全文后回放（`http_adapter.cpp:18-48`、`:320-363`） | ❌ 是**回放** |
| **`ProviderLLMTool`（`pdk/loop_agent/src/pdk_entry.cpp:49`）** | **`ILLMProvider&`** | provider 的 `generate_stream` | ✅ **可达**（且它同时负责 `messages`/`tools`/`model` 的请求语义 ⇒ 复用它就不会产生第二套请求构造） |
| `CloudLLMAdapter` | provider | `CloudStreamingGenerationStream`（`cloud_adapter.cpp:167-176`、`:277-299`） | ✅ **真流式**（边收网络字节边解析 SSE，只取 `choices[0].delta.content`） |

⇒ **实现目标 = `ProviderLLMTool`（生产注册路径）**；`LlamaTool` **保留一次性默认路径**，不给它制造「伪流式」。
⇒ provider 的 chunk 语义是 **delta（增量）** ⇒ 累加即全文（仓内既有消费者也这么用：
`stream_to_bus.cpp:96-105`、`node_executor.cpp:787-795` 的 YIELD）。

## D3. `NodeExecutor` 的 `dsl_call` 流式分支

- 改走 `call_llm_tool_stream`，每个 delta 块**立即**推 sink（不再等全文）。
- **累加 delta** 得到全文 ⇒ 写入 `new_context[output_key]`（终态语义不变）。
- **空响应检查**（null / 空串 / 纯空白）在**累加后**做（现有逻辑搬到这里）⇒ 语义不变。
- 失败语义：流中途失败 ⇒ 已发块不可撤回 + 抛错（与 `shell/exec` 一致）。

## D4. 流内容**也必须过闸**（不能漏）

`dsl_call` 的 chunk 是 **LLM 生成的文本** ⇒ 可能含敏感内容。
⚠️ 但 LLM 工具**不带 `ToolMetadata`** ⇒ **无法判定敏感性**（与 D4.1 的既有豁免一致）
⇒ 该路径的 chunk **过基础凭证扫描**（有 redactor 时），但**不**适用「敏感 ⇒ 不产流」。
⇒ 复用**同一条回放过闸路径**的机制（`node_executor.cpp` 的 dsl_call 回放段已过闸）⇒ 真流式路径**同样**要过。

## D5. 契约（两条必须写清）

| 项 | 语义 |
|---|---|
| `dsl_call` 流式 | **真流式**（若 LLM 工具提供流式）；**否则**退化为「一次性交出」（≡ 今天的回放语义）⇒ 契约 MUST 写明这个**能力依赖**，不得宣称「一定实时」 |
| 与 `tool_call` 的差别 | `tool_call` 的流是**工具自产增量**；`dsl_call` 的流是 **provider delta** ⇒ 两者的事件面不同（`dsl_call` 不经 coordinator ⇒ 无 `tool.execution.update` 事件，见 2026-12-11 的决策） |

## D5.1 **待作者裁决的五项**（oracle 判定为阻断项，不可由实施方自行决定）

| # | 裁决项 | 候选 | oracle/我的推荐 |
|---|---|---|---|
| **Q1** | **支持真流式的工具清单** | ① 只做 `ProviderLLMTool` + `CloudLLMAdapter`（其余保留一次性）② 全部适配器都改 | **①**（其余是**回放**不是真流式；给它们套上「流式」名字反而制造第二个「有接口≠真流式」的坑） |
| **Q2** | **二进制兼容承诺** | ① 独立可选接口（不动 vtable）② 既有接口加虚方法 + 明确「需全量重建」 | **①**（② 会移动 `set_cost_callback` 槽位 ⇒ 旧插件错分派） |
| **Q3** | **sink 字节契约** | ① 继续收 JSON 字符串编码（`output_key.dump()`，现状）② 改成 raw text | **①**（②是**字节级行为变更**，会让既有消费方的解析假设失效；且 JSON 编码与 `tool_call` 路径一致） |
| **Q4** | **共享 sink 的并行策略** | ① 同一 sink 同时只允许一个活动流（并行流式节点串行化）② per-node sink ③ 带 node id 的多路复用 | **①**（②③ 都要改 `IStreamHandle` 契约面 + 全部 sink 消费方；① 最小且立即消除「交错 + 提前 close 让后一节点 push 失效」） |
| **Q5** | **空响应 / 失败 / 取消的终态机** | oracle 给出的候选：前导纯空白先暂存、遇首个非空白再按序释放；整份纯空白 ⇒ **零 chunk 外发 + 错误关闭**；仅成功时提交 `output_key`；所有退出路径都关 sink（成功 `close(nullopt)` / 失败 `close(error)` / 取消 `close(Cancelled)`）；已发部分保留，由消费方 drain 后查 `error()` | **采纳 oracle 的候选**（但**取消**路径需先修「`execute_node` 收到 token 却没传给 `execute_dsl_node`」的断链） |

## D5.2 **实施进展（2026-12-11，第一批：接口层 + provider 桥接）**

已落地（**零行为变更** —— `NodeExecutor` 尚未接入 ⇒ `dsl_call` 仍是回放）：

| 件 | 位置 | 内容 |
|---|---|---|
| 交付模式与结构化结果 | `src/common/llm/llm_tool.h` | `LlmDeliveryMode{kLiveDelta,kOneShot}` + `LlmStreamOutcome{ok,error,tokens,mode,cancelled}`。⚠️ **`LLMResult` 一字未改**（加字段即改布局 ⇒ ABI 破坏） |
| 工具侧流式扩展 | 同上 | `ILLMToolStreaming`（**独立接口** ⇒ `ILLMTool` 的 vtable 一个槽位都不动） |
| registry 侧流式扩展 | `include/agenticdsl/contract/itool_registry_streaming.h`（**新文件，不进 PDK 清单**） | `IToolRegistryStreaming` + `as_streaming_registry()` 探测 helper |
| registry 实现 | `src/common/tools/registry.{h,cpp}` | `ToolRegistry : IToolRegistry, IToolRegistryStreaming`；`call_llm_tool_stream` 探测工具 ⇒ 支持则真流式，否则一次性（`kOneShot`）；**参数合并抽成 `merge_llm_params` helper** ⇒ 两条路径同口径不漂移；成本回调两条路径都保留 |
| secure 转发 | `src/common/tools/secure_tool_registry.{h,cpp}` | 委托 wrapped registry；wrapped 不支持 ⇒ 返回失败（**不流**） |
| provider 桥接（Q1①） | `pdk/loop_agent/src/pdk_entry.cpp` | `ProviderLLMTool` 同时实现 `ILLMToolStreaming` ⇒ 走 provider `generate_stream` 的 **delta**；请求构造**复用** `build_request`（两条路径共用）；**累计型 provider 防护**（新块以已交付全文为前缀 ⇒ 只发新增后缀；该判定只在「确定是累计型」时生效 ⇒ 不误删合法重复正文） |

⚠️ **vtable 安全性核对**：`ToolRegistry` / `SecureToolRegistry` 的多继承会改**它们自己**的 vtable ⇒
但二者都是**具体类**（宿主内），**无外部继承**（核对：仅 `tests/test_mcp_startup_concurrency.cpp` 的
测试内派生类 ⇒ 同仓重编）⇒ 安全。`IToolRegistry` / `ILLMTool` 的 vtable **零变化** ⇒ 旧插件零影响。

### 剩余工作（第二批：`NodeExecutor` 接入 —— 行为变更部分）

| 件 | 要点 |
|---|---|
| **Q5 终态机** | 前导纯空白**先暂存**、遇首个非空白再按序释放；整份纯空白 ⇒ **零 chunk 外发 + 错误关闭**；**仅成功**时提交 `output_key`（失败/取消不得把部分文本写成成功终态）；**所有退出路径**都关 sink（成功 `close(nullopt)` / 失败 `close(error)` / 取消 `close(Cancelled)`）；已发部分保留，由消费方 drain 后查 `error()` |
| **Q3① 字节契约** | sink 继续收 **JSON 字符串编码** ⇒ 增量分片须能拼回合法 JSON 字符串（首块带起始引号、末块带结束引号、中间为转义后的增量；⚠️ 需 UTF-8 **carry** 避免切断多字节码点） |
| **Q4① 并行** | 同一 sink **同时只允许一个活动流** ⇒ 并行流式节点**串行化**（消除「两条长流交错 + 先结束者 `close()` 让后一节点 push 失效」） |
| **取消 token 断链** | `execute_node` 收到 `stop_token` 却**没传**给 `execute_dsl_node`（`node_executor.cpp:52-79`）⇒ 取消语义在 `dsl_call` 上是断的 ⇒ 本批一并修 |
| **判别力测试** | **受控时序**：provider 交出首块后**暂停** ⇒ 先确认 sink 已收到 ⇒ 再允许 provider 完成 ⇒ 回放突变体在「允许完成」之前无法交付首块 ⇒ **必红** |
| **文档** | `docs/specs/dsl.md`：`dsl_call` 流式 = 真流式**但依赖工具能力**；否则一次性交出（**不得**称「一定实时」）；调用方靠 `mode` 判断 |

## D6. 选项对比

| 方案 | 结论 | 理由 |
|---|---|---|
| **A. 扩展 `ILLMTool` + `IToolRegistry`（默认实现）+ `LlamaTool` 覆盖真流式** | ✅ **采纳** | 瓶颈在工具层；默认实现 ⇒ 零破坏；`LlamaTool` 覆盖 ⇒ 真流式可达 |
| B. 把工具侧拉成 pull（`IStreamHandle`） | ❌ 否决 | **违反 ADR-0072 amendment D1/D2 的落点**（明确「走既有 provider 侧通路，**不是**把工具侧拉成 pull」） |
| C. 不实时化，只在契约里标「`dsl_call` = 回放语义」 | ❌ 否决（作为终局） | 真流式**可达**（provider 已有 `generate_stream`）⇒ 停在回放是**可避免的能力缺口**；但若实施受阻，C 是**保底**（至少不再被读成缺陷） |
| D. 在 `NodeExecutor` 里直接调 provider（绕过 LLM 工具） | ❌ 否决 | 绕过 LLM 工具的封装（prompt 模板 / 参数合并 / 工具特定逻辑都在 `call_llm_tool` 里）⇒ 破坏分层 |

## D7. 守卫与测试

- `ILLMTool::generate_stream` 的**默认实现**语义（一次性交出）必须被测（既有 mock 不改 ⇒ 自动覆盖）。
- `LlamaTool::generate_stream` 的真流式路径（provider delta ⇒ 累加 ⇒ 全文）需测。
- `dsl_call` 流式分支的判别力点必须用**受控时序**（oracle 指出「首个 chunk 早于终态」**不够** ——
  若「终态」指 `close()` 或 `execute_node` 返回，**回放同样满足**）：
  provider 交出第一块后**暂停** ⇒ 测试先确认 sink 已收到 ⇒ 再允许 provider 生成后续块与终态。
  ⇒ 回放突变体（先拿全文再切片）在「允许完成」之前**无法交付首块** ⇒ **必红**。
- ⚠️ 并行场景的判别力：两个节点共享**一个** sink（`node_executor.h:117-120`）⇒
  `execute_parallel`（`topo_scheduler.cpp:340-403`）下两条长流会**交错**，且先结束者的 `close()`
  会让后一节点后续 push 失效 ⇒ **并行策略必须裁决**（见裁决清单）。
- 闸口：`dsl_call` 的流式 chunk 同样过闸（注入标记串 ⇒ sink 里不得出现）。
