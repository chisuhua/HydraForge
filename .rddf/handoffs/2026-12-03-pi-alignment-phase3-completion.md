# 新会话交接提示词：Pi 对齐 **Phase 3 收官**（3.2b → 3.2c 残余 → 出口判定）

> **交接日期**：2026-12-03 ｜ **来源会话**：builder（V8/V7/V5/3.2a/dtor-A/3.1b/3.2c 已 ship）+ verifier（验收报告）
> **本文件是本轮唯一权威交接**（旧交接 `2026-12-02-pi-alignment-phase3-remaining.md` 已被本文件取代，
> 但其「已踩过的坑 / 硬编码清单 / 权威分层」三节仍有效，已内联到 §六/§七/§八）。

---

## 一、任务

**目标**：把 **Pi 对齐 Phase 3 收口** —— 做完 3.2b（6 个 baseline item）+ 3.2c 残余 + 缺陷 B，
拿到 Phase 3 出口判据的**达成证据**（或明确的「差哪一条 + 为什么」的裁决材料）。

**Phase 3 出口门**（roadmap §十 / objective §6.2）：**加权覆盖率 ≥ 75%** 且 **O1（✅ 累计）≥ 53**。
当前：**69.3%（45 ✅ / 7 🟡 / 15 ❌ / 3 ⚠）/ O1 = 45**（口径权威 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三）。

⚠️ **算式（别自己估）**：3.2 全链做完 ⇒ 3.2b 的 6 条 + 3.2c 的 #57 ⇒ 6 个 ✅ ⇒ O1 = 51；
**#67（22/33 + 11 条显式 N/A）是否算 ✅ 决定出口是 51 还是 52** ⇒ **裁决请求是出口的最后一块拼图**。

---

## 二、当前真实状态（每条可复核，**先跑这些命令再动手**）

```bash
cd /workspace/main/HydraForge
git log --oneline origin/main..HEAD          # 7 个未推 commit（见 §三）
cmake --build build-test -j4                 # 0 error
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200   # 302/302
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                 # 41/41
ls -d openspec/changes/*/ | grep -v archive | wc -l                                          # 0
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
```

- **门禁基线**：core **302/302** · examples **41/41** · TSan 定向 **0 warning** ·
  `adr_lint` ✓ · `docs_drift_audit` **0 DRIFT** · `gen-improvement-index --check` ✓（99 份）
- **未推**：本地领先 `origin/main` **7 个 commit**（**开工前先问用户是否 push**）
- **未提交**（verifier 产出，待 builder 一并提交）：`.rddf/reviews/pi-alignment-verify.md`
- **TSan 树**：`build-tsan` 已配置（含 examples）

---

## 三、已完成（**不要重做**）

| commit | 内容 | 守卫 |
|---|---|---|
| `d8f68db` | **3.2a** hook 通路接通（ADR-0069 条件 6；loader 转发宿主 registry + `pdk_register_hooks` dlsym + CoordinatorBackend 透传 + E2E Deny/归因 + manifest_validator 修复） | `test_hook_wiring` 11/6、`test_hook_wiring_e2e` 30/5、`test_pdk_chat_session_hook_result_rewrite` 7/1 |
| `4f7032e` | chat-session `~Impl` **dtor race 缺陷 A**（先 join input thread 再收尾 timer；`timer_=nullptr` 的 use-after-free） | `test_chat_session` 7.C32-1 churn ×50（33 断言/12 例） |
| `b445fec` | **V8** 能力位（ADR-0091 §二.7.4：`optional<bool>` + `native_tool_capability()` + free_text 解析器**下沉为公共单一实现**） | `test_agent_harness_capability` 23/4 |
| `04bab06` | **V7** 协议标注（`meta["protocol"]`，执行回路**收尾处唯一一次**打标） | `test_pdk_chat_session_protocol_labeling` 36/7 |
| `8184fcb` | **V5** 并行工具执行（§二.3/§二.7.1/§二.7.2：jthread + index 槽位、`tool_call_id` 配对键、三条款） | `test_tool_parallel_execution` 53/6 + `test_coordinator_backend` 30/5 |
| `31a6e3a` | **3.1b** RPC 命令面（33 命令清单本体 + 11 条显式 N/A；命令面 **22/33**） | `test_pdk_chat_demo_rpc_commands` 91/10 + `rpc_mode` 43/8 |
| `e76a491` | **3.2c** Skills frontmatter（四键公共解析 + `disable-model-invocation` + `allowed-tools` 执行期白名单） | `test_skill_frontmatter` 23/5 |

