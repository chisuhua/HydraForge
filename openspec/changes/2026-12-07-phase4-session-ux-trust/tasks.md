# 任务 — Phase 4.3：会话 UX 与信任/权限

> **TDD 5 步**：① 写失败用例（RED）② 最小实现（GREEN）③ 回归 ④ 守卫补齐（含**负向对照**）⑤ commit。
> 判据：一个 commit 只做一件事且能独立通过门禁。

## ⓪ 开工口径（落盘即执行，不逐批重新推断）

**目标**：让「外部来源的可执行内容」不再默认进入进程与模型上下文；并让审批在交互/非交互
两种环境下都有**确定**行为。

**三条硬约束（写错直接测试红或行为破坏）**：

1. **`AGENTS.md` 族 MUST NOT 被信任门控挡住**（`docs/security.md` §二 已把这条写成既定事实）。
   本 change 只挡 `<root>/.hydraforge/{skills,prompts}` 与 `./plugins/*.so`。
2. **信任决策 MUST NOT 从项目内文件读取**（那是被审对象自带通行证）。落点只能是
   用户级 `~/.hydraforge/trust.json` + CLI。
3. **`#64` 凭证扫描不可回退**：三条落点的"落盘内容逐字节不变"判据必须仍绿。

**门禁基线（2026-12-07 实测，本 change 的对照组）**：
根 run `-LE must_realllm -E test_skill_interpreter` = **330/330**；examples = **48/48**；
`adr_lint` ✓；`docs_drift_audit` **0 DRIFT 0 WARNING**；`gen-improvement-index --check` ✓（101 份）；
`test_sync_pdk_contract.sh` 0 错误 / 17 头。

⚠️ **本仓环境坑**（会产出假结论，逐条按判据规避）：
- `file(GLOB)` 不增量 ⇒ 新增 `tests/test_*.cpp` 后**必须重新 configure**；
- 出任何 sanitizer 结论前先 `nm <binary> | grep -c __tsan|__asan` 确认 > 0；
- ASan 必须 `-DCMAKE_CXX_FLAGS=-fsanitize=address`（本仓**没有** `AGENTICDSL_ENABLE_ASAN`）；
- `git add` 与 `git commit` 必须**分两次调用**（commit-gate 拒绝拼接）。

---

## Phase 0：影响面摸底（**不写代码**）

- [x] **T0.1** 跑 design D7 的三条命令（**2026-12-07 实测，原样记录**）

  ```
  ① grep -rn "\.hydraforge/\(skills\|prompts\)" tests/ examples/ --include=*.cpp --include=*.h
     ⇒ 4 处命中：
       tests/test_pdk_chat_session_skill_scope.cpp:316,320
       examples/pdk_chat_demo/main.cpp:986                     （仅注释）
       examples/pdk_chat_demo/tests/test_resource_roots.cpp:179 （仅注释）

  ② grep -rn '\./plugins/' tests/ examples/ src/ --include=*.cpp --include=*.h
     ⇒ 3 处命中，全部在 src/modules/plugin/plugin_loader.cpp（:227 注释 / :228 / :313）
       ⚠️ tests/ 与 examples/ **零命中** ⇒ 没有测试依赖 `./plugins/` 自动加载

  ③ ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 300
     首跑：99% tests passed, **1 tests failed out of 330**
     复跑：100% tests passed, 0 tests failed out of 330
  ```

  ⚠️ **首跑那 1 个失败 = `test_chat_session_cancellation`**（`build-test/Testing/Temporary/LastTestsFailed.log:35`）。
  **单跑 5/5 全绿**（rc=0 ×5），当时 `load average 4.75`。
  ⇒ 与本 change **无关**；它就是交接文档 §三.3 点名过的**未记录 flake**
  （`test_chat_session_cancellation.cpp:41,98` 的 `elapsed < 100ms` 硬上界，高负载下抖动）。
  ⚠️ **按规矩不写进长期 `-E` 列表**（AGENTS.md 未记录它为 flake）；后续门禁若再红 ⇒ 单跑确认，
  并记「本会话观测」。

