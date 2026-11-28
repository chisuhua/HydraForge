#!/usr/bin/env python3
"""校验 tests/DSL_KNOWN_DEFECTS.md 与测试源码里的 known-defect 标记一致。

规则（见 tests/DSL_KNOWN_DEFECTS.md 首段）:
  「当前登记」段的 id 集合 == `grep -rho 'known-defect:<id>' tests/` 的 id 集合

用法:
    python3 scripts/check-known-defects.py           # 校验, 不一致 exit 1
    python3 scripts/check-known-defects.py --list    # 打印两侧集合并退出 0

为什么需要: 缺陷修好后 Catch2 会报 unexpected pass（ctest 红）——那是**事后**信号；
这个脚本提供**事前**信号：登记表与源码标记不能漂移（漏登记 = 缺陷无人跟踪）。
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TESTS_DIR = os.path.join(ROOT, "tests")
REGISTRY = os.path.join(TESTS_DIR, "DSL_KNOWN_DEFECTS.md")

SECTION = "## 当前登记"
ID_RE = re.compile(r"^\|\s*`([A-Za-z0-9][A-Za-z0-9-]*)`\s*\|")
# 两种写法都要认：
#   1) 宏调用  KNOWN_DEFECT("D1")        —— 测试里唯一应该用的写法
#   2) 字面量  [known-defect:D1]          —— 只出现在宏定义与注释里
MARK_RE = re.compile(r"known-defect:([A-Za-z0-9][A-Za-z0-9-]*)")
CALL_RE = re.compile(r'KNOWN_DEFECT\("([A-Za-z0-9][A-Za-z0-9-]*)"\)')


def registry_ids():
    text = open(REGISTRY, encoding="utf-8").read()
    if SECTION not in text:
        print("ERROR: %s 缺少「%s」段" % (REGISTRY, SECTION))
        return None
    body = text.split(SECTION, 1)[1]
    # 到下一个二级标题为止
    body = re.split(r"^## ", body, maxsplit=1, flags=re.M)[0]
    ids = set()
    for line in body.splitlines():
        m = ID_RE.match(line.strip())
        if m:
            ids.add(m.group(1))
    return ids


def source_ids():
    ids = {}
    for dirpath, _dirnames, filenames in os.walk(TESTS_DIR):
        for name in filenames:
            if not name.endswith((".cpp", ".h", ".hpp")):
                continue
            path = os.path.join(dirpath, name)
            with open(path, encoding="utf-8", errors="replace") as fh:
                for lineno, line in enumerate(fh, 1):
                    found = [m.group(1) for m in MARK_RE.finditer(line)]
                    found += [m.group(1) for m in CALL_RE.finditer(line)]
                    for ident in found:
                        ids.setdefault(ident, []).append(
                            "%s:%d" % (os.path.relpath(path, ROOT), lineno))
    return ids


def main():
    reg = registry_ids()
    if reg is None:
        return 2
    src = source_ids()

    only_reg = sorted(reg - set(src))
    only_src = sorted(set(src) - reg)

    if "--list" in sys.argv:
        print("registry:", ", ".join(sorted(reg)) or "(empty)")
        print("source  :", ", ".join(sorted(src)) or "(empty)")
        return 0

    if not only_reg and not only_src:
        print("OK: %d 个 known-defect id 两侧一致 — %s"
              % (len(reg), ", ".join(sorted(reg))))
        return 0

    if only_reg:
        print("FAIL: 登记表有、源码无标记（缺陷已修但未移除登记行？）:")
        for i in only_reg:
            print("  - %s" % i)
    if only_src:
        print("FAIL: 源码有标记、登记表缺行（缺陷无人跟踪）:")
        for i in only_src:
            print("  - %s  (%s)" % (i, ", ".join(src[i])))
    return 1


if __name__ == "__main__":
    sys.exit(main())
