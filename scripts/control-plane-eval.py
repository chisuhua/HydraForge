#!/usr/bin/env python3
# scripts/control-plane-eval.py
# 功能描述: Phase 7 (Control Plane) 启动 6 项条件评估脚本 — 一键检测 6 项前置条件状态
#           输出决策表 (PASS / FAIL / CONDITIONAL / ABORT) + 后续路径建议
# 设计依据: OpenSpec change `from-roadmap-phase-6c-control-plane-eval` (design D-1~D-5)
#           ADR-0076 §Phase 7 启动条件 (6 项) + ADR-0079 统一会话模型
# 作者: Sisyphus
# 最后修改日期: 2026-09-02

# 6 项启动条件 (per active-status.md §四 + ADR-0076 + 路线图 v3 §Phase 7):
#   C1: AgentForge ≥2 agent 已 ship —— 判据对象是 **AgentForge 独立仓**里已注册的
#       domain agent (include/agentforge/agents/*.h 的 kAgentId)，**不是** 本 monorepo 的
#       examples/ 或 PDK plugin (2026-12-14 修: 旧实现硬编码 count=1 且读 2026-09 的 proposal
#       原文 ⇒ U4 (2026-09-03, AgentForge 已有 2 个 agent) 之后仍报 FAIL)
#   C2: Solo Dev 容量 ≥2 人 OR ≥80h/双周 (active-status.md §四 capacity 字段, 可 --override)
#   C3: ADR-0068 §附录 A amendment PR 14 候选主题 ship (git log 搜索)
#   C4: ADR-0073 完整 ship D2+D3 (schema-complete change)
#   C5: Evidence Gate PASS —— 取 **docs/audits/ 下最新**的 Evidence Gate 裁决记录
#       (2026-12-14 修: 旧实现 glob 写死 '*evidence-gate-v1.md' ⇒ 只命中 2026-09-02 的
#        Conditional 决议，永远看不到 2026-12-11 的 v2 PASS ⇒ 报旧结论)
#   C6: ADR-0075 EnvBackend ship Local+Docker (env_backend.h + 实现)

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from datetime import datetime
from pathlib import Path

# ----------------------------------------------------------------------------
# 常量定义
# ----------------------------------------------------------------------------

REPO_ROOT = Path(__file__).resolve().parent.parent

# 6 项条件名称与说明 (供 --help 与决策表使用)
CONDITION_NAMES = {
    "C1": "AgentForge >=2 agents shipped",
    "C2": "Solo Dev capacity >=2 people OR >=80h/2wks",
    "C3": "ADR-0068 Appendix A amendment (PR 14 topics) shipped",
    "C4": "ADR-0073 fully shipped D2+D3",
    "C5": "Evidence Gate PASS (parse-valid >=85% + task-success L1 >=70%)",
    "C6": "ADR-0075 EnvBackend shipped (Local+Docker)",
}

# 退出码语义 (per tasks.md §6.4): 0=PASS, 1=FAIL, 2=ABORT, 3=ERROR
EXIT_PASS = 0
EXIT_FAIL = 1
EXIT_ABORT = 2
EXIT_ERROR = 3

# Status 枚举字符串 (决策表 + 决议文档共用)
STATUS_PASS = "PASS"
STATUS_FAIL = "FAIL"
STATUS_PARTIAL = "PARTIAL"
STATUS_ABORT = "ABORT"


# ----------------------------------------------------------------------------
# 取数辅助 (2026-12-14 新增)
#
# 背景: 本脚本曾长期**读旧文档**报旧结论（C1 读 2026-09 的 proposal、C5 的 glob 只命中
# 2026-09-02 的 Conditional 决议）⇒ 事实已变但诊断器不跟随。
# ⇒ 原则: 每项条件的取数源必须指向**当前事实的权威位置**，且找不到时判 ABORT（数据缺失）
#   而不是 FAIL（事实不满足）—— 二者在决策树里走不同分支。
# ----------------------------------------------------------------------------

