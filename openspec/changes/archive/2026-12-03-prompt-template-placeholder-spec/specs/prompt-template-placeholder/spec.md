# Spec — prompt 模板占位符规范（Pi #58）

## ADDED Requirements

### Requirement: prompt 模板 MUST 支持位置参数与默认值占位符

prompt 模板正文 MUST 支持 `$N`（位置参数，含**多位**数字）、`$@`（全部参数）、
`${N}`（≡ `$N`）与 `${N:-default}`（`$N` 缺失**或为空**时的默认值）。
未提供的参数 MUST 展开为**空串**；`$@` MUST 以单空格连接全部参数。

展开 MUST 落在**单一公共实现**上（各调用方不得各写一份），且该实现 MUST 是
**header-only**（无链接依赖，core / PDK / 插件任一层可用）。

#### Scenario: 位置参数按位置展开

- GIVEN 一个正文为 `请审查 $1 的改动（作者 $2）` 的模板
- WHEN 以参数 `src/a.cpp alice` 调用
- THEN 展开结果 MUST 为 `请审查 src/a.cpp 的改动（作者 alice）`

#### Scenario: 缺参数展开为空串

- GIVEN 一个正文含 `$2` 的模板
- WHEN 只提供一个参数
- THEN `$2` MUST 展开为**空串**（不报错、不留占位符原文）

#### Scenario: 默认值兜底

- GIVEN 一个正文含 `${1:-fallback}` 的模板
- WHEN 以**空**或**未提供**的第一个参数调用
- THEN 展开结果 MUST 为 `fallback`
- WHEN 以非空的第一参数调用
- THEN 展开结果 MUST 为该参数值

#### Scenario: 全部参数

- GIVEN 一个正文含 `$@` 的模板
- WHEN 以 `a b c` 调用
- THEN `$@` MUST 展开为 `a b c`（单空格连接）

### Requirement: 模板参数 MUST 按 shell 风格切分

模板参数 MUST 在展开**之前**按 shell 风格切分：引号外的空白分隔参数；
双引号内保留空白且 `\` 转义下一个字符；单引号内**全字面**；引号外的 `\` 转义下一个字符。
空引号 MUST 产出**一个空参数**；未闭合引号 MUST 把其余内容整体作为该参数（不报错）。

#### Scenario: 引号内的空格不被切分

- GIVEN 一个正文含 `$1` 的模板
- WHEN 以 `"two words" 'three words'` 调用
- THEN `$1` MUST 为 `two words`
- AND `$2` MUST 为 `three words`

#### Scenario: 空引号是一个空参数

- GIVEN 一个正文含 `$1` 的模板
- WHEN 以 `""` 调用
- THEN 展开结果 MUST 含**一个**空参数（而非「没有参数」）

### Requirement: 模板展开 MUST 保留历史占位符语义

`$ARGUMENTS` MUST 继续表示**原始**参数串（未经切分、含引号），
且 MUST **仅在首个出现处**被替换；正文**不含任何占位符**时，
参数 MUST 继续追加到正文末尾（末尾补换行）。

⇒ 既有模板的展开结果 MUST 与本规范引入前**逐字节相同**。

#### Scenario: $ARGUMENTS 仍是原始串且只替换首个

- GIVEN 一个正文为 `参数：$ARGUMENTS` 的模板
- WHEN 以 `a b` 调用
- THEN 展开结果 MUST 为 `参数：a b`
- AND 以 `"a b"` 调用时 MUST 为 `参数："a b"`（**引号不被吃掉**）

#### Scenario: 无占位符时参数追加到末尾

- GIVEN 一个正文为 `固定正文` 的模板
- WHEN 以 `extra args` 调用
- THEN 展开结果 MUST 为 `固定正文\nextra args`

### Requirement: 未知占位符 MUST 原样保留

模板正文里的未知 `$x` 与未闭合的 `${` MUST **原样保留**（不得被静默吞掉），
以便模板作者能看出写错的占位符。`$$` MUST 展开为字面 `$`。

#### Scenario: 未知占位符不被吞掉

- GIVEN 一个正文为 `unknown $x here` 的模板
- WHEN 展开
- THEN 结果 MUST 含 `unknown $x here`（`$x` 原样）

#### Scenario: 双美元是转义

- GIVEN 一个正文为 `cost: $$5` 的模板
- WHEN 展开
- THEN 结果 MUST 为 `cost: $5`
