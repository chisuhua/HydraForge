> ⚠️ **本文件是 Phase 3 出口的**当时**快照（分母 71、78.9%）。2026-12-04 晚做了二次口径变更**
> （补 K 组 #72–#81 + 5 条 ✅→🟡）⇒ **现状以 as-built §三 为准**；本文件的出口判定**不回写**
> （作者 2026-12-03 已确认，属既成历史）。

# Pi 对齐 **Phase 3 收口记录**（接口与扩展，2026-12-03）

> **日期**：2026-12-03（作者确认出口达成）｜ **执行**：builder
> **口径权威**：覆盖率与逐条状态 = `docs/architecture/2026-11-30-coding-agent-phase1-as-built.md`
> **§三 / §三.2**（70 行逐条矩阵）｜ **本文件** = Phase 3 的收口叙事与证据索引。
> **过程与取证**：`docs/research/2026-12-03-pi-gap-reaudit.md`（gap 重新调研 + 两处记账修正）。

---

## 一、出口判据（四项全绿）

| 判据 | 阈值 | 实际 | 证据 |
|------|------|------|------|
| 加权覆盖率 | ≥ 75% | **78.9%**（56.0/71；2026-12-04 新增 #71 后） | as-built §三（53 ✅ / 6 🟡 / 10 ❌ / 2 ⚠） |
| O1（✅ 累计） | ≥ 53 | **53** | 同上（**不随分母变化**） |
| 验收任务 | print/json/**rpc** 跑通 **且**「插件能阻断一次危险工具调用」 | ✅ | `--print` / `--mode json` / `--mode rpc`（22 命令 + id 回显）；门控拒绝见 `tests/test_pdk_chat_session_extension_events.cpp`（tool 未执行 + 回填拒绝结果）+ `tests/test_hook_wiring_e2e.cpp`（Deny + `tool.audit.denied` 可归因） |
| 回归 | 插件 ABI 不变；既有 12 个 `.so` 可加载 | ✅ | `pdk_register_tools` / `pdk_create_llm_provider` 保持可用；统一注册面全是**带默认实现**的虚函数 ⇒ 无 ABI 破坏 |

⚠️ **2026-12-04 口径变更（新增 #71「会话树 UX」）**：作者裁定在 baseline 补 1 条 ⇒ 分母 70 → **71**
⇒ 加权由 79.3%（55.5/70）变为 **78.9%（56.0/71）**，**O1 仍 = 53** ⇒ **两个门禁判定不变**
（78.9% ≥ 75% ✓；53 ≥ 53 ✓）。新增条目属 Phase 4.3 子项（tree UX），**不改变 Phase 3 的达成判定**。

⚠️ **口径提醒（重要）**：O1 = 53 **依赖 gap 复审的两处记账修正** —— **#31**（压缩不删除原始 entry）
⚠→✅ 与 **#50**（路由状态持久化）❌→🟡，两者都是**已落地却没记进 ✅ 的历史漏记**，**不是新增能力**。
引用「Phase 3 出口达成」时须一并引用 `docs/research/2026-12-03-pi-gap-reaudit.md`。
（此前记录的「O1 = 52 / 差 1 条」结论建立在漏记之上；#67 仍按作者裁定记 🟡，**不变**，且已不影响出口。）

---

## 二、Phase 3 交付物（9 个 OpenSpec change，全部归档）

| change | 对应条目 | 内容 | 守卫 |
|--------|----------|------|------|
| `2026-12-01-interfaces-json` | #65 #66 #69 #70 | `--print` / `--mode json`（严格 JSONL + delta-only）/ 有序关闭 / SDK `dispose()` / 删死 flag `--offline` | examples e2e |
| `2026-12-02-interfaces-rpc` | #67 #68 | `--mode rpc`（12 命令 + id 回显 + 带外/排队并发模型） | `test_pdk_chat_demo_rpc_mode` |
| `2026-12-03-interfaces-rpc-commands` | #67 | 3.1b：清单本体（33 条 + 11 条显式 N/A）+ 本批 11 条 ⇒ **22/33** | `test_pdk_chat_demo_rpc_commands`（10 例 / 91 断言） |
| `2026-12-02-extension-hook-wiring` | #36 | 3.2a：hook 通路接通（loader 转发 + `pdk_register_hooks` dlsym + `CoordinatorBackend` 透传 + E2E Deny） | `test_hook_wiring` / `_e2e` / `_hook_result_rewrite` |
| `2026-12-03-extension-event-catalog` | #53 | 扩展事件目录（15 主题）+ 门控面 + `transform_context`；**新 contract 头** `iextension_registry.h`（`PDK_CONTRACT_DEPS` 16→**17**） | `test_extension_registry`(12) / `_e2e`(2) / `test_pdk_chat_session_extension_events`(4) |
| `2026-12-03-extension-handler-composition-semantics` | #54 | 五类组合语义 + 逐订阅失败策略 + R1–R6 + 规范 `docs/specs/extension-events.md` | `test_extension_registry` 21 例 / 96 断言 |
| `2026-12-03-extension-persistent-state` | #55 | `IExtensionStateStore`（会话 `custom` entry ⇒ 重启可读回、不进上下文） | `test_extension_state_store` 5 例 / 16 断言 |
| `2026-12-03-extension-unified-registration` | #52 | **统一注册对象**（tool / command / provider 三面同入口 ⇒ **命令面 ABI 诞生**）；provider 统一路径优先 | `test_extension_registry` 25 例 + `_e2e` 3 例 |
| `2026-12-03-skills-per-turn-exposure` | #57 | **技能作用域** ⇒ 未列工具对模型不可见（复用 1.4 暴露度机制） | `test_pdk_chat_session_skill_scope` 5 例 / 24 断言（含会话 E2E + 负向探针） |

**Phase 3 期间另有 3 个架构/治理动作**（不在 change 序列里，但属同一批交付）：

| 项 | 内容 | 留痕 |
|----|------|------|
| **ADR-0091 §二.7.2 H1–H7** | hook / 扩展 handler 的**并发契约**（关闭状态行登记的「hook 并发契约无 ADR 归属」边界） | `.rddf/reviews/adr-0091-hook-concurrency-amendment.md`（oracle APPROVE + critic APPROVE_WITH_CONDITIONS） |
| **objective §6.2 P2 门禁** | 增补「且 插件能阻断一次危险工具调用」（两条通路均须 E2E 证据） | 同上 |
| **缺陷 B（链接层双析构）** | `g_cancellation_registry` 由 `shared_ptr` 改**非拥有观察指针** ⇒ 平凡可析构 ⇒ 插件卸载路径的 heap-use-after-free 结构上不可能 | `491107a` + TSan K=20 0 告警 |

---

## 三、Phase 3 期间的**质量债**（诚实登记，非遗留）

| 项 | 状态 | 归属 |
|----|------|------|
| **#67** 命令面 22/33（11 条显式 N/A） | 🟡（作者裁定） | `coding-agent-interfaces` |
| **#47 #48 #50** 虚拟模型路由族 | 🟡 | Phase 4.2 `coding-agent-model-metadata` |
| **#63** 「无内置沙箱」声明 | 🟡（第一句已有，缺第二/三句） | Phase 4.3 `coding-agent-session-ux-trust` |
| **hook / 扩展 handler 的并发条款** | ✅ 已补（ADR-0091 §二.7.2 H1–H7） | 但**实现侧**未加锁（H2/H3 是**契约**，不是实现）⇒ 插件作者须自行可重入 |
| **扩展 handler 的并发契约归属** | ✅ 已补（同上，H6） | — |

**未做（明确不在 Phase 3 范围）**：`session.before_fork` / `session.before_switch` 门控点**未接线**
⇒ **未进事件目录**（目录只列已接线主题 ⇒ 插件不会订阅沉默主题）。

---

## 四、Phase 3 的**归档与状态**（2026-12-03 终态）

- **active OpenSpec change = 0**（`ls -d openspec/changes/*/ | grep -v archive | wc -l`）。
- **提案状态**：`.rddf/improvements/` 99 份，索引由 `tools/gen-improvement-index.py` 生成（`--check` 一致）。
- **门禁基线**：core `ctest -LE must_realllm -j1 -E test_skill_interpreter` ⇒ **310/310**；
  examples ⇒ **44/44**；`adr_lint` ✓；`docs_drift_audit` **0 DRIFT / 0 WARNING**；
  `tests/test_sync_pdk_contract.sh` **0 错误**（contract 头 **17**）。

---

## 五、下一阶段：Phase 4（生态与 UX）

**排期与条目映射见 roadmap §六**（已更新：11 条工作面 + 现状 + 依赖 + 出口判据复算）。
**开工前置**：4.1 / 4.2 无前置；**4.3 需 D4（安全默认：Agent 模式 + 危险工具审批）签批**；
4.4（项目级 MCP）依赖 4.3。

**Phase 4 出口**（**阈值不变**）：加权 ≥88%（复审后可达 **92.1%**）、O1 ≥60（终态 **64**，起点 53）。

---

## 六、文档地图（谁回答什么）

| 问题 | 权威文件 |
|------|----------|
| Pi 哪条机制到位没有（逐条） | as-built **§三.2 逐条矩阵**（70 行） |
| 当前覆盖率 / O1 | as-built **§三** |
| 剩余缺口归谁 | as-built **§四.1**（17 条）+ roadmap §9.1 |
| Phase 4 排期 | roadmap **§六** |
| 决策判据 | ADR `## 状态` + `§五 Verification` |
| Pi 口径定义（冻结快照） | `docs/research/2026-11-27-pi-capability-baseline.md` §二 |
| 本次复审的取证与边界 | `docs/research/2026-12-03-pi-gap-reaudit.md` |
