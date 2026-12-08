# 新会话交接：Pi 对齐剩余任务（Phase 4 出口之后）

> **日期**：2026-12-08 ｜ **来源会话**：builder（ADR-0092 组 B 实施 + 差距梳理会话）
> **取代** `2026-12-08-yolo-turn-loop-e2e.md`（其任务已 ship 归档，勿再用）
> **本文件刻意写得很薄**：判据在仓库里且被 commit 跟踪；交接只放 ① 指针 ② 跨会话易失、新会话推不出来的事实。
> ⚠️ **不要**把 AC / tasks / 代码抄进来：那是第二套真源，会很快漂移（本仓 Pattern #10 已记 8 例）。

---

## 一、起点状态（先跑这几条，再动手）

```bash
cd /workspace/main/HydraForge
git log --oneline -3        # HEAD 应为 8261a6ce 或其后续
git status --short          # 期望：干净
ls -d openspec/changes/*/ | grep -v archive | wc -l    # 期望：0（本批每个任务各开一个）
```

**门禁基线（2026-12-08 实测，本批的对照组）**

| 项 | 值 |
|---|---|
| 根 scope（**`build-test`**）`-LE must_realllm -j2 -E test_skill_interpreter` | **340/340**（2026-12-09：+`caller_layer` 守卫 binary 1） |
| examples 子 scope（**`build-test/examples/pdk_chat_demo/tests`**）`-LE must_realllm` | **51/51** |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / **0 DRIFT 0 WARNING** / ✓（101 份） |
| 覆盖率（as-built §三.2） | **O1 61 / 加权 66.0/81 = 81.5%**（2026-12-09：#17 🟡→✅）⇒ Phase 4 出口两门已达线 |

```bash
# 对照组必须在这个目录跑（上面的数字按它实测）：
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --output-on-failure
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm --output-on-failure
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
```

⚠️ **`build/` 已过期（CMakeCache 2026-10-19）——不要用它判断回归**，一律用 `build-test`。
⚠️ `-j2` 在低负载可用；`load average` 高时回退 `-j1`。

---

## 二、任务清单（按「价值 / 风险」排序，**不是**按编号）

完整依据见 [`docs/architecture/2026-12-08-pi-alignment-gap-review.md`](../../docs/architecture/2026-12-08-pi-alignment-gap-review.md)
（21 条逐条核验 + 三档优先级 + 诚实边界）。**这里只放指针和易失事实，不重复 AC。**

### A. `caller_layer` 缺失（✅ **已闭合 2026-12-09**，`2026-12-08-fix-node-executor-caller-layer`）

**问题**：`dispatch_to_tool` 只设 `call_count_this_session` / `target_path`，**从不设 `caller_layer`**
⇒ `ToolCoordinator::execute` 第一步 `parse_layer(ctx.caller_layer)` 对空串**抛 `invalid_argument`**
⇒ 被 catch 成 `ErrorCode::Unknown` 返回，**在审批判定之前**。
⇒ 「DSL `tool_call` 节点 + 注入裸 `ToolCoordinator`」这条路径**恒失败**。

**现场（已核）**：
- `src/modules/executor/node_executor.cpp:548-550`（`ToolCallContext tool_ctx;` 只填 2 个字段）
- `src/common/tools/tool_coordinator.cpp:682`（`parse_layer(ctx.caller_layer)`）
- `src/common/policy/layer_profile.cpp:28-34`（空串 ⇒ throw）

**这是既有缺陷**（`git show <本轮之前的 commit>:src/modules/executor/node_executor.cpp | grep -c caller_layer` = 0）。

⚠️ **两条必须知道的事实**：
1. **生产两处 host 都不踩**：`DSLEngine` 恒注入 `ApprovalHandler`（`engine.cpp:110/463` ⇒ 走另一分支）、
   demo 注入 `ToolCoordinator`（`main.cpp:1037`）。所以这是「库使用者可能踩」而非「线上炸」。
2. **它卡住了 B2 的守卫方式**：现行 `tests/test_dispatch_metadata_from_registry.cpp` 走的是
   `approval_handler_` 分支；修好本项后**应补一条 coordinator 分支的用例**，否则 ADR-0092 B2
   的「coordinator 路径也能看到注册元数据」永远无守卫（这条限制写在
   `openspec/changes/archive/2026-12-08-adr-0092-group-b-implementation/specs/.../spec.md` 的
   「路径限定」注里）。

**要决定的一件事**：`caller_layer` 该填什么？
- 选项 1：填 `"workflow"`（DSL 执行层 → L2 完全允许，与既有语义一致）；
- 选项 2：从 `ExecutionSession` / 节点元数据推导（更准，但没有现成来源）。
⚠️ 这是**语义选择**，不是纯实现 ⇒ 不确定时先问用户，不要默认选一个。

