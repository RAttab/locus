#!/usr/bin/env python3
"""check-style.py — Mechanical C23 & GLSL 450 style checker for Locus (docs/style.md).

Usage:
    python3 scripts/check-style.py [OPTIONS] [PATHS...]

Hard C rules (--hard):
  tabs               no tab characters in C or GLSL files
  banner             4-line file header with filename + FreeBSD comment
  pragma_once        #pragma once in headers (never #ifndef guards)
  no_types_c         no types.c files (types.h is for types/enums/forward decls only)
  unity_include      no #include inside src/<mod>/*.{h,c}
  no_raw_compiler    no __attribute__, __builtin_*, _Atomic, or non-once #pragma outside common.h/bits.h
  no_null            no NULL token (use nullptr)
  fixed_enum         named enums declare ': <type>'; no anonymous enum constants
  no_unbounded_api   no strlen/strcpy/strcat/sprintf/malloc/calloc/realloc/free or arr(bool)
  no_concurrency     no atomics/threads (<stdatomic.h>, <pthread.h>, <threads.h>, locus_atomic, thread_local, _Thread_local, atomic_*, pthread_*, mtx_*, thrd_*, cnd_*) outside common/utils/engine/assets
  no_subsystem_close no process-wide singleton *_close() calls outside owning lifecycle files
  no_ifdef_in_func   no #ifdef/#ifndef/#if inside function/block bodies
  snake_case         struct/enum names in snake_case
  no_chrome_rgb      no hardcoded numeric make_rgba(...) in src/{chrome,panels,editor}/
  editor_style       canvas renderers in src/editor/ use editor_st (no raw ui_st/tier/static rgba_alpha)
  style_metrics      no file-scope constexpr unit/dim layout metrics outside src/{chrome,panels,editor}/style.{h,c}

Hard GLSL rules (--hard, res/shaders/*.{vert,frag,comp}):
  glsl_version        shader begins with '#version 450 core'
  glsl_naming         vs_*/v_*/u_*/fs_* interface prefixes and snake_case structs/consts
  glsl_no_define      no #define in GLSL (use typed const uint/int/float)
  glsl_no_magic_abi   no non-zero decimal uint literals in ==/!=/&/case (use named const uint)
  glsl_interface_docs inline // unit/role comment on every uniform/in/out declaration
  glsl_smoothstep     no reversed smoothstep(e0, e1, x) bounds (e0 >= e1, a+b/a-b, hi/lo)
  glsl_nan_bounds     no NaN-unsafe float any(lessThan/greaterThan(..., vecN(...))) bounds
  glsl_atan2          no unguarded 2-arg atan(y, x) (guard inline or annotate '// style: ignore')

Structural C rules (default / --changed):
  struct_grouping    flat prefixed/suffixed fields that belong in nested anonymous structs
  out_params         *out* params must be last; < 3 separate *out* params
  header_size        non-X-macro header exceeds 400 lines (split by subsystem)

Opt-out comments:
  // style: flat         allow flat fields inside a struct scope
  // style: scene-color  allow canvas/artwork RGBA literal in chrome/panels/editor
  // style: large-header allow header exceeding 400 lines
  // style: ignore       suppress a specific line finding
"""

import argparse
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

from clex import (
    C_KEYWORDS,
    GLSL_EXTS,
    SKIP_DIRS,
    SKIP_FILES,
    Tok,
    collect_changed_files,
    collect_files,
    skip_balanced,
    split_top_level,
    tokenize,
)
from csym import SymIndex, build_index as build_sym_index

# -----------------------------------------------------------------------------
# rules & allowlists
# -----------------------------------------------------------------------------

# Rule partitions used by check_file() to skip unneeded passes and by --hard.
TEXT_RULES = frozenset({"tabs", "banner", "pragma_once", "no_types_c"})
TOKEN_RULES = frozenset({
    "unity_include", "no_raw_compiler", "no_null", "fixed_enum",
    "no_unbounded_api", "no_concurrency", "no_subsystem_close", "no_ifdef_in_func", "snake_case",
    "no_chrome_rgb", "editor_style", "style_metrics",
})
GLSL_RULES = frozenset({
    "glsl_version", "glsl_naming", "glsl_no_define", "glsl_no_magic_abi",
    "glsl_interface_docs", "glsl_smoothstep", "glsl_nan_bounds", "glsl_atan2",
})
REPO_RULES = frozenset({"exempt_paths", "shader_abi"})
HARD_RULES = TEXT_RULES | TOKEN_RULES | GLSL_RULES | REPO_RULES
STRUCTURAL_RULES = frozenset({"struct_grouping", "out_params", "header_size"})
ALL_RULES = HARD_RULES | STRUCTURAL_RULES

# Parameterized X-macro headers (included repeatedly; exempt from #pragma once,
# file banners, unity_include, and no_ifdef_in_func).
X_HEADERS = frozenset({"src/utils/avlx.h"})

# Submodule files allowed to contain direct #include directives (unity_include).
UNITY_INCLUDE_ALLOW = frozenset({"src/locus/main.c"}) | X_HEADERS

# Low-level files permitted to wrap raw __attribute__, __builtin_*, and #pragma
# directives (no_raw_compiler).
RAW_COMPILER_ALLOW = frozenset({
    "src/common.h", "src/common.c", "src/utils/bits.h",
})

# Low-level allocator/string/OS modules permitted to call raw libc string and
# heap functions directly (no_unbounded_api).
UNBOUNDED_API_ALLOW = frozenset({
    "src/common.h", "src/common.c", "src/utils/fs_path.c",
    "src/utils/str.h", "src/utils/str.c", "src/utils/str_f64.c", "src/utils/strbuf.c",
})

# Core modules permitted to use threads and atomics (no_concurrency).
CONCURRENCY_ALLOW_PREFIXES = (
    "src/common.", "src/utils.", "src/utils/",
    "src/engine.", "src/engine/", "src/assets.", "src/assets/",
)
CONCURRENCY_HDR_RE = re.compile(r"<(?:stdatomic|pthread|threads)\.h>")

# UI paths exempted from no_chrome_rgb (style singletons).
CHROME_RGB_EXEMPT_PREFIXES = (
    "src/chrome/style.c",
    "src/panels/style.c",
    "src/editor/style.c",
)

# Module style files permitted to define UI layout metrics (style_metrics).
UI_STYLE_FILES = frozenset({
    "src/chrome/style.h", "src/chrome/style.c",
    "src/panels/style.h", "src/panels/style.c",
    "src/editor/style.h", "src/editor/style.c",
    "src/chrome/asset_slot.h",
})

# Editor files permitted to define and assemble editor_st from ui_st / tier constants.
EDITOR_STYLE_FILES = frozenset({"src/editor/style.h", "src/editor/style.c"})

# Editor tier constant prefixes reserved for src/editor/style.{h,c} (editor_style).
EDITOR_STYLE_TIER_PREFIXES = ("editor_wash_", "editor_alpha_", "editor_stroke_")

# Parameter type names identifying canvas rendering functions in src/editor/ (editor_style).
EDITOR_CANVAS_RENDER_TYPES = frozenset({"render_layer", "editor_render_ctx"})

# Maximum line count for non-X-macro headers before flagging a subsystem split (header_size).
HEADER_MAX_LINES = 400

# GLSL constant prefix -> C enum prefix map verified by check_shader_abi().
GLSL_ABI_PREFIX_MAP: tuple[tuple[str, str], ...] = (
    ("quad_kind_", "render_quad_"),
    ("cap_", "render_cap_"),
    ("grid_", "render_grid_"),
    ("tex_flag_", "render_tex_flag_"),
    ("mesh_flag_", "render_mesh_flag_"),
    ("mask_flag_", "render_mask_flag_"),
    ("pass_", "light_pass_"),
    ("wall_flag_", "light_wall_flag_"),
)

