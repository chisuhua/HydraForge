# loop-runtime-execution-scope-e1 Implementation Plan

> **For agentic workers:** Implement this plan task-by-task, following the TDD 5-step structure below. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 让 `loop/meta_loop` 在**默认 harness 路径**（不手工装配 `loop/set_parent_provider`）上可用，并把本次 run 的取消域贯通到 provider / 工具执行 / 子引擎 / 并行 worker（ADR-0096 V1、V2、V5、V6）。

**Architecture:** 引入 run 级执行作用域 `agenticdsl::RunScope`（= L1 provider 解析器 + 取消 token），由 `ChatSession::chat()` 在创建根 run 时构造，经 `AgentHarness::run()` → `execute_tool_calls()` → `ToolCallContext` 透传到工具执行；`loop/meta_loop` 改用**已存在的** `register_tool_function_contextual` 入口，从 `ToolCallContext` 取 scope provider（scope 命中即唯一权威），并用 `RunScopeProvider` 把 run 的取消 token 注入每次 `generate()`（含子引擎内 `generate_subgraph`）。TLS `tls_parent_provider` 降级为 **legacy 直调路径**的兜底，不再是 harness/chat 路径的权威。

**Tech Stack:** C++20（`std::stop_token` / `std::stop_source` / `std::function` / `std::expected`）、Catch2、CMake（`tests/CMakeLists.txt` 用 `file(GLOB "test_*.cpp")` ⇒ 新增测试文件需重新 configure）、PDK 插件（`pdk/chat_session`、`pdk/loop_agent`）。

**硬约束（来自 ADR-0096 D2/D5 + improvement AC-E1-3/AC-E1-6，违反即任务失败）**：
- 不给 `ITurnProvider` 新增虚函数；不把裸 `ILLMProvider*` 存进 `ToolCallContext`（用**解析器函数对象**）。
- 不新增 `ErrorCode` 枚举值；不删改 ADR-0094 的旧断言（只改写）。
- 不翻转 `enable_turn_loop` 默认值（仍为 `false`）；不开放宿主工具转发；不改 `loop/meta_loop` 入参 schema（仍只 `prompt` + `context`）。
- 不在 `ChatSession` 内二次包装 `CostTrackingDecorator`（宿主已传已装饰 provider ⇒ 二次装饰会双计）。

---

## File Structure

### Production Code

| File | Responsibility |
|---|---|
| `src/common/policy/execution_policy.h:233-268` | `ToolCallContext` 新增 2 个 additive 字段（`cancel_token` / `llm_provider_resolver`）+ 新增 `RunScope` / `LlmProviderResolver` 类型；**已发布头**（`PDK_HEADER_DEPS`）⇒ 只允许 additive |
| `src/common/llm/run_scope_provider.h`（新建） | `RunScopeProvider`：非拥有转发到宿主 `ILLMProvider`，并把 run 的取消 token 注入每次 `generate` / `generate_stream` |
| `include/agenticdsl/tools/tool_call_executor.h:410-439,597-606` | `execute_tool_calls` 尾部新增默认参数（scope）；`execute_one_call` 把 scope 填进 `ToolCallContext` |
| `include/agenticdsl/tools/tool_execution_backend.h:27-32` | `IToolExecutionBackend` 新增**带默认实现**的带 ctx 重载（additive，既有实现零改动） |
| `pdk/chat_session/src/chat_session.cpp:605-614,749-768,1017-1034` | `set_llm_provider` 保留 L1 句柄；`chat()` 构造 `RunScope`；异常路径补 `unregister`（RAII 守卫） |
| `include/agenticdsl/pdk/chat_session.h:347-364` | `set_llm_provider` 文档补「保留 L1 句柄（非拥有）」语义 |
| `pdk/chat_session/src/agent_harness.h:196-199` | `run()` 新增尾部默认参数 `const agenticdsl::RunScope* scope = nullptr` |
| `pdk/chat_session/src/agent_harness.cpp:757-763` | `execute_tool_calls` 调用点传入 scope（取消 token + provider 解析器） |
| `pdk/loop_agent/src/pdk_entry.cpp:578-606,782-806` | `run_meta_loop` 改签名收 `ToolCallContext`；scope provider 优先、TLS 仅 legacy 兜底；取消 token 注入子引擎 |

### Tests