### B. PDK 双仓同步（✅ **已做 2026-12-08**，但 D 又改了 2 个 contract 头 ⇒ **需再同步一次**，见 D 段）

**事实**：`src/common/policy/execution_policy.h` 在 `scripts/sync-pdk.sh` 的
**`PDK_HEADER_DEPS`**（`:49-52`，**不是** `PDK_CONTRACT_DEPS`）里 ⇒ 它会被同步到
`/workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h`。

上一轮给它加了 `ToolCategory category = ToolCategory::Execute;`（`execution_policy.h:90`）⇒
**已发布副本仍是旧版**（实测 diff 确认）。⇒ 跑一次：

```bash
PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh
```

⚠️ **跑之前**：该目录是 `git add -A` 发布 ⇒ 任何本地改动都会被**发布**出去。
2026-12-08 实测它是干净的（`git -C /workspace/main/hydraforge-pdk status --short` 为空），
但**再确认一次**。

### C. ADR-0092 的 B6（✅ **已核完 2026-12-09**，`2026-12-08-adr-0092-b6-verification`）

ADR-0092 §D3 的「6 项取代义务 + 1 项登记」逐条核对。指针：
`docs/adr/adr-0092-external-tool-security-defaults.md` §D3 表 + §Verification 的 B6 行。
附注：那是 **4.3 change 的 design/spec 文档面**（4.3 已归档）⇒ 需查
`openspec/changes/archive/2026-12-07-phase4-session-ux-trust/` 内的文本。

### D. Pi #17 思考级别落 entry（✅ **已于 2026-12-09 闭合**）

**原描述**：`#45` 已把 thinking level 做进 provider（`model_catalog.h` + `request_options.h`），
但会话 entry 里没有它 ⇒「只差『像 `model_change` 那样 append 一个 entry』」，估 **~0.5 天**。

**⚠️ 该描述已被 2026-12-09 的实施实测订正 —— 别照抄旧估计**：

| 原假设 | 实测事实（2026-12-09） |
|---|---|
| 「只差 append 一个 entry」 | **今天没有任何运行期路径能改思考级别** ⇒ 只加 entry 是**无源之水**（记不了「变更」） |
| 「~0.5 天」 | 真实范围 = **运行期 setter + 传播链 + entry**（6 个环节），且触及 **1 个 PDK contract 头**（`illm_turn.h`）⇒ **必须跑 PDK 双仓同步** |
| 「thinking level 已在 provider 层做完」 | ⚠️ **只有一半对**：`LLMConfig::thinking_level` 字段存在、`resolve_request_options`（`cloud_adapter.cpp:363`）**能消费**它；但**没有任何一处设置过它** —— `llm_config.json` **没有** `thinking_level` 键、adapter 的 `effective` 只从 `config_` 覆盖 `provider`/`top_p`（**不含** `thinking_level`）⇒ **thinking level 此前根本无法被设置**（**#45 落地的是「机制」，不是「有人真的设它」**） |

实测的 6 个缺口环节：`TurnRequest`（无字段）/ `TurnProviderAdapter`（只拷 `model`）/
`HarnessConfig`+`AgentHarness`（无字段无 setter）/ `AgentConfig`+`ChatSession`（无字段无 setter）/
`SessionManager`（无 entry）/ 投影类型表（`session_manager.cpp:166` 无 `thinking_level`）。

**落地**（`2026-12-09-pi17-thinking-level-entry`）：
`ChatSession::set_thinking_level()` → `AgentConfig` → `HarnessConfig` → `TurnRequest::thinking_level`
→ `TurnProviderAdapter`（**`if (has_value)` 才覆盖**，不可无条件赋值）→ `params.thinking_level`
→ 落一条 `thinking_level` entry（**可读名**载荷、不进上下文、登记为**已知**类型）。
守卫 3 binary / 6 例；3 条负向对照实测变红后还原。

**陷阱（仍然成立）**：#17 与 #45 是**同一个能力的两侧**（#45 能力侧 = ✅）——
**不要**把 #17 当「重新实现 thinking level」做；本 change **不碰** #45 的任何语义
（目录声明 / 请求携带 / 按模型裁剪的可读拒绝）。

**覆盖率影响**：#17 🟡→✅ ⇒ **O1 60→61**、加权 **65.5→66.0/81 = 81.5%**
（as-built §三.2 汇总表已加 2026-12-09 行）。

### E. Pi #35 `tool.execution.update`（⚠️ **需作者裁决**，见该段末的实测补充）

**现状**：`tool.execution.start` / `.end` 有，**`.update` 零命中**。Pi 用它承载流式部分输出。
⚠️ 与 #35 已闭合的部分（「每条必有 end」由 `ExecutionEndGuard` 保证）**不要重复做**。

