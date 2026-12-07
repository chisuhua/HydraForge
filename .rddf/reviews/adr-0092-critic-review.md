# ADR-0092 的 critic 审查记录（v2 → v3 的处置）

> **日期**：2026-12-07 ｜ **审查者**：critic `ses_db08cbfabffefrSYsBYi5lvIdB`（只读，`arch` 档）
> **判定**：**REJECT ｜ `mergeable: no` ｜ 4 BLOCKER + 6 SHOULD_FIX + 2 NITS ｜ `scope_exceeded: false`**
> 本文件是**审查留痕**（过程日志），不进 ADR 正文。
> 前序：oracle `ses_db0990ef8ffeIux0OWd9qyESxD` 判 REJECT（9 条）→ v2 → 本 critic → v3。

## 一、四个 BLOCKER：核实后**全部成立**（其中 2 条是我 v2 自己制造的）

### B1 — A1 与 D2 过渡约束互相矛盾，且 A1 对 `hidden` 可证伪

critic 指出：A1 断言「每条路径上未注入审批门 ⇒ MCP 工具被拒」，但 D2 把 `hidden` 留在允许集合，
而 `hidden` 在两条路径上都不满足 A1。我**实测确认**（新增守卫 `tests/test_hidden_exposure_boundary.cpp`）：

```
A2: 路径 1（CoordinatorBackend + 空 gate + 空 host_callback）⇒ hidden 工具 **被执行**（ok=1, handler_calls=1）
A4: 路径 2（execute_tool_calls + 空 is_model_hidden + 空 gate）⇒ hidden 工具 **被执行**
对照: 把 is_model_hidden 谓词真的启用 ⇒ 同一工具被拒（证明"执行"是谓词未启用，不是 hidden 的本质）
```

**根因链**：
- 路径 1：`coordinator_backend.cpp:106-108` 只对 `kModelOnly` 走 `gate_`；`hidden` 落 `!= kModelOnly`
  ⇒ `host_callback_` 为空时 `return true`（放行）；
- 路径 2：`ExposureAwarePolicy`（`coordinator_backend.cpp:43-73`）只对 `kModelOnly` 强制；
  `tool_call_executor.h:305-309` 的 hidden 闸口是**可选谓词**，`:507-508` 默认 `{}` ⇒ 不启用。

**处置**：A1 明确限定为 `model_only` 并注明"不覆盖 hidden"；新增 **A2/A4** 两条"当前如此"的
**回归守卫**（不是"应该如此"），并附一条**对照 SECTION** 证明 hidden 的"执行"来自谓词未启用。
⇒ 把 critic 说的"实施方不知道改 D2 还是改 A1"这个问题**消掉**：D2 的允许集合不动（附.2.2 仍是作者裁决点），
A1 收窄到它真正成立的范围，hidden 的事实单独钉住。

### B2 — spec delta 形式未定，且未承接上一轮已闭合的 BLOCKER 口径

critic 指出：D3 第 5 项写「必须在 spec delta 里显式降级」，但没说形态；而上一轮 critic 已裁定
「MCP 无生效 spec ⇒ 落点必须是新 change 的 `## ADDED`」，误用 `## MODIFIED` 的后果是归档失败。
我复核：`git ls-files openspec/specs | grep -ci mcp` = **0** ⇒ 前提成立。

**处置**：D3 新增**写死**的一段 —— 「对 #5/#6 的降级 MUST 写成**新 change 的 `## ADDED Requirements`**；
**MUST NOT** 用 `## MODIFIED`（基线不存在 ⇒ 归档失败，该失败模式已记录过）」。
并把 5 项取代义务纳入 **B6**（原为零 Verification 覆盖），每项可逐条核对，
含 `grep -c "ADR-0092" docs/active-status.md ≥ 1`。

### B3 — A2（原"四字段逐格一致"）有 2 格不可判，且当前为假却被归入"必须成立"组

critic 指出：表只有 plan/agent/yolo 三列，`force_approval_always` 无列可对；且 plan 列的"拒绝"
由 `should_execute` 恒 false 产生，**不是** `requires_approval_in_plan` 的取值 ⇒ 两字段无格可对。
同时原 A2 要求 `requires_approval_in_yolo == true` 而现状是 `false` ⇒ 今天不成立却放在组 A。

**处置**：原 A2 → 改编号为 **B7**（移入组 B"签批后必须满足"），判据从"逐格一致"改成
**显式四元组**（可判定），并写明"§D1 表格只有三列、plan 列的拒绝不来自该字段"这一
**为什么原写法不可判定**的理由，避免后来人又写回"逐格"。

### B4 — 目标编码 ≡ ADR-0004 的 `Deny` 映射，而 D3 未列 ADR-0004