# Shader embed path pattern in src/engine/shaders.c verified by check_shader_abi().
SHADER_EMBED_RE = re.compile(r'"res/shaders/([a-z0-9_]+\.(?:vert|frag|comp))"')

# Brace-expanded shader tokens in res/res.md (`light_{mip,ao}.frag`, `mesh.{vert,frag}`).
RES_MD_SHADER_TOKEN_RE = re.compile(
    r"`([a-z][a-z0-9_]*(?:\{[a-z0-9_,]+\})?[a-z0-9_]*\.(?:vert|frag|comp|\{(?:vert|frag|comp|,)+\}))`"
)

# Trailing comment identifier extractor for GLSL `const` ABI sync checks.
LINE_COMMENT_ID_RE = re.compile(r"//(.*)$")
IDENT_RE = re.compile(r"\b([a-z][a-z0-9_]{2,})\b")

# Pure white/black RGB triples permitted in UI make_rgba() calls for alpha tints
# and dark overlays (no_chrome_rgb).
WHITE_BLACK_RGB = frozenset({("255", "255", "255"), ("0", "0", "0"), ("0xff", "0xff", "0xff")})

# Raw libc string and heap calls disallowed outside UNBOUNDED_API_ALLOW (no_unbounded_api).
UNBOUNDED_FUNCS = frozenset("strlen strcpy strcat sprintf malloc calloc realloc free".split())

# Default scan roots when no CLI paths are given.
DEFAULT_ROOTS: tuple[str, ...] = ("src", "res/shaders", "bench")

# Process-wide singleton *_close() teardowns permitted only in their owning
# lifecycle files (no_subsystem_close); maps function -> (allowed files, hint).
SUBSYSTEM_CLOSE_ALLOW: dict[str, tuple[frozenset[str], str]] = {
    "ui_color_close": (
        frozenset({"src/ui/ui.c", "src/ui/ui_color_pop.c"}),
        "use ui_color_close_popup() to close an open picker; ui_color_close() destroys the global singleton",
    ),
    "ui_clipboard_close": (frozenset({"src/ui/ui.c", "src/ui/ui_clipboard.c"}), "subsystem teardown"),
    "ui_focus_close": (frozenset({"src/ui/ui.c", "src/ui/ui_focus.c"}), "subsystem teardown"),
    "ui_overlay_close": (frozenset({"src/ui/ui.c", "src/ui/ui_overlay.c"}), "subsystem teardown"),
    "ui_tooltip_close": (frozenset({"src/ui/ui.c", "src/ui/ui_tooltip.c"}), "subsystem teardown"),
    "ui_close": (frozenset({"src/ui/ui.c", "src/chrome/chrome.c"}), "subsystem teardown"),
    "session_close": (frozenset({"src/session/session.c", "src/chrome/chrome.c"}), "subsystem teardown"),
    "chrome_close": (frozenset({"src/chrome/chrome.c", "src/locus.c"}), "subsystem teardown"),
    "engine_close": (frozenset({"src/engine/engine.c", "src/locus/main.c"}), "subsystem teardown"),
}

# GLSL qualifier prefixes allowed before top-level in/out/uniform interface vars.
GLSL_QUALIFIERS = frozenset({
    "flat", "noperspective", "smooth", "centroid", "sample",
    "highp", "mediump", "lowp", "readonly", "writeonly", "coherent",
})

# Matches non-zero decimal unsigned literals (e.g. '1u', '4u') for glsl_no_magic_abi.
GLSL_DEC_NONZERO_UINT_RE = re.compile(r"^[1-9][0-9]*[uU]$")
# Matches any decimal unsigned literal (e.g. '0u', '3u') in GLSL switch cases.
GLSL_DEC_UINT_RE = re.compile(r"^[0-9]+[uU]$")
# Matches identifier names suggesting an upper or lower smoothstep bound (glsl_smoothstep).
GLSL_HI_NAME_RE = re.compile(r"(?:^|_)(?:hi|max|end|top)$")
GLSL_LO_NAME_RE = re.compile(r"(?:^|_)(?:lo|min|start|bot|fade0|0)$")
# Matches NaN-unsafe float UV range checks using vec2/vec3/vec4 (glsl_nan_bounds).
GLSL_NAN_BOUNDS_RE = re.compile(
    r"""
    any\s*\(\s*lessThan(?:Equal)?\s*\([^;]*\bvec[234]\s*\(        # lower-bound float vector check
    [^;\n]*\|\|[^;\n]*
    any\s*\(\s*greaterThan(?:Equal)?\s*\([^;]*\bvec[234]\s*\(     # paired with upper-bound float vector check
    |
    any\s*\(\s*greaterThan(?:Equal)?\s*\([^;]*\bvec[234]\s*\(     # upper-bound float vector check
    [^;\n]*\|\|[^;\n]*
    any\s*\(\s*lessThan(?:Equal)?\s*\([^;]*\bvec[234]\s*\(        # paired with lower-bound float vector check
    """,
    re.VERBOSE,
)

# Parameter names allowed immediately after a mutable *out* buffer (out_params).
TRAILING_OUT_COMPANIONS = frozenset({"cap", "len", "max", "size", "out_cap", "out_len", "..."})

# Suffixes forming idiomatic 2-field C slice/index pairs (e.g. buf + buf_len)
# that struct_grouping ignores via _is_slice_pair().
SLICE_PAIR_SUFFIXES = ("_len", "_cap", "_count", "_ix", "_size", "_bytes", "_off")

# Ordinary qualifier prefixes that do not imply a sub-object group on their own
# in analyze_struct_fields() unless paired into a compound prefix.
GENERIC_PREFIXES = frozenset("""
    is has can use show no do need want allow keep skip force auto opt cur last
    old new first next prev min max num def default raw tmp saved pending active
    focused hovered clicked pressed checked selected disabled visible hidden
    locked open closed valid dirty fresh empty full any all total base own self
    parent child root top bot bottom left right up down src dst in out from to
    a b c d x y z w h u v s t n k p q r
""".split())

# Paired prefixes (requires >= 2 shared stems) and suffixes (requires >= 1 shared
# stem) flagged as symmetric anonymous-struct candidates by _symmetric_groups().
SYMMETRIC_PREFIX_PAIRS = (
    ("prev_", "next_"), ("min_", "max_"), ("start_", "end_"),
    ("in_", "out_"), ("from_", "to_"), ("lo_", "hi_"), ("src_", "dst_"),
)
SYMMETRIC_SUFFIX_PAIRS = (
    ("_l", "_r"), ("_w", "_px"), ("_min", "_max"),
    ("_prev", "_next"), ("_start", "_end"), ("_in", "_out"),
)

# Traditional '#ifndef GUARD' header-guard detector in check_text_rules().
IFNDEF_RE = re.compile(r"^\s*#ifndef\s+([A-Za-z_][A-Za-z0-9_]*)\s*$")
# Extracts the directive keyword (e.g. 'include', 'pragma', 'ifdef') in _check_pp_token().
PP_DIRECTIVE_RE = re.compile(r"^#\s*([a-z]+)\b")
# Matches allowed '#pragma once' directives in _check_pp_token().
PRAGMA_ONCE_RE = re.compile(r"^#\s*pragma\s+once\b")
# Matches allowed X-macro template instantiations inside submodule files.
XHEADER_INC_RE = re.compile(r'"utils/avlx\.h"')


@dataclass(frozen=True, slots=True)
class Finding:
    path: str
    line: int
    rule: str
    msg: str