**verifier 验收结论（2026-12-03）**：**通过（有条件）** —— 6 个 change 的 AC 全绿；
2 个「承诺 > 证据」的守卫缺口（见 §四⑥）；遗留清扫全 0。报告：`.rddf/reviews/pi-alignment-verify.md`。

---

## 四、待做工作（**Phase 3 全部剩余**）

### ① 3.2b ｜ D3-A 余下（**≈5 人日，6 个 baseline item ⇒ 建议拆 6 个独立 change**）

| item | Pi 机制 | 本仓现状 | 落点提示 |
|---|---|---|---|
| **#52** | 进程内扩展模型（注册 tool/command/provider/UI） | 🟡 `.so` 插件 + `DECLARE_TOOL`/`DECLARE_COMMAND`；**无统一 API 对象** | command 面 + 统一注册对象；归属按 ADR-0069 §8.1（loader 只 dlsym 转发，registry 由宿主注入） |
| **#53** | 完整生命周期事件面（~35 主题） | 🟡 `IInteractionBus` 有主题，缺 session/model/tool_call **门控型**事件 | 事件目录 + 门控语义（可取消/可改写） |
| **#54** | handler 组合语义（通知/变更/链式/门控/覆盖） | ❌ 无语义文档 | 语义文档 + 错误策略（**门控类 fail-closed**） |
| **#55** | 扩展可持久化自定义状态 | ❌ 无 | append entry + 恢复（entry 形状层已由 ADR-0079 v1.3 D18 ship ⇒ 只补「扩展写 + 恢复读」） |
| **#56** | 资源发现可扩展（skills/prompts/themes 路径） | 🟡 `PluginConfig` 支持 so/skill/dsl/wasm，无路径扩展 | 资源发现路径可扩展（全局 + 项目） |
| **#58** | prompt 模板规范（`$1`/`$@`/默认值/引号） | ❌ 无 | 参数展开 + 引号语义 |

⚠️ **归属与边界**：不撞 ADR-0021 §3.5（PDK 头只依赖 contract）；遵守 ADR-0069 §8.1；
每个 item 一个 change ⇒ 可独立归档、独立计 O1（**这是出口计分的关键**）。

### ② 3.2c 残余 ｜ #57 的另一半（≈0.5 人日）

`allowed-tools` ⇒「**未列工具对模型不可见**」（= harness 侧 per-turn 工具暴露度对接 1.4 暴露度策略）。
本轮只落了**执行期**白名单（技能自己的 `call_tool` 白名单）⇒ **#57 仍记 🟡**。
落点提示：`HarnessConfig`/工具声明集（`tool_declarations.h`）在**该技能被调用时**的 per-call 暴露度。

### ③ chat-session-impl-dtor-race **缺陷 B**（独立 change，≈1 人日）

- 缺陷 A **已修**（`4f7032e`）；**B 未修**。
- 根因报告已落：`.rddf/reviews/chat-session-impl-dtor-race.md` ⇒ **链接层双析构**（`.so` 的
  `cancellation_globals.o` 与宿主 atexit 各析构同一个 `g_cancellation_registry`）。
- ⚠️ B 与 A **不同源**（A 是 `timer_` 的 use-after-free；B 是**双析构**）⇒ 修法与 A 无关，
  **不要**把 B 当成「A 的延伸」去改析构顺序（AGENTS.md 反复踩过 TimerService dtor hang /
  Wave 4.7 `worker.join()` 顺序的坑）。

