# Design — deferred 工具按需激活（1.4b1）

## D1 — 激活集是 harness 的会话级成员（不进 registry）

`AgentHarness::activated_ : std::vector<std::string>`。

- **理由**：`ToolRegistry` 是引擎级、被多个 ChatSession 共享（`chat_session.cpp` 传的是同一个
  `*registry`），且其读路径**未加锁**（写路径靠外部同步）⇒ 激活集挂在它上面会跨会话泄漏 +
  竞争。harness 的生命周期 = `ChatSession::Impl` ⇒ 天然会话域（Oracle 建议 6）。
- **否决**：进程级全局激活集（跨 session 泄漏 + 并行 ctest 互染）。

## D2 — 激活语义 = 「按 kDirect 下发」

`build_tool_declarations(..., activated)`：`activated` 里的名字按 `kDirect` 归类 ⇒
自动获得完整 schema，且不再出现在 deferred 索引里。

- **否决**「改 registry 里的 `ToolMetadata::exposure`」：污染共享元数据 + 未加锁读路径竞争。
- **否决**「新建一张 per-session 覆盖表」：与激活集等价但多一层间接，收益为零。

## D3 — 每轮重算声明集

1.4a 的声明集在循环外算一次；激活后必须让**下一轮**看到新 schema ⇒ 声明集计算移入循环体。
每轮重算成本 = 一次 `list_metadata()` 遍历（工具量级个位数十）⇒ 可接受。

## D4 — 索引走 system message（不进 `tools` 数组）

ADR-0091 §2.5：「未暴露的工具不出现在 provider 的 `tools` 字段里」⇒ deferred 的 name/description
只能走 system 文本。格式：

```
[available tools] 以下工具当前未下发参数说明；按名调用即可激活，激活后下一轮会提供完整参数说明：
- <name> — <description>
```

已有 system 消息时**追加**到其尾部（不新开一条 system，避免多 system 语义歧义）；否则单独一条。

## D5 — 激活触发与执行时机

模型响应里的 tool_call 名字：
- 在声明集里 ⇒ 正常执行（无需激活）。
- 不在声明集、但在 deferred 索引里 ⇒ **激活**（加入 `activated_`）并**本轮照常执行**。
- 两者都不在 ⇒ 照旧被拒（`ToolNotRegistered`），**不**进入激活集（防止「叫一个不存在的名字」污染状态）。

「本轮执行」而非「本轮拒绝」的理由：模型已明确表达意图，工具也确实注册 ⇒ 拒绝只会浪费一轮；
而「下一轮才拿到 schema」正是按需发现的收益点。

## D6 — 计数语义（1.4a 的三计数随激活变化）

`tools_declared` / `tools_deferred` / `tools_hidden` 在**每轮**的 `harness.turn.start` 里上报，
取值 = 该轮重算后的声明集 ⇒ 激活后 `tools_deferred` 减 1、`tools_declared` 加 1（可机判）。

## D7 — 与「索引只给名字」的取舍

索引只含 name + description ⇒ 模型能**按名**激活，但不知道参数结构（首次调用可能参数不对）。
这是「按需发现」的成本控制点（省 token），代价是首次调用可能失败一次。1.4b2 的 `tool_search`
可改善「不知道名字」的检索，但**不**改变「激活前不给 schema」的取舍。

## 回滚

`activated_` 恒为空 ⇒ 行为与 1.4a 逐项等价 ⇒ 回滚 = 删除 harness 的 3 处激活逻辑 +
`build_tool_declarations` 的 `activated` 参数（默认空，调用点零改动）。
