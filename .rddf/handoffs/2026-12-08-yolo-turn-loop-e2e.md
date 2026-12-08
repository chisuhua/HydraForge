# 新会话交接：`--yolo` / `host_callback_` 的真 turn-loop e2e（证据补齐）

> **日期**：2026-12-08 ｜ **来源会话**：builder（Phase 4.3 收口 + Phase 4.4 全流程会话）
> **上一轮产出**：4.3 + 4.4 均已 ship 并归档，`origin/main` = `65f0e623`，**活跃 OpenSpec change = 0**。
> **本文件刻意写得很薄**：判据在仓库里且被 commit 跟踪；交接只放 ① 指针 ② 跨会话易失、新会话推不出来的事实。
> ⚠️ **不要**把要写的测试代码 / spec 内容抄进来：那是第二套真源，会很快漂移（本仓 Pattern #10 已记 8 例）。
> **修订（2026-12-08，启动前核验）**：门禁数字绑定 `build-test`；修正 backend 路径的审批拒绝文案；`--yolo` 无可观测作用面收窄到 `agent.tools` 白名单；`supports_native_tool_calls` 的 fail-fast 条件订正；补 `host_callback` 缺省放行与过期样板注释两条警戒。

---

## 一、起点状态（先跑这三条，再动手）

```bash
cd /workspace/main/HydraForge
git log --oneline -3        # HEAD 应为 65f0e623 或其后续
git status --short          # 期望：干净
ls -d openspec/changes/*/ | grep -v archive | wc -l    # 期望：0（本任务要新开一个）
```

**门禁基线（2026-12-08 实测，本任务的对照组）**

| 项 | 值 |
|---|---|
| 根 scope（**`build-test`**）`-LE must_realllm -j2 -E test_skill_interpreter` | **336/336** |
| examples 子 scope（**`build-test/examples/pdk_chat_demo/tests`**）`-LE must_realllm` | **50/50** |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / **0 DRIFT 0 WARNING** / ✓（101 份） |
| `openspec validate --strict` | valid |
| contract 头（`PDK_CONTRACT_DEPS`） | **17**（`mcp_config.h` / `chat_session.h` / `plugin_loader.h` **都不在内** ⇒ 本任务不触发 PDK 双仓同步） |

```bash
# 对照组必须在这个目录跑（上面的数字按它实测）：
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --output-on-failure
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm --output-on-failure
```

⚠️ **`build/` 已过期（CMakeCache 2026-10-19，279 tests；过滤后 266）——不要用它判断回归。**
⚠️ **`build-test` 也要先增量构建**：新增 `tests/test_*.cpp` 后必须重新 configure（GLOB 不增量），
否则新用例根本不会进 ctest（数字看着"没多"，不是没写进去）。
⚠️ `-j2` 在低负载可用；`load average` 高时回退 `-j1`。

---

## 二、这一轮已完成什么（**别重做**）

| 项 | 状态 |
|---|---|
| **Phase 4.3**（信任/权限，#60 #61 #64） | ✅ 已 ship + 归档（`archive/2026-12-07-phase4-session-ux-trust/`），critic 两轮 |
| **Phase 4.4**（项目级 MCP 配置，#42 项目级段） | ✅ 已 ship + 归档（`archive/2026-12-08-phase4-mcp-project-config/`），critic 第 1 轮 APPROVE_WITH_CONDITIONS / 0 BLOCKER |
| **覆盖率** | **65.5/81 = 80.9% / O1 60** ⇒ **Phase 4 出口两门（≥80% / O1 ≥60）同时达线**（as-built §三 是唯一权威） |
| **活跃 change** | **0** ⇒ 本任务要**新开**一个 OpenSpec change（见 §五） |
| **`--yolo` 语义收窄**（4.3 的 B1 修复） | ✅ 已落地：`--yolo` **只**跳过 `force_approval_always == false` 的工具 |
| **`host_callback_` 接线**（4.3 自查补完） | ✅ 已落地：`main.cpp:993` 把第 7 参 `host_callback` 接上（此前 `shell/exec` / `fs/write` 在 harness 路径**从不询问**） |
| **ADR-0092 组 B 的 B1/B2** | ⚠️ **不在本任务范围**：4.3 已显式划出（注册元数据传递 + 无 coordinator 直调 fail-closed）⇒ 独立 change，另立项 |