- [x] **T0.2** 依赖项目级资源自动加载的清单（**逐处归类**）

  | # | 位置 | 走哪条路径 | 按 D2 的 `.git` 锚点会怎样 | 归类 |
  |---|---|---|---|---|
  | 1 | `tests/test_pdk_chat_session_skill_scope.cpp:316,320` | 直接 `discover_skills()` + `ChatSession` | work 目录**无 `.git`** ⇒ 宿主传 untrusted 则**红** | ⚠️ 会受影响 |
  | 2 | `tests/test_pdk_chat_session_request_assembly.cpp:425,426` | 直接 `discover_skills()` | 无 `.git`（该文件虽有 11 处 `.git`，但**不在**这几行附近） | ⚠️ 会受影响 |
  | 3 | 同上 `:452,453`（同名去重：用户级 vs 项目级） | 直接 `discover_skills()` | 同上 | ⚠️ 会受影响 |
  | 4 | 同上 `:468` | `assemble_chat_system_prompt` | 同上 | ⚠️ 会受影响 |
  | 5 | 同上 `:492,494,498`（项目级 prompts） | `discover_prompt_templates` | 同上 | ⚠️ 会受影响 |
  | 6 | `examples/.../test_resource_roots.cpp:148,152,181,184` | 直接 `discover_*` | 无 `.git` | ⚠️ 会受影响 |
  | 7 | `test_pdk_chat_session_request_assembly.cpp:129,143,157,174,202,225,245,270,309` 的 `.git` 创建 | 上下文文件发现 | **不受**（`AGENTS.md` 例外，design D3） | ✅ 不受影响 |
  | 8 | `test_mcp_config.cpp:219` / `test_tool_exposure_policy.cpp:167` / `test_genome_registry.cpp:463` | 只断言路径字符串 | 不涉发现层 | ✅ 不受影响 |

  **结论（对实施的关键约束）**：
  - 受影响 = **2 个 core 测试**（`skill_scope` / `request_assembly`）+ **1 个 examples 测试**（`resource_roots`）。
  - 它们**都不建 `.git`** ⇒ 按 D2「找不到 `.git` ⇒ untrusted」，宿主侧默认改不信任后这些用例**会红**。
    ⇒ **T1/T2 必须同时**给它们补 `.git` 锚点（或显式传 trusted）；
    **不能**为了让门控生效就把断言改成"跳过" —— 那等于删掉真实验收面。
  - **`./plugins/` 零测试依赖** ⇒ 插件侧接线（T2.3）风险很低。


## Phase 1：信任判定核心（RED → GREEN）

- [x] **T1.1** 写 `tests/test_project_trust.cpp`（RED ⇒ 实测编译失败：头文件不存在）。
      4 个 TEST_CASE / **29 断言**：
      - ① `find_project_root` 用 `.git` **最近**祖先；无 `.git` ⇒ `nullopt`；
        **嵌套仓库取最近的那个**；work_dir 不存在 ⇒ `nullopt`（不抛）
      - ② 决策顺序 `CLI > 已存 > 询问`；**非交互 + 无已存 ⇒ `kUntrusted`**（不挂起）；
        决策**按项目根存**，不串项目
      - ③ 持久化往返 / 覆盖写 / 无记录 ⇒ `nullopt`（**与 untrusted 语义不同**）/
        损坏 JSON ⇒ `nullopt` **且解析路径不静默信任** / 结构不对 ⇒ `nullopt` /
        未知 `decision` 字面量 ⇒ `nullopt`（不猜）
      - ④ **询问是回调而非读 stdin**：交互+无已存 ⇒ 回调被调用且结果被采纳；
        **非交互 ⇒ 回调 0 次调用**；CLI 已给 ⇒ 不询问
