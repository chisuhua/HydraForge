# 新会话交接提示词：Pi 对齐 **Phase 4.1 —— MCP 客户端**

> ⛔ **SUPERSEDED（2026-12-06）—— 不要以本文件为入口启动会话。**
> 本文件描述的「本轮任务：4.1 MCP 客户端」**已全部完成并归档**：
> `openspec/changes/archive/2026-12-05-phase4-mcp-client/`（7 个 Phase / 8 个 commit /
> critic 第 1 轮 APPROVE_WITH_CONDITIONS / #42 ❌→🟡）。
> 沿用本文件会踩三类错（均为本仓已登记的 Pattern #10 状态漂移）：
> ① §一 的复核命令会拿**旧基线 315/316** 去核对——现状是根 **323/323**、examples **47/47**、
>    根 total **338**；② §一 会让你找 active change `2026-12-04-phase4-mcp-client`——**已不存在**；
> ③ §五 收口清单（归档 / 覆盖率复算 / AGENTS 登记 / improvement 状态）**已全部做完**。
> ⇒ **入口改为** `.rddf/handoffs/2026-12-06-pi-alignment-next-units.md`。
> 本文件保留作历史（其 §三 的 18 条硬约束与 §六 的踩坑记录仍是 MCP 模块的有效参考，
> 但权威落点已是归档 change 的 `tasks.md` ⓪ 节）。

> **日期**：2026-12-05｜ **来源会话**：builder
> **取代** `2026-12-04-pi-alignment-phase4-start.md`（上一轮交接：Phase 4 开工；其 4.2 已在本轮完成）。
> **被取代** `2026-12-06-pi-alignment-next-units.md`（2026-12-06：本轮任务已 ship 归档）。
> **审查**：metis（材料分析 22 条）→ critic（`plan` 档；**3 BLOCKER / 4 SHOULD_FIX / 2 NITS**，均已并入本版）。
> **先读**：`AGENTS.md` → `prompts/build.md`「角色矩阵」段 → 本文件 → change 文档
> `openspec/changes/2026-12-04-phase4-mcp-client/{proposal,design,tasks}.md`（design 的 D2/D3/D4 **逐条有规范出处**）。
>
> **数字纪律**：本文件引用的覆盖率 / 门禁数字**仅供基线核对**，不得作为更新来源。
> 唯一权威 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三 / §三.2 / §四.1；
> 更新时**只有 §三 写计数与 O1**，§四.1 / roadmap §六 / `docs/active-status.md` 只写归属与状态、**不重算数字**。

---

## 一、起点状态（先跑复核命令，再动手）

```bash
cd /workspace/main/HydraForge
uptime                      # ⚠️ 先看负载：下文 -j1 是针对高负载（上一轮观测 load≈20–30）
git log --oneline -3        # HEAD = 2e684292
git status --short          # 期望：?? .rddf/state/ledger.jsonl（不要提交）
                            #       （本交接文件随本轮已提交）
ls -d openspec/changes/*/ | grep -v archive          # 只应有 2026-12-04-phase4-mcp-client

# ⚠️ 根 CMakeLists 的 AGENTICDSL_BUILD_TESTS / AGENTICDSL_BUILD_EXAMPLES **默认 OFF**
#    ⇒ 若 build-test 不存在/被清，裸 `cmake -S . -B build-test` 会让 ctest 报
#      「No tests were found!!!」（**极易被误读成通过**）。现存 build-test 缓存已含下列 ON。
cmake -S . -B build-test -DCMAKE_BUILD_TYPE=Release \
      -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON \
      -DPDK_CHAT_BUILD_TESTS=ON -DPDK_EVOLUTION_BUILD_TESTS=ON
cmake --build build-test -j4 || exit 1

# ⚠️ 根 run **聚合** examples 子目录（build-test/CTestTestfile.cmake 的 subdirs 含
#    examples/pdk_chat_demo、examples/pdk_chat_demo_evolution、examples/pkm_temporal_demo）
#    ⇒ 下面这条与「examples 门禁」**不是两棵互斥的树**，数字有重叠。
ctest --test-dir build-test -LE must_realllm -j1 -E test_skill_interpreter --timeout 300   # 315 条
#   （本会话实测通过的是再排除 test_chat_session_cancellation 的 314/314；
#     该用例在 examples 门禁 46/46 内独立通过 ⇒ 两条命令都要绿）
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                  # 46/46
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
bash tests/test_sync_pdk_contract.sh                 # 0 错误（contract 头 = 17）
openspec validate 2026-12-04-phase4-mcp-client --strict                            # exit 0
```

