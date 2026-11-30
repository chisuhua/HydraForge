# Design — 真实 LLM 的 Phase 1 ctest

## D1 为什么是「harness 层」的 case，而不是「再跑一次验收脚本」

验收脚本证明的是「整条链路能完成任务」，但它：

- **不是 ctest case** ⇒ 不能进入回归矩阵，也不能按契约定位失败点；
- 依赖夹具仓库 + 二进制 + config，失败原因混杂（模型没完成任务 / 工具缺失 / 路径问题）。

出口判据要的是**可回归的契约证据**。故 case 直接驱动 `AgentHarness`：

| case | 钉住的契约 |
|---|---|
| 1（无工具） | ADR-0090 §二.1（turn 计数 = 响应次数）、§二.10（`settled` 终态）、§二.5（usage 非零） |
| 2（一个工具） | ADR-0091 §二.1（messages 数组）、§二.5/V10（声明集带完整 schema）、ADR-0090 V2（`role:"tool"` 回填） |

## D2 `SpyTurnProvider` 透明代理：把「不可控的模型」与「可控的我方」分开

真实模型是否愿意调用工具是**模型行为**；而我方**发出去什么**（messages / tools / model）
与**回填什么**（`role:"tool"`）是契约。代理只记录不改内容：

- case 1：`requests.size() == turns`、末条消息 `role=="user"`、`tools.empty()`、`model == cfg.model`；
- case 2：声明集含 `echo` 且 `input_schema.properties.text` 存在；
  若 `tool_calls > 0` ⇒ 工具真的执行了（`echo_calls >= 1` + 参数 `"ping"` 原样到达）
  **且** `requests[1]` 含 `role=="tool"`；否则（模型直接回答）走能力断言分支。

⚠ `AgentHarness` 直连 provider 时不经过 `CostTrackingDecorator` ⇒ `cost_usd` 恒 0。
本 case 不断言金额（真实计费路径由 `ChatSession` 注入已装饰 provider 覆盖，属既有测试面）。

## D3 `ToolRegistry` 默认带内置工具 ⇒ case 1 必须显式清空

`ToolRegistry()` 会 `register_default_tools()`（`web_search` / `get_weather` / `calculate` …）。
而 `HarnessConfig::tools` 为空 = **全部已注册工具** ⇒ 不清空就根本得不到「无工具」场景
（首跑实测：`tools` 非空 ⇒ 断言失败）。case 1 用 `unregister_tool_function` 逐个清空并
`REQUIRE(list_tools().empty())` 把前提显式化。

> 为什么不改成「`wanted` 点名一个不存在的工具」：那会走 `strict` 缺失报错路径，测的不是 turn 循环。

## D4 provider 选择：显式覆盖（qwen 不进隐式链），缺 key 不回退

隐式链保持原状（`DEEPSEEK > MINIMAX`）解决「有哪家 key 用哪家」；
`HYDRAFORGE_REAL_LLM_PROVIDER` 解决「有多家 key 时用哪家」（账户可用性 ≠ key 是否存在）。

**override 缺 key 时不回退**：回退会让「本意跑 qwen」的测试静默跑在 DeepSeek 上，
把配置错误伪装成通过 —— 这类静默降级正是本项目反复吃亏的地方（同 ADR-0090 §二.5「禁止写死常量」精神）。

**为什么 qwen 不进隐式链**（实测驱动，不是偏好）：先把 qwen 放进隐式链跑了一轮
`HYDRAFORGE_REAL_LLM_PROVIDER=qwen ctest -L must_realllm`：13 个 binary 中 8 通过、5 失败 ——
4 个 examples 树（其 frozen helper 不认 override，仍走 DeepSeek/402）、
1 个 `test_plan_execute_realllm`（已软停用的 `PlanExecuteLoop` verify 阶段与模型输出形态耦合）。
⇒ 「只有 DashScope」的机器若被静默切到 qwen，这些失败会被读成**回归**。
换 provider 必须是显式选择，失败才有可解释性。

## D5 环境阻断 vs 产品缺陷

沿用 2026-11-28 引入的分类（`real_llm_env_blocked*`）：余额/鉴权/限流/网络 ⇒ WARN + SUCCEED；
其余（parse / schema / tool_call / 协议错误）⇒ **FAIL**。本文件用 `REQUIRE_NOT_ENV_BLOCKED`
宏把「非环境失败必须红」写在调用点上，避免以后有人顺手把 `SUCCEED` 加宽。

实测两条路径都验证过：
- `HYDRAFORGE_REAL_LLM_PROVIDER=qwen` ⇒ 真跑通过（case 2: `turns=2 / tool_calls=1 / settled`）；
- 无 override（走 DeepSeek，余额为负）⇒ `Insufficient Balance` 命中环境分类 ⇒ WARN + SUCCEED，exit 0。

## D6 标签与超时

`LABELS "must_realllm"`（与既有 12 个 binary 同一机制）：默认套件 `-LE must_realllm` 不跑，
`-L must_realllm` 显式跑；`HYDRAFORGE_SKIP_REAL_LLM=1` 时**失败**（不允许 mock 冒充真实）。
`TIMEOUT 300`：2 case × 最多 4 turn × 单次 3–10s，留重试余量。

## 回滚

删掉 `tests/test_pdk_chat_session_harness_real_llm.cpp` + CMake 两处条目即回到「0 个真实 LLM ctest」；
helper 的 override 是**纯增量**（无 override 时行为与旧版逐字一致：`DEEPSEEK > MINIMAX`，既有 helper 自测不变）。