- [x] **T1.2** 实现 `src/common/trust/project_trust.{h,cpp}`（design D2 的接口）。
      接口只有 4 个函数 + 1 个 `Decision` 枚举，**不造 `IProjectTrustProvider` 抽象**（design D2：
      只有一个判定来源，抽象没有第二个实现就是死抽象）。
      落点 `$HOME/.hydraforge/trust.json`；键 = 项目根的 **`weakly_canonical`** 路径
      （用 `absolute` 会因符号链接/`..` 把同一项目认成两个）。
- [x] **T1.3** **三组负向对照全部实测变红**（已还原复绿，`grep -c MUTANT` = 0）：
      | 变异 | 结果 |
      |---|---|
      | M1「非交互 + 无已存 ⇒ 信任」 | **3 用例 / 4 断言失败** |
      | M2「文件损坏 ⇒ 静默信任」 | **1 用例 / 1 断言失败** |
      | M3 落点改成固定路径（模拟写到别处） | **1 用例 / 2 断言失败** |
      ⇒ 复绿后 `test_project_trust` **4 用例 / 29 断言全绿**；根 run **331/331**、examples **48/48**。

## Phase 2：发现层接线（AC-1 / AC-2 / AC-3）

- [x] **T2.1** 三处 options 末尾追加 `bool include_project_scope = true`
      （`SkillDiscoveryOptions` / `PromptTemplateOptions` / `AssembleOptions`；
      **默认 true = 既有行为不变** —— 本字段引入本身不改变任何调用方）。
- [x] **T2.2** 接线完成（4 个装配点 + config 解析 + `AgentConfig` 字段）：
      `AgentConfig::include_project_scope`（默认 `true`）→ `chat_session.cpp` 的
      4 处（prompt 模板 / 技能作用域 / 2 处 assemble）→ `request_assembly.cpp` 的 2 处发现函数。
      ⚠️ **配置文件只提供"宿主显式关闭"通道，不是信任来源**（项目内文件是被审对象）。
- [x] **T2.3** `PluginLoader::set_include_project_scope(bool)` + 搜索路径过滤；
      同时把 `get_search_paths()` 从 private **提为 public**（纯查询无副作用）——
      它是 `include_project_scope` 生效的**唯一可观测判据**。
      用户级 `~/.hydraforge/plugins/` 与系统目录**不受**该开关影响（有断言）。
- [x] **T2.4** 四组负向对照**全部实测变红**（已还原，`grep -c MUTANT` = 0）：

      | 变异 | 结果 |
      |---|---|
      | M1 去掉 skills 门控（无条件扫） | **2 用例 / 3 断言失败** |
      | M2 去掉 prompts 门控 | **1 用例 / 1 断言失败** |
      | M3 去掉 plugins 门控 | **1 用例 / 1 断言失败** |
      | M4 **AC-3 例外**：把上下文文件读取也挡掉 | **1 用例 / 1 断言失败** |

      ⇒ `test_pdk_chat_session_project_scope_gate` **4 用例 / 11 断言**全绿。

- [x] **顺带（T3 的一半提前落地）**：`--trust <trusted|untrusted>` 与 `--yolo` 已进
      参数表（**追加在表尾**，既有下标不漂移）—— `main.cpp` 的信任判定需要它们。
      既有 `test_cli_args_parser` 的条数断言从 14 提到 **16**，并**钉住表尾位置**
      （`table[14] == "trust"` / `table[15] == "yolo"`）—— 不是把断言删掉或放宽。

## Phase 3：CLI 与交互（AC-4 / AC-5）

- [x] **T3.1** `CliOptions` 加 `trust`（空串 = 未给 / `trusted` / `untrusted`）与 `yolo`（bool）。
- [x] **T3.2** 参数表 + 解析 + `--help` 文案；**追加在表尾**（既有下标不漂移）。
      ⚠️ 开发中抓到自己一处**位次错误**：把 `"<trusted|untrusted>"` 放进了 `short_name` 位
      ⇒ `--help` 显示成 `--<trusted|untrusted>`。已改为 `value_name`，`--trust <trusted|untrusted>`。
