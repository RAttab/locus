#!/usr/bin/env python3
"""clex.py — Shared C23 & GLSL 450 lexer, token helpers, and file discovery.

Imported by scripts/check-style.py and scripts/check-smells.py so both tools
share one canonical tokenizer, skip-list, and git-diff file collector.
"""

import os
import re
import subprocess
from dataclasses import dataclass
from pathlib import Path

# -----------------------------------------------------------------------------
# constants & regexes
# -----------------------------------------------------------------------------

# Supported C/header and GLSL shader file extensions scanned by collect_files().
C_EXTS = (".h", ".c")
GLSL_EXTS = (".vert", ".frag", ".comp")
CHECKED_EXTS = C_EXTS + GLSL_EXTS

# Third-party trees and generated tables excluded entirely by should_skip().
SKIP_DIRS = ("src/engine/glad/",)
SKIP_FILES = frozenset({
    "src/chrome/cmd_db.h", "src/chrome/cmd_db.c",
    "src/engine/icons_db.h", "src/engine/icons_db.c",
})

# C23 keywords ignored when identifying declarator names, params, and locals.
C_KEYWORDS = frozenset("""
    auto bool break case char const constexpr continue default do double else
    enum extern false float for goto if inline int long nullptr register
    restrict return short signed sizeof static static_assert struct switch
    thread_local true typedef typeof typeof_unqual union unsigned void volatile
    while alignas alignof _Generic _Atomic
""".split())

# GLSL 450 keywords and built-in scalar/vector/matrix/sampler types.
GLSL_KEYWORDS = frozenset("""
    attribute const uniform varying layout centroid flat smooth noperspective
    patch sample break continue do for while switch case default if else
    subroutine in out inout float double int void bool true false invariant
    precise discard return mat2 mat3 mat4 dmat2 dmat3 dmat4 mat2x2 mat2x3
    mat2x4 dmat2x2 dmat2x3 dmat2x4 mat3x2 mat3x3 mat3x4 dmat3x2 dmat3x3 dmat3x4
    mat4x2 mat4x3 mat4x4 dmat4x2 dmat4x3 dmat4x4 vec2 vec3 vec4 ivec2 ivec3
    ivec4 bvec2 bvec3 bvec4 dvec2 dvec3 dvec4 uint uvec2 uvec3 uvec4 lowp
    mediump highp precision sampler1D sampler2D sampler3D samplerCube struct
    buffer readonly writeonly coherent
""".split())

# Standard C/POSIX fixed-width and I/O type names preserved during clone normalization.
STD_TYPES = frozenset("""
    size_t ssize_t ptrdiff_t intptr_t uintptr_t
    int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t
    bool char short int long float double void FILE DIR
""".split())

# Inline opt-out tag parser: matches '// style: flat, ignore' in _record_tags().
TAG_RE = re.compile(r"style:\s*([a-z0-9_,-]+)")

# C23/GLSL lexer pattern. Matched left-to-right; horizontal whitespace between
# tokens is skipped automatically by the regex engine (sym excludes \s).
# Uses \Z (end-of-string, not $ which matches end-of-line under re.MULTILINE)
# so multi-line /* ... */ block comments never terminate prematurely at '\n'.
TOKEN_RE = re.compile(
    r"""
    (?P<pp>   ^[ \t]*\#(?:\\\r?\n|[^\n])*)                         # preprocessor directive (including \ continuations)
    | (?P<nl> \n)                                                  # newline (counted for accurate line numbers)
    | (?P<lcom> //[^\n]*)                                          # single-line comment
    | (?P<bcom> /\*[\s\S]*?(?:\*/|\Z))                             # multi-line block comment (until */ or EOF)
    | (?P<str>  "(?:\\[\s\S]|[^"\\\n])*"|'(?:\\[\s\S]|[^'\\\n])*') # string or char literal (treated as opaque)
    | (?P<id>   [A-Za-z_][A-Za-z0-9_]*)                            # identifier or keyword
    | (?P<num>  [0-9][A-Za-z0-9_.']*)                              # numeric literal (hex, float, C23 ' digit sep)
    | (?P<sym>  \.\.\.|\[\[|\]\]|::|->|==|!=|<=|>=|&&|\|\||[^\s])  # multi-char ops/C23 attrs or single punctuation
    """,
    re.MULTILINE | re.VERBOSE,
)


# -----------------------------------------------------------------------------
# token & comment types
# -----------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Tok:
    kind: str  # 'id', 'num', 'sym', 'str', 'pp'
    val: str
    line: int


@dataclass(frozen=True, slots=True)
class Comment:
    line: int
    text: str


# -----------------------------------------------------------------------------
# file discovery
# -----------------------------------------------------------------------------


def norm_rel(path: str | Path) -> str:
    """Normalize `path` to a POSIX relative path without a leading './'."""
    return Path(path).as_posix().removeprefix("./")


def should_skip(rel: str) -> bool:
    """Return True for third-party or generated C files excluded from checks."""
    return rel in SKIP_FILES or rel.startswith(SKIP_DIRS)


