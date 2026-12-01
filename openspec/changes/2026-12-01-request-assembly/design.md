# Design — Phase 2.1 请求组装

> 关联：roadmap §四 2.1 · baseline §B #7–#12 / §H #62 · 提案 `coding-agent-context-assembly`。

## 一、落点与分层

| 落点 | 层 | 理由 |
|------|----|------|
| `pdk/chat_session/src/request_assembly.{h,cpp}` | PDK 内部 | 组装是 chat 请求路径的一部分；要读文件系统（策略决策），不放 contract 层 |
| `include/agenticdsl/pdk/chat_session.h`（`AgentConfig`） | PDK 公开 | 加 `load_context_files` / `context_work_dir` 两个开关 |
| `examples/pdk_chat_demo/cli_args_parser.cpp` + `main.cpp` | 入口 | `--no-context-files`（CLI 默认开启） |
| `docs/security.md` | 文档 | #62 的落点（roadmap 原文要求） |

**为什么不用 `include/agenticdsl/contract/`**：组装器要做文件 I/O 且只服务 chat 宿主，
不是两层之间的契约。contract 层已有的 `llm_protocol.h` 只承载消息类型。

## 二、决策

### D1 分段顺序固定：`preamble → tools → rules → docs → project_context → skills → cwd`

理由：prompt 的「越靠前越像指令」。把身份（preamble）放最前、把「你在这台机器的哪个目录」（cwd）放最后，
中间按「工具能力 → 项目规则 → system 文件约定 → 预留 → 预留」的因果顺序。**空段不产生空行**（渲染时跳过）。

`project_context` / `skills` 在本批**恒为空**（见 proposal「Out of Scope」）—— 留段是为了后续批次填内容时
不必改接口与渲染顺序。

### D2 上下文文件：每目录取首个，多目录外层→内层

```
for dir in [git_root … work_dir]:        # 外层 → 内层
    for name in [AGENTS.override.md, AGENTS.md, AGENTS.MD, CLAUDE.md]:
        if exists(dir/name): take it; break        # 每目录只取一个
```

- **`AGENTS.override.md` 替换同目录的 `AGENTS.md`**（break 保证不同时注入两者），且**不影响父目录** ——
  父目录的 `AGENTS.md` 仍会被读（requirement：「override 只替换同目录」）。
- **祖先链上界 = 最近含 `.git` 的目录**（含该目录本身）。找不到 `.git` ⇒ **只用工作目录**，不向 `/` 爬。
  理由（提案 Impact 已提的风险）：向上无界扫描会读到 `$HOME` 下与项目无关的 `AGENTS.md`，
  把无关指令注入 prompt。

### D3 文件读取的失败模式：**读不到就当不存在**

不存在 / 不可读 / 是目录 ⇒ 跳过（不报错）。理由：上下文文件是**可选**输入，不是配置；缺它不该中断会话。
（对比 `$HOME/.hydraforge/tools.json` 的 fail-fast：那是用户显式写的策略，静默忽略会误导。）

### D4 patch 语义：`nullopt` = 不动，空串 = 删除，有值 = 替换

```cpp
struct SystemPromptPatch {
  std::optional<std::string> preamble, tools, rules, docs, project_context, skills, cwd;
};
```

为什么用 `std::optional` 而不是「空串表示不动」：**「删除某段」是一个真实需求**（用户想关掉 cwd 段），
而「不动」与「删成空」必须可区分 —— 否则无法表达「保持原样」。

渲染是纯函数 ⇒ `render(apply_patch(base, patch))` 与「直接构造」逐字节一致（AC 有对应用例）。

### D5 默认值：库默认**关**，CLI 默认**开**

| 位置 | 默认 | 理由 |
|------|------|------|
| `AgentConfig::load_context_files` | `false` | **安全默认**（AGENTS.md 与模式 #5 同族：默认关、显式开）。库被嵌进别的程序时，不该在用户不知情时读取 cwd 及其祖先的文件 |
| `main.cpp`（CLI 入口） | `true`（`--no-context-files` 关） | 与 Pi 一致：交互式 coding agent 默认读项目规则 |

这与本仓既有先例一致（`enable_input_thread` 结构体默认 `false`、`main.cpp` 显式设 `true`）。

> ⚠️ 另一层保护：组装只在 **harness 路径**（`enable_turn_loop`）生效 —— 该开关本身默认 `false`，
> 既有「一次 chat 一次 DSL 执行」的路径逐字不变。

