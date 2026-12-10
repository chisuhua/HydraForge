# Tasks — tool.execution 事件的 payload 键位统一（工作项 ①）

## 0. 前置（✅）

- [x] 0.1 事实基线 + 消费方核对（design D0 / D4）。
- [x] 0.2 裁决：唯一位置 = **meta**（回到 §决策 4 字面口径）；唯一缺省语义 = **空则省略键**（design D1/D2）。
- [x] 0.3 建 change 工件。

## 1. 发射层

- [ ] 1.1 `detail::emit_tool_event`：加 meta 参数；`session_id` 从 args 移到 meta；**空则省略键**。
      ⚠️ start / end / update 三个调用点共用此 helper ⇒ 自动统一。
- [ ] 1.2 `emit_tool_execution_event`（coordinator）：meta 里 `session_id` 改为**空则省略键**
      （start / end / update 共用）。
- [ ] 1.3 确认 `request_id` 等其他 meta 字段**不受影响**。

## 2. 消费方

- [ ] 2.1 `otel_exporter`：改读 `payload.meta["session_id"]`；**不保留** args 回退。
- [ ] 2.2 核对 `session_writer` / TUI `event_handler` / `json_event_handler`（design D4）——
      均**不读** args 侧 session_id ⇒ 零改动。

## 3. 契约与文档

- [ ] 3.1 ADR-0068 附录 A：payload 栏写「唯一位置 = meta；空则省略键」；
      「两位置 + 缺省差异」的**已知偏差**登记改为「**已归一（2026-12-10）**」。
- [ ] 3.2 `docs/specs/dsl.md`：矩阵里「`session_id` 两个位置」描述同步。

## 4. 守卫

- [ ] 4.1 `scripts/check-tool-event-payload.sh`：① 三个发射点的 args 侧**不得**有 session_id；
      ② `otel_exporter` **不得**再读 `payload.data["session_id"]`。
- [ ] 4.2 `--self-test`：把 agent 回路的 session_id 放回 args ⇒ ① 必须变红；空变异对照保持绿。

## 5. 门禁与收口

- [ ] 5.1 root `ctest -LE must_realllm` / examples / evolution 零回归（既有事件测试零断言修改）。
- [ ] 5.2 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / 索引 / `openspec validate --strict`。
- [ ] 5.3 归档 + 提案 `## Status`（工作项 ① 完成 ⇒ 提案仍 🟡 PARTIAL，②/③ 未开始）+ 索引同 commit。