### ④ #67 评分裁决（**出口的最后一块拼图**，需用户/作者拍板）

事实：命令面 **22/33** + **11 条显式 N/A**（逐条理由见 `docs/research/2026-12-03-pi-rpc-command-inventory.md` §二）。
裁决请求已写在 `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §十 ⇒ **本仓不自行改写 baseline 评分**。
选项：(a) #67 记 ✅（N/A 视为已覆盖）⇒ O1 = 52；(b) 记 🟡 ⇒ O1 = 51 ⇒ 出口需另找一条 ✅ 或调阈值。

### ⑤ architect 待办（**超 builder 权限** ⇒ 切 architect；遇上了先做别的，别硬改）

1. **objective §6.2 的 P2 门禁**：把「插件能阻断一次危险工具调用」升为正式门禁需写入
   `docs/architecture/2026-11-27-coding-agent-objective.md` §6.2（此前标注的 §六.1 引用**已核实落空**）。
2. **ADR-0091 §二.7.2 补 hook 并发条款**：3.2a 后 hook 真执行、V5 后 hook 在 worker 线程并发跑插件代码，
   但 §二.7.2 的并发封口清单**只字未提 hook**、ADR-0069 §4 只说「同步钩子 only」
   ⇒ 「并行批次下 hook 的并发契约」**无 ADR 归属**（已登记在 extension-surface）。
3. **两处文档漂移**：
   - `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §六.3 仍写「chat 主路径走执行回路、
     校验与审计尚未统一」⇒ 与 §二 #34 行 / ADR-0091 V2 / 代码（`coordinator_backend.cpp` + `main.cpp` 注入）矛盾；
   - `docs/research/2026-11-27-pi-capability-baseline.md` #36 行仍写「chat 主路径绕过 coordinator」
     ⇒ 属 **2026-11-27 冻结快照**（不改单条），建议加一行指针指向 ADR-0069 修订记录。

### ⑥ verifier 的 2 个守卫缺口（小、快、直接消除验收债）

- **GAP-1**：RPC「后台路径异常不逃逸」**已实现**（`rpc_handler.cpp` 两处 try/catch ⇒ `command_failed`）
  但**全仓零断言** ⇒ 补一条用例，或把该承诺从 spec 里收敛掉。
- **GAP-2**：`test_skill_frontmatter.cpp` 头注释声称覆盖「越权工具在子进程侧被拒（tool not allowed）」，
  但 5 个用例只测了 **capability 派生**（被声称的拒绝是**既有**代码
  `src/modules/skill_interpreter/skill_interpreter.cpp:778`）⇒ 补端到端断言，或改注释与证据一致。

### ⑦ 出口复算与收口（每个 item 做完都要做）

as-built §二.x 记录 + §三 覆盖率复算（照 §一 算式，**注意 O1 零余量**）+ ADR 判据勾选（事实登记可做，
**决策条款不可自改**）+ improvement Status + `gen-improvement-index.py` + 5 守卫 + commit + 归档 + 登记。

---

## 五、已知问题（**沿用，仍未关闭**；别混着改）

### A. 判据 / 文档
1. **ADR-0090 §五 V8 仍不勾**（要求整体复核 §七 两栏，未执行）⇒ **不要代勾**。
2. **ADR-0053 `pdk_register_agent` ABI 三重漂移**（返回值/参数/命名空间；loader 从不加载）⇒ 已登记为
   ADR-0069 §8.3 的 D3-A 收敛项，**agent 面签名归 ADR-0053**，别在 ADR-0069 或代码里另定。
3. **ADR-0069 条件 5** 仍被 `test_cost_tracking_decorator` 的既有失败挡着（与本批无关）。

### B. 代码边界
4. **transcript 目录边界**：`enable_transcript=true` 且 `persist_dir`/`transcript_dir` 都为空 ⇒
   writer 目录退化成相对路径 `transcripts/`（落 cwd）。无测试无文档。