@dataclass(slots=True)
class FileCtx:
    rel: str
    tags: dict[int, set[str]]
    findings: list[Finding] = field(default_factory=list)

    def has_tag(self, line: int, tag: str) -> bool:
        """Return True if `line` has opt-out `tag` or the blanket 'ignore' tag."""
        line_tags = self.tags.get(line)
        return bool(line_tags and (tag in line_tags or "ignore" in line_tags))

    def emit(self, line: int, rule: str, msg: str, *, tag: str | None = None) -> None:
        """Record a finding on `line` unless suppressed by `rule`, `tag`, or 'ignore'."""
        if self.has_tag(line, rule) or (tag is not None and self.has_tag(line, tag)):
            return
        self.findings.append(Finding(self.rel, line, rule, msg))


# -----------------------------------------------------------------------------
# line & header checks
# -----------------------------------------------------------------------------


def check_header_size(ctx: FileCtx, src: str) -> None:
    """Flag oversized non-X-macro headers (> HEADER_MAX_LINES) that should split by subsystem."""
    if not ctx.rel.endswith(".h") or ctx.rel in X_HEADERS:
        return
    line_count = len(src.splitlines())
    if line_count <= HEADER_MAX_LINES:
        return
    if any("large-header" in ctx.tags.get(ln, ()) for ln in range(1, 11)):
        return
    ctx.emit(
        1, "header_size",
        f"header has {line_count} lines (limit {HEADER_MAX_LINES}; split by subsystem or add '// style: large-header')",
        tag="large-header",
    )


def check_text_rules(ctx: FileCtx, src: str) -> None:
    """Check raw line-based rules: no tabs, 4-line FreeBSD banner, and #pragma once."""
    lines = src.splitlines()

    # Report at most one tab finding per file to keep output concise.
    for idx, ln in enumerate(lines, 1):
        if "\t" in ln:
            before = len(ctx.findings)
            ctx.emit(idx, "tabs", "tab character in C source (use 4 spaces)")
            if len(ctx.findings) > before:
                break

    # types.h exists strictly for cycle-breaking types/enums/forward decls (never types.c).
    if Path(ctx.rel).name == "types.c":
        ctx.emit(1, "no_types_c", "types.c is forbidden (types.h is for types/enums/forward decls only)")

    # Verify the standard 4-line filename + FreeBSD copyright header.
    if ctx.rel not in X_HEADERS and lines:
        base = Path(ctx.rel).name
        if not (lines[0].startswith(f"/* {base}") and "FreeBSD-style copyright" in "\n".join(lines[:5])):
            ctx.emit(1, "banner", f"missing standard 4-line FreeBSD header banner for {base}")

    # Headers must use '#pragma once' and never traditional '#ifndef FOO / #define FOO' guards.
    if ctx.rel.endswith(".h") and ctx.rel not in X_HEADERS:
        if not any(ln.strip() == "#pragma once" for ln in lines):
            ctx.emit(1, "pragma_once", "header missing '#pragma once'")
        for idx in range(min(30, len(lines) - 1)):
            m = IFNDEF_RE.match(lines[idx])
            if m and re.match(rf"^\s*#define\s+{re.escape(m.group(1))}\b", lines[idx + 1]):
                ctx.emit(idx + 1, "pragma_once", f"use '#pragma once' instead of #ifndef {m.group(1)}")
                break


# -----------------------------------------------------------------------------
# token-level checks
# -----------------------------------------------------------------------------


def _check_pp_token(ctx: FileCtx, tok: Tok, depth: int, is_subfile: bool) -> None:
    """Check preprocessor rules: centralized unity includes, raw #pragma, and nested #ifdef."""
    text = tok.val
    m = PP_DIRECTIVE_RE.match(text)
    directive = m.group(1) if m else ""

    if directive == "include" and is_subfile and ctx.rel not in UNITY_INCLUDE_ALLOW:
        if not XHEADER_INC_RE.search(text):
            ctx.emit(tok.line, "unity_include", f"no #include inside submodule file ({text})")
    if (
        directive == "include"
        and not ctx.rel.startswith(CONCURRENCY_ALLOW_PREFIXES)
        and CONCURRENCY_HDR_RE.search(text)
    ):
        ctx.emit(
            tok.line, "no_concurrency",
            f"concurrency header {text} outside common/utils/engine/assets (keep higher modules single-threaded)",
        )
    if directive == "pragma" and not PRAGMA_ONCE_RE.match(text) and ctx.rel not in RAW_COMPILER_ALLOW:
        ctx.emit(tok.line, "no_raw_compiler", f"raw #pragma outside common.h ({text})")
    if directive in ("ifdef", "ifndef", "if") and depth >= 1 and ctx.rel not in X_HEADERS:
        ctx.emit(tok.line, "no_ifdef_in_func", f"{text} inside function/block body (isolate to top-level helper)")


def _check_unbounded_api(ctx: FileCtx, toks: list[Tok], i: int) -> None:
    """Flag raw libc string/allocator calls (outside member access) and arr(bool)."""
    t = toks[i]
    n = len(toks)
    prev = toks[i - 1] if i > 0 else None
    nxt = toks[i + 1] if i + 1 < n else None

    if (
        ctx.rel not in UNBOUNDED_API_ALLOW
        and t.val in UNBOUNDED_FUNCS
        and nxt and nxt.kind == "sym" and nxt.val == "("
        and not (prev and prev.kind == "sym" and prev.val in (".", "->"))
    ):
        ctx.emit(t.line, "no_unbounded_api", f"avoid raw {t.val}(); use bounded str/mem_* helpers")
    elif (
        t.val == "arr" and i + 3 < n
        and toks[i + 1].val == "(" and toks[i + 2].kind == "id"
        and toks[i + 2].val == "bool" and toks[i + 3].val == ")"
    ):
        ctx.emit(t.line, "no_unbounded_api", "use struct bits instead of arr(bool)")


def _check_enum_decl(ctx: FileCtx, toks: list[Tok], i: int) -> None:
    """Flag anonymous enums, named enums missing ': <type>', and non-snake_case enum tags."""
    t = toks[i]
    n = len(toks)
    if i + 1 >= n:
        return
    nxt = toks[i + 1]

    if nxt.kind == "sym" and nxt.val == "{":
        ctx.emit(t.line, "fixed_enum", "anonymous enum (use constexpr for constants)")
        return
    if nxt.kind != "id":
        return

    if i + 2 < n and toks[i + 2].kind == "sym" and toks[i + 2].val == "{":
        ctx.emit(t.line, "fixed_enum", f"enum {nxt.val} missing fixed underlying type (': uint8_t' etc.)")
    if any(c.isupper() for c in nxt.val):
        ctx.emit(t.line, "snake_case", f"enum {nxt.val} is not snake_case")


def _check_make_rgba(ctx: FileCtx, toks: list[Tok], i: int) -> None:
    """Flag hardcoded numeric make_rgba(r, g, b, a) colors in UI code (white/black tints allowed)."""
    t = toks[i]
    if i + 1 >= len(toks) or toks[i + 1].val != "(":
        return
    end_p = skip_balanced(toks, i + 1, "(", ")")
    args = split_top_level(toks[i + 2 : end_p - 1])
    if len(args) != 4 or not args[0] or args[0][0].kind != "num":
        return

    rgb = tuple(a[0].val.lower() if len(a) == 1 and a[0].kind == "num" else None for a in args[:3])
    if rgb not in WHITE_BLACK_RGB:
        ctx.emit(
            t.line, "no_chrome_rgb",
            "hardcoded make_rgba() literal in UI view (use ui_st.* / editor_st.* token or '// style: scene-color')",
            tag="scene-color",
        )


def _check_editor_rgba_alpha(ctx: FileCtx, toks: list[Tok], i: int) -> None:
    """Flag static numeric rgba_alpha(col, alpha) in src/editor/ outside style.c."""
    t = toks[i]
    if i + 1 >= len(toks) or toks[i + 1].val != "(":
        return
    end_p = skip_balanced(toks, i + 1, "(", ")")
    args = split_top_level(toks[i + 2 : end_p - 1])
    if len(args) != 2 or not args[1]:
        return

    if len(args[1]) == 1 and args[1][0].kind == "num":
        ctx.emit(
            t.line, "editor_style",
            "static rgba_alpha() outside src/editor/style.c (define token in editor_st)",
            tag="scene-color",
        )


