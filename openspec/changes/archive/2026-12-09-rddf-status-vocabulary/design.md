# Design — rddf 状态词表闭合 + 机械守卫

## D1 词表收敛到 8 类（作者 2026-12-09 裁决）

| 类 | emoji | 语义 | 被并入的旧标记 |
|---|---|---|---|
| `SHIPPED` | ✅ | 已交付（含由其它 change 交付） | — |
| `PARTIAL` | 🟡 | 部分交付 / 接口在但行为不全 | `PARTIAL-SHIPPED` |
| `OPEN` | 🔴 | 待实施 | — |
| `BLOCKED` | ⛔ | 被依赖阻塞（当前 0 份） | — |
| `GATED` | ⏸ | 被阶段门控 | — |
| `SUPERSEDED` | ⛔ | 被其它提案取代 | — |
| `CANCELLED` | ⛔ | 决定不做（含 closed / descoped） | `CLOSED`、`DESCOPED` |
| `FUTURE-TRACKER` | 🔍 | 未来 change 的跟踪载体 | `FUTURE-CHANGE-TRACKER` |

**原因进括号**：`⛔ CANCELLED（descoped: Phase 7c）`、`🟡 PARTIAL（partially shipped: …）`。
机器只读 token，人读括号 —— 两者不混。

**被否掉的替代方案**：

| 方案 | 否决理由 |
|---|---|
| 承认 11 类（改 0 文件） | 保留 `✅ CLOSED` / `⛔ CLOSED` 同词异符；`PARTIAL-SHIPPED` 与 `PARTIAL` 的边界继续靠人记 |
| 每个原因单独成类 | 词表会随原因增长（现已 11 类，历史上有过 13 类），违背"闭合"的初衷 |
| 保留 `DESCOPED` 单独成类 | 它与 `CANCELLED` 的处置完全相同（都不做、都可能被重开），差异只在原因 |

## D2 单一真源：`tools/rddf_status.py`

`gen-improvement-index.py` 与 `check_rddf_status.py` 各自维护词表 = 第二套口径（正是本项要消除的病）。
⇒ 新建 `tools/rddf_status.py` 提供 `VOCAB` / `EMOJI` / `ORDER` / `parse_status()`，两个脚本都从它取。

**为什么用新模块而不是让 checker 去 import `gen-improvement-index.py`**：后者文件名带连字符，不能直接
`import`（要 `importlib` 绕路），且把"生成器"当库用会让依赖方向反过来。

## D3 解析规则（与旧脚本行为兼容）

`parse_status(text)`：
1. 取所有以 `## Status:` 开头的行；**必须恰好 1 行**（缺/多 ⇒ `None` + 原因）；
2. 行内匹配 `^(?P<emoji>[^\w\s]*)\s*(?P<word>[A-Z][A-Z-]*)`；
3. 返回 `(word, emoji, raw)`。

⚠️ 旧脚本用「词表最长优先 + 子串包含」匹配（因为中文全角括号 `（` 不会被 `split("(")` 切开，
`word` 可能带整段说明）。新解析改用**正则只取开头的英文大写词**，对全角/半角括号都成立，
且不再需要"最长优先"这种隐式规则。行为等价性由 `gen-improvement-index.py --check` 兜底。

## D4 守卫的判据（可点数，不靠"感觉"）

`check_rddf_status.py` 只报三类问题：
1. `Status 行数 != 1`；
2. `token ∉ VOCAB`；
3. `emoji != EMOJI[token]`。

**不做的事**：不校验 `## Status` 之外的正文、不校验括号里的日期格式（那是 `doc_metrics` / ADR 面的活）。
**理由**：判据越窄越不会被"合理例外"侵蚀，也越容易在负向对照里证明判别力。

## D5 两条 AGENTS.md 规则的落点

规则必须写在**执行时会读到**的位置 —— `AGENTS.md` 的 ship gate（阶段 5）段，与已落地的
「archive 与生效 spec 同 commit」**并列但分开成条**（两个面：`openspec/specs/` vs `.rddf/improvements/`）。

**active change 出口规则**写成三条可判定条件：
- 已 ship 但没 archive ⇒ 转 improvement tracker；
- 已关闭（不做了）⇒ `openspec archive --yes`（或移入 archive 并标 `CANCELLED`）；
- cooling-off 过 30 天无动作 ⇒ 标 `defer` 并移入 roadmap 附录。

**为什么给 30 天**：本仓已有 24h cooling-off（立项侧）；出口侧若也设 24h 会与"等作者裁决"冲突，
30 天是"明显停滞"的下界。

## 风险

| 风险 | 缓解 |
|---|---|
| 改 7 份状态行导致索引大 diff | 一次性的；`--check` 保证与文件一致 |
| 新解析规则与旧行为不等价 ⇒ 索引漂移 | 改完后逐项对照 `--stats` 计数（105 份 / 各类数量） |
| 守卫误报阻塞后续提交 | 判据只覆盖三类明确错误；负向对照证明它只对真问题报错 |
