#!/usr/bin/env python3
"""
ptr32_convert.py - find the structs that are serialised in fastfiles and convert their pointer members to Ptr32<T>.

Why: fastfiles store asset structs in their 32-bit x86 layout. On ARM64 a `T *` member is 8 bytes, so the struct
no longer matches the file. Replacing the member type with Ptr32<T> (a fixed 4-byte offset into a 4 GiB window,
see src/universal/ptr32.h) restores the original layout without touching any code that reads the member.

How it picks structs: starts from the asset roots (union XAssetHeader, XAsset, XAssetList, ScriptStringList) and
follows every member that is a struct, an array of structs, or a pointer to a struct. Only structs defined under
src/ (not libs/, not system headers) are touched. Pointers to Direct3D COM objects are runtime-only slots that the
loader fills with driver objects, which cannot live in the 4 GiB window; they become Handle32<T> (a 32-bit index
into a table of real pointers) instead.

  python3 tools/android/ptr32_convert.py --flags-file flags.txt            # report only
  python3 tools/android/ptr32_convert.py --flags-file flags.txt --apply    # rewrite the headers in place
  python3 tools/android/ptr32_convert.py --flags-file flags.txt --tu src/android_runtime_roots.cpp \
      --roots client_t,server_t,clientActive_t,centity_s,playerState_s,weaponInfo_s

Needs: pip install libclang
"""
import argparse
import collections
import json
import multiprocessing
import os
import re
import shlex
import sys

import clang.cindex as ci

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
ROOT_NAMES = ["XAssetHeader", "XAsset", "XAssetList", "ScriptStringList"]
PTR32_INCLUDE = "#include <universal/ptr32.h>"
SKIP_PATH_PARTS = ("/libs/", "/tracy/", "/steam/", "/nvapi/", "/binklib/", "/speex/", "/jpeg", "/zlib")


def is_engine_file(path):
    if not path:
        return False
    p = os.path.abspath(path)
    if not p.startswith(os.path.join(REPO, "src") + os.sep) and not p.startswith(os.path.join(REPO, "tl") + os.sep):
        return False
    return not any(part in p for part in SKIP_PATH_PARTS)


def strip(t):
    """Remove typedef sugar / qualifiers: canonical type."""
    return t.get_canonical()


def base_record(t):
    """Follow arrays and pointers down to a record declaration, or None."""
    t = strip(t)
    while True:
        if t.kind == ci.TypeKind.POINTER:
            t = strip(t.get_pointee())
        elif t.kind in (ci.TypeKind.CONSTANTARRAY, ci.TypeKind.INCOMPLETEARRAY):
            t = strip(t.element_type)
        elif t.kind == ci.TypeKind.RECORD and t.get_declaration().spelling in ("Ptr32", "Handle32") \
                and t.get_num_template_arguments() == 1:
            # Already converted by an earlier run: look through bo1::Ptr32<T> / Handle32<T> so the closure still
            # reaches T. This keeps the tool idempotent (re-running it only converts what is still a raw pointer).
            t = strip(t.get_template_argument_type(0))
        else:
            break
    if t.kind == ci.TypeKind.RECORD:
        return t.get_declaration()
    return None


def pointer_depth_kind(t):
    t = strip(t)
    while t.kind in (ci.TypeKind.CONSTANTARRAY, ci.TypeKind.INCOMPLETEARRAY):
        t = strip(t.element_type)
    return t


def pointee_chain_end(t):
    """For a pointer type return the innermost non-pointer pointee (after arrays)."""
    t = strip(t)
    while True:
        if t.kind == ci.TypeKind.POINTER:
            t = strip(t.get_pointee())
        elif t.kind in (ci.TypeKind.CONSTANTARRAY, ci.TypeKind.INCOMPLETEARRAY):
            t = strip(t.element_type)
        else:
            return t


def is_d3d_type(t):
    end = pointee_chain_end(t)
    name = end.get_declaration().spelling if end.kind == ci.TypeKind.RECORD else end.spelling
    return bool(re.match(r"^(const )?(struct )?(IDirect3D|IDirectSound|IXAudio|IDirectInput|ID3D)", name or ""))


def write_type(t, handle):
    """Spelling of `T *` / `T **` as Ptr32<...>/Handle32<...>. None for function pointers."""
    wrapper = "Handle32" if handle else "Ptr32"
    if t.kind == ci.TypeKind.POINTER:
        pointee = t.get_pointee()
        pk = strip(pointee).kind
        if pk in (ci.TypeKind.FUNCTIONPROTO, ci.TypeKind.FUNCTIONNOPROTO):
            return None
        if pk == ci.TypeKind.POINTER:
            inner = write_type(strip(pointee) if False else pointee, handle)
            if inner is None:
                return None
            return "%s<%s>" % (wrapper, inner)
        return "%s<%s>" % (wrapper, pointee.spelling)
    return None