def _check_editor_canvas_renderers(ctx: FileCtx, toks: list[Tok]) -> None:
    """Flag direct ui_st.* reads inside canvas render functions in src/editor/."""
    n = len(toks)
    depth = 0
    i = 0
    while i < n:
        t = toks[i]
        if t.kind == "sym":
            if t.val == "{":
                depth += 1
            elif t.val == "}":
                depth = max(0, depth - 1)
            i += 1
            continue

        if depth == 0 and t.kind == "id" and t.val not in C_KEYWORDS and i + 1 < n and toks[i + 1].val == "(":
            prev = toks[i - 1] if i > 0 else None
            if not (prev and prev.kind == "sym" and prev.val in ("(", "[[", "::")):
                end_p = skip_balanced(toks, i + 1, "(", ")")
                if end_p < n and toks[end_p].kind == "sym" and toks[end_p].val == "{":
                    param_ids = {tk.val for tk in toks[i + 2 : end_p - 1] if tk.kind == "id"}
                    end_body = skip_balanced(toks, end_p, "{", "}")
                    if param_ids & EDITOR_CANVAS_RENDER_TYPES:
                        for tk in toks[end_p + 1 : end_body - 1]:
                            if tk.kind == "id" and tk.val == "ui_st":
                                ctx.emit(
                                    tk.line, "editor_style",
                                    f"direct ui_st.* in canvas renderer {t.val}() "
                                    "(add token to editor_st in src/editor/style.{h,c})",
                                )
                    i = end_body
                    continue
        i += 1


def _check_id_token(
    ctx: FileCtx, toks: list[Tok], i: int, is_chrome_ui: bool, is_editor_nonstyle: bool
) -> None:
    """Dispatch identifier-triggered style rules (outside [[...]] attributes)."""
    t = toks[i]

    if t.val == "NULL":
        ctx.emit(t.line, "no_null", "use nullptr instead of NULL")
    elif ctx.rel not in RAW_COMPILER_ALLOW and (
        t.val in ("__attribute__", "__attribute", "_Atomic") or t.val.startswith("__builtin_")
    ):
        hint = (
            "use locus_atomic from src/common.h"
            if t.val == "_Atomic"
            else "wrap in src/common.h or use C23 [[...]]"
        )
        ctx.emit(t.line, "no_raw_compiler", f"raw {t.val} in module code ({hint})")
    elif t.val in UNBOUNDED_FUNCS or t.val == "arr":
        _check_unbounded_api(ctx, toks, i)
    elif not ctx.rel.startswith(CONCURRENCY_ALLOW_PREFIXES) and (
        t.val in ("locus_atomic", "thread_local", "_Thread_local")
        or t.val.startswith(("atomic_", "pthread_", "mtx_", "thrd_", "cnd_"))
    ):
        ctx.emit(
            t.line, "no_concurrency",
            f"concurrency primitive '{t.val}' outside common/utils/engine/assets (keep higher modules single-threaded)",
        )
    elif (
        ctx.rel.endswith(".c")
        and not ctx.rel.startswith("bench/")
        and t.val in SUBSYSTEM_CLOSE_ALLOW
    ):
        nxt = toks[i + 1] if i + 1 < len(toks) else None
        prev = toks[i - 1] if i > 0 else None
        allowed, hint = SUBSYSTEM_CLOSE_ALLOW[t.val]
        if (
            ctx.rel not in allowed
            and nxt and nxt.kind == "sym" and nxt.val == "("
            and not (prev and prev.kind == "sym" and prev.val in (".", "->"))
        ):
            ctx.emit(t.line, "no_subsystem_close", f"do not call {t.val}() here ({hint})")
    elif t.val == "enum":
        _check_enum_decl(ctx, toks, i)
    elif t.val == "struct" and i + 1 < len(toks) and toks[i + 1].kind == "id":
        if any(c.isupper() for c in toks[i + 1].val):
            ctx.emit(t.line, "snake_case", f"struct {toks[i + 1].val} is not snake_case")
    elif is_chrome_ui and t.val == "make_rgba":
        _check_make_rgba(ctx, toks, i)

    if is_editor_nonstyle:
        if t.val == "rgba_alpha":
            _check_editor_rgba_alpha(ctx, toks, i)
        elif t.val != "editor_stroke_style" and t.val.startswith(EDITOR_STYLE_TIER_PREFIXES):
            ctx.emit(
                t.line, "editor_style",
                f"raw style tier constant '{t.val}' outside src/editor/style.c (define token in editor_st)",
            )


def _check_style_metric(ctx: FileCtx, toks: list[Tok], i: int, mod: str) -> None:
    """Flag file-scope 'constexpr unit' / 'constexpr struct dim' outside module style.{h,c}."""
    n = len(toks)
    if i + 1 >= n:
        return
    ty = None
    if toks[i + 1].kind == "id" and toks[i + 1].val == "unit":
        ty = "unit"
    elif (
        i + 2 < n
        and toks[i + 1].kind == "id" and toks[i + 1].val == "struct"
        and toks[i + 2].kind == "id" and toks[i + 2].val == "dim"
    ):
        ty = "struct dim"
    if ty:
        ctx.emit(
            toks[i].line, "style_metrics",
            f"file-scope constexpr {ty} outside src/{mod}/style.{{h,c}} (define metric in {mod}_st)",
        )


def check_token_rules(ctx: FileCtx, toks: list[Tok]) -> None:
    """Walk file tokens, tracking brace and C23 [[...]] attribute depth for token rules."""
    parts = ctx.rel.split("/")
    is_subfile = len(parts) >= 3 and parts[0] == "src"
    ui_mod = parts[1] if (len(parts) >= 2 and parts[0] == "src" and parts[1] in ("chrome", "panels", "editor")) else ""
    is_chrome_ui = bool(ui_mod) and not ctx.rel.startswith(CHROME_RGB_EXEMPT_PREFIXES)
    is_style_metrics_target = bool(ui_mod) and ctx.rel not in UI_STYLE_FILES
    is_editor_nonstyle = (ui_mod == "editor" and ctx.rel not in EDITOR_STYLE_FILES)

    depth = 0
    attr_depth = 0
    for i, t in enumerate(toks):
        if t.kind == "pp":
            _check_pp_token(ctx, t, depth, is_subfile)
        elif t.kind == "sym":
            if t.val == "{":
                depth += 1
            elif t.val == "}":
                depth = max(0, depth - 1)
            elif t.val == "[[":
                attr_depth += 1
            elif t.val == "]]":
                attr_depth = max(0, attr_depth - 1)
        elif t.kind == "id" and attr_depth == 0:
            if is_style_metrics_target and depth == 0 and t.val == "constexpr":
                _check_style_metric(ctx, toks, i, ui_mod)
            _check_id_token(ctx, toks, i, is_chrome_ui, is_editor_nonstyle)

    if is_editor_nonstyle:
        _check_editor_canvas_renderers(ctx, toks)


# -----------------------------------------------------------------------------
# struct field grouping
# -----------------------------------------------------------------------------


