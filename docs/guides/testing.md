# 测试手册（testing guide）

**定位**: `docs/GOVERNANCE.md` §1.5 分析层 / 操作手册。
本文件的正文于 **2026-12-13 从根 `AGENTS.md` 逐字迁入**（治理第 3 期）：
`## REAL LLM TESTING`（143 行）+ `## FULL REGRESSION TEST FLOW`（223 行）。

**为什么迁出**: 根 `AGENTS.md` 是 agent 运行时契约，操作手册属于按需查阅的独立文档。
形态由 `tools/check_agents_md_shape.py` 守卫（行数 ratchet 只减不增）。

**相关**: `tests/AGENTS.md` §REAL-LLM TEST PATTERNS（测试目录专属细节）、
`src/common/llm/AGENTS.md` §CLOUD ADAPTER 陷阱（provider 侧实测坑）。

---

## REAL LLM TESTING（用 `DEEPSEEK_API_KEY` 跑真实 LLM 集成测试）

**沉淀时间**: 2026-09-08（real-llm-core-coverage Phase 0 ship）+ 2026-09-21（CI 收敛后正式登记）.
**目的**: 给"需要真实 LLM 命中才能验证"的测试提供统一入口 —— CI 上默认跳过，本地一键开启。

### 1. 环境变量真值表（项目级 helper 行为）

测试代码 **不应**直接 `getenv("DEEPSEEK_API_KEY")`。统一通过 `tests/test_helpers/real_llm_env.h`（core 测试树，namespace `agenticdsl::test`）/ `examples/pdk_chat_demo/tests/test_helpers/real_llm_env.h`（examples 树，namespace `pdk_chat_demo::testing`）的两个 helper：

| 触发条件 | helper 行为 | 测试应做 |
|---|---|---|
| `HYDRAFORGE_SKIP_REAL_LLM=1` | `require_real_llm_env()` 静默 return | 主体内调 `real_llm_env_skipped()` → `SUCCEED(...) + return`，不要构造空 api_key 的 provider |
| `HYDRAFORGE_REAL_LLM_PROVIDER=<deepseek\|minimax\|minimax-cn\|opencode-go\|qwen>` | 显式选中该 provider；**缺对应 key 即解析失败，不回退**（minimax-cn 走 minimaxi OpenAI 兼容端点，模型 `MiniMax-M3.1-Flash`；opencode-go 需 `OPENCODE_GO_KEY`，网关 `https://opencode.ai` + `/inference/go/openai/v1/chat/completions`，自动带 `x-opencode-session` + `User-Agent`，不进隐式链） | 想跑哪家就显式指定（多家 key 同时存在时唯一可靠手段） |
| `DEEPSEEK_API_KEY` 已设置（非空） | `provider == "deepseek"` | 正常跑测试 |
| `MINIMAX_API_KEY` 已设置（非空） | `provider == "minimax"`（`minimax-cn` 同配置：`https://api.minimaxi.com` + `/v1/chat/completions`，模型 `MiniMax-M3.1-Flash`；对齐 `~/.config/opencode/opencode.jsonc` 的 `minimax-cn-openai`） | 正常跑测试 |
| `DASHSCOPE_API_KEY` 已设置（非空） | **仅配合** `HYDRAFORGE_REAL_LLM_PROVIDER=qwen` 生效（模型 `qwen-plus`，DashScope OpenAI 兼容端点）；**不进隐式链** | 想用 qwen 必须显式 opt-in |
| 以上都没命中 | `FAIL("real LLM env required: set DEEPSEEK_API_KEY or MINIMAX_API_KEY, or set HYDRAFORGE_REAL_LLM_PROVIDER=qwen with DASHSCOPE_API_KEY ...")` | Catch2 标记当前 TEST_CASE 为 FAIL |

**优先级**: `HYDRAFORGE_SKIP_REAL_LLM=1` > `HYDRAFORGE_REAL_LLM_PROVIDER`（显式，缺 key 不回退） > `DEEPSEEK_API_KEY` > `MINIMAX_API_KEY` > 硬失败。

**为什么需要显式 override**（2026-11-30）：隐式链只能表达「有没有 key」，表达不了「现在该用哪家」——
账户可用性与 key 是否存在无关（实测：DeepSeek key 在但余额为负 ⇒ 402，同机 DashScope 可用）。
`resolve_real_llm_env()` 把这些判断暴露成**可断言的值**（`ok` / `provider` / `error`），
测试不必靠 Catch2 `FAIL` 才能验证解析逻辑。