5. **`ToolMetadata` 只能末尾追加**（全仓 115 处位置聚合初始化）。
6. **`test_skill_interpreter` 高负载 flaky**（单跑 PASS）⇒ 门禁显式 `-E`，**不要删**。
7. **`set_stream_sink` 零生产调用方**；`CloudGenerationStream` **仍在用** ⇒ **不要当死代码删**。
8. **demo 的 mock 模式 `Tool not found: loop/run`** 是**既有**缺口（`--mode json` 与 `--mode rpc` 同错，
   已对照排除）⇒ 不是 rpc 引入的，别顺手「修」。
9. **LSP discipline 门禁红**（`pdk/model_router/*` clangd 缓存误报，**不在**本批 diff 内）
   ⇒ `rm -rf .cache/clangd` 重索引后复检；别把它当本批回归。

---

## 六、硬约束（违反会卡在门禁上）

### 构建与测试
- `cmake -S . -B build-test` → `cmake --build build-test -j4`。
- 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
  **+ examples 树**（新 examples 测试后两棵树都跑）。
- **新增测试文件后必须重跑 `cmake -S . -B build-test`**：`tests/CMakeLists.txt` 用 `file(GLOB)`；
  **`examples/pdk_chat_demo/tests/CMakeLists.txt` 是显式 `add_executable` + `add_test`（两处都要注册）**。
- **改配置 / 默认值 / 公开头文件后必须跑全量**。
- **TSan 树**：`cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DAGENTICDSL_ENABLE_TSAN=ON
  -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON` ⇒ ⚠️ `AGENTICDSL_BUILD_EXAMPLES` **默认 OFF**
  ⇒ 不显式开就没有 examples 测试目标（踩过：binary 不存在 + grep 空输出 ⇒ 误判「0 告警 = 通过」）。
- **并发改动必须另跑 TSan**（含 hook 的并行批次也要跑）⇒ 这是 V5 的硬判据。

### commit 规范
- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/ `failure_traces` /
  `ablation` / `context_ids`。
- 🔴 **`git commit` 必须单独成一条命令**：`git add <paths>` 一次调用 → `git commit -F <msg 文件>` **另一次**调用。
  含 `;`/`&&`/`||`/`|`/`&`/换行的拼接会被 commit-gate **整条拒绝**；也别用 `bash -c` 包装。
- **`git push` 必须等用户确认**，确认一次只覆盖一次。**开工前先问是否推那 7 个 commit**。
- 每个 commit 都要能独立构建：暂存前先 `git status`。

### ADR / OpenSpec / 角色
- 改 ADR 决策条款 / on-disk 语义 ⇒ 切 **architect** + 作者批准 + 24h cooling-off + oracle→critic 双审。
  **判据勾选（`- [ ]`→`- [x]`）+ 写证据 = 事实登记，builder 可做。**
- 改 ADR 后跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。
- 每批建 `openspec/changes/<date>-<name>/`（5 文件），`openspec validate <name> --strict` **实跑**（别只记
  checkbox —— 本仓两次栽在「声称 valid 但没跑」）；完成后移入 `archive/` ⇒ ⚠️ **archive 在 `.gitignore` 内
  ⇒ `git add -f`**，并在 `docs/active-status.md` 登记。
- 本仓**没有** `.rddf/commit-gate.json` ⇒ commit 不被验证门拦 ⇒ **「已验证」不是门禁保证的**，自己跑完门禁再提交。
- 本仓**没有** `arch-docs.json` ⇒ 架构文档面按 fallback 目录集判定。

