# 安全模型（现状声明）

> **定位**：本文件只写**当前实现的事实与边界**，不写目标态。
> 目标态与决策依据见 `docs/adr/`（尤其是 ADR-0004 工具安全模型、ADR-0073 校验、ADR-0075 执行环境）。
> **维护**：任何改变下列任一条事实的改动 MUST 同步本文件。

---

## 一、无内置沙箱

HydraForge **不提供内置沙箱**。工具执行的安全性依赖下列**已有**设施的组合：

| 设施 | 作用 | 落点 |
|------|------|------|
| `ToolRegistry` 元数据（layer / category / 注解） | 暴露度分层与审批门控的输入 | `src/common/policy/execution_policy.h` |
| `ToolExposurePolicy` | hidden / model_only / deferred / direct 四档暴露度 | `include/agenticdsl/contract/tool_exposure_policy.h` |
| `ToolApprovalGate` | `model_only` 工具执行前必须过审批；**未注入 ⇒ 默认拒绝** | `include/agenticdsl/contract/tool_approval.h` |
| JSON Schema 校验 | 工具参数在进入执行前校验 + 宽松强制转换 | `src/common/tools/tool_schema_validator.cpp` |
| `PathPolicy` / `ShellGuard` | 文件路径与 shell 命令的白名单约束 | `src/common/policy/` |
| `SkillInterpreter` | **子进程**隔离（posix_spawn + IPC） | `src/modules/skill_interpreter/` |

⚠️ **`SkillInterpreter` 是「进程隔离」，不是「沙箱」**：它有 **syscall 级 seccomp BPF 白名单**
（`src/modules/skill_interpreter/skill_child_main.cpp:329-418` `apply_seccomp_filter()`，
约 25-30 个 syscall 白名单 + 默认 `KILL`，`:654-658` 无条件加载；父进程侧
`skill_interpreter.cpp:274,291` 用 `posix_spawn --skill-child` 拉起），
但**没有** namespace / cgroup / 资源限额隔离 ⇒ 仍**不能**当作「沙箱」来声明。
⚠️ **2026-12-03 事实订正**：本句此前写「它没有 seccomp / namespace / cgroup 限制」——
**seccomp 部分与实现相反**（BPF 白名单确实存在），已改为上文的准确表述。

---

## 二、上下文文件**不受**项目信任门控（Pi #62）

### 事实

请求组装会读取工作目录及其祖先链（上界 = 最近的含 `.git` 的目录）的上下文文件，
并把它们注入 **system 段**：

| 文件 | 作用 |
|------|------|
| `AGENTS.override.md` / `AGENTS.md` / `AGENTS.MD` / `CLAUDE.md` | 项目规则（每目录取首个） |
| `SYSTEM.md` | 替换 `preamble` 段 |
| `APPEND_SYSTEM.md` | 追加到 system 段末尾 |

代码落点：`pdk/chat_session/src/request_assembly.cpp`（`discover_context_files` / `assemble_chat_system_prompt`）。

### 为什么不受门控

与 Pi 保持一致：项目规则是 coding agent 的**基本输入**，把它放到信任门控之后会让
「未信任项目」完全失去工作能力（模型不知道任何项目约定）。**当前实现根本不存在 trust 概念**
（项目信任门控本身是后续 Phase 的能力，见路线图 4.3），因此本条是**事实成立**而非放行逻辑。

### 风险边界（必须知道）

- **`AGENTS.md` 是不可信输入**：它来自磁盘，可能包含诱导模型执行危险动作的内容（prompt injection）。
  它的内容与用户输入享有**同等**的信任级别 —— 不因为它在 system 段就更高。
- **因此**：工具侧的审批门控与暴露度策略**不能**因为「AGENTS.md 说可以」而放行。
  审批是**执行期**的硬约束，不受任何 prompt 内容影响。
- **后续加信任门控时**（路线图 4.3）：上下文文件 MUST 保持「不受门控」的例外；
  项目内**扩展 / 技能**（`.so`、`.skill.md`）MUST 受门控。二者不可混为一谈。

### 关闭方式

- 库侧：`AgentConfig::load_context_files = false`（**默认即为 false**，库不会在嵌入方不知情时读文件）。
- 命令行：`--no-context-files`（CLI 侧默认开启）。
- 祖先链上界固定在 `.git` 所在目录，避免读到 `$HOME` 下与项目无关的 `AGENTS.md`。

---

## 三、凭证

- API key 只从环境变量读取（`DEEPSEEK_API_KEY` / `MINIMAX_API_KEY` / `DASHSCOPE_API_KEY`）。
- **key 不写入日志、不写入事件 payload**（ADR-0068 §3.1）；事件里只出现环境变量名。
- 真实 LLM 测试的 skip 语义见 `tests/test_helpers/real_llm_env.h`。