---

## 三、跨会话易失事实（新会话推不出来，必须带）

### 1. `--yolo` 在**模型可见工具集（`agent.tools` 白名单）上无可观测作用面**（这改变了任务的做法）

demo 的 `agent.tools` 白名单（`config.json`：`fs/read`、`fs/write`、`shell/exec`、`code_review/run`）里，**所有需要审批的工具都带底线**：

| 工具 | 元数据 | 判据 |
|---|---|---|
| `fs/write` | `requires_approval_in_agent = true` **且** `force_approval_always = true` | `pdk/fs_tools/src/pdk_entry.cpp:113` |
| `shell/exec` | 同上 | `pdk/shell_tools/src/pdk_entry.cpp:56` |
| `fs/read` 等 ReadOnly | 两者皆 false ⇒ **从不询问** | `pdk/fs_tools/src/pdk_entry.cpp:71` |

⇒ Agent 模式下的审批判据 = `force_approval_always || requires_approval_in_agent`
（`src/common/policy/agent_mode_policy.cpp:9-14`）
⇒ **在白名单上，`--yolo` 与不开 `--yolo` 行为完全等价**（要问的都带底线 ⇒ `--yolo` 也仍要问）。

> ⚠️ 这句**只对白名单成立**，不要写成「注册的工具里」——一 grep 就有反例：
> `pdk/budget_agent/src/pdk_entry.cpp:110-112`（`budget/alerts`）与
> `pdk/loop_agent/src/pdk_entry.cpp:519/548/573/631/862/909`（`loop/decide_react` 等 6 个）
> 都是「需审批但无底线」（`requires_approval_in_agent=true, force=false`）。
> 它们多属 lazy 激活、且不在白名单 ⇒ 当前模型看不到；但结论的**范围**必须写准。

⇒ 所以本任务的**真正目标**不是"证明 `--yolo` 放行了什么"，而是：
**① 证明底线不会被 `--yolo` 绕过；② 用一个「需审批但无底线」的工具把 `--yolo` 的作用面显形**；
**③ 把"`--yolo` 当前无可观测作用面"这个事实写进文档**（否则用户会以为它解锁了什么）。

### 2. 真正的证据缺口：`host_callback_` 分支**从未跑过真实 turn loop**

- `enable_turn_loop` **默认 `false`**（`pdk/chat_session/src/chat_session.cpp:140` 读 `agent.enable_turn_loop`）
  ⇒ demo 默认走 legacy `loop/run` 的 **child engine**，宿主工具没注册 ⇒ 失败在「tool not registered」**之前**，
  ⇒ **审批分支根本没被触达**。
- ⚠️ **demo 没有 `--turn-loop` 这个 CLI flag**（真实开关是 `config.json` 的 `agent.enable_turn_loop`）
  ⇒ `main.cpp:920` 的运行期 NOTE 写着「with `--turn-loop` off (the default)」**措辞不实** ⇒ 本任务顺手订正。
- ⚠️ **但"翻这个开关"也到不了 turn loop**：白名单里的 `code_review/run` 是 skill 插件名，**不在 `ToolRegistry`**
  （全仓只在 `skill_interpreter.h:150` 的 `allowed_tools` 与测试里出现）⇒ harness 的 strict 预检
  （`build_tool_declarations(..., strict=true)`，`agent_harness.cpp:316/421`）会直接报 **`ToolNotRegistered`**。
  ⇒ e2e **必须自建 harness**（§五 正是这么做的），不要靠"改 `config.json` 开关"复现。

### 3. 审批在哪发生（决定断言写在哪）

