# 提案 — prompt 模板占位符规范（Pi #58 / 3.2b）

## Why

baseline #58「prompt 模板规范（`$1` / `$@` / 默认值 / 引号）」= **❌（无）**。

现状（Phase 2.1 落的 #12）只有一个 `$ARGUMENTS`：**整段原始参数串**替换：

- 模板作者**无法按位置**引用参数 ⇒ `/review src/a.cpp` 只能把整段塞进一个占位符，
  无法写「审查 $1，参考 $2」；
- **没有默认值** ⇒ 缺参数时只能得到空串或整段拼接；
- **没有引号语义** ⇒ `src/a b.cpp` 这类带空格的路径**无法**作为单个参数传进模板。

⇒ 模板规范缺失 ⇒ 模板这一扩展面基本不可用（Pi 的 `/command` 体验的关键一半）。

## What Changes

1. **公共单一实现**（新公开头 `include/agenticdsl/pdk/prompt_template.h`，**header-only**）：
   - `parse_template_args(raw)`：按 **shell 风格**切分参数
     （引号外空白分隔；`"…"` 保留空白；`'…'` 全字面；`\` 转义下一个字符；
     未闭合引号 ⇒ 其余内容整体作为该参数，不报错）。
   - `expand_template_placeholders(body, args, raw_args)`：展开
     `$1` / `$2` / …（**多位**数字）、`$@`、`${1}`、`${1:-default}`、`$$`；
     未知 `$x` 与未闭合 `${` **原样保留**（不吞占位符，便于诊断）。
   - `has_template_placeholder(body)`：正文是否含**任一**占位符。
2. **接线**（`pdk/chat_session/src/request_assembly.cpp::expand_prompt_template`）：
   改为调用上述公共实现 ⇒ chat 主路径（`/命令 args`）立刻获得新语义。
3. **历史兼容**（明确写进规范与守卫）：
   - `$ARGUMENTS` = **原始**参数串（未经切分、含引号），且**仅首个**出现处被替换
     ⇒ Phase 2.1 的既有模板展开结果**逐字节不变**；
   - 正文**无任何占位符** ⇒ 参数追加到末尾（Pi #12 原语义，保持不变）。
4. **一处有意的行为变化**：正文含 `$1`（新语法）时**不再**追加参数
   —— 旧行为把 `$1` 当普通文本、把参数追加到末尾；新行为按规范替换 `$1`。
   仓内**无**既有 `.hydraforge/prompts/` 模板 ⇒ 无实际影响；既有模板（用 `$ARGUMENTS`）不受影响。

## Acceptance

- [x] `$1` / `$2`（含**多位**）按位置展开；未提供的参数 ⇒ **空串**。
- [x] `$@` ⇒ 全部参数（单空格连接）。
- [x] `${1:-default}` ⇒ `$1` 缺失**或为空**时用默认值；`${1}` ≡ `$1`。
- [x] `$$` ⇒ 字面 `$`；未知 `$x` / 未闭合 `${` ⇒ 原样保留。
- [x] 引号切分：`"a b"` / `'a b'` / `\` 转义 / 空引号 ⇒ 一个空参数。
- [x] **AC 正例**：`/review src/a.cpp` ⇒ 正文里的 `$1` 展开为 `src/a.cpp`。
- [x] **历史行为不变**：`$ARGUMENTS` = 原始参数串、仅首个替换；无占位符 ⇒ 参数追加。
      （由**既有** core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp` 独立锁定）
- [x] 守卫 `examples/pdk_chat_demo/tests/test_prompt_template.cpp`（10 例 / 43 断言）。
- [x] 门禁 core **304/304** + examples **43/43**。

## Capabilities

- agent-extensions：模板命令能按**位置**引用参数、带**默认值**、正确处理**引号**
  ⇒ 模板从「整段粘贴」变成可组合的调用面。

## Impact

- 受影响文件：
  `include/agenticdsl/pdk/prompt_template.h`（**新增**，公共 header-only 实现）、
  `pdk/chat_session/src/request_assembly.cpp`（接线 + 历史语义保留）、
  `examples/pdk_chat_demo/tests/test_prompt_template.cpp`（**新增**）+
  `examples/pdk_chat_demo/tests/CMakeLists.txt`（注册）。
- **零既有行为回归**（`$ARGUMENTS` 与「无占位符 ⇒ 追加」两条路径逐字节不变）。
- ⚠️ **资源目录来源**（AC 里「可扩展目录来源」括注）属 **#56** 的范围
  （`discover_prompt_templates` 的目录可扩展）；本 change 的展开入口
  `expand_prompt_template(input, templates)` **本来就接受外部传入的模板表**
  ⇒ 换目录来源不需要改展开逻辑。
- 关联：baseline #58；`.rddf/improvements/coding-agent-extension-surface.md` 3.2b；
  ADR-0021 §7（PDK 双仓同步：新增 PDK 公开头 ⇒ 需 `scripts/sync-pdk.sh`；
  **push 需用户确认**）。
