# 设计 — 技能作用域（Pi #57 残余）

## D1. 可见性用「暴露度策略」，不新造开关

需求是「未列出的工具**对模型不可见**」。仓里已有这个语义的两处实现：

1. `build_tool_declarations(..., ToolExposurePolicy*)`（ADR-0091 §2.5：声明集 = 暴露度策略的输出）；
2. `ToolExposurePolicy::excludes` ⇒ 命中者视同 `kHidden`（不下发、不进索引、按名调用被拒）。

⇒ 本 change **只做映射**：把「作用域外的已注册工具」放进 `excludes`。

**被否的替代方案**：在 harness 里加 `visible_tools_` 成员并在每处声明集构造点手写过滤 ⇒
三处过滤点（声明集 / 索引 / 按名调用）迟早不同步（`kHidden` 的三处一致性已经由
`ToolExposurePolicy` 统一过了）。

## D2. harness 侧只暴露 **seam**，语义由提供方定

`HarnessConfig::skill_scope_resolver`：

```
(std::string tool_name, std::string arguments) -> std::optional<std::vector<std::string>>
```

- `nullopt` ⇒ 无作用域（模型看到全部工具，**既有行为逐字不变**）；
- 列表（含空列表）⇒ 该作用域下模型只应看到这些工具。

**为什么 harness 不做「技能」判断**：harness 是通用 turn 循环（ADR-0090），技能是**宿主概念**
（发现目录、frontmatter、用户/项目覆盖规则都在宿主侧）。把技能判断写进 harness ⇒ harness 依赖
`request_assembly` 的技能发现，把「通用循环」和「某个宿主功能」绑死。

**惰性**：解析器**每轮**都会被调用一次（无作用域时开销 = 一次通常为空的名字比较）。

## D3. 会话侧的「技能被读入」判据 = 文件读 + 路径命中 SKILL.md

本仓的技能调用路径是 **模型读入 `SKILL.md`**：system 的 `<available_skills>` 段只给
name/description/location（Pi 的设计目的就是不让技能列表撑爆上下文）。

⇒ 会话这样判定：

1. 工具调用是「读文件」类 —— 优先看**元数据**（`read_only == true` 且 `domain ∈ {fs, file}`），
   退化才看名字约定（`read` / `*/read`）⇒ 不把「叫 read 就是文件读」写死；
2. 参数里的路径（`path` / `file` / `filename`）命中某个**已发现技能**的 `location`
   （绝对路径相等，或后缀相等以容忍相对路径）；
3. 命中 ⇒ 作用域 = 该技能 `allowed-tools`；**未声明** ⇒ 解除作用域。

**粘性**：作用域持续生效直到读到另一个技能（模型读完技能后可能连续多轮只用该技能的工具；
每轮重新解析会把作用域丢在第 2 轮 ⇒ 技能就形同没生效）。

**为什么不用「`disable_model_invocation` 的技能不参与」以外的过滤**：模型看不见的技能
不会被读入 ⇒ 天然不参与；`disable_model_invocation` 只影响注入，不影响「被读入」（宿主可显式
调用）⇒ 解析时显式跳过它（否则宿主调用一个隐藏技能会悄悄改模型的可见集）。

## D4. 空列表 vs 未声明：**必须区分**

`allowed-tools:`（值是空）与**没有**这个键完全不是一回事：

- 没有键 ⇒ 技能不限制工具；
- 空的键 ⇒ 技能**不许用任何工具**（模型看不到任何工具）。

⇒ `SkillEntry` 带 `has_allowed_tools`（`parse_skill_frontmatter` 已区分），解析时按
`has_allowed_tools` 决定「设成空列表」还是「解除作用域」。

## D5. 与子进程 `SkillCapability` 的关系：同一份声明，两个消费面

`allowed-tools` 已有执行侧消费面（`SkillInterpreter::dispatch_call_tool` ⇒ 子进程越权调用被拒）。
本 change 加的是**模型侧**消费面（可见集收窄）。

⇒ 两处**读同一份 frontmatter**，语义一致；**不合并**：可见性是软约束（模型看不到也就不调），
子进程校验是硬约束（越权必拒）。少了后者，前者的收窄只是提示。

## D6. 记录「最后一次工具调用」的位置：harness

作用域解析需要「上一轮最后一次工具调用」。harness 已持有 tool 批次结果
（`batch.outcomes`）⇒ 在派发完 `tool.after_call` 后记录**最后一个** outcome 的
name + arguments。放在会话侧需要复制一份批次结果 ⇒ 两处真相。
