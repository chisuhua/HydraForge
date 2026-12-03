# 新会话交接提示词：Pi 对齐 **Phase 3 出口裁决**（#67 裁定 → architect 三项 → Phase 4）

> **交接日期**：2026-12-03（第三轮）｜ **来源会话**：builder
> **本文件取代** `2026-12-03-pi-alignment-phase3-closure.md`（上一轮交接）。
> 上一轮交接里「剩余工作」的四项（#52/#53/#54/#55 + #57 残余）**已全部完成并归档**；
> 本轮**没有**新的过期点需要先排雷，但仍请先跑 §二 的复核命令。

---

## 一、任务

**目标**：把 Pi 对齐 **Phase 3 出口**落定 —— 3.2a / 3.2b / 3.2c **已全部 ship**，
现在只剩**一个计分变量**：**#67 的口径裁定**（O1 = 52 还是 53）。

**Phase 3 出口门**（roadmap §五 / §十）：**加权覆盖率 ≥ 75%** 且 **O1（✅ 累计）≥ 53**。

**当前（2026-12-03，本轮收口后）**：

| 判据 | 阈值 | 实际 | 结论 |
|------|------|------|------|
| 加权覆盖率 | ≥ 75% | **77.1%**（54.0/70） | ✅ 达成 |
| O1（✅ 累计） | ≥ 53 | **52** | ❌ 差 1（**只差 #67**） |

**现状构成**：**52 ✅ / 4 🟡（`#47 #48 #63 #67`）/ 11 ❌（`#13 #26 #42 #45 #46 #49 #50 #59 #60 #61 #64`）/ 3 ⚠（`#29 #31 #41`）**。
权威 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三（含可审计的逐条清单）。

**#67 的两条路（须用户裁决，用户已答「留到收口时定」）**：

| 选择 | 含义 | O1 | 出口 |
|------|------|----|------|
| (a) 记 ✅ | 11 条 **显式 N/A**（逐条理由 = 本仓无对应数据模型/机制/落点）视为已覆盖 | **53** | ✅ 达成 |
| (b) 记 🟡 | 只认 22/33 实做 | **52** | ❌ 差 1 ⇒ 需另找 ✅（现实候选 = Phase 4 的 #47/#48，**属范围扩展**）或调阈值 |

裁决材料：`docs/research/2026-12-03-pi-rpc-command-inventory.md`（22/33 + 11 条 N/A 的逐条理由）。

---

## 二、当前真实状态（**先跑这些再动手**）

```bash
cd /workspace/main/HydraForge
git log --oneline -6                       # 本轮 5 个 commit（见 §三）+ 上一轮交接
git status --short                         # 只应有 ?? .rddf/state/ledger.jsonl（**不要提交**）
cmake --build build-test -j4               # 0 error
ctest --test-dir build-test -LE must_realllm -j1 -E test_skill_interpreter --timeout 300   # 310/310
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                  # 44/44
ls -d openspec/changes/*/ | grep -v archive | wc -l                                        # 0
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
bash tests/test_sync_pdk_contract.sh                                                       # 0 错误（contract 头 = 17）
```

- **门禁基线**：core **310/310** · examples **44/44** · `adr_lint` ✓ ·
  `docs_drift_audit` **0 DRIFT / 0 WARNING** · `gen-improvement-index --check` ✓（99 份）·
  `test_sync_pdk_contract.sh` **0 错误**。
- **未推**：**11 个 commit 尚未 push**（`git rev-list --count origin/main..HEAD` = 11）⇒
  **push 必须等用户确认**。
- ⚠️ **宿主负载高时会看到 2 条时序断言 flake**（本轮实测 `load average ≈ 30`）：
  `test_chat_session_cancellation`（`elapsed < 100ms`）与 `test_tool_parallel_execution`
  （`parallel_ms < single_ms * 1.5`）。两者**单独跑 5/5 PASS**、`-j1` 全量绿 ⇒ 既有 flaky，
  与 #57 无关。**别误判成回归**。

---

## 三、本轮已完成（**不要重做**）

