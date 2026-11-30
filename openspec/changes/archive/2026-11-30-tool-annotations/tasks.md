# Tasks — 工具注解（#43）

- [x] **T1** `src/common/policy/execution_policy.h`：`ToolMetadata` 末尾追加 4 个注解字段（默认 false）。
- [x] **T2** pdk `fs_tools`（4）+ `shell_tools`（3）逐个标注（设计与依据见 design.md D5）。
- [x] **T3** `tool_call_executor.h`：`tool.execution.start` payload 携带 `annotations`（未知工具不带）；
      顺带把 registry 元数据改成**每批次一次**快照（同时修掉「对 `list_metadata()` 返回值取元素地址」的
      悬垂指针 —— 它返回按值）。
- [x] **T4** 测试：`tests/test_tool_annotations.cpp` 4 例 / 54 assertions（默认值、审批门按注解判定、
      事件 payload、内置 7 个工具的 source guard）。
- [x] **T5** 回归：core 树 **277/277 PASS**；5 守卫全绿。