**为什么 qwen 不进隐式链**：既有 12 个 `must_realllm` binary 是对着 deepseek 调校的
（例：已软停用的 `PlanExecuteLoop` verify 阶段依赖模型输出形态）。把 qwen 塞进隐式链会让
「只有 DashScope」的机器**静默换 provider 跑这些测试** ⇒ 失败看起来像回归。换家必须是显式选择。
实测：`HYDRAFORGE_REAL_LLM_PROVIDER=qwen ctest -L must_realllm` ⇒ 13 个 binary 中 8 通过；
5 个失败里 4 个是 examples 树（其 frozen helper 不认 override ⇒ 仍走 DeepSeek/402），
1 个是 `test_plan_execute_realllm`（verify 阶段与模型输出耦合）—— 均为**既有环境/耦合**问题，非本报改动引入。

### 2. 本地一键开启（开发者日常）

```bash
# 1. 拿到 DeepSeek API key（OpenAI 兼容协议, sk-...）
export DEEPSEEK_API_KEY=sk-...

# 2. 构建（与日常无差异）
cmake -S . -B build -DAGENTICDSL_BUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)

# 3. 跑全部 real LLM 测试（Catch2 tag: [realllm]）
cd build && ctest --output-on-failure -R 'realllm|real_llm|reallm'

# 或直接跑单 binary（更细粒度 debug）
./build/tests/test_react_loop_real_llm
./build/tests/test_plan_execute_realllm
./build/tests/test_cost_tracking_decorator
```

> **零 key 也能跑**: 不设任何 env 时，`HYDRAFORGE_SKIP_REAL_LLM=1` 让 helper 静默 return → real LLM 测试通过 SUCCEED 短路退出。CI 默认就是这种状态。

### 3. CI 默认行为（关键约束）

CI 工作流（`.github/workflows/ci.yml`）**不**持有真实 API key，因此：

1. **`HYDRAFORGE_SKIP_REAL_LLM=1` 必须 export**，否则 helper 走到硬失败分支 → `[realllm]` 测试全 FAIL → ctest 红。
2. real LLM 测试在 CI 上是 **SUCCEED 短路**（不是真"通过"，是"主动跳过"）。任何对真实 LLM 行为的契约断言在 CI 上不会被验证。
3. **关键契约必须配 Recording Provider 守卫**（见 §5），否则 CI 跳过时无任何防护。
4. **不要在 CI yaml 里硬编码 API key**，即使 secret 也不行 — helper 设计的语义就是"本地验真 → CI 守护代码契约"。

### 4. 标准测试模板

```cpp
#include "test_helpers/real_llm_env.h"   // 或 examples/.../test_helpers/real_llm_env.h

TEST_CASE("...real LLM test...", "[realllm]") {
  agenticdsl::test::require_real_llm_env();        // ① 硬门槛 + skip 短路

  if (agenticdsl::test::real_llm_env_skipped()) {  // ② CI 短路
    SUCCEED("skipped: HYDRAFORGE_SKIP_REAL_LLM=1");
    return;
  }

  // ③ 本地真有 key 时才走到这里
  auto cfg = agenticdsl::test::real_llm_config();
  auto provider = agenticdsl::test::real_llm_provider();
  // ... 真实测试 body ...
}
```

**核心规则**:
- ① 不可省（保证 env 行为统一）
- ② 不可省（否则 skip=1 时空 api_key 构造 provider → generate 失败 → 测试误 FAIL → CI 必红）
- ③ 永远假设 key 已注入，不要再次检查

**namespace 别名**:
- core 测试树（`tests/*.cpp`）→ `agenticdsl::test::require_real_llm_env()`
- examples 测试树（`examples/pdk_chat_demo/tests/*.cpp`）→ `pdk_chat_demo::testing::require_real_llm_env()`（双 helper 并行维护，per AGENTS.md 治理层 模式 #5）

### 5. Recording Provider 回归守卫（CI 真正防护层）

测试**生产代码传入 provider 的参数契约**（如 `react_once` 是否传空 `params.model`）时，不要只靠真实 LLM 测试 —— CI 上永远被短路。必须配 **Recording Provider**：