def locate_agentforge_repo(explicit: str = "") -> Path | None:
    """定位 AgentForge 独立仓；找不到返回 None（调用方应判 ABORT 而非 FAIL）。

    定位顺序: --agentforge-repo 参数 > AGENTFORGE_REPO 环境变量 > monorepo 同级目录。
    判据: 存在 include/agentforge/agents/ 目录（AgentForge 自有头文件布局）。

    ⚠️ 显式源（参数 / 环境变量）是**权威**的：给了但不像 AgentForge 仓 ⇒ 直接 None，
       **不**回落到自动发现 —— 否则「显式指错了路径」会被静默掩盖成「另一个仓的结论」。
    """
    for cand in (explicit, os.environ.get("AGENTFORGE_REPO", "").strip()):
        if not cand:
            continue
        c = Path(cand).expanduser()
        return c.resolve() if (c / "include" / "agentforge" / "agents").is_dir() else None
    parent = REPO_ROOT.parent
    for c in (parent / "AgentForge", parent / "agentforge"):
        if (c / "include" / "agentforge" / "agents").is_dir():
            return c.resolve()
    return None


def count_agentforge_agents(repo: Path) -> list[tuple[str, str]]:
    """统计 AgentForge 已注册的独立 domain agent。

    取数: include/agentforge/agents/*.h 里 `kAgentId = "..."` 的定义去重
    （每个 concrete agent 类各定义一个稳定 id）。
    返回: [(agent_id, "relative/path.h:line")]
    """
    found: dict[str, str] = {}
    headers = sorted((repo / "include" / "agentforge" / "agents").glob("*.h"))
    for hdr in headers:
        text = hdr.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'kAgentId\s*=\s*"([^"]+)"', text):
            aid = m.group(1)
            if aid not in found:
                line_no = text[: m.start()].count("\n") + 1
                found[aid] = f"{hdr.relative_to(repo)}:{line_no}"
    return list(found.items())


# Evidence Gate 裁决记录候选 glob（排除 .template）；按文件名日期前缀取最新
_EVIDENCE_CANDIDATE_GLOBS = ("*evidence-gate*.md", "*execution-baseline-real*.md")
# 匹配裁决行: `**Verdict**: **PASS**` / `- **Verdict**: FAIL` / `**Verdict**: **Conditional**`
# ⚠️ 不匹配 `**Verdict scope (...)**:` —— 「Verdict」后必须紧跟可选 `**` + `:`。
_VERDICT_RE = re.compile(
    r"^\s*(?:[-*>]\s*)?\*{0,2}Verdict\*{0,2}\s*[:：]\s*\*{0,2}([A-Za-z]+)", re.MULTILINE
)


# ----------------------------------------------------------------------------
# 数据模型
# ----------------------------------------------------------------------------

@dataclass
class ConditionResult:
    """单项条件检测结果"""
    name: str
    status: str          # PASS / FAIL / PARTIAL / ABORT
    evidence: str = ""   # file:line 引用或 git log 证据
    details: str = ""    # 补充说明

    def to_dict(self) -> dict:
        return {
            "name": self.name,
            "status": self.status,
            "evidence": self.evidence,
            "details": self.details,
        }


@dataclass
class EvalResult:
    """评估结果（决策表）"""
    conditions: list = field(default_factory=list)   # [ConditionResult, ...]
    decision: str = ""     # RecommendStart / DescopeOrContinue / Conditional / Abort
    summary: str = ""
    generated_at: str = ""
    repo_root: str = ""

    def to_dict(self) -> dict:
        return {
            "conditions": [c.to_dict() for c in self.conditions],
            "decision": self.decision,
            "summary": self.summary,
            "generated_at": self.generated_at,
            "repo_root": self.repo_root,
        }


# ----------------------------------------------------------------------------
# 工具函数
# ----------------------------------------------------------------------------

def run_git(args: list) -> str:
    """运行 git 命令并返回 stdout (strip)。失败返回空字符串。"""
    try:
        proc = subprocess.run(
            ["git", *args],
            cwd=str(REPO_ROOT),
            capture_output=True,
            text=True,
            timeout=30,
        )
        return proc.stdout.strip()
    except (subprocess.SubprocessError, OSError):
        return ""


def file_evidence(path: str, line: int = 0) -> str:
    """构造 file:line 证据引用 (相对 repo root)"""
    if line > 0:
        return f"{path}:{line}"
    return path


def grep_in_file(rel_path: str, pattern: str) -> tuple:
    """在文件中 grep pattern，返回 (matched_line, line_no) 或 (None, 0)"""
    full_path = REPO_ROOT / rel_path
    if not full_path.exists():
        return (None, 0)
    try:
        content = full_path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return (None, 0)
    for i, line in enumerate(content.splitlines(), start=1):
        if re.search(pattern, line):
            return (line.strip(), i)
    return (None, 0)