| 基线（本会话实测） | 值 | 备注 |
|---|---|---|
| 根 run（**含 examples 聚合**）`-LE must_realllm` | **316** 条；`-E test_skill_interpreter` ⇒ **315/315** | 根 total 329；本会话另有一次 `-E "test_skill_interpreter\|test_chat_session_cancellation"` = **314/314** |
| examples 树 `-LE must_realllm` | **46/46** | 含 `test_chat_session_cancellation`（与根 run 重叠） |
| `adr_lint` / `docs_drift_audit` / `gen-improvement-index --check` | ✓ / **0 DRIFT 0 WARNING** / ✓（99 份） | |
| contract 头（`PDK_CONTRACT_DEPS`） | **17** | `bash tests/test_sync_pdk_contract.sh` 验 |
| 覆盖率（as-built §三，核对用） | **55 ✅ / 12 🟡 / 12 ❌ / 2 ⚠ = 61.0/81 = 75.3%，O1 55** | Phase 4 出口 ≥80% / O1 ≥60 **未达成** |

> **排除项的唯一合法理由**：`test_skill_interpreter` 的 7.S29-1 / 7.8c 是 **AGENTS.md 已记录**的既有时序 flake。
> ⚠️ **`test_chat_session_cancellation`（examples 树，`elapsed < 100ms` 断言在
> `examples/pdk_chat_demo/tests/test_chat_session_cancellation.cpp:41,98`）AGENTS.md 并未记录为 flake**
> —— 本会话只是**观测到**它在高负载 `-j2` 下会红。⇒ **不得**把它写进长期 `-E` 列表；
> 若某次它红了：单独 `-c` 重跑确认，并按「本会话观测」记录（不要声称「已记录」）。
> ⚠️ `tasks.md` T7.1 里写的「既有 310 不回归 / examples 44/44 / 只排除 `test_skill_interpreter`」是
> **4.2 之前的旧数** ⇒ **以本表为准**，并在收口时把 T7.1 改成同一口径。
> ⚠️ `-j1` 是**高负载下的稳妥选择**；`uptime` 显示负载已回落时可用 `-j2`。
> ⚠️ **探针/构建期间不要并发跑第二个 `cmake --build build-test`**（同 build 目录 ⇒ 伪编译错误）。

---

## 二、已完成，**不要重做**

| 项 | 状态 |
|----|------|
| **Phase 4.2 模型元数据与路由**（#13 #45 #46 #47 #48 #50） | ✅ 已 ship 并归档 `openspec/changes/archive/2026-12-05-phase4-model-metadata-routing/`：thinking 四档 + 采样四档 + `RoutingProvider` 虚拟模型（选择/派发两段）+ 物理模型五跳可观测 + 多模态图片（4.5 MiB 解码字节上限）。守卫 6 个 binary |
| **PDK 双仓同步** | ✅ 已发布（`chisuhua/hydraforge-pdk` `main` = `5fe116e`）：恢复 standalone 测试源、补 2 个传递头依赖、新增**本仓自有** `extra_tests/`（2 测试）与 `examples/`（2 示例），同步时自动 `ctest` + 逐个执行示例 |
| Phase 1–3 | ✅ 已收口（Phase 3 出口判据全绿，作者 2026-12-03 确认） |

**Phase 4 剩余（按 as-built §三）**：**#42**（❌ ⇒ 本轮完成后应为 **🟡**，见 §五）+ **#60 #61 #64**（❌，4.3）
+ **#63**（**🟡**：只差「扩展同进程同权限」那一句文档，属 4.3 但**不是代码阻塞项**）。
#60/#61/#64 等 **D4 签批**；#63 只是文档句，性质不同，别写成同质阻塞。

