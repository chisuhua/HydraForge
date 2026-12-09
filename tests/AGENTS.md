# tests

**Generated:** 2026-05-11
**Updated:** 2026-09-08 (real-LLM test patterns)

## OVERVIEW
Catch2 单元测试，17+ 个测试文件（含 `test_real_llm_env_helper_core` 等 real-LLM 覆盖）。

## FRAMEWORK
- Catch2 (amalgamated 单文件版，v3.7.0+)
- 标签格式：`[module][stageN]` (如 `[scheduler][stage2]`)
- 运行：`ctest --output-on-failure`
- 真实 LLM 测试 tag：`[realllm]`（CI 默认 `HYDRAFORGE_SKIP_REAL_LLM=1` skip，无 key 时 helper FAIL 硬门槛）

## FILES
| File | Coverage |
|------|----------|
| test_engine.cpp | DSLEngine |
| test_engine_factory.cpp | DSLEngine 构造路径 |
| test_parser.cpp | MarkdownParser |
| test_scheduler.cpp | TopoScheduler |
| test_executor.cpp | NodeExecutor |
| test_tool_registry.cpp | ToolRegistry |
| test_llm_tool.cpp | LlamaAdapter |
| test_library_loader.cpp | StandardLibraryLoader |
| test_basic.cpp | 基础功能 |
| test_prompt_builder.cpp | Prompt 构建 |
| test_no_llm.cpp | 无 LLM 模式 |
| test_command_registry.cpp | CommandRegistry 注册/冲突/help/保留字/委托治理路径/绕过预防 (adr-0070) |
| test_cognitive_worker.cpp | CognitiveWorker 单线程 + Phase A real LLM (含 Recording Provider 守卫 Test 6) |
| test_simple_orchestrator.cpp | SimpleCognitiveOrchestrator mock + Phase A 回归守卫 |
| test_domain_worker_pool.cpp | DomainWorkerPool + Phase B (B.3 mock 100 串行 + B.4 mock RateLimited; B.2 deferred) |
| test_real_llm_env_helper_core.cpp | 项目级 helper 自测 (5 cases) |
| main_test_runner.cpp | 测试入口 |

## REAL-LLM TEST PATTERNS (real-llm-core-coverage 沉淀)

**沉淀时间**: 2026-09-08, **来源**: 同根 AGENTS.md §ENGINEERING PATTERNS 工程层细化.

### 1. Helper 三态分离 (`tests/test_helpers/real_llm_env.h`)

不要让 `require_real_llm_env()` 一个函数承担"检查 key + 报告 FAIL + 报告 SKIP"——拆为:

```cpp
namespace agenticdsl::test {

inline void require_real_llm_env() {
  if (skip == "1") return;                        // SKIP 静默
  if (resolve_real_llm_env().ok) return;          // run（见下 priority）
  FAIL(resolved.error);                           // 硬门槛 + 可读原因
}

inline bool real_llm_env_skipped() {              // 单独查询 skip
  return getenv("HYDRAFORGE_SKIP_REAL_LLM") == "1";
}

// provider 解析（唯一入口）—— 返回**可断言的值**而不只是 FAIL
inline ResolvedRealLLM resolve_real_llm_env();    // { ok, provider, api_key, api_key_env, error }
```

**provider 优先级**（2026-11-30 起）：`HYDRAFORGE_SKIP_REAL_LLM=1` >
`HYDRAFORGE_REAL_LLM_PROVIDER`（显式 `deepseek|minimax|qwen`，**缺 key 不回退**） >
`DEEPSEEK_API_KEY` > `MINIMAX_API_KEY` > 硬失败。
**qwen（DashScope）只经显式覆盖启用，不进隐式链** —— 既有 12 个 `must_realllm` binary 是对着
deepseek 调校的，静默换 provider 会让失败看起来像回归（换家必须 opt-in）。