# ----------------------------------------------------------------------------
# 6 项条件检测函数 (per tasks.md §1.2)
# ----------------------------------------------------------------------------

def detect_c1_agentforge_agents(agentforge_repo: str = "") -> ConditionResult:
    """C1: AgentForge >=2 agent 已 ship

    判据对象 = **AgentForge 独立仓**里已注册的 domain agent
    (include/agentforge/agents/*.h 的 kAgentId 定义) —— 不是本 monorepo 的 examples/
    也不是 PDK plugin 内部的 agent class。

    ⚠️ 2026-12-14 修：旧实现硬编码 `count = 1` 并把 2026-09 的 proposal 原文当证据
       ⇒ AgentForge 在 2026-09-03 (U4) 已有 2 个 agent 之后仍报 FAIL（读旧文档）。
    ⚠️ 找不到 AgentForge 仓时判 **ABORT**（数据缺失 → 决策树 Abort 分支）而不是 FAIL
       （事实不满足）—— 二者走不同分支，混淆会掩盖「该装 AgentForge 还是该跳过」。
    """
    repo = locate_agentforge_repo(agentforge_repo)
    if repo is None:
        return ConditionResult(
            name="C1",
            status=STATUS_ABORT,
            evidence="AgentForge 仓未找到（--agentforge-repo / AGENTFORGE_REPO / monorepo 同级目录）",
            details="无法判定 C1（数据缺失）— 需人工 --override C1=true",
        )
    agents = count_agentforge_agents(repo)
    evidence = "; ".join(f"{aid} @ {loc}" for aid, loc in agents) or "(no kAgentId found)"
    if len(agents) >= 2:
        return ConditionResult(
            name="C1",
            status=STATUS_PASS,
            evidence=evidence,
            details=f"AgentForge 检测到 {len(agents)} 个已注册 domain agent (>=2)",
        )
    return ConditionResult(
        name="C1",
        status=STATUS_FAIL,
        evidence=evidence,
        details=f"AgentForge 只检测到 {len(agents)} 个已注册 domain agent (<2) — 可用 --override C1=true 覆盖",
    )


def detect_c2_solo_dev_capacity(override_value: str = "") -> ConditionResult:
    """C2: Solo Dev 容量 >=2 人 OR >=80h/双周 — 解析 active-status.md §四"""
    if override_value:
        # 人工覆盖: 接受 "true"/"pass"/"yes"/">=2"/"80" 等形式
        low = override_value.strip().lower()
        if low in {"true", "pass", "yes", "ok", "2", ">=2", "80", "80h"}:
            return ConditionResult(
                name="C2",
                status=STATUS_PASS,
                evidence="--override (human review)",
                details=f"人工覆盖为 PASS (override={override_value})",
            )
        return ConditionResult(
            name="C2",
            status=STATUS_FAIL,
            evidence="--override (human review)",
            details=f"人工覆盖为 FAIL (override={override_value})",
        )

    # 自动检测: 权威源是 gap-analysis 的 Solo Dev 容量表 + active-status 参考
    gap = REPO_ROOT / "docs" / "architecture" / "adr-implementation-status-gap-analysis.md"
    if gap.exists():
        line, line_no = grep_in_file(
            "docs/architecture/adr-implementation-status-gap-analysis.md",
            r"Solo Dev 容量.*[0-9]+ 人.*(h|双周)",
        )
        if line:
            if re.search(r"1\s*人|❌", line):
                return ConditionResult(
                    name="C2",
                    status=STATUS_FAIL,
                    evidence=file_evidence("docs/architecture/adr-implementation-status-gap-analysis.md", line_no),
                    details=f"Solo Dev 单人容量: '{line.strip()[:90]}' (<2 人 / <80h 双周) — 可用 --override C2=true 覆盖",
                )
            if re.search(r"≥\s*2|>=?\s*2|2\s*人", line):
                return ConditionResult(
                    name="C2",
                    status=STATUS_PASS,
                    evidence=file_evidence("docs/architecture/adr-implementation-status-gap-analysis.md", line_no),
                    details=f"容量条件满足: '{line.strip()[:90]}'",
                )
    active_status = REPO_ROOT / "docs/active-status.md"
    if not active_status.exists():
        return ConditionResult(
            name="C2",
            status=STATUS_ABORT,
            evidence="docs/active-status.md (missing)",
            details="active-status.md 不存在，无法读取 capacity 字段 — 需人工 --override",
        )
    line, line_no = grep_in_file("docs/active-status.md", r"Solo ?Dev|容量|1 人|27h|双周")
    if line is None:
        return ConditionResult(
            name="C2",
            status=STATUS_ABORT,
            evidence="docs/active-status.md (no capacity field)",
            details="active-status.md 未找到 capacity 字段 — 需人工 --override",
        )
    # 启发式: 检测 "1 人" / "~27h" / "27h/周" 等单人容量信号
    if re.search(r"1\s*人|~?27h|27h/周|单人", line, re.IGNORECASE):
        return ConditionResult(
            name="C2",
            status=STATUS_FAIL,
            evidence=file_evidence("docs/active-status.md", line_no),
            details=f"Solo Dev 单人容量信号: '{line[:80]}' (<2 人 / <80h 双周)",
        )
    if re.search(r"2\s*人|>=?\s*2|80h|≥80", line):
        return ConditionResult(
            name="C2",
            status=STATUS_PASS,
            evidence=file_evidence("docs/active-status.md", line_no),
            details=f"容量条件满足: '{line[:80]}'",
        )
    return ConditionResult(
        name="C2",
        status=STATUS_ABORT,
        evidence=file_evidence("docs/active-status.md", line_no),
        details=f"无法判定容量: '{line[:80]}' — 需人工 --override",
    )