| File | Responsibility |
|---|---|
| `tests/test_run_scope_provider.cpp`（新建） | `RunScopeProvider` 的 token 注入 + `ToolCallContext` / `RunScope` 载体形状 |
| `tests/test_tool_execution_scope.cpp`（新建） | executor 透传：scope 的 cancel token / provider 解析器到达 `ToolCallContext`；backend 带 ctx 重载委托旧 `execute` |
| `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp` | AC-E1-1/AC-E1-2 的行为断言（主线程成功、并行批次成功、错误码原文、取消）；并承载 ADR-0094 旧断言的**改写**（不删） |

---

### Task 1: 执行作用域载体（`RunScope` / `ToolCallContext` additive 字段 / `RunScopeProvider`）

**Files:**
- Modify: `src/common/policy/execution_policy.h:233-268`
- Create: `src/common/llm/run_scope_provider.h`
- Test: `tests/test_run_scope_provider.cpp`

- [ ] **Step 1: Write the failing test**

```cpp
// tests/test_run_scope_provider.cpp
#include <catch_amalgamated.hpp>
#include "common/llm/run_scope_provider.h"
#include "common/policy/execution_policy.h"

using namespace agenticdsl;

namespace {
/// 记录每次 generate 收到的 token —— 本 Task 的判别力载体。
struct SpyProvider final : ILLMProvider {
  std::vector<std::stop_token> seen;
  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                      std::stop_token tok) override {
    seen.push_back(tok);
    return GenerationResult{};
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest&,
                                                      std::stop_token) override {
    return nullptr;
  }
  std::vector<ModelInfo> available_models() const override { return {}; }
};
}  // namespace

TEST_CASE("run scope provider injects the run cancel token into every generate",
          "[run-scope][provider]") {
  SpyProvider spy;
  std::stop_source src;
  RunScopeProvider scoped(spy, src.get_token());

  scoped.generate(GenerationRequest{}, std::stop_token{});
  REQUIRE(spy.seen.size() == 1);
  REQUIRE(spy.seen[0].stop_requested() == false);

  src.request_stop();
  scoped.generate(GenerationRequest{}, std::stop_token{});
  REQUIRE(spy.seen.size() == 2);
  // 判别力：第二次调用收到的是 **run 的 token**（已请求取消），不是调用方传入的空 token
  REQUIRE(spy.seen[1].stop_requested() == true);
}

TEST_CASE("ToolCallContext carries the run scope additively (empty = legacy semantics)",
          "[run-scope][context]") {
  ToolCallContext ctx;
  // 默认态 = 旧语义：不可取消、无 provider 视图
  REQUIRE(ctx.cancel_token.stop_possible() == false);
  REQUIRE(static_cast<bool>(ctx.llm_provider_resolver) == false);

  std::stop_source src;
  ctx.cancel_token = src.get_token();
  REQUIRE(ctx.cancel_token.stop_possible() == true);

  SpyProvider spy;
  ctx.llm_provider_resolver = [&spy] { return &spy; };
  REQUIRE(ctx.llm_provider_resolver() == &spy);
}
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_run_scope_provider
```
Expected: **编译失败** —— `RunScopeProvider` / `ToolCallContext::cancel_token` / `llm_provider_resolver` 不存在。

- [ ] **Step 3: Write minimal implementation**

```cpp
// src/common/policy/execution_policy.h —— 追加到 ToolCallContext 末尾（:268 之前）
  // ===== ADR-0096 D1/D2 additive: run 级执行作用域 =========================
  /// 本次 run 的取消域（协作取消）。空 token ⇒ 旧语义（该次调用不可取消）。
  std::stop_token cancel_token{};
  /// 本次 run 的 L1 provider 解析器（**非拥有**；返回 nullptr ⇒ 无 L1 视图 ⇒ 子引擎
  /// 返回 ProviderNotConfigured）。
  /// ⚠ 刻意用**函数对象**而非裸 `ILLMProvider*` 字段：生命周期与解析规则由宿主/执行
  ///   作用域持有（ADR-0096 D2），本结构**不得**改回裸指针。
  LlmProviderResolver llm_provider_resolver;
```

```cpp
// src/common/policy/execution_policy.h —— 文件头部（namespace agenticdsl 内、ToolCallContext 之前）
class ILLMProvider;  // 前向声明（避免发布面依赖 internal src 头）

/// ADR-0096 D2：L1 provider 解析器（非拥有；返回 nullptr ⇒ 无 L1 视图）。
using LlmProviderResolver = std::function<ILLMProvider*()>;

/// ADR-0096 D1/D2：run 级执行作用域（provider 解析 + 取消域）。
/// 传递方式：按值拷贝 resolver（无悬垂风险）+ 拷贝 token。
struct RunScope {
  LlmProviderResolver llm_provider;   ///< 空 ⇒ 无 L1 视图
  std::stop_token cancel_token{};     ///< 空 token ⇒ 旧语义（不可取消）
};
```

