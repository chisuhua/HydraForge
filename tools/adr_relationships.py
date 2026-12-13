#!/usr/bin/env python3
# tools/adr_relationships.py
# 功能描述: 自动生成 docs/adr-management/relationships.md
#          - 扫描 docs/adr/adr-NNNN-*.md + docs/adr/plugin/adr-NNNN-*.md
#          - 解析状态/日期/depends-on/supersedes 关系
#          - 输出 5 段 markdown: 状态总览 / Mermaid 依赖图 / 引用次数 / 状态统计 / 阶段映射
# 设计依据: project-organization Stage 5 / Task 27; 2026-06-16 扩展 plugin 子目录扫描
# 复用约定: 正则模式与 tools/adr_lint.py 保持一致（ADR_PATTERN / STATUS_PATTERN / 等）
# 作者: AgenticDSL Stage 5

import argparse
import re
import sys
from collections import defaultdict
from pathlib import Path


# ADR 子目录列表（与 docs/adr/ 根目录同级，存放同一编号空间的子集）
# 必须与 tools/adr_lint.py 的 ADR_SUBDIRS 保持一致
ADR_SUBDIRS = ["plugin"]


def _candidate_paths(adr_dir: Path) -> list[Path]:
    """返回 ADR 根目录下所有待扫描的 ADR 文件路径列表（根 + ADR_SUBDIRS 子目录）。"""
    paths: list[Path] = []
    if adr_dir.exists():
        paths.extend(sorted(adr_dir.glob("adr-*.md")))
        for sub in ADR_SUBDIRS:
            sub_dir = adr_dir / sub
            if sub_dir.exists() and sub_dir.is_dir():
                paths.extend(sorted(sub_dir.glob("adr-*.md")))
    return paths


# ----------------------------------------------------------------------------
# 正则模式（与 tools/adr_lint.py 保持一致，确保两个工具对 ADR 解析结果一致）
# ----------------------------------------------------------------------------

# ADR 文件名模式：adr-NNNN-name.md
ADR_PATTERN = re.compile(r"^adr-(\d{4})-.*\.md$")

# 状态章节标题（**精确**匹配 `## 状态` / `## Status`，不匹配 `## 状态变更` 等衍生标题）
_STATUS_HEADING = re.compile(r"^##\s+(?:状态|Status)\s*$")

# 文件头状态字段：`**状态**: …` / `状态: …` / `**Status**: …`
_STATUS_FIELD = re.compile(r"^\s*(?:>\s*)?\*{0,2}\s*(?:状态|Status)\s*\*{0,2}\s*[:：]")

# 状态行识别模式：匹配 emoji+英文 形式（容忍可选加粗 `**...**`）
# 例: **✅ Approved**、✅ Approved、**🟡 Partial (2026-06-08)**、🟡 **Partial**、✅ **Approved**
#
# ⚠️ 2026-12-09 修复：原式只容忍 emoji **前**与状态词 **后** 的 `**`，
#    漏掉「emoji 与状态词之间」也有 `**` 的写法（`🟡 **Partial**` / `✅ **Approved**`）
#    ⇒ 该形态失配后，正则会继续匹配到正文 prose 里的关键词
#    （实测 ADR-0072 的状态行 prose 里有「仍 🔍 Proposed 时 ship」⇒ 被误判成 🔍 Proposed）。
#    ⚠️ 必须**逐分支**加 `\**`（不能用「emoji 组 × 状态词组」的合并式）：
#    合并式会造出 `📋 Partial` 这类**白名单外**标签
#    （实测会命中 adr-0073 / adr-0082 的 `**📋 Partial (证据基础…)**` 行），
#    而 `📋 Partial` 不在 7 标签白名单（见 tools/adr_lint.py 与 docs/adr-management/STATUS-GLOSSARY.md）。
#    逐分支保留 emoji↔状态词一一对应 ⇒ 不产生非法标签。
#    修复后真修正的 ADR（实测全量 before/after 状态列 diff）：adr-0072 / adr-0086 / adr-0088。
#
# ⚠️ **与 tools/adr_lint.py 的分支集合现已逐分支等价**（2026-12-09，
#    change `2026-12-09-adr-index-audit-status-alignment` 补齐 `📋\s*Audit` 分支）。
#    此前本式缺该分支 ⇒ 36 个 `*-impl-scope*.md` 审计文档里，自身 `## 状态` 段首行声明
#    `📋 Audit` 的 **31 个**（实测 2026-12-09）会被解析成其**父 ADR** 的状态
#    （第二行「✅ Approved (audit 后保持)」才是父 ADR 状态）⇒ 索引谎报审计文档为 Approved。
#    另 2 个（`adr-0073-impl-scope-audit.md` / `adr-0082-…-impl-scope.md`）首行写的是
#    **白名单外**的 `📋 Partial`，靠状态章节**后续行**的 `📋 Audit` 命中（既有语义：章节内首个可识别状态行）。
#    它们首行标签本身不合规，修它属改 ADR 正文 ⇒ 不在本工具口径统一的范围。
#    ⇒ 索引状态列合计改动 **32 行**（31 + 2）。
#    ⚠️ 两工具的**扫描集合**仍不同（本工具含 impl-scope 文档、adr_lint 排除）—— 这是有意的，
#    不是口径冲突；可机判的对拍见 `tools/check_adr_status_parity.py`。
STATUS_PATTERN = re.compile(
    r"\*{0,2}\s*"
    r"(?:✅\s*\**\s*Approved|🟡\s*\**\s*Partial|❌\s*\**\s*Not\s*Implemented"
    r"|⛔\s*\**\s*Superseded|🔍\s*\**\s*Proposed|📋\s*\**\s*Reserved|📋\s*\**\s*Audit)"
    r"\s*\*{0,2}",
    re.IGNORECASE,
)