def detect_c3_adr0068_appendix_a() -> ConditionResult:
    """C3: ADR-0068 §附录 A amendment PR 14 候选主题 ship"""
    # 证据 1: git log 搜索 ADR-0068 amendment / PR 14 主题
    git_hits = run_git(["log", "--oneline", "-50", "--grep=0068", "--grep=附录 A", "--grep=PR 14", "--all-match"])
    evidence_src = ""
    if git_hits:
        evidence_src = f"git log (ADR-0068 amendment): {git_hits.splitlines()[0]}"
    # 证据 2: ADR-0068 文档状态
    line, line_no = grep_in_file("docs/adr/adr-0068-event-emission-contract.md", r"✅ Approved|附录 A.*ship|Amendment.*ship|v1\.4")
    if line:
        evidence_src = f"{evidence_src} | {file_evidence('docs/adr/adr-0068-event-emission-contract.md', line_no)}"
    if git_hits or (line and ("Approved" in line or "ship" in line.lower())):
        final_ev = evidence_src or "git log + adr-0068 文档 (2026-08-13 archived)"
        return ConditionResult(
            name="C3",
            status=STATUS_PASS,
            evidence=final_ev,
            details="ADR-0068 附录 A amendment PR 14 候选主题已 ship (2026-08-13 archived)",
        )
    return ConditionResult(
        name="C3",
        status=STATUS_FAIL,
        evidence="git log (no ADR-0068 amendment found) + docs/adr/adr-0068-event-emission-contract.md",
        details="ADR-0068 附录 A amendment 未检测到 ship 证据",
    )


def detect_c4_adr0073_d3() -> ConditionResult:
    """C4: ADR-0073 完整 ship D2+D3 (schema-complete change)"""
    # 证据 1: schema-complete change 是否 archived
    schema_change = REPO_ROOT / "openspec" / "changes" / "archive" / "2026-08-18-from-roadmap-phase-6c-schema-complete"
    if schema_change.exists():
        return ConditionResult(
            name="C4",
            status=STATUS_PASS,
            evidence="openspec/changes/archive/2026-08-18-from-roadmap-phase-6c-schema-complete/",
            details="ADR-0073 D3 (ToolCoordinator 4 步校验层) 已 ship (C9, 2026-08-18)",
        )
    # 证据 2: 4 步校验层实现文件 (tool_coordinator / schema validator)
    tc = REPO_ROOT / "src" / "common" / "tools" / "tool_coordinator.cpp"
    if tc.exists():
        return ConditionResult(
            name="C4",
            status=STATUS_PARTIAL,
            evidence="src/common/tools/tool_coordinator.cpp",
            details="ToolCoordinator 存在, 但 schema-complete change 未 archived 确认 — 判定 PARTIAL",
        )
    return ConditionResult(
        name="C4",
        status=STATUS_FAIL,
        evidence="openspec/changes/archive/ (no schema-complete) + src/common/tools/ (no tool_coordinator)",
        details="ADR-0073 D3 未检测到 ship 证据",
    )


