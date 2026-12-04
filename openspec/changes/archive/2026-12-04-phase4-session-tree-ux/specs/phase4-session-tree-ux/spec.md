# Spec — Phase 4.3 子项：会话树 UX 对齐（#71）

## ADDED Requirements

### Requirement: 切换分支 MUST 真的切换分支

命令 `/tree <id>` MUST 真的把当前分支切换到目标分支（并附上分支摘要），
且 MUST NOT 在未切换时声称已切换。未找到目标分支或摘要失败时 MUST 失败并给出可读原因，
且 MUST NOT 留下「已切换一半」的状态。

不带参数的 `/tree` MUST 保持**只渲染**的既有行为（不变）。

#### Scenario: 指定分支后当前分支确实改变

- GIVEN 一个含多个分支的会话
- WHEN 用户执行 `/tree <目标分支>`
- THEN 当前分支 MUST 变为该分支
- AND 再次渲染会话树时 MUST 显示该分支为当前分支

#### Scenario: 切换 MUST 附上分支摘要

- GIVEN 一个含多个分支的会话
- WHEN 用户执行 `/tree <目标分支>`
- THEN 会话 MUST 记录一条**分支摘要** entry

#### Scenario: 目标不存在 ⇒ 可读失败且不切换

- GIVEN 一个不存在的分支标识
- WHEN 用户执行 `/tree <不存在的分支>`
- THEN 命令 MUST 以可读原因失败
- AND 当前分支 MUST 保持不变

#### Scenario: 输出 MUST 与事实一致

- GIVEN 一次成功的分支切换
- WHEN 命令返回结果
- THEN 该结果 MUST 表明切换已发生
- AND 一次失败的切换 MUST NOT 表明切换已发生

### Requirement: 选中用户消息 MUST 把其文本放回输入侧，并在提交后创建新分支

`/tree <用户消息 id>` MUST 把该条**用户消息**的文本放进**输入侧**（下一次提交的位置），
供用户编辑；该条消息提交时 MUST 落在**新建的分支**上，且**原分支 MUST 保持不变**。

被选中的条目若**不是**用户消息，MUST 拒绝并给出可读原因，且 MUST NOT 改动任何状态。

#### Scenario: 文本回到输入侧

- GIVEN 一条用户消息
- WHEN 用户执行 `/tree <该消息 id>`
- THEN 该消息的文本 MUST 出现在输入侧（下一次提交的输入里）

#### Scenario: 提交后新分支出现且原分支不变

- GIVEN 上一步回填的文本被用户编辑并提交
- WHEN 该提交落盘
- THEN 会话 MUST 新增一条分支（承载这条提交）
- AND 原分支的 entry 链 MUST 保持不变

#### Scenario: 选中非用户消息 ⇒ 拒绝

- GIVEN 一条 assistant 消息
- WHEN 用户执行 `/tree <该消息 id>`
- THEN 命令 MUST 以可读原因失败
- AND MUST NOT 改动输入侧或任何分支

### Requirement: `/fork` MUST 创建新会话，`/branch` MUST 在当前会话内开分支

`/fork` MUST 从较早的用户消息派生出一个**新会话**（原会话文件 MUST 保持不变）。
`/branch` MUST 在**当前会话内**新建一条分支。

两者 MUST 是**不同的命令**（不得同名不同义）；`/branch` MUST NOT 被叫作 `/fork`。

#### Scenario: `/fork` 产生新会话

- GIVEN 一个含多轮对话的会话
- WHEN 用户执行 `/fork`
- THEN MUST 存在一个**新的会话标识**
- AND 原会话文件 MUST 保持不变

#### Scenario: `/branch` 在同会话内开分支

- GIVEN 一个会话
- WHEN 用户执行 `/branch`
- THEN 当前会话 MUST 新增一条分支
- AND MUST NOT 产生新的会话文件

### Requirement: 克隆 MUST 只复制当前活跃分支

`/clone` MUST 产生一个新会话，其内容 MUST 只包含**当前活跃分支**的条目链；
其它分支的条目 MUST NOT 出现在新会话中。

#### Scenario: 克隆后不含其它分支的条目

- GIVEN 一个含两个分支的会话
- WHEN 用户执行 `/clone`
- THEN 新会话 MUST 只含当前活跃分支的条目
- AND 另一分支的条目 MUST NOT 出现在新会话中

#### Scenario: 导出保持父子关系

- GIVEN 一个含多轮对话的分支
- WHEN 该分支被导出为新会话
- THEN 新会话的条目 MUST 保持原有的父子关系

### Requirement: 未切换的既有行为 MUST 保持不变

不带参数的 `/tree` MUST 仍然只渲染会话树；会话的存储形态（追加式条目树、条目类型、上下文重建方式）
MUST NOT 因本能力而改变。

#### Scenario: 无参渲染不变

- GIVEN 一个会话
- WHEN 用户执行 `/tree`（不带参数）
- THEN MUST 只渲染会话树
- AND MUST NOT 切换分支
- AND MUST NOT 改动输入侧