# depends-on 引用：匹配 "depends-on: ADR-NNNN"、"相关: ADR-NNNN"、"依赖: ADR-NNNN"
DEPENDS_ON_PATTERN = re.compile(
    r"(?:depends-on|相关|依赖)[:：]?\s*\[?[Aa][Dd][Rr]\s*-\s*(\d{4})\b\]?",
    re.IGNORECASE,
)

# supersedes 引用：明确替代/取代标记
SUPERSEDES_PATTERN = re.compile(
    r"(?:supersedes|被\s*替代|已替代)\s*[:：]?\s*\[?[Aa][Dd][Rr]\s*-\s*(\d{4})\b\]?"
    r"|(?:已被\s*\[?[Aa][Dd][Rr]\s*-\s*(\d{4})\b[^\n]{0,40}?替代)"
    r"|(?:\[?[Aa][Dd][Rr]\s*-\s*(\d{4})\b[^\n]{0,40}?已替代)",
    re.IGNORECASE,
)

# 状态行内日期：(YYYY-MM-DD)，通常在 emoji 状态后括号内
# ⚠️ 2026-12-09：原式要求日期后**紧跟** `)`（`\((\d{4}-\d{2}-\d{2})\)`），
#    但状态行常写成 `(2026-09-02 — 翻牌依据：…)`（日期后是空格 + 破折号 + 说明）
#    ⇒ 匹配不到 ⇒ 日期回退到「首个含状态关键词且带 `(YYYY-MM-DD)` 的行」，取到**别的行**的日期
#    （实例：ADR-0072 取到 D4 行的 2026-09-03，真正翻牌日是状态行的 2026-09-02）。
#    放宽为「只要求左括号 + 日期 + 其后不是数字」⇒ 注释性状态行也能命中。
DATE_IN_STATUS = re.compile(r"\((\d{4}-\d{2}-\d{2})(?!\d)")

# 文件头部 frontmatter 日期（如 "Date: 2026-05-28"），作为状态行无日期时的回退
DATE_FRONT_MATTER = re.compile(r"(?:date|日期)\s*[:：]\s*(\d{4}-\d{2}-\d{2})", re.IGNORECASE)


# ----------------------------------------------------------------------------
# 解析函数
# ----------------------------------------------------------------------------

