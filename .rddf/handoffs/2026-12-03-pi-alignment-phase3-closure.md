# 新会话交接提示词：Pi 对齐 **Phase 3 收口（3.2b 余 4 项 → #57 残余 → architect → 出口裁决）**

> **交接日期**：2026-12-03（第二轮）｜ **来源会话**：builder
> **本文件取代** `2026-12-03-pi-alignment-phase3-completion.md`（上一轮交接）。
> 上一轮交接里**三处事实已过期**（见 §二「交接文档的过期点」），**先跑 §二 的复核命令再动手**。

---

## 一、任务

**目标**：把 Pi 对齐 **Phase 3 收口** —— 做完 3.2b 余下的 **4 个 baseline item**
（#52 / #53 / #54 / #55）+ **3.2c 残余**（#57 的另一半），拿到 Phase 3 出口判据的
**达成证据**（或明确的「差哪一条 + 为什么」的裁决材料）。

**Phase 3 出口门**（roadmap §五「Phase 3 出口」/ §十 进度表）：
**加权覆盖率 ≥ 75%** 且 **O1（✅ 累计）≥ 53**。

**当前（2026-12-03，本轮收口后）**：**72.1%（47 ✅ / 7 🟡 / 13 ❌ / 3 ⚠）/ O1 = 47**
（口径权威 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三）。

⚠️ **算式（已逐条复算过，别自己估）**：

| 情形 | 加权 | 覆盖率 | O1 | 出口 |
|------|------|--------|-----|------|
| 当前（3.2a + 3.2b 的 #58/#56 后） | 50.5 | 72.1% | 47 | ❌ |
| 3.2b 余 4 项（#52/#53/#54/#55）+ #57 全 ✅ ⇒ **O1 52** | 54.0 | 77.1% | **52** | ❌（O1 差 1） |
| 再加 **#67 记 ✅** ⇒ **O1 53** | 54.5 | **77.9%** | **53** | ✅ **达成** |

⇒ **加权阈值两条路都过**；**唯一卡点 = O1**：要么 **#67 记 ✅**（裁决，用户已答「留到收口时定」），
要么另找一条 ✅（唯一现实候选 = Phase 4 的 **#47 / #48** 虚拟模型路由，**属范围扩展** ⇒ 需用户拍板）。

---

## 二、当前真实状态（每条可复核，**先跑这些命令再动手**）

```bash
cd /workspace/main/HydraForge
git log --oneline -8                       # 本轮 5 个 commit（见 §三）
git status --short                         # 只应有 ?? .rddf/state/ledger.jsonl（**不要提交**）
cmake --build build-test -j4               # 0 error
ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200   # 305/305
ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm                 # 44/44
ls -d openspec/changes/*/ | grep -v archive | wc -l                                          # 0
python3 tools/adr_lint.py && python3 tools/docs_drift_audit.py && python3 tools/gen-improvement-index.py --check
```

- **门禁基线**：core **305/305** · examples **44/44** · `adr_lint` ✓ ·
  `docs_drift_audit` **0 DRIFT / 0 WARNING** · `gen-improvement-index --check` ✓（99 份）
- **未推**：**本轮 5 个 commit 尚未 push**（`git log origin/main..HEAD` 可见）⇒ **push 必须等用户确认**。
- **TSan 树**：`build-tsan` 已配置（含 examples）；本轮用它验了缺陷 B。

### ⚠️ 交接文档的**过期点**（上一轮交接里写错的，别照抄）

