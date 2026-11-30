# Tasks — Phase 1 出口判据「真实 LLM ctest ≥ 2」

- [x] **T1** `tests/test_helpers/real_llm_env.h`：`real_llm_provider_override()` / `ResolvedRealLLM` /
      `resolve_real_llm_env()`；`require_*` / `must_require_*` / `real_llm_config()` 改走解析器；
      qwen（DashScope 兼容端点）进隐式回退链末位。
- [x] **T2** `tests/test_real_llm_env_helper.cpp`：占位 case → 真实断言（`resolve` 失败 + 点名缺的 key）；
      既有 3 例补 override guard（保证 hermetic）；新增 4 例（override 选 qwen / 只有 DashScope 时回退 /
      override 缺 key 不回退 / 未知取值报合法集）。
- [x] **T3** 新增 `tests/test_pdk_chat_session_harness_real_llm.cpp`：`SpyTurnProvider` + 2 case
      （turn 循环 / 工具声明与回填），`must_realllm` 标签、`REQUIRE_NOT_ENV_BLOCKED` 分类宏。
- [x] **T4** `tests/CMakeLists.txt`：`test_pdk_chat_session*` 加 `pdk/chat_session/src` 包含路径；
      `must_realllm` 标签正则加新 binary；`TIMEOUT 300`。
- [x] **T5** 真跑验证：`HYDRAFORGE_REAL_LLM_PROVIDER=qwen` 下 2/2 case PASS（case 2 实测工具调用 + 回填）；
      无 override（DeepSeek 余额为负）⇒ 环境分类 WARN + SUCCEED，exit 0。
- [x] **T6** 文档：root `AGENTS.md` §REAL LLM TESTING env 真值表 + `tests/AGENTS.md` §REAL-LLM TEST PATTERNS。
- [x] **T7** 回归：默认套件计数不变（新 binary 被 `-LE must_realllm` 排除）+ 全量 `ctest -LE must_realllm`；
      5 个守卫脚本。