```cpp
class RecordingLLMProvider : public ILLMProvider {
 public:
  std::string last_model;
  int generate_calls = 0;
  Result<GenerationResult, LLMError> generate(
      const GenerationRequest& req, std::stop_token) override {
    last_model = req.params.model;
    ++generate_calls;
    return Result::success(result_);
  }
  // ... generate_stream / available_models ...
};

TEST_CASE("react_once forwards model name", "[contract][realllm-guard]") {
  RecordingLLMProvider rec;
  rec.result_ = GenerationResult{...};
  // 注入经 CostTrackingDecorator 包装的链（保持生产路径一致）
  engine.set_llm_provider(decorate_provider(&rec, ...));

  engine.run("some prompt");

  // 真实契约: model 非空（生产代码 bug 历史教训: 默认 "gpt-4o-mini"
  // 遮蔽真实配置 → cloud provider server 拒绝）
  REQUIRE_FALSE(rec.last_model.empty());
  REQUIRE(rec.generate_calls == 1);
}
```

**不需要 API key**，CI 永远 PASS。**这是 CI 上唯一真正守护生产契约的层**。

### 6. 已知陷阱（写测试前先读）

1. **`LLMParams::model` 默认 `"gpt-4o-mini"`**（非空）—— handler 漏传 model 时默认值会遮蔽真实配置，server 拒绝（实测 message: `"you passed gpt-4o-mini"`）。修复: handler 显式 `req.params.model = model_name` 或 `.clear()`（仅当 factory 自行填）。跟进 change: `fix-generation-request-model-default`。
2. **DeepSeek `deepseek-v4-flash` 模型名触发 reasoning mode**（`response.reasoning_content` 耗光所有 token，`response.content` 永远 `""`）。**helper 已默认用 `deepseek-chat` 别名**（映射到同一 v4-flash 引擎但不触发 reasoning）—— 不要手动覆盖成 `deepseek-v4-flash`。
3. **Catch2 `SKIP(msg)` 在 `std::jthread` + `InMemoryBus` + `shared_ptr` 测试中卡死**：SKIP 抛 `SkipException` 打乱 RAII 析构路径 → dispatch_thread/jthread 析构 hang → SIGABRT。**用 `WARN(...) + SUCCEED(...) + return;` 替代**（见 `tests/AGENTS.md` 模式 #3）。
4. **CI 上必须 export `HYDRAFORGE_SKIP_REAL_LLM=1`**，否则所有 `[realllm]` 测试硬失败 → ctest 红 → 阻塞 PR merge。这是新增 real LLM 测试时最容易踩的坑（helper 默认走硬失败路径）。
5. **不要把 `api_key` log 到任何日志/事件 payload**：helper 内部绝不 log，`ToolResult::meta` JSON 也只填 env name（`api_key_env = "DEEPSEEK_API_KEY"`），不填 key 值。详见 ADR-0068 §3.1.

### 7. 相关文档

- `tests/AGENTS.md` §REAL-LLM TEST PATTERNS — 测试目录专属细节（helper 三态分离 + Recording Provider + Catch2 SKIP 陷阱 + CMake target 命名）
- `tests/test_helpers/real_llm_env.h` — 项目级 helper 实现（`agenticdsl::test` namespace）
- `examples/pdk_chat_demo/tests/test_helpers/real_llm_env.h` — examples 树副本（`pdk_chat_demo::testing` namespace，双维护）
- `examples/pdk_chat_demo/README.md` §真实 LLM 模式 — demo binary 启动方式
- `openspec/changes/archive/chat-real-llm-coverage/` + `archive/real-llm-core-coverage/` (2 archived) + `2026-09-18-chat-real-llm-coverage-phase-h/` (active) — 3 阶段 ship 记录
- ADR-0068 §3.1 — api_key 不入日志的协议

## FULL REGRESSION TEST FLOW（完整回归测试流程）

**沉淀时间**: 2026-09-29（must_realllm 强制真 LLM 验证改造后新增, commit `a21c92e` + `a904a5a`）。
**目的**: 后续会话 / 新 maintainer 接手项目时, 一目了然知道**该跑什么测试 / 什么顺序 / 什么期望 / 失败如何处理** —— 避免"不知道有没有真 LLM 路径被默默跳过"或"token 浪费"。

### 0. 决策树

```
我需要做的测试是什么?
├── 纯单元测试 / 算法验证 / 状态机 (无 LLM)        → 阶段 1
├── 真实 LLM 调用 (DEEPSEEK_API_KEY 或 MINIMAX_API_KEY) → 阶段 2
├── L2 reference example (pdk_chat_demo_evolution)      → 阶段 3 (可选)
├── Sanitizer (ASan / TSan)                              → 阶段 4 (CI 自动)
└── 全量回归 ship gate                                  → 阶段 5
```