> HEAD 之前的 4 个 commit（`6a06da17`…`2e684292`）是 **PDK sync**（已推，`origin/main..HEAD` = 0）；
> 4.2 连归档共 8 个 commit（`61d03596`…`2de37e6d`）。

---

## 三、本轮任务：4.1 MCP 客户端（**#42 的全局部分**）

**范围**：只做 **client**；两种 transport（stdio / Streamable HTTP）；工具注册进**既有** `IToolRegistry`。
**分批**：按 `tasks.md` 的 Phase 1→7 做（TDD 5 步）。commit 粒度 = **一个 Phase 一个 commit**（可再拆；
判据：一个 commit 只做一件事且能独立通过门禁；4.2 的 5 批 = 8 commit 可作参考）。

### ⚠️ 治理链是**按组件**有条件生效的（本文件最容易被误读的一条）

| 治理面 | 是否依赖 `ToolCoordinator` | 证据 |
|---|---|---|
| **声明集**（模型可见的工具列表 / 索引 / 按名可见性） | **不依赖**：来自 registry + `ToolExposurePolicy` | `pdk/chat_session/src/agent_harness.cpp`（`is_hidden_tool` / 声明集构建） |
| schema 校验 / 审批 / hook / 审计 / 截断 | **依赖**：全部在 `ToolCoordinator` 的 pipeline | `src/common/tools/tool_coordinator.cpp`、`coordinator_backend.cpp` |
| `engine` 侧默认值 | `tool_coordinator_ = nullptr;` —— **默认不创建**（opt-in） | `src/core/engine.cpp` |
| demo | 注入了 coordinator，但审批 handler 是 **auto-approve** | `examples/pdk_chat_demo/main.cpp` |

⇒ 裸 `DSLEngine` 上注册 MCP 工具：**模型看得见**（声明集生效），但**没有** schema 校验 / 审批 / 审计事件。
⇒ `T6.4②`「未就绪 server 的工具不在声明集」的断言对象是**声明集**（`build_tool_declarations` /
harness 侧），**不是** registry（拿 registry 断言会让覆盖变弱）。
⇒ `T4.6⑤`「拒 ⇒ 未执行」与 AC「危险注解触发询问」**必须自建一个会拒绝的 coordinator** 来断言；
**不得**把 demo 的 auto-approve 改成拒绝（那是未授权的行为变更）。

### 硬约束（18 条：1–5、5b、6–8、8b、8c、9–15）

标注：**[D4.4]/[D4.1]/[D3.x]/[D5]/[D7]** = design/spec 已有出处；**[新增]** = 本交接加入的实施决策
（若要进 spec 属 spec delta ⇒ 改完必须重跑 `openspec validate --strict`）。