- [x] **T3.3** AC-4：决策顺序（CLI > 已存 > 询问）在 `tests/test_project_trust.cpp`；
      **CLI → 解析 → 字面量**这条链路在 `tests/test_pdk_chat_session_trust_cli.cpp`
      （4 用例 / 19 断言）。**非法字面量 ⇒ main 侧 fail-fast**（exit 1），
      不静默当成"没给"——实测输出
      `[main] Error: --trust 'maybe' is not one of trusted|untrusted`。
- [x] **T3.4** AC-5：落点用户级 `$HOME/.hydraforge/trust.json` 已在 `test_project_trust.cpp`
      断言（含**反向断言**：项目内不得出现该文件）。
- [x] **T3.5** 未信任时**点名路径**的可读提示，实测输出：
      ```
      [main] NOTE: project <abs path> is NOT trusted; project-level skills/prompts/plugins
             are NOT loaded (AGENTS.md is still read — it is basic input).
      ```
      该提示里**显式写了 AGENTS.md 例外**，避免用户误以为连项目规则都没了。

## Phase 4：审批接线（AC-6 / AC-7 / AC-8）

- [x] **T4.1** AC-6：`--yolo` 默认关（解析层 + 审批层双断言）；不给时走审批。
      demo 的两个审批点（裸 `ToolCoordinator` + `CoordinatorBackend` 的 gate）
      都已从"恒 `true`"改为同一套语义。
- [x] **T4.2** AC-7：审批走**独立 transport**（`/dev/tty`）。
      新增 `src/common/policy/approval_transport.{h,cpp}`：`make_approval_callback(yolo, ask)`，
      **回调本身不读任何 fd、不 sleep** —— "不裸读 stdin" 是**结构性**保证。
      demo 侧 `console_approval.h` 用 `/dev/tty`；打不开 ⇒ `nullopt` ⇒ 立即拒绝。
      用例用 `dup2` 把 stdin 换成管道写入哨兵串，跑完审批后**哨兵串原样还在**
      （证明没被偷读），再复原 stdin。
- [x] **T4.3** AC-8：`nullopt`/空 ask ⇒ **立即拒绝**。判据用 **wall-clock < 1s**
      （比要求的 2s 更严），且刻意传 `timeout_ms = 300000` —— 若实现真去等超时，用例会卡 5 分钟。
- [x] **T4.4** **三组负向对照全部实测变红**（已还原，`grep -c MUTANT` = 0）：

      | 变异 | 结果 |
      |---|---|
      | M1 `nullopt` ⇒ 放行（fail-open） | **1 用例 / 1 断言失败** |
      | M2 ask 为空 ⇒ 放行 | **2 用例 / 2 断言失败** |
      | M3 yolo 也去调 ask（违背逃生口语义） | **1 用例 / 1 断言失败** |

      ⇒ `test_approval_transport` **5 用例 / 18 断言**全绿。

## Phase 5：文档与收口（AC-9 / AC-10）

- [x] **T5.1** `docs/security.md` 补 **§四「项目信任门控」**（受控对象三件套 / `AGENTS.md` 例外 /
      落点为什么是用户级 / 失败即不信任的三条退化路径 / 库侧-配置-CLI 三层默认值 / 审批与信任是两道门）。
      ⚠️ 顺带**订正 §二 的过期陈述**（Pattern #10 hygiene）：原文写「**当前实现根本不存在 trust 概念**
      （项目信任门控本身是后续 Phase 的能力）」⇒ 门控已于 2026-12-07 落地，该句改为
      「项目信任门控已于 2026-12-07 落地（见 §四）⇒ 本条是**门控里的刻意例外**」。