### 1. 阶段 1: 单元测试 mock 回归（必跑, 快速, ~2s）

```bash
cd /workspace/project/HydraForge

# 核心 tree (98 个 binary / 167 个 ctest / Total Tests: 266)
ctest --test-dir build -LE must_realllm --output-on-failure

# examples tree (pdk_chat_demo, ~50 个 binary, 含 mock e2e)
ctest --test-dir build/examples/pdk_chat_demo/tests -LE must_realllm --output-on-failure

# examples tree (pdk_chat_demo_evolution, 10 binary, 含 L2 evolution)
ctest --test-dir build/examples/pdk_chat_demo_evolution/tests -LE must_realllm --output-on-failure
```

**预期**: `100% tests passed, 0 tests failed out of N` 在每个 tree
**耗时**: 1-3s (本地) / 30-60s (CI)
**失败如何处理**: 单 test FAIL → 修代码, 不改 helper；多 test FAIL → 看是不是某次 commit 引入了 regression (git bisect)

### 2. 阶段 2: must_realllm 真实 LLM 回归（消耗 token, ~120s）

**前置条件**: `DEEPSEEK_API_KEY` 已设置且账户余额 > 0（或 `MINIMAX_API_KEY` —— `minimax-cn` OpenAI 兼容端点 `https://api.minimaxi.com/v1/chat/completions`、模型 `MiniMax-M3.1-Flash`；或 `HYDRAFORGE_REAL_LLM_PROVIDER=opencode-go` + `OPENCODE_GO_KEY`）

```bash
# 必须先跑阶段 1 通过! 阶段 1 失败时不要进入阶段 2 (token 浪费)
ctest --test-dir build -LE must_realllm --output-on-failure || exit 1

# 阶段 2: 核心 tree (5 个 must_realllm binary)
ctest --test-dir build -L must_realllm --output-on-failure

# 阶段 2: examples tree (4 个 e2e_real_llm binary, 独立 CTest scope)
ctest --test-dir build/examples/pdk_chat_demo/tests -L must_realllm --output-on-failure
```

**预期**: `10/10 PASS`（test_e2e_real_llm ChatSession case 已 ship in `2026-09-30-fix-chatsession-empty-llm-response`；原 "PluginLoader whitelist" 标签经审计修正为 "F1 V2 residual"）
**耗时**: ~120s (核心) + ~30s (examples)
**失败如何处理**:
- `Insufficient Balance` → 充值 API key 后重跑
- `AuthenticationError` → key 无效, 检查 env
- `NetworkError` → 网络问题, 重试
- `parse failed` / `tool_call rejected` → **代码 bug**, 必须修复 (real LLM 才能发现)
- `must_realllm test FAIL 但 mock PASS` → **典型的 production bug**, 高优先级 (per `§REVERSE INDICATOR RULE` 段)

### 3. 阶段 3: L2 reference example 回归（可选, ~5s）

```bash
# L2 evolution 测试 (per l2-evolution label)
ctest --test-dir build -L l2-evolution --output-on-failure

# L2 example binary (pdk_chat_demo_evolution, 10 binaries)
ctest --test-dir build/examples/pdk_chat_demo_evolution/tests --output-on-failure
```

**预期**: `9/9 + 9/9 = 18/18 PASS`（per audit `2026-09-29-harness-self-evolution-rsi-audit` 验证）
**耗时**: 5-10s
**HERMETIC_HOME**: 这些测试**自动**用 `setup_hermetic_home()` 创建 tmp 目录 (per `test_hermetic_home.cpp`), **不会污染** 真实 `~/.hydraforge/`

### 4. 阶段 4: Sanitizer（CI 自动跑, 本地按需）

```bash
# ASan 模式 (per CMakePresets.json: asan preset)
cmake --preset asan -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-asan -j$(nproc)
ctest --test-dir build-asan -LE must_realllm --output-on-failure

# TSan 模式
cmake --preset tsan -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-tsan -j$(nproc)
ctest --test-dir build-tsan -LE must_realllm --output-on-failure
```

**预期**: ASan 100% PASS (无内存泄漏 / use-after-free); TSan 100% PASS (无 data race)
**已知 baseline 不通过**: `test_skill_interpreter 7.S29-1` (per AGENTS.md §Reverse Indicator Rule TSan baseline, 单独跑 PASS)
**失败如何处理**: 数据竞争 → 用 ThreadSanitizer report 定位; 内存错误 → 用 AddressSanitizer + gdb