def detect_c5_evidence_gate_pass(audits_dir: Path | None = None) -> ConditionResult:
    """C5: Evidence Gate PASS — 读 **最新** 的 Evidence Gate 裁决记录

    取数规则：候选 = docs/audits/ 下 '*evidence-gate*.md' + '*execution-baseline-real*.md'
    （排除 .template）；按**文件名日期前缀**取最新者；解析其 `Verdict` 词。

    ⚠️ 2026-12-14 修：旧实现 glob 写死 '*evidence-gate-v1.md' ⇒ 只命中 2026-09-02 的
       Conditional 决议（mock 88.24%），**永远看不到** 2026-12-11 的 v2 真实 baseline
       (parse_valid 0.994 ⇒ PASS) ⇒ 报旧结论。
    ⚠️ 同族缺陷：「Verdict scope (...)」这类**不是**裁决行的标题不得被当成 Verdict。
    """
    audits = audits_dir if audits_dir is not None else (REPO_ROOT / "docs" / "audits")
    if not audits.exists():
        return ConditionResult(
            name="C5",
            status=STATUS_FAIL,
            evidence="docs/audits/ (missing)",
            details="Evidence Gate 裁决目录不存在 — 条件不满足",
        )
    candidates: dict[Path, tuple[str, str]] = {}   # path -> (date_prefix, verdict)
    for pattern in _EVIDENCE_CANDIDATE_GLOBS:
        for p in audits.glob(pattern):
            if not p.is_file() or p.name.endswith(".template"):
                continue
            content = p.read_text(encoding="utf-8", errors="replace")
            m = _VERDICT_RE.search(content)
            if not m:
                continue
            dm = re.match(r"(\d{4}-\d{2}-\d{2})", p.name)
            candidates[p] = (dm.group(1) if dm else "", m.group(1).upper())
    if not candidates:
        return ConditionResult(
            name="C5",
            status=STATUS_FAIL,
            evidence="docs/audits/ (no Evidence Gate 裁决记录)",
            details="未找到任何可解析 Verdict 的 Evidence Gate 裁决记录 — 条件不满足",
        )
    latest_path, (date_key, verdict) = max(
        candidates.items(), key=lambda kv: (kv[1][0], kv[0].stat().st_mtime)
    )
    try:
        evidence = str(latest_path.relative_to(REPO_ROOT))
    except ValueError:
        evidence = str(latest_path)
    when = date_key or "n/a"
    if verdict == STATUS_PASS:
        return ConditionResult(
            name="C5",
            status=STATUS_PASS,
            evidence=evidence,
            details=f"Evidence Gate 最新裁决 = PASS（记录日期 {when}）",
        )
    return ConditionResult(
        name="C5",
        status=STATUS_FAIL,
        evidence=evidence,
        details=f"Evidence Gate 最新裁决 = {verdict}（记录日期 {when}）— 非 PASS, 条件不满足",
    )


def detect_c6_adr0075_env_backend() -> ConditionResult:
    """C6: ADR-0075 EnvBackend ship Local+Docker"""
    env_h = REPO_ROOT / "include" / "agenticdsl" / "env" / "env_backend.h"
    local_cpp = REPO_ROOT / "src" / "modules" / "env" / "local_backend.cpp"
    docker_cpp = REPO_ROOT / "src" / "modules" / "env" / "docker_backend.cpp"
    # 宽松搜索实现文件位置
    if not local_cpp.exists():
        for p in (REPO_ROOT / "src").rglob("*local_backend*"):
            local_cpp = p
            break
    if not docker_cpp.exists():
        for p in (REPO_ROOT / "src").rglob("*docker_backend*"):
            docker_cpp = p
            break
    if env_h.exists() and local_cpp.exists() and docker_cpp.exists():
        return ConditionResult(
            name="C6",
            status=STATUS_PASS,
            evidence=f"{env_h.relative_to(REPO_ROOT)} + {local_cpp.relative_to(REPO_ROOT)} + {docker_cpp.relative_to(REPO_ROOT)}",
            details="ADR-0075 EnvBackend Local+Docker 已 ship (2026-08-18)",
        )
    if env_h.exists():
        return ConditionResult(
            name="C6",
            status=STATUS_PARTIAL,
            evidence=str(env_h.relative_to(REPO_ROOT)),
            details="IEnvBackend 接口存在, 但 Local/Docker 实现文件未全部找到",
        )
    return ConditionResult(
        name="C6",
        status=STATUS_FAIL,
        evidence="include/agenticdsl/env/env_backend.h (missing)",
        details="ADR-0075 EnvBackend 未检测到 ship 证据",
    )


