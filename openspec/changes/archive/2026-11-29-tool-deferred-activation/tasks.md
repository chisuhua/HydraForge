# Tasks — deferred 工具按需激活（1.4b1）

- [x] **T1** `build_tool_declarations` 增加 `activated` 参数（默认空 ⇒ 调用点零改动）；
      激活名按 kDirect 归类（带完整 schema，不进索引）。
- [x] **T2** `AgentHarness` 增会话级 `activated_` 成员（不进 registry）。
- [x] **T3** 声明集计算移入 turn 循环（每轮重算）；循环外保留 strict 预检（缺失名立即失败）。
- [x] **T4** 索引注入：system 文本（`[available tools]` 段）；已有 system 消息则追加。
- [x] **T5** 激活检测：tool_call 名字不在声明集但在索引里 ⇒ 激活 + 本轮执行。
- [x] **T6** 测试（`test_agent_harness` 3 例）：
      激活前不入声明集但进索引 / 激活后下一轮带 schema / 会话级保持 / 未知工具不激活。
- [x] **T7** 回归：`cmake --build build-test -j4` exit 0；`ctest -LE must_realllm -j2 -E test_skill_interpreter`
      = 274/274 PASS；5 守卫全绿；`openspec validate --strict` valid。