| 上一轮交接的写法 | 实际（已核实） |
|------------------|----------------|
| 「本地领先 origin/main **7 个 commit**，开工前先问是否 push」 | **那 7 个早已 push**（reflog: `update by push`）。上一轮交接**自己**被 commit 进 `dcda2e9` ⇒ 「未提交」的 verifier 报告 + 交接文件**也已在仓库里** |
| 「3.2 全链做完 ⇒ **6 个 ✅ ⇒ O1 = 51**；#67 决定 51 还是 52」 | **off-by-one**：3.2b 的 6 条 + #57 共 **7 条** ⇒ O1 **52**（roadmap §五一直是对的，交接文档算错） |
| 「现状 **69.3%（45/7/15/3）/ O1 45**」 | **已被本轮订正**（见 §三 的 `f542ba7`）：as-built §三 的 🟡/❌ 拆分自 2.2 行起差一对（**#18 被重复计入**）⇒ 真实值按逐条复算 |

---

## 三、本轮已完成（**不要重做**）

| commit | 内容 | 守卫视标 |
|---|---|---|
| `9f17459` | **验收债收口**：GAP-1（RPC「后台路径异常不逃逸」的**回归守卫**，用**真实产品路径**制造异常：SessionManager 未 open ⇒ `flush_append` 抛「no session opened」）+ GAP-2（frontmatter ⇒ capability ⇒ **子进程拒绝**的端到端守卫）+ `test_skill_frontmatter.cpp` 头注释订正 | `test_pdk_chat_demo_rpc_error_containment` 2 例/10 断言；`test_skill_interpreter` 用例 **7.4b**（4 断言）。**翻转验证**：删白名单检查 ⇒ 7.4b 红；删 worker try/catch ⇒ SIGABRT 红 |
| `491107a` | **缺陷 B**（链接层**双析构** ⇒ 插件卸载路径 heap-use-after-free）：`g_cancellation_registry` 由 `std::shared_ptr` 改为**非拥有观察指针** ⇒ **平凡可析构** ⇒ 不注册静态析构器 ⇒ 该类双析构**结构上不可能**；所有权回宿主，**插件侧零改动** | 编译期 `static_assert(std::is_trivially_destructible_v<...>)`（改回智能指针 ⇒ 编译失败）+ TSan 端到端：**K=20 次 0 告警 / 0 异常退出**（修复前每次 1 条 UAF） |
| `f542ba7` | **算术订正**：as-built §三 的 🟡/❌ 拆分与加权（根因：**#18 在 2.2 行被重复计入** + 2.1 尾巴行把 #11/#16 当成 🟡）+ roadmap §五场景表 + §十进度表 + 附**可审计的现状清单** | 纯文档（逐条复算，脚本可重跑） |
| `3772012` | **#58**（prompt 模板占位符规范）：公共**单一实现** `include/agenticdsl/pdk/prompt_template.h`（**header-only**）—— `$N`（**多位**）/ `$@` / `${N}` / `${N:-default}` / `$$` + **shell 风格引号切分**；未知 `$x` 与未闭合 `${` **原样保留**；**历史语义不变**（`$ARGUMENTS` = 原始串、仅首个替换；无占位符 ⇒ 参数追加） | `test_prompt_template` 10 例/43 断言 + **既有** core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp` 独立锁定零回归 |
| `35785ea` | **#56**（资源发现目录可扩展）：公共约定 `include/agenticdsl/pdk/resource_roots.h`（**header-only**）—— `ResourceKind`（**开放枚举**）/ `ResourceRoot` / `parse_resource_roots` / `resource_roots_from_env`（环境变量 `HYDRAFORGE_RESOURCE_DIRS`，**单一真源**）；追加目录扫在默认目录**之后** ⇒ 同名时追加目录胜；宿主（demo）注入 ⇒ **用户只 export 环境变量即可，不改代码** | `test_resource_roots` 6 例/24 断言 + **真实进程 e2e**：`HYDRAFORGE_RESOURCE_DIRS=prompts=… ./pdk_chat_demo --mock --mode rpc` ⇒ `/rev src/a.cpp alice` ⇒「审查目标: src/a.cpp / 作者: alice」 |