| commit | item | 内容 | 守卫 |
|---|---|---|---|
| `8fdb518` | **#53** | 扩展事件目录 + 门控面：**新 contract 头** `include/agenticdsl/contract/iextension_registry.h`（目录 = **15 个已接线主题** × 7 类别；只列已接线 ⇒ 插件不会订阅沉默主题）+ `IExtensionRegistry` + canonical ABI `pdk_register_extension`（`PDK_CONTRACT_DEPS` **16→17**）+ `transform_context` + `tool.before_call` 门控（拒绝仍回填错误结果 ⇒ 协议不断裂） | `test_extension_registry`(12) / `test_extension_registry_e2e`(2，真实 `.so`) / `test_pdk_chat_session_extension_events`(4) |
| `bf31edb` | **#54** | 五类组合语义（通知/就地变更/链式/门控/覆盖）+ **逐订阅失败策略**（通知 fail-open / 门控 fail-closed）+ 规则集 **R1–R6** + 语义规范 `docs/specs/extension-events.md` | `test_extension_registry` 21 例 / 96 断言 |
| `dcb8bc8` | **#55** | `IExtensionStateStore` + `src/core/extension_state_store.{h,cpp}`：落**会话 entry 层**（`type:"custom"`）⇒ **重启后读回**、**不进模型上下文**；投影把 `custom`/`custom_message` 认作**已知**类型（消除假告警） | `test_extension_state_store` 5 例 / 16 断言 |
| `a1a9bb5` | **#52** | 统一注册对象：插件经**同一个** `IExtensionRegistry` 注册 tool / command / provider；工具/命令**转发**宿主注册表（同一份存储）；**命令面 ABI 由此诞生**；provider **统一路径优先**、未注册回退 legacy 符号；装配顺序修正（`CommandRegistry` 提前构造 + 新增 `set_coordinator`） | `test_extension_registry` 25 例 + e2e 3 例 |
| `2079ae5` | **#57 残余** | **技能作用域**：`HarnessConfig::skill_scope_resolver` ⇒ 每轮把作用域外工具放进 `ToolExposurePolicy::excludes`（**复用 1.4** ⇒ 不下发/不进索引/**按名调用被拒**）；`is_hidden_tool` 补齐「策略排除也按名拒绝」；会话在「文件读命中 `SKILL.md`」时设作用域（**粘性**；空列表 ≠ 未声明） | `test_pdk_chat_session_skill_scope` 5 例 / 24 断言（含**会话 E2E** + **两次负向探针**） |

**已归档的 change**（5 文件完整，`openspec validate --archived --strict` 全 ✓）：
`2026-12-03-extension-event-catalog` · `2026-12-03-extension-handler-composition-semantics` ·
`2026-12-03-extension-persistent-state` · `2026-12-03-extension-unified-registration` ·
`2026-12-03-skills-per-turn-exposure`。

**as-built 新增段**：§二.19（#53）/ §二.20（#54）/ §二.21（#55）/ §二.22（#52）/ §二.23（#57）。

---

## 四、剩余工作

### ① 出口裁决（**唯一阻塞项**）

**#67 记 ✅ 还是 🟡** —— 见 §一 的两条路。裁决后：
- 选 (a)：更新 as-built §三（52 → 53）+ roadmap §十 + improvement `coding-agent-interfaces` 的
  #67 行 ⇒ 出口**达成** ⇒ 可写 Phase 3 收口记录并进 Phase 4。
- 选 (b)：O1 52 ⇒ 出口未达成 ⇒ 与用户确认走「Phase 4 的 #47/#48」还是「调阈值（需 architect）」。

### ② architect 待办（**超 builder 权限**，三项，均未做）

1. **objective §6.2 的 P2 门禁**：把「插件能阻断一次危险工具调用」升为**正式门禁**
   （用户已裁决要升）⇒ 改 `docs/architecture/2026-11-27-coding-agent-objective.md` §6.2
   （+ 作者批准 + 24h cooling-off + oracle→critic 双审）。