- **backend 存在时，executor 不碰自己的 gate**：`tool_call_executor.h:297` 的条件是
  `cx.backend == nullptr && exposure == kModelOnly` ⇒ turn-loop 路径（harness 在
  `agent_harness.cpp:684-689` 把 `config_.tool_backend` 传进 `execute_tool_calls`）的审批
  **全部**发生在 `CoordinatorBackend` 内部。
- 非 `kModelOnly` ⇒ 走 `host_callback_`（`coordinator_backend.cpp` 的回调 lambda）；
  `kModelOnly` ⇒ 走 `gate_`（MCP 工具；`test_mcp_host_e2e` 已覆盖那条分支）。
  ⚠️ **`host_callback_` 缺省为空 ⇒ 直接放行**（`coordinator_backend.cpp:107` 的 `: true`）⇒
  e2e 必须显式注入，否则「需审批」行会假绿。
- 拒绝的**可观测形态**（本任务走的 backend 路径）：`ErrorCode::PermissionDenied` + message
  **`"Approval denied by policy for tool: " + <name>`**（`src/common/tools/tool_coordinator.cpp:719-720`）。
  ⚠️ `"Tool 'X' requires approval and was denied"`（`tool_call_executor.h:328`）是
  **executor 本地 gate 路径**（`backend == nullptr`）的文案，**不是** backend 路径的 ⇒ 别断言它。
- 语义矩阵（`src/common/policy/approval_transport.h` 的头注释表格）：
  `yolo && !force_approval_always` ⇒ 直接放行；否则 ⇒ 走 `ask`，`nullopt`（headless）⇒ **拒绝**。

### 4. 可直接用的**真实产品件**（别写 test double）

| 件 | 位置 | 用途 |
|---|---|---|
| `MockLLMProvider::enqueue_tool_calls` | `src/common/llm/mock_provider.h:68` | 产出**原生**工具调用响应（真实 provider，不是 mock ITurnProvider） |
| `TurnProviderAdapter` | `src/common/llm/turn_provider_adapter.h` | L1 provider → L3 turn 体 |
| `AgentHarness` + `set_tool_backend` | `pdk/chat_session/` | 真 turn loop |
| `CoordinatorBackend` + `AgentModePolicy` | `src/common/tools/coordinator_backend.h` / `src/common/policy/agent_mode_policy.h` | 真执行 + 真审批策略 |
| `make_approval_callback` / `needs_floor_approval` | `src/common/policy/approval_transport.h` | 真审批翻译层 |
| `ToolRegistry::register_tool(name, meta, func)` | `src/common/tools/registry.h:47` | 注册**带自定义审批元数据**的测试工具 |

⚠️ harness 需 `supports_native_tool_calls = true` 才走**原生工具协议**；`false` ⇒ 自由文本 fallback
（不报错，但会忽略 `enqueue_tool_calls` 产出的原生 `tool_calls`）；**只有 `nullopt` 才在 run 启动即 fail-fast**
（`agent_harness.cpp:298`）。

### 5. 三个会产出**假结论**的坑

- **`file(GLOB)` 不增量**（`tests/CMakeLists.txt:296`）⇒ 新增 `tests/test_*.cpp` 必须**重新 configure**。
- **examples 树没有自动链接** ⇒ 新测试要显式 `add_executable` + `target_link_libraries` + `add_test`；
  依赖 core 树的 fixture（如 `mcp_fake_server`）还要 `add_dependencies`（先例：`test_mcp_host_e2e`，
  `examples/pdk_chat_demo/tests/CMakeLists.txt:1567-1605`）。
- **`std::filesystem::path` 的 `operator<<` 带引号**（`std::quoted`）⇒ 别把 path 直接塞进 JSON
  （4.4 实测踩过：配置变非法 ⇒ 被 e2e 抓红）。用 `.string()`。

### 6. 两条既有 flake（**别当新回归**）

- `test_skill_interpreter` 7.8c / 7.S29-1：AGENTS.md 已记录 ⇒ 门禁长期 `-E` 排除合法。
- `test_chat_session_cancellation`：AGENTS.md **未**记录为 flake ⇒ **不得**写进长期 `-E`；红了单跑确认。

---

## 四、指针（判据都在这里，**别再抄一遍**）

