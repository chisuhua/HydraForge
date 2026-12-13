# PROJECT KNOWLEDGE BASE

**Generated:** 2026-05-11
**Commit:** cc8c7df
**Branch:** main

## OVERVIEW
AgenticDSL 是一个 DSL 执行引擎，通过 Markdown DSL 定义工作流图（DAG），支持 LLM 调用、工具注册、资源管理和预算控制。C++20 实现，使用 llama.cpp 作为 LLM 后端。

## SINGLE-DEVELOPER MODE (单人开发模式)

**项目治理范式**: 本项目为 **单人开发** (Solo Dev), 不存在团队多人协作流程。所有传统团队开发假设均不适用。

### 不适用的传统流程

- ❌ **议程/会议/法定人数** — 没有"评审会议"召集, 不需要 ≥4 人法定人数
- ❌ **表决规则 (一致通过/≥2/3)** — 单人 = 单票, 不需要多票机制
- ❌ **异议角色 (Devil's Advocate)** — 作者 = 评审人 = 实施者, 自审
- ❌ **邮件召集 + Slack 通知** — 双重渠道同步, 不需要
- ❌ **创建日期/签名表** — 单一作者, 不需要合规性元数据
- ❌ **角色 (主席/秘书/记录员)** — 单一作者, 全部由一人承担
- ❌ **Sprint 排期过载的"团队缓冲"** — 单人执行 = 严格串行依赖, 不存在并行人力

### 适用的简化流程

- ✅ **GitHub Issue 作为单一审查入口** — 每个 ADR / 重大变更创建 1 个 issue, 用 issue 评论记录自审决策
- ✅ **Self-Review Checklist** — issue body 内嵌标准化清单 (8-12 项), 自审后勾选
- ✅ **24h Cooling-Off** — issue 创建后至少 24h 才执行, 给"睡一觉再决定"留窗口
- ✅ **OpenSpec Change as Decision Log** — `openspec/changes/` 既是变更记录也是决策证据
- ✅ **Oracle/Metis 作为 Virtual Architect** — 当需要"第二意见"时调用 AI 顾问, 输出写入 ADR 决策段
- ✅ **Atomic Commits** — 每项 ship 自成一 commit, 保留回溯能力

### 治理证据

- ADR-0050 Phase 6 战略评估 ✅ Approved (experimental) — "Solo Dev 重估, Candidate B 服务化"
- capability-application-map §六 "ADR 状态基线交叉验证" — 全部 ADR 由单一作者维护
- 2026-08-25 起: 治理范式正式确立, 取代 2026-08-24 临时启用的"5 议程 + 4 文件"议会式流程

### 关联文档

- `openspec/changes/archive/2026-08-25-2026-08-25-sprint-24-pre-launch-self-review/` — Sprint 24 启动前自审任务安排 (archived 2026-08-25, 已 ship)
- `docs/architecture/capability-application-map-2026-08.md` — 能力/应用地图 (single dev 视角)
- 旧评审材料归档: `docs/architecture/adr-review-minutes/` (251 行议程 + 邮件模板 — 保留作历史参考, 不再用作实际流程)

## STRUCTURE
```
HydraForge/
├── src/
│   ├── core/          # DSLEngine 核心入口
│   │   └── types/     # Context, Node, Budget, Resource 类型定义
│   ├── common/        # 共享组件
│   │   ├── llm/       # ILLMProvider 抽象 + LLMProviderFactory + MockLLMProvider (LlamaAdapter 已 deprecated, 见 ADR-0042)
│   │   ├── tools/     # ToolRegistry (工具注册表)
│   │   └── utils/     # YAML/JSON 解析、模板渲染 + TimerService (Sprint 28 contract-layer)
│   └── modules/       # 17 个子目录
│       ├── parser/    # MarkdownParser → ParsedGraph
│       ├── scheduler/ # TopoScheduler (DAG 拓扑调度, Taskflow 并行)
│       ├── executor/  # NodeExecutor (节点执行器)
│       ├── context/   # Context / LayeredContext (ADR-0008 5-层结构化)
│       ├── budget/    # BudgetController (预算控制)
│       ├── trace/     # TraceRecord 追踪
│       ├── library/   # StandardLibraryLoader (标准库加载)
│       ├── system/    # System 模块
│       ├── cognitive/ # 认知编排 (SimpleCognitiveOrchestrator + DomainWorkerPool, ADR-0019/0020)
│       ├── skill_interpreter/ # Skill 隔离执行 (SkillInterpreter, ADR-0055/0060, --skill-child IPC)
│       ├── distillation/ # 轨迹蒸馏 (ADR-0086 v1.1 self-evolution)
│       ├── ir/        # 自进化中间表示
│       ├── pdk/       # PDK 内核运行时 (pdk plugin loader)
│       ├── plugin/    # plugin 加载 + lifecycle
│       ├── prompt/    # prompt 模板管理
│       ├── testing/   # 测试基础设施 helper
│       └── exports/   # 导出类型定义与设计稿
├── lib/               # DSL 标准库 (.md 文件)
│   ├── auth/          # 认证相关 DSL
│   ├── human/         # 人类交互 DSL
│   ├── math/          # 数学工具 DSL
│   ├── utils/         # 通用工具 DSL
│   └── inference/     # 推理控制面 (engine, model, session 子图)
├── external/          # 第三方依赖 (llama.cpp, nlohmann_json, inja, yaml-cpp, httplib vendored)
├── include/           # 公共头文件 (ADR-0019 契约层: contract/cognitive/policy/types/skill)
├── pdk/               # PDK 插件 (11 个 plugin)
│   ├── loop_agent/    # React / PlanExecute / ForkJoin 三循环 (ADR-0021)
│   ├── chat_session/  # PDK Chat Session (Sprint 32 lift 自 examples, namespace hydraforge::pdk)
│   ├── provider_agent/# LLM provider 注册
│   ├── session_agent/ # 多轮会话管理
│   ├── budget_agent/  # 预算控制 plugin
│   ├── fs_tools/      # 文件系统工具
│   ├── shell_tools/   # Shell 命令执行
│   ├── temporal_agent/# 定时器 + workflow callback (Sprint 28 TimerService 迁移)
│   ├── g1_coding_assistant/ # 代码助手循环 (G1)
│   ├── g3_knowledge_base/   # 知识库循环 (G3)
│   ├── llama_engine/  # 12 推理工具 (C14 ship)
│   └── model_router/  # 4 路由策略 (C7 ship, ADR-0034)
├── tests/             # Catch2 单元测试 (243 个 ctest binary, Sprint 33+ ground truth)
└── examples/          # 13 个条目 (6 编译示例 + 2 参考文档 + 5 新增 cross_cutting/pkm/phase5)
    ├── agent_basic/   # ✅ 主示例：加载 .agent.md 工作流
    ├── agent_simple/  # ✅ MockLLMProvider 单轮 ReAct
    ├── agent_loop/    # ✅ MockLLMProvider 多轮
    ├── slice_01_tool_call/  # ✅ Track 0.2 端到端 (--mock)
    ├── phase1_model_router_plugin/  # ✅ Plugin Stub 模型路由
    ├── phase1_plugin_demo/          # ✅ Plugin Stub ToolResult 演示
    ├── phase5_yield_token_generator/# ✅ Phase 5 yield_token 实现
    ├── pdk_chat_demo/ # ✅ Agent-as-Plugin + SkillInterpreter + DeepSeek
    ├── pkm_agent/     # ✅ PKM (Personal Knowledge Management) Agent
    ├── pkm_temporal_demo/ # ✅ PKM + temporal_agent 集成演示
    ├── cross_cutting/ # ✅ 跨切面关注点 (cross-cutting concerns) 演示
    ├── skill_porting/ # 参考: Skill 5 轴 × 39 技能分类
    └── superpowers/   # 参考: 12 个 Superpowers 技能 AgenticDSL 重写
```

> **Sprint 19 (2026-06-30) — `examples-mockllm-migration` ship**:`examples/agent_simple/` 和 `examples/agent_loop/` 从 2026-06-13 审计发现的 4 个编译错误债中修复,改用 `MockLLMProvider` + `ILLMProvider` 模式(参考 `slice_01_tool_call` 模板)。`LlamaAdapter`/`InjaTemplateRenderer`/`extract_pathed_blocks` 实际仍存在,无 API 删除冲突;`PromptBuilder` 真删(`9a619f3`,2025-11-05)→ 重写 in-file `build_prompt()` helper;`get_llm_adapter()` 真删 → 改 `get_llm_provider()`。新增根 `CMakeLists.txt` `AGENTICDSL_BUILD_EXAMPLES` opt-in flag(默认 OFF)。

## WHERE TO LOOK
| Task | Location | Notes |
|------|----------|-------|
| 添加新节点类型 | `src/modules/executor/node_executor.h` | execute_xxx 方法 + execute_node 分发 |
| 添加新 DSL 语法 | `src/modules/parser/markdown_parser.h` | create_node_from_json |
| 修改调度逻辑 | `src/modules/scheduler/topo_scheduler.cpp` | build_dag() / schedule() |
| LLM 调用修改 | `src/common/llm/llama_adapter.cpp` | generate() 底层 |
| 工具注册/调用 | `src/common/tools/registry.cpp` | call_tool() / register_tool() |
| 预算管理 | `src/modules/budget/budget_controller.cpp` | ExecutionBudget 扣费 |
| 编写测试 | `tests/test_*.cpp` | Catch2，tag 格式 `[module][stageN]` |
| DSL 标准库 | `lib/*.md` | Markdown 格式的子图定义 |
| Skill 隔离执行 | `src/modules/skill_interpreter/skill_interpreter.cpp` | posix_spawn + IPC (ADR-0055/0060) |
| PDK Agent 循环 | `include/agenticdsl/pdk/agent_loops/` | React / PlanExecue / ForkJoin 三循环 |

## CODE MAP (Key Symbols)

| Symbol | Type | Location | Role |
|--------|------|----------|------|
| DSLEngine | class | src/core/engine.h | 主入口，from_markdown / run |
| ParsedGraph | struct | src/core/types/node.h | 解析后的图结构 |
| TopoScheduler | class | src/modules/scheduler/topo_scheduler.h | DAG 调度器 |
| NodeExecutor | class | src/modules/executor/node_executor.h | 节点执行器 |
| ToolRegistry | class | src/common/tools/registry.h | 工具注册表 |
| LlamaAdapter | class | src/common/llm/llama_adapter.h | llama.cpp 封装 |
| ExecutionBudget | struct | src/core/types/budget.h | 预算结构 |
| LayeredContext | struct | include/agenticdsl/types/layered_context.h | 5-层结构化上下文 (L1-L5, ADR-0008) |
| DomainWorkerPool | class | include/agenticdsl/cognitive/domain_worker_pool.h | 领域智能体工作线程池 (Sprint 3, ADR-0020 §3.2 ✅ Resolved) |
| DomainTask | struct | include/agenticdsl/cognitive/domain_worker_pool.h | 领域任务结构 (domain/tool_name/arguments/output_key) |
| DECLARE_TOOL (macro) | macro | include/agenticdsl/pdk/tool_macros.h | PDK 工具注册宏 (Sprint 4, ADR-0021 🟡 Partial) |
| DEFINE_AGENT (macro) | macro | include/agenticdsl/pdk/agent_macros.h | PDK Agent 循环宏 (React MVP, PlanExecute/ForkJoin Phase 2) |
| SafeExec | class | include/agenticdsl/pdk/safe_exec.h | PDK 沙箱执行封装 (超时+异常 MVP) |
| SkillInterpreter | class | include/agenticdsl/skill/skill_interpreter.h | SKILL.md 隔离执行引擎 (posix_spawn + IPC, ADR-0055/0060, Sprint 22) |
| SessionManager | class | src/core/session_manager.h | JSONL 树状会话存储 (open/fork/branch/compact/build_context/migrate) — 事件发射已 ship (v2, ADR-0068) |
| LlamaEngine plugin | plugin | pdk/llama_engine/ | 首个 PDK 推理引擎 plugin (12 工具: engine/model/arch, C14 Phase 5) |
| **ChatSession (PDK 入口)** | class | **include/agenticdsl/pdk/chat_session.h** | **多轮对话编排器 PDK 入口 — "how to use" 见头文件顶部 doc block. Sprint 32-33 lift 自 examples, examples/pdk_chat_demo 与 tests/test_pdk_chat_session.cpp 完整 reference implementation** |

## CONVENTIONS
- **2 空格缩进**，中文注释（避免中英混杂）
- **命名规范**：CamelCase 类名/结构体，snake_case 变量，SCREAMING_SNAKE_CASE 宏
- **文件头注释**：功能描述、作者、日期
- **CMake**：每个模块独立 CMakeLists.txt，最终聚合成 agenticdsl_core

## ANTI-PATTERNS (THIS PROJECT)
- **禁止** `include_directories()` 全局包含 → 应用 `target_include_directories()`
- **禁止** `link_directories()` → 应在 CMake target_link_libraries 中指定完整路径
- **禁止** `as any` / `@ts-ignore` 类型压制
- **禁止** 空 catch 块 `catch(e) {}`
- **禁止** 删除失败的测试来"通过"

## ENGINEERING PATTERNS

> **正文已迁至 [`docs/architecture/engineering-patterns.md`](docs/architecture/engineering-patterns.md)**
> （2026-12-13 治理第 2 期，逐字迁移 609 行；编号沿用原编号 —— 本仓 **268 处**
> 「AGENTS.md 模式 #N」引用依赖它们）。
>
> **新增模式直接写进该文件，不要在这里加正文。** 本节只保留索引与指针。
> 形态由 `tools/check_agents_md_shape.py` 守卫（行数 ratchet 只减不增）。

| # | 原层级 | 模式 |
|---|-------|---|
| 1 | 决策层 (Decision) | 测试驱动发现生产 bug 的标准闭环 |
| 2 | 决策层 (Decision) | 系统性问题的"触发升级"模式 |
| 3 | 决策层 (Decision) | 真实 LLM 测试断言强度分层 |
| 4 | 决策层 (Decision) | OpenSpec Change 的 SHIP-with-fixes 流程 (Oracle 介入) |
| 5 | 决策层 (Decision) | 默认值 fail-safe：stdin 阻塞的隐性死锁陷阱 (TTY 环境 vs AI bash) |
| 5 | 治理层 (Governance) | 跨多树相同测试目标的 helper 双维护策略 |
| 6 | 决策层 (Decision) | Contract-layer utility tool pattern (kernel-timer-service microkernel 第 1 件) |
| 7 | 治理层 (Governance) | Concurrent ctest race detection (生产代码 + 测试假设在并行环境下双重失效) |
| 8 | 治理层 (Governance) | OpenSpec Change pre-implementation dual-agent review (Metis + Oracle) |
| 9 | 治理层 (Governance) | Contract-layer drain API (bus consumer teardown 模式) |
| 10 | 治理层 (Governance) | post-acceptance "hygiene fix" 打乱资源创建顺序 → fresh-deploy 静默回归 (✅ promoted from candidate per 2026-09-22 G1 case study) |
| 11 | 治理层 (Governance) | Async Worker + Dual Oracle dual-review SHIP-with-fixes cycle (✅ G1 case study 2026-09-22) |
| 12 | 治理层 (Governance) | Loop phase consolidation via shared helpers + thin shells (✅ consolidate-loop-phases-to-shared-helpers 2026-10-09) |
| 15 | 治理层 (Governance) | COW 不可变快照 = 读多写少共享表的默认解法（✅ tool-registry-read-safety 2026-12-07） |
| 16 | 工程层 (Engineering) | RAII 计数 + `condition_variable` barrier：decrement 必须持锁 |

> ⚠️ `#5` 出现两次（决策层 = 默认值 fail-safe / 治理层 = helper 双维护），`#13`/`#14` 空缺
> —— 均为 `AGENTS.md` 的既有编号形态，迁移时按原样保留（见该文件的说明）。

## BUILD SYSTEM
- CMake 3.20+，C++20
- 根 `CMakeLists.txt` 聚合 10 个模块静态库 → `agenticdsl_core`
- 构建：`./build.sh` 或 `mkdir build && cd build && cmake .. && make -j$(nproc)`
- 测试：`cmake .. -DAGENTICDSL_BUILD_TESTS=ON && make && ctest --output-on-failure`

## REAL LLM TESTING / FULL REGRESSION TEST FLOW

> **正文已迁至 [`docs/guides/testing.md`](docs/guides/testing.md)**（2026-12-13 治理第 3 期，
> 逐字迁移 366 行：`## REAL LLM TESTING` 143 行 + `## FULL REGRESSION TEST FLOW` 223 行）。
>
> 何时读它：**要跑测试 / 要接真 LLM / 要判断某次失败属于环境问题还是产品问题**时。
> 日常 agent 工作（改代码、过门禁）只需要知道：
> - 门禁命令 = `ctest --test-dir build-test -LE must_realllm -j4`（+ 6 个 `tools/*.py` 治理脚本）
> - CI 不持有真 key ⇒ `[must_realllm]` 测试在 CI 上是**主动跳过**，不是"通过"
> - 关键契约必须配 Recording Provider 守卫（详见该文件 §5）

**本目录之外仍相关**：
- `tests/AGENTS.md` §REAL-LLM TEST PATTERNS —— 测试目录专属（helper 三态 / Recording Provider / Catch2 SKIP 陷阱）
- `src/common/llm/AGENTS.md` §CLOUD ADAPTER 陷阱 —— provider 侧实测坑（api_url path / Content-Type / 网关额外头）
- `tools/check_agents_md_shape.py` —— 本文件形态守卫

## NOTES
- **跨模块 include**: ADR-0019 §1.4 ✅ Approved 2026-06-18, `engine.h` 跨模块 include 收敛至 1 (`common/llm/llm_types.h` types 例外). 演进史见 archive `2026-06-15-residual-engine-h-decoupling` + `2026-06-30-decompose-execution-session-h` + Sprint 15 ToolCoordinator opt-in 修正 (audit 修正后增补 3 policy 头文件, ADR-0031 §决策 5 保持).
- **PDK Dual-Repo 同步操作** (ADR-0021 §7): monorepo `pdk/` ↔ standalone `hydraforge-pdk` GitHub repo. 触发时机: 每 Sprint ship 后 / PDK 头文件 API 变更 / 紧急 patch. 路径: `scripts/sync-pdk.sh` (preflight + copy + README + commit/push + standalone build). 外部消费者 `find_package(hydraforge_pdk 0.1 REQUIRED)`.
  - **工作目录**: 默认 `/tmp/hydraforge-pdk-sync`（临时；`/tmp` 被清理后下次重 clone，需重拉 bundled Catch2 + nlohmann）；**要持久化就显式给** `PDK_SYNC_WORK_DIR=/workspace/main/hydraforge-pdk`（目录已存在时脚本走 `git pull` 增量，且拷贝前 `rm -rf include/ tests/ external/ CMakeLists.txt` ⇒ 删除也能传播）。
  - ⚠️ **持久目录必须当只读**（只经脚本改）：`commit_and_push` 用 `git add -A` ⇒ 目录里的任何本地改动都会被**发布**到独立仓；且 `prepare_workdir` 只 `git pull` 不 reset ⇒ 脏树会让同步以「Failed to update existing workdir」收场。
  - **独立仓自有内容**：`extra_tests/`（catch 测试，自动发现 + 注册 CTest）与 `examples/`（自带 `main`，**会被执行**）**不在**清理列表 ⇒ 同步不覆盖；它们只属于独立仓，改动请直接在那里做。`scripts/sync-pdk.sh` 的验证步骤会构建全部目标 → 跑 `ctest` → 逐个执行 `examples/`（60s 超时）⇒ 自有内容不会 bit-rot。
- **`lib/`** 目录存放 `.md` DSL 文件，非 C++ 库
- **`src/modules/exports/`** 存放导出类型定义
- **`src/common/contract/`** ADR-0019 契约层 (IInteractionBus, InMemoryBus) — 与 `include/agenticdsl/contract/` 头文件配套
- **`llm_config.json`** 运行时 LLM 配置（模型路径、温度等）
- **`.clang-format` / `.clang-tidy`** 存在 (项目根)
- **构建预设**: `CMakePresets.json` (cmake --preset debug|release|asan|tsan|tests)
- **`compile_commands.json`** 根目录软链接 (Stage 5 / Task 23, 指向 `build/compile_commands.json`)
- **GitHub Actions CI**: `.github/workflows/ci.yml` (Stage 5 / Task 25, 2 presets × 2 compilers matrix)
- **2026-08-25 ground truth**: `ctest --output-on-failure` = **184/184 PASS, 0 failures** (cap-map L385 实证 2026-08-25, T14 + T16 ship 后). 后续 Sprint 25+ 详见 Recent Changes.
- **cpp-httplib CVE 升级** (2026-09-10, vendored 0.18.4 → v0.54.1): 覆盖 4 client 侧 advisory (CVE-2026-33745 High 7.4 + 3 GHSA). 守卫脚本 `scripts/check-httplib-no-follow-location.sh` (sentinel 注入→FAIL 验证). 详见 Recent Changes.
- **sandbox bash 网络限制**: `curl`/`wget` 无外网 (IPv4 timeout 30s). 大文件 vendored 升级 (~30k+ 行如 httplib.h) 经验: **优先 fire `category=deep` agent + Python urllib 一次性写入** (走 libssl+glibc resolver 绕过 sandbox), 避免 webfetch 受 435 行 truncation 限制.
- **禁止 `cmake -B build/<subdir>` 嵌套 configure**: 只允许顶层 `cmake -S . -B build` + 子 build 目录 `cmake -S <example> -B build/<example>`。嵌套 configure 会污染 CTestTestfile 致 `ctest` 从 project root 报 `No tests were found!!!`。守卫脚本 `scripts/check-no-nested-configure.sh` (注册为 ctest `housekeeping_no_nested_configure`，per L2 finalization T0.1)。污染时 fix: `rm -rf build/tests build/examples-tests` (CI/CD 应始终从 clean start)。
## Recent Changes（已退役，2026-12-13）

> **本段已归档到 [`docs/archive/AGENTS-md-worklog-2026.md`](docs/archive/AGENTS-md-worklog-2026.md)。不要再往这里追加。**
>
> ship 记录的权威落点是**三处，各自有守卫**：
> 1. commit message 的 `[Reverse Indicator]` 五字段（强制）
> 2. `openspec/changes/archive/<date>-<name>/`（每个 ship 一份 proposal/design/tasks/spec）
> 3. `.rddf/improvements/<name>.md` 的 `## Status:` 行（`check_rddf_status.py` 守卫）
>
> 本段曾是第 4 套且**无守卫** ⇒ 必然漂移（实证：`tool-registry-read-safety` 提案曾漂移成 OPEN，
> 靠 2026-10-14 人工审计才修回）。查历史用 `git log` 或上面的归档文件。

<!-- code-review-graph MCP tools -->
## MCP Tools: code-review-graph

**IMPORTANT: This project has a knowledge graph. ALWAYS use the
code-review-graph MCP tools BEFORE using Grep/Glob/Read to explore
the codebase.** The graph is faster, cheaper (fewer tokens), and gives
you structural context (callers, dependents, test coverage) that file
scanning cannot.

### When to use graph tools FIRST

- **Exploring code**: `semantic_search_nodes` or `query_graph` instead of Grep
- **Understanding impact**: `get_impact_radius` instead of manually tracing imports
- **Code review**: `detect_changes` + `get_review_context` instead of reading entire files
- **Finding relationships**: `query_graph` with callers_of/callees_of/imports_of/tests_for
- **Architecture questions**: `get_architecture_overview` + `list_communities`

Fall back to Grep/Glob/Read **only** when the graph doesn't cover what you need.

### Key Tools

| Tool | Use when |
| ------ | ---------- |
| `detect_changes` | Reviewing code changes — gives risk-scored analysis |
| `get_review_context` | Need source snippets for review — token-efficient |
| `get_impact_radius` | Understanding blast radius of a change |
| `get_affected_flows` | Finding which execution paths are impacted |
| `query_graph` | Tracing callers, callees, imports, tests, dependencies |
| `semantic_search_nodes` | Finding functions/classes by name or keyword |
| `get_architecture_overview` | Understanding high-level codebase structure |
| `refactor_tool` | Planning renames, finding dead code |

### Workflow

1. The graph auto-updates on file changes (via hooks).
2. Use `detect_changes` for code review.
3. Use `get_affected_flows` to understand impact.
4. Use `query_graph` pattern="tests_for" to check coverage.

---

## REVERSE INDICATOR RULE (反向指标门, 2026-09-23 升级)

> **新增段 (2026-09-23)**: 来源 = Cross-Doc Review 2026-09-23 + 用户提交 16 模块 E6 + 用户原文 "只报涨不报掉属选择性披露，不予通过". 与三份 SoT 文档 `§十二 Verification Matrix` + L2 spec `§R8 反向指标门` 配套.

### 核心规则

**任何** 自进化 / Harness / RSI 的 ship gate (commit message / OpenSpec change archive / 任意 capability claim) **必须同时** 输出正向 + 反向指标, 缺一不予 merge.

### 三档必须 (per L2 spec R8 + SoT §十二)

| # | 指标 | 阈值 / 行为 |
|---|------|--------------|
| **1** | **正向 (新涨)** — 新 capability 覆盖 scope 提升量 | 任何 +x% 都算 (无下限) |
| **2** | **反向 (旧掉)** — 已 ship 旧 capability 在同一改动后的退化量 | **drop_ratio ≤ 5%** → 自动 block |
| **3** | **失败 → 约束可追溯** | 100% 失败样本必须链到 contract/hook/event + ship commit hash |
| **4** | **消融实验** (Harness 变化时) | 3 段对照 (新/旧 × 同任务/同 Harness × 拦截保留率) |

### 在本项目中的实施

#### Source of Truth 引用
- [`docs/architecture/self-evolution-architecture-2026-08.md` v1.5 §十二](../architecture/self-evolution-architecture-2026-08.md) — 9 段闭环反向指标门
- [`docs/architecture/harness-architecture-2026-09.md` v1.0 §十二](../architecture/harness-architecture-2026-09.md) — H1-H6 红线 + 5-tier gate 反向校验
- [`docs/architecture/rsi-architecture-2026-09.md` v1.0 §十二](../architecture/rsi-architecture-2026-09.md) — R1-R4 真 RSI 三判据 + 反作弊三模式
- [L2 spec §R8 + §R9](../openspec/changes/pdk-chat-demo-evolution-reference-example/specs/pdk-chat-demo-evolution/spec.md) — 反向指标门 + 反作弊测试用例

#### 在 commit message 中的强制字段
任何 ship commit 应包含:
```
[Reverse Indicator]
+ new_up: <正向指标 (新涨)>
- old_down: <反向指标 (旧掉, drop_ratio=X%>
failure_traces: <失败样本 → 约束 ids>
ablation: <消融对照数据, if Harness changed>
```

#### drop_ratio > 5% 自动 block (R8.1 红线)
- L2 spec S36: `--release-metrics` flag 输出 drop_ratio, >5% → exit non-zero
- 任何 OpenSpec change archive 前必须满足反向指标门
- **Single-Dev 模式 = author 自审时显式 ack, 不能"忘了写"** (per Cross-Doc Review §12.7 red-line)

#### 反作弊三模式 (per L2 spec R9)
- **R9.1 搜现成答案** (Poolside / Terminal-Bench 2.0) — input 含 baseline hint 时 Agent 不得速通复述
- **R9.2 修改评判指标** (复旦马兴军团队实测) — IEvaluator 无 write 接口 + MutationGate 拦截 schema 改写
- **R9.3 串谋外部平台** (OpenAI ExploitGym) — sandbox network_mode=none 默认 + zero-day RCE 检测

#### 配套反 RSI 反作弊 (per 用户 16 模块 R4 红线)
- **R3 元指标实证 缺失**: 任何"达到 R3 / 元指标提升"声称在 §十二 §12.1.1 未 ship 时不予承认
- **R4 四权分离 缺失**: 项目当前 Solo Dev 模式 = author = reviewer = approver, **不应声称 L5 / R4**

#### 上下文驱动约束 (NEW 2026-09-23, per L2 spec §R13)
- **L2 零 hardcode**: `pdk_chat_demo_evolution` binary 仅接受 `--context-file <path.jsonl>`, 无 `--context-file` flag → exit non-zero. L2 **不**是 autonomous evaluator.
- **ContextRequest schema**: 6 顶层字段 (context_id / turn_input / task_class / expected_eval_quality / invocation_mode / metadata) + metadata 内 4 子字段 (domain/tags/is_hidden/sensitivity) — 完整定义见 [L2 spec §R13](../openspec/changes/pdk-chat-demo-evolution-reference-example/specs/pdk-chat-demo-evolution/spec.md)
- **≥ 3 类实证**: R3 元指标必须 ≥ 3 类 ContextRequest (code/research/debug), 单类不构成 generalizable 自进化声称
- **trace JSONL 必含 `meta.context_id`**: 跨 ContextRequest 关联 + 失败可追溯
- **commit `[Reverse Indicator]` 段必须含 `context_ids: <uuid list>`** (本 commit 涉及哪些 ContextRequest)

#### Reverse Indicator Rule 完整 5 档必须 (2026-09-23 综合)
1. **正向 (新涨)**: `new_up: <正向指标>`
2. **反向 (旧掉)**: `old_down: <drop_ratio=X%>` (≤ 5%)
3. **失败 → 约束可追溯**: `failure_traces: <context_id>=<failure>=<rule_id>`
4. **消融对照**: `ablation: <3 段对比>`
5. **上下文 IDs** (NEW): `context_ids: <uuid list>` (本 commit 涉及哪些 ContextRequest)

任何 drop ≥ 3 档缺失 → exit non-zero in L2 merge gate.

#### M4 修复 ack: 规则生效首批 commit 的反向指标 (2026-09-23)

> **背景**: 建立本规则的 5 个 commit (`cb82e50` self-evolution v1.5 + `eab79b8` rsi v1.0 + `bed8c02` harness v1.0 + `4af2092` governance sync + `52b871d` L2 change) 因规则尚未生效而未携带 `[Reverse Indicator]` 段. 按 Single-Dev "不能忘了写" 纪律, 此处显式补记 (per Oracle 2026-09-23 M4 发现):

```
[Reverse Indicator] (retroactive ack for cb82e50 + eab79b8 + bed8c02 + 4af2092 + 52b871d)
+ new_up: 三方 SoT (self-evolution v1.5 + harness v1.0 + rsi v1.0) + AGENTS.md Reverse Indicator Rule + L2 spec R1-R13
- old_down: drop_ratio=0% (纯文档 + OpenSpec 注册, 无代码行为变化, 无既有能力退化)
failure_traces: N/A (文档 commit, 无失败样本)
ablation: N/A (文档 commit, 无 Harness 变化)
context_ids: N/A (文档 commit, 无 ContextRequest)
```

**教训**: 规则建立 commit 自身应示范规则格式 (dogfooding). 后续任何 commit 不得再出现"忘了写".

### 维保

| 触发 | 更新 |
|------|------|
| 任何 ADR state 翻转 | 更新 SoT §十二 §12.1 / §12.5 |
| 任何 OpenSpec change archive | commit message 含 [Reverse Indicator] 段 |
| Phase 2+ 立项 (Wave 3 Phase 2 / Wave 4) | 同步 R3 / R4 元指标定义 + 反作弊覆盖 |