2. **ADR-0091 §二.7.2 补 hook 并发条款**：3.2a 后 hook 真执行、V5 后 hook 在 worker 线程**并发**跑
   插件代码，但 §二.7.2 的并发封口清单**只字未提 hook**、ADR-0069 §4 只说「同步钩子 only」
   ⇒ **扩展 handler 的并发契约无 ADR 归属**（#53/#54 之后这条更要紧：`IExtensionRegistry` 的
   handler 在**锁外**调用 ⇒ 并行工具批次下可能并发执行）。
3. **两处文档漂移**：
   - `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §六.3 仍写「chat 主路径走执行回路、
     校验与审计尚未统一」⇒ 与 §二 #34 行 / ADR-0091 V2 / 代码矛盾；
   - `docs/research/2026-11-27-pi-capability-baseline.md` #36 行仍写「chat 主路径绕过 coordinator」
     ⇒ 属**冻结快照**（不改单条），建议加一行指针指向 ADR-0069 修订记录。

### ③ Phase 4（未开工）

roadmap §六 / §十：**4.1 全局配置 → 4.2 MCP → 4.3 项目信任 → 4.4 项目级配置 → 4.5 session UX/trust**。
剩余 🟡/❌ 里 Phase 4 相关：`#47 #48`（虚拟模型路由）/ `#63`（session UX）。

---

## 五、本轮踩过的坑（照抄结论）

1. 🔴 **`SessionConfig` 名字二义**：`agenticdsl::SessionConfig`（`include/agenticdsl/types/session_config.h`）
   与 `hydraforge::pdk::SessionConfig`（`chat_session.h`）同名 ⇒ `using namespace agenticdsl;` +
   `using hydraforge::pdk::SessionConfig;` **冲突**。写 ChatSession 级测试时**显式限定**。
2. 🔴 **测试里构造 `std::optional<std::vector<std::string>>` 的花括号会撞构造函数重载**：
   `optional<vector<string>>{"x"}` 编译不过 ⇒ 写 lambda 显式返回类型 `-> std::optional<...>` 并
   `return std::vector<std::string>{...};`。
3. 🔴 **技能发现路径 = `<work_dir>/.hydraforge/skills/<name>/SKILL.md`**（不是 `skills/`），
   测试要把 SKILL.md 写到该路径下。
4. 🔴 **1.4 的「按名调用被拒」此前只对元数据 `kHidden` 生效**：`is_hidden_tool` 不认
   `ToolExposurePolicy::excludes` ⇒ 策略排除的工具仍可被点名调用。#57 顺带补上了这个闸口
   （`current_exposure_policy_`）；**再改 `excludes` 语义时注意这条已接线**。
5. ⚠️ **负向探针必做**：本轮两条关键断言（作用域收窄 / 按名拒绝）各做过一次「临时破坏实现 ⇒ 断言必红」，
   否则无法证明守卫承重。
6. ⚠️ **`openspec validate --all --strict` 有 92 条既有失败**（全在 `openspec/specs/**` 的占位
   Purpose）⇒ 别把它当门禁；门禁用 `openspec validate <change> --strict`。
7. ⚠️ **`git commit` 必须单独成一条命令**（commit-gate 拒绝含 `;`/`&&`/换行的拼接）⇒
   `git add` 与 `git commit -F <msg 文件>` 分两次调用。

---

## 六、硬约束

### 构建与测试
- `cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON` ⇒
  `cmake --build build-test -j4`。**新增测试文件后必须重跑 configure**（`tests/CMakeLists.txt` 用
  `file(GLOB)`；examples 树是显式注册，两处都要加）。
- 门禁：`ctest --test-dir build-test -LE must_realllm -j1 -E test_skill_interpreter --timeout 300`
  **+ examples 树**。`-j2` 在高负载宿主上会撞 2 条既有时序 flake（见 §二）。
- 并发改动（hook / 扩展 handler / 工具批次）**另跑 TSan**：`build-tsan` 已配置，但
  `AGENTICDSL_BUILD_EXAMPLES` 默认 OFF ⇒ 要显式开。

### commit / ADR / OpenSpec
- 每个 commit 带 `[Reverse Indicator]` 5 字段（`+ new_up` / `- old_down` drop_ratio /
  `failure_traces` / `ablation` / `context_ids`）。