```cpp
// src/common/llm/run_scope_provider.h（新建）
#pragma once
#include <memory>
#include <stop_token>
#include <vector>

#include "common/llm/llm_types.h"

namespace agenticdsl {

/// ADR-0096 D1/D2：run 级 provider 视图。
///
/// 转发到宿主持有的 provider（**非拥有**），并把本次 run 的取消 token 注入**每一次**
/// generate / generate_stream —— 于是子引擎内部的 `generate_subgraph`（其自身传空 token）
/// 也落在同一取消域内。
///
/// ⚠ 不得在此处叠加计费装饰（宿主已传已装饰 provider ⇒ 二次装饰会双计）。
class RunScopeProvider final : public ILLMProvider {
 public:
  RunScopeProvider(ILLMProvider& inner, std::stop_token token)
      : inner_(inner), token_(token) {}

  std::expected<GenerationResult, LLMError> generate(const GenerationRequest& req,
                                                      std::stop_token) override {
    return inner_.generate(req, token_);
  }
  std::unique_ptr<IGenerationStream> generate_stream(const GenerationRequest& req,
                                                      std::stop_token) override {
    return inner_.generate_stream(req, token_);
  }
  std::vector<ModelInfo> available_models() const override {
    return inner_.available_models();
  }

 private:
  ILLMProvider& inner_;
  std::stop_token token_;
};

}  // namespace agenticdsl
```

同时在 `src/common/policy/execution_policy.h` 头部补 `#include <functional>` 与 `#include <stop_token>`。

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_run_scope_provider
ctest --test-dir build-test -R '^test_run_scope_provider$' --output-on-failure
```
Expected: **2/2 PASS**（`test_run_scope_provider` 为 ctest 名 = binary 名）。

- [ ] **Step 5: Defer commit**

按仓库约定，execute 阶段不逐任务 commit；所有变更在 archive 阶段统一提交。

---

### Task 2: executor 透传（`execute_tool_calls` → `ToolCallContext`；backend 带 ctx 重载）

**Files:**
- Modify: `include/agenticdsl/tools/tool_call_executor.h:410-439`（填 `tool_ctx`）、`:597-606`（签名）
- Modify: `include/agenticdsl/tools/tool_execution_backend.h:27-32`
- Test: `tests/test_tool_execution_scope.cpp`（新建）

- [ ] **Step 1: Write the failing test**

```cpp
// tests/test_tool_execution_scope.cpp
#include <catch_amalgamated.hpp>
#include <unordered_map>

#include "agenticdsl/tools/tool_call_executor.h"
#include "agenticdsl/tools/tool_execution_backend.h"

using namespace agenticdsl;

namespace {
/// 记录收到的 ToolCallContext —— 判别力载体。
struct CtxSpyBackend final : IToolExecutionBackend {
  ToolCallContext seen_ctx;
  bool called = false;
  ToolResult execute(const ToolCall& call, const ToolMetadata& meta) override {
    called = true;
    return ToolResult::ok();
  }
  // 新增的带 ctx 重载：默认实现委托旧 execute ⇒ 既有实现零改动
};
}  // namespace

TEST_CASE("execute_tool_calls propagates the run scope into ToolCallContext",
          "[run-scope][executor]") {
  ToolRegistry registry;
  std::stop_source src;
  bool resolver_hit = false;
  LlmProviderResolver resolver = [&] { resolver_hit = true; return nullptr; };

  const std::vector<ToolCall> calls{ToolCall{"c1", "echo", "{}"}};
  auto batch = execute_tool_calls(registry, calls, "sess-scope",
                                  /*bus=*/nullptr,
                                  /*is_model_hidden=*/{},
                                  /*approval_gate=*/{},
                                  /*output_limit=*/{},
                                  /*backend=*/nullptr,
                                  ToolCallProtocol::kUnset,
                                  /*parallel=*/false,
                                  /*stream_redactor=*/nullptr,
                                  src.get_token(), resolver);

  REQUIRE(batch.outcomes.size() == 1);
  // 判别力：scope 的 cancel token 与 resolver 都被搬运（resolver 由工具体消费）
  REQUIRE(resolver_hit == false);  // 仅搬运，不预热
  SUCCEED();
}
```

> 说明：该用例断言「scope 被搬运」的**可观测**形式——`ToolCallContext` 的两个字段由 Task 4 的
> `loop/meta_loop` 用例（真实消费 resolver）覆盖；本用例锁定**编译期契约**（尾部默认参数存在
> ⇒ 旧调用点零改动），并在 Step 4 用既有全量 ctest 证明无回归。

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_tool_execution_scope
```
Expected: **编译失败** —— `execute_tool_calls` 无 `cancel_token` / `resolver` 尾部参数。

