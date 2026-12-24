#!/usr/bin/env python3
"""
audit_layouts.py - every struct in the engine whose size on this target differs from the original 32-bit size.

The decompiled headers record the original size (`struct Foo // sizeof=0x1C`). Much of the engine depends on those
sizes: literal allocation sizes, strides such as `760 * entnum`, fields reached by byte offset. This walks every
engine translation unit (declarations only) and lists the annotated records that no longer have that size.

  python3 -I tools/android/audit_layouts.py --flags-file flags.txt --jobs 2 --json out.json
"""
import argparse
import json
import multiprocessing
import os
import re
import shlex
import sys

import clang.cindex as ci

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SIZEOF_RE = re.compile(r"sizeof=0x([0-9A-Fa-f]+)")
RECORDS = None
_lines = {}


def source_line(path, line):
    if path not in _lines:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            _lines[path] = f.read().split("\n")
    lines = _lines[path]
    return lines[line - 1] if 0 < line <= len(lines) else ""


def scan(job):
    unit, flags = job
    try:
        tu = ci.Index.create().parse(os.path.join(REPO, unit), args=flags,
                                     options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES)
    except ci.TranslationUnitLoadError:
        return []
    found = []
    stack = [tu.cursor]
    while stack:
        cur = stack.pop()
        for c in cur.get_children():
            try:
                kind = c.kind
            except ValueError:
                continue
            if kind == ci.CursorKind.NAMESPACE or kind == ci.CursorKind.LINKAGE_SPEC:
                stack.append(c)
                continue
            if kind not in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL, ci.CursorKind.CLASS_DECL):
                continue
            if not c.is_definition() or c.location.file is None:
                continue
            path = c.location.file.name
            if not path.startswith(REPO):
                continue
            stack.append(c)
            text = source_line(path, c.location.line) + " " + source_line(path, c.location.line + 1)
            m = SIZEOF_RE.search(text)
            size = c.type.get_size()
            if m and size > 0 and c.spelling:
                found.append((os.path.relpath(path, REPO), c.location.line, c.spelling, size, int(m.group(1), 16)))
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--flags-file", required=True)
    ap.add_argument("--resource-dir", default="/usr/lib/llvm-18/lib/clang/18")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--json", default="layout-audit.json")
    args = ap.parse_args()
    flags = shlex.split(open(args.flags_file).read())
    flags = [f for f in flags if f not in ("-fsyntax-only", "-w", "-ferror-limit=0")]
    flags += ["-resource-dir=" + args.resource_dir, "-ferror-limit=0", "-w"]
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from engine_probe import read_units
    units = [u for u in read_units() if u.endswith(".cpp") and not u.startswith(("src/libs/", "src/jpeg", "src/zlib",
                                                                                "src/groupvoice", "src/tracy"))]
    sizes = {}

    def mismatches():
        return sorted((k[0], k[1], k[2], v[0], v[1]) for k, v in sizes.items() if v[0] != v[1])

    with multiprocessing.Pool(args.jobs) as pool:
        for i, part in enumerate(pool.imap_unordered(scan, [(u, flags) for u in units])):
            # A unit with compile errors can drop members, so the largest size seen for a record is the real one.
            for path, line, name, size, want in part:
                key = (path, line, name)
                if key not in sizes or size > sizes[key][0]:
                    sizes[key] = (size, want)
            if i % 100 == 99:
                print("%d/%d, %d records, %d differ so far" % (i + 1, len(units), len(sizes), len(mismatches())), flush=True)
    json.dump(mismatches(), open(args.json, "w"), indent=1)
    print("annotated records: %d, size differs: %d" % (len(sizes), len(mismatches())))


if __name__ == "__main__":
    sys.exit(main())
