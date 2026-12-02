# 新会话交接提示词：Pi 对齐 **Phase 3 剩余**（3.2a hook 接通 → dtor 债 → V8/V7/V5 → 3.1b）

> **用法**：把本文件「## 一、任务」到「## 十一、建议的第一步」整段贴进新会话第一条消息。
> **生成时间**：2026-12-02；代码基线 `dcc7748`（builder 会话 HEAD，尚未 push 见 §七）。
> **开场报告**：若当前是 build agent，先输出 `【角色: builder | source: ...】我可实施代码修改。`
>
> **与上一版交接（`2026-12-01-pi-alignment-phase2-continuation.md`）的差别**：
> 上一版说「Phase 2 待收尾」—— **Phase 2 与 Phase 3.1 现已全部 ship**。
> 该版把 2.2 / 2.1 尾巴列为待做，实际已由 `abdf09f` / `73f0a2b` / `0e1667a` 落地。
> **不要按上一版开工**；本版是当前唯一的「下一步」来源。

---

## 一、任务

在 `/workspace/main/HydraForge`（分支 `main`）推进 **Pi coding-agent 能力对齐 —— Phase 3 剩余**。

**D3 / ADR-0091 §二.7 / entry_tool E-A 三组决策已由作者于 2026-12-02 批准并写入 ADR**
⇒ **本轮是实施，不是再决策**。除 §五 列的三项 architect 待办外，不要再停下来问方向。

**实施顺序（已合并全序，勿自行重排）**：

```
① 3.2a  D3-B hook 通路接通（六件套）            ← #36 的本体；最先
② —     chat-session-impl-dtor-race（TSan 债）  ← 加并发【之前】清掉，否则归因不可信
③ V8    能力位进 harness（optional<bool>）
④ V7    protocol 打标（含 free_text 路径搬迁）
⑤ V5    并行工具执行
   ‖ 无交叉、可并行插入：
   3.1b  补齐 #67 的 21 个 RPC 命令  ← ⚠️ 是 Phase 3 出口 O1≥53 的**计分必备项**
   3.2b / 3.2c  D3-A 余下 + skills frontmatter
```

**Phase 3 出口门 = 加权 ≥75% + O1 ≥53。** 当前 **68.6% / 44**。

⚠️ **关键算术（已复算，别重算错）**：Phase 3 剩余 **9 条** = **6 🟡（#36/#52/#53/#56/#57/#67）+ 3 ❌（#54/#55/#58）**。

| 情形 | 加权 | 覆盖率 | O1 |
|------|------|--------|----|
| 当前 | 48.0 | 68.6% | 44 |
| 3.2a+3.2b+3.2c 全 ✅，**#67 仍 🟡** | 53.5 | 76.4% ✅ | **52 ❌** |
| 9 条**全部** ✅（含 3.1b 补齐） | 54.0 | **77.1%** | **53 ✅** |

⇒ **覆盖率有缓冲，O1 没有**：只有「3.2 全做完 **且** #67 补齐 21 个命令」才刚好 53。
任何一条滑掉，Phase 3 出口就不达成。**3.1b 不是可选项。**

**先读这四份**（按顺序，别凭记忆）：

| 文档 | 作用 |
|------|------|
| `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` | **现状态权威**：§二.8（rpc）/ §三 覆盖率 / §四 缺口 / §六 风险（含新登记的 TSan UAF） |
| `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五 3.2 / §五 Phase 3 出口 / §七 / §十 | **计划态权威**：六件套清单、合并全序、**文件冲突点**、18.5 人日汇总 |
| `.rddf/improvements/coding-agent-{extension-surface,tool-protocol,interfaces}.md` + `chat-session-impl-dtor-race.md` | **提案态**：各自的 AC（已按 ADR 机判化）+ 段首「metis 结论」 |
| `docs/adr/adr-0069-tool-coordinator-hooks.md`（§决策 8 + §7 条件 6）、`adr-0091-...md`（**§二.7.1-2.7.4** + §五 V5/V7/V8） | **判据权威**：实施契约与验收判据，**照它做，不要自创** |

---

## 二、当前真实状态（每条可复核）

```bash
cd /workspace/main/HydraForge
cmake -S . -B build-test && cmake --build build-test -j4      # 0 error
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200   # 294/294
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                    # 38/38

# 5 守卫全绿
python3 scripts/check-known-defects.py            # OK: 1 known-defect id 一致 — assert-jump
python3 tools/gen-improvement-index.py --check    # OK: 索引与 99 份提案一致（注意是 99，不是 98）
python3 tools/adr_lint.py                         # exit 0（ADR-0058 的 WARNING 是既有、非阻塞）
python3 tools/docs_drift_audit.py | grep SUMMARY  # 0 DRIFT / 0 WARNING
bash scripts/check-httplib-macro.sh               # OK