| 想知道 | 去哪 |
|---|---|
| demo 的审批接线（本任务要抽成可复用函数） | `examples/pdk_chat_demo/main.cpp:970`（`gate` lambda）+ `:993`（`host_callback`）+ `:1038`（另一处 `make_approval_callback`） |
| 询问 transport（`/dev/tty` + `poll` 有界） | `examples/pdk_chat_demo/console_approval.h` |
| 审批语义矩阵 + `--yolo` 语义 | `src/common/policy/approval_transport.h`（头注释表格） |
| Agent 模式的审批判据 | `src/common/policy/agent_mode_policy.cpp:9-14` |
| CoordinatorBackend 的两条审批分支 | `src/common/tools/coordinator_backend.cpp`（回调 lambda 里 `exposure != kModelOnly` ⇒ `host_callback_`） |
| executor 何时不碰自己的 gate / 两条拒绝文案 | `include/agenticdsl/tools/tool_call_executor.h:297`（backend 存在 ⇒ 本地 gate 不生效）/ `:328`（**仅** `backend==nullptr` 路径）；backend 路径的拒绝文案在 `src/common/tools/tool_coordinator.cpp:719-720` |
| 现成的 e2e 样板（真进程 + 真 provider + 真审批门） | `examples/pdk_chat_demo/tests/test_mcp_host_e2e.cpp`（gate 分支）、`test_mcp_project_config_e2e.cpp`（真进程 fixture）。⚠️ `test_mcp_host_e2e.cpp` 的**头注释已过期**（还写着"demo harness 路径注入空 gate / command 路径 auto-approve"，4.3 已在 `main.cpp:970/993` 改掉）⇒ 引用时以代码为准，别抄它的注释假设 |
| `--yolo` 的**文档口径**（要补"当前无可观测作用面"） | `docs/security.md` §四 的「审批：无交互通道」小节 + `docs/guides/chat-agent-cli.md` 陷阱 #9 |
| 决策依据 | ADR-0092 §D1 / §后果 1（yolo 档）、ADR-0004 §7（危险度底线） |
| 本仓收口流程样板（4.4 的完整链路） | `openspec/changes/archive/2026-12-08-phase4-mcp-project-config/`（proposal/design/tasks/spec + tasks 的「执行记录」段） |

---

## 五、下一步（**按序，不要跳**）

1. **新开 OpenSpec change**（例：`2026-12-08-yolo-turn-loop-e2e`）：5 文件
   （`.openspec.yaml` / `proposal.md` / `design.md` / `tasks.md` / `specs/<name>/spec.md`），
   `openspec validate --strict` 必须 valid。**只做证据补齐**，不改审批语义。
2. **抽 demo 的审批接线**：`console_approval.h` 里加 `make_demo_approval_gate(yolo, ask)` +
   `make_demo_host_callback(yolo, ask)`，`main.cpp` 改为调用它们
   ⇒ **生产代码零行为变化**，但测试跑的是 **demo 的真接线**（不是复制品）。
   ⚠️ 抽取后必须**逐字保持**现有语义（`gate` 与 `host_callback` 两条分支同语义）。
3. **写 e2e**：`examples/pdk_chat_demo/tests/test_yolo_turn_loop_e2e.cpp`，矩阵 5 行：
   | 工具类别 | `--yolo` | 期望 |
   |---|---|---|
   | 底线（`force=true`） | 关 / **开** | 都**拒** + 被问 1 次（**底线不被绕过**） |
   | 需审批但无底线（`requires_approval_in_agent=true, force=false`） | 关 / **开** | 拒 / **放行**（问 0 次）+ 真执行 |
   | 免审批（ReadOnly） | 任意 | 放行（从未被问） |
   ⇒ 断言要含**「被问的次数」**（区分"被问但没答复"与"压根没问"）与工具是否真执行。
   ⚠️ 测试工具的 `exposure` 保持默认 **`kDirect`**（手填 `kModelOnly` 会改走 `gate_`，不测 `host_callback_`）。
   ⚠️ 拒绝断言用 backend 路径文案 **`Approval denied by policy for tool: <name>`** + `ok == false`（见 §三.3）。
   ⚠️ backend 的 `host_callback` **必须显式注入**（缺省 `true` ⇒ 会掩盖 yolo-OFF 的拒绝）。