- 🔴 `git commit` **单独成一条命令**；`git push` **等用户确认**（确认一次只覆盖一次）。
- 改 ADR 决策条款 / on-disk 语义 / 出口门禁阈值 / roadmap Phase 范围 ⇒ **切 architect**。
  判据勾选（`- [ ]`→`- [x]`）+ 写证据 = 事实登记，builder 可做。
- 每个 item 一个 change（5 文件）⇒ `openspec validate <name> --strict` **实跑** ⇒ 归档
  （archive 在 `.gitignore` 内 ⇒ **`git add -f`**）⇒ `docs/active-status.md` 登记。
  归档校验要求 **tasks 全勾** ⇒ 「遗留」写成**非 checkbox 的说明段**。
- 本仓**没有** `.rddf/commit-gate.json` ⇒ commit 不被验证门拦 ⇒ **「已验证」不是门禁保证的**。

### 本仓的硬编码清单（改一处必同步另一处）
| 事实 | 位置 | 同步要求 |
|------|------|----------|
| contract 头清单 = **17 头** | `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` | 新增 contract 头 ⇒ 数组 + `tests/test_sync_pdk_contract.sh` 的 **17** 与正则枚举 |
| CLI flag 表 = **14 项** | `examples/pdk_chat_demo/cli_args_parser.cpp` | 加 flag ⇒ `test_cli_args_parser` 的 `table.size() == 14` + 解析用例 |
| `--mode` 合法值 = **4 个** | 同上 | 加值 ⇒ `is_known_mode` + 错误文案 + 测试样本 |
| 扩展事件目录 = **15 主题** | `include/agenticdsl/contract/iextension_registry.h` | 加已接线主题 ⇒ 目录条目 + `test_extension_registry` 的目录断言 |
| 提案状态索引 | `.rddf/improvement-suggestions.md` | 改 `## Status` 行后跑 `python3 tools/gen-improvement-index.py` |

---

## 七、权威分层

