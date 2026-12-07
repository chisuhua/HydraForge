# Pi 测试与示例资产盘点 · 可移植性判定（2026-12-05）

> **起因**：Phase 4.1 MCP 客户端收口后，检查「Pi 对齐的测试用例覆盖情况」以及
> Pi 项目的测试/示例能否参考移植。
> **方法**：只读盘点 `/workspace/main/pi`（全部结论带 `path:line`），
> 与 HydraForge 侧实现逐条对照；对照中发现的缺口**先在本仓代码里核实存在**，
> 不凭「Pi 有这条测试」推定「我们没有」。
> **委派说明**：本次原计划派 `explore` 子会话做盘点，但其模型不可用
> （`Model unavailable`）⇒ 按降级规则**未换模型重试**，由主会话自查完成。

---

## 一、许可与可移植性（先决条件）

| 项 | 结论 | 证据 |
|---|---|---|
| 许可证 | **MIT**（Earendil Inc., 2026） | `/workspace/main/pi/LICENSE:1-3` |
| 是否有「禁止复制/再分发」类声明 | 未找到 | 根目录仅 `LICENSE` / `AGENTS.md` / `CONTRIBUTING.md` / `SECURITY.md` |
| ⇒ 判定 | **可以移植测试设计**；MIT 要求保留版权声明。 | — |

⚠️ **移植口径建议**：移植**断言与场景设计**（写成 C++ 等价用例），
**不逐字搬代码**（TS→C++ 本就要重写）。这样既避开语言栈差异，也免去声明管理的复杂度。

---

## 二、规模与框架

- 12 个 package：`agent` `ai` `chord` `codemode` `coding-agent` `durable` `env`
  `evals` `mcp` `schema` `telemetry` `tui`
- **测试文件 1420 个**，分布：`coding-agent` 380 · `chord` 274 · `ai` 201 · `durable` 109 ·
  `tui` 50 · `mcp` 16 · 其余各 5–10
- 框架 **vitest 4.1.12**（`packages/coding-agent/package.json`：`"test": "vitest --run"`）
- **命名规律**：`coding-agent` 的测试**绝大多数以 issue 号命名**
  （`2781-skill-collision-precedence`、`2835-tools-allowlist-filters-extension-tools`、
  `5998-blocked-tool-terminate`、`5303-bash-output-truncation`…）
  ⇒ 这是一套「每个真实缺陷沉淀一条永久回归」的机制，**不是**单元测试集合。

> **对本仓最直接可借鉴的是这个机制本身**，而非某个具体用例：
> HydraForge 已有等价理念（`tests/DSL_KNOWN_DEFECTS.md` + `check-known-defects.py` 的可翻转登记），
> 但只覆盖 DSL 语义面。Pi 把它做成了**全局默认动作**。

### 二.1 结论（2026-12-07 裁定）：**不**把「按 issue 号命名回归」升级为全局约定

判定依据（可复核，不是口味问题）：

1. **机制已等价落地且被机判**：`tests/DSL_KNOWN_DEFECTS.md`（登记表）+
   `KNOWN_DEFECT(id)` 宏（展开 `[!shouldfail][known-defect:id]` ⇒ 修好后 unexpected pass
   让 ctest 非零）+ `scripts/check-known-defects.py`（登记表 id 集合 **MUST 等于** 源码标记集合，
   两侧任一漂移即失败，注册为 ctest `housekeeping_known_defects`）
   ⇒ 本仓拿到的正是 Pi 那套的**核心性质**（编号 + 可翻转 + 漂移即红），且比它多一道集合相等校验。
2. **跨仓耦合是实打实的成本**：Pi 的编号是**它自己 issue tracker** 的号。本仓若照抄命名规范，
   守卫/文档要引用 `packages/coding-agent/...` 路径才能解释编号含义
   ⇒ 引入对本仓任何测试都**未引用**的外部仓路径依赖（Pi 资产目前只作为对照材料出现在本盘点文档里）。
