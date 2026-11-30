# Tasks — 工具发现闭环（1.4b2）

- [x] **T1** `contract/tool_exposure_policy.h`：`ToolExposurePolicy`（规则 + 排除；前缀匹配；后覆盖先）。
- [x] **T2** `build_tool_declarations(..., policy)`：策略覆盖 exposure；排除视同 hidden。
- [x] **T3** `src/common/tools/tool_exposure_policy_file.{h,cpp}`：JSON 加载 + 默认路径
      （`$HOME/.hydraforge/tools.json`）+ fail-fast 语义。
- [x] **T4** 接线：`AgentConfig::exposure_policy` → `HarnessConfig` → harness 每轮组装。
- [x] **T5** `tool_search`：harness 内建（声明注入 + 拦截 + 关键词检索 + 结果回填）。
- [x] **T6** CLI：`--tools` / `--no-tools`（flag 表尾追加 + 解析 + demo 接线 + 策略文件加载）。
- [x] **T7** `PDK_CONTRACT_DEPS` 登记 `tool_exposure_policy.h`（13 → 14）+ drift-guard 断言。
- [x] **T8** 测试：`tests/test_tool_exposure_policy.cpp`（5 cases）+ `test_agent_harness` 检索 2 例
      + `test_cli_args_parser` 2 例；回归 275/275 PASS；5 守卫全绿。