def parse_adr(path: Path) -> dict | None:
    """解析单个 ADR 文件，返回元数据字典；非 ADR 文件返回 None。"""
    m = ADR_PATTERN.match(path.name)
    if not m:
        return None
    number = m.group(1)

    text = path.read_text(encoding="utf-8")
    lines = text.splitlines()

    # 1. 标题：从首个 `# ` 一级标题取，否则用文件名 stem
    title = path.stem
    for line in lines:
        if line.startswith("# "):
            title = line[2:].strip()
            # 移除前缀 "ADR-NNNN: " 以保持简洁
            prefix = f"ADR-{number}:"
            if title.startswith(prefix):
                title = title[len(prefix):].strip()
            break

    # 2. 状态：定位 `## 状态` / `## Status` **章节标题本身**（精确匹配，
    #    不匹配 `## 状态变更` 这类别的章节），扫描后续非空行直到下一个二级标题。
    #    ⚠️ 2026-12-09：原用 `startswith("## 状态")` ⇒ `## 状态变更`（历史列表）也被当成状态章节
    #    （ADR-0085 的该列表首行是过期的「当前: 🔍 Proposed」，而文件头 `**状态**:` 与
    #    tracking 注记都写 ✅ Approved ⇒ 索引与 `tools/doc_metrics.py` 不一致）。
    status = "Unknown"
    in_status = False
    status_line_idx: int | None = None
    for idx, line in enumerate(lines):
        stripped = line.strip()
        if _STATUS_HEADING.match(stripped):
            in_status = True
            continue
        if in_status:
            # 遇到下一个二级标题则终止状态扫描
            if stripped.startswith("## "):
                break
            sm = STATUS_PATTERN.search(line)
            if sm:
                # 归一化：删掉**所有** `*`（不只是两端）。
                # ⚠️ 2026-12-09：原为 `.strip().strip("*").strip()` ⇒ 只剥两端，
                #    遇到 `🟡 **Partial**` 这种「emoji 与状态词之间也有 `**`」的写法会留下
                #    未闭合的 `🟡 **Partial`（emoji 与词之间那个 `*` 剥不掉）。
                #    `docs/adr-management/STATUS-GLOSSARY.md:6` 明确要求
                #    「relationships.md 必须使用本词汇表中的标签」⇒ 必须归一化干净。
                status = re.sub(r"\*+", "", sm.group(0)).strip()
                status_line_idx = idx
                break

    # 2b. 回退：没有 `## 状态` 章节时，取文件头的 `**状态**:` / `状态:` 字段。
    #     ⚠️ 只作为**回退**：impl-scope 审计文档的头部字段写的是**父 ADR** 的状态
    #     （`> **状态**: ✅ Approved (audit 后保持)`），它们有自己的 `## 状态` 章节（`📋 Audit`）
    #     ⇒ 必须先走章节。
    if status == "Unknown":
        for idx, line in enumerate(lines[:40]):
            if _STATUS_FIELD.match(line):
                sm = STATUS_PATTERN.search(line)
                if sm:
                    status = re.sub(r"\*+", "", sm.group(0)).strip()
                    status_line_idx = idx
                break

    # 3. 日期：优先取**状态行**括号内的日期（status_line_idx），
    #    其次取「首个含状态关键词且带日期」的行，最后回退文件 frontmatter 日期。
    #    ⚠️ 2026-12-09：加入 status_line_idx 优先，避免正文先出现
    #    `✅ Approved (YYYY-MM-DD)` 之类的叙述把日期抢走。
    date = "Unknown"
    candidates = [status_line_idx] if status_line_idx is not None else []
    for i, line in enumerate(lines):
        if i not in candidates and STATUS_PATTERN.search(line):
            candidates.append(i)
    for i in candidates:
        dm = DATE_IN_STATUS.search(lines[i])
        if dm:
            date = dm.group(1)
            break
    if date == "Unknown":
        fm = DATE_FRONT_MATTER.search(text)
        if fm:
            date = fm.group(1)

    # 4. 跨文件引用：depends-on 与 supersedes
    depends_on: set[str] = set()
    for m2 in DEPENDS_ON_PATTERN.finditer(text):
        depends_on.add(m2.group(1))

    supersedes: set[str] = set()
    for m2 in SUPERSEDES_PATTERN.finditer(text):
        for g in m2.groups():
            if g:
                supersedes.add(g)

    return {
        "number": number,
        "path": path,
        "title": title,
        "status": status,
        # 状态声明所在的行号（0-based；None = 未定位到）。
        # 供消费方（如 tools/docs_drift_audit.py 场景 4）指认「本文档自己在哪一行
        # 声明了这个状态」—— 不用它就只能全文搜状态词，那会把「引用他文档的状态」
        # 误当成本文档的声明（2026-12-13 实测缺陷）。
        "status_line_idx": status_line_idx,
        "date": date,
        "depends_on": depends_on,
        "supersedes": supersedes,
    }


# ----------------------------------------------------------------------------
# 渲染函数
# ----------------------------------------------------------------------------