3. **本仓真实痛点与它正交**：反复出现的是**提案状态漂移**（AGENTS.md Pattern #10 已 8+ 例：
   已 ship 仍标 OPEN），载体是 `.rddf/improvements/` + OpenSpec change + git log
   —— 给测试文件加 issue 号不解决它；提案 Status 闭环才解决（另见 `rddf-status-governance`）。
4. **推广面按需，而不是全量**：值得推广的是「每个已知缺陷一条可翻转编号回归」这个**模式**，
   推广时机 = **出现第二个有已知缺陷待锁的测试面**（目前只有 DSL 面）。届时直接复用
   `KNOWN_DEFECT` + 登记表脚本，成本近乎为零，不需要先立全局命名法。

⇒ 再有人提「学 Pi 给测试编号」，指到本节即可，不必重开讨论。

---

## 三、最高价值区：`packages/mcp/test/`（16 个文件 ↔ 本仓刚 ship 的 `src/common/mcp/`）

Pi 的 MCP 测试与本仓 Phase 4.1 几乎 1:1 对应，因此**立刻可用作交叉校验**：

| Pi 测试文件 | 对应本模块 | 本仓覆盖情况 |
|---|---|---|
| `naming.test.ts` | `mcp_tool_naming.cpp` | ✅ 已覆盖（且本仓更严，见 §四.1） |
| `client.test.ts` | `mcp_client.cpp` | ◔ 握手/分页/错误已覆盖；**取消与进度未覆盖**（本仓无该能力） |
| `stdio.test.ts` / `lines.test.ts` | `mcp_stdio_transport.cpp` | ◔ 帧/超时/上限已覆盖；**孤立 CR 与多消息/块未覆盖** |
| `streamable-http.test.ts` | `mcp_http_transport.cpp` | ⚠ 见 §四.2 的**三个真实缺陷** |
| `input-schema.test.ts` / `result-schema.test.ts` / `content.test.ts` / `model-content.test.ts` | `mcp_registry.cpp` | ✅ text/structured/非文本块已覆盖 |
| `config.test.ts` | `mcp_config.cpp` | ✅ 已覆盖（本仓额外拦 exposure 允许集合） |
| `output-limit.test.ts` | （本仓走通用截断层） | ⚠ 未验证 MCP 结果是否真的经过 `test_tool_output_truncation` 那条链 |
| `pipe.test.ts` | posix_spawn 面 | ◔ 本仓有 fork-hold 用例，覆盖面不同 |
| `auth-provider` / `oauth` / `sign-in` | — | 本仓本期不做（proposal out of scope） |

---

## 四、盘点过程中查出的**本仓真实缺陷**（均已在本仓代码核实）

### 4.1 先说结论性的印证（不是缺陷，但值得记录）

Pi 的 `createMcpToolName`（`packages/mcp/src/naming.ts:18-27`）**独立印证**了本仓
Phase 4.1 的四个设计决策：

```ts
const name = `mcp__${server}__${tool}`.replace(/[^A-Za-z0-9_]/g, "_");
if (name.length <= MAX_TOOL_NAME_LENGTH && !isTaken(name)) return name;
const hash = createHash("sha256").update(`${server}\0${tool}`).digest("hex").slice(0, 8);
return `${name.slice(0, MAX_TOOL_NAME_LENGTH - hash.length - 1)}_${hash}`;
```

- 前缀 `mcp__<server>__<tool>` ✓
- 长度阈值 **64**（`naming.ts:10 MAX_TOOL_NAME_LENGTH = 64`）✓ —— 与本仓
  `kMaxRegisteredToolNameLength = 64` 的取值理由（provider 上限，非规范 SHOULD 128）一致
- hash 输入 = **原始值 `server\0tool`** ✓（本仓同决策，理由也相同）
- 尾部 `_<hash>` 截断式 ✓