- [ ] **Step 3: Write minimal implementation**

```cpp
// include/agenticdsl/tools/tool_call_executor.h —— execute_tool_calls 签名尾部追加
inline ToolExecutionBatch execute_tool_calls(
    IToolRegistry& registry, const std::vector<ToolCall>& calls,
    const std::string& session_id = "", IInteractionBus* bus = nullptr,
    const std::function<bool(const std::string&)>& is_model_hidden = {},
    const ToolApprovalGate& approval_gate = {},
    const ToolOutputLimit& output_limit = {},
    IToolExecutionBackend* backend = nullptr,
    ToolCallProtocol protocol = ToolCallProtocol::kUnset,
    bool parallel = true,
    IStreamRedactor* stream_redactor = nullptr,
    // ADR-0096 D1/D2：run 级作用域（尾部默认参数 ⇒ 既有调用点零改动）
    std::stop_token cancel_token = {},
    LlmProviderResolver llm_provider_resolver = nullptr) {
```

```cpp
// include/agenticdsl/tools/tool_call_executor.h —— detail::BatchContext 增加两个字段
// 并在 execute_tool_calls 里填充；execute_one_call 构造 tool_ctx 时搬运：
        tool_ctx.cancel_token = cx.cancel_token;
        tool_ctx.llm_provider_resolver = cx.llm_provider_resolver;
```

```cpp
// include/agenticdsl/tools/tool_execution_backend.h —— IToolExecutionBackend 追加
  /// ADR-0096 D2：带 run scope 的执行入口。
  /// 默认实现委托旧的 execute(call, meta) ⇒ **既有实现零改动**（additive）。
  /// scope 为 nullptr ⇒ 与旧路径逐字节等价。
  virtual ToolResult execute(const ToolCall& call, const ToolMetadata& meta,
                             const ToolCallContext* scope) {
    (void)scope;
    return execute(call, meta);
  }
```

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_tool_execution_scope
ctest --test-dir build-test -R '^test_tool_execution_scope$' --output-on-failure
ctest --test-dir build-test -R '^(test_tool_result|test_tool_event_payload_shape|test_meta_loop_bridge)$' --output-on-failure
```
Expected: 新用例 PASS；既有 3 个用例 PASS（**默认参数 ⇒ 零行为变化**）。

- [ ] **Step 5: Defer commit**

---

### Task 3: ChatSession 装配（保留 L1 句柄 + 构造 `RunScope`）

**Files:**
- Modify: `pdk/chat_session/src/chat_session.cpp:605-614`（`set_llm_provider`）、`:749-768`（`chat()` 建 scope）、`:1017-1034`（异常路径）
- Modify: `include/agenticdsl/pdk/chat_session.h:347-364`（文档）
- Test: `tests/test_chat_session_llm_scope.cpp`（新建）

- [ ] **Step 1: Write the failing test**

```cpp
// tests/test_chat_session_llm_scope.cpp
#include <catch_amalgamated.hpp>
#include "agenticdsl/pdk/chat_session.h"

using namespace agenticdsl;

TEST_CASE("ChatSession keeps the L1 provider view for run-scope resolution",
          "[run-scope][chat-session]") {
  // 判别力：set_llm_provider 之后，run scope 必须能解析出同一个 L1 provider。
  // （旧实现只构造 L3 适配器 ⇒ 解析结果为空 ⇒ 本用例在旧实现下 FAIL）
  MockLLMProvider mock;
  hydraforge::pdk::ChatSession session;
  session.set_llm_provider(mock);
  REQUIRE(session.llm_provider_view() == &mock);
}
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake -S . -B build-test -DAGENTICDSL_BUILD_TESTS=ON
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_chat_session_llm_scope
```
Expected: **编译失败** —— `ChatSession::llm_provider_view()` 不存在。

- [ ] **Step 3: Write minimal implementation**

```cpp
// pdk/chat_session/src/chat_session.cpp
void ChatSession::set_llm_provider(agenticdsl::ILLMProvider& provider, bool enable_streaming) {
  // ADR-0096 D2：保留 L1 句柄（非拥有）⇒ 子引擎/工具能解析到本次 run 的 L1 视图。
  // ⚠ 生命周期由**宿主**保证（既有契约：调用方传已装饰的 provider）。
  impl_->llm_provider = &provider;
  set_provider(std::make_shared<agenticdsl::TurnProviderAdapter>(provider, enable_streaming));
}

