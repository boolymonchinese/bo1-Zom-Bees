#!/usr/bin/env python3
"""
engine_probe.py - measure how far the real BO1 engine sources are from compiling for ARM64.

Reads the translation-unit list from cmake_files.cmake (the same list the Windows build uses),
runs `clang -fsyntax-only` on every .c/.cpp for an AArch64 target with the engine's own
defines and include directories, and groups the FIRST error of each file by cause.

It does not link anything and it does not claim the engine builds. It answers one question:
"what stops each file from compiling on ARM64, and how many files are stopped by the same thing?"
Re-run it after each porting step to see the numbers move.

  python3 tools/android/engine_probe.py --clang <clang++> --target aarch64-linux-android29 \
      [--sysroot <ndk sysroot>] [--jobs 8] [--out probe-report]

Outputs <out>.json (per-file results) and <out>.md (summary).
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import shlex
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DIRS = {"SRC_DIR": "src", "TL_DIR": "tl", "DW_DIR": "DemonWare"}

INCLUDES = [
    "",
    "src",
    "src/libs",
    "src/libs/libtomcrypt-1.17/src/headers",
    "src/libs/libtommath-1.0",
    "src/libs/libvpx-1.5.0/include",
]
DEFINES = ["WIN32", "_CONSOLE", "BO1_MP", "_CRT_SECURE_NO_WARNINGS", "NDEBUG"]
# Every .c file in the build is a third-party library (zlib, jpeg, libtom*, speex). They have their own POSIX code
# paths, which the Android build uses: no Windows defines.
C_DEFINES = ["NDEBUG"]

# Ordered: first match wins.
CATEGORIES = [
    ("missing header: windows.h / win32 SDK", re.compile(r"'(windows|winsock2?|winbase|ws2tcpip|mmsystem|tchar|process|io|direct|malloc|conio|shlobj|shellapi|psapi|dbghelp|wincrypt|objbase|commctrl)\.h' file not found", re.I)),
    ("missing header: DirectX 9 / XAudio2 / XInput / DXSDK", re.compile(r"'(d3d9\w*|d3dx9\w*|dxerr\w*|dsound|xaudio2\w*|xapo\w*|x3daudio|xinput|dinput|dxgi\w*|d3dcompiler|dxsdkver|audiodefs)\.h' file not found", re.I)),
    ("missing header: third-party prebuilt SDK (Bink/NVAPI/Steam)", re.compile(r"'(bink\w*|nvapi|steam_api\w*|isteam\w*|rad3d|radbase)\.h' file not found", re.I)),
    ("missing header: other", re.compile(r"'[^']+' file not found")),
    ("static_assert on struct size (32-bit layout)", re.compile(r"static[_ ]assert|static assertion failed|size changed", re.I)),
    ("x86 inline assembly / MSVC __asm", re.compile(r"__asm|_asm|inline assembly|unknown register|invalid instruction", re.I)),
    ("unknown MSVC / Hex-Rays type or keyword", re.compile(r"unknown type name '(__int\d+|_BYTE|_WORD|_DWORD|_QWORD|DWORD|WORD|BYTE|HRESULT|HWND|HANDLE|HINSTANCE|LPVOID|LPCSTR|UINT|ULONG|LONG|BOOL|HDC|HMODULE|SOCKET|__m128\w*|IDirect\w+|D3D\w+|LPDIRECT\w+)'")),
    ("pointer <-> int size mismatch (64-bit)", re.compile(r"cast (from|to) (pointer|integer)|pointer to smaller|different size|truncat|shift count|ordered comparison between pointer|incompatible (pointer|integer)", re.I)),
    ("undeclared identifier", re.compile(r"use of undeclared identifier|undeclared")),
    ("unknown type name (other)", re.compile(r"unknown type name")),
    ("MSVC-only syntax / attribute", re.compile(r"expected|attribute|declspec|calling convention|__stdcall|__cdecl|__fastcall", re.I)),
]

ERR_RE = re.compile(r"^(?P<file>[^:\n]+):(?P<line>\d+):(?P<col>\d+): (?P<kind>fatal error|error): (?P<msg>.*)$", re.M)


def read_replacements():
    """original -> (replacement, why), from android/engine/replaced_sources.txt."""
    out = {}
    path = os.path.join(REPO, "android", "engine", "replaced_sources.txt")
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            parts = line.split("#")[0].split(None, 2)
            if len(parts) >= 2:
                out[parts[0]] = (parts[1], parts[2].strip() if len(parts) > 2 else "")
    return out


def read_units():
    """The Windows build's source list, with the files Android replaces swapped for their replacements."""
    txt = open(os.path.join(REPO, "cmake_files.cmake"), encoding="utf-8", errors="replace").read()
    units = set()
    for var, rel in re.findall(r'"\$\{(\w+)\}/([^"]+\.(?:cpp|c))"', txt):
        units.add(DIRS.get(var, var) + "/" + rel)
    replaced = read_replacements()
    unknown = sorted(set(replaced) - units)
    if unknown:
        raise SystemExit("replaced_sources.txt names files that are not in the build: " + ", ".join(unknown))
    return sorted({replaced[u][0] if u in replaced else u for u in units})


