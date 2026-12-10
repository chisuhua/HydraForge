# Design — 流式输出的脱敏闸口

> ⚠️ **本文件已按 oracle 咨询（2026-12-10）重写**。第一版有两处硬错误，均在 D0 里标出：
> ① 声称「2 个落点覆盖 4 面」（`NodeExecutor` 有**两处**不经 coordinator 的直接调用）；
> ② 把「流被抑制」当成「流不存在」，导致 V1 回退会把**终态原文**重新送出去（D4 的反向击穿）。

## D0. 事实基线（2026-12-10 实测；含第一版漏掉的三条路径）

```bash
# ① 汇聚点：所有调用链最终都走它（无 contextual 实现时退回 call_tool，那条没有 ctx ⇒ 无 chunk）
sed -n '151,168p' src/common/tools/registry.cpp
# ② ④ 的两处**直接**调用（不经 coordinator / tool_call_executor）
sed -n '598,628p' src/modules/executor/node_executor.cpp   # :603 与 :623 各一次 call_tool_with_context
# ③ 回放是**两处**，不是一处
sed -n '168,178p' src/modules/executor/node_executor.cpp   # dsl_call 回放（第一版漏掉）
sed -n '290,302p' src/modules/executor/node_executor.cpp   # tool_call 回退（streamed_chunks == 0）
# ④ 既有凭证扫描器（可复用，勿另造更弱的一套）
sed -n '75,153p' src/common/utils/credential_scan.cpp
```

**chunk 到外发面的全部可达路径**：

| # | 路径 | 是否流经 `stream_chunk` | 第一版 design |
|---|---|---|---|
| ① | Coordinator → bus | ✅ | 已覆盖 |
| ② | Coordinator → outer sink | ✅ | 已覆盖 |
| ③ | agent 回路 → bus | ✅（但 **redactor 注入链缺失**，见 D5） | 已覆盖 |
| ④ | `NodeExecutor` 直接 → sink（`:603`/`:623`，**无 coordinator**） | ✅ 但**不经** coordinator/tool_call_executor 的包裹 | ❌ **漏** |
| ④′ | `tool_call` 回退（`streamed_chunks == 0`） | ❌ 绕过 | 已覆盖（1 处） |
| ④″ | **`dsl_call` 回放**（`:170-176`） | ❌ 绕过 | ❌ **漏** |

**范围外（必须显式列出，否则会被读成"闸口保证了一切"）**：
- 工具**终态结果**的去向：模型回填、超长输出落盘（`tool_output_truncation.h`）、会话 JSONL、审计。
- post-hook 之前已经发出的 chunk（不可撤回）。
- **PDK 插件自建的外发通道**（自己写文件 / stdout / 自建 IPC）—— 闸口只约束 `stream_chunk` 回调与
  两处显式回放路径。
- ④″ 的**敏感抑制**（LLM 工具无 `ToolMetadata` ⇒ 无法判定）：该路径只适用「有 redactor ⇒ 基础扫描」，
  不适用「敏感 ⇒ 不产流」——见 **D4.1**。

---

## D1. 落点 = **1 个汇聚点 + 2 处回放**（不是 4 个面，也不是"2 个包裹点"）

**决策**：

1. **汇聚点**：`ToolRegistry::call_tool_with_context`（`registry.cpp:151`）—— 在调用 handler 之前，
   若 `ctx.stream_chunk` 非空，**就地包一层** redactor 再传给 handler。
   - 覆盖 ①②③④ **全部增量路径**（它们最终都从这里 dispatch）。
   - **只包一次** ⇒ 无重复脱敏（若在 coordinator 与 tool_call_executor 各包一次，两者叠加时会对同一块脱敏两遍）。
   - redactor **随 `ToolCallContext` 传入**（D2），**不**绑定到共享 registry（否则 session 间串）。
2. **回放路径（2 处，单独接）**：`tool_call` 回退（`:293-301`）+ `dsl_call` 回放（`:170-176`）。

