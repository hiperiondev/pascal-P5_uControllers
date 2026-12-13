"""Checks that a set of object files defines every function declared in hal_mcu.h.

Usage: python3 check_api.py hal_mcu.h file.o [file.o ...]

Static inline helpers of the header need no porting and are skipped. The script prints the missing names
and exits with status 1 if there are any.
"""

import re
import subprocess
import sys


def declared_functions(header_path):
    text = open(header_path, encoding="utf-8").read()
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    names = set(re.findall(r"^\s*(?:HAL_NORETURN\s+)?(?:[A-Za-z_][\w\s\*]*?)\b(hal_\w+)\s*\([^;{]*?\)\s*;", text, re.M | re.S))
    inline = set(re.findall(r"static inline[^\n]*?\b(hal_\w+)\s*\(", text))
    return names - inline


def defined_functions(objects):
    out = subprocess.run(["nm", "--defined-only"] + objects, check=True, capture_output=True, text=True).stdout
    names = set()
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in ("T", "t", "W") and parts[2].startswith("hal_"):
            names.add(parts[2])
    return names


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    need = declared_functions(sys.argv[1])
    have = defined_functions(sys.argv[2:])
    missing = sorted(need - have)
    if missing:
        print("missing definitions:", ", ".join(missing))
        return 1
    print("api coverage: %d functions defined" % len(need))
    return 0


if __name__ == "__main__":
    sys.exit(main())
