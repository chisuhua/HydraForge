> ⚠️ **口径已变（2026-12-04 晚，晚于本 handoff）**：穷举式复核后补入 K 组 **#72–#81**，
> 并把 5 条「部分达成」由 ✅ 订正为 🟡 ⇒ 分母 **81**、现状 **49 ✅ / 15 🟡 = 69.8%，O1 49**。
> 本文件下面的数字是**当时**快照；**现状以 `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三 为准**。

# 新会话交接提示词：Pi 对齐 **Phase 4 开工**（接口与扩展已收口 ⇒ 生态与 UX）

> **日期**：2026-12-04｜ **来源会话**：builder
> **本文件取代** `2026-12-03-pi-alignment-phase3-exit.md`（上一轮交接；其「出口未达成」结论已被复审推翻）。
> **Phase 3 已收口**：出口四判据全绿，作者 2026-12-03 确认「达成」。
> 收口记录 = `docs/architecture/2026-12-04-pi-alignment-phase3-closure.md`（**先读这份**）。

---

## 一、起点状态（先跑复核命令，再动手）

```bash
cd /workspace/main/HydraForge
git log --oneline -3                       # 0964ade（出口确认登记）· bd73207（gap 复审）· 0df18f6
git status --short                         # 只应有 ?? .rddf/state/ledger.jsonl（**不要提交**）
ctest --test-dir build-test -LE must_realllm -j1 -E test_skill_interpreter --timeout 300   # 310/310
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                  # 44/44
ls -d openspec/changes/*/ | grep -v archive | wc -l                                          # 0
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
bash tests/test_sync_pdk_contract.sh                                                        # 0 错误（contract 头 = 17）
```

- **门禁基线**：core **310/310** · examples **44/44** · `adr_lint` ✓ ·
  `docs_drift_audit` **0 DRIFT / 0 WARNING** · `gen-improvement-index --check` ✓（99 份）· contract 头 **17**。
- **未推**：无（上一轮已 push 到 `0964ade`）；本轮新 commit 后 **push 仍需作者确认**。
- ⚠️ **高负载宿主**（load ≈ 30）时 `-j2` 会撞 2 条**既有时序断言** flake
  （`test_chat_session_cancellation` 的 `elapsed < 100ms`、`test_tool_parallel_execution` 的
  `parallel_ms < single_ms*1.5`）—— 单独跑 5/5 PASS、`-j1` 全绿 ⇒ **不是回归**。

---

## 二、Phase 3 收口（**已完成，不要重做**）

| 项 | 状态 |
|----|------|
| 出口判据 | 加权 **78.9%**（≥75 ✓；2026-12-04 新增 #71 后 = 56.0/71）· O1 **53**（≥53 ✓）· 验收任务（print/json/rpc + 插件阻断）✓ · 回归（ABI 不变 + 12 个 `.so` 可加载）✓ |
| 交付物 | **9 个已归档 OpenSpec change**（interfaces-json / interfaces-rpc / interfaces-rpc-commands / extension-hook-wiring / extension-event-catalog / extension-handler-composition-semantics / extension-persistent-state / extension-unified-registration / skills-per-turn-exposure） |
| 架构动作 | ADR-0091 §二.7.2 **H1–H7**（hook / 扩展 handler 并发契约）· objective §6.2 **P2 门禁**增补 · 缺陷 B（链接层双析构）修复 |
| 逐条状态 | **as-built §三.2 逐条矩阵（70 行）** = 唯一逐条权威；缺口归属 = as-built §四.1（17 条） |

⚠️ **口径纪律**：O1 = 53 **依赖两处记账修正**（**#31** ⚠→✅、**#50** ❌→🟡，均为**历史漏记**，
非新增能力）⇒ 引用「出口达成」必须同时引用 `docs/research/2026-12-03-pi-gap-reaudit.md`。

---

## 三、Phase 4（生态与 UX）—— 本轮的工作面

**排期/依赖/出口判据 = roadmap §六（已更新）**。开工前置：**4.1 / 4.2 无前置**；
**4.3 需 D4（安全默认：Agent 模式 + 危险工具审批）签批**；**4.4 依赖 4.3**。

| 小节 | 条目 | 现状 | 承接提案 | 落点提示 |
|------|------|------|----------|----------|
| **4.1** MCP 客户端（全局） | #42 | ❌ | `coding-agent-mcp-client` | stdio + Streamable HTTP；工具名 `mcp__<server>__<tool>`；工具走**统一 tool 管道**（审批/hook 生效）⇒ 复用现有 `ToolRegistry` + 暴露度策略，不新造管线；配置 `~/.hydraforge/mcp.json`（**全局**）。⚠️ **ADR-0076 是 MCP server 方向，不能当凭证** |
| **4.2** 模型元数据与路由 | #13 #45 #46 #47 #48 #50 | ❌×4 + 🟡×3 | `coding-agent-model-metadata` | thinking level（off..max，按模型裁剪）+ 按级别采样 + **虚拟模型层**（选择 vs 派发分离 + reason + state 落会话）+ assistant 行记**物理模型** + 多模态 content block。⚠️ 现状硬事实：`route()` 是**纯选择**、结果在 `orchestration_illm_provider.cpp:34-43` **被丢弃**；assistant 行**无模型字段**（`chat_session.cpp:884-890`）；`model_change` entry 已持久化 provider+model（⇒ #50 已 🟡） |
| **4.3** 会话 UX 与信任/权限 | #60 #61 #63 #64 | ❌×3 + 🟡 | `coding-agent-session-ux-trust` | 审批接主路径（危险工具默认询问、只读免批）+ `PathPolicy`/`ShellGuard` 生效 + **项目信任**（`.hydraforge/` 资源需 trust；决策顺序 CLI→已存→ask；持久化）+ **#63 补第二/三句声明**（第一句已有）+ **#64 需先有导出面**（当前 RPC 无 export） |
| **4.4** 项目级 MCP 配置 | #42（项目级） | ❌ | `coding-agent-mcp-client` | 项目 `.hydraforge/mcp.json` 仅在**被信任后**加载；依赖 4.3 |

**Phase 4 出口**（**阈值不变**）：加权 ≥88%（复审后可达 **92.1%**）、O1 ≥60（终态 **64**，起点 53）。

⚠️ **建议顺序**：**4.2**（纯软件面、零外部依赖、可独立验收）→ **4.1**（需一个公开 MCP server 做验收）
→ **4.3**（需 D4 签批 + 信任模型设计）→ **4.4**（依赖 4.3）。
⚠️ **4.3 是唯一被 D4 卡住的小节** ⇒ 若 D4 未签批，先做 4.2 / 4.1。

---

## 四、仍然开放（**下一会话起点**）

| 项 | 归属 | 备注 |
|----|------|------|
| **#71** 会话树 UX（**作者已裁定 `/fork` 对齐 Pi = 新会话**）：`/tree` 选中 user message 回填编辑器 + 编辑提交建分支；`/tree <id>` **真切枝**并接上 `switch_branch_with_summary()`（当前零调用方 ⇒ 换枝不可达）；`/clone` 只拷 **active branch**（当前整文件复制） | 4.3 子项 | change `2026-12-04-phase4-session-tree-ux`；⚠️ 口径：2026-12-04 新增 baseline 条目 #71 ⇒ **分母 70 → 71**、加权 79.3% → **78.9%**、O1 53 不变（Phase 3 出口判定不变） |
| **#63** 补「扩展与主进程同权限」+「如何获得真正隔离（容器/microVM）」两句 | 4.3 | 第一句已有（`docs/security.md:9-11`）；**先补后复评** |
| **#26 / #49 / #59** 三条「不采用」的显式化 | 作者拍板 | 当前在 §三.2 标「❌（不采用）」，**记分不变**；若要正式移出计分池 ⇒ 改可计上限 ⇒ 需作者拍板 |
| **TSan 实证**：并行批次下 hook / 扩展 handler 真实并发 | builder | critic 标为「推断、未验证」；静态链路已核实 |
| **扩展门控「回填内容」断言** | builder | `test_pdk_chat_session_extension_events` 现仅断言回填计数（oracle 建议补内容断言） |
| **52 个 ✅ 条目的全面重验** | 可选 | 本轮只做落地记录机检 + 16 条抽样取证 |

---

## 五、纪律（照抄，别重新踩）

1. 🔴 **`git commit` 必须单独成一条命令**（commit-gate 拒绝含 `;`/`&&`/换行的拼接）⇒ `git add` 与
   `git commit -F <msg 文件>` **分两次调用**。
2. 🔴 **`git push` 必须等作者确认**（确认一次只覆盖一次）。
3. 🔴 每个 commit 带 `[Reverse Indicator]` 5 字段（`+ new_up` / `- old_down` drop_ratio /
   `failure_traces` / `ablation` / `context_ids`）。
4. 🔴 **覆盖率口径以 as-built §三 / §三.2 为准**；baseline §三.1 只作**阶段→条目**换算基准，
   **不逐条回写**；**改状态必同步**：as-built §三 + §三.2 + §四.1 + roadmap §六/§十 +
   `gen-improvement-index.py` + `docs/active-status.md`（若动了 OpenSpec change）。
5. ⚠️ **每个 item 一个 OpenSpec change**（5 文件）⇒ `openspec validate <name> --strict` **实跑**
   ⇒ 归档（archive 在 `.gitignore` 内 ⇒ **`git add -f`**）⇒ `docs/active-status.md` 登记。
   ⚠️ 归档校验要求 **tasks 全勾** ⇒ 「遗留」写成**非 checkbox 的说明段**。
6. ⚠️ **新增测试文件后必须重跑 `cmake -S . -B build-test`**（`tests/CMakeLists.txt` 用 `file(GLOB)`）；
   examples 树是**显式注册**（两处都要加）。
7. ⚠️ **新增 contract 头 ⇒ 同步** `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS`（现 **17**）
   + `tests/test_sync_pdk_contract.sh` 的期望值（**17**）与正则枚举。
8. ⚠️ **改 ADR 决策条款 / on-disk 语义 / 出口门禁阈值 / roadmap Phase 范围 ⇒ 需切 architect**
   （本轮已切过一次：ADR-0091 §二.7.2 H1–H7 + objective §6.2 P2 门禁，走 oracle→critic 双审）。
9. ⚠️ **本仓没有 `.rddf/commit-gate.json`** ⇒ commit 不被验证门拦 ⇒ **「已验证」不是门禁保证的**。
10. ⚠️ **并发改动必须另跑 TSan**（含 hook / 扩展 handler / 工具批次）；`AGENTICDSL_BUILD_EXAMPLES` 默认 OFF。

---

## 六、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么 |
|----|----------|----------|
| **逐条现状 + 覆盖率** | as-built §三 / **§三.2 逐条矩阵** | Pi 哪条到位没有；O1 与加权 |
| 缺口归属 | as-built **§四.1** + roadmap §9.1 | 剩下 17 条归谁 |
| 排期 / 依赖 / 出口 | roadmap §五 / **§六** / §十 | 什么时候做、还剩什么 |
| 决策判据 | ADR `## 状态` + `§五 Verification` | 决策的验收判据兑现了没有 |
| Pi 口径（冻结快照） | `docs/research/2026-11-27-pi-capability-baseline.md` §二 | 机制定义（不改单条） |
| 过程 / 取证 | `docs/research/2026-12-03-pi-gap-reaudit.md` · `.rddf/reviews/**` · `.rddf/handoffs/**` | 怎么查的、谁批的 |