# ----------------------------------------------------------------------------
# 决策树 (per design D-4)
# ----------------------------------------------------------------------------

def evaluate_control_plane(conditions: list, relaxed: bool = False) -> EvalResult:
    """决策树公式化 (design D-4):
    - 6 项全 PASS → RecommendStart
    - 任一数据缺失 (ABORT) → Abort (需人工 override)
    - 任一阻塞条件 (C1/C2/C5/C6) FAIL → DescopeOrContinue
    - 条件 3 ✅ + 其他 🟡/非阻塞 FAIL → Conditional
    - 其余 (≥2 FAIL 含阻塞) → DescopeOrContinue
    """
    statuses = {c.name: c.status for c in conditions if c.name in CONDITION_NAMES}

    # --relaxed 模式: 为 C2 FAIL details 添加标记 (per Oracle P0)
    # 标记让 reviewer 看清 C2 实际状态 + 决策依据
    if relaxed:
        for c in conditions:
            if c.name == "C2" and c.status == STATUS_FAIL:
                c.details = c.details + " (relaxed mode: not blocking)"
    # 缺失条件 → Abort
    missing = [n for n in CONDITION_NAMES if n not in statuses]
    if missing:
        return EvalResult(
            conditions=conditions,
            decision="Abort",
            summary=f"条件数据缺失: {', '.join(missing)} — 需补充检测或人工 --override",
        )
    # ABORT 状态
    aborted = [n for n, s in statuses.items() if s == STATUS_ABORT]
    if aborted:
        return EvalResult(
            conditions=conditions,
            decision="Abort",
            summary=f"条件 {', '.join(aborted)} 数据缺失 — 需人工 --override 后再评估",
        )
    # 全 PASS → RecommendStart
    if all(s == STATUS_PASS for s in statuses.values()):
        return EvalResult(
            conditions=conditions,
            decision="RecommendStart",
            summary="6 项条件全部 PASS — 建议立即启动 Phase 7a",
        )
    # 阻塞条件 FAIL (C1/C2/C5/C6) → DescopeOrContinue
    # per Oracle session ses_f9ab25dcfffetx4J5UFA7JYBKV P0 建议 + roadmap.md Q2b 决策树放松口径:
    # --relaxed 模式下 C2 (Solo Dev 容量, 外部组织约束) 从 blocking 集合降级为非阻塞
    blocking_set = ("C1", "C2", "C5", "C6") if not relaxed else ("C1", "C5", "C6")
    blocking = [n for n in blocking_set if statuses.get(n) == STATUS_FAIL]
    if len(blocking) >= 1:
        return EvalResult(
            conditions=conditions,
            decision="DescopeOrContinue",
            summary=f"阻塞条件 {', '.join(blocking)} FAIL — 建议 descope 或继续前置 ship 后再启动 Phase 7",
        )
    # 条件 3 ✅ + 其他 🟡/非阻塞 → Conditional
    if statuses.get("C3") == STATUS_PASS:
        non_pass = [n for n, s in statuses.items() if s != STATUS_PASS]
        return EvalResult(
            conditions=conditions,
            decision="Conditional",
            summary=f"条件 3 已满足, 但 {', '.join(non_pass)} 未全 PASS — 建议 ship 剩余前置条件后再决议",
        )
    return EvalResult(
        conditions=conditions,
        decision="DescopeOrContinue",
        summary="存在未 PASS 条件 — 建议继续前置 ship",
    )


# ----------------------------------------------------------------------------
# 输出渲染
# ----------------------------------------------------------------------------

def render_markdown_table(result: EvalResult) -> str:
    """渲染决策表 Markdown 格式"""
    lines = [
        "# Control Plane 启动条件评估（自动检测）",
        "",
        f"- **生成时间**: {result.generated_at}",
        f"- **仓库根**: {result.repo_root}",
        f"- **Decision**: **{result.decision}**",
        f"- **Summary**: {result.summary}",
        "",
        "| 条件 | 状态 | 证据 | 说明 |",
        "|------|:----:|------|------|",
    ]
    for c in result.conditions:
        lines.append(f"| {c.name} | {c.status} | {c.evidence} | {c.details} |")
    return "\n".join(lines)