### 本仓的硬编码清单（改一处必同步另一处）
| 事实 | 位置 | 同步要求 |
|---|---|---|
| contract 头清单 = **16 头** | `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` | 新增 contract 头 ⇒ 数组 + `tests/test_sync_pdk_contract.sh` 的 **16** 与正则枚举 |
| CLI flag 表 = **14 项** | `examples/pdk_chat_demo/cli_args_parser.cpp` | 加 flag ⇒ `tests/test_cli_args_parser.cpp` 的 `table.size() == 14` + 解析用例（**加 `--mode` 的新取值不算加 flag**） |
| `--mode` 合法值 = **4 个** | `cli_args_parser.cpp` | 加值 ⇒ `is_known_mode` + 错误文案 + `test_cli_args_parser` 的「未知值」样本 |
| 提案状态索引 | `.rddf/improvement-suggestions.md` | 改任何 `## Status` 行后跑 `python3 tools/gen-improvement-index.py`，否则 `--check` 红 |
| 审计工具豁免集 | `tools/docs_drift_audit.py` 的 `NON_IMPLEMENTED_SYMBOLS` | 引用 `pdk/` 内类型名进 ADR 时可能需**逐符号 + 书面理由 + 退出条件**的豁免 |

---

## 七、真实 LLM 验收（改动工具链 / 请求组装 / harness / 持久化后必跑）

```bash
export HYDRAFORGE_REAL_LLM_PROVIDER=qwen
export DASHSCOPE_API_KEY=sk-...          # DeepSeek 余额为负（402）⇒ 一律用 DashScope
cd /workspace/main/HydraForge/examples/pdk_chat_demo
scripts/acceptance/phase1-coding-agent.sh --provider qwen --model qwen-plus --build-dir build-test --timeout 700
scripts/acceptance/phase2-compaction.sh   --provider qwen --model qwen-plus --build-dir build-test --timeout 700
```
- ⚠️ 两个脚本都要求 cwd 能找到 `config.json`；`--model` 只能用 `qwen-plus`（config 里没有 qwen-flash）。
- ⚠️ `HYDRAFORGE_SKIP_REAL_LLM=1` 时 `must_realllm` **FAIL**（不允许 mock 冒充）。
- ⚠️ `test_l2_real_llm_e2e`（label `must_realllm;l2-evolution`）**会红**（硬编码 `--real-llm deepseek` ⇒ 撞 402）
  ⇒ **不是回归**，主门禁 `-LE must_realllm` 已排除。

---

## 八、已踩过的坑（照抄结论，**别重新踩**）

1. `IToolRegistry::list_metadata()` **按值返回整表** ⇒ 对它取元素地址会悬垂；每批次拷快照。
2. `HarnessConfig::tools` 为空 = **全部已注册工具** ⇒ 断言「未声明工具时 tools 为空」必须先 `unregister`。
3. demo 的 stdin 按行读 ⇒ 多行 prompt 被拆成多条消息；验收脚本必须**单行**。
4. `deepseek-v4-flash` 触发 reasoning mode（content 恒空）⇒ 用 `deepseek-chat` 别名。
5. **事件单点发射**：backend 注入时由它发 `tool.execution.*`，执行回路只在**本地拒绝**时发。
6. 成员初始化顺序：`bus_(std::move(bus))` 之后再 `std::move(bus)` 会拿到空指针。
7. 测试 tag 不能用 `[#34]`（Catch2 保留）⇒ 用 `[pi-34]`。
8. 事件异步分发：写盘/断言前必须 `bus->wait_for_drain()`。
9. `ToolResult::usage` 与 `tool_chain::Scope` 是「自身 + 子调用」口径 ⇒ 只选一种记账，否则双计。
10. 🔴 **`thread_local` 不能修饰非静态数据成员**（非法 C++）⇒ per-thread 用 **namespace 作用域 `thread_local`
    + RAII save/restore**；`static thread_local` 成员是**跨实例共享**的每线程副本（注意语义）。
11. 🔴 **`PASS_REGULAR_EXPRESSION` 是列表（OR，不是 AND）** ⇒ 需要 AND 就用 CMake 脚本 `execute_process` 自判。
12. 🔴 **`cv.wait(lock, pred)` 的「谓词已真但没人 notify」= 静默死锁** ⇒ **改状态的一侧必须负责 notify；
    退出条件要覆盖所有置位路径**；「等队列空」≠「等任务做完」⇒ 判据要含 in-flight 计数。
