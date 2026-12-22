#!/usr/bin/env python3
"""
relax_layout_asserts.py - keep 32-bit size asserts for 32-bit builds, skip them on 64-bit for runtime-only structs.

The decompiled headers contain `static_assert(sizeof(X) == N)` with N taken from the original 32-bit binary. For structs
that are stored in fastfiles those asserts are exactly what we want on ARM64 too (Ptr32 makes them hold; see
ptr32_convert.py), so they stay. For purely runtime structs (physics, job queue, ...) the size legitimately differs
with 64-bit pointers. This tool wraps those asserts in
    #if !defined(__SIZEOF_POINTER__) || __SIZEOF_POINTER__ == 4
so the original 32-bit build still checks them.

Input: probe JSON from engine_probe.py (it records every failing static_assert location).
Safety: refuses to touch an assert whose struct is in the fastfile closure (ptr32 report), and prints those instead.
"""
import argparse, json, os, re, sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
GUARD = "#if !defined(__SIZEOF_POINTER__) || __SIZEOF_POINTER__ == 4 // runtime-only struct: 32-bit size check\n"


def statement_bounds(lines, i):
    """From line i (0-based) of 'static_assert(' return the index of the line holding the closing ');'."""
    depth = 0
    started = False
    for j in range(i, min(i + 12, len(lines))):
        for ch in lines[j]:
            if ch == "(":
                depth += 1
                started = True
            elif ch == ")":
                depth -= 1
        if started and depth == 0:
            return j
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--probe", required=True, nargs="+")
    ap.add_argument("--ptr32-report", required=True)
    ap.add_argument("--apply", action="store_true")
    args = ap.parse_args()

    asset_structs = set(json.load(open(args.ptr32_report))["structs"])
    locs = set()
    for pj in args.probe:
        for r in json.load(open(pj))["results"]:
            locs.update(r.get("asserts", []))
    by_file = {}
    for l in locs:
        f, n = l.rsplit(":", 1)
        by_file.setdefault(f, set()).add(int(n))

    keep, wrapped = [], 0
    for f, nums in sorted(by_file.items()):
        path = os.path.join(REPO, f)
        if not os.path.isfile(path) or "/libs/" in f:
            continue
        lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
        changed = False
        for n in sorted(nums, reverse=True):
            i = n - 1
            if i >= len(lines) or "static_assert" not in lines[i]:
                continue
            if lines[i - 1].startswith("#if !defined(__SIZEOF_POINTER__)"):
                continue
            j = statement_bounds(lines, i)
            if j is None:
                continue
            text = "\n".join(lines[i:j + 1])
            m = re.search(r"sizeof\(\s*([A-Za-z_][\w:]*)", text)
            name = m.group(1).split("::")[-1] if m else ""
            if name in asset_structs:
                keep.append((f, n, name))
                continue
            lines[i:j + 1] = [GUARD.rstrip("\n")] + lines[i:j + 1] + ["#endif"]
            wrapped += 1
            changed = True
        if changed and args.apply:
            open(path, "w", encoding="utf-8").write("\n".join(lines))
    print("asserts wrapped: %d" % wrapped)
    for f, n, name in keep:
        print("KEPT (fastfile struct still mismatches!): %s:%d %s" % (f, n, name))
    return 0


if __name__ == "__main__":
    sys.exit(main())
