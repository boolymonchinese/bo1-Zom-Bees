#!/usr/bin/env python3
"""
long_convert.py - make the decompiled engine's `long` 32 bits on every target.

MSVC (the compiler the game was decompiled for) has a 32-bit `long` even on 64-bit Windows. Android is LP64:
`long` is 64 bits. The engine casts `int*` to `volatile long*` for Interlocked calls and uses `long` in shared
structures, so leaving it alone would silently read and write past 4-byte variables.

Rewrites, in engine sources only (third-party libraries keep the platform `long`):
    long, long int, signed long          -> bo1_long
    unsigned long, long unsigned int     -> bo1_ulong
    printf/scanf formats: %ld -> %d, %lu -> %u, %lx -> %x, %I64d -> %lld, %I32d -> %d, %Id -> %zd
`long long` and `long double` are left alone. Comments are never touched. bo1_long/bo1_ulong are `long` /
`unsigned long` on MSVC (src/universal/bo1_types.h), so the Windows build is unchanged.

Idempotent. Usage:  long_convert.py [--dry-run] [repo_root]
"""
import argparse
import os
import re
import sys

ENGINE_DIRS = ["src", "tl", "DemonWare"]
# Third-party code compiled into the game. It is self-consistent with the platform's `long`.
THIRD_PARTY = {"src/libs", "src/binklib", "src/jpeg", "src/minilzo", "src/nvapi", "src/speex", "src/steam",
               "src/vpx", "src/zlib", "src/tracy", "src/groupvoice/speex"}
SKIP_FILES = {"src/universal/bo1_types.h"}
EXTS = (".cpp", ".h", ".c", ".hpp", ".inl")

TOKEN_RE = re.compile(
    rb"""
    (?P<line_comment>//(?:\\\r?\n|[^\n])*)
  | (?P<block_comment>/\*.*?\*/)
  | (?P<raw_string>(?:u8|[uUL])?R"(?P<delim>[^ ()\\\t\r\n]{0,16})\(.*?\)(?P=delim)")
  | (?P<string>(?:u8|[uUL])?"(?:\\.|[^"\\\n])*")
  | (?P<number>\.?\d(?:'[0-9A-Za-z_]|[eEpP][+-]|[0-9A-Za-z_.])*)
  | (?P<char>(?:u8|[uUL])?'(?:\\.|[^'\\\n])+')
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<ws>\s+)
  | (?P<other>.)
    """,
    re.S | re.X,
)

# %[flags][width][.precision] then an MSVC length modifier and an integer conversion. The space flag is left out on
# purpose: "50% load" is prose, not a format.
FMT_RE = re.compile(rb"(?<!%)((?:%%)*%[-+#0]*(?:\*|\d+)?(?:\.(?:\*|\d+))?)(I64|I32|I|l)(?=[diouxX])")
FMT_SUB = {b"I64": b"ll", b"I32": b"", b"I": b"z", b"l": b""}

TRIVIA = ("ws", "line_comment", "block_comment")


def tokenize(data):
    return [(m.lastgroup if m.lastgroup != "delim" else "raw_string", m.group()) for m in TOKEN_RE.finditer(data)]


def directive_lines(toks):
    """Indices of tokens on #include / #pragma lines, which must not be rewritten."""
    skip = set()
    at_line_start = True
    i = 0
    while i < len(toks):
        kind, text = toks[i]
        if at_line_start and text == b"#":
            j = i + 1
            while j < len(toks) and toks[j][0] == "ws" and b"\n" not in toks[j][1]:
                j += 1
            if j < len(toks) and toks[j][1] in (b"include", b"pragma"):
                while i < len(toks) and not (toks[i][0] == "ws" and b"\n" in toks[i][1]):
                    skip.add(i)
                    i += 1
                continue
        if kind == "ws":
            at_line_start = at_line_start or b"\n" in text
        elif kind != "block_comment":
            at_line_start = False
        i += 1
    return skip


