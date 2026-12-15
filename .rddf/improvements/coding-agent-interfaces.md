# coding-agent-interfaces

**优先级**: 🟠 P1 | **来源**: `docs/research/2026-11-27-pi-capability-baseline.md` §I (65-70)
**阶段**: pi-alignment P3（3.1） | **分类**: interface | **类型**: feature
**主题**: print / JSON / RPC / SDK 四种接口共用同一 agent + session
**Baseline items**: #65 #66 #67 #68 #69 #70

## Status: 🟡 PARTIAL（3.1 两段均 ship；**#68 ✅ / #67 🟡** —— Pi 的 RPC 是 33 命令；**2026-12-03 3.1b 已补**：清单本体产出（33 条逐条 + **11 条显式 N/A 集**逐条理由），本批实现 **11 条**（clear_queue / new_session / cycle_model / get_available_models / switch_session / get_session_stats / get_fork_messages / get_entries / get_last_assistant_text / set_session_name / get_commands）⇒ 命令面 **22/33**；守卫 `test_pdk_chat_demo_rpc_commands`（表驱动 + 8 定向，10 例 / 91 断言）⇒ core 301/301 + examples 40/40 + TSan 0 warning；change `2026-12-03-interfaces-rpc-commands` 已归档。**2026-12-03 作者裁决：#67 记 🟡**（只认命令面 22/33 实做；**11 条显式 N/A 不计覆盖**）⇒ **O1 = 52**、加权 **54.0/70 = 77.1%** ⇒ **Phase 3 出口 O1 门（≥53）未达成，差 1 条**（加权门已达成）。后续路径：① 从 Phase 4 取 1 条转 ✅（`#47`/`#48`，属范围扩展）；② 调出口阈值（需 architect））

> **⚠️ 2026-12-15 更新**：主 AC「三种模式结果等价」**已补可跑判定方法**（守卫 `scripts/acceptance/check-mode-equivalence.sh` / ctest `examples_pdk_chat_demo_mode_equivalence`）⇒ 该 AC 已勾（含证据）。**#67 仍 🟡**（作者 2026-12-03 裁定：只认命令面 22/33）⇒ 状态仍 🟡 PARTIAL；状态上调 = 作者裁决范围（2026-12-14 R3）⇒ 本轮不代做。


> ### metis 结论（2026-12-02，批量 1 轮，见 `coding-agent-extension-surface` 的 metis 段）
>
> | # | finding | 处置 |
> |---|---|---|
> | 缺失 AC | 🔴 **3.1b 无清单的估时不可被挑战**：「对着 `get_commands` 类接口逐一核」假设 Pi 侧有可机读的 33 命令清单，但 **baseline #67 只有「33 命令，id 关联」六个字，无清单**；该接口是否存在、清单权威来源在哪**均未证实** | ✅ **第一交付物改为「清单本体 + 显式 N/A 集（逐条理由）」**，并据此**重估 2.5 人日**；目标集 = 清单 − N/A（不是「全做完」）；「清单→逐条断言的映射」本身列为交付物（否则「与 Pi 对齐」不可证伪） |
> | AI slop | 「每条命令 id 回显 + 错误不抛」对 21 条是 21×2 断言的体力活 ⇒ 容易被写成 21 个复制粘贴的 TEST_CASE 或干脆漏几条 | ✅ 要求**表驱动用例**（一张 `{method, params, 期望}` 表 + 一个循环） |
> | 歧义 | 归类原则「会改会话状态的进队列，只碰自带锁面的走带外」**对 steer/follow_up 不自洽**（它们写队列＝改状态，却在带外）⇒ 补 21 条命令时每条都要重新争论归属 | ✅ 改写为真正的判据：「**改的是不是自带锁的独立面**」，逐面点名（`steering_mutex_` / `follow_up_mutex_` / `cancellation_mutex_` / handler 原子量 vs 无锁的 `Impl::messages` 与分支树） |
> | 边界 | 3.1b 若加「卸载插件」命令，会与 `IToolHookRegistry` **无 unregister + dlclose 悬垂指针**直接相撞 | ✅ 登记该交叉，并规定**必须在 hook 寿命契约定下来之后**才能做 |
> | 计数 | 主 AC「三种模式结果等价」自登记至今未勾，且**无判定方法**（json 可从事件流重建工具序列，interactive/print 拿什么比？） | ⚠️ 如实登记为**待补**：Phase 3 出口引用它之前必须补判定脚本或降级措辞（已进移交清单） |
**Ship evidence**（`openspec/changes/archive/2026-12-01-interfaces-json/`）：