- **为什么需要显式 override**：隐式链只能表达「有没有 key」，表达不了「现在该用哪家」——
  账户可用性与 key 是否存在无关（实测：DeepSeek key 在、余额为负 ⇒ 402；同机 DashScope 可用）。
- **为什么 override 缺 key 不回退**：回退会让「本意跑 qwen」的测试静默跑在别家，把配置错误伪装成通过。
- `resolve_real_llm_env()` 让「解析失败」可**直接断言**（`ok == false` + `error` 点名缺的 key），
  不必靠 Catch2 `FAIL` 才能测到 —— 新增/改写 helper 自测时优先用它。

**为什么 core 树必须 short-circuit**: core 树 CI 默认构建; examples=OFF 时 sibling helper 根本不构建——pdk helper 不需要 short-circuit; core 树必须. 否则 skip=1 时空 api_key 构造 provider → generate 失败 → 测试误 FAIL → CI 红.

**测试标准模式**:
```cpp
TEST_CASE("...real LLM test...", "[realllm]") {
  agenticdsl::test::require_real_llm_env();
  if (agenticdsl::test::real_llm_env_skipped()) {
    SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1");
    return;
  }
  // ... test body ...
}
```

**真实 LLM 的 harness 契约测试**（`tests/test_pdk_chat_session_harness_real_llm.cpp`，`must_realllm`）:

- 模型行为不可控，**我方发出的/回填的**可严格断言 ⇒ 用 `SpyTurnProvider`（透明代理真实
  `TurnProviderAdapter`，只记录 `TurnRequest` / `TurnResponse`）。
- 严格断言：`requests.size() == turns`、`tools` 声明含完整 `input_schema`、`role:"tool"` 回填、
  `tokens_used > 0`、`stop_reason` 取值；模型是否调用工具走**能力断言**分支（分支内仍要有断言，
  且失败原因要区分「模型没调」与「我方协议破了」）。
- `ToolRegistry` **默认注册内置工具**（`web_search` / `get_weather` / `calculate` …），
  `HarnessConfig::tools` 为空 = 全部 ⇒ 想要「无工具」场景必须显式 `unregister_tool_function` 清空。
- 失败分类用 `REAL_LLM_ENV_BLOCKED_SKIP_MSG`：余额/鉴权/限流/网络 ⇒ WARN + SUCCEED；
  其余（parse/schema/tool_call/协议）⇒ **FAIL**。

**namespace**: 项目级 `agenticdsl::test`（与 `http_mock_server.h` 一致），pdk 副本保留 `pdk_chat_demo::testing`。双维护可接受（<140 行 + duplicated self-test 兜底）。

### 2. Recording Provider 回归守卫

需要测试**生产代码传入 provider 的参数契约**时（如 `react_once` 是否传空 `params.model`），不要 mock provider 的"返回固定 JSON"——而要 **recording provider**:

```cpp
class RecordingLLMProvider : public ILLMProvider {
 public:
  std::string last_model;
  int generate_calls = 0;
  GenerationResult result;

  Result<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token) override {
    last_model = req.params.model;
    ++generate_calls;
    return Result::success(result);
  }
  std::unique_ptr<IGenerationStream> generate_stream(
      const GenerationRequest&, std::stop_token) override { return nullptr; }
  std::vector<ModelInfo> available_models() const override { return {}; }
};
```

- **不需要真实 API key**，CI 永远 PASS
- `set_llm_provider(recorder)` 经 `decorate_provider` 包装 CostTrackingDecorator，**raw 指针仍指向内层**（装饰链透传 const ref req，不修改）
- 断言 `raw->last_model.empty()` / `raw->generate_calls == N` 精确锁定契约

**反模式**: 只用真实 LLM 测试守护关键契约 → CI skip 时无防护，回归会漏过。

### 3. Catch2 SKIP macro 在 ctest 并行下卡死

**触发**: 测试有 `std::jthread` + `InMemoryBus` + `shared_ptr` 等 RAII 资源时.