def extract_struct_fields(stmt: list[Tok]) -> list[tuple[str, int]]:
    """Extract declarator field names from a single struct member statement."""
    if not stmt or (stmt[0].kind == "id" and stmt[0].val in ("static_assert", "locus_pad")):
        return []

    fields: list[tuple[str, int]] = []
    for part in split_top_level(stmt):
        # Strip trailing bitfield width ': N'
        colon = next((k for k, tk in enumerate(part) if tk.kind == "sym" and tk.val == ":"), len(part))
        clean = part[:colon]
        if not clean:
            continue

        # Function pointer: 'ret (*name)(args)'
        fn_field = next(
            (
                (clean[k + 2].val, clean[k + 2].line)
                for k in range(len(clean) - 2)
                if clean[k].val == "(" and clean[k + 1].val == "*"
                and clean[k + 2].kind == "id" and clean[k + 2].val not in C_KEYWORDS
            ),
            None,
        )
        if fn_field is not None:
            fields.append(fn_field)
            continue

        # Regular declarator: last non-keyword id at paren/bracket depth 0
        cand: tuple[str, int] | None = None
        depth = 0
        for tk in clean:
            if tk.kind == "sym":
                if tk.val in ("(", "[", "[["):
                    depth += 1
                elif tk.val in (")", "]", "]]"):
                    depth = max(0, depth - 1)
            elif tk.kind == "id" and depth == 0 and tk.val not in C_KEYWORDS:
                cand = (tk.val, tk.line)
        if cand is not None:
            fields.append(cand)
    return fields


def _is_slice_pair(prefix: str, grp: list[str]) -> bool:
    """Return True for idiomatic 2-field pointer+length/cap pairs like (buf, buf_len)."""
    if len(grp) != 2:
        return False
    a, b = sorted(grp)
    return a == prefix and any(b == prefix + suf for suf in SLICE_PAIR_SUFFIXES)


def _symmetric_groups(
    names: list[str],
    pairs: tuple[tuple[str, str], ...],
    *,
    is_prefix: bool,
    min_stems: int,
) -> list[list[str]]:
    """Find field groups forming symmetric prefix or suffix pairs (e.g. start_*/end_* or *_l/*_r)."""
    groups: list[list[str]] = []
    for a, b in pairs:
        if is_prefix:
            stems_a = {s for nm in names if (s := nm.removeprefix(a)) and s != nm}
            stems_b = {s for nm in names if (s := nm.removeprefix(b)) and s != nm}
            both = sorted(stems_a & stems_b)
            if len(both) >= min_stems:
                groups.append(sorted([a + s for s in both] + [b + s for s in both]))
        else:
            stems_a = {s for nm in names if (s := nm.removesuffix(a)) and s != nm}
            stems_b = {s for nm in names if (s := nm.removesuffix(b)) and s != nm}
            both = sorted(stems_a & stems_b)
            if len(both) >= min_stems:
                groups.append(sorted([s + a for s in both] + [s + b for s in both]))
    return groups


def analyze_struct_fields(
    ctx: FileCtx, struct_name: str, struct_line: int, fields: list[tuple[str, int]],
) -> None:
    """Flag flat prefixed or symmetric fields that belong in nested anonymous structs.

    Skips caller-facing `*_opts` structs, idiomatic slice pairs (`foo` + `foo_len`),
    and 2-field clusters inside tiny (< 5 field) POD structs.
    """
    if len(fields) < 2 or struct_name.split(".")[0].endswith("_opts"):
        return

    names = [f for f, _ in fields]
    name_set = set(names)
    reported: set[tuple[str, ...]] = set()
    covered: set[str] = set()

    # 1. Shared prefix clusters (including bare base + prefixed sibling)
    prefix_groups: dict[str, set[str]] = {}
    for nm in names:
        parts = nm.split("_")
        if len(parts) < 2:
            continue
        if parts[0] not in GENERIC_PREFIXES:
            prefix_groups.setdefault(parts[0], set()).add(nm)
        if len(parts) >= 3 and (parts[0] not in GENERIC_PREFIXES or parts[1] not in GENERIC_PREFIXES):
            prefix_groups.setdefault(f"{parts[0]}_{parts[1]}", set()).add(nm)

    for p, grp in prefix_groups.items():
        if p in name_set:
            grp.add(p)

    candidates = [
        (p, sorted(grp))
        for p, grp in prefix_groups.items()
        if len(grp) >= 2 and not _is_slice_pair(p, sorted(grp))
    ]
    candidates.sort(key=lambda kv: (-len(kv[1]), -len(kv[0]), kv[0]))

    for p, grp in candidates:
        if (len(grp) < 3 and len(fields) < 5) or set(grp).issubset(covered):
            continue
        covered.update(grp)
        key = tuple(grp)
        if key not in reported:
            reported.add(key)
            ctx.emit(
                struct_line, "struct_grouping",
                f"struct {struct_name}: fields {', '.join(grp)} share prefix '{p}_' — group into anonymous struct",
            )

    # 2. Symmetric prefix & suffix pairs
    sym_groups = (
        _symmetric_groups(names, SYMMETRIC_PREFIX_PAIRS, is_prefix=True, min_stems=2)
        + _symmetric_groups(names, SYMMETRIC_SUFFIX_PAIRS, is_prefix=False, min_stems=1)
    )
    for grp in sym_groups:
        key = tuple(grp)
        if key not in reported and not set(grp).issubset(covered):
            reported.add(key)
            ctx.emit(
                struct_line, "struct_grouping",
                f"struct {struct_name}: symmetric fields {', '.join(grp)} — group into anonymous struct",
            )


def _match_aggregate_open(toks: list[Tok], i: int) -> tuple[str, int] | None:
    """If toks[i] starts 'struct/union [tag] {', return (tag_or_anon, brace_ix)."""
    n = len(toks)
    j = i + 1
    name = "<anon>"
    if j < n and toks[j].kind == "id":
        name = toks[j].val
        j += 1
    if j < n and toks[j].kind == "sym" and toks[j].val == "{":
        return name, j
    return None


def parse_struct_body(
    ctx: FileCtx, toks: list[Tok], i: int, struct_name: str, struct_line: int,
) -> int:
    """Parse from '{' to matching '}', checking direct fields & recursing on nested structs."""
    assert toks[i].kind == "sym" and toks[i].val == "{"
    open_line = toks[i].line
    i += 1
    n = len(toks)
    fields: list[tuple[str, int]] = []
    stmt: list[Tok] = []

    while i < n:
        t = toks[i]
        if t.kind == "pp":
            i += 1
            continue
        if t.kind == "sym" and t.val == "}":
            fields.extend(extract_struct_fields(stmt))
            if not any(ctx.has_tag(ln, "flat") for ln in (struct_line, open_line, t.line)):
                analyze_struct_fields(ctx, struct_name, struct_line, fields)
            return i + 1
        if t.kind == "id" and t.val in ("struct", "union"):
            if match := _match_aggregate_open(toks, i):
                sub_name, brace_ix = match
                if t.val == "struct":
                    after = skip_balanced(toks, brace_ix, "{", "}")
                    if sub_name == "<anon>" and after < n and toks[after].kind == "id":
                        sub_name = f"{struct_name}.{toks[after].val}"
                    i = parse_struct_body(ctx, toks, brace_ix, sub_name, t.line)
                else:
                    i = skip_balanced(toks, brace_ix, "{", "}")
                continue
        if t.kind == "sym" and t.val == ";":
            fields.extend(extract_struct_fields(stmt))
            stmt = []
            i += 1
            continue
        stmt.append(t)
        i += 1

    return n


def check_structs(ctx: FileCtx, toks: list[Tok]) -> None:
    """Locate struct definitions (skipping compound literals) and audit their field layouts."""
    i = 0
    n = len(toks)
    while i < n:
        t = toks[i]
        if t.kind == "id" and t.val == "struct":
            if match := _match_aggregate_open(toks, i):
                name, brace_ix = match
                prev = toks[i - 1] if i > 0 else None
                if prev and prev.kind == "sym" and prev.val == "(":
                    i = skip_balanced(toks, brace_ix, "{", "}")
                else:
                    i = parse_struct_body(ctx, toks, brace_ix, name, t.line)
                continue
        i += 1


# -----------------------------------------------------------------------------
# function out-parameter checks
# -----------------------------------------------------------------------------


