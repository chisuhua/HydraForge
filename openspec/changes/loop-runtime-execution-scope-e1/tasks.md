## Tasks

- [ ] ### Task 1: 执行作用域载体（`RunScope` / `ToolCallContext` additive 字段 / `RunScopeProvider`）
- [ ] ### Task 2: executor 透传（`execute_tool_calls` → `ToolCallContext`；backend 带 ctx 重载）
- [ ] ### Task 3: ChatSession 装配（保留 L1 句柄 + 构造 `RunScope`）
- [ ] ### Task 4: harness 透传（`run()` 收 scope → `execute_tool_calls`）
- [ ] ### Task 5: `loop/meta_loop` 走 scope provider（contextual 注册 + 取消 token 注入）
- [ ] ### Task 6: 取消域注册项零残留（异常路径补 `unregister`）
- [ ] ### Task 7: ADR-0094 迁移矩阵（旧断言**改写**，禁止删除）
- [ ] ### Task 8: 构建、发布面与全量回归
- [ ] ### Task 9: 文档同步与治理回填提示