# ----------------------------------------------------------------------------
# CLI 入口 (per tasks.md §1.4)
# ----------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="control-plane-eval.py",
        description="Phase 7 (Control Plane) 启动 6 项条件评估 — 一键检测 + 决策表输出",
        epilog=(
            "6 项启动条件:\n"
            "  C1: AgentForge >=2 agents shipped\n"
            "  C2: Solo Dev capacity >=2 people OR >=80h/2wks\n"
            "  C3: ADR-0068 Appendix A amendment shipped\n"
            "  C4: ADR-0073 fully shipped D2+D3\n"
            "  C5: Evidence Gate PASS\n"
            "  C6: ADR-0075 EnvBackend shipped (Local+Docker)\n"
            "exit codes: 0=PASS(RecommendStart), 1=FAIL(DescopeOrContinue/Conditional), 2=ABORT, 3=ERROR"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--override", action="append", default=[], metavar="COND=VALUE",
        help="人工覆盖条件状态 (可多次): --override C2=true / --override C2=false",
    )
    parser.add_argument(
        "--output", choices=["md", "json"], default="md",
        help="输出格式 (默认 md)",
    )
    parser.add_argument(
        "--dry-run", action="store_true",
        help="仅输出决策表, 不写任何文件",
    )
    parser.add_argument(
        "--relaxed", action="store_true",
        help="(per Oracle session ses_f9ab25dcfffetx4J5UFA7JYBKV P0 + roadmap.md Q2b) 让 C2 (Solo Dev 容量, 外部组织约束) 从决策树 blocking 集合降级为非阻塞。C2 状态仍 FAIL 真实状态, 仅不阻塞决策。默认 OFF (向后兼容)。",
    )
    parser.add_argument(
        "--agentforge-repo", default="", metavar="DIR",
        help="AgentForge 独立仓路径 (C1 取数源)。默认: AGENTFORGE_REPO 环境变量 → monorepo 同级目录 AgentForge/agentforge。",
    )
    parser.add_argument(
        "--self-test", action="store_true",
        help="自检: 证明 C1/C5 的取数是 load-bearing (改 1 个字符必翻转判定)。不跑评估。",
    )
    return parser


def run_self_test() -> int:
    """自检 —— 证明新判据**不是恒绿**。

    做法: 造隔离副本 → 改 1 个字符 → 必须翻转判定。
    覆盖:
      T1 C1: 2 个 kAgentId ⇒ PASS；1 个 ⇒ FAIL；仓不存在 ⇒ ABORT
      T2 C5: 最新记录 Verdict=PASS ⇒ PASS；同一文件改 1 字符 (PASS→FAIL) ⇒ 必须翻成 FAIL
      T3 C5: 「Verdict scope (...)」不得被当成裁决行
    """
    failures: list[str] = []

    def check(name: str, cond: bool, detail: str = "") -> None:
        if cond:
            print(f"  [PASS] {name}")
        else:
            print(f"  [FAIL] {name} {detail}")
            failures.append(name)

    print("== T1: C1 取数（AgentForge 独立仓的 kAgentId）==")
    with tempfile.TemporaryDirectory(prefix="cpe-selftest-") as td:
        tmp = Path(td)

        def make_agentforge(agent_ids: list[str]) -> Path:
            root = tmp / f"af_{len(agent_ids)}_{abs(hash(tuple(agent_ids))) % 9973}"
            hdr_dir = root / "include" / "agentforge" / "agents"
            hdr_dir.mkdir(parents=True, exist_ok=True)
            for i, aid in enumerate(agent_ids):
                (hdr_dir / f"agent_{i}.h").write_text(
                    f'// test\nclass A{i} {{ public:\n  static constexpr const char* kAgentId = "{aid}";\n}};\n',
                    encoding="utf-8",
                )
            return root

        r = detect_c1_agentforge_agents(str(make_agentforge(["coding_assistant", "doc_writer"])))
        check("C1 两个 agent ⇒ PASS", r.status == STATUS_PASS, f"(got {r.status})")

        r = detect_c1_agentforge_agents(str(make_agentforge(["only_one"])))
        check("C1 一个 agent ⇒ FAIL", r.status == STATUS_FAIL, f"(got {r.status})")

        r = detect_c1_agentforge_agents(str(tmp / "does_not_exist"))
        check("C1 仓缺失 ⇒ ABORT", r.status == STATUS_ABORT, f"(got {r.status})")

    print("== T2: C5 取数（最新裁决记录 + Verdict 值 load-bearing）==")
    with tempfile.TemporaryDirectory(prefix="cpe-selftest-") as td:
        audits = Path(td)
        (audits / "2026-01-01-evidence-gate-v1.md").write_text(
            "> **Status**: Conditional\n\n**Verdict**: **Conditional** (mock)\n", encoding="utf-8"
        )
        (audits / "2026-02-02-execution-baseline-real-v2.md").write_text(
            "# v2\n\n> **Verdict**: **PASS** (parse_valid 0.994)\n", encoding="utf-8"
        )
        r = detect_c5_evidence_gate_pass(audits)
        check("C5 取最新(2026-02-02) ⇒ PASS", r.status == STATUS_PASS, f"(got {r.status})")
        check("C5 证据指向 v2 文件", "2026-02-02" in r.evidence, f"(evidence={r.evidence})")

        # 突变体: 同一文件改 1 个字符 PASS→FAIL ⇒ 必须翻成 FAIL
        target = audits / "2026-02-02-execution-baseline-real-v2.md"
        target.write_text(
            target.read_text(encoding="utf-8").replace("**PASS**", "**FAIL**"), encoding="utf-8"
        )
        r = detect_c5_evidence_gate_pass(audits)
        check("C5 突变体(PASS→FAIL) ⇒ FAIL", r.status == STATUS_FAIL, f"(got {r.status})")

    print("== T3: C5 「Verdict scope」不是裁决行 ==")
    with tempfile.TemporaryDirectory(prefix="cpe-selftest-") as td:
        audits = Path(td)
        (audits / "2026-03-03-evidence-gate-v1.md").write_text(
            "> **Verdict scope (per design D-3)**: parse_valid 单维度\n\n**Verdict**: **Conditional**\n",
            encoding="utf-8",
        )
        r = detect_c5_evidence_gate_pass(audits)
        check("C5 scope 行不误判为 PASS", r.status == STATUS_FAIL, f"(got {r.status})")

    print()
    if failures:
        print(f"[SELFTEST] {len(failures)} 个用例失败: {', '.join(failures)}")
        return EXIT_FAIL
    print("[SELFTEST] 全部用例通过 —— 新判据具备判别力")
    return EXIT_PASS