**为什么不在「coordinator + tool_call_executor」各包一次**（第一版的方案）：
`NodeExecutor` 在无 coordinator 时**直接**调注册表（`:603`/`:623`）⇒ 那两条路径压根不经过这两个包裹点。
⇒ 第一版的「2 个落点」是**漏的**，只是当时没测到。

---

## D2. 接口：redactor 经 `ToolCallContext` 传入（非拥有）

```cpp
// ToolCallContext 末尾追加（additive；默认空 ⇒ 既有行为不变）
IStreamRedactor* stream_redactor = nullptr;            // 非拥有；调用方保证活过本次调用
std::shared_ptr<StreamGateCounters> stream_counters;   // **调用方建 / 闸口写 / 调用方读**
```

```cpp
struct StreamGateCounters {          // per-call；**不得**放 registry / redactor 成员
  std::atomic<std::uint64_t> offered{0};    // 工具调过回调的次数
  std::atomic<std::uint64_t> emitted{0};    // 实际写出外发面的块数
  std::atomic<std::uint64_t> rejected{0};   // 被 redactor 拒绝的块数
  std::atomic<bool> suppressed{false};      // 敏感 + 无 redactor ⇒ 整体抑制
};
```

⚠️ **为什么必须挂在 ctx 上（评审判定的第 1 个 BLOCKER）**：`call_tool_with_context` 收的是
`const ToolCallContext&`，若计数只放栈上/ctx 副本内，**帧外不可观测** —— 而三个消费者全在帧外：
`node_executor.cpp:293`（回放决策）、`:170-176`（`dsl_call` 回放）、
`tool_coordinator.cpp` / `tool_call_executor.h:227`（`end` 的流摘要）。
⇒ 用 `shared_ptr` 让「调用方建、闸口写、调用方读」成立。⚠️ 调用方**必须**在建 ctx 时就分配，
否则回落到 `suppressed` 语义（见 D4 的兜底：计数缺失 ⇒ 按不可回放处理）。

```cpp
// include/agenticdsl/contract/i_stream_redactor.h
struct RedactionContext {
  std::string tool_name;
  bool tool_sensitive;        // classify_tool_sensitivity(...).sensitive
  SensitivityBasis basis;
};

class IStreamRedactor {
 public:
  virtual ~IStreamRedactor() = default;

  // 就地改写；返回 false ⇒ **拒绝**（该块不得出现在任何外发面，也不是发空串）。
  // ⚠️ 实现 MUST NOT 在内部保存跨调用的可变状态（并行调用会串）—— 见 D5。
  virtual bool redact(std::string& chunk, const RedactionContext& ctx) = 0;

  // 可选：流终止时把**redactor 自己的** carry 交出。没有 carry 的实现返回 false 即可。
  // ⚠️ 它**不**负责工具内部的 UTF-8 carry（那是生产者的，见 D8）。
  virtual bool on_stream_end(std::string& tail, const RedactionContext& ctx) { return false; }
};
```

**不改 `ToolCallContext::stream_chunk` 的签名**（`std::function<void(std::string)>` 仍是推式；改它要动 17 头 + 插件）。

⚠️ **契约头的处理（评审 S5）**：`execution_policy.h` 本身在 `PDK_CONTRACT_DEPS` 里，且
`tests/test_sync_pdk_contract.sh` **硬断言 17 头** ⇒ 本 change **MUST NOT** 让它 `#include` 新的
contract 头（会断独立仓编译且让清单变 18）。⇒ 该头只做**前向声明** `class IStreamRedactor;`
（指针成员不需要完整类型），`StreamGateCounters` 定义在同头内（无新依赖）。

## D3. 语义边界（写进契约）

单块内 best-effort；**跨块不保证**（UTF-8 carry 只保证码点完整，与敏感词跨块是两个问题）；已流出不可撤回。

## D4. **关键修复**：回退条件必须基于「是否提供过增量」，不是「是否成功发出」