def categorize(msg):
    for name, rx in CATEGORIES:
        if rx.search(msg):
            m = re.search(r"'([^']+)' file not found", msg)
            if m and name.startswith("missing header"):
                return name, m.group(1)
            return name, ""
    return "other", ""


def compile_flags(args, is_c):
    """Flags shared by every translation unit (without the compiler and the source file)."""
    cmd = ["--target=" + args.target]
    if args.sysroot:
        cmd += ["--sysroot=" + args.sysroot]
    cmd += ["-x", "c" if is_c else "c++"]
    if not is_c:
        cmd += ["-std=c++20"]
    # The decompiled code uses MSVC keywords (__cdecl, __int8, __declspec ...).
    cmd += ["-fms-extensions", "-fdeclspec"]
    if args.ms_compat:
        cmd += ["-fms-compatibility"]
    for d in (C_DEFINES if is_c and args.compat else DEFINES):
        cmd.append("-D" + d)
    for inc in INCLUDES:
        cmd.append("-I" + os.path.join(REPO, inc) if inc else "-I" + REPO)
    if args.compat:
        d = args.compat
        cmd += ["-I" + os.path.join(REPO, "android", "compat"),
                "-I" + os.path.join(d, "dxvk", "include", "native", "windows"),
                "-I" + os.path.join(d, "dhdr" if os.path.isdir(os.path.join(d, "dhdr")) else "dxhdr"),
                "-I" + os.path.join(d, "sse2neon"),
                "-Wno-c++11-narrowing", "-fpermissive", "-fsigned-char",
                # x86 `volatile` loads/stores have acquire/release ordering; the engine relies on it (ARM64 does not).
                "-fms-volatile"]
        if not is_c:
            cmd += ["-include", os.path.join(REPO, "android", "compat", "bo1_prelude.h")]
    elif args.stubs:
        cmd.append("-I" + os.path.join(REPO, "tools", "android", "probe_stubs"))
    cmd += shlex.split(args.extra)
    return cmd