### D6 `SYSTEM.md` 替换 / `APPEND_SYSTEM.md` 追加，二者**不合并**

roadmap 原文「项目级优先，不合并」。实现：两者各自独立读取；
`SYSTEM.md` 非空 ⇒ 覆盖 `preamble`；`APPEND_SYSTEM.md` 非空 ⇒ 追加到渲染结果的末尾。
两者同时存在 ⇒ 两者都生效（替换 + 追加），不是「二选一」。

### D7 #62：上下文文件不受项目信任门控

当前代码库**没有 trust 概念**（#60/#61 归 Phase 4）⇒ 「不受门控」是**事实成立**，不是需要新增的放行逻辑。
要做的是**把这条事实写下来**（`docs/security.md`），避免后续加 trust 门控时顺手把上下文文件也门控掉。
同时写明风险边界：AGENTS.md 是**不可信输入**（可能包含误导模型的内容），它进的是 system 段 ⇒
一旦加了 trust 门控，也要保持「上下文文件例外」。

## 三、接口

```cpp
namespace hydraforge::pdk {

struct SystemPromptSections {
  std::string preamble, tools, rules, docs, project_context, skills, cwd;
};
std::string render_system_prompt(const SystemPromptSections&);

struct SystemPromptPatch { /* 7 × std::optional<std::string> */ };
SystemPromptSections apply_patch(const SystemPromptSections&, const SystemPromptPatch&);

struct ContextDiscoveryOptions { std::string work_dir; bool no_context_files = false; };
struct ContextFile { std::string path; std::string content; };
std::vector<ContextFile> discover_context_files(const ContextDiscoveryOptions&);

struct SystemFiles { std::string replace; std::string append; };
SystemFiles load_system_files(const std::string& work_dir);

struct AssembleOptions {
  std::string work_dir;              // 空 = 当前工作目录
  bool load_context_files = false;
  std::string user_system_prompt;    // 非空 ⇒ 覆盖 preamble
  std::string append_system_prompt;  // 非空 ⇒ 追加到末尾
};
std::string assemble_chat_system_prompt(const AssembleOptions&);
}
```

`assemble_chat_system_prompt` 是给 `ChatSession` 的**一站式入口**：
它把「读文件 → 填段 → 渲染 → 追加」串起来，返回最终 system 文本（空 = 不注入 system 消息）。

## 四、测试设计（`tests/test_pdk_chat_session_request_assembly.cpp`）

用 `std::filesystem` 在临时目录建树（`TempDir` RAII），**不依赖本仓的 AGENTS.md**（否则测试会随文档漂移）。

| # | 用例 | 判据 |
|---|------|------|
| 1 | 分段渲染顺序 + 空段跳过 | 只填 preamble/rules/cwd ⇒ 三段按序、段间无空行、无多余 `\n\n\n` |
| 2 | patch：nullopt / 空串 / 有值 | 三种语义分别断言；`render(apply_patch(base,p)) == 期望` |
| 3 | 单目录 `AGENTS.md` | `discover` 返回 1 条，内容一致 |
| 4 | `AGENTS.override.md` 替换同目录 | 只返回 override 一条（不含 AGENTS.md） |
| 5 | 祖先链外层→内层 | 父 + 子各一份 ⇒ 顺序 = 父在前 |
| 6 | 祖先链止于 git root | git root 之上一份 `AGENTS.md` **不被读取** |
| 7 | `--no-context-files` | `rules` 为空 |
| 8 | `SYSTEM.md` 替换 preamble / `APPEND_SYSTEM.md` 追加 | 两者独立生效且可同时 |
| 9 | `assemble_chat_system_prompt` 端到端 | 含 AGENTS.md 内容 + cwd 段 |
| 10 | `AgentConfig::load_context_files` 默认 false | 默认构造的 config 不触发读取（行为不变） |

## 五、风险

| 风险 | 缓解 |
|------|------|
| 读文件把无关 AGENTS.md 注入 prompt | D2 的 git-root 上界；D5 的库侧默认关 |
| 行为回归（既有 chat 测试） | D5：库默认 `false` + 仅 harness 路径；AC 有「全量零退化」 |
| 临时目录测试在 CI 无写权限 | 用既有 `TempDir`（`/tmp/opencode` 风格）并在失败时输出路径 |
| 组装顺序随需求变化要改接口 | D1 的固定顺序 + 空段占位 ⇒ 后续批次只填内容 |
