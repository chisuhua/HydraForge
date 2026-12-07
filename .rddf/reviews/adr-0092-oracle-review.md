# D4 ADR（ADR-0092）的 oracle 审查记录与事实核对

> **日期**：2026-12-07 ｜ **对象**：`.rddf/adr-drafts/adr-0092-external-tool-security-defaults.md`
> **审查者**：oracle `ses_db0990ef8ffeIux0OWd9qyESxD`（只读）
> **判定**：**REJECT**（9 条实质意见）｜ **调用方逐条核实：全部成立**
> 本文件是**审查留痕**（过程日志），不进 ADR 正文 —— 按 `prompts/build.md`
> §architect 产出形态契约的「正文三层分离」：正文只留决策 + 选项 + 后果 + Verification。

## 一、结论：v1 有两处会误导 4.3 的硬错误

| # | v1 的写法 | 事实 | 为什么危险 |
|---|---|---|---|
| 1 | D1 表格：「plan 列 = 非 ReadOnly 一律**问**」 | `PlanModePolicy::should_execute` **恒 `false`**（`plan_mode_policy.h:36-39`），`ApprovalHandler::process_request` **第一步**就 `return false`（`approval_handler.cpp:41-44`），ADR-0031:574 的对照表也写「should_execute 拒绝 ⇒ 工具不被执行**且不触发审批**」 | 4.3 会去实现一个**永不弹出的审批 UI** |
| 2 | D2 用「`exposure` 兼职审批门」作为**不放开 `direct` 的理由** | 那是**实现债**。真正的因果链是「代码把该字段当开关 ⇒ 放开会落进缺省放行 ⇒ 所以**暂时**不许」。且归因错：exposure 来自**用户配置文件** `~/.hydraforge/mcp.json`（`mcp_config.cpp:140-155`，缺省 `model_only`），不是「server 声明」 | 把债写成决策 ⇒ 未来解耦必须改 ADR；归因错还会误导 4.4 的信任边界讨论 |

两条都已在 v2 订正（v1 原文在 ADR 的 §附.1 留作追溯）。

## 二、oracle 的核心发现：执行路径是**四条**，不是两条

这一条是 v1 最严重的结构性漏项。v1 把世界切成「CoordinatorBackend / 裸 ToolCoordinator」，
恰好抹掉了"连判定都不发生"的那条。

| # | 路径 | 元数据来源 | MCP 的审批意图是否存活 |
|---|---|---|---|
| 1 | `CoordinatorBackend`（harness） | 批次快照 `meta_by_name`（`tool_call_executor.h:288-291`） | ✅ |
| 2 | `execute_tool_calls` 无 backend、只给 gate | 同上（`:297-303`） | ✅ |
| 3 | 裸 `ToolCoordinator`（command） | **现场构造**：`fork_command.cpp:31-37` / clone / branch | ❌ **丢失** |
| 4 | 裸 `ToolCoordinator`（DSL / `NodeExecutor`） | **现场构造**：`node_executor.cpp:528-530` 只填 name + `category=Execute` | ❌ **丢失** |
| — | 无 coordinator（直调 `registry.call_tool`） | 无（`node_executor.cpp:564-568`） | ❌ **连判定都不发生** |

**可推演的后果**（oracle 推断，我核对代码后确认成立）：
- 路径 4 上策略看到 `force_approval_always=false` + `category=Execute` ⇒
  `YoloModePolicy::can_skip` 返回 true（`yolo_mode_policy.cpp:19`）⇒ **连回调都不进**。
- Agent 档下这条路径"看起来会问"，是 `requires_approval_in_agent` 默认 `true` **恰好兜住**
  —— 巧合，不是保证。
- **无告警**：元数据在节点里被合成，没人会发现 `mcp__*` 的强制位被丢掉。

**这条缺口仓库另一处已登记**：`docs/adr/adr-0073-tool-json-schema-contract.md:167`
「其他宿主未注入时直调 `call_tool` ⇒ 同时缺审批门 / 校验 / 审计」。

## 三、负向探针实测（oracle 建议，已跑并还原）

> 目的：确认「D1 目前有没有测试守住」。结论：**没有**。

```
改  src/common/mcp/mcp_registry.cpp:91
    ApprovalPolicy{true, true, false, true}  →  {true, true, false, false}   // 摘掉 force 位
跑  cmake --build build-test --target test_mcp_tool_registry
    ctest --test-dir build-test -R test_mcp_tool_registry
⇒   100% tests passed, 0 tests failed out of 1        ← 仍然全绿
```

⇒ 两点结论，都写进了 v2 的 Verification 组 A 的 A2：
1. **v1 的 V1 判据（grep `force_approval_always|ApprovalPolicy{`）毫无判别力** —— 改值仍命中；
2. **该字段当前零守卫** —— `test_mcp_tool_registry.cpp` 只在 `:348` 手搓 meta、
   `:224-325` 只断言 exposure 与 hints，**没有**对 `build_mcp_tool_metadata` 审批字段的断言。