- ✅ **#65 共用同一 agent/session**：`interactive` / `print` / `json` 三模式共用同一 `ChatSession` +
  事件总线 + 持久化路径，差异只在「输入从哪来、结果写到哪」。非 TTY 自动降级到 `print`；
  死 flag `--offline` 已删除（`--help` 不再撒谎）。
- ✅ **#66 严格 JSONL**：`JsonEventHandler` —— 首行 session header、`seq` 连续、
  `message_update` **delta-only**、`result` / `shutdown` 前 `wait_for_drain()`（否则异步总线会让
  `result` 抢到更小的 `seq`，实测）、stdout 只放协议。
- ✅ **#69 有序关闭**：EOF ⇒ `eof`；第一次信号 ⇒ 优雅退出；**第二次信号 ⇒ `_Exit(130)`**。
- ✅ **#70 SDK `dispose()`**：幂等；取消在途 run、关输入线程、释放 provider/harness；
  之后 `chat()` 恒失败且不再调 provider；demo 在 `dlclose` 插件前显式调用。
- ✅ **2026-12-02 已补：3.1 后半 —— `--mode rpc`（#67/#68）**
  —— `examples/pdk_chat_demo/rpc_handler.{h,cpp}`（新建）：stdin 逐行 JSON 请求 →
  stdout JSONL 响应/事件；**12 个命令**（`prompt` / `steer` / `follow_up` / `abort` /
  `get_state` / `get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` /
  `shutdown`）；`id` **原样回显**（`ok:true`+`result` / `ok:false`+`error{code,message}`），
  事件行**无 `id`**（`type:"event"`）⇒ 消费方可判别。
  守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`（8 例 / 43 assertions：
  id 回显 / 未知 method 仍回显 id / 非法输入不抛 / prompt 走 mock / **并发两请求不串话**
  （带外 `get_state` 在 prompt 还在跑时先回）/ abort 带外生效 / steering 入队 / shutdown 收尾）。
  ⚠️ **诚实边界**：Pi 的 RPC 是 **33 个命令**，本批只落地 **12 个** ⇒ **#67 记 🟡（部分）**，
  不是 ✅；**#68 记 ✅**。逐条现状见 as-built §二.8。
  ⚠️ **未做**：standalone PDK 仓库双仓同步（新增 `ChatSession::push_steering` /
  `push_follow_up` 公开 API，ADR-0021 §7）—— 需 `git push`，等用户确认。
- ⚠️ **诚实边界**：`message_update` 是「一轮一条 delta」的诚实版（消费方累加即得全文）。
  真·增量需把 2.3 的 provider 层流式（**零生产调用方**）穿透到 harness —— 独立改进项。

## Why

- `--print` / `-p` 与 `--offline` 在 `cli_args_parser.cpp:42-43` 解析，但 `main.cpp` 零消费——「有 flag 无能力」。
- 无 JSON 事件流：事件日志是纯文本 `[HH:MM:SS] topic: summary`（`event_handler.cpp:94`），脚本无法消费。
- 无 RPC：IDE / 其它语言无法驱动 agent。
- 嵌入 API（`ChatSession`）可用，但没有 `dispose()` / runtime 替换契约，扩展生命周期不明确。

Pi 的判据是「所有接口共用同一 agent 与 session 机制」——不是四套实现。

## What Changes

1. `--print`：一次性执行，输出最终 assistant 文本；error/aborted → 非零退出码；非 TTY 自动降级。
2. `--mode json`：严格 JSONL（只按 LF 切分）；首条 session header；`message_update` delta-only；stdout 只放协议，诊断走 stderr。
3. `--mode rpc`：stdin 命令 + stdout 响应/事件；`id` 关联；最小命令集：`prompt / steer / follow_up / abort / get_state / get_messages / compact / set_model / fork / clone / get_tree / shutdown`。
4. SDK 契约：`dispose()`（中止 + 失效扩展上下文 + 解除订阅）、runtime 替换（new/switch/fork）后的订阅重绑。
5. 统一事件模型：interactive / print / json / rpc 都由同一份事件定义驱动（不各自翻译）。
6. **死 flag 处置**：`--print` 实现；`--offline` **删除**（当前无本地模型路径，保留会误导；未来本地引擎接入时由 `coding-agent-model-metadata` 恢复）。审计 Q4。

## Acceptance Criteria

- [x] 同一验收任务在 interactive / print / json 三种模式下结果等价（文本与工具序列一致）。
  > **✅ 2026-12-15 补判定方法（此前自登记起无判定方法 —— 见本文件 metis 段的「计数」行）**：
  > 守卫 = `scripts/acceptance/check-mode-equivalence.sh`（ctest
  > `examples_pdk_chat_demo_mode_equivalence`，0.55s）；**三条等价判据 + 一条判别力**：
  > E1 文本（`--print` stdout == `--mode json` 的 `result.text`）· E2 事件序列（两模式 stderr
  > 事件日志的主题序列相等）· E3 工具序列（`tool.execution.start` 的工具名序列相等，fixture 含一次
  > `fs/read`）· E4 **负控制**（换不同 fixture ⇒ 文本必须不等 ⇒ 证明比对有区分度）。
  > 驱动方式：`HYDRAFORGE_DEMO_MOCK_RESPONSE` fixture（本轮给 demo 加的注入点）+ 临时 cwd 的
  > `config.json`（`enable_turn_loop: true` + `tools: ["fs/read"]`）⇒ 跑的是 **harness turn loop** 路径。
  > ⚠️ **诚实边界**：本守卫直接覆盖 `--print` 与 `--mode json` 两种模式；**interactive 未直接覆盖**
  > （需 pty）—— 其等价性由「**非 TTY 自动降级到 print**」（`test_pdk_chat_demo_modes` 的
  > 「non-TTY stdin auto-degrades to print mode」用例）+ 三模式共用同一 `ChatSession` /
  > `EventHandler` 承担（`interfaces-json` change 的 #65）。
- [x] `--print` 在 provider 错误时退出码非 0，stdout 无杂讯。
  > **2026-12-16 兑现**：守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_modes.cpp`
  > 「--print exits non-zero with clean stdout when the provider errors」
  > （fixture 新增 `{"error":{"code":"server_error","message":"..."}}` 注入项 ⇒
  > `MockLLMProvider::set_simulate_error`；断言 `exit_code != 0` · `out.empty()` ·
  > 错误信息出现在 stderr）。需 `agent.enable_turn_loop=true` 才走到注入的 provider
  > （legacy `loop/run` 不吃它）⇒ 用例自建临时 cwd 的 config.json。