13. **并发测试不能用 `std::ostringstream` 收多方写入** ⇒ 用 mutex 保护的 `std::streambuf` 行收集器
    （见 `test_pdk_chat_demo_rpc_mode.cpp` 的 `LineCollector`）。
14. **并发判据要用「顺序」而不是「存在」来证明**（全串行实现会让顺序反过来 ⇒ 才有区分度）。
15. **TSan 树默认不建 examples** ⇒ 跑 examples 前必须显式 `-DAGENTICDSL_BUILD_EXAMPLES=ON`。
16. **文档里的 `file:line` 会随提交漂移** ⇒ 引用前先 grep 确认，**别照抄任何文档（含交接文档）的行号**。
17. **交接文档本身可能过期** ⇒ 第一步永远是跑 §二 的复核命令，数字对不上先查环境/历史，**不要先改代码**。
18. **并行执行回路的三处并发陷阱**（V5 已踩过）：worker 里**异常不得逃逸**（会 `std::terminate`）、
    审批回调要**递归**互斥（同线程嵌套审批自死锁）、嵌套守卫的 tls **跨代际播种**（否则可无限递归）。

---

## 九、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么 |
|----|----------|----------|
| 判据层 | ADR `## 状态` + `§五 Verification` / `§决策 7 条件` 勾选 | 决策的验收判据兑现了没有 |
| **现状态 + 条目映射** | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.x / §三 覆盖率 / §四 缺口 / §六 风险 | Pi 哪条机制没到位、归谁；**当前覆盖率与 O1 的唯一权威** |
| 排期层 | `.rddf/improvements/<name>.md` 的 `## Status` + `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五/§七/§十 | 什么时候做、还剩什么、顺序 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md`（**2026-11-27 冻结快照**，勿改单条） | 口径定义 |
| 审稿留痕 | `.rddf/reviews/*.md` | 过程日志（不进 ADR 正文） |

---

## 十、建议的第一步

1. **复核基线**：跑 §二 的命令，确认 core **302/302** + examples **41/41** + active 0 + 99 份提案；
   对不上先查环境，**不要先改代码**。
2. **先问用户两件事**：① 是否 push 那 7 个 commit；② **#67 评分口径**（O1 52 vs 51 ⇒ 出口算式）。
3. **提交两份未跟踪的交接产物**（本会话 verifier + 文档产出，**均未 commit**）：
   `.rddf/reviews/pi-alignment-verify.md`（验收报告）与
   `.rddf/handoffs/2026-12-03-pi-alignment-phase3-completion.md`（本文件）。
   ⚠️ **不要提交** `.rddf/state/ledger.jsonl`（环境生成）。
4. **补 2 个守卫缺口**（GAP-1/GAP-2）⇒ 小、快、直接消除验收债。
5. **开 3.2b**：建议**一个 baseline item 一个 change**（6 个）⇒ 可独立归档、独立计 O1；
   先做**能独立达成**的 #58（prompt 模板）与 #56（资源发现路径），再做依赖多的 #52/#53/#54/#55。
6. **每项收尾固定动作**：门禁（core + examples）→（并发时）TSan → OpenSpec 5 文件 + `--strict` 实跑 →
   归档（`git add -f`）+ `docs/active-status.md` → as-built §二.x/§三 → improvement Status →
   `gen-improvement-index.py` → commit（带 `[Reverse Indicator]`）→ 用户确认后 push。
7. **每项做完请用户裁决 #67 口径 + 排 architect 待办**（这三件都不是 builder 能自决的）。

**遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义 / 改出口门禁阈值 / 改 roadmap 的 Phase 范围 /
动 `~/.config/opencode/**`（治理面）/ 真实 LLM 验收连续失败 3 轮 /
发现「文档说 ✅ 但代码或测试里没有」的漂移（**先取证再动手** —— 前一轮三次靠这个抓到东西，
其中两次是**自己上一版写错的**：「能力表在撒谎」与「`thread_local` 非静态成员」）。