| # | 约束 |
|---|------|
| 1 | [D2] 协议口径**只支持 `2025-11-25`**；`initialize` 响应 `protocolVersion` 不在支持集 ⇒ **可读失败**且**不发** `tools/list` |
| 2 | [D2] 客户端 capabilities 声明为**空对象**（本期只做 tools） |
| 3 | [D3.2] stdio 帧 = **换行分隔**（每条消息一行）；**不得**复用 skill_interpreter 的长度头分帧 |
| 4 | [D3.2] `stderr` 只当日志（**不得**当错误信号）；`stdout` 只允许 MCP 消息 |
| 5 | [D3.3] HTTP：单端点 POST；`Accept: application/json, text/event-stream`；后续请求带 `Mcp-Session-Id` + `MCP-Protocol-Version: 2025-11-25`；响应两形态（SSE / 单 JSON）都要支持；404 ⇒ 重新握手（重新握手后**工具集可能变** ⇒ 重新注册 + 撤销失效名，须有确定行为） |
| 5b | [新增] **不得**为处理 301/302 打开 httplib 的 `follow_location` —— 仓库有守卫 `scripts/check-httplib-no-follow-location.sh`；重定向一律**可读错误**（SSRF 面） |
| 6 | [D5 + 新增] `tools/list` 必须跟完 `nextCursor`；**[新增] 页数上限 / 游标去重**（server 重复回同一 cursor 不得死循环） |
| 7 | [D4.3 + 新增] 命名 `mcp__<server>__<tool>`；非法字符 → `_`；超长/冲突 ⇒ 短 hash 后缀（纯函数、可复现）。**[新增] 须同时定死**：hash 算法与位宽、长度阈值（规范 SHOULD 1–128 vs provider 上限）、hash 输入是清洗前还是清洗后、**不同 `(server,tool)` 同短 hash** 的处置（抛错/二级后缀，不可静默覆盖）、**与宿主既有非 MCP 工具重名**的处置 |
| 8 | [D4.4] **注解按不可信处理**（只收紧不放松）：缺 `destructiveHint` ⇒ destructive=true；缺 `openWorldHint` ⇒ open_world=true；缺 `readOnlyHint` ⇒ false。**落地方式见下方「审批门怎么才算真的生效」** |
| 8b | [D4.1 + 新增] **审批门怎么才算真的生效**：`ToolMetadata::exposure` **必须**是 `kModelOnly`。依据 `src/common/policy/execution_policy.h`（`kModelOnly` = 执行前必须过审批门、**未注入审批门 ⇒ 默认拒绝**）与 `src/common/tools/coordinator_backend.cpp`：**只有 `exposure == kModelOnly` 走 `gate_`（`!gate_ \|\| !call` ⇒ `return false` 默认拒绝）；其余档位一律走 `host_callback_`，缺省 `return true`（放行）**。⇒ **单独设置 `ToolMetadata::approval` 不产生 fail-closed，不能作为「审批门生效」的凭证**（它只喂 `IExecutionPolicy::requires_approval`，最终仍落到同一个 `host_callback_`） |
| 8c | [冲突待裁] design **D5** 允许 server 级 `exposure` 取 1.4 四档（direct / model_only / deferred / hidden），而 **D4.4 规则 3** 与 spec「使工具**默认需要审批**；注解 MUST NOT 让审批要求变松」要求**一律**过审批门 ⇒ `direct` / `deferred` 会**绕过**审批门（`coordinator_backend.cpp` 的 `!= kModelOnly` 分支）⇒ **实现里只允许 `model_only` / `hidden`**；其余取值必须**可读拒绝**（或在 config 加载期拒绝）。若作者要求放开 ⇒ 属 **design D4.4/D5 的决策变更** ⇒ 停下交回（不得自行选一边） |
| 9 | [D6] 参数还原：宿主传的是字符串形态 ⇒ 逐值 `json::parse` 还原（失败按原字符串）⇒ 结构化参数不被破坏 |
| 10 | [D6] 结果转换：`content[]` 取 text 块拼接；非文本块忽略 **+ WARN**；`structuredContent` 以 JSON 字符串附在尾部 |
| 11 | [D7] 错误分层：工具执行错误（`isError`）⇒ 工具失败 + **原文**；协议级错误（JSON-RPC error）⇒ 工具失败 + 可读原因；两者都**不崩宿主** |
| 12 | [D5 + 新增] 启动期**多 server 并发**拉取，慢 server 不阻塞；未就绪 server 的工具**不出现**在声明集（不做「先返回再补注册」）；**[新增] 全部 server 都挂住**时也要有全局 deadline（不得 join 全部线程把启动拖死） |
| 13 | [D5] 未配置 / 无 server ⇒ **零影响**（不 spawn、不注册、不报错） |
| 14 | [新增] **JSON-RPC 读循环**：`id` 可为 string 或 number，按 id 匹配响应；**notification 与 server→client request 必须跳过**；`notifications/initialized` **无响应**，不得等它的 response（否则吃掉下一条消息） |
| 15 | [新增] stdio 读**单行上限**（防无界缓冲 OOM）+ 消息内含换行（帧错位）的处置 |

### 不做（proposal 的 out of scope，别顺手扩）

