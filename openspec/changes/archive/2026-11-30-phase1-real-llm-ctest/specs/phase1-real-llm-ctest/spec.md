# Spec — 真实 LLM 的 Phase 1 ctest

## ADDED Requirements

### Requirement: provider 显式覆盖

`real_llm_env.h` MUST 支持 `HYDRAFORGE_REAL_LLM_PROVIDER`（`deepseek` | `minimax` | `qwen`）。
显式覆盖生效时，若对应 key 缺失 MUST 解析失败且 MUST NOT 回退到其他 provider。

#### Scenario: override 选中 qwen

- GIVEN `HYDRAFORGE_REAL_LLM_PROVIDER=qwen` 且 `DASHSCOPE_API_KEY` 已设置
- WHEN 调用 `real_llm_config()`
- THEN `provider == "qwen"`、`model == "qwen-plus"`、
  `api_endpoint == "/compatible-mode/v1/chat/completions"`、`api_key_env == "DASHSCOPE_API_KEY"`

#### Scenario: override 缺 key 不回退

- GIVEN `HYDRAFORGE_REAL_LLM_PROVIDER=qwen`、`DASHSCOPE_API_KEY` 未设置、`DEEPSEEK_API_KEY` 已设置
- WHEN 调用 `resolve_real_llm_env()`
- THEN 解析 MUST 失败（`ok == false`）
- AND 错误信息 MUST 点名 `DASHSCOPE_API_KEY`

### Requirement: 隐式回退链不含 qwen

未设置 override 时 MUST 按 `DEEPSEEK_API_KEY` > `MINIMAX_API_KEY` 解析；
仅设置 `DASHSCOPE_API_KEY` MUST NOT 自动选中 qwen（换 provider 必须显式 opt-in）。

#### Scenario: 只有 DashScope 且无 override

- GIVEN 未设置 override、未设置 `DEEPSEEK_API_KEY` / `MINIMAX_API_KEY`、已设置 `DASHSCOPE_API_KEY`
- WHEN 调用 `resolve_real_llm_env()`
- THEN 解析 MUST 失败（`ok == false`）
- AND 错误信息 MUST 提示 `HYDRAFORGE_REAL_LLM_PROVIDER=qwen` 这一显式入口

### Requirement: 真实 LLM 的 turn 循环契约

在真实 provider 下，`AgentHarness::run()` MUST 以 `stop_reason == "settled"` 结束一次正常 run，
`turns` MUST 等于 provider 响应次数，`tokens_used` MUST 大于 0；未声明任何工具时
下发的 `TurnRequest::tools` MUST 为空。

#### Scenario: 无工具的一次 run

- GIVEN 空的工具注册表（内置工具已注销）与真实 provider（经 `SpyTurnProvider` 记录请求）
- WHEN `run("2 + 3 = ?")`
- THEN `ok == true` 且 `stop_reason == "settled"`
- AND `requests.size() == turns`、末条消息 `role == "user"`、`tools` 为空、`model == cfg.model`
- AND `tokens_used > 0`

### Requirement: 真实 LLM 的工具协议契约

声明集 MUST 带完整 `input_schema` 下发给 provider；当模型返回 `tool_calls` 时，
工具 MUST 被执行，其 MUST 以 `role:"tool"` 消息回填进**下一次** provider 请求。

#### Scenario: 模型调用声明的 echo 工具

- GIVEN 注册了 `echo`（`kDirect` + `input_schema` 含必填 `text`）且真实 provider
- WHEN `run("请调用 echo，把 text 设为 ping…")` 且模型返回了 `tool_calls`
- THEN `requests[0].tools` 含 `echo` 且其 `input_schema.properties.text` 存在
- AND `echo` 处理器被调用且收到 `text == "ping"`
- AND `requests[1].messages` 含 `role == "tool"` 的消息
- AND 若 `stop_reason == "settled"` 则最终响应文本非空

#### Scenario: 模型选择直接回答

- GIVEN 同上，但模型未返回 `tool_calls`
- THEN run MUST 仍以 `settled` 结束且响应文本非空
- AND MUST NOT 伪造任何工具结果（`echo` 处理器调用次数为 0）
