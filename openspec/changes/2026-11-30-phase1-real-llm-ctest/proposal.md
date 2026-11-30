# Proposal — Phase 1 出口判据「真实 LLM ctest ≥ 2」

## Why

`docs/architecture/2026-11-30-coding-agent-phase1-as-built.md` §三 / §三.1 的出口表里，
**唯一未满项**是「新增测试 ≥ 12 个 case（mock 为主，**真实 LLM ≥ 2**）」：

- mock 侧已远超（Phase 1 新增 30+ 例）；
- **真实 LLM 的 ctest 用例为 0** —— 真实端到端只由 `scripts/acceptance/phase1-coding-agent.sh`
  覆盖，而它不是 ctest case：不可 `ctest -R` 回归，失败也无法定位到具体契约。

阻塞点是**环境**而非能力：真实验收跑的是 DashScope `qwen-plus`（可用），
而 `tests/test_helpers/real_llm_env.h` 只认 `DEEPSEEK_API_KEY` / `MINIMAX_API_KEY`，
且隐式回退链只能表达「有没有 key」，表达不了「现在该用哪家」
（本机实测：DeepSeek key 在、余额为负 ⇒ 402；同机 DashScope 可用）。

## What Changes

1. **helper 扩 provider 解析**（`tests/test_helpers/real_llm_env.h`）：
   - 新增 `HYDRAFORGE_REAL_LLM_PROVIDER`（`deepseek|minimax|qwen`）**显式覆盖**：
     缺对应 key 即硬失败、**不回退**（回退会静默跑在非预期 provider 上）；
   - 新增 `DASHSCOPE_API_KEY` ⇒ qwen **仅经显式覆盖**启用（**不进隐式链**：
     既有 12 个 `must_realllm` binary 是对着 deepseek 调校的，静默换 provider 会让失败看着像回归）；
   - 新增 `resolve_real_llm_env()`：把「解析失败」变成**可断言的值**（而不是只能 Catch2 FAIL）。
2. **helper 自测**（`tests/test_real_llm_env_helper.cpp`）：占位 case 换成真实断言，
   新增 4 例（override 选 qwen / 只有 DashScope 时回退 / override 缺 key 不回退 / 未知取值报合法集）。
3. **新增 2 个真实 LLM ctest case**（`tests/test_pdk_chat_session_harness_real_llm.cpp`，标签 `must_realllm`）：
   - **turn 循环**：一次 run 走到 `settled`；`turns` = provider 响应次数；usage 非零；请求带完整消息、未声明工具时 `tools` 为空；
   - **原生工具协议**：声明集带完整 `input_schema` 下发；模型发起调用时工具被执行**且结果以 `role:"tool"` 回填下一轮请求**。
   - 用 `SpyTurnProvider` 透明代理真实 provider 取证（模型行为不可控，**我方发出的/回填的**可严格断言）。
4. 文档：root `AGENTS.md` §REAL LLM TESTING 的 env 真值表 + `tests/AGENTS.md` §REAL-LLM TEST PATTERNS 同步。

## Out of Scope

- 不改 `src/` 生产代码（本 change 纯测试面）。
- 不改 examples 树的 sibling helper（按治理层模式 #5 保持 frozen）。
- 不引入新的 provider 实现（qwen 走既有 OpenAI 兼容 `cloud_adapter`）。
- 不把真实 LLM case 加进默认套件（仍由 `must_realllm` 标签隔离，CI 默认 `-LE must_realllm`）。

## Acceptance Criteria

- [x] `HYDRAFORGE_REAL_LLM_PROVIDER=qwen` + `DASHSCOPE_API_KEY` ⇒ `real_llm_config()` 返回 qwen / qwen-plus / DashScope 兼容端点。
- [x] override 指向 qwen 但 `DASHSCOPE_API_KEY` 缺失 ⇒ 解析失败且**不**回退到 DeepSeek（错误信息点名缺的 key）。
- [x] 只有 `DASHSCOPE_API_KEY` 且无 override ⇒ 解析失败并提示显式 opt-in（隐式链 `DEEPSEEK > MINIMAX` 不变）；
- [x] 2 个新 case 在 qwen 上真跑通过（实测 case 2 `turns=2 / tool_calls=1 / settled`，工具结果进下一轮）。
- [x] 环境阻断（余额/鉴权/网络）⇒ WARN + SUCCEED；其余失败 ⇒ FAIL（不得用环境分类掩盖产品缺陷）。
- [x] `HYDRAFORGE_SKIP_REAL_LLM=1` 时 2 个新 case **失败**（`must_realllm` 语义：不允许 mock 冒充）。
- [x] 默认套件不跑（`ctest -LE must_realllm` 计数不变）；`ctest -L must_realllm` 可见 13 个 binary。
- [x] 全量回归零退化。