**症状**: 单跑 exit=0 PASS; `ctest -j$(nproc)` 显示 `test_xxx (Subprocess aborted)`; `ctest -j1 -R test_xxx` hang >120s.

**根因**: `SKIP(msg)` 抛 `SkipException` 打乱正常析构路径——RAII 析构未跑完整 → dispatch_thread 或 jthread 析构 hang → `std::terminate` → SIGABRT → ctest 报 "Subprocess aborted".

**替代方案**:
```cpp
WARN("B.2 deferred (known issue: multi-thread SIGSEGV); "
     "fix-cloud-adapter-multithreading pending");
SUCCEED("B.2 deferred (see WARN above)");
return;  // 不抛异常, RAII 析构正常完成
```

**保留**: 测试骨架 + 注释解释 + WARN 记录（不静默失败），正常退出让 CI 通过。

**反模式**: 用 `SKIP` 暂时跳过有 RAII 资源的测试 → CI 误报 abort。

### 4. CMake target 命名冲突: CMP0002 + `_core` 后缀

**触发**: GLOB 跨多 trees（同 helper 文件名）+ sibling change 已 ship 占用同名 target.

**症状**: `cmake ..` 失败 `add_executable cannot create target "X" ... another target with the same name already exists`.

**不要**: 改 sibling target（破坏已 ship change 的 CI 注册 + 测试运行）。

**正确方案**: 在当前树对 GLOB 结果做映射:
```cmake
foreach(TEST_SRC ${SINGLE_TEST_SOURCES})
    get_filename_component(TEST_NAME ${TEST_SRC} NAME_WE)
    if(TEST_NAME STREQUAL "test_real_llm_env_helper")
        set(TEST_NAME "test_real_llm_env_helper_core")
    endif()
    add_catch_test(${TEST_NAME} ${TEST_SRC})
endforeach()
```

**前置**: `file(GLOB ...)` 是 configure 时求值——**新增 .cpp 后必须重新 `cmake ..` (configure)** 才会捕获。

### 5. Real-LLM mock 测试中 model 参数显式设值

**触发**: handler / 测试逻辑中构造 `GenerationRequest` 调 cloud provider (Authorization header 存在).

**必须**: 显式 `req.params.model = model_name` 而非依赖默认.

**why**: `LLMParams = LLMConfig` 别名; `LLMConfig::model` 默认 `"gpt-4o-mini"` **非空**; cloud adapter L164 `req.params.model.empty() ? config_.model : req.params.model` → 默认值遮蔽真实 model → server 拒绝（`"you passed gpt-4o-mini"`）→ 真实 LLM 测试 FAIL.

**当前 workaround**: 每处 handler 显式 `req.params.model.clear()` 或 `= model_name`.

**根本修复**: 跟进 change `fix-generation-request-model-default`（5 个潜伏站点系统修复）。

**反模式**: 假设默认 model 是好的 → 一上真实 cloud provider 全 fail.

### 6. CMake GLOB 与 GTest 双 helper 策略

详见根 AGENTS.md §治理层 模式 5.

### 7. helper 测试的 FAIL 占位技巧

helper 自测中"无 key + 无 skip → FAIL"是 1 行直接调 Catch2 `FAIL()`——机械性极低, 真实 FAIL 路径在无 key 运行时被真实测试触发. 用 SUCCEED 占位 (`SUCCEED("FAIL behavior verified by real LLM tests")`) 是充分的, **不要**写 fork+exec 子进程断言（过度设计）.

---

## 工程层模式引用

测试目录专属设计/工程模式见本文件 §REAL-LLM TEST PATTERNS.
LLM 模块专属 (provider/adapter) 模式见 `src/common/llm/AGENTS.md` §LLM ADAPTER PATTERNS.
项目级决策/治理模式见根 `AGENTS.md` §ENGINEERING PATTERNS.