4. **负向对照 3 条**（逐条实测变红后还原）：
   `needs_floor_approval` 恒 false ⇒ 底线行红；`make_approval_callback` 的 yolo 分支失效 ⇒ 作用面行红；
   `AgentModePolicy::requires_approval` 恒 false ⇒ 拒绝行红。
5. **文档**：订正 `main.cpp:920` 的「`--turn-loop`」措辞（真实开关 = `agent.enable_turn_loop`）；
   `docs/security.md` §四 + CLI 陷阱 #9 补「`--yolo` 的语义边界 + 白名单工具集上无可观测作用面」。
6. **收口**：critic（增量，`review_profile: plan, build`）→ 处置 → 归档（`git mv` + `git add -f`
   **单目录**）→ 覆盖率**不动**（不涉及 baseline 条目）→ commit（带 `[Reverse Indicator]` 五字段）→
   **push 前问用户**。

---

## 六、启动提示词（复制即可）

```
在 /workspace/main/HydraForge 继续 Phase 4.3 遗留的证据缺口：`--yolo` / `host_callback_` 的
**真 turn-loop e2e**（证据补齐，**不改审批语义**）。

先读 `.rddf/handoffs/2026-12-08-yolo-turn-loop-e2e.md`（§三 是跨会话易失事实，别跳），
再按 §五 的 6 步按序做。

要点（详见交接文件，勿凭记忆）：
- `--yolo` 在 demo 的 `agent.tools` 白名单上**无可观测作用面**（要问的工具全带底线）⇒ 任务是
  ①证底线不被绕过 ②用「需审批但无底线」的工具把作用面显形 ③把该事实写进文档；
- 真正的缺口是 `host_callback_` 分支从未跑过真实 turn loop（`enable_turn_loop` 默认 false
  ⇒ 走 legacy child engine ⇒ tool not registered）；
- 先把 demo 的审批接线抽成 `console_approval.h` 里的可复用函数，让测试跑**真接线**；
- 用真实产品件（MockLLMProvider::enqueue_tool_calls + TurnProviderAdapter + AgentHarness +
  CoordinatorBackend + AgentModePolicy + make_approval_callback），别写 test double；
- TDD：先写用例 ⇒ 负向对照**实测变红** ⇒ 再改实现；每条修复都要有判别力；
- 门禁（都在 `build-test`；`build/` 已过期别用）：根 336/336、examples 50/50、`validate --strict` valid、`adr_lint` ✓、
  `docs_drift_audit` 0/0、improvement index ✓；
- commit 带 `[Reverse Indicator]` 五字段；`git add` 与 `git commit` **分两次调用**；
  **push 前先问**。
```

---

## 七、其余 backlog（本任务之后的优先级，供派活参考）

| 序 | 项 | 规模 | 性质 |
|---|---|---|---|
| ④ | **ADR-0092 组 B 的 B1/B2**（注册元数据传递 + 无 coordinator 直调 fail-closed） | 独立 change | **安全类**：`node_executor.cpp` 的无审批直调仍在 |
| ③ | `trust.json` 写盘 `0600` + `fsync`；`plugins[]` 的 `type=skill` 门控口径 | ~0.3 天 | 安全卫生（4.3 已登记未修） |
| ⑤ | 订正过期登记：ADR-0073 D3 / ADR-0058 的「`ToolCoordinator` 生产零实例化」**已过期**（实测 `main.cpp:931` / `:995` 都在用） | ~0.2 天 | 纯文档（防据此做错决策） |
| ⑥ | **T6.5**：`IToolRegistry` 并发语义要不要 ADR 归属 | — | **需作者裁定**（已卡两批） |
| ⑦ | K 组：`/trust`、`/mcp` 两条斜杠命令（依赖已解除） | ~1 天 | UX（未排期） |