def neighbour(toks, i, step):
    """Index of the next non-trivia token from i in direction step, or None."""
    j = i + step
    while 0 <= j < len(toks):
        if toks[j][0] not in TRIVIA:
            return j
        j += step
    return None


def text_at(toks, i):
    return toks[i][1] if i is not None else b""


def keep_long(toks, i):
    """True when the rest of the line says `bo1:keep-long` (a prototype of a third-party function)."""
    for kind, text in toks[i + 1:]:
        if b"bo1:keep-long" in text:
            return True
        if kind == "ws" and b"\n" in text:
            return False
    return False


def convert(data):
    """Returns (new_data, number_of_type_rewrites, list_of_(old,new)_format_strings)."""
    toks = tokenize(data)
    assert b"".join(t for _, t in toks) == data, "tokenizer lost bytes"
    skip = directive_lines(toks)
    out = [t for _, t in toks]
    types = 0
    formats = []
    for i, (kind, text) in enumerate(toks):
        if i in skip:
            continue
        if kind == "string":
            new = FMT_RE.sub(lambda m: m.group(1) + FMT_SUB[m.group(2)], text)
            if new != text:
                out[i] = new
                formats.append((text, new))
            continue
        if kind != "ident" or text != b"long" or keep_long(toks, i):
            continue
        prev = neighbour(toks, i, -1)
        nxt = neighbour(toks, i, 1)
        if text_at(toks, prev) == b"long" or text_at(toks, nxt) in (b"long", b"double"):
            continue
        # Swallow the other specifier keywords that belong to this type: `unsigned long int`, `long unsigned`...
        absorbed = []
        unsigned = False
        j = prev
        while j is not None and text_at(toks, j) in (b"unsigned", b"signed", b"int"):
            absorbed.append(j)
            unsigned |= toks[j][1] == b"unsigned"
            j = neighbour(toks, j, -1)
        j = nxt
        while j is not None and text_at(toks, j) in (b"unsigned", b"signed", b"int"):
            absorbed.append(j)
            unsigned |= toks[j][1] == b"unsigned"
            j = neighbour(toks, j, 1)
        first = min(absorbed + [i])
        out[first] = b"bo1_ulong" if unsigned else b"bo1_long"
        for k in absorbed + [i]:
            if k == first:
                continue
            out[k] = b""
            if toks[k - 1][0] == "ws" and b"\n" not in toks[k - 1][1]:
                out[k - 1] = b""
        types += 1
    return b"".join(out), types, formats


def engine_files(root):
    for top in ENGINE_DIRS:
        for dirpath, dirnames, filenames in os.walk(os.path.join(root, top)):
            rel = os.path.relpath(dirpath, root).replace(os.sep, "/")
            dirnames[:] = sorted(d for d in dirnames if rel + "/" + d not in THIRD_PARTY)
            for name in sorted(filenames):
                path = rel + "/" + name
                if name.lower().endswith(EXTS) and path not in SKIP_FILES:
                    yield path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("root", nargs="?", default=os.path.join(os.path.dirname(__file__), "..", ".."))
    args = ap.parse_args()
    files = total = nfmt = 0
    for rel in engine_files(args.root):
        path = os.path.join(args.root, rel)
        with open(path, "rb") as f:
            data = f.read()
        if b"long" not in data and b"%" not in data:
            continue
        new, types, formats = convert(data)
        if new == data:
            continue
        files += 1
        total += types
        nfmt += len(formats)
        for old, repl in formats:
            print("%s: %s -> %s" % (rel, old.decode("latin-1")[:90], repl.decode("latin-1")[:90]))
        if not args.dry_run:
            with open(path, "wb") as f:
                f.write(new)
    print("%s%d files, %d `long` types, %d format strings" % ("(dry run) " if args.dry_run else "", files, total, nfmt))


if __name__ == "__main__":
    sys.exit(main())