- [x] **T5.1b** `docs/guides/chat-agent-cli.md` 同步（该文件自己写「`--help` 的文案由代码生成 …
      **两者不一致时以代码为准**，并回来订正本文」）：
      §二 参数表 **15 项 → 17 项** + `--trust` / `--yolo` 两行；§六 陷阱补 2 条
      （项目默认不信任 / headless 下需审批的工具会被拒）。
- [x] **T5.2** spec delta 写成 **`## ADDED Requirements`**（**未**用 `## MODIFIED`；
      `git ls-files openspec/specs | grep -ci mcp` = 0 ⇒ 基线不存在）。
      ⚠️ **补了 D6 #5/#6 真正缺的降级**：原先 4 条 Requirement **只覆盖了 4.3 自身**，
      ADR-0092 §D3 要求降级的「同权受治理（含审批）」/「审批被拒 MUST NOT 执行」两条
      **无路径限定**断言**没有落进 spec** ⇒ 新增第 5 条 Requirement
      （限定在路径 1/2；路径 3 与无 coordinator 直调 = 已知缺口，ADR-0073:167）。
      ⚠️ 首次 `--strict` **rc=1**（Requirement 正文 887 字符 > 500 的告警）⇒ 压缩正文 +
      把路径表与说明下沉进 Scenario ⇒ `--strict` **rc=0 且无告警**。
- [x] **T5.3** AC-9：`#64` 三条落点回归全绿（**实测**，未改任何凭证代码）：
      | binary | 结果 |
      |---|---|
      | `test_credential_scan` | **5 用例 / 31 断言 PASS** |
      | `test_session_manager_credential_warning` | **2 用例 / 7 断言 PASS** |
      | `test_json_credential_warning`（examples 树） | **2 用例 / 12 断言 PASS** |
- [x] **T5.4** AC-10：design D6 的 7 项**逐项落地**：
      - #1–#4 = design.md §D6 新增「取代指针」小节（逐条写出被取代的原文 + 现行结论）；
      - #5–#6 = spec delta 第 5 条 Requirement（`## ADDED`）；
      - #7 = `docs/active-status.md` 新增 §「ADR-0092 取代关系登记（6 取代 + 1 登记）」
        （含 `Deny` 编码不撞车的理由 + A5/A6 守卫指针；`grep -c "ADR-0092"` = 10 ≥ 1）。
      ⚠️ 顺带订正 `docs/active-status.md` 的「OpenSpec active」行（原文写的
      `2026-12-05-tool-registry-read-safety` 已归档 ⇒ 改为当前的 `2026-12-07-phase4-session-ux-trust`）。
- [x] **T5.5** 门禁全跑（根 / examples / adr_lint / docs_drift / gen-improvement-index / contract 头）。

## Phase 6：归档前置

- [x] **T6.1** `openspec validate 2026-12-07-phase4-session-ux-trust --strict` 实跑 = **valid（rc=0 无告警）**。
- [x] **T6.2** 归档前 critic 增量审：第 1 轮 **REJECT**（2 BLOCKER，全处置）→
      第 2 轮 **APPROVE / mergeable: yes / scope_exceeded: false**（B1/B2 双闭合，无新 BLOCKER）。
      报告 `.rddf/reviews/2026-12-07-phase4-session-ux-trust-arch-review.md`。
      ⚠️ 第 2 轮之后又做了一次**自查补完**（`host_callback_` 分支，见 §Phase 5.5 末）——
      那一步**未过新一轮 critic**（预算 2/2 已用满），已在报告 §八 如实记录。
- [ ] **T6.3** `git mv` + `git add -f` **单目录**；5 文件完整性核对。
- [ ] **T6.4** commit 带 `[Reverse Indicator]` 五字段；**push 等作者确认**。


## Phase 5.5：归档前 critic 第 1 轮（REJECT → 2 BLOCKER 全处置）

