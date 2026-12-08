# Spec — PDK 独立仓同步（发布面与源码一致）

## ADDED Requirements

### Requirement: 已发布到 PDK 独立仓的头 MUST 与主仓一致

凡出现在 `scripts/sync-pdk.sh` 的 `PDK_CONTRACT_DEPS` 与 `PDK_HEADER_DEPS` 中的头，
其**已发布副本** MUST 与主仓源文件**逐字节一致**。
主仓改动这类头之后，发布面 MUST 在本轮内被同步。

#### Scenario: 发布副本滞后是可检测的

- GIVEN 主仓的 `src/common/policy/execution_policy.h` 被改动
- AND 该文件在 `PDK_HEADER_DEPS` 里 ⇒ 它会被同步到独立仓
- WHEN 比较独立仓的已发布副本与主仓源文件
- THEN 差异 MUST 可被 `diff` 检测出来（不得靠 `git log` 推断）

#### Scenario: 同步后的发布副本与主仓逐字节一致

- GIVEN 一次成功的同步
- WHEN 逐字节比较独立仓的发布副本与主仓源文件
- THEN 差异 MUST 为空

### Requirement: 发布前 MUST 确认独立仓工作区干净

独立仓的同步 MUST 在发布前确认工作区无本地改动。
同步脚本使用 `git add -A` ⇒ 未确认的本地改动 MUST NOT 被发布出去。

#### Scenario: 脏工作区不被发布

- GIVEN 独立仓工作区存在本地改动
- WHEN 执行同步
- THEN 该改动 MUST NOT 出现在发布的 commit 里
- AND 同步 MUST NOT 把无关内容发布出去

### Requirement: 独立仓的发布 MUST 通过其自身的验证

同步 MUST 包含独立仓自身的构建 + 测试 + examples 执行 ⇒ 证明同步没有破坏独立仓。

#### Scenario: 同步后独立仓仍可构建并通过测试

- GIVEN 一次成功的同步
- WHEN 在独立仓执行其自身的构建与测试
- THEN 构建 MUST 成功
- AND 全部测试 MUST 通过
- AND examples MUST 可执行

### Requirement: 独立仓的独有内容 MUST NOT 被同步覆盖

独立仓自有的内容（独立测试目录、examples）MUST NOT 被同步覆盖或删除。

#### Scenario: 独有内容被保留

- GIVEN 独立仓存在自有的测试与示例目录
- WHEN 执行同步
- THEN 这些目录 MUST 被保留
- AND 同步 MUST NOT 删除或覆盖它们
