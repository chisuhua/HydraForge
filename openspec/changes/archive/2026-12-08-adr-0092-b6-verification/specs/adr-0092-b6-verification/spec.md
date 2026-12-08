# Spec — ADR-0092 §D3 的 B6 核对

## ADDED Requirements

### Requirement: ADR-0092 §D3 的取代义务 MUST 逐条可核

§D3 表里的 **6 项取代义务** + **1 项登记** MUST 各自有**可复现的取证**：
被取代的原文 MUST 能按「文件 + 行号」打开确认，且现行结论 MUST 能在
`docs/active-status.md` 的 §ADR-0092 登记节里按行找到。

MUST NOT 以「ADR 里写了引用」代替核对 —— 引用可能已漂移（文件被改过）。

#### Scenario: 每项取代义务都有两边取证

- GIVEN ADR-0092 §D3 表里的任意一项
- WHEN 打开被取代的归档文件并按引用的行号定位
- THEN 该处 MUST 确实是被取代的那句话
- AND `docs/active-status.md` 的 §ADR-0092 登记节 MUST 有对应的「现行结论」行

#### Scenario: 引用行号漂移会被发现

- GIVEN 某项取代义务引用的归档行号已被改动
- WHEN 按该行号核对
- THEN 核对 MUST 发现「原文不存在或不匹配」
- AND 该项 MUST NOT 被记为「已落地」

### Requirement: 取代关系 MUST 只记录在 ADR 与状态索引，不改归档正文

取代关系 MUST 只落在 ADR-0092 与 `docs/active-status.md` 的状态索引里。
归档的 change 正文 MUST NOT 被事后改写；确需归档侧可追溯时，MUST 另起一个
**只改注释**的 commit，且注记 MUST 指向权威表述（不得自成一真源）。

#### Scenario: 归档正文未被事后改动

- GIVEN 某个已归档的 change
- WHEN 查看它的 git 历史
- THEN MUST 只有一个归档 commit
- AND MUST NOT 有事后为了落实取代关系而做的正文改写

#### Scenario: 归档侧的可追溯注记只含注释

- GIVEN 归档侧需要记录「结论的依据已更新」
- WHEN 在归档文件里加注记
- THEN 新增内容 MUST 只含注释
- AND MUST NOT 改动任何 Requirement / Scenario 的判定文字
- AND 注记 MUST 指向 ADR 与 active-status 的权威表述

### Requirement: 缺口依据变化时 MUST 换依据而非换结论

既有决策的**结论**成立、但其**依据**已被后续改动取代时，
文档 MUST 更新依据并指向真实剩余缺口，MUST NOT 沿用已过期的依据，
也不 MUST NOT 因「修掉了其中两个缺口」就宣布该结论整体失效。

#### Scenario: 依据过期但结论仍成立

- GIVEN 一条决策的结论仍成立
- AND 其依据已被后续修复取代
- WHEN 更新该决策的现状描述
- THEN MUST 换用真实剩余的缺口作为依据
- AND MUST NOT 沿用已过期的依据
- AND MUST NOT 宣布结论整体失效

### Requirement: B6 的核对结果 MUST 记录在 ADR 的验证清单里

ADR-0092 §Verification 组 B 的 B6 MUST 记录逐项核对结果与取证出处。
核对完成前 MUST NOT 勾选；核对完成 MUST 勾选并写明依据。

#### Scenario: 未核对不勾

- GIVEN B6 的逐项核对尚未完成
- WHEN 查看 ADR 的验证清单
- THEN B6 MUST 保持未勾选
- AND MUST NOT 被读成「已确认未做」

#### Scenario: 核对完成则勾选并写明出处

- GIVEN B6 的 6 项取代义务 + 1 项登记逐条核对完成
- WHEN 更新 ADR 的验证清单
- THEN B6 MUST 被勾选
- AND MUST 写明每项的出处与两条形态约束的核对结果