**第一版的致命缺陷**：`streamed_chunks == 0` 同时表示三种情况，其中两种会被 V1 回退**重新送出终态原文**：

| 情况 | 第一版行为 | 后果 |
|---|---|---|
| 工具从未调用回调 | 回放（正确） | 无增量 ⇒ 用回放 |
| **回调被调用但全部被 redactor 拒绝** | **回放终态原文** | **泄漏** |
| **敏感工具 + 无 redactor ⇒ 被策略抑制** | **回放终态原文** | **泄漏**（"不产增量"退化成"改从终态泄漏"） |

**修复**：每次调用独立记录四个计数（**per-call，不是全局**）：

```
offered   工具调用过 stream_chunk 的次数（无论下游是否接受）
emitted   实际写出外发面的块数
rejected  redactor 拒绝的块数
suppressed 是否因「敏感 + 无 redactor」整体抑制
```

回退**仅在 `offered == 0 && !suppressed`** 时允许。`offered > 0 && emitted == 0` ⇒ **不得回放**。

**fail-closed 的准确表述**（修正 oracle 指出的「只是增量通道抑制」）：

| 条件 | 敏感工具 | 非敏感工具 |
|---|---|---|
| **有** redactor | 流式 + 过闸（best-effort，D3） | 流式 + 过闸（**所有工具都过基础凭证扫描**，见 D6） |
| **无** redactor | **不产流**（`suppressed`；工具终态结果不受影响；**且禁止两类回放**） | 流式照旧（逐字节不变） |

⚠️ 这是**有意的可观测行为变更**（今天受影响的是 `shell/exec`），必须写进 `docs/specs/dsl.md` 并断言。
⚠️ 它**不构成**「敏感工具不泄密」的保证 —— 终态仍会进模型/落盘（D0 范围外）。见 D9 威胁模型。

### D4.1 **④″（`dsl_call` / LLM 工具回放）不适用「敏感 ⇒ 不产流」**

`dsl_call` 路径外发的是 **LLM 工具的文本输出**，而 LLM 工具经 `register_llm_tool` 注册、
**根本不携带 `ToolMetadata`**（`registry.cpp:208-211`）⇒ `classify_tool_sensitivity` **无输入**。

⇒ 规则（写死，避免归档后主 spec 含不可判定条款）：

| 路径 | 「有 redactor ⇒ 基础扫描」 | 「敏感 + 无 redactor ⇒ 不产流」 |
|---|---|---|
| 函数工具（`stream_chunk` 增量 / `tool_call` 回放） | ✅ 适用 | ✅ 适用 |
| **④″ `dsl_call` / LLM 工具回放** | ✅ 适用（`tool_name = node->llm_tool_name`，`basis = kExplicitFalse` 并在 `RedactionContext` 注明「LLM 工具无 metadata」） | ❌ **不适用**（否则所有 `stream: true` 的 LLM 流式会被整体抑制） |

⚠️ 若把 ④″ 也按「未表态 ⇒ 敏感」处理，后果是**所有 LLM 流式输出被静默关闭** —— 与
proposal 的 Out of Scope 和 D4 的「今天受影响的是 `shell/exec`」直接冲突。⇒ 必须显式豁免并写明理由。

## D5. 状态：共享**不可变配置** + **每次调用独立流状态**

- redactor **实例可以共享**（并行 worker 常用同一个），但 `redact()` **不得**保存跨调用可变状态
  （carry / 计数 / 当前 token）⇒ 需要状态的实现必须在**每次调用**内建，而非成员变量。
- 四个计数（D4）放进 `ToolCallContext` 的每次调用副本（或 `call_tool_with_context` 的栈上），
  **不得**放 registry / redactor 成员。
- **注入链必须补三处**（oracle + 评审 S1）：`BatchContext`（agent 回路）、`DSLEngine`/`NodeExecutor`（DSL）、
  以及 **`CoordinatorBackend`（`:133` 自建 `ToolCallContext`，是 chat 生产主路径）** ——
  漏第三处会让 `shell/exec` 的流式在**主产品路径**被静默关闭。
