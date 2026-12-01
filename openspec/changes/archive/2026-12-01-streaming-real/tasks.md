# Tasks — Phase 2.3 真实流式

> TDD 5 步；门禁 `ctest --test-dir build-test -LE must_realllm -j2 -E test_skill_interpreter --timeout 200`。

## Task 1 — UTF-8 码点边界切片

- [x] 1.1 RED：`tests/test_utf8_chunk.cpp`（码点长度 / ASCII / CJK / emoji 混排 / max=1 / 非法字节 / 空输入）
- [x] 1.2 GREEN：`include/agenticdsl/stream/utf8_chunk.h`（`utf8_codepoint_len` / `utf8_chunks`）
- [x] 1.3 GREEN：`src/modules/executor/node_executor.cpp` 两处切片改用 `utf8_chunks`
- [x] 1.4 校验：`ctest -R "test_utf8_chunk|test_stream_runtime"`

## Task 2 — provider 层真增量传输

- [x] 2.1 RED：`tests/test_streaming_real_delta.cpp`（首 delta 延迟 / CJK 跨分片 / 取消 / 非 2xx）
- [x] 2.2 GREEN：`CloudStreamingGenerationStream`（worker 线程 + ContentReceiver + mutex/cv + 取消）
- [x] 2.3 GREEN：`generate_stream` 改用它（不再 `do_post` 下全文）
- [x] 2.4 校验：`ctest -R "test_streaming_real_delta|test_cloud_adapter|test_llm_tool_protocol"`

## Task 3 — sink 生命周期契约

- [x] 3.1 `node_executor.h::set_stream_sink` 写下所有权契约（不拥有 / 不延长 / 用后置空）
      + 注明「将来有跨执行消费者时改 `shared_ptr`」
- [x] 3.2 校验：`ctest -R test_stream_runtime`

## Task 4 — 全量门禁 + 文档 + 归档

- [x] 4.1 全量 `ctest -LE must_realllm -j2 -E test_skill_interpreter --timeout 200` 全绿
- [x] 4.2 5 个守卫全绿
- [x] 4.3 文档同步：as-built §二.3 / §三 覆盖率 / §四；baseline §三.1 实测表；roadmap §四 2.3 + §十；
      `coding-agent-streaming-real` 的 `## Status`（含接管关系）
- [x] 4.4 commit（带 `[Reverse Indicator]`）
- [x] 4.5 归档（`git mv` + `git add -f`）+ `docs/active-status.md` 登记
