# Design — 工具发现闭环（1.4b2）

## D1 — `tool_search` 是 harness 能力，不是 registry 工具

**决策**：由 `AgentHarness` 自己识别 `tool_calls` 里名为 `tool_search` 的调用并处理；**不**注册进
engine registry。

**理由**（Oracle 建议 8）：registry 是引擎级、被多个 ChatSession 共享（`chat_session.cpp` 传同一个
`*registry`）⇒ 把「按会话的检索能力」挂成 registry 工具就是跨会话状态泄漏，且 registry 的读路径未加锁。
harness 生命周期 = 会话 ⇒ 天然会话域。

**代价**：`req.tools` 里出现一个 registry 里没有的名字（`tool_search`）。这是**声明集**与
**执行回路**的有意区分：harness 自己实现该工具的执行。

## D2 — 检索算法：确定性关键词打分

- 名字精确 = 1000；名字前缀 = 500；名字包含某 token = +200；描述包含某 token = +50；
- 同分按名字升序（确定性）；上限 8 条；分词 = 空白切分 + 小写。
- **不做**向量/BM25（无依赖、无外部服务、可机判）。

**取舍**：关键词命中可能返回弱相关项（如查「read file」也会命中 `write_file`，因为共享 token「file」）
⇒ 靠**排序**表达相关度（更贴切者在前），而不是靠硬阈值丢弃。

## D3 — 策略放 contract 层（PDK 公开头可持有）

`AgentConfig` 需要持有策略 ⇒ 类型必须在 `agenticdsl/contract/*.h`（ADR-0021 §3.5：PDK 公开头只许
依赖 contract）。故新增 `include/agenticdsl/contract/tool_exposure_policy.h`；
它 include `common/policy/execution_policy.h`（`ToolExposure` 的定义处）——与既有
`contract/itool_registry.h` 的依赖形态一致。

## D4 — 策略优先级：元数据 < 策略规则 < 排除名单

1. `ToolMetadata::exposure`（工具作者的静态默认）
2. `ToolExposurePolicy::exposure_rules`（宿主/用户覆盖；**后出现者覆盖**先出现者 ⇒ 顺序即优先级）
3. `ToolExposurePolicy::excludes`（排除 ⇒ 视同 hidden：不下发、不可按名调用、审计可见）

**为何排除视同 hidden 而不是「未知」**：排除是**用户主动**隐藏，语义与 hidden 一致（不可枚举），
审计侧靠 `hidden` 计数区分即可。

## D5 — 策略文件 fail-fast（不静默忽略）

用户显式写的策略若被静默忽略，会造成「以为生效了、实际没生效」的错觉 ⇒ 非法内容一律报错退出。
**文件不存在不是错误**（默认无策略）。

## D6 — CLI 只覆盖白名单与排除名单，不覆盖 exposure 规则

`--tools` / `--no-tools` 是**会话级收窄**（CLI 是一次性运行的意图），而 exposure 规则是**策略**；
两者分开 ⇒ CLI 不能偷偷改「哪些工具是 deferred」。`--no-tools` 的实现是往策略的 `excludes` 追加。

## D7 — 策略在启动时读一次（不热加载）

热加载需要文件监听 + 跨会话一致性 ⇒ 本期不做；进程内策略不变（会话级共享同一份只读策略对象）。