### 5. 阶段 5: ship gate 全量回归（commit 前必跑）

按 `AGENTS.md §Reverse Indicator Rule` 的"5 字段必须" 要求:

```bash
# 1. 单元测试 + mock
ctest --test-dir build -LE must_realllm --output-on-failure

# 2. must_realllm 真实 LLM (有 key 时)
ctest --test-dir build -L must_realllm --output-on-failure

# 3. L2 evolution (Hermetic Home 测试)
ctest --test-dir build -L l2-evolution --output-on-failure

# 4. ASan / TSan (CI 自动; 本地按需)
# ctest --test-dir build-asan -LE must_realllm
# ctest --test-dir build-tsan -LE must_realllm

# 5. tools/adr_lint.py + docs_drift_audit.py
python3 tools/adr_lint.py 2>&1 | tail -3       # 预期: "✓ 所有 ADR 通过 lint 检查"
python3 tools/docs_drift_audit.py 2>&1 | grep SUMMARY  # 预期: SUMMARY: N DRIFT, M WARNING (已知 3 + 1)

# 6. spec 基线（change 2026-12-09-spec-baseline-promotion）
#    「归档 change 的 spec delta MUST 提升为生效 spec」
rddf openspec baseline --quiet                  # 预期: 豁免 N 项 / 未豁免缺口 0 项
# 或 ctest -R housekeeping_spec_baseline

# 7. 提案状态面（change 2026-12-09-rddf-status-vocabulary）
python3 tools/check_rddf_status.py              # 预期: N 份 / 违规 0 项
python3 tools/gen-improvement-index.py --check  # 预期: OK: 索引与 N 份提案一致
# 或 ctest -R "housekeeping_rddf_status|housekeeping_improvement_index"

# 8. AGENTS.md / METHODOLOGY.md / audit 报告同步更新
git status --short  # 应该干净或只含本次 ship 范围
```

#### ⚠️ 两条引入 spec 相关的硬规则（2026-12-09）

1. **archive 与生效 spec MUST 同 commit**。
   `openspec archive` 会**更新 main specs**（`openspec/specs/<cap>/spec.md`）；
   `openspec/specs/` 自 2026-12-09 起**不再被 gitignore**（见 change `2026-12-09-spec-baseline-promotion`）。
   ⇒ 归档时**必须**让 spec 的改动落在**归档那个 commit** 里，不得漂到后续 commit
   （否则 `git bisect` 无法把 spec 与 change 对应起来）。
   ⇒ 归档动作**必须**用 `openspec archive`，**不得**手工 `git mv` 到 `archive/`
   （手工 `git mv` **不会触发 spec 提升** —— 这正是 281 个归档 delta 只有 28 个 capability
   有生效 spec 的根因）。
   ⇒ `--skip-specs` 仅允许用于**无 spec delta** 的 change；带 delta 却 skip 者，
   必须在 proposal 写明「该能力无生效 spec」+ 理由。

2. **引用 spec 作评审论据前 MUST 先验基线存在**。
   ```bash
   git ls-files openspec/specs | grep -c <capability>   # MUST ≥ 1
   ```
   - 结果为 **0** ⇒ 该能力**无生效 spec** ⇒ 新 change **只能写 `## ADDED Requirements`**，
     **MUST NOT** 写 `## MODIFIED Requirements`（基线不存在时 MODIFIED 的语义无从定义）。
   - 评审报告声称「spec 已规定 X」却验出 0 ⇒ 该论据 MUST 标为**伪前提**并从结论剔除。
     （本仓已实际发生：2026-12-07 critic 抓到一例，见 `tool-registry-read-safety` 的审查落盘 `5b536b87`。）
   - ⚠️ 生效 spec 只存在于**工作区**（未 tracked）⇒ 同样按「无基线」处理 —— 换机器即丢，不可作论据。

#### ⚠️ 提案状态面的两条硬规则（2026-12-09）

> 与上面两条**不是同一个面**：上面管 `openspec/specs/`（生效契约），这里管 `.rddf/improvements/`（提案状态）。
> 两条规则都有机械守卫：`ctest -R "housekeeping_rddf_status|housekeeping_improvement_index"`。

