# Tasks — tool-execution-update-streaming

> TDD：每个工作项先写会红的断言（或先跑突变体确认判据有判别力），再落实现。

## 1. 契约（D1）

- [x] 1.1 `src/common/policy/execution_policy.h`：`ToolCallContext` 末尾追加
      `std::function<void(std::string)> stream_chunk`（含「只在调用线程调用」边界注释）。
- [x] 1.2 `include/agenticdsl/contract/itool_registry.h`：追加
      `ToolFuncContextual` + `register_tool_function_contextual` + `call_tool_with_context`
      （均带默认实现：退化为旧行为）。
- [x] 1.3 `src/common/tools/registry.h/.cpp`：`Snapshot` 追加 `tools_ctx`；override 两个新入口；
      `unregister_tool_function` 同步清理；注册时写「忽略 ctx 的 shim」进 `tools`。
- [x] 1.4 `include/agenticdsl/tools/secure_tool_registry.h/.cpp`：两个委托 override。

## 2. 生产者（D3）

- [x] 2.1 `pdk/shell_tools/src/pdk_entry.cpp`：`shell/exec` 改用
      `register_tool_function_contextual`；read 循环逐块推送（UTF-8 尾字节暂存 + 结束 flush）。
- [x] 2.2 未给回调 / 未 contextual 注册 ⇒ 与改动前逐字节一致。

## 3. 事件（D2/D5）

- [x] 3.1 `src/common/tools/tool_coordinator.cpp`：`call_tool_with_context` + update 发射
      （包裹调用方回调，payload `tool`/`chunk`/`seq`/`tool_call_id?`）。
- [x] 3.2 `include/agenticdsl/tools/tool_call_executor.h`：无后端分支同样发射（后端路径不重复）。
- [x] 3.3 `docs/adr/adr-0068-event-emission-contract.md` 附录 A 增行（含「不进 session jsonl」投影决策）。

## 4. DSL 接线（D4）

- [x] 4.1 `src/core/engine.h/.cpp`：`set_stream_sink` / `get_stream_sink` + 两处 scheduler 配置。
- [x] 4.2 `src/modules/scheduler/factory.h/.cpp` + `topo_scheduler.h/.cpp` +
      `execution_session.h/.cpp`：配置透传到 `NodeExecutor`。
- [x] 4.3 `src/modules/executor/node_executor.cpp`：`dispatch_to_tool` 接 `stream_chunk`；
      `stream: true` 分支「有增量即真流式、无增量回退切片回放」。

## 5. TUI（D6）

- [x] 5.1 `examples/pdk_chat_demo/event_handler.cpp`：订阅 + 逐块渲染 + end 补换行。

## 6. 测试（AC 映射）

- [x] 6.1 `tests/test_tool_stream_update.cpp`：
      - AC-1：engine + `stream: true` + 注入 sink ⇒ 无 WARN + sink 收到 chunk（含 stderr 捕获）。
      - AC-3 / AC-9：真实 `libShellTools.so`（`repo_paths::plugin_so`）跑多段输出 / 超时命令，
        记录 update/end 的到达时刻与次数；断言首块早于 end、超时后 end 仍发且部分输出存在。
      - AC-6 / AC-7：payload 字段 + 并行两调用的 `tool_call_id` 配对。
      - AC-8：`whitelisted_topics()` 不含 update 且 `topic_to_type` 为空。
      - AC-2 的局部证据：不注入 sink 时 `stream: true` 仍打 WARN 且行为不变（正/负对照）。
- [x] 6.2 突变体探针（手工执行并记录）：
      - AC-4：`shell/exec` 改回「结束一次性 push」⇒ 6.1 的「首块早于 end」变红。
      - AC-5：断开执行侧 update 发射 ⇒ AC-1/AC-6 断言变红。

## 7. 门禁 / 收口

- [x] 7.1 `docs/specs/dsl.md` REQ-W4-001：V2 状态从「未交付」改为「已交付（工具侧 push；未接 contextual 的工具仍走 V1 回放）」。
- [x] 7.2 `docs/adr/adr-0072-dsl-node-extensions.md` D1 行追加生产接线注记（整体 Status 保持 🟡 Partial）。
- [x] 7.3 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter` 零回归；
      examples 子 scope 零回归。
- [x] 7.4 `tools/adr_lint.py` ✓ / `tools/docs_drift_audit.py` 0 DRIFT 0 WARNING /
      `tools/gen-improvement-index.py --check` ✓ / `tools/check_rddf_status.py` ✓ /
      `openspec validate --strict` ✓。
- [x] 7.5 归档 + 提案 `## Status` 翻牌（同 commit）。

## 8. 突变体探针记录（2026-12-09 实测）

| 探针 | 改法 | 结果 |
|---|---|---|
| AC-4 | `shell/exec` 循环内不推、结束时一次性 `stream_chunk(output)` | `[tool-stream][ac-3][ac-6]` **变红**：`REQUIRE(log.update_times.size() >= 2)` → `1 >= 2` |
| AC-5 | `node_executor` 的 `stream: true` 分支不再把 `on_chunk` 传给 `dispatch_to_tool` | `[tool-stream][ac-1]` **变红**：`received == "hi-chunk2"` → `"{"ok":true,"text":"hi"}"`（回退到切片回放） |

两次探针后均已还原源码并重建；`test_tool_stream_update` 恢复 7 cases / 47 assertions 全绿。