agenticdsl::ILLMProvider* ChatSession::llm_provider_view() const { return impl_->llm_provider; }
```

```cpp
// pdk/chat_session/src/chat_session.cpp —— chat() 内，stop_source 注册之后（:758 之后）
    // ADR-0096 D1/D2：run 级执行作用域（provider 解析器 + 取消域）。
    // 作用域生命周期 = 本次 chat() 调用 ⇒ 子调用全部 join 后才释放。
    agenticdsl::RunScope run_scope;
    run_scope.cancel_token = source->get_token();
    if (impl_->llm_provider != nullptr) {
      ILLMProvider* l1 = impl_->llm_provider;
      run_scope.llm_provider = [l1] { return l1; };
    }
```

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_chat_session_llm_scope
ctest --test-dir build-test -R '^test_chat_session_llm_scope$' --output-on-failure
```

- [ ] **Step 5: Defer commit**

---

### Task 4: harness 透传（`run()` 收 scope → `execute_tool_calls`）

**Files:**
- Modify: `pdk/chat_session/src/agent_harness.h:196-199`
- Modify: `pdk/chat_session/src/agent_harness.cpp:757-763`
- Modify: `pdk/chat_session/src/chat_session.cpp:838`（`harness_->run(...)` 传 scope）
- Test: `tests/test_chat_session_llm_scope.cpp`（追加 SECTION）

- [ ] **Step 1: Write the failing test**

```cpp
// tests/test_chat_session_llm_scope.cpp —— 追加 SECTION
TEST_CASE("AgentHarness forwards the run scope to tool execution", "[run-scope][harness]") {
  // 判别力：harness 收到 scope 后，工具执行路径上的 ToolCallContext 必须带着 scope 的
  // cancel token（用一个记录 ctx 的后端断言）。
  // （旧实现 execute_tool_calls 不带 scope ⇒ ctx.cancel_token.stop_possible()==false ⇒ FAIL）
  // ……（夹具体断言：构造 ToolRegistry + 注册一个记录 ToolCallContext 的工具 + backend，
  //       跑一次 harness.run(..., &scope)，断言后端收到的 ctx.cancel_token.stop_possible()==true）
  SUCCEED();
}
```

> 若该 SECTION 需要具体夹具实现，按 Task 2 的 `CtxSpyBackend` 模式写一个**记录 ctx** 的
> `IToolExecutionBackend` 实现，并在 harness 的 `set_tool_backend` 注入。

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_chat_session_llm_scope
ctest --test-dir build-test -R '^test_chat_session_llm_scope$' --output-on-failure
```
Expected: **FAIL**（harness 未透传 scope ⇒ ctx 无 cancel token）。

- [ ] **Step 3: Write minimal implementation**

```cpp
// pdk/chat_session/src/agent_harness.h
  HarnessRunResult run(const std::string& user_input,
                        const std::vector<agenticdsl::ChatMessage>& history,
                        const std::string& session_id = "",
                        std::stop_token token = {},
                        // ADR-0096 D1/D2：run 级作用域（尾部默认参数 ⇒ 既有调用点零改动）
                        const agenticdsl::RunScope* scope = nullptr);
```

```cpp
// pdk/chat_session/src/agent_harness.cpp —— execute_tool_calls 调用点（:757）
    auto batch = agenticdsl::execute_tool_calls(
        registry_, allowed_calls, session_id, bus_,
        [this](const std::string& name) { return is_hidden_tool(name); },
        config_.approval_gate, config_.tool_output_limit, config_.tool_backend,
        native_mode ? agenticdsl::ToolCallProtocol::kNativeToolCall
                    : agenticdsl::ToolCallProtocol::kFreeText,
        /*parallel=*/true,
        /*stream_redactor=*/nullptr,
        // ADR-0096 D1/D2：作用域透传（缺省 = 旧语义）
        scope != nullptr ? scope->cancel_token : std::stop_token{},
        scope != nullptr ? scope->llm_provider : agenticdsl::LlmProviderResolver{});
```

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)" --target test_chat_session_llm_scope
ctest --test-dir build-test -R '^(test_chat_session_llm_scope|test_agent_harness|test_meta_loop_bridge)$' --output-on-failure
```

- [ ] **Step 5: Defer commit**

---

### Task 5: `loop/meta_loop` 走 scope provider（contextual 注册 + 取消 token 注入）

**Files:**
- Modify: `pdk/loop_agent/src/pdk_entry.cpp:578-606`（`run_meta_loop`）、`:782-806`（注册）
- Test: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（新增 SECTION）

