# loop-harness-cancel-domain-evidence Specification

## Purpose
记录 ADR-0095 V4 取消域（`L-C9`）的**可达**子项契约（as-built）：provider 调用进行中的取消（`request_stop()` / 外部 `stop_token`）与 `dispose()` 必须让 harness run 早退并给出 `stop_reason == "cancelled"` + 总线 `harness.run.error` 的 `payload.data["error_code"] == "Cancelled"`（取消分支不发 `harness.run.done`），取消后 `CancellationRegistry` 注册项必须零残留（`active_count()` 回到**用例开始时的基线**，不得假设为 0）；该断言体必须在根 `tests/` 树与 `examples/` 树**共用同一 helper**（helper 内不得出现 `TEST_CASE` 定义 ⇒ 两树不可能各自漂移），且阻塞等待一律用 `condition_variable` + `stop_callback`（禁固定 sleep）。⚠ 「工具执行**中**停止 run」当前**不可达**（工具 backend 不收 `stop_token` + 取消检查点只在工具执行前）⇒ **禁止**据本切片回填 ADR-0095 V4 `[x]`。

## Requirements

### Requirement: harness 取消域证据落根 tests/ 树并可机判

ADR-0095 V4 的**可达**子项（provider 调用中取消 / dispose() 生效 / 取消后注册项零残留 / 重复取消幂等）必须在根 `tests/` 树落成可机判断言；断言必须能区分「harness 取消」与「其他任何失败」（legacy 路径失败同样给 `success == false`）

#### Scenario: L-C9 取消回归在默认门禁中被判定

- **WHEN** `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain` 被执行（默认门禁；examples 树不参与构建）
- **THEN** 四条用例全部执行且通过；每条取消用例断言 `result.stop_reason == "cancelled"`、`result.success == false`、总线 `harness.run.error` 的 `payload.data["error_code"] == "Cancelled"`、且 `harness.run.done` 计数 == 0

### Requirement: 取消后 CancellationRegistry 注册项零残留

每次 `chat()` 的 stop_source 注册必须由 RAII guard 在返回与异常路径注销；零残留判据 = `CancellationRegistry::active_count()` 回到**用例开始时的基线**（不得假设基线为 0）

#### Scenario: 正常路径与取消路径均无残留注册项

- **WHEN** `chat()` 返回后（worker 已 join）读取 `active_count()`
- **THEN** `active_count()` == 用例开始时基线；正常段与取消段各断言一次

### Requirement: 取消域证据切片零生产语义变更且不代勾 V4

本切片只新增测试与跨树共享 helper，不得修改 `chat_session.h` / `chat_session.cpp` / `cancellation_registry.h` / `tool_execution_backend.h`；V4 字面的「工具执行**中**停止 run」当前**不可达**（工具 backend 不收 stop_token + 取消检查点只在工具执行前），**禁止**据本切片回填 ADR-0095 V4 `[x]`

#### Scenario: 切片落盘后的生产面与 ADR 判据面

- **WHEN** 对基准 commit 执行 `git diff --name-only <base>..HEAD -- <生产路径前缀> .rddf/roadmap/objectives`
- **THEN** 生产路径前缀与 objective 目录的输出均为空；验收报告的 V4 映射表含「工具执行中取消：未覆盖（不可达）」行

### Requirement: 取消断言跨树单源不漂移

根 `tests/` 树与 `examples/pdk_chat_demo/tests/` 树的取消用例共用同一 helper 头（helper 内**不得**出现 `TEST_CASE` 定义），examples 侧**保留**既有覆盖不删除

#### Scenario: 两树跑的是同一套取消断言

- **WHEN** `grep` 两文件对 helper 的引用并检查 helper 内的 `TEST_CASE` 计数
- **THEN** 两文件各至少 1 处引用；helper 内 `TEST_CASE` 计数 == 0；examples 树两条 `[lc9]` 用例仍在

### Requirement: 取消断言抗负载抖动

阻塞型 provider 用 `condition_variable` + `std::stop_callback` 唤醒（**禁固定 sleep**）；worker 线程用 RAII 收尾，所有断言在 `join()` 之后进行

#### Scenario: 并发负载下重复运行不假红

- **WHEN** `ctest --test-dir build-test -R test_pdk_chat_session_cancel_domain --repeat until-fail:20`
- **THEN** 退出码 0；新文件与 helper 内 `sleep_for` / `sleep(` 计数均为 0
