#!/usr/bin/env python3
"""生成 .rddf/improvement-suggestions.md 的全量索引（唯一 Status 来源）。

用法:
    python3 tools/gen-improvement-index.py            # 写入（替换 BEGIN/END 标记之间）
    python3 tools/gen-improvement-index.py --check    # 只检查是否漂移，漂移则 exit 1
    python3 tools/gen-improvement-index.py --stats    # 打印状态分布

规则:
- 每个提案文件必须恰好有一个 `## Status:` 行（缺/多 → exit 2）。
- 状态词表（闭合，见 .rddf/audits/2026-11-27-rddf-status-review.md R1）：
  SHIPPED / PARTIAL / OPEN / DRAFT / CLOSED / SUPERSEDED / CANCELLED /
  DESCOPED / GATED / BLOCKED / FUTURE-CHANGE-TRACKER
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMPL_DIR = os.path.join(ROOT, ".rddf", "improvements")
INDEX = os.path.join(ROOT, ".rddf", "improvement-suggestions.md")
BEGIN = "<!-- BEGIN GENERATED INDEX -->"
END = "<!-- END GENERATED INDEX -->"

VOCAB = [
    "SHIPPED", "PARTIAL-SHIPPED", "PARTIAL", "DRAFT", "OPEN", "BLOCKED",
    "GATED", "SUPERSEDED", "DESCOPED", "CLOSED", "CANCELLED",
    "FUTURE-CHANGE-TRACKER",
]
ORDER = {w: i for i, w in enumerate(VOCAB)}


def field(text, name):
    m = re.search(r"^\*\*%s\*\*[:：]\s*(.+)$" % re.escape(name), text, re.M)
    if not m:
        return ""
    # 取第一段（遇到 ` | ` 截断，避免把整行元数据塞进表格）
    return m.group(1).split("|")[0].strip()


def status_of(text):
    lines = [ln for ln in text.splitlines() if ln.startswith("## Status:")]
    if len(lines) != 1:
        return None
    raw = lines[0][len("## Status:"):].strip()
    word = raw.split("(")[0].strip()
    # 归一到词表（取包含关系，最长优先）
    for w in sorted(VOCAB, key=len, reverse=True):
        if w in word:
            return w, raw
    return "OTHER", raw


def esc(s):
    return s.replace("|", "\\|").strip()


def collect():
    rows, problems = [], []
    for path in sorted(glob.glob(os.path.join(IMPL_DIR, "*.md"))):
        name = os.path.splitext(os.path.basename(path))[0]
        text = open(path, encoding="utf-8").read()
        st = status_of(text)
        if st is None:
            problems.append((name, "## Status 行数 != 1"))
            continue
        word, raw = st
        rows.append({
            "name": name,
            "word": word,
            "raw": raw,
            "priority": field(text, "优先级"),
            "phase": field(text, "阶段"),
            "topic": field(text, "主题"),
        })
    rows.sort(key=lambda r: (ORDER.get(r["word"], 99), r["name"]))
    return rows, problems


def render(rows):
    out = [
        "| 提案 | 状态 | 优先级 | 阶段 | 主题 |",
        "|------|------|--------|------|------|",
    ]
    for r in rows:
        out.append("| [%s](%s.md) | %s | %s | %s | %s |" % (
            r["name"], r["name"], esc(r["raw"]), esc(r["priority"]),
            esc(r["phase"]), esc(r["topic"])))
    counts = {}
    for r in rows:
        counts[r["word"]] = counts.get(r["word"], 0) + 1
    summary = " · ".join("%s %d" % (k, counts[k]) for k in
                         sorted(counts, key=lambda k: ORDER.get(k, 99)))
    out.append("")
    out.append("**共 %d 份** — %s" % (len(rows), summary))
    return "\n".join(out)


def main():
    rows, problems = collect()
    if problems:
        print("ERROR: 以下文件 Status 不合规（必须恰好 1 个 `## Status:`）:")
        for n, why in problems:
            print("  %s: %s" % (n, why))
        return 2
    body = render(rows)
    if "--stats" in sys.argv:
        print(body.splitlines()[-1])
        return 0

    doc = open(INDEX, encoding="utf-8").read()
    if BEGIN not in doc or END not in doc:
        print("ERROR: %s 缺少 %s / %s 标记" % (INDEX, BEGIN, END))
        return 3
    head, rest = doc.split(BEGIN, 1)
    _, tail = rest.split(END, 1)
    new = head + BEGIN + "\n" + body + "\n" + END + tail
    if "--check" in sys.argv:
        if new != doc:
            print("DRIFT: 索引与提案文件不一致，请运行 python3 tools/gen-improvement-index.py")
            return 1
        print("OK: 索引与 %d 份提案一致" % len(rows))
        return 0
    open(INDEX, "w", encoding="utf-8").write(new)
    print("OK: 已写入 %d 份提案的索引" % len(rows))
    return 0


if __name__ == "__main__":
    sys.exit(main())