def array_dims(t):
    dims = []
    t = strip(t) if t.kind == ci.TypeKind.TYPEDEF else t
    while t.kind == ci.TypeKind.CONSTANTARRAY:
        dims.append(t.element_count)
        t = t.element_type
    return dims, t


def collect_unit(job):
    """Pointer members to rewrite, as seen by one translation unit."""
    unit, flags, roots = job
    index = ci.Index.create()
    tu = index.parse(os.path.join(REPO, unit), args=flags, options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES)

    # Index every record definition by canonical USR.
    records = {}

    def collect(cur):
        for c in cur.get_children():
            if c.kind in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL, ci.CursorKind.CLASS_DECL):
                if c.is_definition():
                    records[c.get_usr() or c.spelling] = c
            if c.kind in (ci.CursorKind.NAMESPACE,):
                collect(c)

    # Walk top-level only; nested records are reached through fields.
    for c in tu.cursor.get_children():
        if c.kind in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL, ci.CursorKind.CLASS_DECL) and c.is_definition():
            records[c.get_usr() or c.spelling] = c
        elif c.kind == ci.CursorKind.TYPEDEF_DECL:
            pass

    by_name = {}
    for usr, c in records.items():
        if c.spelling:
            by_name.setdefault(c.spelling, c)

    missing_roots = [n for n in roots if n not in by_name]

    # Closure over members.
    in_set = collections.OrderedDict()
    work = [by_name[n] for n in roots if n in by_name]
    while work:
        r = work.pop()
        key = r.get_usr() or r.spelling
        if key in in_set:
            continue
        in_set[key] = r
        for f in iter_fields(r):
            rec = base_record(f.type)
            if rec is not None and rec.is_definition() is False:
                rec = rec.get_definition()
            if rec is not None and rec.get_definition() is not None:
                rec = rec.get_definition()
                loc = rec.location.file.name if rec.location.file else ""
                if is_engine_file(loc):
                    work.append(rec)

    edits = []  # (path, start, end, newtext)
    skipped = []
    converted = []
    d3d = []
    for key, r in in_set.items():
        loc = r.location.file.name if r.location.file else ""
        if not is_engine_file(loc):
            continue
        for f in iter_fields(r):
            t = f.type
            dims, elem = array_dims(t) if t.kind in (ci.TypeKind.CONSTANTARRAY, ci.TypeKind.TYPEDEF) else ([], t)
            ct = strip(elem)
            if ct.kind != ci.TypeKind.POINTER:
                continue
            if f.is_bitfield():
                continue
            floc = f.location.file.name if f.location.file else ""
            if not is_engine_file(floc):
                continue
            handle = is_d3d_type(ct)
            spelled = write_type(elem if elem.kind == ci.TypeKind.POINTER else ct, handle)
            if spelled is None:
                skipped.append({"record": r.spelling, "field": f.spelling, "why": "function pointer", "file": rel(floc), "line": f.location.line})
                continue
            ext = f.extent
            src = open(ext.start.file.name, "rb").read()
            text = src[ext.start.offset:ext.end.offset].decode("utf-8", "replace")
            if "," in text.replace("<", "").split("[")[0] and text.count(",") and "(" not in text:
                skipped.append({"record": r.spelling, "field": f.spelling, "why": "multiple declarators", "file": rel(floc), "line": f.location.line})
                continue
            # Error recovery turns an unknown type into int: never write that back.
            if "<int>" in spelled and not re.search(r"\b(int|__int32|_DWORD|DWORD|LONG|BOOL|_BOOL4|__int64|unsigned|signed)\b", text):
                skipped.append({"record": r.spelling, "field": f.spelling, "why": "unresolved type", "file": rel(floc), "line": f.location.line})
                continue
            new = "%s %s%s" % (spelled, f.spelling, "".join("[%d]" % d for d in dims))
            edits.append((ext.start.file.name, ext.start.offset, ext.end.offset, new))
            (d3d if handle else converted).append({"record": r.spelling, "field": f.spelling, "old": text, "new": new,
                                                    "file": rel(floc), "line": f.location.line})

    structs = sorted(set(c.spelling for c in in_set.values() if is_engine_file(c.location.file.name if c.location.file else "")))
    names = set(c.spelling for c in in_set.values() if is_engine_file(c.location.file.name if c.location.file else ""))
    missing = [n for n in roots if n not in by_name]
    return {"edits": edits, "converted": converted, "d3d": d3d, "skipped": skipped, "structs": names, "missing": missing}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--resource-dir", default="/usr/lib/llvm-18/lib/clang/18",
                    help="clang resource dir (clang -print-resource-dir) matching the flags")
    ap.add_argument("--flags-file", required=True, help="file with the clang flags to use (one line)")
    ap.add_argument("--tu", default="src/database/db_load.cpp", help="translation unit that sees the asset headers")
    ap.add_argument("--all-units", action="store_true", help="collect from every engine .cpp, not just --tu")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--roots", default=",".join(ROOT_NAMES), help="comma-separated struct names to start from")
    ap.add_argument("--report", default="ptr32-report.json")
    ap.add_argument("--libclang", default="")
    args = ap.parse_args()

    if args.libclang:
        ci.Config.set_library_file(args.libclang)

    flags = shlex.split(open(args.flags_file).read())
    flags = [f for f in flags if f not in ("-fsyntax-only", "-w", "-ferror-limit=0")]
    flags += ["-resource-dir=" + args.resource_dir, "-ferror-limit=0", "-w"]
    roots = [n for n in args.roots.split(",") if n]
    if args.all_units:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from engine_probe import read_units
        units = [u for u in read_units() if u.endswith(".cpp") and not u.startswith(
            ("src/libs/", "src/jpeg", "src/zlib", "src/groupvoice", "src/tracy"))]
        with multiprocessing.Pool(args.jobs) as pool:
            parts = list(pool.imap_unordered(collect_unit, [(u, flags, roots) for u in units]))
    else:
        parts = [collect_unit((args.tu, flags, roots))]

    # Merge: the same declaration is seen by many units; take the spelling most of them agree on.
    votes = collections.defaultdict(collections.Counter)
    for part in parts:
        for path, a, b, new in part["edits"]:
            votes[(os.path.abspath(path), a, b)][new] += 1
    edits = collections.defaultdict(list)
    for (path, a, b), counter in votes.items():
        edits[path].append((a, b, counter.most_common(1)[0][0]))

    def unique(key):
        return list({(x["record"], x["field"], x["file"], x["line"]): x for p in parts for x in p[key]}.values())

    converted, d3d, skipped = unique("converted"), unique("d3d"), unique("skipped")
    structs = sorted(set().union(*(p["structs"] for p in parts)))
    never_seen = sorted(set(roots).intersection(*(set(p["missing"]) for p in parts)))
    if never_seen:
        print("warning: root types not visible anywhere: %s" % never_seen)

    rep = {
        "structs_in_closure": len(structs),
        "pointer_fields_converted": len(converted),
        "d3d_handle_fields": len(d3d),
        "skipped": skipped,
        "files": sorted(set(rel(p) for p in edits)),
        "structs": structs,
        "converted": converted,
        "d3d": d3d,
    }
    with open(args.report, "w") as fh:
        json.dump(rep, fh, indent=1)
    print("structs reachable from fastfile roots (engine-defined): %d" % len(structs))
    print("pointer members -> Ptr32: %d   Direct3D members -> Handle32: %d   skipped: %d" % (len(converted), len(d3d), len(skipped)))
    print("headers affected: %d" % len(edits))

    if args.apply:
        for path, lst in edits.items():
            src = open(path, "rb").read()
            lst = sorted(lst, reverse=True)
            for a, b, n in lst:
                src = src[:a] + n.encode() + src[b:]
            text = src.decode("utf-8", "replace")
            if PTR32_INCLUDE not in text:
                if "#pragma once" in text:
                    text = text.replace("#pragma once", "#pragma once\n" + PTR32_INCLUDE, 1)
                else:
                    text = PTR32_INCLUDE + "\n" + text
            open(path, "wb").write(text.encode("utf-8"))
        print("rewrote %d files" % len(edits))
    return 0


def iter_fields(rec):
    for c in rec.get_children():
        if c.kind == ci.CursorKind.FIELD_DECL:
            yield c
        elif c.kind in (ci.CursorKind.STRUCT_DECL, ci.CursorKind.UNION_DECL) and (not c.spelling or c.is_anonymous() or c.spelling.startswith("(")):
            # anonymous nested record: its fields belong to the parent layout
            for f in iter_fields(c):
                yield f


def rel(p):
    return os.path.relpath(p, REPO)


if __name__ == "__main__":
    sys.exit(main())
