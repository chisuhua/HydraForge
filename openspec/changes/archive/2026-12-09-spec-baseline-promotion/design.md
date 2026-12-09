# Design — Spec 基线提升

## D1. 提升**必须**走 `openspec archive`，禁止手工把 delta 抄进 `openspec/specs/`

**决策**：提升动作唯一实现 = `openspec archive`（CLI 1.14.3，`--help` 明写「update main specs」）。

**理由（结构证据，不是偏好）** —— 两者的**文件结构不同**，复制会产出不合法的生效 spec：

| | 归档 delta | 生效 spec |
|---|---|---|
| 顶层节 | `## ADDED Requirements`（也可能 MODIFIED / REMOVED / RENAMED） | `## Purpose` + `## Requirements`（**扁平权威态**） |
| 实测 | `openspec/changes/archive/2026-12-05-phase4-mcp-client/specs/*/spec.md:3` = `## ADDED Requirements` | `openspec/specs/toolresult/spec.md:3,5` = `## Purpose` / `## Requirements` |

⇒ 提升是**语义合并**（把 delta 并入当前态），不是文件搬运。
⇒ **拒绝的替代方案**：写脚本把 `archive/**/specs/**/spec.md` 直接 `cp` 到 `openspec/specs/<cap>/spec.md`
（会把 `## ADDED Requirements` 原样带进去，产出既非 delta 也非生效态的第三种形态）。

## D2. 历史回填用「移回 + `openspec archive`」，不用自建合并逻辑

**决策**：对每个待回填的能力：`git mv openspec/changes/archive/<name> openspec/changes/<name>`
→ `openspec validate <name> --strict` → `openspec archive <name> --yes` → 核对产物 → `git add` 生效 spec。

**理由**：
1. 复用 CLI 的合并语义（D1），**不重写**一套 `MODIFIED`/`REMOVED`/`RENAMED` 处理逻辑。
2. 回到 `openspec/changes/` 后 `validate --strict` 可用（在 archive 里 CLI 不认它）。
3. 移回是 `git mv` ⇒ 全程可回溯，失败可 `git mv` 回去。

**风险与处置**：
- CLI 可能因旧 change 的格式（早期 spec 未按当前 schema）而 validate 失败
  ⇒ **逐个处理，失败就跳过并登记**，不为了"提升"去改写历史 delta。
- `openspec archive` 可能对已存在的 `openspec/specs/<cap>/spec.md` 做合并
  ⇒ 回填前先 `git status` 确认 `openspec/specs/` 干净，产物用 `git diff` 逐份复核。

## D3. 回填范围 = 4 个近期能力，**不**追全部 281 个 delta

**决策**：只回填 `phase4-mcp-client` / `pi17-thinking-level-entry` / `phase4-session-ux-trust` / `compaction`。

**理由（可量化）**：`find openspec/changes/archive -name spec.md -path "*/specs/*" | wc -l` = **281**，
但其中绝大多数能力已无后续 change 引用。回填的收益是「后续 change 能写 `MODIFIED`」⇒
**只对"最可能被下一步引用"的能力有收益**。
选这 4 个的判据：本季度（2026-12）刚 ship + 在 `docs/active-status.md` 有记录 + 属下一步候选
（MCP 是 Phase 4.1、thinking-level 是 Phase 4.2、session-ux-trust 是 Phase 4.3、compaction 是 ADR-0079 v1.3）。

⇒ 其余走 D4 的**显式豁免清单**，不阻塞。
**⚠️ 实测订正**：缺口是 **127 个 capability**（不是 281 个 delta —— 同名 capability 有多个 delta）。
archive 共 245 个 capability、118 个已有生效 spec、缺口 127 ⇒ 豁免清单按 127 条写。

## D4. 守卫形态：缺口默认**不**红，必须显式豁免

**决策**：新增检查 —— 「archive 里出现过的 capability 名 ⇒ `openspec/specs/<capability>/spec.md` 必须存在」，
但**默认只对豁免清单之外的新增项报错**；历史 **127** 个进豁免清单（文件 `tools/spec_baseline_allowlist.txt`；实测值，非 281）。

**理由**：若一刀切要求 281 个全有，第一次跑就 281 条红 ⇒ 守卫会被立刻禁用（本仓已有此类先例：
`adr_lint` 的 ADR-TRACKING-01 warning 长期带 30 条噪声）。
⇒ 守卫的价值在于**阻止新增漂移**，不在于追缴历史。

**豁免清单必须可复查**：每条写 `<capability> <归档 change> <原因>`，且守卫输出里打印
「豁免 N 项 / 未豁免缺口 0 项」，让豁免规模**可见**（防止清单变成永久垃圾桶）。

## D5. 验证：三条判据都要有判别力

| # | 判据 | 为什么它能区分对错 |
|---|---|---|
| 1 | 回填后的 `openspec/specs/<cap>/spec.md` **无** `## ADDED Requirements` 字样，且有 `## Purpose` + `## Requirements` | 若是手抄（D1 的拒绝方案），这两个断言必红 |
| 2 | 新建一个临时 change 对该 capability 写 `## MODIFIED Requirements` ⇒ `openspec validate` **通过** | 基线不存在时该校验必失败 ⇒ 直接证明"提升目标达成" |
| 3 | **负向对照**：把守卫的豁免清单清空 ⇒ 守卫必须报出 **> 0** 项缺口（证明守卫不是空断言） | 守卫若恒绿，等于没有 |

## D6. `.gitignore` 移除 `openspec/specs/` 后，「跑一次 archive 就产生大 diff」的风险

**决策**：在 `AGENTS.md` 的 ship gate 增加一条 —— **archive 与生效 spec 的更新必须同 commit**。

**理由**：`openspec/specs/` 一旦入 git，`openspec archive` 就会改动受版本控制的文件。
若不约束，会出现「归档 commit 干净、spec 改动漂在后面某个 commit 里」的形态，
下一个人 `git bisect` 时无法把 spec 与 change 对应起来。

**不做的**：不引入 pre-commit hook 强制（本仓 hook 体系已有多处，再加会与实际流程打架）；
改为 **commit message 约定 + 守卫检查「最近一次 archive 是否伴随 specs 改动」**（守卫实现见 tasks）。

## D7. 口径落点（写在哪，避免"文档说了但没人读"）

**决策**：三处，各司其职 ——
1. `AGENTS.md` 的 ship gate 清单（**执行时**会读）；
2. `docs/specs/` 或 `openspec/README`（若有）的说明（**理解机制时**会读）；
3. 守卫脚本的**报错文案本身**（违反时**必然**会读 —— 这是唯一保证被读的落点）。

**理由**：本仓历史教训是「写在 ADR 里的口径没人执行」（ADR-0072 D1 标 ✅ 但生产零接线即此形态）。
⇒ 口径必须落在**机器会拦的地方**，而不只是文档。