critic 指出：A2 目标 `{true,true,true,true}` 与 `adr-0004-toolregistry-security.md:825` 的
`Deny → {true,true,true,true}` **逐位相同**，且 ADR-0004 是 ✅ Approved (V2)；D1 用"对消费者的禁令"
改变同一编码的语义，却未走取代/修订流程。

我核实：`adr-0004:825` = `case ToolPermission::Deny: return {true, true, true, true};` +
注释「所有模式拒绝（force_approval）」；状态行 ✅ Approved (2026-07-02)。

**处置**：D3 取代清单**新增第 7 项** = ADR-0004 §7（`:808-827`），要求加**消歧注**
「该编码不唯一标识危险度；来源判据见 ADR-0092」—— **不改变 ADR-0004 的决策**，只加注。
B7 同步写明"该编码与 Deny 逐位相同 ⇒ 必须同时满足 B6 的消歧注"。

## 二、SHOULD_FIX 处置（6 条）

| # | finding | 处置 |
|---|---|---|
| S1 | D3 漏 `tasks.md:57`（**8b**）—— 它是仓库里对 D2 最直接的否定（「审批门生效的凭证 = exposure == kModelOnly」） | ✅ 清单补为第 3 项，标为「本 ADR 的核心否定对象」 |
| S2 | D2 解除条件 1「不再有 `ExposureAwarePolicy` 这类隐式强制」可被读成"今天已满足"（`ExposureAwarePolicy` 本身就是 `IExecutionPolicy`） | ✅ 改写为「**策略实现不读 `exposure`**」，并点明按 D1.1 字面今天会被**误判**为满足 |
| S3 | D1.2 与 B2 的「或显式拒绝执行需审批的工具」分支不可判（判断"哪些需审批"本身就需要元数据） | ✅ 删掉该分支，写明「**不设**替代分支 —— 那个判断本身就需要元数据」 |
| S4 | D4 前提 2 的「无 TTY」在前提 1 成立后含义不明；headless 代价未进 §后果；全文无回滚路径 | ✅ 前提 2 改为「看该 transport 是否真能拿到答复」而非 TTY；代价新增第 5 条（CI/`--print` 下 MCP 完全不可用）；**新增 §D5 回滚路径**（触发条件 / 撤销顺序 / 不可回滚项） |
| S5 | 过程日志混入决策文档（修订史、审稿轮次） | ✅ 抬头只留一行指针；删掉正文末尾的「审查留痕」节；v1/v2 的修订史全在 `.rddf/reviews/` |
| S6 | A3 与 A2 的探针日志放在组 A 语义不当 | ✅ A3 标注守卫来源；探针结果从 Verification 移到 `.rddf/reviews/adr-0092-oracle-review.md` 的第 3 节 |

## 三、NITS 处置（2 条）

| # | finding | 处置 |
|---|---|---|
| N1 | D4 把「headless 下每次阻塞 5 分钟」写成**事实**，但那只是传给回调的默认超时上限，是否真阻塞取决于回调实现（demo 的回调立即 `return true`） | ✅ 改为「300000ms 只是上限；**是否真的阻塞取决于回调实现**」，判据改为"不答复时不得挂起" |
| N2 | 附.2 三个裁决点未标「裁决后哪些条目须改写」 | ✅ 每个裁决点后加一行依赖映射（如附.1.1 选"改用 `meta.domain`" ⇒ §D1 矩阵 / B7 / C2 全改写） |

## 四、关于 critic 的权限自述（如实记录）

critic 报告：它尝试 `git ls-files` / `ls openspec/specs/` 被 `permission.rejected` 拒绝，
遂改用 `read` / `glob` / `grep` 完成核对，git 追踪计数引用本仓既有留痕
（`.rddf/reviews/2026-12-07-pi-alignment-pending-dispositions.md:54-58`），并建议
build/verifier 侧实跑一次确认这些数字在签批时点仍成立 —— 因为同一文件 `:83-85` 记录过
`openspec/specs/` 内容在两次命令之间变动、原因未查明。

**我已在本次核对中实跑**：`git ls-files openspec/specs | grep -ci mcp` = **0**，
`git ls-files openspec/changes/archive/2026-12-05-phase4-mcp-client/` = **5 文件** ⇒ 数字仍成立。

## 五、预算

- oracle 1 轮（REJECT）→ critic 第 1 轮（REJECT，4 BLOCKER）。
- 按 `prompts/build.md` §审查配对 architect 行：BLOCKER 允许 **1 次复审**（只验闭合）。
- 本文件即第 1 轮处置记录；v3 送复审时只提交「4 个 BLOCKER 的闭合证据 + 本轮新增 diff」。