def parse_param_info(param: list[Tok]) -> tuple[str, bool]:
    """Return (param_name, is_mutable_pointer) for a single parameter token slice."""
    if len(param) == 1 and param[0].kind == "sym" and param[0].val == "...":
        return "...", False

    pname = ""
    ptr_count = 0
    const_before_first_ptr = False
    depth = 0
    for tk in param:
        if tk.kind == "sym":
            if tk.val == "(":
                depth += 1
            elif tk.val == ")":
                depth = max(0, depth - 1)
            elif tk.val == "*" and depth == 0:
                ptr_count += 1
        elif tk.kind == "id" and depth == 0:
            if tk.val == "const" and ptr_count == 0:
                const_before_first_ptr = True
            elif tk.val not in C_KEYWORDS:
                pname = tk.val

    # 'const T **out' is a mutable output pointer-to-const; only 'const T *' is read-only.
    return pname, ptr_count >= 2 or (ptr_count == 1 and not const_before_first_ptr)


def _check_fn_params(ctx: FileCtx, fn_name: str, fn_line: int, param_toks: list[Tok]) -> None:
    """Verify mutable *out* parameters appear last and number fewer than 3.

    Allows param 0 named `out` (destination sink) and one immediately following
    length/capacity/variadic companion (`cap`, `len`, `max`, `size`, `...`).
    """
    out_indices: list[int] = []
    non_out_after_out = False

    for idx, p in enumerate(split_top_level(param_toks)):
        pname, is_mut_ptr = parse_param_info(p)
        if is_mut_ptr and (pname == "out" or pname.startswith(("out_", "opt_out_"))):
            # Param 0 'out' is an idiomatic writer/destination sink (e.g. strbuf/arr builders)
            if idx == 0 and pname == "out":
                continue
            out_indices.append(idx)
        elif out_indices:
            if pname in TRAILING_OUT_COMPANIONS and idx == out_indices[-1] + 1:
                continue
            non_out_after_out = True

    if non_out_after_out:
        ctx.emit(fn_line, "out_params", f"{fn_name}(): *out* parameter must be placed last")
    if len(out_indices) >= 3:
        ctx.emit(
            fn_line, "out_params",
            f"{fn_name}(): {len(out_indices)} flat *out* parameters (bundle >= 3 outputs into a struct)",
        )


def check_out_params(ctx: FileCtx, toks: list[Tok]) -> None:
    """Check top-level function declarations/definitions for *out* param rules."""
    n = len(toks)
    depth = 0
    i = 0
    while i < n:
        t = toks[i]
        if t.kind == "sym":
            if t.val == "{":
                depth += 1
            elif t.val == "}":
                depth = max(0, depth - 1)
            i += 1
            continue

        if depth == 0 and t.kind == "id" and t.val not in C_KEYWORDS and i + 1 < n and toks[i + 1].val == "(":
            prev = toks[i - 1] if i > 0 else None
            if not (prev and prev.kind == "sym" and prev.val in ("(", "[[", "::")):
                end_p = skip_balanced(toks, i + 1, "(", ")")
                if end_p < n and toks[end_p].kind == "sym" and toks[end_p].val in ("{", ";"):
                    _check_fn_params(ctx, t.val, t.line, toks[i + 2 : end_p - 1])
                    i = end_p
                    continue
        i += 1


# -----------------------------------------------------------------------------
# glsl 450 shader checks
# -----------------------------------------------------------------------------


def _glsl_parse_literal(arg: list[Tok]) -> float | None:
    """Parse a simple signed numeric literal from a GLSL expression slice."""
    if not arg:
        return None
    sign = 1.0
    idx = 0
    if arg[0].kind == "sym" and arg[0].val in ("+", "-"):
        sign = -1.0 if arg[0].val == "-" else 1.0
        idx = 1
    if idx != len(arg) - 1 or arg[idx].kind != "num":
        return None
    raw = arg[idx].val.rstrip("fFuU")
    try:
        return sign * float(raw)
    except ValueError:
        return None


def _glsl_split_add_sub(arg: list[Tok]) -> tuple[str, list[str], list[str]] | None:
    """Split a top-level `lhs + rhs` or `lhs - rhs` GLSL expression if unique."""
    depth = 0
    op_idx = -1
    op_val = ""
    for i, tk in enumerate(arg):
        if tk.kind == "sym":
            if tk.val in ("(", "["):
                depth += 1
            elif tk.val in (")", "]"):
                depth = max(0, depth - 1)
            elif depth == 0 and tk.val in ("+", "-") and i > 0:
                if op_idx != -1:
                    return None
                op_idx = i
                op_val = tk.val
    if op_idx <= 0 or op_idx >= len(arg) - 1:
        return None
    return op_val, [tk.val for tk in arg[:op_idx]], [tk.val for tk in arg[op_idx + 1 :]]


def _check_glsl_smoothstep(ctx: FileCtx, toks: list[Tok], i: int) -> None:
    """Flag reversed GLSL smoothstep(e0, e1, x) bounds (literal, a+b/a-b, or hi/lo)."""
    if i + 1 >= len(toks) or toks[i + 1].val != "(":
        return
    end_p = skip_balanced(toks, i + 1, "(", ")")
    args = split_top_level(toks[i + 2 : end_p - 1])
    if len(args) != 3:
        return
    e0, e1 = args[0], args[1]
    line = toks[i].line

    v0, v1 = _glsl_parse_literal(e0), _glsl_parse_literal(e1)
    if v0 is not None and v1 is not None and v0 >= v1:
        ctx.emit(line, "glsl_smoothstep", f"reversed smoothstep({v0:g}, {v1:g}, x) is GLSL 4.50 UB (use 1.0 - smoothstep)")
        return

    s0, s1 = _glsl_split_add_sub(e0), _glsl_split_add_sub(e1)
    if s0 and s1 and s0[0] == "+" and s1[0] == "-" and s0[1] == s1[1] and s0[2] == s1[2]:
        ctx.emit(line, "glsl_smoothstep", "swapped smoothstep(a + b, a - b, x) is GLSL 4.50 UB (use 1.0 - smoothstep(a - b, a + b, x))")
        return

    if (
        len(e0) == 1 and e0[0].kind == "id"
        and len(e1) == 1 and e1[0].kind == "id"
        and GLSL_HI_NAME_RE.search(e0[0].val) and GLSL_LO_NAME_RE.search(e1[0].val)
    ):
        ctx.emit(
            line, "glsl_smoothstep",
            f"likely reversed smoothstep({e0[0].val}, {e1[0].val}, x); ensure edge0 < edge1 or invert with 1.0 - smoothstep",
        )


def _check_glsl_atan2(ctx: FileCtx, toks: list[Tok], i: int, lines: list[str]) -> None:
    """Flag 2-arg atan(y, x) unless guarded inline via ternary or '// style: ignore'."""
    if i + 1 >= len(toks) or toks[i + 1].val != "(":
        return
    end_p = skip_balanced(toks, i + 1, "(", ")")
    args = split_top_level(toks[i + 2 : end_p - 1])
    if len(args) != 2:
        return
    line = toks[i].line
    raw = lines[line - 1] if 1 <= line <= len(lines) else ""
    code = raw.split("//", 1)[0]
    pos = code.find("atan")
    if pos >= 0 and "?" in code[:pos]:
        return
    ctx.emit(
        line, "glsl_atan2",
        "2-arg atan(y, x) is GLSL 4.50 UB at (0, 0); guard inline with ternary or add '// style: ignore'",
    )


