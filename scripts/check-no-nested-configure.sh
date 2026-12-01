#!/bin/bash
# scripts/check-no-nested-configure.sh — repo hygiene check
# Detects nested CMake configure artifacts that clobber the outer
# CTestTestfile, causing ctest from the project root to report
# "No tests were found!!!" even though tests are registered.
#
# Per finalization/tasks.md T0.1 + finalization/design.md D1.1.
# Triggered by ctest housekeeping_no_nested_configure (tests/CMakeLists.txt).
#
# ⚠ 2026-12-02：CMakePresets 的 `base` 预设 binaryDir = `build/${presetName}` ⇒
#   `build/tests` 是 **tests 预设自己的构建目录**，不是嵌套 configure。旧版把它写死在
#   黑名单里 ⇒ CI（`cmake --preset tests`）每次都被这条守卫判红。
#   现在的判据：扫 `build/*/CMakeCache.txt`，**排除** CMakePresets 里声明的 binaryDir，
#   其余一律报错（覆盖面比旧版更广：任意 `build/<foo>` 都能抓到）。
#
# Exit code: 0 if clean, 1+ if any nested CMake cache detected.

set -e
errors=0

# 预设声明的构建目录（相对仓库根）。读不到 CMakePresets.json / 无 python3 时为空集
# ⇒ 退回「全部 build/* 都算嵌套」的严格模式（宁可误报也不漏报）。
preset_dirs=""
if [ -f CMakePresets.json ] && command -v python3 >/dev/null 2>&1; then
    preset_dirs=$(python3 - <<'PY'
import json
try:
    with open("CMakePresets.json", encoding="utf-8") as f:
        data = json.load(f)
except Exception:
    raise SystemExit(0)
# `base` 预设 binaryDir = ${sourceDir}/build/${presetName}，子预设继承 ⇒
# 每个预设名对应一个 `build/<name>` 构建目录。
names = [p.get("name") for p in data.get("configurePresets", []) if p.get("name")]
print(" ".join(f"build/{n}" for n in names))
PY
)
fi

is_preset_dir() {
    local candidate="$1"
    for p in $preset_dirs; do
        [ "$p" = "$candidate" ] && return 0
    done
    return 1
}

shopt -s nullglob
for cache in build/*/CMakeCache.txt; do
    dir="${cache%/CMakeCache.txt}"
    if is_preset_dir "$dir"; then
        continue
    fi
    echo "ERROR: nested cmake configure detected: $cache"
    echo "  → 'cmake -B <subdir>' from inside build/ clobbers the outer CTestTestfile."
    echo "  → Fix: rm -rf '$dir' (CI/CD builds should always start from clean)."
    errors=$((errors+1))
done

exit $errors