| 层 | 权威文件 | 回答什么 |
|----|----------|----------|
| 判据层 | ADR `## 状态` + `§五 Verification` | 决策的验收判据兑现了没有 |
| **现状态 + 条目映射** | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.x / §三 | Pi 哪条没到位；**当前覆盖率与 O1 的唯一权威** |
| 排期层 | `.rddf/improvements/<name>.md` 的 `## Status` + `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` | 什么时候做、还剩什么 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md`（**冻结快照**，勿改单条） | 口径定义 |
| 审稿留痕 | `.rddf/reviews/*.md` | 过程日志（不进 ADR 正文） |

---

## 八、建议的第一步

1. **复核基线**：跑 §二 的命令（core 310/310 + examples 44/44 + active 0 + 99 份提案）。
2. **问用户三件事**：
   ① 11 个未推 commit 是否 push；
   ② **#67 口径**（记 ✅ ⇒ O1 53 出口达成 / 记 🟡 ⇒ 差 1，需另找 ✅ 或调阈值）；
   ③ 是否授权切 **architect** 处理 §四② 的三项。
3. 裁决后：更新 as-built §三 + roadmap §十 + improvement Status ⇒ 写 Phase 3 收口记录 ⇒ 进 Phase 4。
4. **遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义 / 出口门禁阈值 / roadmap Phase 范围 /
   动 `~/.config/opencode/**` / 真实 LLM 验收连续失败 3 轮 / 发现「文档说 ✅ 但代码或测试里没有」的漂移。

---

## 追加（同日第三轮之后 —— 出口裁定 + architect 三项已全部处置）

> **追加时间**：2026-12-03（同日）｜ **追加人**：builder（architect 段落后切回）

### ① #67 裁定（作者）：记 🟡 ⇒ **Phase 3 出口 O1 门未达成，差 1**

作者 2026-12-03 裁决：**#67 记 🟡**（只认命令面 **22/33** 实做，**11 条显式 N/A 不计覆盖**）。

| 判据 | 阈值 | 实际 | 结论 |
|------|------|------|------|
| 加权覆盖率 | ≥ 75% | **77.1%**（54.0/70） | ✅ 达成 |
| O1（✅ 累计） | ≥ 53 | **52** | ❌ **差 1** |

⇒ 后续两条路（**待作者排期，本轮未开工**）：① 从 Phase 4 取 1 条转 ✅（现实候选 **#47 / #48**
虚拟模型路由，**属范围扩展**）；② 调整出口阈值 ⇒ 改 roadmap 出口门禁 ⇒ **需 architect**。
已同步：as-built §三（裁决段）、roadmap §五（裁决结果）、improvement `coding-agent-interfaces` 的 Status。

### ② architect 三项已处置（commit `ad8fe58`）

| 项 | 产物 |
|----|------|
| **objective §6.2 P2 门禁** | 增加「**且 插件能阻断一次危险工具调用**」⇒ **两条通路均须有 E2E 证据**（hook Deny + 扩展门控） |
| **ADR-0091 §二.7.2 并发条款** | 新增 **H1–H7**（可重入 / 查找只读 / 卸载前置 / 共享状态自负责 / warnings per-call / 扩展 handler 同理 / 顺序非契约）⇒ 关闭状态行登记的「hook 并发契约无 ADR 归属」边界 |
| **两处文档漂移** | as-built §六.3 第 3 条（chat 主路径自 **#34** 起走 Coordinator；剩余差异 = 事件/审计族未统一）+ `docs/specs/extension-events.md` §八（并发契约已有 ADR 归属） |

**审稿链**：oracle（判定 **APPROVE**）→ critic（arch 档：**APPROVE_WITH_CONDITIONS｜mergeable: yes｜
BLOCKER 0**）⇒ 全部 SHOULD_FIX / NITS 处置；留痕 `.rddf/reviews/adr-0091-hook-concurrency-amendment.md`
（含 4 条高影响必改 + 4 条 SHOULD_FIX + 3 条 NITS 的逐条处置记录）。

**治理副作用**：新建项目级 `.rddf/config/arch-docs.json`（`arch_paths = [docs/adr, docs/architecture,
docs/specs]`）⇒ architect 写集新增 `docs/specs/**`；**故意不含** `docs/research`（冻结快照）。
决策记录：`.rddf/state/decisions/2026-12-03-arch-docs-json-scope.md`（含回滚方式 = 删配置即回落 fallback）。

### ③ oracle/critic 的 5 条 follow-up 已全部落地（本轮 builder 批次）

① roadmap §五 Phase 3 出口判据同步（**「objective §六.1」落空引用已修** ⇒ 权威判据 = objective §6.2 P2；
roadmap 只做指向 + 口径细化，**不再自持一套**）② `include/agenticdsl/tools/tool_call_executor.h:17`
过期注释（「契约归属待定」⇒ 指向 ADR-0091 §二.7.2 H1–H7）③ `coding-agent-extension-surface.md` 的
并发契约 checkbox（已由 H1–H7 兑现 ⇒ 勾掉并写明三项答案）④ `.rddf/state/decisions/` 的 arch 面扩面
决策记录 ⑤ `docs/research/2026-11-27-pi-capability-baseline.md` 文件头加**逐行过期指针**（**不改行**；
点名 #36「chat 主路径绕过 coordinator」已过期 + 现况以 as-built 为准）。

### ④ 本轮之后仍然开放（**下一会话起点**）

| 项 | 归属 | 备注 |
|----|------|------|
| **Phase 3 出口的 O1 差 1** | 作者排期 | 两条路见 §①；**选 ②（调阈值）需 architect** |
| Phase 4 开工前置 | architect | 「D4（安全默认：Agent 模式 + 危险工具审批）签批后才开工 4.3」 |
| ADR-0091 是否翻牌 | 作者 | 剩余边界只剩「工具级 USD 预算未覆盖」；本轮已把并发边界关闭 |
| TSan 实证（并行批次下 hook/handler 真实并发） | builder | critic 标为「推断、未验证」；静态链路已核实 |
| `test_pdk_chat_session_extension_events.cpp` 的「回填**内容**」断言 | builder | 现仅断言回填计数（oracle 建议） |

---

## 追加（同日第四轮 —— gap 重新调研 ⇒ **出口结论翻转**）

> **追加时间**：2026-12-03（同日）｜ **追加人**：builder｜ **触发**：作者要求「重新调研审查和 pi agent 的 gap，
> 并检查前面分析的差距文档是否需要修订」

### ⚠️ 本文件前面写的「O1 = 52 / 出口未达成、差 1 条」**已被复审推翻**

gap 重新调研（`docs/research/2026-12-03-pi-gap-reaudit.md`）逐条核对 70 条，发现**两处记账偏差**
（**已落地却没记进 ✅**，不是新增实现）：

| 条目 | 旧 | 新 | 证据 |
|------|----|----|------|
| **#31** 压缩不删除原始 entry | ⚠ | **✅** | 重写式 `SessionManager::compact()` **退役抛错**（`session_manager.cpp:665-678`）⇒ 压缩改为**追加** `compaction` entry + 投影 ⇒ **原始 entry 永不改写**（ADR-0079 v1.3 D15 / INV-1）；守卫 `test_session_manager_preconditions.cpp:135` |
| **#50** 路由状态持久化 | ❌ | **🟡** | `model_change` entry 已把 provider+model 持久化进会话分支（`session_manager.cpp:733-739` + 生产写入方 `chat_session.cpp:1922-1931`）⇒ 「选择随分支保存」已落地（与 #17 同源）；缺「虚拟模型 + reason + state」层 |

⇒ **现状 = 53 ✅ / 5 🟡 / 10 ❌ / 2 ⚠ = 55.5/70 = 79.3%，O1 = 53**
⇒ **Phase 3 出口两个门禁同时达成**（加权 79.3% ≥ 75%；O1 53 ≥ 53）⇒ **与 #67 的口径无关**
（#67 仍按作者裁定记 🟡，**不变**）。

⚠️ **Pi 侧快照未变**（HEAD `e4f642449`，2026-11-27；docs 仍 42 篇）⇒ 70 条机制清单本身无过期，
本次复审只动 HF 侧现状。

### 差距文档修订（已落盘）

- **as-built**：§二.4 批次补 #31 · §三 复审行 + 出口结论 · **§三.2 新增 70 行逐条矩阵**（唯一逐条权威，
  机检通过：70 行 / 无重无漏 / 计数与复算一致）· **§四.1 新增 17 条未达成条目与归属** · §六.2「16 头」→ **17 头**。
- **baseline**：§三.1 加 dated 注（可计上限 64→**65**）· §二 #31/#50/#63 行加复审指针（**状态列保持冻结**）·
  §四 现状补充表 **9 行里 6 行标过期**并给新证据。
- **`docs/security.md:22`**：删掉「`SkillInterpreter` 没有 seccomp」这个**事实错误**（实际有 syscall 级
  seccomp BPF 白名单 + 默认 KILL；无 namespace/cgroup ⇒ 仍非沙箱）。
- **roadmap**：§一 可计上限 + **「唯一数据源」自相矛盾**消解 · §五 出口表 + 裁决段 · §十 Phase 3 行 ⇒ **出口达成**。
- **improvements**：`coding-agent-model-metadata`（#47/#48/#50 部分达成）· `coding-agent-session-ux-trust`
  （#63 部分达成 + seccomp 订正指引）。

### 下一会话起点（已更新）

1. **待作者确认**：「Phase 3 出口达成」是**结论级**变化（依赖复审记账修正，不是新增能力）⇒
   确认后再按 Phase 4 前置（「D4 安全默认签批后才开 4.3」）推进。
2. **Phase 4 工作面 12 条**已进 as-built §四.1（归属 = roadmap §9.1）。
3. **#63 补第二/三句声明**后复评（`coding-agent-session-ux-trust`）。
4. **#26 / #49 / #59 的「不采用」显式化**待作者拍板（会改可计上限 ⇒ 不自行改）。
5. 未做：52 个 ✅ 条目的**全面重验**（本轮只做落地记录机检 + 16 条抽样取证）。