def render_markdown(adrs: list[dict]) -> str:
    """将解析后的 ADR 列表渲染为 markdown 文档（5 段结构）。"""
    adrs = sorted(adrs, key=lambda a: int(a["number"]))

    # 已有 ADR 编号集合（用于过滤悬空引用）
    known_numbers = {a["number"] for a in adrs}

    lines: list[str] = []
    lines.append("# ADR 关联性分析（自动生成）")
    lines.append("")
    lines.append(f"> 本文件由 `tools/adr_relationships.py` 自动生成，**请勿手动编辑**。")
    lines.append(f"> 任何手动修改会在下次运行时被覆盖。")
    lines.append(f"> 最后更新: 由 `tools/adr_relationships.py` 生成（运行时刻见 git commit 时间戳）")
    lines.append(f"> ADR 总数: {len(adrs)}")
    lines.append("")
    lines.append("---")
    lines.append("")

    # === 第一节：状态总览表 ===
    lines.append("## 一、状态总览")
    lines.append("")
    lines.append("| ADR | 议题 | 状态 | 日期 | 替代关系 |")
    lines.append("|-----|------|------|------|---------|")
    for a in adrs:
        supersedes_str = ""
        if a["supersedes"]:
            valid = sorted(s for s in a["supersedes"] if s in known_numbers)
            if valid:
                supersedes_str = f"替代 adr-{', adr-'.join(valid)}"
        lines.append(
            f"| adr-{a['number']} | {a['title']} | {a['status']} | {a['date']} | {supersedes_str} |"
        )
    lines.append("")
    lines.append("---")
    lines.append("")

    # === 第二节：依赖关系图（Mermaid） ===
    lines.append("## 二、依赖关系图")
    lines.append("")
    lines.append("```mermaid")
    lines.append("graph TD")

    # 节点：截断标题避免标签过长
    for a in adrs:
        short_title = a["title"][:40].replace('"', "'")
        lines.append(f"    adr_{a['number']}[\"adr-{a['number']}: {short_title}\"]")
    lines.append("")

    # 边：depends-on（实线箭头）
    dep_edges = 0
    for a in adrs:
        for dep in sorted(a["depends_on"]):
            if dep in known_numbers:
                lines.append(f"    adr_{a['number']} --> adr_{dep}")
                dep_edges += 1

    # 边：supersedes（虚线带标签）
    sup_edges = 0
    for a in adrs:
        for sup in sorted(a["supersedes"]):
            if sup in known_numbers:
                lines.append(f"    adr_{a['number']} -.->|supersedes| adr_{sup}")
                sup_edges += 1

    lines.append("```")
    lines.append("")
    lines.append(f"> 图中包含 {len(adrs)} 个节点、{dep_edges} 条依赖边、{sup_edges} 条替代边。")
    lines.append("> 渲染说明：实线 (`-->`) 表示依赖关系；虚线带标签 (`-.->|supersedes|`) 表示替代关系。")
    lines.append("")
    lines.append("---")
    lines.append("")

    # === 第三节：被引用次数（反向索引：谁引用了谁） ===
    lines.append("## 三、被引用次数（被引用方 ← 引用方）")
    lines.append("")
    refs: dict[str, list[str]] = defaultdict(list)
    for a in adrs:
        for dep in a["depends_on"]:
            if dep in known_numbers:
                refs[dep].append(f"adr-{a['number']} (depends-on)")
        for sup in a["supersedes"]:
            if sup in known_numbers:
                refs[sup].append(f"adr-{a['number']} (supersedes)")

    if refs:
        lines.append("| 被引用 ADR | 引用方 |")
        lines.append("|------------|--------|")
        for ref_num in sorted(refs, key=lambda x: int(x)):
            ref_by = ", ".join(refs[ref_num])
            lines.append(f"| adr-{ref_num} | {ref_by} |")
    else:
        lines.append("（无依赖或替代关系）")
    lines.append("")
    lines.append("---")
    lines.append("")

    # === 第四节：按状态统计 ===
    lines.append("## 四、按状态统计")
    lines.append("")
    # 规范化状态标签到标准状态之一
    # ⚠️ 2026-12-09：补 `📋 Audit`（否则 31 个审计文档在汇总表里被算成 ❓ Unknown）。
    #    顺序有讲究：`Reserved` 在前、`Audit` 在后 —— 两者同 emoji，
    #    按关键词包含判定时 `📋 Reserved` 不会误命中 `Audit` 行（反之亦然）。
    canonical_order = [
        ("✅ Approved", "Approved"),
        ("🟡 Partial", "Partial"),
        ("❌ Not Implemented", "Not Implemented"),
        ("⛔ Superseded", "Superseded"),
        ("🔍 Proposed", "Proposed"),
        ("📋 Reserved", "Reserved"),
        ("📋 Audit", "Audit"),
    ]
    status_counts: dict[str, int] = {label: 0 for label, _ in canonical_order}
    status_counts["❓ Unknown"] = 0
    for a in adrs:
        matched = False
        for label, keyword in canonical_order:
            if keyword in a["status"]:
                status_counts[label] += 1
                matched = True
                break
        if not matched:
            status_counts["❓ Unknown"] += 1

    lines.append("| 状态 | 数量 |")
    lines.append("|------|------|")
    for label, _ in canonical_order:
        if status_counts[label] > 0:
            lines.append(f"| {label} | {status_counts[label]} |")
    if status_counts["❓ Unknown"] > 0:
        lines.append(f"| ❓ Unknown | {status_counts['❓ Unknown']} |")
    lines.append("")
    lines.append("---")
    lines.append("")

    # === 第五节：阶段映射（历史视角） ===
    lines.append("## 五、按阶段分类（历史视角）")
    lines.append("")
    lines.append("> ADR 编号反映历史阶段分类（参见 `.omo/plans/project-organization.md`）：")
    lines.append(">")
    lines.append("> - 0001-0009: 基础设施层（ILLMProvider/EventBus/DSLEngine/ToolRegistry/Context 等）")
    lines.append("> - 0010-0014: 记忆系统（已大部分归档到 `docs/archive/adr/`）")
    lines.append("> - 0015-0018: 推理引擎（已大部分归档）")
    lines.append("> - 0019-0023: 智能体层（InteractionBus/ThreadModel/PDK/Plugin/ToolResult）")
    lines.append("> - 0024-0028: 预留范围（无 ADR）")
    lines.append("> - 0029+ 0030-0036: 异步/策略/路由/内核（大部分已归档）")
    lines.append(">")
    lines.append("> 当前活动 ADR 主要集中在 **0001-0009（基础）** 与 **0019-0033（智能体+策略）** 范围。")
    lines.append("> 13 个已废弃 ADR 已归档到 `docs/archive/adr/`（参见 2026-06-12 Stage 2 / Task 7）。")
    lines.append("")

    return "\n".join(lines) + "\n"