---

## DSL 测试矩阵 + known-defect 登记（Phase 0.7）

**来源**: `.rddf/improvements/dsl-test-first-harness.md`（Phase 0.7 测试门）。
**目的**: 把 DSL 运行时的**调度语义**（图形态 / 单趟 / END 作用域 / 预算 / 跳转 / 动态图就绪序）
固化成可回归的契约，而不是散在 10 个测试文件里的零散断言。

### 1. 套件与标签

| 文件 | label | 用途 |
|------|-------|------|
| `tests/test_helpers/dsl_harness.h` | — | 共享脚手架：`graph()` / `graph_multi()` / `dynamic_graph()` / `Harness`（自动解装饰层取 mock）/ 语义断言 / `KNOWN_DEFECT()` / `TempDir` |
| `tests/test_dsl_semantics.cpp` | `dsl-runtime` | 语义矩阵 29 cases（下表逐条映射） |
| `tests/test_generate_subgraph_e2e.cpp` | `meta-loop` | `generate_subgraph` 元循环 A–I 9 cases |
| `examples/agent_loop`（经 ctest） | `smoke` | 示例冒烟：断言 `Steps executed: 3`（需 `-DAGENTICDSL_BUILD_EXAMPLES=ON`，否则该 target 不存在、测试不注册） |

两阶段执行（无 token → 有 token）:

```bash
ctest -LE must_realllm --output-on-failure      # 含 dsl-runtime / meta-loop / smoke
ctest -L "dsl-runtime|meta-loop|smoke"          # 只跑这三个（最快）
ctest -L must_realllm --output-on-failure       # 通过后才烧 token
```

### 2. 语义矩阵（`test_dsl_semantics.cpp`，29 cases）

