#!/usr/bin/env python3
"""ctest biorand_lint (plan §3.6): the generator's decision code - pc/biorand/core, cvx and routing - uses nothing that
could differ between platforms, builds or runs: no float or double, no <random> or rand(), no unordered containers or
std::hash (their order is the library's), no clock or time() (timings come from capi.cpp through GenHooks, outside these
folders). Comments and string literals are not code: they may say "float". Usage: test_biorand_lint.py PC_BIORAND_DIR"""
import os
import re
import sys

BANNED = [
    (r"\bfloat\b", "float"), (r"\bdouble\b", "double"), (r"<random>", "<random>"), (r"\brand\s*\(", "rand()"),
    (r"\bsrand\b", "srand"), (r"\bunordered_\w+", "unordered containers"), (r"std::hash\b", "std::hash"),
    (r"\bclock\b|\bclock_gettime\b|<chrono>|\bchrono::", "a clock"), (r"(?<![\w.:>])time\s*\(", "time()"),
    (r"<ctime>|<time\.h>", "time headers"),
]


def code_only(text):
    """the text with comments and string/char literals blanked (newlines kept, so line numbers stay)"""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("\n" * text.count("\n", i, j))
            i = j
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(" ")
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def main():
    root = sys.argv[1]
    bad = 0
    files = 0
    for sub in ("core", "cvx", "routing"):
        for dirpath, _, names in os.walk(os.path.join(root, sub)):
            if os.sep + "tests" in dirpath[len(root):]:
                continue   # (tests may time themselves)
            for name in sorted(names):
                if not name.endswith((".c", ".cpp", ".h")):
                    continue
                path = os.path.join(dirpath, name)
                files += 1
                code = code_only(open(path, encoding="utf-8").read())
                for no, line in enumerate(code.split("\n"), 1):
                    for pat, what in BANNED:
                        if re.search(pat, line):
                            print(f"FAIL {os.path.relpath(path, root)}:{no}: {what}: {line.strip()}")
                            bad += 1
    if files < 10:
        print(f"FAIL only {files} files found under {root}")
        return 1
    print(f"{'FAIL' if bad else 'ok'}: {files} files, {bad} banned uses")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
