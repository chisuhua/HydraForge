# Spec — Pi 对齐验收债收口（守卫缺口）

## ADDED Requirements

### Requirement: RPC 排队路径 MUST 把命令异常转成可诊断的错误响应

RPC 排队路径（worker 线程）执行命令时抛出的异常 MUST 被捕获并转成
`ok:false` + `error.code="command_failed"` 的响应；进程 MUST NOT 因未捕获异常而终止。

该要求 MUST 有**可回归的守卫**：守卫 MUST 用**真实产品路径**制造异常
（不是测试专用的故障注入开关），并断言**可观测事实**（响应形态 / 错误信息 / 进程存活）。

#### Scenario: 排队命令抛异常仍回错误响应

- GIVEN 一个已注入 `SessionManager` 但**未 `open()` 会话**的 ChatSession
  （⇒ `flush_append` 会抛「no session opened」）
- AND 一个以 `set_model` 命令触发该异常的 RPC handler
- WHEN 提交该命令
- THEN 响应 MUST 回显请求的 `id`
- AND 响应 MUST 为 `ok:false` 且 `error.code` MUST 为 `command_failed`
- AND 错误信息 MUST 可读（点名真实失败原因）
- AND 进程 MUST 继续存活（后续命令 MUST 仍能得到响应）

#### Scenario: 失败命令不毒死队列

- GIVEN 一个先失败、再成功的两条命令序列
- WHEN 两条命令依次提交
- THEN 第二条命令 MUST 仍得到 `ok:true` 的响应

### Requirement: 带外路径的异常兜底 MUST 记录其可达性边界

RPC 带外路径（读线程）同样 MUST 捕获异常并转成错误响应。
当该路径当前**没有可达的抛异常命令**时，实现 MUST **书面记录**这一边界
（哪些命令不抛、为什么），而 MUST NOT 用「结构上不可达的断言」冒充守卫覆盖；
该路径取得可达触发点后 MUST 补一条带外用例。

#### Scenario: 边界被书面记录

- GIVEN 带外命令集（abort / shutdown / get_state / steer / follow_up / clear_queue /
  get_available_models / get_commands）
- WHEN 审阅其异常兜底
- THEN MUST 有**书面结论**说明该路径当前无可达抛异常点及其原因
- AND MUST 记录「取得可达触发点后补带外用例」的待办落点

### Requirement: frontmatter 派生的能力面 MUST 有端到端的拒绝守卫

技能 frontmatter 声明的 `allowed-tools` MUST 派生出执行期能力面；
白名单外的工具 MUST 在**子进程侧被拒**，且 MUST 有**端到端断言**同时覆盖
「工具未被执行」与「拒绝原因可见」两件事。

守卫 MUST 走 **frontmatter ⇒ capability 派生 ⇒ 子进程执行**的**完整链路**
（不得只测派生），且 MUST 复用**支持 `--skill-child` 早期分支**的测试入口。

#### Scenario: 越权工具在子进程侧被拒

- GIVEN 一个 frontmatter 声明 `allowed-tools: fs.read` 的技能，其脚本调用 `shell/exec`
- WHEN 该技能以**由 frontmatter 派生**的 capability 执行
- THEN 父进程的工具注册表 MUST NOT 出现 `shell/exec` 的调用记录
- AND 子进程的 stderr MUST 包含拒绝原因（`tool not allowed`）

#### Scenario: 覆盖声明与证据一致

- GIVEN 断言「越权工具被拒」的测试文件
- WHEN 审阅其头注释声明的覆盖面
- THEN 注释 MUST 与该文件**实际断言**的事实一致
- AND 若拒绝的断言位于**另一个**测试文件，注释 MUST 指向该文件与用例号