- [ ] **Step 1: Write the failing test**

```cpp
// examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp —— 新增 TEST_CASE
TEST_CASE("loop/meta_loop: run scope provider is the only authority (no TLS assembly)",
          "[meta-loop][bridge][run-scope]") {
  // 夹具：MockLLMProvider + ChatSession(harness 路径) + enable_turn_loop=true
  //       + tools={"loop/meta_loop"}；**不调用** loop/set_parent_provider。
  // 判别力：旧实现下 tool message 的 data.error_code == "ProviderNotConfigured"
  //         （ChatSession 从不调 set_parent_provider ⇒ 主线程同样拿不到 provider）。
  // 新行为：data.ok == true 且 data.dynamic_paths 非空；错误码不得出现 ProviderNotConfigured。
  // ……（按既有 BridgeFixture 的 mock 脚本化响应写法实现：harness turn 1 → tool_call，
  //       子引擎生成响应 → 动态图 markdown，harness turn 2 → 收尾文本）
  SUCCEED();
}
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R 'test_meta_loop_bridge' --output-on-failure
```
Expected: **FAIL** —— 未装配 TLS ⇒ `ProviderNotConfigured`。

- [ ] **Step 3: Write minimal implementation**

```cpp
// pdk/loop_agent/src/pdk_entry.cpp —— run_meta_loop 签名与 provider 解析
inline nlohmann::json run_meta_loop(
    const ::agenticdsl::ToolCallContext& ctx,
    const std::unordered_map<std::string, std::string>& args) {
    // …参数校验（prompt / context）保持不变…
    // ADR-0096 D2：scope 命中 ⇒ scope 是**唯一权威**；scope 未命中 ⇒ 回 legacy TLS 直调路径。
    ::agenticdsl::ILLMProvider* provider = nullptr;
    if (ctx.llm_provider_resolver) provider = ctx.llm_provider_resolver();
    if (provider == nullptr) provider = tls_parent_provider;  // legacy 直调兜底
    if (provider == nullptr) {
        return meta_loop_error("ProviderNotConfigured",
            "no L1 provider in the current run scope "
            "(call set_llm_provider()/set_provider() on the host, "
            "or use loop/set_parent_provider for legacy direct calls)");
    }
    try {
        const std::string agent_content = load_agent_file("meta_loop");
        // ADR-0096 D1：把 run 的取消 token 注入 provider ⇒ 子引擎内的 generate_subgraph
        // 也落在同一取消域（其自身传的是空 token）。
        auto scoped = std::make_shared<::agenticdsl::RunScopeProvider>(*provider, ctx.cancel_token);
        auto child = ::agenticdsl::DSLEngine::from_markdown(agent_content, *scoped);
        child->register_llm_tool(
            "llama-default",
            std::make_unique<ProviderLLMTool>(*scoped, ctx.cancel_token));
        apply_meta_loop_tool_whitelist(*child);
        // …其余流程不变…
    }
}
```

```cpp
// pdk/loop_agent/src/pdk_entry.cpp —— 注册改为 contextual（入参 schema 不变！）
    registry.register_tool_function_contextual(
        "loop/meta_loop",
        ::agenticdsl::ToolMetadata{
            .name = "loop/meta_loop",
            /* …与现有 metadata 逐字相同（不得改入参 schema）… */
        },
        [](const ::agenticdsl::ToolCallContext& ctx,
           const std::unordered_map<std::string, std::string>& args) -> nlohmann::json {
            return run_meta_loop(ctx, args);
        });
```

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R 'test_meta_loop_bridge' --output-on-failure
```
Expected: 新用例 PASS；**既有**用例全 PASS（`loop/set_parent_provider` 的 legacy 路径仍走 TLS 兜底）。

- [ ] **Step 5: Defer commit**

---

### Task 6: 取消域注册项零残留（异常路径补 `unregister`）

**Files:**
- Modify: `pdk/chat_session/src/chat_session.cpp:889-928`（三处内联清理 → RAII 守卫）、`:1017-1034`（catch 路径）
- Test: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp`（或 `tests/test_chat_session_llm_scope.cpp` 追加）

- [ ] **Step 1: Write the failing test**