> 报告：`.rddf/reviews/2026-12-07-phase4-session-ux-trust-arch-review.md`
> 结论：**REJECT / mergeable: no / scope_exceeded: false**（2 BLOCKER + 5 SHOULD_FIX + 4 NITS）。

**B1（与已签批 ADR 冲突）** —— `--yolo` 无条件 `return true` 绕过两条底线：
ADR-0004 §7 的危险度底线（`shell/exec` / `fs/write` 的 `force_approval_always`）
与 ADR-0092 §D1/§后果 1 的外部来源底线（MCP 在 yolo 档**仍要逐次批**）。

- [x] 修正语义为 **`--yolo` 只跳过 `force_approval_always == false` 的工具**
      （`needs_floor_approval()`；只看该位，**不**看 `exposure` —— ADR-0092 §D2）。
      两个审批点（裸 `ToolCoordinator` 的 `make_approval_callback` + `CoordinatorBackend` 的 `gate`）同步。
- [x] 守卫：`test_approval_transport` 的 `AC-6: yolo skips only tools WITHOUT a safety floor`
      （4 SECTION）+ `MCP tools carry the floor bit`（用**真实元数据形状**锁住"依赖哪一位"）。
      **负向对照实测**：改回 `if (yolo) return true` ⇒ **2 用例 / 3 断言失败**。
- [x] 契约化：spec delta 新增 Requirement「`--yolo` MUST NOT 绕过安全底线」。
- [x] 文档：`docs/security.md` §四 + `docs/guides/chat-agent-cli.md` 陷阱 9 同步纠正
      （并点名 ADR-0092 §D5 里真·逃生口叫 `--approve-mcp`）。

**B2（声明与实现不符）** —— 插件门控**没有生产接线**，而 spec/§四/运行期 NOTE 都写成了已落地。

- [x] 查明两条加载路径：① 自动发现 `get_search_paths()`（开关只影响这条）；
      ② demo 实际走 `config.json` 的 `plugins[]` → `load_so()`（**不看**开关）。
- [x] 接线 ①：`loader.set_include_project_scope(config.agent.include_project_scope)`。
- [x] 接线 ②（真正封口）：宿主用 `trust::is_path_within_project()` 判项目级 ⇒ 未信任时跳过，
      并给**点名路径**的可读提示。
- [x] 门控范围**收窄到 `<root>/plugins/`**（不是整个项目根）——
      第一版写成"项目根之内"⇒ 构建树里的 PDK 插件被误挡（`loop/run` 消失、demo 退 1），
      本仓自己的 2 个 e2e（`test_pdk_chat_demo_modes` / `_cli_args`）当场变红，已修正。
- [x] 守卫：`test_project_trust` 新增 `is_path_within_project` 用例（7 SECTION，
      含 **同前缀兄弟目录 `/repo2` 不算 `/repo` 之内**、`..` 逃逸、空路径）。
      **负向对照实测**：改成字符串前缀 ⇒ **1 用例 / 1 断言失败**。
- [x] **真 e2e 实证**（真进程 + 真 `.so`）：未信任 ⇒
      `NOTE: project plugin ./plugins/x.so NOT loaded`；`--trust trusted` ⇒ 进入加载流程。
- [x] 文档：§四插件行改成**两条路径**的真实描述；`plugin_loader.h` 的误导注释订正
      （原写"必须在 `load_all`/`load_so` 之前调用"，实际 `load_so` 不走该开关）。

**SHOULD_FIX（5 项，全部处置）**：

- [x] **S1** 无 `.git` 时 `--trust trusted` 被静默忽略 ⇒ 字面量校验**前移**（非法值任何情况下 fail-fast）
      + 无项目根时给 `WARNING: --trust trusted has NO EFFECT here`。
- [x] **S2** 交互路径把"拿不到答复"也持久化 ⇒ `AskFn` 改返回 `std::optional<Decision>`
      （`nullopt` = 环境故障），只在 `cli_decision || user_answered` 时落盘。