def _check_glsl_interface_decl(ctx: FileCtx, toks: list[Tok], i: int, lines: list[str]) -> int:
    """Validate naming prefix and inline unit/role comment on top-level in/out/uniform."""
    n = len(toks)
    storage = toks[i].val
    j = i + 1
    while j < n and toks[j].kind == "id" and toks[j].val in GLSL_QUALIFIERS:
        j += 1
    # Need at least `<type> <name> ;` (skip bare `layout(...) in;` or interface blocks `{`).
    if j + 1 >= n or toks[j].kind != "id":
        return i + 1
    k = j + 1
    while k < n and toks[k].kind != "sym":
        k += 1
    if k >= n or toks[k].val == "{":
        return k if k < n else i + 1

    # Identifier immediately before `;`, `[`, or `=` is the declared variable name.
    if toks[k].val not in (";", "[", "=") or k - 1 <= j or toks[k - 1].kind != "id":
        return i + 1
    name_tok = toks[k - 1]
    name = name_tok.val

    expected = ""
    if storage == "uniform":
        expected = "u_"
    elif ctx.rel.endswith(".vert"):
        expected = "vs_" if storage == "in" else "v_"
    elif ctx.rel.endswith(".frag"):
        expected = "v_" if storage == "in" else "fs_"

    if expected and not name.startswith(expected):
        ctx.emit(name_tok.line, "glsl_naming", f"GLSL {storage} '{name}' must start with '{expected}'")
    elif any(c.isupper() for c in name):
        ctx.emit(name_tok.line, "glsl_naming", f"GLSL {storage} '{name}' is not snake_case")

    raw = lines[name_tok.line - 1] if 1 <= name_tok.line <= len(lines) else ""
    if "//" not in raw:
        ctx.emit(name_tok.line, "glsl_interface_docs", f"GLSL {storage} '{name}' missing inline '//' unit/role comment")
    return k


def check_glsl_file(ctx: FileCtx, src: str, toks: list[Tok]) -> None:
    """Run GLSL 450 style and static UB checks on a shader in res/shaders/."""
    lines = src.splitlines()

    for idx, ln in enumerate(lines, 1):
        if "\t" in ln:
            before = len(ctx.findings)
            ctx.emit(idx, "tabs", "tab character in GLSL source (use 4 spaces)")
            if len(ctx.findings) > before:
                break

    for idx, ln in enumerate(lines, 1):
        stripped = ln.strip()
        if not stripped or stripped.startswith("//"):
            continue
        if stripped != "#version 450 core":
            ctx.emit(idx, "glsl_version", "shader must start with '#version 450 core'")
        break

    for idx, ln in enumerate(lines, 1):
        code = ln.split("//", 1)[0]
        if GLSL_NAN_BOUNDS_RE.search(code):
            ctx.emit(
                idx, "glsl_nan_bounds",
                "NaN-unsafe float UV range check; use !(all(greaterThanEqual(...)) && all(lessThanEqual(...)))",
            )

    depth = 0
    i = 0
    n = len(toks)
    while i < n:
        t = toks[i]
        if t.kind == "pp":
            m = PP_DIRECTIVE_RE.match(t.val)
            if m and m.group(1) == "define":
                ctx.emit(t.line, "glsl_no_define", "avoid #define in GLSL (use typed const uint/int/float)")
        elif t.kind == "sym":
            if t.val == "{":
                depth += 1
            elif t.val == "}":
                depth = max(0, depth - 1)
            elif t.val in ("==", "!=", "&") and i + 1 < n and toks[i + 1].kind == "num":
                if GLSL_DEC_NONZERO_UINT_RE.match(toks[i + 1].val):
                    ctx.emit(
                        toks[i + 1].line, "glsl_no_magic_abi",
                        f"magic uint literal '{toks[i + 1].val}' in '{t.val}' expression (declare named const uint)",
                    )
        elif t.kind == "id":
            if depth == 0 and t.val in ("in", "out", "uniform"):
                i = _check_glsl_interface_decl(ctx, toks, i, lines)
                continue
            if t.val == "struct" and i + 1 < n and toks[i + 1].kind == "id":
                if any(c.isupper() for c in toks[i + 1].val):
                    ctx.emit(toks[i + 1].line, "glsl_naming", f"GLSL struct '{toks[i + 1].val}' is not snake_case")
            elif depth == 0 and t.val == "const" and i + 2 < n and toks[i + 2].kind == "id":
                if any(c.isupper() for c in toks[i + 2].val):
                    ctx.emit(toks[i + 2].line, "glsl_naming", f"GLSL const '{toks[i + 2].val}' is not snake_case")
            elif t.val == "case" and i + 1 < n and toks[i + 1].kind == "num":
                if GLSL_DEC_UINT_RE.match(toks[i + 1].val):
                    ctx.emit(
                        toks[i + 1].line, "glsl_no_magic_abi",
                        f"magic uint literal '{toks[i + 1].val}' in case label (declare named const uint)",
                    )
            elif t.val == "smoothstep":
                _check_glsl_smoothstep(ctx, toks, i)
            elif t.val == "atan":
                _check_glsl_atan2(ctx, toks, i, lines)
        i += 1


# -----------------------------------------------------------------------------
# runner & cli
# -----------------------------------------------------------------------------


def check_file(rel: str, rules: frozenset[str]) -> list[Finding]:
    """Read, lex, and run the requested rule phases on a single C or GLSL file."""
    try:
        src = Path(rel).read_text(encoding="utf-8")
    except OSError as exc:
        return [Finding(rel, 1, "io", str(exc))]

    toks, tags = tokenize(src)
    ctx = FileCtx(rel, tags)

    if rel.endswith(GLSL_EXTS):
        if rules & (GLSL_RULES | {"tabs"}):
            check_glsl_file(ctx, src, toks)
    else:
        if rules & TEXT_RULES:
            check_text_rules(ctx, src)
        if rules & TOKEN_RULES:
            check_token_rules(ctx, toks)
        if "struct_grouping" in rules:
            check_structs(ctx, toks)
        if "out_params" in rules:
            check_out_params(ctx, toks)
        if "header_size" in rules:
            check_header_size(ctx, src)

    return [f for f in ctx.findings if f.rule in rules]


# -----------------------------------------------------------------------------
# repo-wide checks (exempt_paths & shader_abi)
# -----------------------------------------------------------------------------


def _expand_braces(token: str) -> list[str]:
    """Expand single-level `{a,b}` brace groups in a shader filename token."""
    m = re.search(r"\{([^{}]+)\}", token)
    if not m:
        return [token]
    pre = token[:m.start()]
    post = token[m.end():]
    out: list[str] = []
    for alt in m.group(1).split(","):
        out.extend(_expand_braces(pre + alt + post))
    return out


def _exemption_exists(entry: str) -> bool:
    """Return True if a path or prefix exemption matches at least one existing path."""
    p = Path(entry)
    if p.exists():
        return True
    # Handle stem prefixes like 'src/common.' matching src/common.h / src/common.c.
    if entry.endswith("."):
        return any(Path(f"{entry}{ext}").exists() for ext in ("h", "c"))
    return False


def check_exempt_paths() -> list[Finding]:
    """Verify every hardcoded path exemption in check-style.py and clex.py exists on disk."""
    groups: tuple[tuple[str, tuple[str, ...]], ...] = (
        ("CHROME_RGB_EXEMPT_PREFIXES", CHROME_RGB_EXEMPT_PREFIXES),
        ("UI_STYLE_FILES", tuple(sorted(UI_STYLE_FILES))),
        ("EDITOR_STYLE_FILES", tuple(sorted(EDITOR_STYLE_FILES))),
        ("CONCURRENCY_ALLOW_PREFIXES", CONCURRENCY_ALLOW_PREFIXES),
        ("UNBOUNDED_API_ALLOW", tuple(sorted(UNBOUNDED_API_ALLOW))),
        ("RAW_COMPILER_ALLOW", tuple(sorted(RAW_COMPILER_ALLOW))),
        ("UNITY_INCLUDE_ALLOW", tuple(sorted(UNITY_INCLUDE_ALLOW))),
        ("clex.SKIP_DIRS", SKIP_DIRS),
        ("clex.SKIP_FILES", tuple(sorted(SKIP_FILES))),
    )
    findings: list[Finding] = []
    for name, entries in groups:
        for entry in entries:
            if not _exemption_exists(entry):
                findings.append(Finding(
                    "scripts/check-style.py", 1, "exempt_paths",
                    f"stale path exemption in {name}: '{entry}' does not exist",
                ))
    return findings