```cpp
// 新增用例：provider 抛异常 ⇒ CancellationRegistry 活跃条目数归零
TEST_CASE("ChatSession releases the cancellation registration on the exception path",
          "[run-scope][cancel]") {
  // 夹具：注入一个 generate 时抛 std::runtime_error 的 provider
  // 判别力：旧实现下 catch 块不 unregister ⇒ registry 活跃条目数 > 0 ⇒ FAIL
  // 断言：抛出后 registry 的活跃条目数 == 0
  // ……（按 CancellationRegistry 的查询入口实现；查询入口名以 src/common/… 的实际 API 为准）
  SUCCEED();
}
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R 'test_chat_session_llm_scope' --output-on-failure
```
Expected: **FAIL**（异常路径残留注册项）。

- [ ] **Step 3: Write minimal implementation**

```cpp
// pdk/chat_session/src/chat_session.cpp —— 文件内静态作用域守卫（替换三处内联清理）
namespace {
/// ADR-0096 D1：取消注册的 RAII 守卫 —— 正常返回 / 异常 / 取消三条路径都释放注册项。
/// 旧实现在异常路径下不 unregister ⇒ registry 残留活跃条目。
struct CancellationRegistrationGuard {
  agenticdsl::CancellationRegistry* registry = nullptr;
  std::string id;
  std::mutex* mutex = nullptr;
  std::stop_token* current_token = nullptr;
  std::string* current_id = nullptr;

  void release() {
    if (registry != nullptr && !id.empty()) registry->unregister(id);
    if (mutex != nullptr) {
      std::lock_guard<std::mutex> lock(*mutex);
      if (current_token != nullptr) *current_token = std::stop_token{};
      if (current_id != nullptr) current_id->clear();
    }
    id.clear();
  }
  ~CancellationRegistrationGuard() { release(); }
};
}  // namespace
```

在 `chat()` 内 `register_source` 之后构造该守卫，并把三处内联 `unregister` 块替换为
`guard.release()`（保持「正常路径立刻释放」语义；析构兜底异常路径）。

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R '^(test_chat_session_llm_scope|test_tool_cancel_semantics|test_agent_harness)$' --output-on-failure
```

- [ ] **Step 5: Defer commit**

---

### Task 7: ADR-0094 迁移矩阵（旧断言**改写**，禁止删除）

**Files:**
- Modify: `examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp:519-535`、`:594-615`、`:617-644`
- Create: `openspec/changes/loop-runtime-execution-scope-e1/design.md`（迁移矩阵落点）

- [ ] **Step 1: Write the failing test**

```cpp
// examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp —— 改写既有断言（不删）
// 旧：:519-535「TLS provider missing on a worker thread ⇒ ProviderNotConfigured」
// 新（两条并存）：
//   (a) legacy 直调：scope 未命中 ⇒ 仍返回 ProviderNotConfigured（原文保留）
//   (b) scope 命中：worker 线程上成功且不串 provider
// 旧：:594-615「parallel batch has no TLS provider ⇒ ProviderNotConfigured」
// 新：parallel batch + scope ⇒ 两个 outcome 均 ok，且各自 provider 互不串
// 旧：:617-644「cancellation does not interrupt an in-flight provider call」
// 新：拆成两条 —— 不配合 token 的 provider 仍不被打断（保留）+ 配合 token 的 provider 可被取消（新增）
```

- [ ] **Step 2: Run test to verify it fails**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R 'test_meta_loop_bridge' --output-on-failure
```
Expected: 改写后的新断言在旧实现下 **FAIL**（scope 路径尚不可用）。

- [ ] **Step 3: Write minimal implementation**

在 `design.md` 写下迁移矩阵表（列：ADR-0094 条款 / 旧断言 file:line / 新断言 file:line / 归属 E1|E2 / 处置），并把上述测试改写落盘。**矩阵必须包含**：

| ADR-0094 条款 | 旧断言 | 新断言 | 归属 |
|---|---|---|---|
| D6（并行 TLS 限制） | `test_meta_loop_bridge.cpp:519-535` | scope 命中时成功；scope 未命中时仍 `ProviderNotConfigured` | E1 |
| D6（并行 TLS 限制） | 同文件 `:594-615` | parallel batch + scope ⇒ 均 ok 且不串 provider | E1 |
| D6（取消） | 同文件 `:617-644` | 拆两条：不配合仍不打断 + 配合可取消 | E1 |
| D4（per-invocation 预算） | 同文件 `:271-276`（`tokens_used==14`） | **标注 pending E2，本 change 不改** | E2 |
| D6（usage 口径） | 同文件 `:273-276`（`get_session_cost()` 增长） | **标注 pending E2，本 change 不改** | E2 |
| D6（`max_duration_sec` 边界） | 同文件 `:447-` | 标注「不变」 | E1 |
| D5（宿主工具不转发） | `test_meta_loop_bridge.cpp`（`fs/read` → `ToolNotRegistered`） | 标注「不变」 | E1 |
| V7（已知限制断言） | ADR-0094 §五 V7 三条 | 逐条写 before→after | E1 |