- [x] JSON 流可被脚本回放：按行解析出 turn/tool 事件，重建工具序列。
  > **2026-12-16 核对**：守卫 `scripts/acceptance/check-mode-equivalence.sh` 的
  > `json_events` / `json_tool_seq`（ctest `examples_pdk_chat_demo_mode_equivalence`）——
  > 按行解析 `--mode json` 的 JSONL，`type == "tool_execution_start"` 重建工具名序列，
  > 与 `--print` 的事件日志序列比对（E3）；带 E4 负控制（禁止恒绿）。
- [x] RPC：`id` 回显正确；并发两个请求不串话；SIGTERM 有序关闭。
  > **2026-12-02 兑现**：守卫 `examples/pdk_chat_demo/tests/test_pdk_chat_demo_rpc_mode.cpp`
  > （8 例 / 43 assertions）。「并发不串话」用**顺序**判定：带外的 `get_state`（id=s1）
  > 必然排在排队的 `prompt`（id=p1）**之前**（若实现是全串行则顺序相反 ⇒ 有区分度）。
  > 「SIGTERM 有序关闭」：外部停止信号 ⇒ 收尾行 `reason="signal"`；`shutdown` 命令 ⇒ `reason="command"`。
- [x] SDK：`dispose()` 后无回调触发（ASan/TSan 0）。
  > **2026-12-16 兑现**：`tests/test_pdk_chat_session_dispose.cpp` 新增
  > 「dispose leaves no callback firing through the bus」（dispose 后只多一条 `session.disposed`；
  > 再 `chat()` 被拒且总线零回调）。全文件 5 例 / 18 assertions 在 **ASan 构建**
  > （`-fsanitize=address` 定向构建，`ASAN_OPTIONS=detect_leaks=1:abort_on_error=1`）下 0 报错；
  > TSan 未单独跑（无新增并发面）。