def probe(unit, args):
    path = os.path.join(REPO, unit)
    is_c = unit.endswith(".c")
    cmd = [args.clang, "-fsyntax-only", "-w", "-ferror-limit=0"] + compile_flags(args, is_c)
    cmd.append(path)
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=args.timeout, cwd=REPO)
    except subprocess.TimeoutExpired:
        return {"unit": unit, "ok": False, "errors": -1, "first": "timeout", "category": "timeout", "detail": ""}
    out = p.stderr
    errs = ERR_RE.findall(out)
    if p.returncode == 0 and not errs:
        return {"unit": unit, "ok": True, "errors": 0, "first": "", "category": "compiles", "detail": ""}
    first = ""
    cat, detail = "other", ""
    if errs:
        f = errs[0]
        first = "%s:%s: %s" % (os.path.relpath(f[0], REPO) if os.path.isabs(f[0]) else f[0], f[1], f[4])
        cat, detail = categorize(f[4])
    else:
        first = out.strip().splitlines()[-1] if out.strip() else "unknown failure"
    msgs = collections.Counter(re.sub(r"'[^']*'", "'_'", e[4])[:110] for e in errs)
    asserts = sorted(set("%s:%s" % (os.path.relpath(e[0], REPO) if os.path.isabs(e[0]) else e[0], e[1])
                         for e in errs if e[4].startswith("static assertion failed")))
    idents = collections.Counter()
    for e in errs:
        m = re.match(r"(use of undeclared identifier|unknown type name|no member named|call to undeclared function) '([^']+)'", e[4])
        if m:
            idents[m.group(1).split()[0] + " " + m.group(2)] += 1
    return {"unit": unit, "ok": False, "errors": len(errs), "first": first[:300], "category": cat, "detail": detail,
            "msgs": dict(msgs.most_common(8)), "idents": dict(idents), "asserts": asserts}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--clang", default="clang++")
    ap.add_argument("--target", default="aarch64-linux-android29")
    ap.add_argument("--sysroot", default="")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--timeout", type=int, default=120)
    ap.add_argument("--limit", type=int, default=0, help="only probe the first N units (debug)")
    ap.add_argument("--only", default="", help="only units whose path contains this substring")
    ap.add_argument("--ms-compat", action="store_true", help="add -fms-compatibility (breaks libstdc++ headers; fine with libc++)")
    ap.add_argument("--compat", default="", help="dir with third-party deps (dxvk/, dxhdr/, sse2neon/) -> use android/compat shims instead of empty stubs")
    ap.add_argument("--stubs", action="store_true", help="put empty Windows.h stubs first on the include path so the next layer of errors shows")
    ap.add_argument("--out", default="probe-report")
    ap.add_argument("--emit-flags", default="", help="write the C++ compile flags to this file and exit (for the libclang tools)")
    ap.add_argument("--extra", default="", help="extra clang flags as ONE quoted string, e.g. --extra=\"-isystem /x\"")
    args = ap.parse_args()
    if args.emit_flags:
        with open(args.emit_flags, "w") as f:
            f.write(" ".join(shlex.quote(a) for a in compile_flags(args, False)) + "\n")
        return 0

    units = read_units()
    if args.only:
        units = [u for u in units if args.only in u]
    if args.limit:
        units = units[: args.limit]
    print("probing %d translation units for %s" % (len(units), args.target), flush=True)

    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for i, r in enumerate(ex.map(lambda u: probe(u, args), units), 1):
            results.append(r)
            if i % 100 == 0:
                print("  %d/%d" % (i, len(units)), flush=True)

    ok = [r for r in results if r["ok"]]
    bad = [r for r in results if not r["ok"]]
    by_cat = collections.Counter(r["category"] for r in bad)
    hdr = collections.Counter(r["detail"] for r in bad if r["detail"])
    all_msgs = collections.Counter()
    total_errors = 0
    for r in bad:
        total_errors += max(r["errors"], 0)
        for m, n in r.get("msgs", {}).items():
            all_msgs[m] += n
    all_idents = collections.Counter()
    ident_files = collections.Counter()
    for r in bad:
        for k, n in r.get("idents", {}).items():
            all_idents[k] += n
            ident_files[k] += 1
    by_dir = collections.defaultdict(lambda: [0, 0])
    for r in results:
        parts = r["unit"].split("/")
        key = "/".join(parts[:2]) if parts[0] == "src" else parts[0]
        by_dir[key][0 if r["ok"] else 1] += 1

    with open(args.out + ".json", "w") as f:
        json.dump({"target": args.target, "total": len(results), "compiles": len(ok), "results": results}, f, indent=1)

    lines = []
    lines.append("# Engine ARM64 probe (`clang -fsyntax-only`, first error per file)")
    lines.append("")
    lines.append("- target: `%s`" % args.target)
    lines.append("- translation units probed: **%d**" % len(results))
    lines.append("- compile cleanly: **%d**" % len(ok))
    lines.append("- stopped by an error: **%d**" % len(bad))
    lines.append("")
    lines.append("This is a syntax/semantic check only. Nothing is linked and nothing was run, so even the files that")
    lines.append("compile cleanly are not evidence that the engine works on ARM64.")
    lines.append("")
    lines.append("- total errors reported across all files: **%d**%s" % (total_errors, " (stubbed Windows.h)" if args.stubs else ""))
    lines.append("")
    replaced = read_replacements()
    if replaced:
        lines.append("## Replaced for Android")
        lines.append("")
        lines.append("The Windows file on the left is not compiled; the file on the right is compiled and counted instead.")
        lines.append("")
        lines.append("| original | replacement | why |")
        lines.append("|---|---|---|")
        for k, (v, why) in sorted(replaced.items()):
            lines.append("| `%s` | `%s` | %s |" % (k, v, why))
        lines.append("")
    lines.append("## First error, by cause")
    lines.append("")
    lines.append("| cause | files |")
    lines.append("|---|---:|")
    for k, v in by_cat.most_common():
        lines.append("| %s | %d |" % (k, v))
    lines.append("")
    if hdr:
        lines.append("## Most common missing headers")
        lines.append("")
        lines.append("| header | files |")
        lines.append("|---|---:|")
        for k, v in hdr.most_common(25):
            lines.append("| `%s` | %d |" % (k, v))
        lines.append("")
    lines.append("## Most common error messages (identifiers masked)")
    lines.append("")
    lines.append("| message | count |")
    lines.append("|---|---:|")
    for k, v in all_msgs.most_common(20):
        lines.append("| `%s` | %d |" % (k.replace("|", "/"), v))
    lines.append("")
    lines.append("## Most common missing identifiers / types (errors, files)")
    lines.append("")
    lines.append("| identifier | errors | files |")
    lines.append("|---|---:|---:|")
    for k, v in all_idents.most_common(60):
        lines.append("| `%s` | %d | %d |" % (k, v, ident_files[k]))
    lines.append("")
    lines.append("## By folder (compiles / stopped)")
    lines.append("")
    lines.append("| folder | ok | stopped |")
    lines.append("|---|---:|---:|")
    for k in sorted(by_dir):
        lines.append("| %s | %d | %d |" % (k, by_dir[k][0], by_dir[k][1]))
    lines.append("")
    open(args.out + ".md", "w").write("\n".join(lines) + "\n")
    print("\n".join(lines[:40]))
    # Never fail the job: this is a measurement, not a gate.
    return 0


if __name__ == "__main__":
    sys.exit(main())