- [x] **S3** `/dev/tty` 读无界（有 TTY 但不答时比 300s 更久）⇒ `ApprovalAskFn` 增加 `timeout_ms`
      并**下传**，demo 用 `poll(2)` 封顶；翻译层仍不 sleep。新增守卫断言 `timeout_ms == 12345` 被下传。
- [x] **S4** `main.cpp` 的 MCP NOTE 已为假（"注入的是空审批门"）⇒ 改写为实际语义
      （MCP 恒需审批，`--yolo` 也不放行；无 TTY ⇒ 立即拒绝）。
- [x] **S5** `docs/specs/tool-exposure-and-annotations.md` 的 `read_only ⇒ 免批` 缺路径限定
      ⇒ 补 ADR-0092 §D1/§D2 的限定（外部来源不得以 `read_only` 免批）。
- [x] **S6** proposal/design 的"行为变更：默认不加载"未限定范围 ⇒ 补「**生产入口（demo）**」，
      并写明库侧默认 `true` 的取舍（改 `false` = 嵌入方资源静默消失）。

**NITS（4 项，处置 3 项、登记 1 项）**：

- [x] §四的 `trust.json` 示例补 `at`（与 T5.4 补的实现对齐；读侧忽略 `at` ⇒ 旧文件仍可读）。
- [x] guide 的 `--trust trusted`「（一次性）」订正为「**会落盘**」。
- [x] `plugin_loader.h` 的误导注释订正（S4/B2 同源）。
- [ ] **登记不修**：`trust.json` 写盘未做 `0600` 权限位 / `fsync`。
      理由：本批不引入新的写敏感面（`$HOME/.hydraforge/` 已由既有目录约定承载），
      且改权限位必须走「创建时即 0600」（AGENTS.md 模式 #10 的 fresh-deploy 教训），
      属独立 change 的工作量；此处**登记**而非静默略过。

**B1 的补完（第 2 轮之后自查发现，`a48332dc`）**：`CoordinatorBackend` 有**两条**审批分支 ——
`kModelOnly` ⇒ `gate_`（已修）；**其余** ⇒ `host_callback_`（默认 null ⇒ `return true` 放行）。
`shell/exec` / `fs/write` 是 `force_approval_always = true` 但 **`kDirect`** ⇒ 走后者
⇒ harness 路径上**从不询问**。已把第 7 个参数 `host_callback` 接成同一套语义。
⚠️ 该补完**未经新一轮 critic**（预算 2/2 用满），依据是代码路径 + ADR-0092 §D2 的既有登记 + 全面门禁。

**归档前 critic 第 2 轮（只验 B1/B2 闭合）**：见 §Phase 6 的 T6.2。

## 遗留登记（critic 边界声明，**不升格为本 change 的义务**）

- **demo 的 `plugins[] type=skill` 分支未接同一门控**：spec 的受控对象只列
  `<root>/.hydraforge/skills/**`（**目录**），而 config 里显式的 `.skill.md` **路径**
  与「`<root>/plugins/` 之外的显式插件路径」同类 ⇒ 与插件侧口径一致：显式路径由
  `SkillInterpreter` 自身的路径策略把关，不由项目信任门控兜底。**登记**，不在本 change 扩面。

---

## 遗留（**明确不在本 change 范围**）

- **项目级 `.hydraforge/mcp.json`** ⇒ 4.4（依赖本 change 的信任判定）。
- **server 级 `trusted` 标记** ⇒ ADR-0092 选项 D，等信任声明的传播模型定义。
- **`coordinator_backend.cpp` 的审批 head-of-line blocking**（递归锁跨"等人"持有）
  ⇒ ADR-0092 §D4 已登记，独立 change。
- **项目信任的 UI（`/trust` 斜杠命令）** ⇒ K 组 #72，未排期。
- **信任撤销的批量管理（列出 / 清理 `trust.json`）** ⇒ 本 change 只保证"可写可读"，
  不做管理界面。