版本协商：Pi 也是「支持集 + 不在集内即拒绝」（`packages/mcp/src/client.ts:236`）
⇒ 与本仓**机制相同**；差别只在 Pi 的集里列了多个版本、本仓只列 `2025-11-25`（属策略选择，非缺陷）。

本仓比 Pi **更严的两处**（值得保留，别被"对齐 Pi"反向抹平）：
1. 碰撞升级 8→12→16 hex，仍同则**可读拒绝注册**；Pi 直接返回带 hash 的名字，
   若该名字也被占用则**静默覆盖**（`naming.ts:25-26` 无二次检查）。
2. 批内同名 ⇒ **一组全部加 hash**（结果与顺序无关）；Pi 是逐名 `isTaken` 判定，结果依赖注册顺序。

### 4.2 ⚠ 三个**已在本仓代码核实存在**的缺陷（Phase 4.1 今天刚 ship）

| # | 缺陷 | 本仓证据 | Pi 的对照测试 | 影响 |
|---|---|---|---|---|
| **D-1** | **HTTP/SSE 响应体无上限**：stdio 有 `kMaxStdioLineBytes = 8 MiB`，HTTP 侧**一个都没有**（未调 `set_payload_max_length`） | `src/common/mcp/mcp_http_transport.cpp`（`grep -n "payload_max"` 零命中） | `streamable-http.test.ts`：「rejects events whose data lines exceed the limit…」×3 | **违反本仓自己的硬约束 15**（"防无界缓冲 OOM"）——该约束我只落实到了 stdio 半边。恶意/异常 server 可让宿主无界缓冲 |
| **D-2** | **SSE 只认 `\n`/`\r\n`，不认孤立 `\r`**：只做「行尾若为 `\r` 则去掉」 | `mcp_stdio_transport.cpp:291,298`、`mcp_http_transport.cpp:275` | `streamable-http.test.ts`：「recognizes CR, LF, and CRLF line endings, **including CRLF split across chunks**」 | SSE 规范允许 CR 作行终止符。发 CR-only 的 server ⇒ 本仓把多条消息看成一条巨行 ⇒ 触发 D-1 的无界缓冲或误判帧错误 |
| **D-3** | **长行扫描是 O(n²)**：每次 poll 到数据都对**整个缓冲**从头 `find('\n')` | `mcp_stdio_transport.cpp:291`（循环内无扫描偏移记录） | `streamable-http.test.ts`：「reads a large event split across many chunks **in linear time**」 | 8 MiB 单行以 4 KiB 分块到达 ⇒ 约 2048 次全量扫描。Pi 专门为此写了线性时间断言，说明这是已知坑 |

⇒ **D-1 是三者中最该先修的**：它不是"没对齐 Pi"，而是**没满足本仓自己写下的硬约束 15**，
且是安全面（外部 server 不可信是本期核心前提）。

### 4.3 覆盖面缺口（能力已实现但无断言，可移植 Pi 的场景）

- **多条完整消息落在同一次读里**（一次 chunk 含 2+ 行）：本仓实现能处理，
  但 `test_mcp_stdio_transport.cpp` **没有这个用例**（Pi `lines.test.ts` 有）
- **一条消息被切成多块、跨多次读**：本仓未测（Pi `lines.test.ts` 首条就是它）
- **超限行的处置不一致**：Pi 选择「丢弃超限消息**并继续读下一条**」，
  本仓选择「**置死通道**」。两者都是确定行为，但本仓更"一刀切"——
  一条坏消息会让整个 server 掉线。**属设计分歧，需作者裁定**（见 §六）。

---

## 五、其他高价值可移植素材（按 ROI 排序）