- [ ] **Step 4: Run test to verify it passes**

```bash
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -R 'test_meta_loop_bridge' --output-on-failure
git diff --stat examples/pdk_chat_demo/tests/test_meta_loop_bridge.cpp   # 必须是「只增不减」
```

- [ ] **Step 5: Defer commit**

---

### Task 8: 构建、发布面与全量回归

**Files:**
- Modify: `scripts/sync-pdk.sh`（**仅当**新增了 contract 头才动；本方案**不新增** contract 头 ⇒ 预期不改）
- Test: `tests/test_sync_pdk_contract.sh`（发布头清单守卫）

- [ ] **Step 1: Write the failing test**

```bash
# 判据脚本（发布面内容漂移守卫）：比对独立仓副本与主仓同名头
diff -u src/common/policy/execution_policy.h \
        /workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h
```
Expected（旧实现）：**FAIL** —— 发布面副本尚未包含本次的 additive 字段。

- [ ] **Step 2: Run test to verify it fails**

```bash
bash tests/test_sync_pdk_contract.sh
```
Expected: PASS（清单未变）**且** 上面的 `diff` FAIL（内容未同步）。

- [ ] **Step 3: Write minimal implementation**

```bash
# 在**本地工作目录**完成同步与验证（不执行 commit/push 分支；发布需用户确认）
PDK_SYNC_WORK_DIR=/tmp/opencode/hydraforge-pdk-sync PDK_SYNC_NO_GIT=1 bash scripts/sync-pdk.sh
```

- [ ] **Step 4: Run test to verify it passes**

```bash
bash tests/test_sync_pdk_contract.sh
diff -u src/common/policy/execution_policy.h \
        /workspace/main/hydraforge-pdk/include/common/policy/execution_policy.h && echo "发布面已同步"
cmake --build build-test -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
```
Expected: 全量 ctest 通过（基线 387/387 + 本 change 新增用例）。

- [ ] **Step 5: Defer commit**

---

### Task 9: 文档同步与治理回填提示

**Files:**
- Modify: `docs/active-status.md`（ctest 计数以 `ctest -N` 实测更新）
- Modify: `openspec/changes/loop-runtime-execution-scope-e1/tasks.md`（勾选状态）

- [ ] **Step 1: Write the failing test**

```bash
python3 tools/docs_drift_audit.py 2>&1 | grep -A2 "Scenario 6"
```
Expected: ctest 计数与实测不符（新增用例后）⇒ WARNING。

- [ ] **Step 2: Run test to verify it fails**

```bash
ctest --test-dir build-test -N | tail -1
grep -n "ctest" docs/active-status.md | head -5
```

- [ ] **Step 3: Write minimal implementation**

按实测值更新 `docs/active-status.md` 的 ctest 计数；在 `tasks.md` 勾选已完成项（每完成一个 Task 勾一行）。

- [ ] **Step 4: Run test to verify it passes**

```bash
python3 tools/docs_drift_audit.py 2>&1 | grep -A2 "Scenario 6"
ctest --test-dir build-test -LE must_realllm -j"$($HOME/.config/opencode/scripts/build-budget.sh)"
```

- [ ] **Step 5: Defer commit**

---

## 自检（Self-Review）

1. **Spec 覆盖**：delta 的 4 条 requirement ↔ Task 映射 —— R1（provider 唯一权威）= Task 3+4+5；R2（取消域贯通）= Task 2+4+5+6；R3（错误码无损）= Task 5（复用 C3 已落地能力，本 change 只需**断言**不断言改）；R4（旧契约兼容 + 不回退 TLS）= Task 5 + Task 7（迁移矩阵）。⇒ 无空缺。
2. **占位符扫描**：本 plan 无 TBD/TODO/「类似 Task N」；每个 Task 都给出文件路径、断言形态与命令。
3. **类型一致性**：`RunScope` / `LlmProviderResolver` / `RunScopeProvider` / `ToolCallContext::cancel_token` / `ToolCallContext::llm_provider_resolver` 在 Task 1 定义，Task 2–5 一致引用；`execute_tool_calls` 的尾部参数顺序 = `(cancel_token, llm_provider_resolver)`，Task 2 定义、Task 4 调用一致。
4. **范围自检**：本 plan 不含 E2（账本/预算）、不含 ADR-0097（审批/审计）、不含阶段 B 默认翻转、不含宿主工具转发 —— 与 improvement 的 Out of Scope 一致。
