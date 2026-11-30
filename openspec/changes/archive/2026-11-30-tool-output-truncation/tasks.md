# Tasks — 工具输出截断契约（#39）

- [x] **T1** `include/agenticdsl/tools/tool_output_truncation.h`：`ToolOutputLimit` / `ToolOutputTruncation` +
      `truncate_tool_output()`（按行切、单行硬切、标记行、净化、落盘 + PathPolicy）。
- [x] **T2** `execute_tool_calls(..., const ToolOutputLimit& = {})`：截断回填文本 + `meta` 结构化记账；
      `data` 保持完整。
- [x] **T3** `HarnessConfig::tool_output_limit` + `ChatSession` 派生 `dump_root = persist_dir` 并注入
      `PathPolicy{allowed_prefixes = {persist_dir}}`。
- [x] **T4** 测试：`tests/test_tool_output_truncation.cpp` 7 例 / 34 assertions（未超限、超字节+落盘、
      超行、单行硬切、净化、PathPolicy 拒绝、executor 集成）。
- [x] **T5** 回归：core 树 **277/277 PASS**；5 守卫全绿。
