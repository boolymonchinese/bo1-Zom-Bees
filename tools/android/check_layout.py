#!/usr/bin/env python3
"""Compare the in-memory size of every fastfile-reachable struct with the original 32-bit size.

The decompiled headers carry the original 32-bit x86 size in a comment on the declaration line
(`struct Foo // sizeof=0x1C`). Fastfiles store these structs byte for byte, so on ARM64 each of them must still be
exactly that size once the pointers have been turned into Ptr32/Handle32. This tool parses the asset translation unit
with libclang, takes the struct list written by ptr32_convert.py (--report) and reports every struct whose compiled
size differs from its annotation.

Usage: python3 -I tools/android/check_layout.py --flags-file FLAGS --structs ptr32-report.json [--json out.json]
Exit status is non-zero when a struct that is reachable from the fastfile roots does not match.
"""
import argparse, json, os, re, shlex, sys
import clang.cindex as ci

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SIZEOF_RE = re.compile(r"sizeof=0x([0-9A-Fa-f]+)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--resource-dir", default="/usr/lib/llvm-18/lib/clang/18",
                    help="clang resource dir (clang -print-resource-dir) matching the flags")
    ap.add_argument("--flags-file", required=True)
    ap.add_argument("--structs", required=True, help="JSON report from ptr32_convert.py (key 'structs')")
    ap.add_argument("--tu", default="src/database/db_load.cpp")
    ap.add_argument("--json", default="")
    args = ap.parse_args()

    names = set(json.load(open(args.structs))["structs"])
    flags = shlex.split(open(args.flags_file).read())
    flags = [f for f in flags if f not in ("-fsyntax-only", "-w", "-ferror-limit=0")]
    flags += ["-resource-dir=" + args.resource_dir, "-ferror-limit=0", "-w"]
    tu = ci.Index.create().parse(os.path.join(REPO, args.tu), args=flags,
                                 options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES)

    line_cache = {}

    def source_line(path, line):
        if path not in line_cache:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                line_cache[path] = f.read().split("\n")
        lines = line_cache[path]
        return lines[line - 1] if 0 < line <= len(lines) else ""

    ok, bad, unannotated = [], [], []
    seen = set()
    for c in tu.cursor.get_children():
        if c.kind not in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL, ci.CursorKind.CLASS_DECL):
            continue
        if not c.is_definition() or c.spelling not in names or c.spelling in seen:
            continue
        seen.add(c.spelling)
        path = c.location.file.name
        size = c.type.get_size()
        # The annotation is on the declaration line or the line after an opening brace.
        text = source_line(path, c.location.line) + " " + source_line(path, c.location.line + 1)
        m = SIZEOF_RE.search(text)
        rel = os.path.relpath(path, REPO)
        if not m:
            unannotated.append({"struct": c.spelling, "size": size, "file": rel, "line": c.location.line})
            continue
        want = int(m.group(1), 16)
        entry = {"struct": c.spelling, "size": size, "expected": want, "file": rel, "line": c.location.line}
        (ok if size == want else bad).append(entry)

    missing = sorted(names - seen)
    print("fastfile-reachable structs: %d" % len(names))
    print("  size matches 32-bit annotation : %d" % len(ok))
    print("  size MISMATCH                  : %d" % len(bad))
    print("  no sizeof annotation in header : %d" % len(unannotated))
    print("  not found in this TU           : %d" % len(missing))
    for b in sorted(bad, key=lambda e: e["struct"]):
        print("  MISMATCH %-34s compiled=%-5d expected=%-5d %s:%d" % (b["struct"], b["size"], b["expected"], b["file"], b["line"]))
    if args.json:
        json.dump({"ok": ok, "mismatch": bad, "unannotated": unannotated, "missing": missing}, open(args.json, "w"), indent=1)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
