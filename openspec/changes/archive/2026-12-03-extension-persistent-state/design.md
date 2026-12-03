# 设计 — 扩展可持久化自定义状态（Pi #55）

## D1. 落点：会话 entry 层（不是新造一个状态文件）

ADR-0079 v1.3 D18 的 **append-only entry + 表驱动投影**已 ship，且 `custom` 在
entry 类型清单内 ⇒ 扩展状态直接落成 `type: "custom"` 的 entry。

**被否的替代方案 ①**：另起一个扩展状态文件（`<persist_dir>/extensions/<id>.jsonl`）。
❌ 「状态在哪、怎么恢复、怎么和会话对齐」会有**两个答案**；且扩展状态与会话**脱钩**
⇒ 换会话时状态要么跟随（语义不清）要么丢失（预期不符）。

**被否的替代方案 ②**：把状态塞进消息 entry（`content`）。
❌ 消息 entry 会进模型上下文 ⇒ 扩展状态污染对话（且 `custom` 类型存在的意义正是
「不进上下文但计统计」，与 `usage` / `compaction` 同口径）。

## D2. entry 形状

```
{"id": "...", "parent_id": "...", "branch_id": "main",
 "content": null, "type": "custom",
 "meta": {"extension_id": "<插件标识>", "payload": <任意 JSON>}}
```

- `content` 恒 `null`（非消息 entry 的既有约定，老读取器按 `is_object()` 过滤 ⇒ 干净降级）；
- `meta` 的两个键是**本仓自定**的（ADR-0079 D18 只规定 entry 形状，不规定 `custom`
  的 meta 内容）⇒ 读侧据此过滤。

## D3. 读路径 = 当前分支的 entry 链

`build_context_entries(last_entry_id())` ⇒ root-first 的链（**追加顺序**）⇒
过滤 `type == "custom"` 且 `meta["extension_id"]` 匹配 ⇒ 按扩展 id 聚合。

- **为什么用链而不是文件序**：`build_context_entries` 是**既有公共 API**
  （`/tree` 与回放共用），且按 parent 链 ⇒ 分支语义正确（fork 出去的分支不串状态）。
- **重启后读回**：`open()` 只 seed 计数器，**不**把文件读进内存索引 ⇒ 恢复路径是
  `open()` + `load_jsonl()`（与 `ChatSession::hydrate_from_resume` 一致）⇒
  守卫用例照此模拟「重启」。

## D4. 投影：把 `custom` 认作**已知**类型

`project_path` 的类型分支里，`custom` / `custom_message` 原本落进
「未知 type ⇒ 跳过 + WARN」（那分支是给**版本错配 / 文件损坏**用的）。

ADR-0079 v1.3 D18 的 entry 类型清单**已含** `custom` / `custom_message`
⇒ 它们是**已知**类型 ⇒ 投影应**静默跳过**（与 `usage` / `compaction` 同组）。

⚠️ 这是**对齐既有 ADR 的类型清单**（事实登记），不是新增决策。

## D5. 生命周期与归属

- 状态存储 = **会话** ⇒ 与会话同生命周期（会话文件删了，状态也没了 —— 这是预期）。
- `IExtensionStateStore` 由**宿主**创建并注入扩展注册对象（ADR-0069 §8.1 的归属规则）。
- 写失败（未 open / 磁盘错误）⇒ 返回 false（由调用方决定重试）⇒ **不静默丢**。

## D6. 实现放 `src/core/` 而不是 `src/common/`

`ExtensionStateStore` 依赖 `SessionManager`（core 层符号）⇒ 放 `agenticdsl_common`
会让**链接 common 的 PDK .so**（temporal_agent 等）出现未定义符号
（common 被链进 PDK 插件，见根 `CMakeLists.txt` 的 PIC 注释）。

⇒ 实现放 `src/core/`（进 `agenticdsl_core`）⇒ 契约头仍留在 contract 层（ABI 面）。