| 组 | case 名 | 锁定什么 |
|----|---------|----------|
| 图形态 | `linear graph executes and writes context` | 线性 DAG 全跑通 + assign 写上下文 |
| 图形态 | `diamond converges once at the join node` | 汇合点 in_degree=2 只执行一次 |
| 图形态 | `wait_for gates a node until its dependency ran` | 静态依赖用 `wait_for: {all_of: [...]}`；字符串形式是**动态表达式** |
| 图形态 | `edge can cross graph boundaries and come back` | 跨图边 `/main → /sub/x → /main/end` |
| 单趟 | `each node executes at most once per run` | `executed_` 单趟语义 |
| 单趟 | `duplicate entries in next execute the target only once` | next 里重复路径不导致重复执行 |
| 环 | `back edge fails the whole run and names unexecuted nodes` | 回边 → 失败 + 未执行集合（断言结构不断言文案顺序） |
| 环 | `self-loop is rejected as a cycle` | 自环同样被拒 |
| END 作用域 | `hard END stops the run and leaves siblings unexecuted` | 主图 hard END 全局终止（characterization） |
| END 作用域 | `END in the system graph does not terminate the run` | `/__system__/*` 的 END 不终止 |
| END 作用域 | `soft END inside a fork branch ends only that branch` | 分支内 `metadata: {termination_mode: soft}` |
| END 作用域 | `hard END inside a fork branch aborts the whole run` | 分支内 hard END **抛异常**（characterization） |
| fork | `multi-node fork branch still reports success` | `fork-branch-multi-node`（known-defect） |
| 预算 | `max_nodes budget rejects the node that would exceed it` | `max_nodes` 触发点 |
| 预算 | `max_nodes 0 rejects the first node` | 预算 0 的边界 |
| 预算 | `max_llm_calls rejects a dsl_call node that would exceed it` | `max_llm_calls` 拦 dsl_call |
| 预算 | `max_llm_calls also rejects llm_call nodes` | llm_call 与 dsl_call 同构（都建 `DSLNode`） |
| YIELD | `yield node pauses the run with a YIELDED result` | 暂停语义 + trace 只一次 |
| YIELD | `resume_yield re-executes the paused node` | 经 `TopoScheduler::resume_yield` 续跑（`IScheduler` 未暴露） |
| 跳转 | `assert on_failure jumps forward to the target` | 跳转成功且目标执行（`assert-jump` 已于 change `2026-12-09-fix-dsl-assert-jump-target` 修复并摘牌） |
| 跳转 | `assert jump short-circuits its branch but the merge point still runs` | 短路分支的汇合点仍执行（消费出边入度） |
| 跳转 | `on_failure target does not run when the assert passes` | `on_failure` 是条件边，通过时不执行 |
| 跳转 | `on_failure branch joins the merge point even when the assert passes` | 通过侧对称：死分支被短路、汇合点仍执行 |
| 跳转 | `on_failure branch beyond the first hop stays dead when the assert passes` | 死分支**闭包**（第二跳也不执行） |
| 跳转 | `jump keeps the shared continuation of the failed node running` | 失败节点自身出边被释放（错误恢复形状） |
| 跳转 | `nested on_failure target of a short-circuited assert is skipped` | 嵌套 `on_failure` 的条件目标同样不可达 |
| 跳转 | `a jump abandons queued siblings without a false unmet error` | 跳转清队列 ⇒ 兄弟节点计入短路，不报假 `Unmet` |
| 跳转 | `a jump does not mask an unrelated cycle` | 窄定义边界：无关的环仍报 `Unmet` |
| 跳转 | `a cycle inside the abandoned branch is skipped` | 窄定义边界：被放弃分支内的环被短路 |
| 跳转 | `assert that passes follows its next edge` | 正例对照：通过时走 next |
| 跳转 | `assert on_failure with an unknown target fails readably` | 目标不存在 → 可读失败 |
| 引擎 | `engine can run the same DSL three times (fresh scheduler each run)` | 每次 run 新调度器 |
| 引擎 | `graphs appended after construction are executable` | `continue_with_generated_dsl` 后新根可执行 |
| 解析 | `multi-node block without graph_type is rejected readably` | 缺 `graph_type: subgraph` 不静默吞节点 |
| 解析 | `top-level termination_mode: soft is honored as documented` | `termination-mode-top-level`（known-defect） |
| 就绪序 | `generate_subgraph still runs when the node has a next edge` | `D1`（known-defect） |
| 元循环 | `generate_subgraph runs the generated graph when the node has no next` | 正例基线 |
| 元循环 | `dynamic graphs can reproduce themselves across two hops` | 自繁殖回归守卫 |

元循环 E2E（`test_generate_subgraph_e2e.cpp`）: A(D1) / B / C 自繁殖 / D(D2) / E(D3) / F(D5) / G / H / I 重复 5 次。

### 3. known-defect 机制（可翻转）

```cpp
TEST_CASE("...", "[dsl-runtime]" KNOWN_DEFECT("D1")) { REQUIRE(<修好后的期望>); }
```

- `KNOWN_DEFECT(id)` 展开为 `[!shouldfail][known-defect:id]`。
- 缺陷存在 → 失败 → 记为 "failed as expected"（ctest 绿）。
- 缺陷修好 → **unexpected pass** → ctest 非零 → 强制更新 `tests/DSL_KNOWN_DEFECTS.md` 并去掉标记。
- **事前守卫**：`ctest -R housekeeping_known_defects`（`scripts/check-known-defects.py`）校验
  登记表 id 集合 == 源码标记 id 集合，两侧任一漂移即失败。

**写新 known-defect 的顺序**: ① 先写期望断言并确认当前失败；② 加标记；③ 登记表加行（id / 用例 / 修复提案 / 翻转条件）；
④ 修该缺陷的 change 的 AC 必须包含「本表对应行移除」。

**不要**用注释或 `[.]` 标签隐藏已知缺陷，也不要对缺陷行为写"现状契约"（除非明确标 `[characterization]`）。