- [x] `--offline` 不再被解析（`grep -rn '"offline"' src/` = 0）；CLI `--help` 不含该 flag。
  > **2026-12-16 核对**：`grep -rn '"offline"' src/` = 0；`pdk_chat_demo --help` 输出无 `offline`；
  > 守卫 `test_pdk_chat_demo_modes.cpp`「--offline is rejected as an unknown flag」+
  > `test_cli_args_parser.cpp:111`。

## 剩余段：3.1b —— #67 补齐 RPC 命令面（2026-12-02 登记）

**为什么单列**：`--mode rpc` 的**协议骨架**（id 回显 / 带外-排队分轨 / 有序关闭 / 事件行判别）
已在 2026-12-02 ship，这部分是 #68 的 ✅ 依据；但 Pi 的命令面是 **33 个命令**，本仓只落 **12 个**
⇒ **#67 只能记 🟡**。补齐是**纯增量**（往 `rpc_handler.cpp` 的命令分发里加方法），
不需要重开任何决策 ⇒ 可与 3.2a 并行排期，也可推到 Phase 4 前。

**已落 12 个**（2026-12-02，3.1 后半）：`prompt` / `steer` / `follow_up` / `abort` / `get_state` /
`get_messages` / `compact` / `set_model` / `get_tree` / `fork` / `clone` / `shutdown`。

**2026-12-03 本批再落 11 个**（3.1b）：`clear_queue` / `new_session` / `cycle_model` /
`get_available_models` / `switch_session` / `get_session_stats` / `get_fork_messages` /
`get_entries` / `get_last_assistant_text` / `set_session_name` / `get_commands`
⇒ 命令面 **22/33**（另 11 条显式 N/A，理由见清单文档 §二）。

**待补的大致类别**（Pi 侧，按能力归类，具体清单在实施时对着 `get_commands` 类接口逐一核）：
模型/参数类（thinking level、provider 切换 —— 依赖 4.2 的 #45/#46）、
会话类（rename / branch 列表 / 导出 / 剪枝）、工具类（enable/disable、exposure 调整 —— 可复用 1.4 的策略）、
扩展类（注册/卸载插件 —— **依赖 3.2a 的 hook 面**）。