**⚠️ 2026-12-09 实测补充（E 的规模估计同样偏乐观）**：
`IToolRegistry::call_tool` 返回**完整** json，**无流式接口**；工具层无
`partial`/`progress`/`chunk` 概念；本仓的流式是 **LLM 响应**流式，**不是工具输出**流式
⇒ **今天没有 `tool.execution.update` 的生产者** ⇒ 只加主题 = 死代码
（同 #33/#41 口径）。⇒ E 需要**作者裁决**走哪条路：
① 建流式工具输出生产者（触及 `IToolRegistry` ABI ⇒ 又一次 PDK 同步）；② 按 N/A 登记
（**需明确推翻 2026-12-04 的订正**）。

### F. Pi #67 的说明（**没有独立任务**）

**别被「22/33」误导**：`docs/research/2026-12-03-pi-rpc-command-inventory.md` §三.2 有权威拆分 ——
33 条里 **5 条「无对象」**（本仓无对应机制）+ **6 条「未实现」**，且那 6 条**各有归属**：

| 命令 | 归到哪 |
|---|---|
| `bash` / `abort_bash` | **#76**（用户 `!` bash） |
| `export_html` | **#75**（导出/分享） |
| `set_auto_compaction` | **#78**（设置面） |
| `set_auto_retry` / `abort_retry` | **#77**（agent 级重试） |

⇒ 原文写的「**#67 的有效分母 = 27，实做 22/27**」。**#67 自己没有独立可补的剩余命令** ——
补它等于做 #75/#76/#77/#78。⇒ **本项应并入 G 组（K 组）一起排，不要单独当任务做**。

### G. K 组（UX，可延后；**#67 并入此处**）

`#72` 斜杠命令（~3 天）> `#73` CLI 参数（~2 天）> `#78` 设置面（~2 天）> `#74` 会话命令（~1 天）>
`#77` agent 重试（~1 天）> `#53` 事件面（~2 天）。
⚠️ **`/trust` 与 `/mcp` 的依赖已解除**（4.1/4.3 已 ship）⇒ 是 K 组里最容易先落地的两条。

### 不建议做（先看清理由再决定）

| 项 | 理由 |
|---|---|
| **#33 codemode 档** | 它补的是 **#41 codemode 范式**的一档，而 #41 记为「范式差异、**不计分**」⇒ 补了不加分 |
| **#79 / #80 / #81（+ #52 的 UI 面）** | 都依赖「组件模型」改造（当前是行编辑界面）⇒ **交互面重写项目**，应整体立项，不是零散任务 |
| #26 / #49 / #59 | 已裁定**不采用**（不要重开） |

---

## 三、跨会话易失事实（新会话推不出来）

### 1. ADR-0092 组 B 已全部落地，只剩 B6

组 A 全成立；组 B 的 **B1/B2/B3/B4/B5/B7 已 ✅（2026-12-08）**，**B6 部分/未核**。
⇒ 不要再把 B1/B2/B7 当待办（上一轮已 ship `7868cf99`）。

### 2. 无策略路径的判定是「策略」，不是 `node_executor` 里的 if/else

ADR-0092 **D6** 明文禁止在 `node_executor` 里另写审批判据。现行实现 =
`src/common/policy/fail_closed_readonly_policy.{h,cpp}`（`FailClosedReadonlyPolicy`，
五方法）+ `ApprovalHandler`。**改这一格 MUST 走该策略**，否则违反 D6。

### 3. `--yolo` 在 demo 的默认工具集上**无可观测作用面**

`config.json` 的 `agent.tools` 里，需要审批的（`fs/write` / `shell/exec`）都带
`force_approval_always = true` ⇒ 开不开 `--yolo` 都要问。作用面只在「需审批但无底线」的工具上可见。
守卫：`examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp`（6 cases / 35 断言）。
⇒ 不要以为 `--yolo` 能「解锁」什么；也不要把它当「全放行」写进文档。

### 4. 三个会产出假结论的坑

| 坑 | 事实 |
|---|---|
| **`file(GLOB)` 不增量** | `tests/CMakeLists.txt:296` 是 `file(GLOB "test_*.cpp")` ⇒ 新增 `tests/test_*.cpp` **必须重新 configure**，否则新用例根本不进 ctest（数字看着「没多」不是没写进去） |
| **examples 树无自动链接** | `examples/pdk_chat_demo/tests/CMakeLists.txt` 里每个测试都要显式 `add_executable` + `target_link_libraries` + `add_test`（**59 处**，无 GLOB） |
| **`std::filesystem::path` 的 `operator<<` 带引号** | 用 `std::quoted` ⇒ 别把 path 直接塞进 JSON（4.4 实测踩过：配置变非法）。用 `.string()` |

### 5. 两条既有 flake（**别当新回归**）