**已归档的 change**（5 文件完整，`openspec validate --archived --strict` 全 ✓）：
`2026-12-03-pi-alignment-guard-gaps` · `2026-12-03-fix-cancellation-registry-double-destruction` ·
`2026-12-03-prompt-template-placeholder-spec` · `2026-12-03-resource-discovery-extensible-roots`。

**本轮新增的两条架构口径**（as-built §二.15–§二.18）：
① **PDK 公开头 ≠ contract 集**：新增面向扩展作者的纯函数头放 `include/agenticdsl/pdk/`
（不动 `PDK_CONTRACT_DEPS` 16 头 ⇒ 不触发 sync-pdk 的连锁）；② **环境变量由宿主读**、
库保持确定性（输入决定输出）⇒ 库函数不隐式 `getenv`。

---

## 四、剩余工作（**Phase 3 全部剩余**）

### ① 3.2b 余 4 项 ｜ D3-A 余下（每个 item 一个 change ⇒ 可独立归档、独立计 O1）

| item | Pi 机制 | 本仓现状（现状清单见 as-built §三） | 落点提示 |
|------|---------|---------------------------|----------|
| **#52** | 进程内扩展模型（注册 tool/command/provider/UI） | 🟡 `.so` 插件 + `DECLARE_TOOL`/`DECLARE_COMMAND`；**无统一 API 对象** | 统一注册对象；归属按 **ADR-0069 §8.1**（registry 由**宿主注入**、loader 只 dlsym 转发）。⚠️ **agent 面签名归 ADR-0053 §决策 3**，别在 ADR-0069 或代码里另定 |
| **#53** | 完整生命周期事件面（~35 主题） | 🟡 `IInteractionBus` 有主题，缺 session/model/tool_call **门控型**事件 | 事件目录 + 门控语义（可取消/可改写）；AC：`.so` 插件可订阅 5 类事件 + **`transform_context` 能剔除指定消息** |
| **#54** | handler 组合语义（通知/变更/链式/门控/覆盖） | ❌ 无语义文档 | 语义文档 + **错误策略（门控类 fail-closed）**；AC：插件抛异常时通知类不中断 agent、门控类拒绝执行 |
| **#55** | 扩展可持久化自定义状态 | ❌ 无 | append entry + 恢复读（entry 形状层已由 ADR-0079 v1.3 D18 ship ⇒ 只补「扩展写 + 恢复读」）；AC：自定义状态重启后读回 |

**建议顺序**：#53 与 #54 共享「事件派发机制」⇒ **先做 #53（机制）+ #54（语义文档 + 失败策略）**，
再 #55（落在这套机制上），最后 #52（统一注册对象，需要前四项的接口面）。
⚠️ **ABI 纪律**：新增扩展面符号的 canonical 声明 MUST 落 **contract 头**
（ADR-0069 §8.3）⇒ 新增 contract 头 ⇒ **必须同步** `scripts/sync-pdk.sh` 的
`PDK_CONTRACT_DEPS`（**16** → 17）+ `tests/test_sync_pdk_contract.sh` 的期望值 + 正则枚举。

### ② 3.2c 残余 ｜ #57 的另一半（≈0.5 人日）

`allowed-tools` ⇒「**未列工具对模型不可见**」（= harness 侧 per-turn 工具暴露度对接 1.4 暴露度策略）。
本轮 3.2c 只落了**执行期**白名单 ⇒ **#57 仍记 🟡**。
落点提示：`HarnessConfig` / 工具声明集（`tool_declarations.h`）在**该技能被调用时**的 per-call 暴露度。

### ③ architect 待办（**超 builder 权限** ⇒ 需切 architect；遇上了先做别的）

1. **objective §6.2 的 P2 门禁**：把「插件能阻断一次危险工具调用」升为**正式门禁**
   （此前标注的「objective §六.1」引用**已核实落空**；roadmap 已改为自己持有该判据）。
   ⚠️ **用户已裁决：要升为正式门禁** ⇒ 需要 architect 改 `docs/architecture/2026-11-27-coding-agent-objective.md` §6.2
   （+ 作者批准 + 24h cooling-off + oracle→critic 双审）。
