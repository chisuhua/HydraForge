# 任务 — V8 能力位与 free_text fallback

> TDD 5 步：每步「先写会红的测试 → 最小实现 → 跑绿 → 回归 → 记录」。
> 本文件记录**实际执行顺序**（先做 RED 的判据在 §0 说明：V8 的三条判据依赖
> 「能力位未填 ⇒ fail-fast」这一新增行为，改前不存在「红」的基线 ⇒ 采用
> **统计/行为对照**口径：改前 `TurnRequest.tools` 在 incapable 场景下**非空**（能力位不存在，
> 一律走原生路径），改后为空且工具被真实执行）。

## 1. 公共 free_text 解析器（单一实现）

- [x] 1.1 新增 `include/agenticdsl/tools/free_text_tool_call.h`（`FreeTextToolCall` + 解析函数声明）
- [x] 1.2 新增 `src/common/tools/free_text_tool_call.cpp`（L1 JSON / L2 XML / L3 自然语言三级 fallback，
      语义与迁移前的 `parse_react_decision` 逐字一致）
- [x] 1.3 `CMakeLists.txt`：`src/common/tools/free_text_tool_call.cpp` 进 `agenticdsl_common`
- [x] 1.4 `pdk/loop_agent/src/pdk_entry.cpp`：`parse_react_decision` 改为委托公共实现
      （输出形状 `final` / `action_tool` / `action_args` / `response` 不变）

## 2. 能力位（装配期布尔）

- [x] 2.1 `src/common/llm/llm_types.h`：新增 `native_tool_capability(能力表)`（唯一合法产生方式）
- [x] 2.2 `pdk/chat_session/src/agent_harness.h`：`HarnessConfig::supports_native_tool_calls`
      （`std::optional<bool>`）+ `AgentHarness::set_model_capabilities(...)`
- [x] 2.3 `pdk/chat_session/src/agent_harness.cpp`：`run()` 起点 fail-fast
      （错误信息含 `available_models`；发 `harness.run.error` / `error_code=CapabilityUnknown`）
- [x] 2.4 `include/agenticdsl/pdk/chat_session.h` + `chat_session.cpp`：
      公开入口 `set_model_capabilities(...)` + Impl 存储 + 转发
- [x] 2.5 `examples/pdk_chat_demo/main.cpp`：装配点读 `available_models()` 并填能力位

## 3. harness 的 free_text 路径（正向可用性）

- [x] 3.1 能力位 = `false` ⇒ 不下发 `tools` 字段
- [x] 3.2 能力位 = `false` ⇒ system 消息列出工具名（名字 + 一行描述，无 schema）
- [x] 3.3 自由文本 ⇒ 还原成 `ToolCall`（合成 id）⇒ 走同一 `execute_tool_calls` 执行回路
- [x] 3.4 L3（无工具调用）⇒ 视为最终回答并 settle
- [x] 3.5 原生路径**不**触碰自由文本解析器（`!native_mode` 守卫）

## 4. 测试

- [x] 4.1 新增 `examples/pdk_chat_demo/tests/test_agent_harness_capability.cpp`（4 例 / 23 断言）
      - V8-1 capable ⇒ `TurnRequest.tools` 非空
      - V8-2 incapable ⇒ tools 空 + 工具被真实执行一次 + 结果回填 + system 列出工具名
      - V8-3 未填 ⇒ fail-fast（`available_models` 字样 + provider 未被调用 + 事件 error_code）
      - V8-4 `native_tool_capability()` 三种口径
- [x] 4.2 注册测试目标（`examples/pdk_chat_demo/tests/CMakeLists.txt`：`add_executable` + `add_test`）
- [x] 4.3 既有 harness 使用点补装配期能力位（本仓 11 个文件：核心树 6 + examples 树 5）

## 5. 门禁

- [x] 5.1 `cmake --build build-test -j4` ⇒ exit 0 / 0 error
- [x] 5.2 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
      ⇒ **298/298 PASS**
- [x] 5.3 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` ⇒ **39/39 PASS**
- [x] 5.4 demo 冒烟：`echo hello | ./pdk_chat_demo --mock --mode json` ⇒ exit 0（正常收尾）