legacy HTTP+SSE transport · resources/prompts/sampling/elicitation/roots · GET 监听 / DELETE 终止 ·
项目级 `.hydraforge/mcp.json`（4.4，依赖 4.3）· MCP **server** 方向 · 「可信 server」标记。

### 实施期若命中 ⇒ **停下交回**（先落凭据再停）

- **[D9-1]** 需要**新的 bus 事件主题**（若需要 ⇒ 触发 ADR-0068 附录 A 登记）；本设计取**复用** `tool.execution.*`。
- **[D9-2]** 外部工具审批默认档位是否要写成 **ADR 级决策**；本设计取「一律走审批门」= 实现选择。
- **[D9-3]** 需要改 **ADR-0076**（MCP server 方向）⇒ 本 change 不做；若实施期发现必须动 ⇒ 停下。
- **[D8]** 要改 `PDK_CONTRACT_DEPS` 里的头（`itool_registry.h` / `tool_exposure_policy.h` /
  `tool_approval.h` / `iinteraction_bus.h` 等，共 17 个）⇒ 契约变更 + 双仓发布，**不得自行改**。
- **[§三 8c]** server 级 `exposure` 的允许集合（见上）定不下来 ⇒ 停下交回。

---

## 四、门禁与提交约定（每批都跑，红则先修）

**0. 新增生产源文件怎么进构建（最高概率的失败点）**
根 `CMakeLists.txt` 用 `add_library(agenticdsl_common STATIC …)` 的**显式源列表**，且**没有**
`src/common/CMakeLists.txt`。⇒ `src/common/mcp/*.cpp` 必须二选一并在 `tasks.md` 写死：
(a) 逐个加进根 `agenticdsl_common`；(b) 新建 `src/common/mcp/CMakeLists.txt` + 根 `add_subdirectory(...)`
（与 `policy` / `tools` / `governance` / `contract` 同形）。
⚠️ **只把 .cpp 放进目录不会自动编译** —— 症状是测试里 undefined symbol，更糟的是「文件从未进构建、
测试却全绿」。examples 树的测试则相反：必须**显式**在 `examples/pdk_chat_demo/tests/CMakeLists.txt`
`add_executable` + `target_link_libraries` + `add_test`（该文件**没有**任何自动链接逻辑）。

1. `cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON
   -DPDK_CHAT_BUILD_TESTS=ON -DPDK_EVOLUTION_BUILD_TESTS=ON`（新增测试文件后必跑；core 树
   `tests/CMakeLists.txt` 用 `file(GLOB "test_*.cpp")` 自动收集）
2. `cmake --build build-test -j4`
3. 根 run（含 examples 聚合）：`ctest --test-dir build-test -LE must_realllm -j1 -E test_skill_interpreter --timeout 300`
4. examples 树：`ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm`
5. **TSan 定向**（本 change 有并发）：`cmake --preset tsan` ⇒ 目录 **`build/tsan`**（顶层另有历史
   `build-tsan`，别混用）；只跑本 change 新增的 `test_mcp_*`。
   **判据 = 新增测试 0 warning**；基线**已知不干净**（AGENTS.md 记录 `test_skill_interpreter` 7.S29-1）
   ⇒ 既有 warning 不阻塞、**不在本轮修**。
6. `python3 tools/adr_lint.py` · `python3 tools/docs_drift_audit.py`（0 DRIFT / 0 WARNING）·
   `python3 tools/gen-improvement-index.py --check` · `openspec validate 2026-12-04-phase4-mcp-client --strict`
   （后者**必须在归档 `git mv` 之前**跑 —— 改名后旧名不存在）
7. **负向探针**：关键断言逐条临时破坏实现 ⇒ 断言必红；commit message 写清探针内容。
   本轮 **18 条硬约束**至少每条一次，或写明为何不可探（无 fixture 的项要先造 fixture）。

**commit 约定**
- 一批一 commit；message 必带 `[Reverse Indicator]` 五字段
  （`+ new_up` / `- old_down: drop_ratio=X%` / `failure_traces` / `ablation` / `context_ids`）。