- redactor 的**所有权**在注入方（engine / 调用方），闸口只持非拥有指针（`NodeExecutor::stream_sink_`
  的 UAF 契约同理）。

## D6. 规则集：**复用既有 `credential::scan`**，不新造前缀匹配

- 仓库已有 `src/common/utils/credential_scan.{h,cpp}`（带边界与长度约束的线性扫描，已被
  `session_manager.cpp:288` 消费）⇒ 首个实现 **MUST** 基于它 + 补 Bearer 头值规则。
- 工厂名 **`make_minimal_credential_redactor()`** —— **不叫 `default`**（`default` 会暗示"够用"）。
  ⚠️ tasks 1.2 旧写法 `make_default_stream_redactor()` 已按本条统一。
- ⚠️ **遮蔽 vs 整块拒绝（评审 S6）**：`credential::scan` 只报告命中区间、**不改内容** ⇒
  最小实现 MUST **就地遮蔽命中区间**（`***`），**不**对整块返回 false —— 否则一次命中会让
  **整块内容消失**（数据丢失，且对非敏感工具也生效）。整块拒绝只留给**显式策略**，不是默认行为。
- 文档 MUST 列出：**覆盖的形态** / **不覆盖的形态**（裸值、base64/hex、JSON 转义、私钥正文、跨块）/
  规则集版本标识。
- **有 redactor 时，所有工具的流都过它**（不只敏感工具）—— 避免「显式标 `false`」成为绕过基础扫描的捷径
  （oracle 指出的激励问题：若脱敏只对敏感工具施加，作者会为了输出而错误标注非敏感）。

## D7. 性能门槛（**主门槛 = 闸口自身**；端到端比值只作参考）

| 指标 | 门槛 | 依据 |
|---|---|---|
| **闸口自身开销**（1000 块 × 64B，**有命中**） | **≤ 500 µs**（≈ 0.5 µs/块） | **2026-12-10 实测 ≈ 218–283 µs**（三次跑 218 / 260 / 283）⇒ 门槛取 ~1.8× 余量 |
| 过闸 vs 不过闸的**端到端**耗时比 | ≤ 1.5×（**参考值**，不作为门禁） | 总耗时里 bus / sink 的 IO 占大头 ⇒ 比值趋近 1.0，看不出闸口真实代价 |

⚠️ **本条量级在初稿里写错了**（初稿写「≤ 50 µs / 1k 块」= 50 ns/块）—— 实测 `credential::scan`
对 64B 文本约 **0.27 µs/块** ⇒ 50 µs/1k 块**不可达**。⇒ 按实测修正为 500 µs/1k 块。

可复跑：`bash scripts/check-stream-redaction-perf.sh`（ctest `housekeeping_stream_redaction_perf`），
基准程序 `tests/support/stream_redaction_bench.cpp`（输出 `total_us` / `per_block_us`）。

超门槛 ⇒ 先优化实现（避免每块分配、缓存编译后的规则），**不得**放宽门槛。

## D8. 终止语义：只承诺代码能兑现的部分

oracle 指出第一版混了**两种 carry**：

| 谁 | carry 是什么 | 能否控制 |
|---|---|---|
| **生产者**（`shell/exec`） | UTF-8 尾字节，工具自己持有并无条件 flush（`pdk_entry.cpp:151-155`） | 闸口**管不到** |
| **redactor** | 敏感词跨块缓冲（若实现有） | 闸口能管 ⇒ `on_stream_end` |

⇒ **收窄为**：
- 正常返回：redactor 的 `on_stream_end` 尾块过闸后发出；随后 `tool.execution.end`。
- **超时/取消**：**不**承诺「丢 tail」（工具侧的 carry 已无条件 flush，闸口无法撤回）⇒
  只承诺「redactor 的 tail 丢弃」+ `tool.execution.end` 带流状态摘要（D8.1）。