2. **ADR-0091 §二.7.2 补 hook 并发条款**：3.2a 后 hook 真执行、V5 后 hook 在 worker 线程并发跑插件代码，
   但 §二.7.2 的并发封口清单**只字未提 hook**、ADR-0069 §4 只说「同步钩子 only」
   ⇒ 「并行批次下 hook 的并发契约」**无 ADR 归属**（已登记在 extension-surface）。
3. **两处文档漂移**：
   - `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §六.3 仍写「chat 主路径走执行回路、
     校验与审计尚未统一」⇒ 与 §二 #34 行 / ADR-0091 V2 / 代码（`coordinator_backend.cpp` + `main.cpp` 注入）矛盾；
   - `docs/research/2026-11-27-pi-capability-baseline.md` #36 行仍写「chat 主路径绕过 coordinator」
     ⇒ 属 **2026-11-27 冻结快照**（不改单条），建议加一行指针指向 ADR-0069 修订记录。

### ④ 出口收口（**每个 item 做完都要做**）

as-built §二.x 记录 + §三 覆盖率复算（**照 §一 算式**）+ ADR 判据勾选（事实登记可做，
**决策条款不可自改**）+ improvement Status + `gen-improvement-index.py` + 5 守卫 +
commit（带 `[Reverse Indicator]`）+ 归档（`git add -f`）+ `docs/active-status.md` 登记。

### ⑤ 出口裁决（**收口时必须问用户**）

- **#67** 是否记 ✅（用户已答「**留到收口时定**」）⇒ 决定 O1 = 52 还是 53。
  事实：命令面 **22/33** + **11 条显式 N/A**（逐条理由见
  `docs/research/2026-12-03-pi-rpc-command-inventory.md` §二；理由都是「本仓**无对应数据模型 /
  机制 / 落点**」，不是「没时间」）。
- 若选 (b)（记 🟡）⇒ 出口 O1 差 1 ⇒ 需**另找一条 ✅**（候选：Phase 4 的 #47/#48，**范围扩展**）
  或**调阈值**（改 roadmap 出口门禁 ⇒ 也需用户/architect 拍板）。

---

## 五、本轮踩过的坑（**照抄结论，别重新踩**）

1. 🔴 **交接文档本身会过期**：上一轮交接说「7 个 commit 未推 + 2 个文件未提交」⇒ 实际**早已 push**、
   文件**已在仓库里**（它自己被 commit 进去了）。⇒ **第一步永远是自己跑复核命令**。
2. 🔴 **覆盖率表会静默漂移**：as-built §三 自 2.2 行起 🟡/❌ 拆分差一对（**#18 被重复计入**），
   加权系统性低 0.5。⇒ 逐条复算（baseline 70 条 + §二 落地记录），并把**现状清单**写进文档。
3. 🔴 **`.so` 的静态析构器会作用到**宿主对象**：`pdk_chat_session` 是 STATIC 库 ⇒ 同一份
   `cancellation_globals.o` 进 exe 与 `.so`；宿主 `-Wl,--export-dynamic` ⇒ **符号插入**把 .so 的
   引用绑到宿主对象 ⇒ dlclose 与宿主 atexit 各析构一次 ⇒ UAF。
   ⇒ 修法是**让全局平凡可析构**（裸指针），不是改析构顺序。
4. 🔴 **PDK 插件的 TSan 复现必须在**构建目录**跑**：`examples/pdk_chat_demo/config.json` 里
   `@CMAKE_BINARY_DIR@` 只有 `configure_file` 到**构建目录**后才替换 ⇒ 在源码目录跑 ⇒ 插件加载不到 ⇒
   **复现不出来**（看起来像「已修」）。
5. ⚠️ **模板占位符的多位语义**：`$12` = 第 **12** 个参数（规范已写死）；要 `$1` 后跟数字用 `${1}2`。
6. ⚠️ **未知占位符不吞掉**：未知 `$x` 与未闭合 `${` **原样保留** ⇒ 模板作者能看出写错什么。
7. ⚠️ **新增 PDK 公开头 ≠ 新增 contract 头**：前者不动 `PDK_CONTRACT_DEPS`（16 头）⇒ 不触发
   sync-pdk 的连锁；后者要改脚本 + `tests/test_sync_pdk_contract.sh` 的期望值。
8. ⚠️ **examples 树新增测试要注册两处**：`examples/pdk_chat_demo/tests/CMakeLists.txt` 是显式
   `add_executable` + `add_test`；且该树**不在** root ctest 作用域 ⇒ 两棵树都要跑。
9. ⚠️ **`git commit` 必须单独成一条命令**（commit-gate 拒绝含 `;`/`&&` 的拼接）⇒ `git add` 与
   `git commit` 分两次调用。

---

## 六、硬约束（违反会卡在门禁上）

### 构建与测试
- `cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON`
  ⇒ `cmake --build build-test -j4`。
- 门禁：`ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
  **+ examples 树**（新 examples 测试后两棵树都跑）。
- **新增测试文件后必须重跑 `cmake -S . -B build-test`**（`tests/CMakeLists.txt` 用 `file(GLOB)`；
  examples 树是显式注册）。
- **TSan 树**：`cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DAGENTICDSL_ENABLE_TSAN=ON
  -DAGENTICDSL_BUILD_TESTS=ON -DAGENTICDSL_BUILD_EXAMPLES=ON` ⇒ ⚠️ `AGENTICDSL_BUILD_EXAMPLES`
  **默认 OFF** ⇒ 不显式开就没有 examples 测试目标（踩过：binary 不存在 + grep 空输出 ⇒ 误判「0 告警 = 通过」）。
- **并发改动必须另跑 TSan**（含 hook 的并行批次）。

### commit 规范
- 每个 commit 带 `[Reverse Indicator]` 5 字段：`+ new_up` / `- old_down`（drop_ratio）/ `failure_traces` /
  `ablation` / `context_ids`。
- 🔴 `git commit` **单独成一条命令**：`git add <paths>` 一次调用 → `git commit -F <msg 文件>` **另一次**。
- **`git push` 必须等用户确认**，确认一次只覆盖一次。**本轮 5 个 commit 尚未 push**。
- 每个 commit 都要能独立构建：暂存前先 `git status`。

### ADR / OpenSpec / 角色
- 改 ADR 决策条款 / on-disk 语义 ⇒ 切 **architect** + 作者批准 + 24h cooling-off + oracle→critic 双审。
  **判据勾选（`- [ ]`→`- [x]`）+ 写证据 = 事实登记，builder 可做。**
- 改 ADR 后跑 `python3 tools/adr_relationships.py` 重生成 `docs/adr-management/relationships.md`。
- 每批建 `openspec/changes/<date>-<name>/`（5 文件），`openspec validate <name> --strict` **实跑**
  （本仓两次栽在「声称 valid 但没跑」）；完成后移入 `archive/` ⇒ ⚠️ **archive 在 `.gitignore` 内
  ⇒ `git add -f`**，并在 `docs/active-status.md` 登记。
  ⚠️ 归档校验要求 **tasks 全勾** ⇒ 「遗留」写成**非 checkbox 的说明段**，否则归档校验红。
- 本仓**没有** `.rddf/commit-gate.json` ⇒ commit 不被验证门拦 ⇒ **「已验证」不是门禁保证的**。

### 本仓的硬编码清单（改一处必同步另一处）
| 事实 | 位置 | 同步要求 |
|------|------|----------|
| contract 头清单 = **16 头** | `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` | 新增 contract 头 ⇒ 数组 + `tests/test_sync_pdk_contract.sh` 的 **16** 与正则枚举 |
| CLI flag 表 = **14 项** | `examples/pdk_chat_demo/cli_args_parser.cpp` | 加 flag ⇒ `tests/test_cli_args_parser.cpp` 的 `table.size() == 14` + 解析用例（**加 `--mode` 的新取值不算加 flag**） |
| `--mode` 合法值 = **4 个** | `cli_args_parser.cpp` | 加值 ⇒ `is_known_mode` + 错误文案 + `test_cli_args_parser` 的「未知值」样本 |
| 提案状态索引 | `.rddf/improvement-suggestions.md` | 改任何 `## Status` 行后跑 `python3 tools/gen-improvement-index.py`，否则 `--check` 红 |
| 审计工具豁免集 | `tools/docs_drift_audit.py` 的 `NON_IMPLEMENTED_SYMBOLS` | 引用 `pdk/` 内类型名进 ADR 时可能需**逐符号 + 书面理由 + 退出条件**的豁免 |

---

## 七、权威分层（别在三处重复登记同一个缺口）

| 层 | 权威文件 | 回答什么 |
|----|----------|----------|
| 判据层 | ADR `## 状态` + `§五 Verification` / `§决策 7 条件` 勾选 | 决策的验收判据兑现了没有 |
| **现状态 + 条目映射** | `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §二.x / §三 覆盖率 / §四 缺口 / §六 风险 | Pi 哪条机制没到位、归谁；**当前覆盖率与 O1 的唯一权威** |
| 排期层 | `.rddf/improvements/<name>.md` 的 `## Status` + `.rddf/roadmap/2026-11-27-pi-alignment-roadmap.md` §五/§七/§十 | 什么时候做、还剩什么、顺序 |
| 数据源 | `docs/research/2026-11-27-pi-capability-baseline.md`（**2026-11-27 冻结快照**，勿改单条） | 口径定义 |
| 审稿留痕 | `.rddf/reviews/*.md` | 过程日志（不进 ADR 正文） |

---

## 八、建议的第一步

1. **复核基线**：跑 §二 的命令，确认 core **305/305** + examples **44/44** + active 0 + 99 份提案；
   对不上先查环境，**不要先改代码**。
2. **问用户两件事**：① 本轮 5 个 commit 是否 push；② 剩余工作的范围确认
   （3.2b 余 4 项是否本会话继续 / 拆到下一会话）。
3. **开 3.2b #53**（事件目录 + 门控事件 + `transform_context`）—— 它是 #54 / #55 / #52 的机制底座。
   动手前先读：`src/common/contract/iinteraction_bus.h`（主题清单）+ ADR-0091 §二.7 +
   ADR-0069 §8.1（归属规则）+ as-built §二.9（3.2a 的 hook 通路现状）。
4. **每项收尾固定动作**：门禁（core + examples）→（并发时）TSan → OpenSpec 5 文件 +
   `--strict` 实跑 → 归档（`git add -f`）+ `docs/active-status.md` → as-built §二.x/§三 →
   improvement Status → `gen-improvement-index.py` → commit（带 `[Reverse Indicator]`）→
   用户确认后 push。
5. **收口时**（4 项 + #57 全做完）：复算覆盖率 → 问用户 **#67 口径** → 排 **architect** 三项 →
   更新 roadmap §十进度表（Phase 3 行）→ 写本轮的下一份交接。

**遇到以下情况先停下来问**：改 ADR 决策条款 / on-disk 语义 / 改出口门禁阈值 /
改 roadmap 的 Phase 范围 / 动 `~/.config/opencode/**`（治理面）/ 真实 LLM 验收连续失败 3 轮 /
发现「文档说 ✅ 但代码或测试里没有」的漂移（**先取证再动手** —— 本轮三次靠这个抓到东西：
`#18` 双重计数、`$12` 语义误判、`.so` 静态析构插桩）。