- `git commit` **必须单独成一条 shell 命令**（禁止 `;` / `&&` / 换行拼接；用 workdir + `-F -` heredoc）。
- **`git push` 每次先问作者**；不提交 `.rddf/state/ledger.jsonl`。

---

## 五、收口清单（tasks.md T7）

- [ ] **覆盖率目标值（自检用）**：本轮完成后 #42 应为 **🟡**（只做了全局部分）⇒
      **55 ✅ / 13 🟡 / 11 ❌ / 2 ⚠ = 61.5/81 = 75.9%，O1 仍 55**；**§四.1 仍 26 条**。
      ⚠️ **#42 不得记 ✅**：as-built §三.2 与 §四.1 把它归给「4.1（全局配置）+ **4.4（项目级，依赖 #60/#61）**」，
      而 4.4 依赖的 4.3 被 D4 门禁挡住 ⇒ 本轮不可能合法 ✅（记 ✅ 会把 O1 与加权各虚增一档）。
      ⚠️ #63 是 🟡 不是 ❌，复算别算进 ❌。
- [ ] **#42 记 🟡 的判据要写在 as-built §三.2 该行**：AC-1..AC-5 逐条**有证据或显式降级** +
      该行写明「全局部分已落地 / 项目级 `.hydraforge/mcp.json` 待 **4.4**（依赖 #60/#61）」。
- [ ] **improvement AC 逐条要证据，无证据不得勾选**（先例：2026-10-06 C4 deferred ack / 2026-10-15 Case 4 descope）：
      - **AC-1** 公开 MCP server ⇒ 本环境无外网 ⇒ 用**本地假 server fixture** 等价替代并注明；
      - **AC-2**「模型调用 `mcp__server__tool` 成功、结果进上下文」⇒ **需要宿主级 e2e**（本地假 server +
        Recording provider，断言工具结果进入下一轮上下文）；`tasks.md` 无该任务 ⇒ **要么补 T6.5，要么显式降级**。
        最容易被 T5.4 的客户端级绿勾掉，别混；
      - **AC-3** hash 稳定可复现 ⇒ `T4.6③`；**AC-4** 受同一套治理 ⇒ `T4.6⑤`（拒绝型 coordinator）；
      - **AC-5** 危险注解触发询问 ⇒ 注入**拒绝型** coordinator 断言；
      - 无证据的 AC **禁止勾选**、Status 不得写 SHIPPED。
- [ ] as-built §三.2 #42 行 + §三 复算 + §四.1（**仍 26 条**，只写归属不重算数字）
- [ ] improvement `coding-agent-mcp-client`：AC + Status；`gen-improvement-index.py`
- [ ] `docs/active-status.md`（OpenSpec active 1 → 0）+ roadmap §六（Phase 4 剩 4 条：#60 #61 #64 等 D4；
      #63 是**文档句**，不要写成同质阻塞）
- [ ] `AGENTS.md` Recent Changes 登记（含 `[Reverse Indicator]` 五字段与全部遗留）
- [ ] 归档：`git mv` → `openspec/changes/archive/<**ship 当日**>-phase4-mcp-client/`（先例：4.2 建于 12-04、
      归档名用 ship 日 `2026-12-05`，`.openspec.yaml` 的 `created` 不改）+ `git add -f`；
      完整性用 **`git ls-files openspec/changes/archive/<name>/`** 验 5 文件（archive 被 `.gitignore` 排除，
      `git status` 看不到）
- [ ] PDK：本 change **不应**改那 17 个 contract 头（改了就是 D8 停下项）。若作者批准改过 ⇒
      先确认 `/workspace/main/hydraforge-pdk` 存在且 `git status` 干净，再
      `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk bash scripts/sync-pdk.sh`
      （脚本会发布 + 自动跑独立仓 ctest 与示例；**脏树会让同步以 `Failed to update existing workdir` 收场**）

---

## 六、已踩过的坑（别重复）

