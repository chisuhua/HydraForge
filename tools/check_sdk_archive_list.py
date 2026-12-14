#!/usr/bin/env python3
"""tools/check_sdk_archive_list.py

SDK 归档清单漂移守卫（D1 / 3b 形态的已知弱点的唯一防线）。

## 为什么需要

`AGENTICDSL_INSTALL_SDK=ON` 走的是「头 + 归档 + 手写 Config 造 IMPORTED target」
（作者 2026-12-14 裁定 3b），**不走** `install(EXPORT)`。代价是归档清单在两处各写一份：

- 根 `CMakeLists.txt` 的 `_hf_sdk_static_libs`（决定 `install(TARGETS ...)` 装哪些）
- `cmake/hydraforgeConfig.cmake.in` 的 `_hydraforge_sdk_archives`（决定下游链哪些）

两处一漂移，后果是**静默的**：
- Config 少一个 ⇒ 下游 `find_package` 成功、**链接期 undefined reference**（离事故很远才发现）；
- Config 多一个 ⇒ Config 里的 `EXISTS` 检查 FATAL_ERROR，但只在**下游**构建时炸。

⇒ 本守卫把两处对齐成机械判据，并额外校验「声明的名字真的是 STATIC 库 target」
（防手写错名 —— 那种错误 `install(TARGETS)` 会在 configure 期就报，但只在
`AGENTICDSL_INSTALL_SDK=ON` 时才暴露，CI 默认 OFF 就跑不到）。

## 判据

- **J1** 根 CMakeLists 的 `_hf_sdk_static_libs` 集合 == Config 模板里 `lib<name>.a` 的集合（双向）。
- **J2** 清单里每个名字都能在某处 `add_library(<name> STATIC` 找到（防拼写错误）。
- **J3** Config 模板必须带 `CPPHTTPLIB_OPENSSL_SUPPORT` 的 INTERFACE 契约
  （否则下游 TU 与 Runtime 的 httplib 宏不一致 ⇒ ODR 违例，见根 CMakeLists :27-32）。

## 用法

    python3 tools/check_sdk_archive_list.py              # 0 = 全过；1 = 有漂移
    python3 tools/check_sdk_archive_list.py --json
    python3 tools/check_sdk_archive_list.py --self-test  # 自检（含突变体）
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ROOT_CMAKE = ROOT / "CMakeLists.txt"
CONFIG_TMPL = ROOT / "cmake" / "hydraforgeConfig.cmake.in"

# 根 CMakeLists 里的 set(_hf_sdk_static_libs  ... )
_LIBS_RE = re.compile(r"set\(_hf_sdk_static_libs(.*?)\)", re.DOTALL)
# Config 模板里的 "${_hydraforge_libdir}/lib<name>.a"
_ARCHIVE_RE = re.compile(r'/lib([A-Za-z0-9_.+-]+)\.a"')
# add_library(<name> STATIC
_ADD_LIB_RE = re.compile(r"add_library\(\s*([A-Za-z0-9_.+-]+)\s+STATIC", re.MULTILINE)


def parse_declared_libs(text: str) -> list[str]:
    """从根 CMakeLists 抽 `set(_hf_sdk_static_libs ... )` 的条目。

    ⚠️ 必须**逐行**解析，不能用 `set\\(...(.*?)\\)` 这种非贪婪正则：
    列表块里的注释完全可能含 `()`（例如 `ChatSession::~ChatSession()`），
    非贪婪匹配会在那里截断 ⇒ 清单被静默读短（2026-12-14 实测踩到：
    断言报「根 25 / Config 27」，实际两处都是 27）。
    """
    lines = text.splitlines()
    start = None
    for i, ln in enumerate(lines):
        if ln.lstrip().startswith("set(_hf_sdk_static_libs"):
            start = i
            break
    if start is None:
        return []
    # 同一行可能有剩余内容（`set(... a b c)` 单行形态）
    out: list[str] = []
    for idx, raw in enumerate(lines[start:]):
        # 先剥注释：注释里的 `()` 不得影响结构判定
        body = raw.split("#", 1)[0]
        if idx == 0:
            body = body.split("set(_hf_sdk_static_libs", 1)[-1]
        # 列表结束 = 出现 `)`（可能是 `yaml-cpp)` 这种同行收尾，也可能是独立一行 `)`）
        if ")" in body:
            out += body.split(")", 1)[0].split()
            break
        out += body.split()
    return out


def parse_config_archives(text: str) -> list[str]:
    return _ARCHIVE_RE.findall(text)


def collect_static_targets() -> set[str]:
    found: set[str] = set()
    for p in list(ROOT.glob("CMakeLists.txt")) + list(ROOT.rglob("CMakeLists.txt")):
        if "build" in p.parts or "external" in p.parts:
            continue
        try:
            found |= set(_ADD_LIB_RE.findall(p.read_text(encoding="utf-8", errors="replace")))
        except OSError:
            continue
    return found


def check(root_cmake: Path = ROOT_CMAKE, config_tmpl: Path = CONFIG_TMPL,
          static_targets: set[str] | None = None) -> dict:
    declared = parse_declared_libs(root_cmake.read_text(encoding="utf-8"))
    archives = parse_config_archives(config_tmpl.read_text(encoding="utf-8"))
    cfg_text = config_tmpl.read_text(encoding="utf-8")

    declared_set, archive_set = set(declared), set(archives)
    missing_in_config = sorted(declared_set - archive_set)
    extra_in_config = sorted(archive_set - declared_set)

    targets = static_targets if static_targets is not None else collect_static_targets()
    # yaml-cpp 由 external/ 定义（被 collect 过滤），单独豁免
    unresolved = sorted(n for n in declared_set if n not in targets and n != "yaml-cpp")

    j1 = not missing_in_config and not extra_in_config
    j2 = not unresolved
    j3 = "CPPHTTPLIB_OPENSSL_SUPPORT" in cfg_text

    return {
        "ok": j1 and j2 and j3,
        "j1_ok": j1,
        "j1_missing_in_config": missing_in_config,
        "j1_extra_in_config": extra_in_config,
        "j2_ok": j2,
        "j2_unresolved": unresolved,
        "j3_ok": j3,
        "declared_count": len(declared),
        "config_count": len(archives),
    }


def run_self_test() -> int:
    fails: list[str] = []

    def ck(name: str, cond: bool, detail: str = "") -> None:
        print(f"  [{'PASS' if cond else 'FAIL'}] {name}" + ("" if cond else f" {detail}"))
        if not cond:
            fails.append(name)

    base_cmake = """set(_hf_sdk_static_libs
      agenticdsl_core
      agenticdsl_common
      yaml-cpp)