⚠️ 探针已**完全还原**（`git status --short src/common/mcp/` 为空）。

## 四、其他被采纳的 finding（v2 已逐条处置）

| # | finding | v2 处置 |
|---|---|---|
| 1 | `mcp_registry.cpp:91` 的 `requires_approval_in_yolo = false`，而 D1 主张"yolo 也问" ⇒ 保证来源是**实现耦合**（`YoloModePolicy` 不读该字段），第三方按契约读字段会在 yolo 放行 | D1 附要求：**四字段须与矩阵逐格一致**（含 `yolo == true`）并由测试钉住；并说明当前为什么"看起来对" |
| 2 | `PlanModePolicy` 不读 `requires_approval_in_plan`、`YoloModePolicy` 不读 `requires_approval_in_yolo` ⇒ 四字段里两个是死的 | 附.3 登记为残留 |
| 3 | `plan_mode_policy.h:21` 注释「ReadOnly 也需要审批以显示计划」与实现相反 | 附.3 登记，并写明「ADR 采信实现行为，该注释待订正」——避免"照注释改代码就违规"的暗雷 |
| 4 | `hidden` 被塞进"安全允许集合"，但它的执行闸口只有可选的 `is_model_hidden`（默认空 = 不启用），注册表 `call_tool` 不查 exposure | D2 代价段第 3 条明写「`hidden` 不比 `direct` 更安全」；允许集合保留它是对的，但**不得**读成"它带审批属性" |
| 5 | 允许集合里**没有任何合法的上下文节省手段**（`model_only` 带完整 schema、`hidden` 不可用） | 代价段第 2 条订正（v1 写"至少还有 hidden 可选"是误导） |
| 6 | D3 取代清单不全：漏 `design.md:125`（D5 四档）、归档 `tasks.md:58`（8c 冲突待裁）、归档 `spec.md:91-95` / `:125-130`（**无路径限定的 MUST**） | D3 扩成 5 条清单 |
| 7 | v1 写「以其 `D9` 条目指向本 ADR 为取代关系的证据」—— **当天即假**（`design.md:164-169` 无任何指向） | 删除该句，改为「归档正文不动，取代关系只在本 ADR 与 `docs/active-status.md` 索引中成立」 |
| 8 | `execution_policy.h:107` 的 `read_only` 注释「可用于免审批判定」与 D1 矛盾 | D1 须**显式取代**该注释；选项表 B 也点出它是"后人最容易照抄的合法路径" |
| 9 | D4 在 demo 的真实失败模式：stdin 被 `StdinInputSource` 占（`stdin_input_source.cpp:66-86` poll `STDIN_FILENO`）；headless 下默认超时 **300s**；`CoordinatorBackend` 的 gate 与 host_callback 共用递归锁且跨"等人"持有 | D4 加两条可机判前提（独立 transport / 无 TTY 立即 fail-closed）+ 登记 head-of-line blocking |
| 10 | v1 写「实现改动 = 0（现状即此）」漏了全局结论：今天 MCP 工具在任何受治路径上**都跑不通**（`main.cpp:748-763` 自己写着） | 代价段第 4 条：**4.3 的定位是"MCP 第一次可用"，不是"加固"** |
| 11 | Verification 的 V3/V4 是"缺陷还在"的判据（红的时刻正是修好的时刻），且会拦住解耦 change | 删除；改为三组（A 不变量 / B 待满足 / C 失效条件） |

## 五、row 校准（低优先，v2 已顺手改）

- `mcp_types.cpp:13-19` → 实际 `:11-29`（解析函数整体）
- `mcp_registry.cpp:64-66` → 实际 `:63-67`

## 六、需作者裁决的三点（审查方不代定）

1. **`force_approval_always` 是否允许承载「来源」语义**？还是另立 provenance 判据
   （`meta.domain` 已是 `mcp:<server>`）/ 新增字段？—— 影响未来所有策略实现。
   背景：该字段在文档里已同时意味着「危险度」（ADR-0004 `:813-814`）与「拒绝」
   （`:824-825` 把 `Deny` 映射成它），D1 再叠第三层容易让消费者读错。
2. **`hidden` 是否仍留在允许集合**？若留，是否接受明文「它不提供任何审批属性」？
3. **签批后的 `Status` 取值**（按 `docs/adr-management/STATUS-GLOSSARY.md`）：
   D4 未落地时取 `✅ Approved`（已批准 + 一项 open）还是 `❌ Not Implemented`
   （已批准但代码无对应实现）？注：本 ADR 的实现改动确实为 0，但**部分判据已满足**
   （A3），所以两者都有依据 —— 这是分类判断，需作者定。

## 七、预算与下一步

- oracle 已用 **1 轮**（判 REJECT）；architect 行预算 = oracle 1 + critic 1，BLOCKER 允许 1 次复审。
- v2 已送 critic（`arch` 档）。
- critic 通过后：作者签批 → 迁入 `docs/adr/adr-0092-*.md` → 转 `Status` → 在
  `docs/active-status.md` 登记取代关系（5 处）。
