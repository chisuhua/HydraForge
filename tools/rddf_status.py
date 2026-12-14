#!/usr/bin/env python3
"""rddf 提案状态词表的**唯一真源**（8 类，词↔emoji 绑定）。

change `2026-12-09-rddf-status-vocabulary`（design D1/D2）：

- 此前 `gen-improvement-index.py` 自带一份词表（12 项），实测有 11 种标记在用，
  且 `✅ CLOSED` 与 `⛔ CLOSED` **同词异符**；
- 收敛到 8 类后，生成器（`gen-improvement-index.py`）与守卫（`check_rddf_status.py`）
  都从本模块取词表 —— MUST NOT 出现第二套口径。

用法（其他脚本）：
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from rddf_status import VOCAB, EMOJI, ORDER, parse_status
"""

from __future__ import annotations

import re

# 8 类闭合词表（顺序 = 索引 `--stats` 的展示顺序）
VOCAB = [
    "SHIPPED",
    "PARTIAL",
    "OPEN",
    "BLOCKED",
    "GATED",
    "SUPERSEDED",
    "CANCELLED",
    "FUTURE-TRACKER",
]

# 词 → emoji（固定绑定；同一 emoji 可服务多个词，但一个词只能有一个 emoji）
EMOJI = {
    "SHIPPED": "✅",
    "PARTIAL": "🟡",
    "OPEN": "🔴",
    "BLOCKED": "⛔",
    "GATED": "⏸",
    "SUPERSEDED": "⛔",
    "CANCELLED": "⛔",
    "FUTURE-TRACKER": "🔍",
}

ORDER = {w: i for i, w in enumerate(VOCAB)}

STATUS_PREFIX = "## Status:"

# 行首 = 可选 emoji（非词、非空白字符）+ 英文大写词。
# 用正则而不是「split('(') + 词表最长优先子串匹配」：全角括号 `（` 不会被 split("(") 切开，
# 旧实现因此在 `word` 里带整段说明，只能靠子串包含兜底（隐含歧义）。
_TOKEN_RE = re.compile(r"^(?P<emoji>[^\w\s]*)\s*(?P<word>[A-Z][A-Z-]*)")


def parse_status(text: str):
    """解析提案正文的 `## Status:` 行。

    返回：
        (word, emoji, raw)  —— 行数恰好 1（word/emoji 可能为空串 = 格式不合规）
        None                —— `## Status:` 行数 != 1
    """
    lines = [ln for ln in text.splitlines() if ln.startswith(STATUS_PREFIX)]
    if len(lines) != 1:
        return None
    raw = lines[0][len(STATUS_PREFIX):].strip()
    m = _TOKEN_RE.match(raw)
    if not m:
        return ("", "", raw)
    return (m.group("word"), m.group("emoji").strip(), raw)


def parse_status_token(text: str) -> str:
    """解析**一段状态文本**（如手写表的 Status 单元 `✅ SHIPPED`）→ 词表里的词。

    与 `parse_status` 共用同一个 token 正则（单一真源）：`## Status:` 行与表格单元的
    形态相同，只是少了行首前缀。无法识别时返回空串（调用方决定是否算违规）。
    """
    m = _TOKEN_RE.match(text.strip())
    return m.group("word") if m else ""