"""
    base_cfg = """set(_hydraforge_sdk_archives
    "${_hydraforge_libdir}/libagenticdsl_core.a"
    "${_hydraforge_libdir}/libagenticdsl_common.a"
    "${_hydraforge_libdir}/libyaml-cpp.a")
set_target_properties(hydraforge::runtime PROPERTIES
  INTERFACE_COMPILE_DEFINITIONS "CPPHTTPLIB_OPENSSL_SUPPORT")
"""
    targets = {"agenticdsl_core", "agenticdsl_common"}

    with tempfile.TemporaryDirectory(prefix="sdkarch-") as td:
        d = Path(td)
        c = d / "CMakeLists.txt"
        g = d / "cfg.in"

        c.write_text(base_cmake, encoding="utf-8")
        g.write_text(base_cfg, encoding="utf-8")
        r = check(c, g, targets)
        ck("基线（两处一致 + 宏契约在）⇒ 全过", r["ok"], f"({r})")

        # 突变体 1: Config 少一个归档 ⇒ J1 必红
        g.write_text(base_cfg.replace(
            '    "${_hydraforge_libdir}/libagenticdsl_common.a"\n', ""), encoding="utf-8")
        r = check(c, g, targets)
        ck("突变体: Config 少 1 个 ⇒ J1 红", not r["j1_ok"], f"({r['j1_missing_in_config']})")
        ck("  且列出缺的是 agenticdsl_common",
           r["j1_missing_in_config"] == ["agenticdsl_common"], f"({r['j1_missing_in_config']})")

        # 突变体 2: 名字拼错（Config 与根都写错同一名字）⇒ J2 必红（两处一致也抓得住）
        g.write_text(base_cfg.replace("agenticdsl_common", "agenticdsl_commn"), encoding="utf-8")
        c.write_text(base_cmake.replace("agenticdsl_common", "agenticdsl_commn"), encoding="utf-8")
        r = check(c, g, targets)
        ck("突变体: 同错名 ⇒ J1 过但 J2 红", r["j1_ok"] and not r["j2_ok"],
           f"(j1={r['j1_ok']} unresolved={r['j2_unresolved']})")

        # 突变体 3: 去掉 ODR 宏契约 ⇒ J3 必红
        c.write_text(base_cmake, encoding="utf-8")
        g.write_text(base_cfg.replace('INTERFACE_COMPILE_DEFINITIONS "CPPHTTPLIB_OPENSSL_SUPPORT"', ""),
                     encoding="utf-8")
        r = check(c, g, targets)
        ck("突变体: 去掉 ODR 宏契约 ⇒ J3 红", not r["j3_ok"], f"({r})")

        # 突变体 4: 列表块里的注释含 `()` ⇒ 解析不得被截断
        # （2026-12-14 实仓踩到的真 bug：`ChatSession::~ChatSession()` 让非贪婪正则提前收尾）
        c.write_text(
            "set(_hf_sdk_static_libs\n"
            "      # 注释里有 ChatSession::~ChatSession() 这种括号\n"
            "      agenticdsl_core\n"
            "      agenticdsl_common\n"
            "      yaml-cpp)\n",
            encoding="utf-8",
        )
        g.write_text(base_cfg, encoding="utf-8")
        parsed = parse_declared_libs(c.read_text(encoding="utf-8"))
        ck("解析: 注释里的 () 不截断清单", parsed == ["agenticdsl_core", "agenticdsl_common", "yaml-cpp"],
           f"(got {parsed})")

    print()
    if fails:
        print(f"[SELFTEST] {len(fails)} 个用例失败: {', '.join(fails)}")
        return 1
    print("[SELFTEST] 全部通过 —— 三条判据均有判别力")
    return 0


def render(rep: dict) -> str:
    lines = ["# SDK 归档清单守卫", ""]
    lines.append(f"- 根 CMakeLists 声明: **{rep['declared_count']}** 个 · Config 模板: **{rep['config_count']}** 个")
    lines.append("")
    lines.append(f"## J1 两处清单双向一致 —— {'✅' if rep['j1_ok'] else '❌'}")
    for n in rep["j1_missing_in_config"]:
        lines.append(f"  - 根有、Config 缺: `{n}`（下游会链接期 undefined reference）")
    for n in rep["j1_extra_in_config"]:
        lines.append(f"  - Config 有、根无: `{n}`（下游 find_package 会 FATAL_ERROR）")
    lines.append("")
    lines.append(f"## J2 清单名字都是 STATIC target —— {'✅' if rep['j2_ok'] else '❌'}")
    for n in rep["j2_unresolved"]:
        lines.append(f"  - 找不到 `add_library({n} STATIC)`: `{n}`")
    lines.append("")
    lines.append(f"## J3 ODR 宏契约（CPPHTTPLIB_OPENSSL_SUPPORT）—— {'✅' if rep['j3_ok'] else '❌'}")
    lines.append("")
    return "\n".join(lines)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="SDK 归档清单漂移守卫")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()

    rep = check()
    print(json.dumps(rep, indent=2, ensure_ascii=False) if args.json else render(rep))
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