def _check_shader_inventory(findings: list[Finding]) -> None:
    """Cross-check res/shaders/* against src/engine/shaders.c and res/res.md."""
    shader_dir = Path("res/shaders")
    if not shader_dir.is_dir():
        return
    disk_shaders = sorted(
        p.name for p in shader_dir.iterdir()
        if p.is_file() and p.suffix in GLSL_EXTS
    )
    disk_set = set(disk_shaders)

    shaders_c = Path("src/engine/shaders.c")
    if shaders_c.is_file():
        c_src = shaders_c.read_text(encoding="utf-8")
        embedded = set(SHADER_EMBED_RE.findall(c_src))
        for name in sorted(disk_set - embedded):
            findings.append(Finding(
                f"res/shaders/{name}", 1, "shader_abi",
                "shader file is not embedded in src/engine/shaders.c",
            ))
        for name in sorted(embedded - disk_set):
            findings.append(Finding(
                "src/engine/shaders.c", 1, "shader_abi",
                f"embedded shader 'res/shaders/{name}' does not exist",
            ))

    res_md = Path("res/res.md")
    if res_md.is_file():
        md_lines = res_md.read_text(encoding="utf-8").splitlines()
        doc_shaders: dict[str, int] = {}
        for lno, line in enumerate(md_lines, 1):
            if "res/shaders/" not in line and not line.lstrip().startswith("| `res/shaders/`"):
                continue
            for m in RES_MD_SHADER_TOKEN_RE.finditer(line):
                for exp in _expand_braces(m.group(1)):
                    doc_shaders.setdefault(exp, lno)
        if doc_shaders:
            for name in sorted(disk_set - set(doc_shaders)):
                findings.append(Finding(
                    "res/res.md", 1, "shader_abi",
                    f"shader '{name}' missing from res/res.md Directory Inventory",
                ))
            for name, lno in sorted(doc_shaders.items()):
                if name not in disk_set:
                    findings.append(Finding(
                        "res/res.md", lno, "shader_abi",
                        f"stale shader '{name}' in res/res.md does not exist in res/shaders/",
                    ))


def _check_shader_structs(idx: SymIndex, findings: list[Finding]) -> None:
    """Verify every GLSL `struct gpu_*` matches a C `struct gpu_*` with `static_assert`."""
    for sname, sdefs in sorted(idx.structs.items()):
        if not sname.startswith("gpu_"):
            continue
        glsl_defs = [sd for sd in sdefs if sd.is_glsl]
        c_defs = [sd for sd in sdefs if not sd.is_glsl]
        for gd in glsl_defs:
            if not c_defs:
                findings.append(Finding(
                    gd.file, gd.line, "shader_abi",
                    f"GLSL 'struct {sname}' has no matching C 'struct {sname}' in src/engine/",
                ))
            elif sname not in idx.sizeof_asserts:
                findings.append(Finding(
                    gd.file, gd.line, "shader_abi",
                    f"C 'struct {sname}' is missing static_assert(sizeof(struct {sname}) == ...)",
                ))


def _resolve_glsl_c_candidates(gname: str, src_line: str, enums: dict[str, int]) -> list[str]:
    """Return C enum/constexpr names corresponding to a GLSL constant declaration."""
    cm = LINE_COMMENT_ID_RE.search(src_line)
    if cm:
        hits = [cid for cid in IDENT_RE.findall(cm.group(1)) if cid in enums]
        if hits:
            return hits
    if gname in enums:
        return [gname]
    for gpre, cpre in GLSL_ABI_PREFIX_MAP:
        if gname.startswith(gpre):
            cand = cpre + gname.removeprefix(gpre)
            return [cand] if cand in enums else []
    return []


def _check_shader_consts(idx: SymIndex, findings: list[Finding]) -> None:
    """Verify GLSL `const uint/int` values match C engine enum/constexpr definitions."""
    line_cache: dict[str, list[str]] = {}
    for gname, gdecls in sorted(idx.glsl_consts.items()):
        for gd in gdecls:
            if gd.value is None:
                continue
            lines = line_cache.get(gd.file)
            if lines is None:
                lines = Path(gd.file).read_text(encoding="utf-8").splitlines()
                line_cache[gd.file] = lines
            src_line = lines[gd.line - 1] if 1 <= gd.line <= len(lines) else ""
            for cname in _resolve_glsl_c_candidates(gname, src_line, idx.enums):
                c_val = idx.enums[cname]
                if c_val != gd.value:
                    findings.append(Finding(
                        gd.file, gd.line, "shader_abi",
                        f"GLSL '{gname} = {gd.value}' disagrees with C '{cname} = {c_val}'",
                    ))


def check_shader_abi() -> list[Finding]:
    """Run GLSL<->C ABI struct, enum/constant, and shader inventory sync checks."""
    findings: list[Finding] = []
    _check_shader_inventory(findings)
    idx = build_sym_index(("src/engine", "res/shaders"))
    _check_shader_structs(idx, findings)
    _check_shader_consts(idx, findings)
    return findings


def resolve_rules(args: argparse.Namespace) -> frozenset[str]:
    """Resolve and validate the active rule set from --rules / --hard CLI flags."""
    if not args.rules:
        return HARD_RULES if args.hard else ALL_RULES
    requested = frozenset(r.strip() for r in args.rules.split(",") if r.strip())
    if unknown := sorted(requested - ALL_RULES):
        valid = ", ".join(sorted(ALL_RULES))
        raise ValueError(f"unknown rule(s): {', '.join(unknown)} (valid: {valid})")
    return requested


def main() -> int:
    """Parse CLI arguments, run checks across target files, and report findings."""
    ap = argparse.ArgumentParser(description="Locus C23 style checker (docs/style.md)")
    ap.add_argument("paths", nargs="*", help="Files or directories to check (default: src, res/shaders, bench)")
    ap.add_argument("--hard", action="store_true", help="Run only zero-false-positive hard rules")
    ap.add_argument(
        "--changed", nargs="?", const="master", metavar="REF",
        help="Check only modified/untracked src/shaders/bench files vs git REF (default: master)",
    )
    ap.add_argument("--rules", help="Comma-separated subset of rules to run")
    ap.add_argument("--summary", action="store_true", help="Print per-rule hit counts")
    args = ap.parse_args()

    try:
        rules = resolve_rules(args)
        files = (
            collect_changed_files(args.changed, DEFAULT_ROOTS)
            if args.changed is not None
            else collect_files(args.paths, DEFAULT_ROOTS)
        )
    except (ValueError, RuntimeError) as exc:
        print(f"check-style.py: {exc}", file=sys.stderr)
        return 2

    all_findings: list[Finding] = []
    for rel in files:
        all_findings.extend(check_file(rel, rules))
    if "exempt_paths" in rules and not args.paths:
        all_findings.extend(check_exempt_paths())
    if "shader_abi" in rules and (
        not args.paths
        or any(f.startswith(("res/shaders/", "src/engine/")) for f in files)
    ):
        all_findings.extend(check_shader_abi())

    counts: dict[str, int] = {}
    for f in all_findings:
        counts[f.rule] = counts.get(f.rule, 0) + 1
        if not args.summary:
            print(f"{f.path}:{f.line}: [{f.rule}] {f.msg}")

    if args.summary:
        for rule, cnt in sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])):
            print(f"{cnt:4d}  {rule}")
        print(f"{len(all_findings):4d}  TOTAL ({len(files)} files)")

    return 1 if all_findings else 0


if __name__ == "__main__":
    raise SystemExit(main())