# ----------------------------------------------------------------------------
# 入口
# ----------------------------------------------------------------------------

def main() -> int:
    parser = argparse.ArgumentParser(
        description="自动生成 docs/adr-management/relationships.md — 扫描 ADR 文件并渲染关联性分析"
    )
    parser.add_argument(
        "adr_dir", nargs="?", default="docs/adr",
        help="ADR 目录路径（默认: docs/adr）",
    )
    parser.add_argument(
        "-o", "--output", default="docs/adr-management/relationships.md",
        help="输出文件路径（默认: docs/adr-management/relationships.md）",
    )
    parser.add_argument(
        "--check", action="store_true",
        help="检查模式：若输出文件与生成结果不一致则退出 1（CI 集成用）",
    )
    args = parser.parse_args()

    adr_dir = Path(args.adr_dir)
    if not adr_dir.exists():
        print(f"ERROR: 目录不存在: {adr_dir}", file=sys.stderr)
        return 2
    if not adr_dir.is_dir():
        print(f"ERROR: 不是目录: {adr_dir}", file=sys.stderr)
        return 2

    # 扫描并解析所有 ADR
    adrs: list[dict] = []
    for path in _candidate_paths(adr_dir):
        parsed = parse_adr(path)
        if parsed:
            adrs.append(parsed)

    if not adrs:
        print(f"ERROR: 在 {adr_dir} 中未找到任何 ADR 文件", file=sys.stderr)
        return 2

    output = render_markdown(adrs)

    if args.check:
        out_path = Path(args.output)
        if out_path.exists() and out_path.read_text(encoding="utf-8") == output:
            print(f"✓ {args.output} 已最新（{len(adrs)} 个 ADR）")
            return 0
        print(f"✗ {args.output} 已过期 — 请运行: python3 tools/adr_relationships.py")
        return 1

    # 写入模式
    out_path = Path(args.output)
    out_path.write_text(output, encoding="utf-8")
    print(f"✓ 已写入 {args.output}（{len(adrs)} 个 ADR，{len(output)} 字节）")
    return 0


if __name__ == "__main__":
    sys.exit(main())