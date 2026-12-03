# Spec — 技能作用域（Pi #57 残余）

## ADDED Requirements

### Requirement: 技能作用域 MUST 收窄模型可见的工具集

当技能作用域生效时，harness MUST 把**作用域之外**的已注册工具排除出模型可见集，
且排除 MUST 复用既有的暴露度机制（被排除的工具视同 `kHidden`：**不下发给模型**、
不进按名索引、按名调用被拒）。

harness MUST NOT 自行判断「什么是技能」：作用域 MUST 由宿主提供的解析器给出
（`nullopt` = 无作用域）。

宿主侧解析器 SHOULD 依据「上一轮最后一次工具调用」决定当前作用域。

#### Scenario: 作用域生效时未列出的工具不下发

- GIVEN 一个注册了 A / B / C 三个工具的 harness
- AND 解析器返回只含 A 的作用域
- WHEN harness 发起一轮模型请求
- THEN 该请求的工具声明集 MUST **只含** A
- AND 声明集中 MUST NOT 出现 B / C

#### Scenario: 作用域外的工具按名调用被拒

- GIVEN 解析器返回只含 A 的作用域
- WHEN 模型按名调用 B
- THEN 该调用 MUST 被拒绝（视同 `kHidden`）

#### Scenario: 空作用域 ⇒ 模型看不到任何工具

- GIVEN 解析器返回**空列表**
- WHEN harness 发起一轮模型请求
- THEN 该请求的工具声明集 MUST 为空

#### Scenario: 无作用域 ⇒ 声明集不变

- GIVEN harness 未配置解析器（或解析器返回 `nullopt`）
- WHEN harness 发起一轮模型请求
- THEN 声明集 MUST 与不启用本能力时一致（既有行为零变化）

### Requirement: 技能声明 `allowed-tools` 后 MUST 在模型读入该技能后生效

技能 frontmatter 的 `allowed-tools` MUST 被解析到技能条目上；当模型**读入**该技能的
`SKILL.md` 后，该技能的 `allowed-tools` MUST 成为后续轮次的作用域
（未列出的工具对模型不可见），且作用域 MUST 持续生效直到读到另一个技能或解除。

`allowed-tools` **显式声明且为空** MUST 与**未声明**区分：
前者表示「不许使用任何工具」（作用域 = 空列表），后者表示「不限制工具」（无作用域）。

#### Scenario: 读入 SKILL.md 之后的一轮收窄

- GIVEN 某技能 `demo-skill` 的 `SKILL.md` 声明 `allowed-tools: demo/allowed`
- AND 模型在第 1 轮调用文件读工具读入该 `SKILL.md`
- WHEN harness 发起第 2 轮模型请求
- THEN 第 2 轮的声明集 MUST 只含 `demo/allowed`
- AND MUST NOT 含技能未列出的其他工具

#### Scenario: 未声明 allowed-tools 的技能不收窄

- GIVEN 某技能的 `SKILL.md` **没有** `allowed-tools` 键
- WHEN 模型读入该 `SKILL.md`
- THEN 后续轮次的声明集 MUST 与无作用域时一致

#### Scenario: 隐藏技能不参与作用域

- GIVEN 某技能声明了 `disable-model-invocation: true`
- WHEN 该技能的 `SKILL.md` 被读取
- THEN 它 MUST NOT 改变模型可见的工具集（模型看不见的技能不构成作用域）