- ⚠️ 第一版写的「超时必丢 tail」是**无法兑现的承诺**，已删除。

### D8.1 流状态摘要（不篡改工具终态）

`tool.execution.end` 的 `ok` / `error_code` **继续只表达工具结果**（不改语义）。另加**可选**字段
（若无脱敏活动则省略，保持既有载荷不变）：

```
stream: { emitted: N, rejected: M, suppressed: bool, truncated: bool, ruleset: "minimal-credential/v1" }
```

（`truncated` = 流因超时/取消/错误**提前结束**；它只描述**流**，与 `ok`/`error_code` 的工具语义分开。）
⚠️ **省略条件（可判式）**：`redactor 未注入` **或**（`offered == 0 && !suppressed`）⇒ 省略该字段
（既有载荷逐字节不变）。
⚠️ **可达性（评审 S2）**：`end` 事件只在 **coordinator 路径**与 **agent 回路**（`EndEmitGuard`）发射；
DSL 无 coordinator 路径**不发射 end** ⇒ 摘要在那条路径上不可得，AC-5 的「四态可区分」只在这些路径成立。
⚠️ **会话 JSONL 副作用（评审 S4）**：`SessionWriter` 把 `payload.data` 整体写入会话 JSONL ⇒
`stream{}` 会落进持久化格式。本 change **接受**这一点（体积小、无内容）并写入 ADR-0068 附录 A 的
`tool.execution.end` 行；若将来要排除，须单独改 `session_writer` 的投影白名单。

用途：让下游（TUI / 日志 / 未来 replay）能区分「自然空流」「全部被拒」「策略抑制」「异常截断」——
**不用** `seq` 空洞反推（`seq` 只在接受后分配）。

## D9. 威胁模型（必须写明，否则会被读成安全保证）

本 change 的目标是 **best-effort 减险**，不是「敏感工具不泄密」：

| 目标 | 是否达成 |
|---|---|
| 消除「post-hook 之前的实时侧信道」 | ✅（有 redactor 时过闸；无 redactor 时敏感工具不产流） |
| 保证敏感内容不外泄 | ❌ —— 终态仍进模型回填 / 截断落盘 / 会话 JSONL；跨块不保证；规则集不完备 |

⚠️ 若将来目标升级为「敏感工具不得泄密」，正确手段是 **敏感工具默认不产流**（H 的 B1 选项），
而不是「以 redactor 是否存在作为放行凭证」。这一点 MUST 记录，避免后人误读本 change 的安全等级。

## D10. 与 H 的 B 部分（**归属必须精确，否则会与已签批 ADR 冲突**）

**本 change 实现 H 裁决 B2 的「fail-closed 降级」半边**（敏感 + 无 redactor ⇒ 不产流）。
这是一条**运行时行为变更**，因此不能只在本 change 里默默做 —— 必须同批完成：

1. **修订 ADR-0072 v1.1 amendment §H**：登记「2026-12-10 作者裁决 B2；**fail-closed 降级随闸口 change 落地**；
   默认开关与配置面（`stream: true` 与默认的优先级）仍归 `adr-0072-d1-stream-sensitive-tool-optout`」。
   ⚠️ 不改 §H 的 owner 结论，只把「哪半边在哪落地」写清。**这属 ADR 文字修订，不是决策变更。**
2. **更新 optout 提案 Status**：B 部分标「部分落地（fail-closed 半边已随闸口 ship；配置面未开始）」。
3. **改本 change 的 Out of Scope**：原写「运行时默认变更 → 独立 change」，现改为
   「**默认开关的策略面与配置面**仍独立」（fail-closed 降级已在 scope 内）。

⚠️ **不得**声称「本 change 不改任何默认行为」—— 它**确实改**了一条（敏感 + 无 redactor 不再产流）。
D4 表就是那条变更的规格。