ls -d openspec/changes/*/ | grep -v archive | wc -l    # 0
ctest --test-dir build-test -N | tail -1               # Total Tests: 308
```

| 项 | 值（2026-12-02 实测） |
|---|---|
| 全量门禁 | core **294/294** + examples **38/38** |
| Pi 覆盖率 | **68.6%**（48.0/70；✅44 / 🟡8 / ❌15 / ⚠3） |
| O1 | **44**（Phase 3 出口门 53，**余量 0**） |
| OpenSpec active | **0**（今日归档 `2026-12-02-interfaces-rpc`，5 文件 + `--strict` valid） |
| `.rddf/improvements/` | **99 份**（新增 `chat-session-impl-dtor-race`），索引一致 |
| TSan 树 | `build-tsan`（Debug+TSan，**本会话新建**，`-DAGENTICDSL_BUILD_EXAMPLES=ON`）可用；`test_pdk_chat_demo_rpc_mode` **0 warning** |

---

## 三、已完成（**不要重做**）

**Phase 0-2 全量**（更早会话）：ADR-0090/0091 双审签批 · 1.1-1.7 全部 · 2.0 模型目录 · 2.1 请求组装 + 尾巴
（#11/#12/#16/#17）· **2.2 压缩 v2**（ADR-0079 v1.3，append-only + 表驱动投影）· 2.3 真实流式 ·
Phase 2 出口 4/4 达成（62.9% / O1 39）。

**Phase 3.1 全量**：
- 前半（`d7c2ad2` 等）：`--print` / `--mode json`（严格 JSONL + delta-only）/ 有序关闭 / SDK `dispose()` / 删 `--offline`。
- **后半 = `--mode rpc`（`0e1667a`）**：`examples/pdk_chat_demo/rpc_handler.{h,cpp}`，
  **12 命令** + `id` 原样回显 + **带外/排队**并发模型；守卫 `test_pdk_chat_demo_rpc_mode.cpp`（8 例 / **43** 断言，TSan 0 warning）。
  ⚠️ **#67 记 🟡**（Pi 是 33 命令，本仓落 12）；**#68 记 ✅**。
- **Pi #18 生产写入方（`1f3be63`）**：`usage` entry 此前**只有写侧 API、零生产调用方**；现 chat 每轮落一条
  `{kind,provider,model,usage:{tokens,cost_usd}}` 且**不进上下文**。守卫 `test_usage_entry_persistence.cpp`。
  真实 LLM 实跑：会话文件 12 条 = 6 message + **4 usage** + 2 compaction，压缩路径 **6/6** 不受影响。
- **ADR-0090 §五 V7 兑现（`8e34ab2`）**：`EXTERNAL_DRIVEN_LOOP` 标记 + 双重守卫（运行期 ctest + 源码级）。

---

## 四、待做工作

### ① 3.2a ｜ D3-B：**hook 通路接通**（P0，≈2 人日）→ 转 #36

**为什么排第一**：**#36 的本体就是 hook 面**（调用前 block/改参 + 结果可改）。不做它 #36 永远 🟡。

**取证（已核实，别重查）**：
- `src/modules/plugin/plugin_loader.cpp:359-417` 只 dlsym **5 个符号**
  （`pdk_plugin_info` / `pdk_register_tools` / `pdk_create_llm_provider` / `pdk_plugin_init` / `pdk_plugin_fini`），
  **不含 `pdk_register_hooks`**；
- `ToolCoordinator::set_hook_registry`（`src/common/tools/tool_coordinator.h:99`）在 `src/` `pdk/` `examples/` **零调用方**
  ⇒ `hook_registry_` 恒 `nullptr` ⇒ `apply_pre/post_hooks` **永不执行**；
- `pdk/budget_agent/src/hooks.cpp:29` **已导出** `pdk_register_hooks`（但没人加载）；
- `tests/test_budget_agent_hooks.cpp:50-56` 是**自备 registry + 自备 coordinator + 直接 dlopen** 的私有接线
  ⇒ **不构成生产通路证据**，别拿它当「已达成」。
- `include/agenticdsl/contract/itool_hook_registry.h` **已存在**（含 `PreHookResult{Continue,Deny,ModifyArgs}`
  + `HookErrorPolicy{FailClosed,FailOpen}`），缺的是里面的 `pdk_register_hooks` 声明 ⇒ **不要新建头**。

**六件套（缺一则 ADR-0069 §7 条件 6 不可达）**：见 roadmap §五 3.2a，逐条含落点。摘要：

0. 🔴 **`PluginLoader` 扩参**：`load_all`/`load_so` 今天只收 `IToolRegistry&`（`plugin_loader.h:74/85-88`），
   而 hook 注册要 `IToolHookRegistry&` ⇒ **必须加参数/setter，由宿主传入**。
   ⚠️ 漏这件，做完第 2 件会发现「符号查到了但没法调」——此时最省事的解法**恰是 ADR-0069 §8.1 明文否决的
   「loader 自建 registry」**。这是本段最容易「看起来做完」的点。
1. canonical `pdk_register_hooks` 声明补进**既有** `itool_hook_registry.h`；
2. loader `dlsym(handle, "pdk_register_hooks")` 并调用，**实参来自第 0 件的宿主转发**；
3. **`CoordinatorBackend` 加 hook registry 透传**（其 `ToolCoordinator coordinator_` 是内部自构、外部不可达，
   `coordinator_backend.h:47`）—— ⚠️ **不做这件，chat 主路径永远没 hook**（治理倒置）；
4. 宿主在装配点把**同一个 `IToolHookRegistry`** 注入**两处** `ToolCoordinator`
   （`examples/pdk_chat_demo/main.cpp:679` 的 chat 后端 + `:705` 交 engine 的那个）+ WARN 自检；
5. **新增** E2E（经 PluginLoader 加载 → 超限 Deny → `tool.audit.denied` 且 payload 可归因到 hook 名）；
6. **hook 寿命 × 卸载**：registry 只有 register **无 unregister**，hook 是 `.so` 内函数指针，
   而 demo 关闭序列是 `dispose() → dlclose`（`main.cpp:862-865`）⇒ **dlclose 后全是悬垂指针**。必须一并定。

**验收**：**照 ADR-0069 §决策 7 条件 6 的三条腿**（已防假绿设计）：
- loader 腿：`grep -c 'dlsym(handle, "pdk_register_hooks")' src/modules/plugin/plugin_loader.cpp` ≥ 1
  **且**实参来自宿主；
- 宿主腿：`grep -c 'set_hook_registry(' examples/pdk_chat_demo/main.cpp` ≥ 1（**带左括号**，注释不算）；
- E2E 腿：**新增**的行为断言，另加「注册一个 hook → chat 与 command **两条路径各触发一次** Deny」
  （证明两处实例共用**同一个** registry——各 new 一个也能骗过其它 AC）；
- WARN 两个触发条件都被测：① registry 未注入；② registry 已注入但 chat 路径无 `set_tool_backend`
  （第二种是**静默治理倒置**，只查 ① 发现不了）；
- Deny 与 `ToolNotRegistered` **必须比 `error_code`**（两者都会让「工具未执行/计数不变」成立）。

**顺带（同批实施项，非决策）**：修 `src/modules/pdk/manifest_validator.cpp:227-238` ——
`entry_tool` 校验失败后**提前 return**，导致后续可选字段（`capabilities`/`interface_versions`/schemas）
**全部不校验**。修法：记 error 后继续走完。已在 ADR-0052/0053 修订记录登记。

### ② chat-session-impl-dtor-race（P1，≈1.5 人日）

**两条 TSan 缺陷（本会话实测复现，复现命令见提案）**：
- **A**：data race —— `~Impl` 的 `timer_ = nullptr`（`pdk/chat_session/src/chat_session.cpp:457`）
  vs `input_thread_main` 的 `if (timer_ != nullptr)`（`:1351`）+ `register_periodic`。
  复现 `./build-tsan/examples/pdk_chat_demo/tests/test_chat_session_queues`（1 告警，测试仍 PASS）。
- **B**：heap-use-after-free —— `~Impl` 函数体结束处（`:470`，成员隐式析构）→
  `atomicity.h:66 __gnu_cxx::__exchange_and_add`。复现 `pdk_chat_demo --mock --mode json`（管道 stdin）。

⚠️ **两条的既有性不对称**（提案已如实写）：A 成立（2026-09-15 KI 已登记同族 + 机制代码级核实）；
B **只证明出错行是旧代码**，没证明触发条件不是 3.1 新增的 `dispose()`/json 关闭路径引入。
⇒ **修复前置 gate：先交 B 的根因报告**（freed/allocated 两段栈 + 双所有权排查 + dispose()/rpc 关闭审计），
**定位不到就升级，别在 1.5 天预算里试错改析构顺序**（AGENTS.md 反复踩过：`TimerService` dtor hang、
Wave 4.7 `worker.join()` 顺序）。
⚠️ 「修前必红」需给确定性手段（`:1351`/`:1352` 之间注入测试窗口加宽）**或**统计判据并**写明 K**（建议 20）。

### ③④⑤ ADR-0091 V8 → V7 → V5（≈6 人日）

**照 `docs/adr/adr-0091-native-tool-calling-protocol.md` §二.7.1-2.7.4 做**，别自创。三条硬约束：

1. **V8（§2.7.4）**：`HarnessConfig` 增 `std::optional<bool> supports_native_tool_calls`；
   `nullopt` ⇒ **run 启动即 fail-fast** 且错误信息含 `available_models`。
   管线：**宿主在持有 `ILLMProvider` 的装配点读 `available_models()` → 经 ChatSession 新增配置入口 → 拷入 `HarnessConfig`**。
   ⚠️ 宿主**不能**直接构造 `HarnessConfig`（PDK 内部，由 `ChatSession` 从 `AgentConfig` 派生，
   `chat_session.cpp:376-379`）⇒ **必须有中间入口**，否则你会发现此路不通然后回头推翻决策。
   理由：`ITurnProvider` 只有**一个**虚函数 `generate`（`include/agenticdsl/contract/illm_turn.h:57-65`），
   harness 物理上拿不到能力表 —— 这才是 V8 的真阻塞，**不是**「能力表在撒谎」（该说法已被撤回，见下）。
2. **V7（§2.7.3）**：`meta["protocol"]` ∈ `{"native_tool_call","free_text"}`；
   F 阶段用 `meta["protocol_stage"]="stage_f"` 且与 `protocol` **互斥**；
   **在执行回路收尾处统一打标**，成功 / 失败 / **本地拒绝全覆盖**；
   ⚠️ 「本地拒绝」是**两份物理代码**（执行回路 `tool_call_executor.h:177` 的 `local_reject`
   + Coordinator 的 `ExecutionEndGuard` 拒绝分支）⇒ 需先画「哪条路径+哪种拒绝+在哪打标」映射表，
   否则漏标或**重标覆盖**。
   step 4 的 harness free_text 路径是**搬迁**（`parse_react_decision` 在插件匿名 namespace 里），按 1.5-2 人日排。
3. **V5（§2.7.1/2.7.2）**：
   - 配对键 = **provider 的 `ToolCall.id`**，**禁止**用 `request_id`（`tool_coordinator.cpp:57-61` 生成的
     `tc-<ts>-<n>`）冒充 —— 它与 `harness.turn.end` 的 `tool_results[].tool_call_id`
     （`agent_harness.cpp:464-466`）**不同源**，一冒充配对就废。
     传递管线 = `ToolCallContext` 加 **additive `tool_call_id`**（`execution_policy.h:127-134`），
     `CoordinatorBackend::execute` 填、两个发射点消费。**只加一个 string，不是塞整个 `ToolCall`**。
   - 🔴 **`current_call_` 的正确形态**：`CoordinatorBackend::current_call_`（`coordinator_backend.h:51`，
     写点 `coordinator_backend.cpp:96/:98`、读点 `:73-74`）改为
     **namespace 作用域 `thread_local` 指针 + RAII save/restore**（析构恢复旧值，**不是**置 `nullptr`）。
     ⚠️ **「`thread_local` 修饰非静态数据成员」是非法 C++** —— g++-14 `-std=c++17`/`-std=c++23`
     实测 `error: storage class specified for 'cur'`。也**不得**退化成普通 `static`（race 原样回来）。
   - 审批互斥用 **`std::recursive_mutex`**（同线程嵌套审批会自死锁，`NestingGuard` 允许 depth ≤ 2），
     覆盖 `gate_` 与 `host_callback_` 两条回调；**超时从回调被调用时起算**（不含等锁）；
     **gate 实现不得依赖 harness 主线程推进**（并行后 gate 在 worker、主线程在 join）。
   - **tls 跨代际播种**：`tls_nesting_depth`/`tls_active_call_stack`（`tool_coordinator.cpp:33-34`）
     per-thread ⇒ 新 worker 每代深度预算清零，把 ADR-0051「跨线程 cycle 不可检测」的**已接受限制**
     变成**可无限递归**。spawn 时把父线程两个 tls 结构播种进去。
   - 受影响测试：**只有 `tests/test_coordinator_backend.cpp:199-202` 断言跨调用事件顺序**，改为
     「按 call id 配对 + 计数」（**不要整段删**）。`test_llm_tool_protocol.cpp:441-446` 断言回填顺序，不受影响。
     顺带核对 `test_tool_exposure_tiering.cpp:109/:206`。
   - 计时判据用**自校准比值**（2×200ms sleep ⇒ 批次 < 1.5× 单个），**不用绝对阈值**。

**同批义务**：`tool_call_id` 进 payload 时，**必须同批**在
`docs/adr/adr-0068-event-emission-contract.md` 附录 A（`:198-199`）登记该字段（ADR-0091 §七.2 已挂账）。

### ⑥ 3.1b ｜ 补齐 #67 的 21 个 RPC 命令（≈2.5 人日，**O1 计分必备**）

⚠️ **第一交付物是「33 命令清单本体」**——baseline #67 只有「33 命令，id 关联」六个字，
**无清单**，而我写的「对着 `get_commands` 类接口逐一核」**未证实该接口存在**。
⇒ 先产出「清单 + 显式 N/A 集（逐条理由）」，**据清单重估工时**再动手；目标集 = 清单 − N/A。
用**表驱动用例**（一张 `{method, params, 期望}` + 一个循环），不要写 21 个复制粘贴的 TEST_CASE。
带外/排队归类**按既有判据**（见 `coding-agent-interfaces` 3.1b 段）：
「改的是不是自带锁的独立面」—— `steering_mutex_`/`follow_up_mutex_`/`cancellation_mutex_`/handler 原子量 → 带外；
无锁的 `Impl::messages`/分支树 → 排队。**不要每条重新争论一遍**。
⚠️ 「卸载插件」命令必须在 ① 的第 6 件（hook 寿命契约）定下来之后才能做。

### 到出口的算式（别自己估）

见 §一 的表。要点：**只做 3.2 全链 ⇒ 76.4% 但 O1 52 ⇒ 出口失败**。必须同时做完 3.1b。

---

## 五、architect 待办（planner 不代改；遇到就先做别的，别硬改）

1. **objective §6.2 的 P2 门禁**：若要把「插件能阻断一次危险工具调用」升级为**正式门禁**，需写入
   `docs/architecture/2026-11-27-coding-agent-objective.md` §6.2。
   **背景**：该判据此前标「来源 objective §六.1」，**核实为落空引用**（§六.1 六条 + §6.2 P2 都没有它）。
   现已改为 **roadmap 自持判据**（定义与验收形式见 roadmap §五 Phase 3 出口注）。
2. **ADR-0091 §二.7.2 补 hook 并发条款**：3.2a 后 hook 首次真执行、V5 后 hook 首次**在 worker 线程并发执行
   插件代码**，但 §二.7.2 的并发封口清单**只字未提 hook**，ADR-0069 §4 也只说「同步钩子 only」。
   ⇒ 「并行批次下 hook 的并发契约」目前**无 ADR 归属**（已在 extension-surface 的 AC 里记为实施自查项，
   但**不能当已定契约**）。需一条 ADR 修订指定归属。
3. **两处文档漂移**（我发现了但按角色边界没改）：
   - `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` **§六.3** 写「chat 主路径走执行回路、
     校验与审计尚未统一」—— 与同文件 §二 #34 行、ADR-0091 V2、以及代码
     （`coordinator_backend.cpp` + `main.cpp:679-686` 注入）**矛盾**。1.7 之后 chat 主路径**走 Coordinator**。
   - `docs/research/2026-11-27-pi-capability-baseline.md` **#36 行（:81）** 仍写「chat 主路径绕过 coordinator」
     ⇒ 属 2026-11-27 **冻结快照**（不改状态），但建议加一行指针：「证据已过期，见 ADR-0069 修订记录 2026-12-02」，
     否则 3.2a 实施者会被误导。

---

## 六、已知问题（按类别，别混着改）

### A. 判据 / 文档
1. **ADR-0090 §五 V8 仍不勾**（本会话已把 `entry_tool` 子项同步为「已收敛 E-A」，但 V8 要求的是
   「逐条核对 §七 两栏」的**整体复核**，未执行 ⇒ **不要代勾**）。
2. **ADR-0053 `⏳ tracking: shipped` 与其标题 ABI 不符**：`pdk/temporal_agent/src/pdk_entry.h:27` 导出
   `AgentDescriptor* pdk_register_agent()`，而 ADR-0053:114 规定 `void pdk_register_agent(hydraforge::AgentDescriptor&)`
   —— 返回值/参数/命名空间三重漂移，且 loader 从不加载；`AgentDescriptor` 只存在于该插件本地。
   ⇒ 已登记为 **D3-A 收敛项**（ADR-0069 §8.3），**agent 面签名归 ADR-0053**，别在 ADR-0069 或代码里另定。
3. **ADR-0069 条件 5** 仍被 `test_cost_tracking_decorator` 的既有失败挡着（与本批无关）。

### B. 代码边界
4. **transcript 目录边界**：`enable_transcript=true` 且 `persist_dir`/`transcript_dir` 都为空 ⇒
   writer 目录退化成相对路径 `transcripts/`（落 cwd）。无测试无文档。
5. **`ToolMetadata` 只能末尾追加**（全仓 115 处位置聚合初始化）。
6. **`test_skill_interpreter` 高负载 flaky**（单跑 PASS）⇒ 门禁显式 `-E`，**不要删**。
7. **`set_stream_sink` 零生产调用方**；`CloudGenerationStream` **仍在用**（`is_available()==false` 时
   返回它的空流分支）⇒ **不要当死代码删**。
8. **demo 的 mock 模式 `Tool not found: loop/run`** 是**既有**缺口（`--mode json` 与 `--mode rpc` 报**同一个**错，
   已对照排除）⇒ 不是 rpc 引入的，别顺手「修」。

---

## 七、硬约束（违反会卡在门禁上）

### 构建与测试
- `cmake -S . -B build-test` 然后 `cmake --build build-test -j4`。
- 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`（294）
  **+ examples 树**（38）—— 新增 examples 测试后要两棵树都跑。
- **新增测试文件后必须重跑 `cmake -S . -B build-test`**：`tests/CMakeLists.txt` 用 `file(GLOB)`，
  **`examples/pdk_chat_demo/tests/CMakeLists.txt` 是显式 `add_executable` + `add_test`（两处都要注册）**，
  否则表现成「新测试没跑」。
- **改配置 / 默认值 / 头文件后必须跑全量**（本会话把 `chat_session.h` 加了公开 API ⇒ 全量跑过才敢提交）。
- **TSan 树**：`cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DAGENTICDSL_ENABLE_TSAN=ON -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON`。
  ⚠️ `AGENTICDSL_BUILD_EXAMPLES` **默认 OFF** ⇒ 不显式开就没有 examples 测试目标（本会话踩过：
  在 TSan 树跑 rpc 测试拿不到 binary、grep 空输出、误判为「没报错」）。

### commit 规范
- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/ `failure_traces` / `ablation` / `context_ids`。
- 🔴 **`git commit` 必须单独成一条命令**：`git add <paths>` 一次调用 → `git commit -F <msg 文件>` **另一次**调用。
  含 `;` / `&&` / `||` / `|` / `&` / 换行的拼接会被 commit-gate **整条拒绝**（本会话又踩一次）。
  ⚠️ 也别用 `bash -c` 包装。
- **`git push` 必须等用户确认**，且**确认一次只覆盖一次**（本会话已推 `122afa0..0e6b1ff`；
  之后又产生 **5 个未推 commit**：`0e1667a` `bbe15ba` `2670d60` `ca45004` `dcc7748` ⇒ **新会话开工前先问是否推**）。
- 每个 commit 都要能独立构建：暂存前先 `git status`。

### ADR / OpenSpec / 角色
- 改 ADR 决策条款 / on-disk 语义 ⇒ 切 `architect` + 作者批准 + 24h cooling-off + oracle→critic 双审。
  **判据勾选（`- [ ]`→`- [x]`）+ 写证据 = 事实登记，builder 可做。**
- 改 ADR 后必须跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。
- 每批建 `openspec/changes/<date>-<name>/`（5 文件），`openspec validate <name> --strict` 必须 valid（**实跑**，
  别只记 checkbox —— 本仓已两次栽在「声称 valid 但没跑」）；完成后移入 `archive/`，
  ⚠️ **archive 在 `.gitignore` 内 ⇒ 用 `git add -f`**，并在 `docs/active-status.md` 登记。
- 本仓库**没有** `.rddf/commit-gate.json` ⇒ commit 不被验证门拦，**但也意味着「已验证」不是门禁保证的**，
  必须自己跑完门禁再提交。
- 本仓库**没有** `arch-docs.json` ⇒ 架构文档面按 fallback 目录集判定（`docs/adr` 等实际存在的那些）。

### 本会话/历史建立的硬编码清单（改一处必同步另一处）
| 事实 | 位置 | 改什么时要同步 |
|---|---|---|
| contract 头清单 = **16 头** | `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` | 新增 contract 头 ⇒ 数组 + `tests/test_sync_pdk_contract.sh` 的 **16** 与正则枚举 |
| CLI flag 表 = **14 项** | `examples/pdk_chat_demo/cli_args_parser.cpp` | 加 flag ⇒ `tests/test_cli_args_parser.cpp` 的 `table.size() == 14` + 解析用例。⚠️ **加 `--mode` 的新取值不算加 flag**（`rpc` 就是取值，表长不变） |
| 提案状态索引 | `.rddf/improvement-suggestions.md` | 改任何 `## Status` 行后 `python3 tools/gen-improvement-index.py`，否则 `--check` 红 |
| **`--mode` 合法值 = 4 个** | `cli_args_parser.cpp:11-19` | 加值 ⇒ `is_known_mode` + 错误文案 `interactive\|print\|json\|rpc` + `test_cli_args_parser` 的「未知值」样本（**本会话已把样本从 `rpc` 换成 `bogus`**，再加值同理要换） |
| 审计工具豁免集 | `tools/docs_drift_audit.py:569` `NON_IMPLEMENTED_SYMBOLS` | 引用 `pdk/` 内的类型名进 ADR 时可能需要加**逐符号 + 书面理由 + 退出条件**的豁免（勿写成通用规则） |

---

## 八、真实 LLM 验收

```bash
export HYDRAFORGE_REAL_LLM_PROVIDER=qwen
export DASHSCOPE_API_KEY=sk-...           # DeepSeek 余额为负（402）⇒ 一律用 DashScope
scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-plus --build-dir build-test --timeout 700
scripts/acceptance/phase2-compaction.sh   --provider qwen --model qwen-plus --build-dir build-test --timeout 700
```
- ⚠️ 两个脚本都要求 **cwd 能找到 `config.json`** 与 fixture；建议
  `cd /workspace/main/HydraForge/examples/pdk_chat_demo` 再调（`phase2` 自己处理，`phase1` 用绝对路径传 `--build-dir`）。
- ⚠️ `--model qwen-flash` **不在** config 的 `providers.qwen.models`（只有 `qwen-plus`）⇒ 用 `qwen-plus`。
- **本会话实跑记录（2026-12-02）**：Phase 1 **7/7**（turns=6→7 / 9 次工具调用 / tokens=12301→12978）；
  Phase 2.2 压缩 **6/6**（2 次 compaction / `first_kept=node_8` / 摘要含口令 / 压缩后仍 settled）。
- **为什么必须保留**：Phase 1 曾两次由真跑抓到 mock 测不到的阻断缺陷（工具参数从未展平；
  `assistant.tool_calls` 从未回填）。**改动工具执行链 / 请求组装 / harness 循环 / 会话持久化后，
  先 `--mock` 冒烟，涉及协议/参数/生命周期再真跑。**
- `HYDRAFORGE_SKIP_REAL_LLM=1` 时 `must_realllm` **FAIL**（不允许 mock 冒充）。
- `test_l2_real_llm_e2e`（label `must_realllm;l2-evolution`）**会红**：它硬编码 `--real-llm deepseek` ⇒ 撞 402；
  且 L2 路径传 `session_manager=nullptr`（`evolution_session.cpp:259`）⇒ 与本仓 Pi 对齐改动无关，
  主门禁 `-LE must_realllm` 已排除它。**别把它算成回归。**

---

## 九、已踩过的坑（照抄结论，别重新踩）

### 沿用（仍有效）
1. `IToolRegistry::list_metadata()` **按值返回整表** ⇒ 对它取元素地址会悬垂；每批次拷快照。
2. `HarnessConfig::tools` 为空 = **全部已注册工具**，而 `ToolRegistry` 默认注册内置工具 ⇒
   想断言「未声明工具时 tools 为空」必须先 `unregister`。
3. demo 的 stdin 按行读（`getline`）⇒ 多行 prompt 被拆成多条用户消息；验收脚本必须**单行**。
4. `deepseek-v4-flash` 触发 reasoning mode（`content` 恒空）⇒ 用 `deepseek-chat` 别名。
5. **事件单点发射**：backend 注入时由它发 `tool.execution.*`，执行回路只在**本地拒绝**时发
   （`tool_call_executor.h:179` 的 `emit_here` 是 per-call 的）。
6. C++ 成员初始化顺序：`bus_(std::move(bus))` 之后再 `std::move(bus)` 会拿到空指针。
7. `bc` 未安装 ⇒ 脚本里用 `python3 -c 'sum(...)'`。
8. 测试 tag 不能用 `[#34]`（Catch2 保留）⇒ 用 `[pi-34]`。
9. 事件异步分发：写盘/断言前必须 `bus->wait_for_drain()`。
10. `SessionWriter::stop()` 的顺序不能改（`wait_for_drain → unsubscribe → notify → join → flush_sync`）。
11. `ToolResult::usage` 与 `tool_chain::Scope` 是「自身 + 子调用」口径 ⇒ 只选一种记账，否则双计。
12. `~` 展开只走 `src/common/utils/path_expansion.h::expand_home_path`；`SessionManager::dir()` 已是展开后的路径。

### 本会话新增
13. 🔴 **`thread_local` 不能修饰非静态数据成员**（非法 C++，g++-14 `-std=c++17/23` 实测
    `error: storage class specified for 'cur'`）。要 per-thread 就用 **namespace 作用域 `thread_local` +
    RAII save/restore**，或 `static thread_local` 成员（注意后者是**跨实例共享**的每线程副本）。
14. 🔴 **`PASS_REGULAR_EXPRESSION` 是列表（多项之间 OR，不是 AND）** ⇒ 拼 `"A;B"` 会变成
    「命中任一即过」（实测删掉 B 仍然 PASS）。需要 AND 语义就用 CMake 脚本 `execute_process` 抓 stdout 自判
    （见 `scripts/acceptance/check-legacy-loop-marker.cmake`）。
15. 🔴 **`cv.wait(lock, pred)` 的「谓词已真但没人 notify」= 静默死锁**。本会话写出两处：
    ① worker 弹出任务后不 notify ⇒ `drain()` 睡死（ctest 超时 exit 124，gdb attach 见两条线程都卡在
    `pthread_cond_wait`）；② 析构只置 `stop_` 而等待谓词只认 `worker_done_` ⇒ join 永不返回。
    ⇒ **改状态的一侧必须负责 notify；退出条件要覆盖所有置位路径。** 而且「等队列空」不等于
    「等任务做完」⇒ 判据要含 in-flight 计数。
16. **并发测试不能用 `std::ostringstream` 收多方写入的输出**（3 个线程写 + 测试线程读 = data race）
    ⇒ 用 mutex 保护的自定义 `std::streambuf` 行收集器（见 `test_pdk_chat_demo_rpc_mode.cpp` 的 `LineCollector`）。
17. **并发判据要用「顺序」而不是「存在」来证明**：断言带外响应行排在排队响应**之前**——
    若是全串行实现，顺序会反过来 ⇒ 有区分度。单靠「两条都在」是假验证。
18. **TSan 树默认不建 examples**（见 §七）⇒ 跑 examples 测试前必须显式 `-DAGENTICDSL_BUILD_EXAMPLES=ON`
    重配，否则 binary 不存在、grep 空输出会被误读成「0 告警 = 通过」。
19. **文档里的 `file:line` 会随提交漂移**：本会话修过 ADR-0091 的 `:315/:318`→`:376/:379`（任务书给的
    `:341/:344` 也已过期）⇒ **引用前先 grep 确认，别照抄任何文档（含交接文档）的行号**。
20. **交接文档本身可能过期**：本会话收到的任务说「Phase 2 待做」，实际早已 ship。
    ⇒ **第一步永远是跑 §二 的复核命令**，数字对不上先查环境/历史，不要先改代码。

---

## 十、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么 |
|----|----------|----------|
| 判据层 | ADR `## 状态` + `§五 Verification` / `§决策 7 条件` 勾选 | 决策的验收判据兑现了没有 |
| **现状态 + 条目映射** | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.x / §三 覆盖率 / §四 缺口 / §六 风险 | Pi 哪条机制没到位、归谁；**当前覆盖率与 O1 的唯一权威** |
| 排期层 | `.rddf/improvements/<name>.md` 的 `## Status` + `.rddf/roadmap/...md` §五/§七/§十 | 什么时候做、还剩什么、顺序 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md` §三.1 的阶段换算表与条目映射 | 口径定义；⚠️ 其 §A–§I 逐条状态是 **2026-11-27 冻结快照**，不要改单条（会让 §三 总计与 §F 自相矛盾） |
| 审稿留痕 | `.rddf/reviews/*.md` | 过程日志（不进 ADR 正文）。本会话新增：`adr-0069-d3.md`、`adr-0091-v5-v7-v8-amendment.md`、`adr-0052-entry-tool-ea.md` |

⚠️ **指针已修正**：此前 roadmap 说「累计口径唯一数据源是 baseline §三.1」，但 baseline 实测表停在 47.9%
且自述以 as-built 为准 ⇒ **成环**。现在：**当前态一律看 as-built §三**。

---

## 十一、建议的第一步

1. **复核基线**：跑 §二 的命令，确认 core **294/294** + examples **38/38** + 5 守卫绿 + active 0 + **99** 份提案。
   对不上先查环境，**不要先改代码**。
2. **先问是否 push** 那 5 个未推 commit（§七）。
3. **建 OpenSpec change** `openspec/changes/2026-12-02-extension-hook-wiring/`（5 文件），
   `tasks.md` 直接抄 roadmap §五 3.2a 的**六件套**，并把「清单→断言」映射写成 AC。
4. **做 ① 3.2a**：按六件套实施，验收照 **ADR-0069 §7 条件 6 三条腿**（含防假绿的三条注意）。
   改 `plugin_loader.h/.cpp` 是**扩参**（additive）⇒ 核调用方：`main.cpp:387` 的 `load_so` 是唯一宿主调用点。
5. **做完 ① 立刻跑全量 + examples + `test_pdk_chat_demo_rpc_mode`**（它与你同改装配区）。
6. **然后按顺序 ②→③→④→⑤**，3.1b 可插空。
7. **每批结束同一套同步**：as-built §二.x/§三 → 覆盖率复算（照 §一 的表，注意 O1 零余量）→
   ADR 判据勾选（事实登记可做，**决策条款不可自改**）→ improvement Status →
   `gen-improvement-index.py` → 5 守卫 → commit（带 `[Reverse Indicator]`）→ 归档（`git add -f`）→ 用户确认后 push。

**遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义 / 改出口门禁阈值 / 改 roadmap 的 Phase 范围 /
动 `~/.config/opencode/**`（治理面）/ 真实 LLM 验收连续失败 3 轮 /
发现「文档说 ✅ 但代码或测试里没有」的漂移（**先取证再动手** —— 本会话三次靠这个抓到东西，
其中两次是**我自己上一版写错的**：「能力表在撒谎」和「`thread_local` 非静态成员」）。