def main(argv=None) -> int:
    args = build_parser().parse_args(argv)

    if args.self_test:
        return run_self_test()

    # 解析 --override
    overrides = {}
    for ov in args.override:
        if "=" not in ov:
            print(f"[ERROR] --override 格式错误: '{ov}' (期望 COND=VALUE), 如 --override C2=true", file=sys.stderr)
            return EXIT_ERROR
        cond, _, value = ov.partition("=")
        cond = cond.strip().upper()
        if cond not in CONDITION_NAMES:
            print(f"[ERROR] 未知条件: '{cond}' (可选: {', '.join(CONDITION_NAMES)})", file=sys.stderr)
            return EXIT_ERROR
        overrides[cond] = value.strip()

    # 6 项条件检测
    detectors = {
        "C1": lambda: detect_c1_agentforge_agents(args.agentforge_repo),
        "C2": lambda: detect_c2_solo_dev_capacity(overrides.get("C2", "")),
        "C3": detect_c3_adr0068_appendix_a,
        "C4": detect_c4_adr0073_d3,
        "C5": detect_c5_evidence_gate_pass,
        "C6": detect_c6_adr0075_env_backend,
    }
    conditions = []
    for name in CONDITION_NAMES:
        try:
            conditions.append(detectors[name]())
        except Exception as exc:  # noqa: BLE001 — 单条件检测失败降级为 ERROR
            conditions.append(ConditionResult(
                name=name,
                status=STATUS_ABORT,
                evidence="detection error",
                details=f"检测异常: {exc}",
            ))

    # --relaxed 模式下 C2 details 标记在 evaluate_control_plane 内部统一应用
    result = evaluate_control_plane(conditions, relaxed=args.relaxed)
    result.generated_at = datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
    result.repo_root = str(REPO_ROOT)

    # 输出
    if args.output == "json":
        print(json.dumps(result.to_dict(), indent=2, ensure_ascii=False))
    else:
        print(render_markdown_table(result))

    # 退出码 (per tasks.md §6.4)
    if result.decision == "RecommendStart":
        return EXIT_PASS
    if result.decision == "Abort":
        return EXIT_ABORT
    # DescopeOrContinue / Conditional → FAIL
    return EXIT_FAIL


if __name__ == "__main__":
    sys.exit(main())