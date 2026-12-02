# 任务 — V7 协议标注

## 1. 执行回路打标

- [x] 1.1 `include/agenticdsl/tools/tool_call_executor.h`：新增 `ToolCallProtocol` 枚举
      （`kUnset` / `kNativeToolCall` / `kFreeText`）+ `kToolProtocolKey` + 取值 helper
- [x] 1.2 `execute_tool_calls` 新增**末尾带默认值**的协议参数（既有调用点零修改）
- [x] 1.3 收尾处打标（结果产出之后、截断之前 ⇒ 成功 / 失败 / 本地拒绝全覆盖，只打一次）

## 2. 调用方接线

- [x] 2.1 `pdk/chat_session/src/agent_harness.cpp`：按能力位传 `kNativeToolCall` / `kFreeText`

## 3. 「不得降级」的可观测形式

- [x] 3.1 `include/agenticdsl/tools/free_text_tool_call.h` +
      `src/common/tools/free_text_tool_call.cpp`：解析器调用计数（原子）+ 复位接口

## 4. 测试

- [x] 4.1 新增 `tests/test_pdk_chat_session_protocol_labeling.cpp`（7 例 / 36 断言）
      - V7-1 native：成功 / 未注册 / 审批拒绝 / hidden 四条路径全部标 `native_tool_call`
      - V7-2 回路层 `kFreeText` ⇒ 标 `free_text`
      - V7-3 未指定协议 ⇒ **键缺席**
      - V7-4 harness 层 native ⇒ 回填消息带标注
      - V7-5 capability=true + provider `InvalidRequest` ⇒ 错误照上报 + 解析器计数不变
      - V7-6 harness 层 free_text ⇒ 标 `free_text`
      - V7-7 阶段 F 不适用 ⇒ 无 `protocol_stage` 键

## 5. 门禁

- [x] 5.1 `cmake --build build-test -j4` ⇒ exit 0 / 0 error
- [x] 5.2 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`
      ⇒ **299/299 PASS**
- [x] 5.3 `ctest --test-dir build-test/examples/pdk_chat_demo/tests -LE must_realllm` ⇒ **39/39 PASS**
- [x] 5.4 `openspec validate --strict` ⇒ valid