1. **归档 change 的同一 commit MUST 更新对应提案的 `## Status` 与索引**。
   ```bash
   python3 tools/gen-improvement-index.py   # 改完状态后重新生成索引
   python3 tools/check_rddf_status.py       # 词表/emoji 合规
   ```
   - 不得留到后续 commit（否则 `git bisect` 无法把状态与 change 对应起来）。
   - 状态行 MUST 恰好 1 行，token MUST ∈ 8 类白名单
     （`SHIPPED / PARTIAL / OPEN / BLOCKED / GATED / SUPERSEDED / CANCELLED / FUTURE-TRACKER`），
     emoji MUST 与词绑定；**原因写进括号，MUST NOT 造新 token**
     （`PARTIAL-SHIPPED` → `PARTIAL（partially shipped: …）`、`CLOSED`/`DESCOPED` → `CANCELLED（…）`）。
   - 词表唯一真源 = `tools/rddf_status.py`（生成器与守卫都从它取，**MUST NOT** 出现第二套口径）。

2. **`openspec/changes/` 下不得长期存在无出口的 change**（判定 + 处置）：
   | 情形 | 处置 |
   |---|---|
   | 已 ship 但没归档 | 转 improvement tracker（或直接 `openspec archive`） |
   | 已决定不做 | `openspec archive --yes`，并把对应提案标 `CANCELLED` |
   | cooling-off 过后 **30 天**无动作 | 标 `defer` 并移入 roadmap 附录 |
   > 30 天是「明显停滞」的下界：立项侧已有 24h cooling-off，出口侧再设 24h 会与「等作者裁决」冲突。


### 6. CTest Label 速查

| Label | 含义 | 命令 |
|-------|------|------|
| `must_realllm` | 必须真 LLM, skip=1 FAIL (强制验证) | `ctest -L must_realllm` |
| `realllm` | (旧 tag, 同 must_realllm 现在) | (已 deprecated, 见 METHODOLOGY §8) |
| `l2-evolution` | L2 reference example (hermetic home) | `ctest -L l2-evolution` |
| `live` | 需 AGENTICDSL_ENABLE_LIVE_TESTS=ON (默认 OFF) | 不用 |

**注册位置**: `tests/CMakeLists.txt` `add_catch_test()` 函数内部 (在 `add_test` 之后 set_tests_properties)
**注册规则**: Catch2 tag 在 TEST_CASE 内 (e.g. `[must_realllm]`); CTest label 在 CMakeLists (e.g. `LABELS "must_realllm"`)

### 7. 时间预算速查

| 阶段 | 本地耗时 | CI 耗时 | Token 成本 |
|------|---------|--------|-----------|
| 阶段 1 (mock) | 2-5s | 30-60s | 0 |
| 阶段 2 (must_realllm) | 60-180s | 5-15min | 10-50 calls |
| 阶段 3 (L2 evolution) | 5-10s | 30-60s | 0 |
| 阶段 4 (sanitizer) | 30-60s | 5-10min | 0 |
| **总计** | ~3 min | ~30 min | ~10-50 LLM calls |

### 8. 失败决策树

```
阶段 1 FAIL?
├── 单个 test → 修代码, 重跑该 test (ctest -R <name>)
├── 多个 test 同模块 → 看 git log 最近改动
└── 全部 test FAIL → 检查 build 环境 / ctest 配置

阶段 2 FAIL?
├── HTTP 402 Insufficient Balance → 充值 DEEPSEEK_API_KEY 后重跑
├── HTTP 401 Auth → DEEPSEEK_API_KEY 无效, 检查 env
├── NetworkError → 重试 (可能是 sandbox 网络抖动)
├── Parse/Schema error → **代码 bug**, 看 helper 字段 (must_realllm 改造目的就是发现此类)
└── 必须 FAIL 但 mock PASS → production bug, 高优先级

阶段 4 (sanitizer) FAIL?
├── TSan data race → 看 ThreadSanitizer report, 用 mutex / atomic 修复
├── ASan: heap-use-after-free / leak → 看 AddressSanitizer stack trace
└── 通常是 race condition / 生命周期 bug, 必须修
```

### 9. 治理链完整性

任何 ship 段**必须**按 `AGENTS.md §Reverse Indicator Rule` 5 字段 (`new_up` / `old_down` / `failure_traces` / `ablation` / `context_ids`) 填写 commit message. `failure_traces` 必须**精确**记录哪个 test 在哪个 commit 失败 (避免"看似通过实际是 mock"的虚假通过).