| Pi 资产 | 规模 | 本仓相关性 | 建议 |
|---|---|---|---|
| `packages/mcp/test/*` | 16 文件 | **直接**：本仓 MCP 刚 ship | 移植 `lines` / `streamable-http` / `output-limit` 三组场景（修 §4.2 时同步落守卫） |
| `packages/coding-agent/test/agent-session-concurrent.test.ts` | 630 行 | **高**：正对应刚立项的 `tool-registry-read-safety` | 移植 4 个场景：streaming 中 `prompt()` 拒绝 / `steer()` 允许 / `followUp()` 允许 / 慢 handler 下 `message_end` **顺序持久化**。本仓队列与 steering 已有实现（#17/#18、`chat-async-io-*` 已归档），但**「慢 extension handler 下的事件顺序」这一类断言本仓没有** |
| `packages/mcp/test/output-limit.test.ts` | 79 行 | 中：本仓有 `test_tool_output_truncation`，但 **MCP 结果是否真经过该截断层未验证** | 移植「超限后保存全文 + 保留图片 + 报告保存失败」这三段**行为**断言。⚠️ **不要**移植「UTF-8 只在字符边界切」—— 本仓**已有等价覆盖**（`tests/test_utf8_chunk.cpp:54-112`，6 例含 CJK 与 emoji 混排、`max_bytes=1` 逐码点推进）；且该 improvement `fix-stream-handle-utf8-chunk-boundary` 是 **⛔ SUPERSEDED**（2026-11-27，由 `coding-agent-streaming-real` 承接），**不是 OPEN** |
| `packages/evals/`（docker + acme-server + harness/plan/report） | 6 test + 镜像 | 中：本仓 L2 reference example / `pdk_chat_demo_evolution` 是自建骨架 | 参考其「**评测器与被测体分离 + 隐藏集**」结构，对应本仓 R8/R9 反作弊红线与 E2 公开/隐藏集缺口（见 AGENTS.md §审计缺口） |
| `packages/coding-agent/test/`（380 文件，issue 号驱动） | 最大 | 结构性借鉴 | 不逐条搬；**搬机制**：真实缺陷 ⇒ 立即固化为编号回归 |
| `packages/codemode/` | 6 文件 | 低：本仓 #41 已定「范式差异，DSL 图为等价物」 | 仅参考其用例设计，不引入能力 |

---

## 六、需要作者裁定的三点（不由实施会话自决）

1. **超限消息的处置语义**：本仓「置死通道」vs Pi「丢该条继续」。
   我倾向前者对**stdio 帧错位**更安全（错位会让每条后续消息都偏移），
   但 Pi 的做法对**单个超大输出**更宽容 —— 可能是「按原因分流」：
   帧无法解析 ⇒ 置死；仅超长 ⇒ 丢弃该条并计数。**需拍板**。
2. **`D-1/D-2/D-3` 是否立刻修**（今天刚 ship 的代码，D-1 违反本期自己的硬约束 15）。
   我建议**立刻修**，且这三条与 `tool-registry-read-safety` 无关，不该混进那个 change。
3. **是否引入「编号回归测试」机制**作为全局约定（Pi 的 380 文件模式）。
   本仓已有局部实现（known-defects），推广与否属测试策略，需你定。

---

## 七、未找到 / 不确定（不编）

- **未跑 Pi 的任何测试**（本任务是只读盘点），因此「Pi 的测试全绿」是**未验证前提**。
- Pi 是否有**端到端示例会话**（JSONL 样例会话 / 录制 fixture）：
  只确认了 `apps/`、`packages/*/test/` 存在，未逐个清点 fixture 形态。
- Pi 对 provider 工具名的**字符集校验是否存在于其请求层**：未查
  （本仓同样**没有**，见下）⇒ 因此「本仓保留 `-` 和 `.` 是否会被 provider 拒」
  **属未实测**，我不据此断言缺陷。
  ⚠️ 附带发现：本仓既有工具名大量使用 `/`（`fs/read`、`loop/run`、`budget/cost_breakdown`），
  而**没有任何测试断言"下发的工具名符合 provider 字符集"**（`cloud_adapter.cpp` 零校验）
  ⇒ 这是一处独立的、比 MCP 更广泛的**未验证面**。