| 坑 | 现象 | 处理 |
|----|------|------|
| `openspec validate --strict` | 单条 Requirement >500 字符 ⇒ **exit 1**（WARNING 也算失败） | 拆成两条 Requirement（4.2 有先例） |
| `docs_drift_audit.py` | 场景 1（`tools/docs_drift_audit.py:106` 的 `DEPRECATED_NOTE_HEADER`）：注释以 `⚠️` 开头且含 "DEPRECATED" / "removed in commit" / "已废弃" ⇒ 判 DRIFT | 新文件头注释别用那类措辞 |
| 新增 `.cpp` 不被编译 | 目录里放了文件但 target 源列表没加 ⇒ undefined symbol / 假绿 | 见 §四.0 |
| examples 树链接库 | **没有**自动链接逻辑 | 需要 `pdk_chat_session` / `hydraforge_pdk` 就显式写进 `target_link_libraries` |
| `test_skill_interpreter` | 7.8c / 7.8d 在高负载下失败 | **AGENTS.md 已记录**的既有时序 flake（单跑通过）⇒ 门禁排除，不阻塞 |
| 并发构建 | 两个 `cmake --build build-test` 同时跑 ⇒ 伪编译错误 | 串行 |
| `posix_spawn` 先例 | T2.1 指向 `skill_interpreter`，而本仓在那里烧过三轮 | 一并读 **AGENTS.md 模式 #6 / Wave 4.5–4.7**：`worker.join()` 必须在 `!done` 检查**之后**；detach 的线程共享状态必须 **heap 化**（`[&]` 捕获 + detach = latent UB）；`SIGPIPE` 无 handler 会 kill 父进程；`kill_retry` 后需 `waitpid(WNOHANG)` 检 zombie |

---

## 七、需要作者裁决的开口项（**不要自行推进**）

1. **D4（安全默认：Agent 模式 + 危险工具审批）未签批** ⇒ 4.3 的 **#60 #61 #64** 不得开工；
   本 change 只做「元数据 → 既有审批门」的映射（`exposure = kModelOnly`），**不改审批门的策略/默认档位**。
2. **server 级 `exposure` 的允许集合**：design D5（四档）与 D4.4（一律过审批门）冲突（见 §三 8c）。
   默认按「只允许 `model_only` / `hidden`」实现 + 其余可读拒绝；
   **若作者要求放开 `direct`/`deferred`** ⇒ 属 D4.4/D5 决策变更 ⇒ 停下交回。
3. **#42 的口径**：本 change 只做全局部分 ⇒ 记 🟡。**若作者希望「4.1 完成即 #42 ✅」**，
   须先裁定「拆 #42」或「改 roadmap §六 的归属口径」—— 执行会话**不得自决**。
4. **L1→L3 依赖漂移**（`src/common/llm/routing_provider.h` include `agenticdsl/pdk/model_router.h`，
   与 ADR-0021 §4 / ADR-0067 R5 冲突）⇒ 需 architect 裁定把 `RoutingContext`/`ModelCapability`/`IModelRouter`
   下沉 contract（PDK 公开 API 变更 + 双仓同步）。
5. 路由策略**等值排序非 stable**（tie-break）⇒ 独立 change。
6. 4.2 遗留（图片不缩放/不校验像素、`reason` 只 `user`/`direct`）属**显式边界**，本轮不处理。

---

## 八、开场即做（3 步）

1. 跑「一、起点状态」的复核命令，把实际数字与上表核对（不一致 ⇒ 先查清再动手）。
2. 读 `design.md` D2/D3/D4/D5 与 `tasks.md` Phase 1，把「本期范围 / 不做项 / 18 条硬约束 /
   新增源文件进构建的方式 / **8c 的 exposure 冲突处置**」**写进 `tasks.md` 顶部**（落盘即可，不必阻塞等确认）。
   **只有 §七 的 6 项与 design D9 的 3 项才停下问作者。**
3. 按 T1.1–T1.5 落地 `src/common/mcp/` 骨架 + `tests/test_mcp_protocol.cpp`
   （断言：握手顺序 `initialize → notifications/initialized → tools/list`；版本不支持 ⇒ 可读失败且不发
   `tools/list`；client capabilities 为空对象），报门禁结果后再进 Phase 2。