- `test_skill_interpreter` 7.8c / 7.S29-1：AGENTS.md 已记录 ⇒ 门禁长期 `-E` 排除合法。
- `test_chat_session_cancellation`：AGENTS.md **未**记录为 flake ⇒ **不得**写进长期 `-E`；红了单跑确认。

### 6. 独立 PDK 仓在哪、怎么同步

- 路径：`/workspace/main/hydraforge-pdk`（**不是** `/tmp` 那个）
- 入口：`PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
- ⚠️ 该目录是 `git add -A` 发布 ⇒ 本地改动会被**发布**出去；跑前先 `git status` 确认干净
- ⚠️ `PDK_CONTRACT_DEPS`（17 头，只含 `contract/*.h`）与 `PDK_HEADER_DEPS`
  （含 `common/policy/execution_policy.h`）是**两个不同的列表**，别混

---

## 四、每项任务的收口流程（本仓惯例，照做）

1. **开 OpenSpec change**（5 文件）= `.openspec.yaml` / `proposal.md` / `design.md` /
   `tasks.md` / `specs/<name>/spec.md`；`openspec validate --strict` 必须 valid。
2. TDD：先写用例确认真失败（RED）→ 实现 → **负向对照实测变红后还原**。
3. 门禁：§一 的四条命令 + `openspec validate --strict`。
4. **critic 增量评审**（`review_profile: plan, build`）→ BLOCKER 全闭 → 归档（`git mv` + `git add -f` **单目录**）。
5. commit 带 `[Reverse Indicator]` 五字段；**`git add` 与 `git commit` 分两次调用**（commit 命令串里
   不要带 `cd` / `&&`，用 shell 的 `workdir`）；**push 前问用户**。
6. 若动了覆盖率口径 ⇒ 同步 as-built §三.2 的复算；只做 K 组/补口一般**不动**覆盖率。

---

## 五、启动提示词（复制即可）

```
在 /workspace/main/HydraForge 继续 Pi 对齐的剩余任务。

先读 `.rddf/handoffs/2026-12-08-pi-alignment-remaining-tasks.md`（§三 是跨会话易失事实，别跳），
再读 `docs/architecture/2026-12-08-pi-alignment-gap-review.md`（21 条逐条核验 + 三档优先级）。

建议顺序（详见交接 §二）：
A. ~~caller_layer 缺失~~ ✅ 已闭合（取值 "workflow"，作者 2026-12-09 裁定）
B. ~~PDK 双仓同步~~ ✅ 已做（但 D 改了 contract 头 ⇒ 收尾时要再同步一次）
C. ~~ADR-0092 B6 核对~~ ✅ 已核完
D. ~~Pi #17 思考级别落 entry~~ ✅ 已闭合（2026-12-09）
E. Pi #35 tool.execution.update
（#67 无独立剩余 —— 它的 6 条缺项各有归属 #75/#76/#77/#78，见 §二.F）

要点（勿凭记忆）：
- 门禁都在 `build-test`：根 340/340、examples 51/51、adr_lint ✓、docs_drift 0/0、index ✓；
  `build/` 已过期别用；
- 新增 `tests/test_*.cpp` 必须重新 configure（GLOB 不增量）；examples 树无自动链接；
- ADR-0092 组 B 的 B1/B2/B7 已 ship，只剩 B6 ⇒ 不要重做；
- 无策略路径的审批判定 MUST 走 `FailClosedReadonlyPolicy`（D6 禁止在 node_executor 写第三套判据）；
- `--yolo` 在 demo 默认工具集上无可观测作用面（要问的工具都带底线）；
- TDD：先写用例 ⇒ 负向对照实测变红 ⇒ 再改实现；
- commit 带 `[Reverse Indicator]` 五字段；`git add` 与 `git commit` 分两次调用；push 前问用户。
```

---

## 六、更远的 backlog（本批之后）

| 项 | 规模 | 性质 |
|---|---|---|
| **#75/#76**（导出面 / 用户 `!` bash） | 各 ~2 天 | ❌ 缺失；`#64` 已按落点 (a) 关闭 ⇒ **不阻塞** |
| **#52/#81 扩展 UI** | — | 与 #79/#80 同属「交互面重写」，应整体立项 |
| **ADR-0092 §D2 的解除条件** | — | `ExposureAwarePolicy` 仍读 `exposure`；`host_callback_` 缺省仍是 `return true`（4.3 已在 demo 侧接上，库侧默认未变） |
| `trust.json` 写盘 `0600` + `fsync`；`plugins[]` 的 `type=skill` 门控口径 | ~0.3 天 | 安全卫生（4.3 已登记未修） |
| ADR-0073 D3 / ADR-0058 的「`ToolCoordinator` 生产零实例化」**已过期** | ~0.2 天 | 纯文档（防据此做错决策） |
| **T6.5**：`IToolRegistry` 并发语义要不要 ADR 归属 | — | **需作者裁定**（已卡两批） |