**估时**：≈2.5 人日（不含依赖 4.2 / 3.2a 的那部分命令 —— 那些应随其前置一起做，不在此计）。
**验收**：
- [x] **第一交付物 = 33 命令清单本体**（⚠️ metis 命中：baseline #67 只有「33 命令，id 关联」六个字，
      **无清单**；而本提案原文说「对着 `get_commands` 类接口逐一核」——该接口是否存在、
      Pi 侧清单的权威来源在哪，**均未证实** ⇒ 2.5 人日的估时是**建立在这个未证前提上的**）。
      ⇒ 先产出「清单 + 显式 N/A 集（每条写不做的理由）」，**据清单重估工时**，再动手。
      > **✅ 达成（2026-12-03）**：清单本体 = `docs/research/2026-12-03-pi-rpc-command-inventory.md`
      > —— 从 Pi 的 `rpc-commands.md`（`/workspace/main/pi/packages/coding-agent/docs/`）逐条抄出
      > **33 条**（10 组：Prompting 6 / State 2 / Model 3 / Thinking 3 / Queue modes 2 /
      > Compaction 2 / Retry 2 / Bash 2 / Session 10 / Discoverable 1）+ **11 条显式 N/A 集**
      > （逐条理由 + 可核对的代码位置：thinking ×3 无数据模型 / queue modes ×2 无两种投递模式 /
      > auto_compaction 无开关 / auto_retry ×2 无机制 / bash ×2 无上下文注入落点 / export_html 无导出器）。
- [x] 目标集 = **清单 − N/A 集**（不是「全部做完」）：如需要 4.2 thinking level 或 3.2a hook 的命令，
      登记为**依赖 N/A** 而非静默漏掉。
      > **✅ 达成（2026-12-03）**：目标集 = **11 条**（清单 − 已落地 11 − N/A 11）⇒ 全部实现。
      > 「卸载插件」命令**未做**：它撞 3.2a 的 hook 寿命契约（无 unregister + dlclose 悬垂）⇒ 仍登记为依赖。
- [x] 每条命令都有 `id` 回显 + 错误不抛的断言（21 条 = 21×2 断言的体力活 ⇒
      **用表驱动用例**（一张 `{method, params, 期望}` 表 + 一个循环），不要写 21 个 TEST_CASE）。
      > **✅ 达成（2026-12-03）**：`tests/test_pdk_chat_demo_rpc_commands.cpp` —— 一张
      > `{method, params, expect_ok, expect_key, expect_error_code, out_of_band}` 表 + 一个循环
      > （带外命令额外断言「不 drain 也能看到响应」⇒ 归类可判）+ 8 个定向用例。
- [x] **清单 → 逐条断言的映射本身是交付物**（否则「与 Pi 对齐」不可证伪）。
      > **✅ 达成（2026-12-03）**：清单文档 §一的表格逐条给出「本仓落点 / 状态」，§三给出与 Pi 的
      > 形状差异；§四给出验收口径（命令面 22/33 + 11 条 N/A）。

**带外 / 排队的归类判定原则（metis 指出原文对 steer/follow_up 不自洽）**：
不是「会不会改状态」，而是「**改的是不是自带锁的独立面**」——
- 带外 = 只碰**自带锁或原子**的面：`steering_mutex_` / `follow_up_mutex_`（所以 `steer` / `follow_up` 是带外）、
  `cancellation_mutex_`（`abort`）、handler 自己的原子量（`get_state`）。
- 排队 = 碰**无锁的会话状态**（`Impl::messages`、分支树）。
⇒ 补新命令时按这条判，**不要重新争论一遍**。

⚠️ **与 3.2a 的交叉**：若 3.1b 加「卸载插件」命令，会与 `IToolHookRegistry` **无 unregister**
+ `dlclose` 悬垂指针的问题直接相撞（见 `coding-agent-extension-surface` 六件套第 6 件）
⇒ 该命令**必须在 hook 寿命契约定下来之后**才能做，已在此登记避免遗漏。

## Capabilities

- 可脚本化（CI、批处理）。
- 可被 IDE/其它语言驱动。
- 事件流可回放（测试与审计）。

## Impact

- **改动面**：`examples/pdk_chat_demo/main.cpp`、新增 `modes/`、`pdk/chat_session`（dispose/订阅）。
- **风险**：stdout 协议与现有日志混用会污染；需先分离日志通道。
- **估时**：7 天。
- **依赖**：`coding-agent-turn-loop`、`coding-agent-streaming-real`。
