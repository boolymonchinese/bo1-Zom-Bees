#!/usr/bin/env python3
"""
find_slot_casts.py - find casts that silently read or write 8 bytes where the data has a 4-byte pointer slot.

After the Ptr32/Handle32 conversion the compiler catches type mismatches, but not C-style or reinterpret casts:
`(IDirect3DPixelShader9 **)&material->prog` still compiles and then writes a 64-bit pointer into a 4-byte slot.
This walks the AST of every engine translation unit and reports casts to `T **` whose operand is
  slot  - the address of a Ptr32/Handle32, or of a struct/union that starts with one;
  raw   - a char or integer pointer (pointer fields reached by byte or word offsets);
  int   - a plain integer holding an address (`*(T **)(v23 + 4)`, common in the decompiled code);
  signext - a signed 32-bit integer cast to any pointer (column = start of the operand).

  python3 tools/android/find_slot_casts.py --flags-file flags.txt --jobs 2 --json out.json
Needs: pip install libclang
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
THIRD_PARTY = ("src/libs/", "src/jpeg", "src/zlib", "src/groupvoice", "src/tracy", "src/minilzo")


def engine_units():
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from engine_probe import read_units
    return [u for u in read_units() if u.endswith(".cpp") and not u.startswith(THIRD_PARTY)]


def is_slot(t, depth=0):
    t = t.get_canonical()
    while t.kind == ci.TypeKind.CONSTANTARRAY:
        t = t.element_type.get_canonical()
    if t.kind != ci.TypeKind.RECORD or depth > 4:
        return False
    decl = t.get_declaration()
    if decl.spelling in ("Ptr32", "Handle32"):
        return True
    fields = list(t.get_fields())
    if not fields:
        return False
    if decl.kind == ci.CursorKind.UNION_DECL:
        return any(is_slot(f.type, depth + 1) for f in fields)  # every union member starts at the address
    return is_slot(fields[0].type, depth + 1)  # first member only: that is where the cast address points


def classify(cast):
    dst = cast.type.get_canonical()
    if dst.kind != ci.TypeKind.POINTER:
        return None
    inner = dst.get_pointee().get_canonical()
    if inner.kind != ci.TypeKind.POINTER:
        return None
    operands = [c for c in cast.get_children() if c.kind.is_expression()]
    if not operands:
        return None
    src = operands[-1].type.get_canonical()
    if src.kind == ci.TypeKind.CONSTANTARRAY:
        element = src.element_type
    elif src.kind == ci.TypeKind.POINTER:
        element = src.get_pointee()
    elif src.kind in (ci.TypeKind.INT, ci.TypeKind.UINT, ci.TypeKind.LONG, ci.TypeKind.ULONG,
                      ci.TypeKind.LONGLONG, ci.TypeKind.ULONGLONG):
        # `(T **)0` / NULL are harmless.
        tokens = [tok.spelling for tok in operands[-1].get_tokens()]
        return None if tokens in (["0"], ["NULL"], ["0LL"], ["0i64"]) else "int"
    else:
        return None
    if is_slot(element):
        return "slot"
    if element.get_canonical().kind in (ci.TypeKind.CHAR_S, ci.TypeKind.CHAR_U, ci.TypeKind.UCHAR, ci.TypeKind.SCHAR,
                                        ci.TypeKind.INT, ci.TypeKind.UINT, ci.TypeKind.LONG, ci.TypeKind.ULONG):
        return "raw"
    return None


def signed_to_pointer(cast):
    """`(T *)someInt`: sign-extends on 64-bit, so an address above 2 GiB comes back as 0xFFFFFFFF8xxxxxxx."""
    if cast.type.get_canonical().kind != ci.TypeKind.POINTER:
        return None
    operands = [c for c in cast.get_children() if c.kind.is_expression()]
    if not operands:
        return None
    src = operands[-1].type.get_canonical()
    if src.kind == ci.TypeKind.ENUM:
        return None
    if src.kind not in (ci.TypeKind.INT, ci.TypeKind.LONG, ci.TypeKind.SHORT, ci.TypeKind.SCHAR, ci.TypeKind.CHAR_S):
        return None
    tokens = [tok.spelling for tok in operands[-1].get_tokens()]
    if len(tokens) == 1 and tokens[0][:1].isdigit():  # a literal
        return None
    if tokens in (["NULL"], ["-", "1"], ["(", "-", "1", ")"]):  # sentinels keep their sign
        return None
    return operands[-1].extent.start


def scan(job):
    unit, flags = job
    path = os.path.join(REPO, unit)
    try:
        tu = ci.Index.create().parse(path, args=flags)
    except ci.TranslationUnitLoadError:
        return unit, None
    found = []
    stack = [tu.cursor]
    while stack:
        cur = stack.pop()
        for c in cur.get_children():
            loc = c.location.file
            if loc is not None and not loc.name.startswith(os.path.join(REPO, "src")) \
                    and not loc.name.startswith(os.path.join(REPO, "DemonWare")):
                continue
            stack.append(c)
            # libclang can be newer than its Python bindings: unknown cursor or type kinds raise ValueError.
            try:
                is_cast = c.kind in (ci.CursorKind.CSTYLE_CAST_EXPR, ci.CursorKind.CXX_REINTERPRET_CAST_EXPR)
                kind = classify(c) if is_cast else None
            except ValueError:
                kind = None
            if kind:
                found.append((kind, os.path.relpath(loc.name, REPO), c.location.line, c.location.column))
            try:
                start = signed_to_pointer(c) if is_cast else None
            except ValueError:
                start = None
            if start is not None and start.file is not None and start.file.name == loc.name:
                found.append(("signext", os.path.relpath(loc.name, REPO), start.line, start.column))
    return unit, found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--flags-file", required=True)
    ap.add_argument("--resource-dir", default="/usr/lib/llvm-18/lib/clang/18")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--json", default="slot-casts.json")
    ap.add_argument("units", nargs="*", help="translation units (default: every engine .cpp)")
    args = ap.parse_args()
    flags = shlex.split(open(args.flags_file).read())
    flags = [f for f in flags if f not in ("-fsyntax-only", "-w", "-ferror-limit=0")]
    flags += ["-resource-dir=" + args.resource_dir, "-ferror-limit=0", "-w"]
    units = args.units or engine_units()
    hits, failed, done = set(), [], set()
    if os.path.exists(args.json):  # a previous run was interrupted: carry on from it
        with open(args.json) as f:
            previous = json.load(f)
        done = set(previous.get("done", []))
        if done:
            hits = {tuple(h) for h in previous["casts"]}
            failed = previous["failed"]
    total = len(units)
    units = [u for u in units if u not in done]
    with multiprocessing.Pool(args.jobs) as pool:
        for i, (unit, found) in enumerate(pool.imap_unordered(scan, [(u, flags) for u in units])):
            if found is None:
                failed.append(unit)
            else:
                hits.update(found)
            done.add(unit)
            if i % 10 == 9:
                print("%d/%d" % (len(done), total), flush=True)
                with open(args.json, "w") as f:
                    json.dump({"done": sorted(done), "failed": failed, "casts": sorted(hits)}, f, indent=1)
    out = {"done": sorted(done), "units": total, "failed": failed, "casts": sorted(hits)}
    json.dump(out, open(args.json, "w"), indent=1)
    for kind in ("slot", "raw", "int", "signext"):
        print("%s casts: %d" % (kind, sum(1 for h in hits if h[0] == kind)))


if __name__ == "__main__":
    sys.exit(main())