def collect_files(
    paths: list[str],
    default_roots: tuple[str, ...] = ("src", "res/shaders"),
) -> list[str]:
    """Expand CLI file/directory arguments into sorted, deduplicated C/GLSL paths."""
    seen: set[str] = set()
    out: list[str] = []

    def add(rel: str) -> None:
        if rel.endswith(CHECKED_EXTS) and not should_skip(rel) and rel not in seen:
            seen.add(rel)
            out.append(rel)

    roots = paths if paths else [p for p in default_roots if Path(p).exists()]
    for p in roots:
        path = Path(p)
        if path.is_file():
            add(norm_rel(path))
        elif path.is_dir():
            for root, dirs, files in os.walk(path):
                dirs[:] = [d for d in sorted(dirs) if not d.startswith(".")]
                for name in sorted(files):
                    if not name.startswith("."):
                        add(norm_rel(Path(root, name)))
    return out


def collect_changed_files(
    base: str,
    roots: tuple[str, ...] = ("src", "res/shaders"),
) -> list[str]:
    """Return modified and untracked C/GLSL files under `roots` vs git `base`."""
    active_roots = [r for r in roots if Path(r).exists()]
    if not active_roots:
        return []
    files: set[str] = set()
    cmds = (
        ["git", "diff", "--name-only", "--diff-filter=ACMR", base, "--", *active_roots],
        ["git", "ls-files", "--others", "--exclude-standard", "--", *active_roots],
    )
    for cmd in cmds:
        res = subprocess.run(cmd, capture_output=True, text=True, check=False)
        if res.returncode != 0:
            raise RuntimeError(res.stderr.strip() or f"command failed: {' '.join(cmd)}")
        for ln in res.stdout.splitlines():
            rel = norm_rel(ln.strip())
            if rel.endswith(CHECKED_EXTS) and Path(rel).is_file() and not should_skip(rel):
                files.add(rel)
    return sorted(files)


# -----------------------------------------------------------------------------
# lexer & token helpers
# -----------------------------------------------------------------------------


def _record_tags(tags: dict[int, set[str]], text: str, line: int) -> None:
    """Extract comma-separated 'style: ...' opt-out tags from a comment into `tags[line]`."""
    m = TAG_RE.search(text)
    if not m:
        return
    bucket = tags.setdefault(line, set())
    for part in m.group(1).split(","):
        if part := part.strip():
            bucket.add(part)


def tokenize(src: str) -> tuple[list[Tok], dict[int, set[str]]]:
    """Lex C/GLSL source into tokens and per-line 'style:' opt-out tags."""
    toks: list[Tok] = []
    tags: dict[int, set[str]] = {}
    line = 1

    for m in TOKEN_RE.finditer(src):
        kind = m.lastgroup
        val = m.group()
        if kind == "nl":
            line += 1
            continue
        if kind == "lcom":
            _record_tags(tags, val, line)
            continue
        if kind == "bcom":
            for offset, sub in enumerate(val.splitlines()):
                _record_tags(tags, sub, line + offset)
            line += val.count("\n")
            continue
        if kind == "pp":
            for offset, sub in enumerate(val.splitlines()):
                if "//" in sub or "/*" in sub:
                    _record_tags(tags, sub, line + offset)
            toks.append(Tok("pp", val.strip(), line))
            line += val.count("\n")
            continue
        if kind == "str":
            toks.append(Tok("str", val[0], line))
            line += val.count("\n")
            continue
        assert kind is not None
        toks.append(Tok(kind, val, line))

    return toks, tags


def tokenize_with_comments(src: str) -> tuple[list[Tok], list[Comment]]:
    """Lex C/GLSL source into tokens and preserved source comments."""
    toks: list[Tok] = []
    comments: list[Comment] = []
    line = 1

    for m in TOKEN_RE.finditer(src):
        kind = m.lastgroup
        val = m.group()
        if kind == "nl":
            line += 1
            continue
        if kind == "lcom":
            comments.append(Comment(line, val))
            continue
        if kind == "bcom":
            comments.append(Comment(line, val))
            line += val.count("\n")
            continue
        if kind == "pp":
            toks.append(Tok("pp", val.strip(), line))
            line += val.count("\n")
            continue
        if kind == "str":
            toks.append(Tok("str", val[0], line))
            line += val.count("\n")
            continue
        assert kind is not None
        toks.append(Tok(kind, val, line))

    return toks, comments


def skip_balanced(toks: list[Tok], i: int, open_s: str, close_s: str) -> int:
    """Starting at toks[i] == open_s, return index right after matching close_s."""
    depth = 0
    for j in range(i, len(toks)):
        if toks[j].kind == "sym":
            if toks[j].val == open_s:
                depth += 1
            elif toks[j].val == close_s:
                depth -= 1
                if depth == 0:
                    return j + 1
    return len(toks)


def split_top_level(toks: list[Tok]) -> list[list[Tok]]:
    """Split tokens on top-level commas outside (), [], and [[...]]."""
    parts: list[list[Tok]] = [[]]
    depth = 0
    for tk in toks:
        if tk.kind == "sym":
            if tk.val in ("(", "[", "[["):
                depth += 1
            elif tk.val in (")", "]", "]]"):
                depth = max(0, depth - 1)
            elif tk.val == "," and depth == 0:
                parts.append([])
                continue
        parts[-1].append(tk)
    return parts


def strip_attrs(toks: list[Tok]) -> list[Tok]:
    """Return `toks` with C23 `[[...]]` attribute blocks removed."""
    out: list[Tok] = []
    i = 0
    n = len(toks)
    while i < n:
        if toks[i].kind == "sym" and toks[i].val == "[[":
            i = skip_balanced(toks, i, "[[", "]]")
            continue
        out.append(toks[i])
        i += 1
    return out
