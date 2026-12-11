# Tasks — `dsl_call` 真流式（工作项 ③）

## 0. 前置（✅）

- [x] 0.1 事实基线 + 瓶颈定位（瓶颈在 **LLM 工具层**，不在 provider 层）。
- [x] 0.2 方案裁决（design D6：采纳 A；否决 B/C/D 各有理由）。
- [x] 0.3 建 change 工件 + 派 oracle 评审（接口扩展 + 流式语义 + vtable/ABI 风险）。

## 1. 接口（两处，**都默认实现** ⇒ 零破坏）

- [x] 1.1 **`ILLMToolStreaming`（独立接口）** + `LlmDeliveryMode` + `LlmStreamOutcome`（`llm_tool.h`）。
      ⚠️ 落地时**改了方案**：不是给 `ILLMTool` 加虚方法（那会改它的 vtable ⇒ ABI 破坏）⇒
      新增**独立接口**，既有类**一字未改**（`LLMResult` 也一字未改）。
- [x] 1.2 **`IToolRegistryStreaming`（独立接口，新文件 `itool_registry_streaming.h`）**。
      ⚠️ 落地时**改了方案**（Q2① 的「独立可选接口」）：`itool_registry.h`（PDK 清单）**一个字节都没动**
      ⇒ 既有 vtable 零变化 ⇒ 旧插件零影响；新文件**不进** PDK 清单（宿主侧扩展点）。
- [x] 1.3 `ToolRegistry::call_llm_tool_stream` 的**具体实现**（走 `it->second.tool->generate_stream`，
      参数合并逻辑与 `call_llm_tool` **同口径**）。

## 2. 真流式实现

- [x] 2.1 `ProviderLLMTool::generate_stream_delta` 覆盖 → `adapter_->generate_stream`（provider delta 流）。
- [x] 2.2 `NodeExecutor` 的 `dsl_call` 流式分支改走 `call_llm_tool_stream`：
      delta 立即推 sink + 累加得全文 + 空响应检查挪到累加之后 + **过闸**（D4）。
- [x] 2.3 ⚠️ **delta 语义防护**：若 provider 的 chunk 不是纯 delta（可能是累计文本）⇒ 累加会污染全文
      ⇒ 按 oracle 结论加最小防护（层位待定）。
- [x] 2.4 失败语义：流中途失败 ⇒ 已发块不可撤回 + 抛错；**按 oracle 结论**补下游可判定的信号。

## 3. 契约

- [x] 3.1 `docs/specs/dsl.md`：`dsl_call` 流式 = 真流式**但依赖 LLM 工具能力**；不支持则一次性交出。
- [x] 3.2 调用方可**区分**「该 LLM 工具真流式 / 一次性」（按 oracle 结论选形态）。
- [x] 3.3 ADR-0072 amendment §D3 矩阵的 `dsl_call` 行同步（「实时性」列从「仅回放」更新）。

## 4. 守卫与测试

- [x] 4.1 `ILLMToolStreaming` 的**独立接口**（既有工具零改动 ⇒ 自动一次性）（一次性交出）有测试（既有 mock 零改动即覆盖）。
- [x] 4.2 `ProviderLLMTool` 真流式（provider delta）+ 累计型防护：首个 chunk 早于终态 + 累加得**正确全文**。
- [x] 4.3 `dsl_call` 流式分支（边生成边推 + 空响应检查 + 过闸 + Q5 终态机）：边生成边推（判别力点）+ 空响应检查仍生效 + 过闸。
- [x] 4.4 **突变体**：把流式分支改回「先拿全文再切片」（`can_stream_live = false`）⇒
      「首块早于终态」断言**实测变红**（`:153`）⇒ 判别力成立；恢复后 4 cases / 10 assertions 全绿。
      ⚠️ 判别力断言用**受控时序**（工具交出首块后暂停，测试在该刻读 sink）——
      「首个 chunk 早于终态」这种含糊说法**回放也满足**（oracle 指出），故不用。
- [x] 4.5 `tests/test_sync_pdk_contract.sh` 仍绿（清单仍 17）。

## 5. 门禁与收口

- [ ] 5.1 root `ctest -LE must_realllm` / examples / evolution 零回归（既有测试零断言修改）。
- [ ] 5.2 `adr_lint` / `docs_drift_audit` / `check_spec_baseline` / `rddf_status` / 索引 / `openspec validate --strict`。
- [ ] 5.3 `scripts/sync-pdk.sh` 同步（`itool_registry.h` 改了 ⇒ 独立仓必须同步）。
- [ ] 5.4 归档 + 提案 `## Status`（工作项 ① ② ③ 全完成 ⇒ 提案 → ✅ SHIPPED）+ 索引同 commit。
