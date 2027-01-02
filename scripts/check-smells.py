#!/usr/bin/env python3
"""check-smells.py — Advisory LLM code-smell & duplication auditor for Locus.

Usage:
    python3 scripts/check-smells.py [OPTIONS] [PATHS...]

Detectors (all token-based, advisory exit 0):
  file_size        .c file exceeds 700 lines (skipped on test/ and GLSL)
  func_size        non-trivial function exceeds 60 lines (exempts flat init, switch, ui_layout, t_*, and <= 120L d<=1 test helpers)
  nesting          control-flow nesting depth >= 5, or depth == 4 on non-t_* functions >= 45 lines
  param_count      non-callback C function takes >= 8 flat parameters (skipped on GLSL)
  shared_params    sibling static helpers in a file share >= 4 non-test_loc params (at least one >= 6 params; skips <= 6L flat wrappers)
  static_cluster   non-callback static helpers across files share suffix + full signature + body similarity (same-module requires >= 2 params)
  passthrough      1-call static pass-through wrapper called once in the same file
  step_comments    numbered '// 1.' / '// 2.' step comments inside functions > 40 lines
  reentrancy_bool  boolean re-entrancy suppression flag (suppress_*, ignore_*, in_sync, etc.)
  literal_array_bound  for-loop uses literal bound matching a local fixed-size array (prefer array_len())
  early_return     redundant else-after-return, large trailing guard if, or terminal asymmetric if/else
  layering         static helper in higher module touching only lower-layer symbols (>= 15L multi-call or >= 25L single-call)
  clones           alpha-renamed token-shingle duplicate blocks (intra- and cross-function)
  dead_api         non-static function declared in src/ header with zero external references
  dead_field       internal struct field that is written but never read
  gpu_perf_scope   raw GL draw/copy/blit/clear call in engine/editor outside engine_perf_scope(..., true)
  bbox_nil_sentinel  bbox_nil() returned by *_bounds() or tested via bbox_valid(x)
"""

import argparse
import math
import os
import re
import sys
from collections import defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from clex import (
    C_KEYWORDS,
    GLSL_EXTS,
    GLSL_KEYWORDS,
    STD_TYPES,
    Comment,
    Tok,
    collect_changed_files,
    collect_files,
    skip_balanced,
    split_top_level,
    strip_attrs,
    tokenize_with_comments,
)
from csym import build_index as build_sym_index

# -----------------------------------------------------------------------------
# rules, thresholds & allowlists
# -----------------------------------------------------------------------------

# Default source trees scanned when no positional paths are given.
DEFAULT_ROOTS = ("src", "res/shaders", "bench", "test")

# Active rule registry validated by resolve_rules().
ALL_RULES = frozenset({
    "file_size", "func_size", "nesting", "param_count", "shared_params",
    "static_cluster", "passthrough", "step_comments", "reentrancy_bool",
    "literal_array_bound", "early_return", "layering", "clones",
    "dead_api", "dead_field", "gpu_perf_scope", "bbox_nil_sentinel",
})

# Logical display order grouping duplication/hoisting rules before shape/complexity rules.
RULE_GROUPS: tuple[tuple[str, tuple[str, ...]], ...] = (
    ("Duplication & Hoisting", ("clones", "static_cluster", "layering", "passthrough")),
    ("Dead Code & Contracts", ("dead_api", "dead_field", "gpu_perf_scope", "bbox_nil_sentinel")),
    (
        "Complexity & Shape",
        (
            "nesting", "early_return", "func_size", "file_size", "param_count",
            "shared_params", "step_comments", "reentrancy_bool", "literal_array_bound",
        ),
    ),
)

# Raw GL GPU work functions audited by gpu_perf_scope in src/engine/ and src/editor/.
GPU_WORK_CALLS = frozenset({
    "glCopyImageSubData",
    "glBlitNamedFramebuffer",
    "glClearNamedFramebufferfv",
    "glDrawArrays",
    "glDrawElements",
    "render_target_blur",
})

# One-shot init/alloc/readback/clear helpers exempt from gpu_perf_scope.
GPU_SCOPE_EXEMPT_FUNCS = frozenset({
    "render_gl_init", "render_clear", "render_target_clear", "render_target_read",
    "render_target_alloc", "render_target_resolve", "render_target_end",
    "light_gl_clear_fbo",
})

# Operators disqualifying a call's argument list from being a trivial pass-through wrapper.
PASSTHROUGH_DISALLOWED_OPS = frozenset({
    "(", "?", ":", "+", "-", "*", "/", "%", "&&", "||", "==", "!=", "<", ">", "<=", ">=",
    "++", "--", "=", "+=", "-=",
})

# Default hotspot thresholds matching docs/style.md and code-review Track C.
FILE_MAX_LINES = 700
FUNC_MAX_LINES = 60
FUNC_TEST_FLAT_MAX_LINES = 120
FUNC_MAX_NESTING = 3
NESTING_D4_MIN_LINES = 45
FUNC_MAX_PARAMS = 8
SHARED_PARAM_MIN = 4
SHARED_PARAM_CLUSTER_MAX_PARAMS = 6
SHARED_PARAM_WRAPPER_LINES = 6
STATIC_CLUSTER_MIN_JACCARD = 0.35
STEP_COMMENT_MIN_LINES = 40
PASSTHROUGH_MAX_LINES = 4
PASSTHROUGH_MAX_TOKS = 25
LAYERING_MIN_LINES = 15
LAYERING_SINGLE_CALL_MIN_LINES = 25

# Token-shingle clone detector parameters: rolling window size, stride (guaranteed
# to seed any span >= K + STRIDE - 1), minimum matched tokens/lines, and max bucket
# frequency (skips hyper-common boilerplate idioms).
CLONE_WINDOW = 32
CLONE_STRIDE = 4
CLONE_MIN_SPAN = 56
CLONE_MIN_LINES = 8
CLONE_TEST_CASE_MIN_SPAN = 96
CLONE_TEST_CASE_MIN_LINES = 12
CLONE_MAX_BUCKET = 12
CLONE_OVERLAP_RATIO = 0.7

# Numbered step comment pattern ('// 1. ...', '// Step 2) ...') for step_comments.
STEP_COMMENT_RE = re.compile(
    r"^//\s*(?:step\s+)?([1-9][0-9]?)[.)]\s+\S",
    re.IGNORECASE,
)

# Boolean re-entrancy suppression flag naming pattern for reentrancy_bool.
REENTRANCY_NAME_RE = re.compile(
    r"^(?:suppress_|ignore_|skip_sync|in_sync|is_syncing|syncing$|reentrant|in_reentry|mute_)"
)

# Decimal integer literal with optional C unsigned/long suffixes for literal_array_bound.
DEC_INT_RE = re.compile(r"^([0-9]+)[uUlL]*$")
LITERAL_ARRAY_MIN_BOUND = 3

# Keywords that cannot start a type/declarator or immediately precede a declarator name.
NON_DECL_PREV_KEYWORDS = frozenset({
    "break", "case", "continue", "default", "do", "else", "for", "goto",
    "if", "return", "sizeof", "static_assert", "switch", "while",
})

# Modules where *_bounds() intentionally returns bbox_nil() for empty geometry.
BBOX_NIL_EXEMPT_MODS = frozenset({"geom", "test/geom"})

# Predicates that disambiguate bbox_nil() from an invalid bbox when paired with bbox_valid(x).
BBOX_NIL_SAFE_PREDS = frozenset({"bbox_empty", "bbox_is_nil"})

# Early-return / guard-inversion line thresholds for early_return.
EARLY_RETURN_GUARD_MIN_LINES = 10
EARLY_RETURN_LOOP_GUARD_MIN_LINES = 12
EARLY_RETURN_ELSE_MIN_LINES = 4
EARLY_RETURN_SHORT_MAX_LINES = 3

# Terminal jump keywords that exit the enclosing control path unconditionally.
JUMP_KEYWORDS = frozenset({"return", "continue", "break"})

# UI layout DSL macros from src/ui/ui_builder.h marking declarative layout builders.
UI_LAYOUT_CALLS = frozenset({
    "ui_layout_build", "ui_layout_build_tree", "ui_layout_rebuild",
    "ui_col", "ui_row", "ui_grid", "ui_spacer", "ui_item",
    "ui_rect_slot", "ui_sublayout", "ui_section", "ui_text",
    "ui_help", "ui_header", "ui_rule", "ui_form", "ui_field",
})

# Control-flow keywords that never appear inside trivial single-statement wrappers.
CTRL_KEYWORDS = frozenset({"if", "for", "while", "switch", "do"})

# Control-flow keywords whose presence marks a clone span as structured logic.
CLONE_LOGIC_KEYWORDS = CTRL_KEYWORDS | {"return"}

# Inline value-constructor / widget-init / location callees excluded when counting
# distinct callees in a clone span so repeated `ui_button(...)` initializers,
# `ui_layout_find_id(..., str_lit(...))`, or `expect_eq(test_loc_here(), ...)`
# lists are not misclassified as logic clones.
CLONE_TRIVIAL_CALLEES = frozenset({
    "str_lit", "make_str", "make_str_cstr", "strbuf_str", "strbuf_cstr", "path_join",
    "make_pos", "make_dim", "make_rect", "make_pt", "make_rgba",
    "test_loc_here", "test_scope_push", "test_scope_pop", "array_len",
    "ui_button", "ui_label", "ui_input", "ui_slider", "ui_checkbox",
    "ui_dropdown", "ui_color", "ui_list", "ui_tree", "ui_table", "ui_tabs",
    "ui_tile_grid", "ui_progress", "ui_splitter", "ui_sep", "ui_sep_section",
    "ui_help", "ui_link", "ui_section_w", "ui_scroll_new",
    "ui_str_buf_new", "ui_str_c", "ui_str_s", "ui_str_v",
})

# Test assertion prefixes excluded as trivial callees in `tree == "test"` clones.
CLONE_TEST_TRIVIAL_PREFIXES = ("expect", "require")

# Lifecycle/callback suffixes excluded from passthrough wrapper flagging.
PASSTHROUGH_SKIP_SUFFIXES = (
    "_free", "_cleanup", "_close", "_cb", "_fn", "_cmp", "_hook", "_dtor", "_fini",
)

# Higher-layer modules audited by layering (checked against LOWER_MODS).
HIGHER_MODS = frozenset({
    "map", "io", "assets", "session", "ui", "chrome", "panels", "editor",
})

# Foundational lower-layer modules that hoistable helpers may depend on.
LOWER_MODS = frozenset({"common", "utils", "geom", "engine"})

# Identifier prefixes indicating higher-module ownership (layering).
HIGHER_PREFIXES = (
    "map_", "hist_", "grid_", "preset_", "palette_", "layer_", "level_", "bundle_",
    "io_", "dd_", "locus_", "prefab_", "print_", "sexpr_",
    "assets_", "asset_", "pck_", "session_", "ui_", "chrome_", "cmd_", "status_",
    "panels_", "panel_", "prefs_", "export_", "scene_", "new_map_", "showcase_",
    "editor_", "tool_", "canvas_", "area_tool", "brush_tool", "select_tool", "light_tool",
)

# Generic verbs and nouns ignored as standalone suffixes in static_cluster.
GENERIC_SUFFIXES = frozenset({
    "init", "close", "free", "clear", "reset", "open", "new", "alloc", "clone", "copy",
    "event", "events", "render", "draw", "layout", "update", "sync", "tick", "step",
    "build", "rebuild", "apply", "commit", "cancel", "begin", "end", "finish", "start",
    "show", "hide", "toggle", "enable", "disable", "focus", "blur", "click", "drag",
    "hover", "press", "release", "move", "resize", "scroll", "zoom", "pan",
    "save", "load", "read", "write", "parse", "emit", "encode", "decode", "format",
    "get", "set", "add", "del", "rem", "remove", "put", "push", "pop", "insert",
    "find", "lookup", "query", "search", "match", "check", "valid", "validate",
    "count", "len", "size", "empty", "dirty", "mark", "notify", "refresh",
    "cb", "fn", "cmp", "hook", "on", "ui", "elem", "rect", "area", "bounds", "bbox",
    "hit", "pick", "select", "deselect", "undo", "redo", "create", "destroy",
    "test", "fuzz", "run", "main", "helper", "impl", "inner", "core", "all",
    "one", "item", "row", "col", "node", "entry", "slot", "tab", "panel", "modal",
    "tool", "view", "ctx", "state", "cfg", "opts", "info", "data", "buf", "str",
    "key", "keys", "mouse", "wheel", "menu", "popup", "tip", "hint", "status",
    "title", "label", "icon", "color", "style", "theme", "font", "tex", "mesh",
    "path", "wall", "portal", "area", "light", "object", "text", "group", "brush",
    "layer", "level", "map", "grid", "curve", "poly", "seg", "pt", "line",
    "setup", "teardown", "cleanup", "fini", "dispose", "flush", "poll", "wait",
    "next", "prev", "first", "last", "at", "by", "from", "to", "as", "is", "has",
    "widgets", "dismiss", "form", "reader", "writer", "list", "case", "cases",
    "fixture", "env", "scene", "sample", "body", "header", "footer", "bar", "btn",
})


# -----------------------------------------------------------------------------
# data model
# -----------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class Param:
    type_norm: str
    name: str
    raw_ids: tuple[str, ...]


@dataclass(slots=True)
class Func:
    rel: str
    tree: str          # "src" (src/ + res/shaders/) or "test"
    mod: str           # owning module / unity TU name
    is_glsl: bool
    name: str
    start_line: int
    end_line: int
    header_line: int
    is_static: bool
    is_inline: bool
    ret_norm: str
    params: list[Param]
    body_start: int
    body_end: int
    nonblank_lines: int
    nesting: int = 0
    is_switch_dispatch: bool = False
    is_ui_layout: bool = False
    call_count: int = 0
    addr_taken: bool = False
    sole_caller: tuple[str, int] | None = None


@dataclass(slots=True)
class FileInfo:
    rel: str
    tree: str
    mod: str
    is_glsl: bool
    lines: list[str]
    toks: list[Tok]
    comments: list[Comment]
    funcs: list[Func] = field(default_factory=list)


@dataclass(frozen=True, slots=True)
class Finding:
    tree: str
    rule: str
    score: float
    metric: str
    loc: str
    msg: str
    files: frozenset[str]
    sites: tuple[tuple[str, str], ...] = ()
    extra: int = 0


@dataclass(slots=True)
class ModuleSyms:
    tags: dict[str, set[str]] = field(default_factory=lambda: defaultdict(set))
    idents: dict[str, set[str]] = field(default_factory=lambda: defaultdict(set))


@dataclass(slots=True)
class _CloneVocab:
    fixed_ids: dict[str, int] = field(default_factory=dict)
    ctrl_ids: set[int] = field(default_factory=set)
    callee_ids: set[int] = field(default_factory=set)

    def intern(self, tok: str, *, is_ctrl: bool = False, is_callee: bool = False) -> int:
        """Assign or retrieve a positive integer ID for a fixed clone token."""
        val = self.fixed_ids.get(tok)
        if val is None:
            val = len(self.fixed_ids) + 1
            self.fixed_ids[tok] = val
        if is_ctrl:
            self.ctrl_ids.add(val)
        if is_callee:
            self.callee_ids.add(val)
        return val


@dataclass(slots=True)
class _CloneStream:
    fn: Func
    codes: list[int]  # >0 fixed token ID, <0 function-local variable ID
    lines: list[int]


@dataclass(frozen=True, slots=True)
class _CloneEdge:
    span: int
    sa: int
    pa: int
    sb: int
    pb: int


@dataclass(slots=True)
class _DeclScanState:
    paren: int = 0
    bracket: int = 0
    attr: int = 0
    init_brace: int = 0
    in_init: bool = False
    in_decl: bool = False

    def step_sym(self, val: str) -> None:
        """Update paren, bracket, initializer, and declaration tracking for symbol `val`."""
        if val == "(":
            self.paren += 1
        elif val == ")":
            self.paren = max(0, self.paren - 1)
        elif val == "[[":
            self.attr += 1
        elif val == "]]":
            if self.attr > 0:
                self.attr -= 1
            else:
                self.bracket = max(0, self.bracket - 2)
        elif val == "[":
            self.bracket += 1
        elif val == "]":
            self.bracket = max(0, self.bracket - 1)
        elif val == "{":
            if self.in_init:
                self.init_brace += 1
            else:
                self.in_decl = False
                self.bracket = 0
        elif val == "}":
            if self.in_init and self.init_brace > 0:
                self.init_brace -= 1
            else:
                self.in_init = False
                self.init_brace = 0
                self.in_decl = False
                self.bracket = 0
        elif val == ";" and self.paren == 0 and self.init_brace == 0:
            self.in_init = False
            self.in_decl = False
            self.bracket = 0
        elif val == "=" and self.paren == 0 and self.bracket == 0 and self.init_brace == 0:
            self.in_init = True
        elif val == "," and self.paren == 0 and self.bracket == 0 and self.init_brace == 0:
            self.in_init = False


# -----------------------------------------------------------------------------
# parsing & module indexing
# -----------------------------------------------------------------------------


def file_tree_mod(rel: str) -> tuple[str, str]:
    """Classify a relative path into `(tree, module)` where tree is 'src' or 'test'."""
    parts = rel.split("/")
    if parts[0] == "test":
        mod = f"test/{parts[1]}" if len(parts) >= 3 else "test"
        return "test", mod
    if parts[0] == "res":
        return "src", "shaders"
    if parts[0] == "src":
        return "src", parts[1] if len(parts) >= 3 else Path(parts[1]).stem
    return "src", parts[0]


def _parse_single_param(part: list[Tok], kws: frozenset[str]) -> Param | None:
    """Parse one comma-delimited parameter slice into normalized type and name."""
    clean = strip_attrs(part)
    if not clean:
        return None
    if len(clean) == 1 and clean[0].val == "...":
        return Param("...", "...", ())

    pname = ""
    name_idx = -1
    for k in range(len(clean) - 2):
        if clean[k].val == "(" and clean[k + 1].val == "*" and clean[k + 2].kind == "id":
            pname = clean[k + 2].val
            name_idx = k + 2
            break
    if name_idx < 0:
        depth = 0
        for k, tk in enumerate(clean):
            if tk.kind == "sym":
                if tk.val in ("(", "["):
                    depth += 1
                elif tk.val in (")", "]"):
                    depth = max(0, depth - 1)
            elif tk.kind == "id" and depth == 0 and tk.val not in kws:
                pname = tk.val
                name_idx = k

    type_toks = [tk.val for k, tk in enumerate(clean) if k != name_idx]
    raw_ids = tuple(tk.val for k, tk in enumerate(clean) if k != name_idx and tk.kind == "id")
    return Param(" ".join(type_toks), pname, raw_ids)


def parse_params(param_toks: list[Tok], is_glsl: bool) -> list[Param]:
    """Parse a function parameter token slice into structured `Param` records."""
    if not param_toks:
        return []
    parts = split_top_level(param_toks)
    if len(parts) == 1 and len(parts[0]) == 1 and parts[0][0].val == "void":
        return []
    kws = GLSL_KEYWORDS if is_glsl else C_KEYWORDS
    out: list[Param] = []
    for part in parts:
        if param := _parse_single_param(part, kws):
            out.append(param)
    return out


def analyze_func_shape(fn: Func, toks: list[Tok]) -> None:
    """Measure control-flow nesting depth and flag flat switch / ui_layout idioms.

    `else if` stays at the parent `if` level, and braced `case X: { ... }`
    blocks inside `switch` do not double-count nesting.
    """
    body = toks[fn.body_start + 1 : fn.body_end - 1]
    n = len(body)
    layout_calls = sum(1 for tk in body if tk.kind == "id" and tk.val in UI_LAYOUT_CALLS)

    max_depth = 0
    ctrl_depth = 0
    switch_cases = 0
    brace_stack: list[int] = []
    i = 0

    while i < n:
        tk = body[i]
        if tk.kind == "id" and tk.val in ("case", "default"):
            switch_cases += 1
            j = i + 1
            while j < n and not (body[j].kind == "sym" and body[j].val == ":"):
                j += 1
            if j + 1 < n and body[j + 1].kind == "sym" and body[j + 1].val == "{":
                brace_stack.append(0)
                i = j + 2
                continue
        elif tk.kind == "id" and tk.val in ("if", "for", "while", "switch"):
            is_else_if = tk.val == "if" and i > 0 and body[i - 1].val == "else"
            inc = 0 if is_else_if else 1
            if i + 1 < n and body[i + 1].val == "(":
                end_p = skip_balanced(body, i + 1, "(", ")")
                if end_p < n and body[end_p].val == "{":
                    ctrl_depth += inc
                    max_depth = max(max_depth, ctrl_depth)
                    brace_stack.append(inc)
                    i = end_p + 1
                    continue
                max_depth = max(max_depth, ctrl_depth + inc)
                i = end_p
                continue
        elif tk.kind == "id" and tk.val in ("do", "else"):
            if i + 1 < n and body[i + 1].val == "{":
                ctrl_depth += 1
                max_depth = max(max_depth, ctrl_depth)
                brace_stack.append(1)
                i += 2
                continue
        elif tk.kind == "sym" and tk.val == "{":
            brace_stack.append(0)
        elif tk.kind == "sym" and tk.val == "}" and brace_stack:
            ctrl_depth -= brace_stack.pop()
        i += 1

    fn.nesting = max_depth
    if layout_calls >= 4 and max_depth <= 1:
        fn.is_ui_layout = True
    if switch_cases >= 5 and max_depth <= 2:
        fn.is_switch_dispatch = True


def _build_func(
    fi: FileInfo, name_tok: Tok, hdr_toks: list[Tok], param_toks: list[Tok],
    body_start: int, body_end: int,
) -> Func | None:
    """Construct and analyze a `Func` if `hdr_toks` represents a real function header."""
    hdr_clean = strip_attrs(hdr_toks)
    if not hdr_clean or hdr_clean[-1].val in ("struct", "union", "enum"):
        return None
    is_static = any(tk.kind == "id" and tk.val == "static" for tk in hdr_clean)
    is_inline = any(tk.kind == "id" and tk.val == "inline" for tk in hdr_clean)
    ret_toks = [
        tk.val for tk in hdr_clean
        if not (tk.kind == "id" and tk.val in ("static", "inline", "extern"))
    ]
    start_line = fi.toks[body_start].line
    end_line = fi.toks[body_end - 1].line
    nb = sum(
        1 for ln in fi.lines[start_line - 1 : end_line]
        if ln.strip() and not ln.strip().startswith("//")
    )
    fn = Func(
        rel=fi.rel, tree=fi.tree, mod=fi.mod, is_glsl=fi.is_glsl,
        name=name_tok.val, start_line=start_line, end_line=end_line,
        header_line=name_tok.line, is_static=is_static, is_inline=is_inline,
        ret_norm=" ".join(ret_toks), params=parse_params(param_toks, fi.is_glsl),
        body_start=body_start, body_end=body_end, nonblank_lines=nb,
    )
    analyze_func_shape(fn, fi.toks)
    return fn


def extract_funcs(fi: FileInfo) -> list[Func]:
    """Scan top-level tokens of `fi` and extract all function definitions."""
    toks = fi.toks
    n = len(toks)
    kws = GLSL_KEYWORDS if fi.is_glsl else C_KEYWORDS
    funcs: list[Func] = []
    depth = 0
    stmt_start = 0
    i = 0

    while i < n:
        t = toks[i]
        if t.kind == "pp":
            if depth == 0:
                stmt_start = i + 1
            i += 1
            continue
        if t.kind == "sym":
            if t.val == "{":
                depth += 1
            elif t.val == "}":
                depth = max(0, depth - 1)
                if depth == 0:
                    stmt_start = i + 1
            elif t.val == ";" and depth == 0:
                stmt_start = i + 1
            i += 1
            continue
        if depth == 0 and t.kind == "id" and t.val not in kws and i + 1 < n and toks[i + 1].val == "(":
            prev = toks[i - 1] if i > 0 else None
            if not (prev and prev.kind == "sym" and prev.val in ("(", "[[", "::", "=", ",")):
                end_p = skip_balanced(toks, i + 1, "(", ")")
                if end_p < n and toks[end_p].val == "{":
                    end_b = skip_balanced(toks, end_p, "{", "}")
                    fn = _build_func(fi, t, toks[stmt_start:i], toks[i + 2 : end_p - 1], end_p, end_b)
                    if fn is not None:
                        funcs.append(fn)
                    i = end_b
                    stmt_start = end_b
                    continue
        i += 1
    return funcs


def populate_static_usage(files: list[FileInfo]) -> None:
    """Count calls and detect address-taken uses for every `static` function per unity TU."""
    tu_occ: dict[tuple[str, str], dict[str, list[tuple[str, int, bool]]]] = defaultdict(
        lambda: defaultdict(list)
    )
    proto_locs: set[tuple[str, int, str]] = set()

    for fi in files:
        if fi.is_glsl:
            continue
        toks = fi.toks
        n = len(toks)
        mod_map = tu_occ[(fi.tree, fi.mod)]
        depth = 0
        for i, tk in enumerate(toks):
            if tk.kind == "sym":
                if tk.val == "{":
                    depth += 1
                elif tk.val == "}":
                    depth = max(0, depth - 1)
                continue
            if tk.kind != "id" or (i > 0 and toks[i - 1].val in (".", "->")):
                continue
            is_call = i + 1 < n and toks[i + 1].val == "("
            if depth == 0 and is_call:
                end_p = skip_balanced(toks, i + 1, "(", ")")
                if end_p < n and toks[end_p].val == ";":
                    proto_locs.add((fi.rel, tk.line, tk.val))
                    continue
            mod_map[tk.val].append((fi.rel, tk.line, is_call))

    for fi in files:
        if fi.is_glsl:
            continue
        mod_map = tu_occ[(fi.tree, fi.mod)]
        for fn in fi.funcs:
            if not fn.is_static:
                continue
            uses = [
                o for o in mod_map.get(fn.name, [])
                if not (o[0] == fi.rel and o[1] == fn.header_line)
                and (o[0], o[1], fn.name) not in proto_locs
            ]
            fn.addr_taken = any(not is_call for _, _, is_call in uses)
            calls = [(r, ln) for r, ln, is_call in uses if is_call]
            fn.call_count = len(calls)
            if len(calls) == 1:
                fn.sole_caller = calls[0]


def _is_tag_definition(toks: list[Tok], i: int) -> bool:
    """Return True if `struct/union/enum <tag>` at `i` opens a body definition."""
    n = len(toks)
    if i + 2 >= n or toks[i + 1].kind != "id":
        return False
    if toks[i + 2].val == "{":
        return True
    if toks[i].val == "enum" and toks[i + 2].val == ":":
        j = i + 3
        while j < n and toks[j].val not in ("{", ";"):
            j += 1
        return j < n and toks[j].val == "{"
    return False


def _scan_file_symbols(fi: FileInfo, tags: set[str], idents: set[str]) -> None:
    """Record defined `struct`/`enum`/`union` tags separately from function/typedef/global idents."""
    toks = fi.toks
    n = len(toks)
    for fn in fi.funcs:
        idents.add(fn.name)
    depth = 0
    for i, tk in enumerate(toks):
        if tk.kind == "sym":
            if tk.val == "{":
                depth += 1
            elif tk.val == "}":
                depth = max(0, depth - 1)
            elif (
                depth == 0
                and tk.val in ("=", ";")
                and i > 0
                and toks[i - 1].kind == "id"
                and toks[i - 1].val not in C_KEYWORDS
            ):
                idents.add(toks[i - 1].val)
            continue
        if depth != 0 or tk.kind != "id":
            continue
        if tk.val in ("struct", "enum", "union") and _is_tag_definition(toks, i):
            tags.add(toks[i + 1].val)
        elif tk.val == "typedef":
            j = i + 1
            last_id = ""
            d2 = 0
            while j < n and not (toks[j].val == ";" and d2 == 0):
                if toks[j].val in ("{", "("):
                    d2 += 1
                elif toks[j].val in ("}", ")"):
                    d2 = max(0, d2 - 1)
                elif toks[j].kind == "id" and d2 == 0 and toks[j].val not in C_KEYWORDS:
                    last_id = toks[j].val
                j += 1
            if last_id:
                idents.add(last_id)


def build_module_symbols(files: list[FileInfo]) -> ModuleSyms:
    """Collect defined tag and identifier symbols per `src/` module for layering analysis."""
    syms = ModuleSyms()
    for fi in files:
        if fi.tree == "src" and not fi.is_glsl:
            _scan_file_symbols(fi, syms.tags[fi.mod], syms.idents[fi.mod])
    return syms


# -----------------------------------------------------------------------------
# tier 1 detectors (size, nesting, params, wrappers, comments, re-entrancy)
# -----------------------------------------------------------------------------


def _check_shared_params(fi: FileInfo) -> list[Finding]:
    """Flag clusters of sibling `static` helpers sharing >= SHARED_PARAM_MIN non-test_loc params."""
    statics = [
        fn for fn in fi.funcs
        if fn.is_static
        and len(fn.params) >= SHARED_PARAM_MIN
        and not (fn.nonblank_lines <= SHARED_PARAM_WRAPPER_LINES and fn.nesting == 0)
    ]
    if len(statics) < 2:
        return []
    param_sets = [
        frozenset((p.type_norm, p.name) for p in fn.params if p.name and p.type_norm != "struct test_loc")
        for fn in statics
    ]
    groups: dict[frozenset[tuple[str, str]], set[str]] = defaultdict(set)
    for a in range(len(statics)):
        for b in range(a + 1, len(statics)):
            shared = param_sets[a] & param_sets[b]
            if len(shared) >= SHARED_PARAM_MIN:
                groups[shared].add(statics[a].name)
                groups[shared].add(statics[b].name)

    fn_by_name = {fn.name: fn for fn in statics}
    findings: list[Finding] = []
    reported: set[str] = set()
    for shared, names in sorted(groups.items(), key=lambda kv: (-len(kv[1]), -len(kv[0]))):
        if len(names & reported) * 2 >= len(names):
            continue
        max_total = max(len(fn_by_name[nm].params) for nm in names)
        if len(shared) < SHARED_PARAM_MIN + 1 and max_total < SHARED_PARAM_CLUSTER_MAX_PARAMS:
            continue
        reported.update(names)
        ordered = sorted(names, key=lambda nm: fn_by_name[nm].header_line)
        pnames = ", ".join(sorted(nm for _, nm in shared))
        sites = tuple((f"{fi.rel}:{fn_by_name[nm].header_line}", f"{nm}()") for nm in ordered[:5])
        findings.append(Finding(
            fi.tree, "shared_params", len(names) * 10 + len(shared),
            f"{len(names)} fns x {len(shared)} params",
            f"{fi.rel}:{fn_by_name[ordered[0]].header_line}",
            f"({pnames})",
            frozenset({fi.rel}),
            sites=sites,
            extra=max(0, len(ordered) - 5),
        ))
    return findings


def run_size_nesting_params(files: list[FileInfo], rules: frozenset[str]) -> list[Finding]:
    """Check file length, function length, nesting depth, flat param count, and shared params."""
    findings: list[Finding] = []
    for fi in files:
        fset = frozenset({fi.rel})
        if "file_size" in rules and fi.tree != "test" and fi.rel.endswith(".c"):
            if len(fi.lines) > FILE_MAX_LINES:
                findings.append(Finding(
                    fi.tree, "file_size", len(fi.lines), f"{len(fi.lines)}L",
                    f"{fi.rel}:1", f"(limit ~{FILE_MAX_LINES}L)", fset,
                ))
        for fn in fi.funcs:
            body_lines = fn.end_line - fn.start_line + 1
            is_test_case = fi.tree == "test" and fn.name.startswith("t_")
            if (
                "func_size" in rules
                and body_lines > FUNC_MAX_LINES
                and fn.nesting > 0
                and not fn.is_switch_dispatch
                and not fn.is_ui_layout
                and not is_test_case
                and not (fi.tree == "test" and fn.nesting <= 1 and body_lines <= FUNC_TEST_FLAT_MAX_LINES)
            ):
                findings.append(Finding(
                    fi.tree, "func_size", body_lines, f"{body_lines:3d}L  d={fn.nesting}",
                    f"{fi.rel}:{fn.header_line}", f"{fn.name}()", fset,
                ))
            if "nesting" in rules and (
                fn.nesting > FUNC_MAX_NESTING + 1
                or (not is_test_case and fn.nesting > FUNC_MAX_NESTING and body_lines >= NESTING_D4_MIN_LINES)
            ):
                findings.append(Finding(
                    fi.tree, "nesting", fn.nesting * 1000 + body_lines,
                    f"d={fn.nesting}  {body_lines:3d}L",
                    f"{fi.rel}:{fn.header_line}", f"{fn.name}()", fset,
                ))
            if (
                "param_count" in rules
                and not fn.is_glsl
                and not (fn.is_static and fn.addr_taken)
                and len(fn.params) >= FUNC_MAX_PARAMS
            ):
                findings.append(Finding(
                    fi.tree, "param_count", len(fn.params), f"{len(fn.params):2d} params",
                    f"{fi.rel}:{fn.header_line}", f"{fn.name}()", fset,
                ))
        if "shared_params" in rules:
            findings.extend(_check_shared_params(fi))
    return findings


def run_step_comments(files: list[FileInfo]) -> list[Finding]:
    """Flag functions > STEP_COMMENT_MIN_LINES containing numbered '// 1.' / '// 2.' steps."""
    findings: list[Finding] = []
    for fi in files:
        if not fi.comments or not fi.funcs:
            continue
        fset = frozenset({fi.rel})
        for fn in fi.funcs:
            if fi.tree == "test" and fn.name.startswith("t_"):
                continue
            body_lines = fn.end_line - fn.start_line + 1
            if body_lines <= STEP_COMMENT_MIN_LINES:
                continue
            nums = {
                int(m.group(1))
                for c in fi.comments
                if fn.start_line <= c.line <= fn.end_line
                and (m := STEP_COMMENT_RE.match(c.text))
            }
            if len(nums) >= 2 and 1 in nums and 2 in nums:
                findings.append(Finding(
                    fi.tree, "step_comments", len(nums) * 100 + body_lines,
                    f"{len(nums)} steps {body_lines:3d}L",
                    f"{fi.rel}:{fn.header_line}",
                    f"{fn.name}()  steps {sorted(nums)}",
                    fset,
                ))
    return findings


def run_reentrancy_bools(files: list[FileInfo]) -> list[Finding]:
    """Flag boolean fields or locals named like re-entrancy suppression guards."""
    findings: list[Finding] = []
    for fi in files:
        toks = fi.toks
        n = len(toks)
        fset = frozenset({fi.rel})
        for i in range(n - 1):
            if toks[i].kind != "id" or toks[i].val != "bool":
                continue
            j = i + 1
            while j < n and toks[j].val not in (";", ")", "{", "}"):
                if toks[j].kind == "id" and REENTRANCY_NAME_RE.match(toks[j].val):
                    if toks[j - 1].val in ("bool", ",", "*"):
                        findings.append(Finding(
                            fi.tree, "reentrancy_bool", 1, "bool flag",
                            f"{fi.rel}:{toks[j].line}", f"bool {toks[j].val}", fset,
                        ))
                j += 1
    return findings


def _parse_dec_int(tok: Tok) -> int | None:
    """Parse a decimal integer token with optional u/U/l/L suffix, or return None."""
    if tok.kind != "num":
        return None
    m = DEC_INT_RE.match(tok.val)
    return int(m.group(1)) if m else None


def _is_stmt_boundary(body: list[Tok], i: int) -> bool:
    """Return True if `body[i]` begins a new statement or declaration."""
    if i == 0:
        return True
    prev = body[i - 1]
    return prev.val in (";", "{", "}", ":") or (prev.kind == "id" and prev.val == "else")


def _collect_local_arrays(body: list[Tok]) -> dict[str, int]:
    """Collect local fixed-size 1D C array declarations `name[N]` (`N >= 3`) in `body`."""
    arrays: dict[str, int] = {}
    n = len(body)
    st = _DeclScanState()
    for i, tk in enumerate(body):
        if tk.kind == "sym":
            st.step_sym(tk.val)
            continue
        if st.paren != 0 or st.bracket != 0 or st.attr != 0 or st.in_init or tk.kind != "id":
            continue

        # Track multi-declarator statements (e.g. `GLint a = 0, b[4] = {0};`).
        if (
            not st.in_decl
            and _is_stmt_boundary(body, i)
            and tk.val not in NON_DECL_PREV_KEYWORDS
            and i + 1 < n
        ):
            nxt = body[i + 1]
            if (nxt.kind == "id" and nxt.val not in NON_DECL_PREV_KEYWORDS) or nxt.val == "*":
                st.in_decl = True

        if (
            i > 0 and i + 4 < n
            and tk.val not in C_KEYWORDS
            and body[i + 1].val == "[" and body[i + 3].val == "]"
            and body[i + 4].val in (";", "=", ",")
        ):
            prev = body[i - 1]
            is_decl_prev = (
                (prev.kind == "id" and prev.val not in NON_DECL_PREV_KEYWORDS)
                or prev.val == "*"
                or (prev.val == "," and st.in_decl)
            )
            if is_decl_prev:
                sz = _parse_dec_int(body[i + 2])
                if sz is not None and sz >= LITERAL_ARRAY_MIN_BOUND:
                    arrays[tk.val] = sz
                    st.in_decl = True
    return arrays


def _find_for_literal_bound(cond: list[Tok]) -> tuple[str, int, str] | None:
    """Extract `(var, bound, raw_lit)` from a simple `var < N` loop condition."""
    for i in range(len(cond) - 2):
        if cond[i].kind != "id" or cond[i + 1].val != "<":
            continue
        if i > 0 and cond[i - 1].val in (".", "->"):
            continue
        bound = _parse_dec_int(cond[i + 2])
        if bound is not None and bound >= LITERAL_ARRAY_MIN_BOUND:
            return (cond[i].val, bound, cond[i + 2].val)
    return None


def _for_body_range(body: list[Tok], after_rparen: int) -> tuple[int, int]:
    """Return `(start, end)` token slice covering the body of a `for (...)` statement."""
    n = len(body)
    if after_rparen >= n:
        return (n, n)
    if body[after_rparen].val == "{":
        return (after_rparen, skip_balanced(body, after_rparen, "{", "}"))
    j = after_rparen
    while j < n and body[j].val != ";":
        if body[j].val == "(":
            j = skip_balanced(body, j, "(", ")")
        else:
            j += 1
    return (after_rparen, min(j + 1, n))


def _split_for_clauses(toks: list[Tok]) -> list[list[Tok]]:
    """Split a `for (...)` header into semicolon-delimited top-level clauses."""
    parts: list[list[Tok]] = [[]]
    depth = 0
    for tk in toks:
        if tk.val in ("(", "[", "{"):
            depth += 1
        elif tk.val in (")", "]", "}"):
            depth = max(0, depth - 1)
        elif tk.val == ";" and depth == 0:
            parts.append([])
            continue
        parts[-1].append(tk)
    return parts


def run_literal_array_bounds(files: list[FileInfo]) -> list[Finding]:
    """Flag `for (i = 0; i < N; ...)` loops using literal `N` on a local `arr[N]`."""
    findings: list[Finding] = []
    for fi in files:
        if fi.is_glsl:
            continue
        fset = frozenset({fi.rel})
        for fn in fi.funcs:
            body = fi.toks[fn.body_start + 1 : fn.body_end - 1]
            arrays = _collect_local_arrays(body)
            if not arrays:
                continue
            n = len(body)
            for i in range(n - 2):
                if body[i].kind != "id" or body[i].val != "for" or body[i + 1].val != "(":
                    continue
                close = skip_balanced(body, i + 1, "(", ")")
                clauses = _split_for_clauses(body[i + 2 : close - 1])
                if len(clauses) != 3:
                    continue
                parsed = _find_for_literal_bound(clauses[1])
                if parsed is None:
                    continue
                var, bound, raw_lit = parsed
                b0, b1 = _for_body_range(body, close)
                matched = sorted({
                    body[k].val
                    for k in range(b0, max(b0, b1 - 3))
                    if body[k].kind == "id"
                    and arrays.get(body[k].val) == bound
                    and body[k + 1].val == "["
                    and body[k + 2].kind == "id"
                    and body[k + 2].val == var
                    and body[k + 3].val == "]"
                })
                if matched:
                    arr_name = matched[0]
                    findings.append(Finding(
                        fi.tree, "literal_array_bound", bound, f"lit {raw_lit}",
                        f"{fi.rel}:{body[i].line}",
                        f"{fn.name}(): for ({var} < {raw_lit}) indexes {arr_name}[{bound}] — prefer array_len({arr_name})",
                        fset,
                    ))
    return findings


def _span_lines(toks: list[Tok], a: int, b: int) -> int:
    """Return inclusive line count covered by token slice `toks[a:b]`."""
    if a >= b:
        return 0
    return toks[b - 1].line - toks[a].line + 1


def _has_ctrl_flow(toks: list[Tok], a: int, b: int) -> bool:
    """Return True if `toks[a:b]` contains nested control-flow keywords."""
    return any(toks[k].kind == "id" and toks[k].val in CTRL_KEYWORDS for k in range(a, b))


def _skip_stmt(toks: list[Tok], i: int, end: int) -> int:
    """Return index just past one C/GLSL statement starting at `i` within `toks[:end]`."""
    if i >= end:
        return end
    tk = toks[i]
    if tk.val == "{":
        return min(skip_balanced(toks, i, "{", "}"), end)
    if tk.kind == "id" and tk.val in ("if", "for", "while", "switch"):
        if i + 1 < end and toks[i + 1].val == "(":
            j = min(skip_balanced(toks, i + 1, "(", ")"), end)
            j = _skip_stmt(toks, j, end)
            if tk.val == "if" and j < end and toks[j].kind == "id" and toks[j].val == "else":
                j = _skip_stmt(toks, j + 1, end)
            return j
    if tk.kind == "id" and tk.val == "do":
        j = _skip_stmt(toks, i + 1, end)
        if j < end and toks[j].kind == "id" and toks[j].val == "while":
            j += 1
            if j < end and toks[j].val == "(":
                j = min(skip_balanced(toks, j, "(", ")"), end)
            if j < end and toks[j].val == ";":
                j += 1
        return j
    if tk.kind == "id" and tk.val in ("case", "default"):
        j = i + 1
        while j < end and toks[j].val != ":":
            j += 1
        return min(j + 1, end)
    j = i
    while j < end:
        v = toks[j].val
        if v == ";":
            return j + 1
        if v in ("(", "[", "{"):
            close = {"(": ")", "[": "]", "{": "}"}[v]
            j = min(skip_balanced(toks, j, v, close), end)
            continue
        if v == ":" and j == i + 1 and toks[i].kind == "id":
            return j + 1
        j += 1
    return end


def _block_stmts(toks: list[Tok], a: int, b: int) -> list[tuple[int, int]]:
    """Split top-level statements inside `toks[a:b]` into `(start, end)` ranges."""
    stmts: list[tuple[int, int]] = []
    i = a
    while i < b:
        if toks[i].val == ";":
            i += 1
            continue
        nxt = _skip_stmt(toks, i, b)
        if nxt <= i:
            break
        stmts.append((i, nxt))
        i = nxt
    return stmts


def _stmt_ends_with_jump(toks: list[Tok], a: int, b: int) -> bool:
    """Return True if statement `toks[a:b]` terminates unconditionally in a jump."""
    if a >= b:
        return False
    if toks[a].kind == "id" and toks[a].val in JUMP_KEYWORDS:
        return True
    if toks[a].val == "{" and toks[b - 1].val == "}":
        inner = _block_stmts(toks, a + 1, b - 1)
        return bool(inner) and _stmt_ends_with_jump(toks, inner[-1][0], inner[-1][1])
    return False


def _parse_if_stmt(toks: list[Tok], a: int, b: int) -> tuple[int, int, int, int] | None:
    """Parse `if (...) <then> [else <els>]` into `(then_a, then_b, else_a, else_b)`."""
    if a + 2 >= b or toks[a].kind != "id" or toks[a].val != "if" or toks[a + 1].val != "(":
        return None
    then_a = min(skip_balanced(toks, a + 1, "(", ")"), b)
    if then_a >= b:
        return None
    then_b = _skip_stmt(toks, then_a, b)
    if then_b < b and toks[then_b].kind == "id" and toks[then_b].val == "else":
        else_a = then_b + 1
        if else_a < b:
            return (then_a, then_b, else_a, b)
    return (then_a, then_b, -1, -1)


def _scan_early_return_block(
    fi: FileInfo,
    fn: Func,
    toks: list[Tok],
    a: int,
    b: int,
    *,
    is_void_root: bool,
    is_loop_body: bool,
    out: list[Finding],
) -> None:
    """Inspect statements in `toks[a:b]` for early-return and guard-inversion smells."""
    stmts = _block_stmts(toks, a, b)
    if not stmts:
        return
    fset = frozenset({fi.rel})

    for idx, (sa, sb) in enumerate(stmts):
        is_last = idx == len(stmts) - 1
        tk = toks[sa]

        if tk.kind == "id" and tk.val == "if":
            parsed = _parse_if_stmt(toks, sa, sb)
            if parsed is None:
                continue
            ta, tb, ea, eb = parsed
            has_else = ea >= 0

            # 1) Redundant `else { ... }` after a `then` branch ending in return/continue/break.
            if (
                has_else
                and toks[ea].val == "{"
                and _stmt_ends_with_jump(toks, ta, tb)
                and _span_lines(toks, ea, eb) >= EARLY_RETURN_ELSE_MIN_LINES
            ):
                el = _span_lines(toks, ea, eb)
                out.append(Finding(
                    fi.tree, "early_return", float(el + 20), f"else {el}L",
                    f"{fi.rel}:{toks[ea - 1].line}",
                    f"{fn.name}(): redundant else after return/continue/break — un-indent",
                    fset,
                ))

            # 2) Large trailing guard `if (cond) { ... }` with no `else` in void fn or loop.
            elif not has_else and is_last and toks[ta].val == "{":
                tl = _span_lines(toks, ta, tb)
                nested = _has_ctrl_flow(toks, ta + 1, tb - 1)
                if is_void_root and tl >= EARLY_RETURN_GUARD_MIN_LINES:
                    out.append(Finding(
                        fi.tree, "early_return", float(tl + (10 if nested else 0)), f"guard {tl}L",
                        f"{fi.rel}:{tk.line}",
                        f"{fn.name}(): trailing if ({tl}L) — invert to early return",
                        fset,
                    ))
                elif is_loop_body and tl >= EARLY_RETURN_LOOP_GUARD_MIN_LINES and nested:
                    out.append(Finding(
                        fi.tree, "early_return", float(tl), f"loop-if {tl}L",
                        f"{fi.rel}:{tk.line}",
                        f"{fn.name}(): trailing loop if ({tl}L) — invert to continue",
                        fset,
                    ))

            # 3) Terminal asymmetric `if (short) ... else { long nested }` in a void function.
            elif has_else and is_last and is_void_root and toks[ea].val == "{":
                tl = _span_lines(toks, ta, tb)
                el = _span_lines(toks, ea, eb)
                if (
                    tl <= EARLY_RETURN_SHORT_MAX_LINES
                    and el >= EARLY_RETURN_GUARD_MIN_LINES
                    and _has_ctrl_flow(toks, ea + 1, eb - 1)
                ):
                    out.append(Finding(
                        fi.tree, "early_return", float(el), f"asym-else {el}L",
                        f"{fi.rel}:{tk.line}",
                        f"{fn.name}(): terminal short if ({tl}L) / nested else ({el}L) — return early",
                        fset,
                    ))

            # Recurse into braced `then` / `else` blocks for inner loops and else-after-return.
            if toks[ta].val == "{":
                _scan_early_return_block(
                    fi, fn, toks, ta + 1, tb - 1,
                    is_void_root=False, is_loop_body=False, out=out,
                )
            if has_else and toks[ea].val == "{":
                _scan_early_return_block(
                    fi, fn, toks, ea + 1, eb - 1,
                    is_void_root=False, is_loop_body=False, out=out,
                )
            continue

        if tk.kind == "id" and tk.val in ("for", "while") and sa + 1 < sb and toks[sa + 1].val == "(":
            body_a = min(skip_balanced(toks, sa + 1, "(", ")"), sb)
            if body_a < sb and toks[body_a].val == "{":
                _scan_early_return_block(
                    fi, fn, toks, body_a + 1, sb - 1,
                    is_void_root=False, is_loop_body=True, out=out,
                )


def run_early_returns(files: list[FileInfo]) -> list[Finding]:
    """Flag redundant else-after-return, large trailing guard ifs, and terminal asymmetric if/else."""
    findings: list[Finding] = []
    for fi in files:
        for fn in fi.funcs:
            if fn.name.startswith("t_") or fn.is_ui_layout:
                continue
            _scan_early_return_block(
                fi, fn, fi.toks, fn.body_start + 1, fn.body_end - 1,
                is_void_root=(fn.ret_norm == "void"),
                is_loop_body=False,
                out=findings,
            )
    return findings


def _func_body_sig(toks: list[Tok], fn: Func) -> tuple[frozenset[str], frozenset[str]]:
    """Extract semantic body tokens (callees & fields; fallback to ops for pure math) and direct callees."""
    body = toks[fn.body_start + 1 : fn.body_end - 1]
    n = len(body)
    sem: set[str] = set()
    ops: set[str] = set()
    callees: set[str] = set()
    for i, tk in enumerate(body):
        if tk.kind == "id":
            if i + 1 < n and body[i + 1].val == "(":
                sem.add("@" + tk.val)
                callees.add(tk.val)
            elif i > 0 and body[i - 1].val in (".", "->"):
                sem.add("." + tk.val)
            elif tk.val in C_KEYWORDS:
                ops.add(tk.val)
        elif tk.kind == "sym" and tk.val not in ("(", ")", "{", "}", ";", ",", "."):
            ops.add(tk.val)
    return frozenset(sem if len(sem) >= 2 else (sem | ops)), frozenset(callees)


def _cluster_max_jaccard(
    fns: list[Func], sigs: dict[tuple[str, str], tuple[frozenset[str], frozenset[str]]],
) -> float:
    """Return max body-token Jaccard similarity across cross-file pairs in `fns`."""
    best = 0.0
    for i in range(len(fns)):
        bi = sigs[(fns[i].rel, fns[i].name)][0]
        if not bi:
            continue
        for j in range(i + 1, len(fns)):
            if fns[i].rel == fns[j].rel:
                continue
            bj = sigs[(fns[j].rel, fns[j].name)][0]
            if not bj:
                continue
            sim = len(bi & bj) / len(bi | bj)
            if sim > best:
                best = sim
    return best


def run_static_clusters(files: list[FileInfo]) -> list[Finding]:
    """Group non-callback `static` helpers across files by suffix, signature, and body similarity."""
    body_sigs: dict[tuple[str, str], tuple[frozenset[str], frozenset[str]]] = {}
    for fi in files:
        if fi.is_glsl or fi.rel.endswith(".h"):
            continue
        for fn in fi.funcs:
            if fn.is_static and not fn.is_inline and not fn.addr_taken and not fn.name.startswith("t_"):
                body_sigs[(fi.rel, fn.name)] = _func_body_sig(fi.toks, fn)

    findings: list[Finding] = []
    for tree in ("src", "test"):
        by_key: dict[tuple[str, tuple[str, ...], str], list[Func]] = defaultdict(list)
        for fi in files:
            if fi.tree != tree or fi.is_glsl or fi.rel.endswith(".h"):
                continue
            for fn in fi.funcs:
                if not fn.is_static or fn.is_inline or fn.addr_taken or fn.name.startswith("t_"):
                    continue
                parts = fn.name.split("_")
                if len(parts) < 2:
                    continue
                cands: list[str] = []
                if len(parts) >= 3 and (parts[-1] not in GENERIC_SUFFIXES or parts[-2] not in GENERIC_SUFFIXES):
                    cands.append(f"{parts[-2]}_{parts[-1]}")
                if len(parts[-1]) >= 4 and parts[-1] not in GENERIC_SUFFIXES:
                    cands.append(parts[-1])
                param_sig = tuple(p.type_norm for p in fn.params)
                for suf in cands:
                    by_key[(suf, param_sig, fn.ret_norm)].append(fn)

        seen_sets: list[set[tuple[str, str]]] = []
        items = sorted(by_key.items(), key=lambda kv: (-len(kv[1]), -len(kv[0][0]), kv[0][0]))
        for (suf, param_sig, ret), raw_fns in items:
            # Drop thin wrappers that directly call another member of the same cluster.
            names_in_cluster = {f.name for f in raw_fns}
            fns = [
                f for f in raw_fns
                if not (body_sigs[(f.rel, f.name)][1] & (names_in_cluster - {f.name}))
            ]
            unique_files = frozenset(f.rel for f in fns)
            if len(unique_files) < 2:
                continue
            fn_ids = {(f.rel, f.name) for f in fns}
            if any(fn_ids.issubset(s) for s in seen_sets):
                continue
            unique_mods = {f.mod for f in fns}
            if len(unique_mods) == 1 and len(param_sig) <= 1:
                continue
            if _cluster_max_jaccard(fns, body_sigs) < STATIC_CLUSTER_MIN_JACCARD:
                continue
            seen_sets.append(fn_ids)
            score = len(unique_mods) * 100 + len(unique_files) * 10 + len(suf)
            sig = f"{ret}({', '.join(param_sig) or 'void'})"
            ordered = sorted(fns, key=lambda f: (f.rel, f.header_line))
            sites = tuple((f"{f.rel}:{f.header_line}", f"{f.name}()") for f in ordered[:5])
            findings.append(Finding(
                tree, "static_cluster", score,
                f"_{suf} [{len(unique_files)}f/{len(unique_mods)}m]",
                f"{ordered[0].rel}:{ordered[0].header_line}",
                sig,
                unique_files,
                sites=sites,
                extra=max(0, len(ordered) - 5),
            ))
    return findings


def _is_passthrough_body(body: list[Tok]) -> bool:
    """Return True if `body` is strictly `[return] callee(simple_args...);` with no outer ops."""
    if not body or body[-1].kind != "sym" or body[-1].val != ";":
        return False
    idx = 1 if (body[0].kind == "id" and body[0].val == "return") else 0
    if idx + 3 >= len(body):
        return False
    if body[idx].kind != "id" or body[idx].val in C_KEYWORDS:
        return False
    if body[idx + 1].kind != "sym" or body[idx + 1].val != "(":
        return False
    end_p = skip_balanced(body, idx + 1, "(", ")")
    if end_p != len(body) - 1:
        return False
    args = body[idx + 2 : end_p - 1]
    return not any(tk.kind == "sym" and tk.val in PASSTHROUGH_DISALLOWED_OPS for tk in args)


def run_passthrough_wrappers(files: list[FileInfo]) -> list[Finding]:
    """Flag 1-call `static` pass-through wrappers called once in the same file."""
    findings: list[Finding] = []
    for fi in files:
        if fi.is_glsl or fi.rel.endswith(".h"):
            continue
        for fn in fi.funcs:
            if not fn.is_static or fn.is_inline or fn.addr_taken or fn.name.startswith("t_"):
                continue
            if fn.name.endswith(PASSTHROUGH_SKIP_SUFFIXES) or fn.call_count != 1 or fn.sole_caller is None:
                continue
            use_rel, use_line = fn.sole_caller
            if use_rel != fi.rel:
                continue
            body = fi.toks[fn.body_start + 1 : fn.body_end - 1]
            if fn.nonblank_lines > PASSTHROUGH_MAX_LINES or len(body) > PASSTHROUGH_MAX_TOKS:
                continue
            if not _is_passthrough_body(body):
                continue
            findings.append(Finding(
                fi.tree, "passthrough", fn.nonblank_lines,
                f"{fn.nonblank_lines}L -> :{use_line}",
                f"{fi.rel}:{fn.header_line}",
                f"{fn.name}()",
                frozenset({fi.rel}),
            ))
    return findings


# -----------------------------------------------------------------------------
# tier 2 detectors (layering / hoisting & token-shingle clones)
# -----------------------------------------------------------------------------


def _collect_func_refs(toks: list[Tok], fn: Func) -> tuple[set[str], set[str]]:
    """Extract referenced `(tag_names, ident_names)` from a function's header and body."""
    tags: set[str] = set()
    idents: set[str] = set()

    def scan_slice(slice_toks: list[Tok]) -> None:
        for k, tk in enumerate(slice_toks):
            if tk.kind != "id" or tk.val in C_KEYWORDS or tk.val in STD_TYPES:
                continue
            prev = slice_toks[k - 1] if k > 0 else None
            if prev and prev.kind == "sym" and prev.val in (".", "->"):
                continue
            if prev and prev.kind == "id" and prev.val in ("struct", "enum", "union"):
                tags.add(tk.val)
            else:
                idents.add(tk.val)

    # Scan return/param header slice right before `{` as well as the body
    hdr_start = max(0, fn.body_start - 1)
    while hdr_start > 0 and toks[hdr_start].line >= fn.header_line - 2:
        if toks[hdr_start].kind == "sym" and toks[hdr_start].val in (";", "}"):
            hdr_start += 1
            break
        hdr_start -= 1
    scan_slice(toks[hdr_start : fn.body_start])
    scan_slice(toks[fn.body_start + 1 : fn.body_end - 1])
    idents.discard(fn.name)
    return tags, idents


def run_layering(files: list[FileInfo], syms: ModuleSyms) -> list[Finding]:
    """Flag >= 15-line `static` helpers in higher modules touching only lower-layer symbols."""
    lower_tags: set[str] = set().union(*(syms.tags.get(m, set()) for m in LOWER_MODS))
    lower_idents: set[str] = set().union(*(syms.idents.get(m, set()) for m in LOWER_MODS))
    higher_tags: set[str] = set().union(*(syms.tags.get(m, set()) - lower_tags for m in HIGHER_MODS))
    higher_idents: set[str] = set().union(*(syms.idents.get(m, set()) - lower_idents for m in HIGHER_MODS))
    findings: list[Finding] = []

    for fi in files:
        if fi.tree != "src" or fi.is_glsl or fi.mod not in HIGHER_MODS:
            continue
        fset = frozenset({fi.rel})
        for fn in fi.funcs:
            if not fn.is_static or fn.addr_taken or fn.nonblank_lines < LAYERING_MIN_LINES:
                continue
            if fn.call_count <= 1 and fn.nonblank_lines < LAYERING_SINGLE_CALL_MIN_LINES:
                continue
            fn_tags, fn_idents = _collect_func_refs(fi.toks, fn)
            if (
                (fn_tags & higher_tags)
                or (fn_idents & higher_idents)
                or any(s.startswith(HIGHER_PREFIXES) for s in fn_tags | fn_idents)
            ):
                continue
            lower_hits = sorted((fn_tags & lower_tags) | (fn_idents & lower_idents))
            touched_lower = [
                m for m in ("geom", "engine", "utils")
                if (fn_tags & syms.tags.get(m, set())) or (fn_idents & syms.idents.get(m, set()))
            ]
            if not touched_lower:
                continue
            findings.append(Finding(
                fi.tree, "layering", fn.call_count * 100 + fn.nonblank_lines * 10 + len(lower_hits),
                f"{fn.nonblank_lines:2d}L [{', '.join(touched_lower)}]",
                f"{fi.rel}:{fn.header_line}",
                f"{fn.name}()  calls={fn.call_count} ({', '.join(lower_hits[:4])})",
                fset,
            ))
    return findings


def _build_clone_streams(files: list[FileInfo], tree: str, vocab: _CloneVocab) -> list[_CloneStream]:
    """Encode non-boilerplate function bodies in `tree` into fixed (>0) and var (<0) integer codes."""
    streams: list[_CloneStream] = []
    for fi in files:
        if fi.tree != tree:
            continue
        kws = GLSL_KEYWORDS if fi.is_glsl else C_KEYWORDS
        toks = fi.toks
        for fn in fi.funcs:
            if fn.is_ui_layout or fn.is_switch_dispatch:
                continue
            body = toks[fn.body_start + 1 : fn.body_end - 1]
            if len(body) < CLONE_MIN_SPAN:
                continue
            codes: list[int] = []
            lines: list[int] = []
            vids: dict[str, int] = {}
            bn = len(body)
            for idx, tk in enumerate(body):
                if tk.kind == "pp":
                    continue
                if tk.kind == "id":
                    if tk.val in kws or tk.val in STD_TYPES:
                        codes.append(vocab.intern(tk.val, is_ctrl=tk.val in CLONE_LOGIC_KEYWORDS))
                    elif idx + 1 < bn and body[idx + 1].val == "(":
                        is_trivial = tk.val in CLONE_TRIVIAL_CALLEES or (
                            tree == "test" and tk.val.startswith(CLONE_TEST_TRIVIAL_PREFIXES)
                        )
                        codes.append(vocab.intern("@" + tk.val, is_callee=not is_trivial))
                    elif idx > 0 and body[idx - 1].val in (".", "->"):
                        codes.append(vocab.intern("." + tk.val))
                    else:
                        vid = vids.get(tk.val)
                        if vid is None:
                            vid = -(len(vids) + 1)
                            vids[tk.val] = vid
                        codes.append(vid)
                elif tk.kind == "str":
                    codes.append(vocab.intern("$S"))
                else:
                    codes.append(vocab.intern(tk.val))
                lines.append(tk.line)
            if len(codes) >= CLONE_MIN_SPAN:
                streams.append(_CloneStream(fn, codes, lines))
    return streams


def _index_shingles(streams: list[_CloneStream]) -> dict[int, list[tuple[int, int]]]:
    """Hash stride-sampled positional alpha-renamed K-token windows across `streams`."""
    buckets: dict[int, list[tuple[int, int]]] = defaultdict(list)
    for s_idx, st in enumerate(streams):
        codes = st.codes
        for pos in range(0, len(codes) - CLONE_WINDOW + 1, CLONE_STRIDE):
            vmap: dict[int, int] = {}
            nxt = -1
            norm: list[int] = []
            for c in codes[pos : pos + CLONE_WINDOW]:
                if c < 0:
                    m = vmap.get(c)
                    if m is None:
                        m = nxt
                        vmap[c] = m
                        nxt -= 1
                    norm.append(m)
                else:
                    norm.append(c)
            buckets[hash(tuple(norm))].append((s_idx, pos))
    return buckets


def _match_tok_pair(xa: int, xb: int, ab: dict[int, int], ba: dict[int, int]) -> bool:
    """Check and update an alpha-equivalence bijection for a single aligned token pair."""
    if xa > 0 or xb > 0:
        return xa == xb
    ma = ab.get(xa)
    mb = ba.get(xb)
    if ma is None and mb is None:
        ab[xa] = xb
        ba[xb] = xa
        return True
    return ma == xb and mb == xa


def _extend_alpha_span(
    ca: list[int], cb: list[int], sa: int, sb: int, pa: int, pb: int,
) -> _CloneEdge | None:
    """Verify a seed window bijection and extend backward/forward to its maximal alpha-equivalent span."""
    ab: dict[int, int] = {}
    ba: dict[int, int] = {}
    for d in range(CLONE_WINDOW):
        if not _match_tok_pair(ca[pa + d], cb[pb + d], ab, ba):
            return None

    s_a, s_b = pa, pb
    while s_a > 0 and s_b > 0 and _match_tok_pair(ca[s_a - 1], cb[s_b - 1], ab, ba):
        s_a -= 1
        s_b -= 1

    e_a, e_b = pa + CLONE_WINDOW, pb + CLONE_WINDOW
    la, lb = len(ca), len(cb)
    while e_a < la and e_b < lb:
        if sa == sb and e_a >= s_b:
            break
        if not _match_tok_pair(ca[e_a], cb[e_b], ab, ba):
            break
        e_a += 1
        e_b += 1

    span = e_a - s_a
    return _CloneEdge(span, sa, s_a, sb, s_b) if span >= CLONE_MIN_SPAN else None


def _has_clone_logic(codes: list[int], start: int, span: int, vocab: _CloneVocab) -> bool:
    """Return True if a clone slice has control flow or >= 2 distinct non-trivial callees."""
    callees: set[int] = set()
    for c in codes[start : start + span]:
        if c in vocab.ctrl_ids:
            return True
        if c in vocab.callee_ids:
            callees.add(c)
            if len(callees) >= 2:
                return True
    return False


def _collect_clone_edges(
    streams: list[_CloneStream], buckets: dict[int, list[tuple[int, int]]], vocab: _CloneVocab,
) -> list[_CloneEdge]:
    """Expand seed hash collisions into deduplicated maximal clone edges."""
    checked_diags: set[tuple[int, int, int]] = set()
    raw: list[_CloneEdge] = []

    for occs in buckets.values():
        if len(occs) < 2 or len(occs) > CLONE_MAX_BUCKET:
            continue
        for ai in range(len(occs)):
            sa, pa = occs[ai]
            for bi in range(ai + 1, len(occs)):
                sb, pb = occs[bi]
                if sa == sb and abs(pb - pa) < CLONE_MIN_SPAN:
                    continue
                if (sa, pa) > (sb, pb):
                    sa2, pa2, sb2, pb2 = sb, pb, sa, pa
                else:
                    sa2, pa2, sb2, pb2 = sa, pa, sb, pb
                diag = (sa2, sb2, pb2 - pa2)
                if diag in checked_diags:
                    continue
                checked_diags.add(diag)
                edge = _extend_alpha_span(streams[sa2].codes, streams[sb2].codes, sa2, sb2, pa2, pb2)
                if edge is not None:
                    raw.append(edge)

    raw.sort(key=lambda e: -e.span)
    used: list[tuple[int, int, int, int, int, int]] = []
    clean: list[_CloneEdge] = []
    for e in raw:
        fa, fb = streams[e.sa].fn, streams[e.sb].fn
        both_tc = (
            fa.tree == "test" and fa.name.startswith("t_") and fb.name.startswith("t_")
        )
        min_span = CLONE_TEST_CASE_MIN_SPAN if both_tc else CLONE_MIN_SPAN
        min_lines = CLONE_TEST_CASE_MIN_LINES if both_tc else CLONE_MIN_LINES
        if e.span < min_span:
            continue
        la0, la1 = streams[e.sa].lines[e.pa], streams[e.sa].lines[e.pa + e.span - 1]
        lb0, lb1 = streams[e.sb].lines[e.pb], streams[e.sb].lines[e.pb + e.span - 1]
        if (la1 - la0 + 1) < min_lines or (lb1 - lb0 + 1) < min_lines:
            continue
        if not _has_clone_logic(streams[e.sa].codes, e.pa, e.span, vocab):
            continue
        if any(
            usa == e.sa and usb == e.sb
            and not (e.pa + e.span <= upa or e.pa >= uea)
            and not (e.pb + e.span <= upb or e.pb >= ueb)
            for usa, upa, uea, usb, upb, ueb in used
        ):
            continue
        used.append((e.sa, e.pa, e.pa + e.span, e.sb, e.pb, e.pb + e.span))
        clean.append(e)
    return clean


def _dedup_cluster_members(members: list[tuple[int, int, int]]) -> list[tuple[int, int, int]]:
    """Drop overlapping spans within the same function inside a single clone cluster."""
    out: list[tuple[int, int, int]] = []
    by_fn: dict[int, list[tuple[int, int]]] = defaultdict(list)
    for s_idx, p0, p1 in sorted(members, key=lambda m: (m[0], -(m[2] - m[1]), m[1])):
        if any(not (p1 <= q0 or p0 >= q1) for q0, q1 in by_fn[s_idx]):
            continue
        by_fn[s_idx].append((p0, p1))
        out.append((s_idx, p0, p1))
    return out


def _emit_clone_clusters(
    tree: str, streams: list[_CloneStream], edges: list[_CloneEdge],
) -> list[Finding]:
    """Merge transitive pairwise clone edges into N-way findings via union-find."""
    nodes: list[tuple[int, int, int]] = []
    parent: list[int] = []

    def find(x: int) -> int:
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def intern(s_idx: int, start: int, end: int) -> int:
        for idx, (ns, n0, n1) in enumerate(nodes):
            if ns == s_idx:
                ov = min(end, n1) - max(start, n0)
                if ov > 0 and ov >= CLONE_OVERLAP_RATIO * min(end - start, n1 - n0):
                    return idx
        idx = len(nodes)
        nodes.append((s_idx, start, end))
        parent.append(idx)
        return idx

    for e in edges:
        ra = find(intern(e.sa, e.pa, e.pa + e.span))
        rb = find(intern(e.sb, e.pb, e.pb + e.span))
        if ra != rb:
            parent[rb] = ra

    clusters: dict[int, list[tuple[int, int, int]]] = defaultdict(list)
    for idx, nd in enumerate(nodes):
        clusters[find(idx)].append(nd)

    findings: list[Finding] = []
    for raw_members in clusters.values():
        members = _dedup_cluster_members(raw_members)
        if len(members) < 2:
            continue
        members.sort(key=lambda m: (streams[m[0]].fn.rel, streams[m[0]].lines[m[1]]))
        avg_span = sum(m[2] - m[1] for m in members) // len(members)
        distinct_fns = {m[0] for m in members}
        distinct_files = frozenset(streams[m[0]].fn.rel for m in members)
        kind = "intra-fn" if len(distinct_fns) == 1 else ("same-file" if len(distinct_files) == 1 else "cross-file")
        sites = tuple(
            (f"{streams[s].fn.rel}:{streams[s].lines[p0]}-{streams[s].lines[p1 - 1]}", f"{streams[s].fn.name}()")
            for s, p0, p1 in members[:5]
        )
        s0, p0, p1 = members[0]
        f0 = streams[s0].fn
        l0, l1 = streams[s0].lines[p0], streams[s0].lines[p1 - 1]
        findings.append(Finding(
            tree, "clones", round(avg_span * (1.0 + 0.5 * math.log2(len(members)))),
            f"{len(members)}x {avg_span:3d} toks ({l1 - l0 + 1}L, {kind})",
            f"{f0.rel}:{l0}-{l1}",
            "",
            distinct_files,
            sites=sites,
            extra=max(0, len(members) - 5),
        ))
    return findings


def run_clones(files: list[FileInfo]) -> list[Finding]:
    """Detect alpha-equivalent token-shingle duplicate blocks within each tree partition."""
    vocab = _CloneVocab()
    findings: list[Finding] = []
    for tree in ("src", "test"):
        streams = _build_clone_streams(files, tree, vocab)
        if not streams:
            continue
        buckets = _index_shingles(streams)
        edges = _collect_clone_edges(streams, buckets, vocab)
        findings.extend(_emit_clone_clusters(tree, streams, edges))
    return findings


# -----------------------------------------------------------------------------
# dead_api, dead_field & gpu_perf_scope detectors (backed by csym.py)
# -----------------------------------------------------------------------------


def _run_dead_api(idx: SymIndex) -> list[Finding]:
    """Flag non-static header APIs with zero references across src/test/bench."""
    findings: list[Finding] = []
    for name, dlist in sorted(idx.decls.items()):
        if name == "main" or name.startswith("_"):
            continue
        hdr_decls = [
            d for d in dlist
            if d.kind == "func_decl" and not d.is_static and d.file.startswith("src/")
        ]
        if not hdr_decls or idx.ident_refs.get(name):
            continue
        decl_files = {d.file for d in dlist if d.kind in ("func_decl", "func_def")}
        d0 = hdr_decls[0]
        findings.append(Finding(
            "src", "dead_api", 100.0, "0 callers",
            f"{d0.file}:{d0.line}",
            f"{name}() declared in header has zero references across src/test/bench",
            frozenset(decl_files),
        ))
    return findings


def _run_dead_fields(idx: SymIndex) -> list[Finding]:
    """Flag internal struct fields that are written but never read."""
    findings: list[Finding] = []
    seen_fields: set[tuple[str, str, int]] = set()
    for sname, sdefs in sorted(idx.structs.items()):
        if sname.startswith("gpu_") or sname.endswith("_vert"):
            continue
        for sd in sdefs:
            if sd.is_glsl or not sd.file.startswith("src/"):
                continue
            # Restrict to internal headers (`internal.h`, `types.h`) and `.c` files
            # so public option structs with unused optional fields stay noise-free.
            if sd.file.endswith(".h") and not sd.file.endswith(("/internal.h", "/types.h")):
                continue
            sub_parents = {
                f.struct_name.rsplit(".", 1)[-1]
                for f in sd.fields if "." in f.struct_name
            }
            for fld in sd.fields:
                key = (fld.file, fld.name, fld.line)
                if fld.name.startswith("_") or fld.name in sub_parents or key in seen_fields:
                    continue
                seen_fields.add(key)
                refs = idx.field_refs.get(fld.name, ())
                rds = sum(1 for r in refs if not r.is_write)
                wrs = sum(1 for r in refs if r.is_write)
                if wrs > 0 and rds == 0:
                    findings.append(Finding(
                        "src", "dead_field", 60.0 + wrs, f"write-only ({wrs}w/0r)",
                        f"{fld.file}:{fld.line}",
                        f"struct {fld.struct_name}.{fld.name} is written but never read",
                        frozenset({fld.file}),
                    ))
    return findings


def run_dead_api_and_fields(rules: frozenset[str]) -> list[Finding]:
    """Flag zero-caller non-static header APIs and write-only internal struct fields."""
    idx = build_sym_index()
    findings: list[Finding] = []
    if "dead_api" in rules:
        findings.extend(_run_dead_api(idx))
    if "dead_field" in rules:
        findings.extend(_run_dead_fields(idx))
    return findings


def _fn_has_gpu_perf_scope(fi: FileInfo, fn: Func) -> bool:
    """Return True if `fn` invokes `engine_perf_scope(..., true)`."""
    toks = fi.toks
    for i in range(fn.body_start, fn.body_end - 3):
        if toks[i].kind == "id" and toks[i].val == "engine_perf_scope" and toks[i + 1].val == "(":
            end = skip_balanced(toks, i + 1, "(", ")")
            if any(toks[k].kind == "id" and toks[k].val == "true" for k in range(i + 2, end)):
                return True
    return False


def _fn_callees(fi: FileInfo, fn: Func) -> set[str]:
    """Return identifier names invoked with `(...)` inside `fn`."""
    toks = fi.toks
    out: set[str] = set()
    for i in range(fn.body_start, fn.body_end - 1):
        if toks[i].kind == "id" and toks[i + 1].val == "(":
            out.add(toks[i].val)
    return out


def run_gpu_perf_scope(files: list[FileInfo]) -> list[Finding]:
    """Flag raw GL GPU work in src/{engine,editor}/ not covered by engine_perf_scope(..., true)."""
    target_files = [
        fi for fi in files
        if not fi.is_glsl and fi.rel.startswith(("src/engine/", "src/editor/"))
    ]
    scoped: set[str] = set()
    callers_by_callee: dict[str, set[str]] = defaultdict(set)
    gpu_hits: list[tuple[FileInfo, Func, str, int]] = []

    for fi in target_files:
        for fn in fi.funcs:
            if _fn_has_gpu_perf_scope(fi, fn):
                scoped.add(fn.name)
            callees = _fn_callees(fi, fn)
            for c in callees:
                callers_by_callee[c].add(fn.name)
            toks = fi.toks
            for i in range(fn.body_start, fn.body_end - 1):
                if toks[i].kind == "id" and toks[i].val in GPU_WORK_CALLS and toks[i + 1].val == "(":
                    gpu_hits.append((fi, fn, toks[i].val, toks[i].line))

    # Propagate scoped status down 3 call hops (e.g. scoped caller -> helper -> glDrawArrays).
    covered = set(scoped)
    for _ in range(3):
        added = False
        for callee, callers in callers_by_callee.items():
            if callee not in covered and callers and callers.issubset(covered):
                covered.add(callee)
                added = True
        if not added:
            break

    findings: list[Finding] = []
    reported: set[tuple[str, str]] = set()
    for fi, fn, call_name, line in gpu_hits:
        if fn.name in GPU_SCOPE_EXEMPT_FUNCS or fn.name in covered:
            continue
        if (fi.rel, fn.name) in reported:
            continue
        reported.add((fi.rel, fn.name))
        findings.append(Finding(
            "src", "gpu_perf_scope", 80.0, call_name,
            f"{fi.rel}:{line}",
            f"{fn.name}() calls {call_name}() without an active engine_perf_scope(..., true)",
            frozenset({fi.rel}),
        ))
    return findings


def _has_bbox_nil_guard(body: list[Tok], idx: int, var_name: str) -> bool:
    """Return True if `bbox_empty(var_name)` or `bbox_is_nil(var_name)` shares the condition."""
    lo = idx
    p = 0
    while lo > 0:
        v = body[lo - 1].val
        if v == ")":
            p += 1
        elif v == "(":
            if p == 0:
                break
            p -= 1
        elif p == 0 and v in (";", "{", "}"):
            break
        lo -= 1

    hi = idx
    p = 0
    n = len(body)
    while hi < n:
        v = body[hi].val
        if v == "(":
            p += 1
        elif v == ")":
            if p == 0:
                break
            p -= 1
        elif p == 0 and v in (";", "{", "}"):
            break
        hi += 1

    return any(
        body[k].kind == "id"
        and body[k].val in BBOX_NIL_SAFE_PREDS
        and body[k + 1].val == "("
        and body[k + 2].kind == "id"
        and body[k + 2].val == var_name
        and body[k + 3].val == ")"
        for k in range(lo, max(lo, hi - 3))
    )


def _check_bbox_nil_bounds_ret(fi: FileInfo, fn: Func, body: list[Tok], out: list[Finding]) -> None:
    """Flag `return ... bbox_nil();` inside non-geom/non-light `*_bounds()` functions."""
    if (
        not fn.name.endswith("_bounds")
        or fn.name.endswith("_light_bounds")
        or fi.mod in BBOX_NIL_EXEMPT_MODS
    ):
        return
    n = len(body)
    fset = frozenset({fi.rel})
    i = 0
    while i < n:
        if body[i].kind != "id" or body[i].val != "return":
            i += 1
            continue
        p = 0
        j = i + 1
        while j < n and body[j].val != ";":
            if body[j].val == "(":
                p += 1
            elif body[j].val == ")":
                p = max(0, p - 1)
            elif (
                p == 0
                and body[j].kind == "id"
                and body[j].val == "bbox_nil"
                and j + 1 < n
                and body[j + 1].val == "("
            ):
                out.append(Finding(
                    fi.tree, "bbox_nil_sentinel", 90.0, "return bbox_nil",
                    f"{fi.rel}:{body[j].line}",
                    f"{fn.name}() returns bbox_nil() where bbox_valid(bbox_nil()) is true — use map_bbox_invalid()",
                    fset,
                ))
            j += 1
        i = j + 1


def _check_bbox_nil_var_valid(fi: FileInfo, fn: Func, body: list[Tok], out: list[Finding]) -> None:
    """Flag `bbox_valid(x)` on a variable initialized/assigned `bbox_nil()` without `bbox_empty(x)`."""
    n = len(body)
    fset = frozenset({fi.rel})
    declared: list[set[str]] = [set()]
    nil_vars: list[set[str]] = [set()]

    for i, tk in enumerate(body):
        if tk.kind == "sym":
            if tk.val == "{":
                declared.append(set())
                nil_vars.append(set())
            elif tk.val == "}" and len(nil_vars) > 1:
                declared.pop()
                nil_vars.pop()
            continue

        if i > 0 and tk.kind == "id" and body[i - 1].val == "bbox" and tk.val not in C_KEYWORDS:
            declared[-1].add(tk.val)

        if (
            i + 4 < n
            and tk.kind == "id"
            and (i == 0 or body[i - 1].val not in (".", "->"))
            and body[i + 1].val == "="
            and body[i + 2].kind == "id" and body[i + 2].val == "bbox_nil"
            and body[i + 3].val == "(" and body[i + 4].val == ")"
        ):
            target_scope = next(
                (s for s in range(len(declared) - 1, -1, -1) if tk.val in declared[s]),
                len(nil_vars) - 1,
            )
            nil_vars[target_scope].add(tk.val)
        elif (
            i + 3 < n
            and tk.kind == "id" and tk.val == "bbox_valid"
            and body[i + 1].val == "("
            and body[i + 2].kind == "id"
            and body[i + 3].val == ")"
        ):
            vname = body[i + 2].val
            if any(vname in sc for sc in nil_vars) and not _has_bbox_nil_guard(body, i, vname):
                out.append(Finding(
                    fi.tree, "bbox_nil_sentinel", 85.0, f"bbox_valid({vname})",
                    f"{fi.rel}:{tk.line}",
                    f"{fn.name}(): bbox_valid({vname}) on bbox_nil()-initialized var (pair with bbox_empty() or init map_bbox_invalid())",
                    fset,
                ))


def run_bbox_nil_sentinels(files: list[FileInfo]) -> list[Finding]:
    """Flag bbox_nil() treated as an invalid-bbox sentinel across *_bounds() and locals."""
    findings: list[Finding] = []
    for fi in files:
        if fi.is_glsl:
            continue
        for fn in fi.funcs:
            body = fi.toks[fn.body_start + 1 : fn.body_end - 1]
            _check_bbox_nil_bounds_ret(fi, fn, body, findings)
            _check_bbox_nil_var_valid(fi, fn, body, findings)
    return findings


# -----------------------------------------------------------------------------
# runner, formatting & cli
# -----------------------------------------------------------------------------


def load_files(rels: list[str]) -> list[FileInfo]:
    """Read, lex, and parse functions from all relative paths in `rels`."""
    files: list[FileInfo] = []
    for rel in rels:
        src = Path(rel).read_text(encoding="utf-8")
        tree, mod = file_tree_mod(rel)
        is_glsl = rel.endswith(GLSL_EXTS)
        toks, comments = tokenize_with_comments(src)
        fi = FileInfo(rel, tree, mod, is_glsl, src.splitlines(), toks, comments)
        fi.funcs = extract_funcs(fi)
        files.append(fi)
    return files


def run_audits(files: list[FileInfo], rules: frozenset[str]) -> list[Finding]:
    """Run the selected smell detectors across parsed `files`."""
    if rules & {"param_count", "static_cluster", "passthrough", "layering"}:
        populate_static_usage(files)

    findings: list[Finding] = []
    if rules & {"file_size", "func_size", "nesting", "param_count", "shared_params"}:
        findings.extend(run_size_nesting_params(files, rules))
    if "step_comments" in rules:
        findings.extend(run_step_comments(files))
    if "reentrancy_bool" in rules:
        findings.extend(run_reentrancy_bools(files))
    if "literal_array_bound" in rules:
        findings.extend(run_literal_array_bounds(files))
    if "early_return" in rules:
        findings.extend(run_early_returns(files))
    if "static_cluster" in rules:
        findings.extend(run_static_clusters(files))
    if "passthrough" in rules:
        findings.extend(run_passthrough_wrappers(files))
    if "layering" in rules:
        findings.extend(run_layering(files, build_module_symbols(files)))
    if "clones" in rules:
        findings.extend(run_clones(files))
    if rules & {"dead_api", "dead_field"}:
        findings.extend(run_dead_api_and_fields(rules))
    if "gpu_perf_scope" in rules:
        findings.extend(run_gpu_perf_scope(files))
    if "bbox_nil_sentinel" in rules:
        findings.extend(run_bbox_nil_sentinels(files))
    return findings


def resolve_rules(raw: str | None) -> frozenset[str]:
    """Resolve and validate the active rule set from `--rules`."""
    if not raw:
        return ALL_RULES
    requested = frozenset(r.strip() for r in raw.split(",") if r.strip())
    if unknown := sorted(requested - ALL_RULES):
        valid = ", ".join(sorted(ALL_RULES))
        raise ValueError(f"unknown rule(s): {', '.join(unknown)} (valid: {valid})")
    return requested


def _ansi(code: str, text: str, enabled: bool) -> str:
    """Wrap `text` in an ANSI SGR escape sequence when `enabled` is True."""
    return f"\x1b[{code}m{text}\x1b[0m" if enabled else text


def _print_rule_section(rule: str, items: list[Finding], top_n: int | None, color: bool) -> None:
    """Print one ranked rule section using aligned single-site rows or multi-site blocks."""
    ordered = sorted(items, key=lambda x: (-x.score, x.loc))
    shown = ordered if top_n is None else ordered[:top_n]
    cap_note = f", top {len(shown)}" if len(shown) < len(ordered) else ""
    hdr = _ansi("1;36", f"[{rule}]", color)
    print(f"\n{hdr} ({len(ordered)} hits{cap_note})")

    if shown and shown[0].sites:
        w_site = min(44, max(len(loc) for f in shown for loc, _ in f.sites))
        for f in shown:
            badge = _ansi("1;33", f.metric, color)
            tail = f"  {f.msg}" if f.msg else ""
            print(f"  {badge}{tail}")
            for sloc, sname in f.sites:
                loc_str = _ansi("2", f"{sloc:<{w_site}}", color)
                print(f"    {loc_str}  {sname}")
            if f.extra:
                print(_ansi("2", f"    ... +{f.extra} more", color))
        return

    w_metric = max(len(f.metric) for f in shown)
    w_loc = min(44, max(len(f.loc) for f in shown))
    for f in shown:
        badge = _ansi("33", f"{f.metric:<{w_metric}}", color)
        loc_str = _ansi("2", f"{f.loc:<{w_loc}}", color)
        tail = f"  {f.msg}" if f.msg else ""
        print(f"  {badge}  {loc_str}{tail}")


def _print_scoreboard(by_rule: dict[str, list[Finding]], color: bool) -> None:
    """Print a compact per-group rule count summary before detail sections."""
    for grp_name, grp_rules in RULE_GROUPS:
        parts = [f"{r}={len(by_rule[r])}" for r in grp_rules if r in by_rule]
        if parts:
            label = _ansi("2", f"{grp_name}:", color)
            print(f"  {label} {', '.join(parts)}")


def print_report(
    findings: list[Finding],
    *,
    summary: bool,
    top_n: int | None,
    tree_counts: dict[str, int],
    changed_counts: dict[str, int] | None,
    color: bool,
) -> None:
    """Format ranked findings partitioned into `src` (including shaders) and `test`."""
    total_files = sum(tree_counts.values())
    if not findings:
        if changed_counts is not None:
            scope = f"{sum(changed_counts.values())} changed files (indexed {total_files})"
        else:
            scope = f"{total_files} files"
        print(f"No smell hotspots found ({scope}).")
        return

    for tree, label in (("src", "src + shaders"), ("test", "test")):
        tf = [f for f in findings if f.tree == tree]
        if not tf:
            continue
        by_rule: dict[str, list[Finding]] = defaultdict(list)
        for f in tf:
            by_rule[f.rule].append(f)

        t_files = tree_counts.get(tree, 0)
        if changed_counts is not None:
            scope = f"{changed_counts.get(tree, 0)} changed files (indexed {t_files})"
        else:
            scope = f"{t_files} files"
        banner = _ansi("1;32", f"=== {label} ({len(tf)} findings, {scope}) ===", color)
        print(banner)
        if summary:
            for rule, items in sorted(by_rule.items(), key=lambda kv: (-len(kv[1]), kv[0])):
                print(f"  {len(items):4d}  {rule}")
            continue

        _print_scoreboard(by_rule, color)
        for _, grp_rules in RULE_GROUPS:
            for rule in grp_rules:
                if rule in by_rule:
                    _print_rule_section(rule, by_rule[rule], top_n, color)
        print()


def parse_args() -> argparse.Namespace:
    """Build and parse CLI arguments for `check-smells.py`."""
    ap = argparse.ArgumentParser(description="Locus advisory LLM code-smell & duplication auditor")
    ap.add_argument("paths", nargs="*", help="Files or directories to audit (default: src, res/shaders, bench, test)")
    ap.add_argument(
        "--changed", nargs="?", const="master", metavar="REF",
        help="Index repo and filter hotspots to findings touching files changed vs REF (default: master)",
    )
    ap.add_argument("--rules", help="Comma-separated subset of rules to run")
    ap.add_argument("--top", type=int, default=15, metavar="N", help="Max findings per rule per tree (default: 15)")
    ap.add_argument("--all", action="store_true", help="Show all findings without --top truncation")
    ap.add_argument("--summary", action="store_true", help="Print per-tree per-rule hit counts only")
    ap.add_argument("--no-tests", action="store_true", help="Exclude test/ from scanning and reporting")
    ap.add_argument("--no-color", action="store_true", help="Disable ANSI color output")
    return ap.parse_args()


def main() -> int:
    """Run the advisory smell auditor and print partitioned hotspot findings."""
    args = parse_args()
    try:
        if args.top < 1:
            raise ValueError("--top must be >= 1")
        rules = resolve_rules(args.rules)
        roots = ("src", "res/shaders", "bench") if args.no_tests else DEFAULT_ROOTS
        changed_set: frozenset[str] | None = None
        if args.changed is not None:
            changed_roots = tuple(args.paths) if args.paths else roots
            changed_set = frozenset(collect_changed_files(args.changed, changed_roots))
            if not changed_set:
                print("No changed C/GLSL files to audit.")
                return 0
            rels = collect_files([], roots)
        else:
            rels = collect_files(args.paths, roots)
        files = load_files(rels)
    except (OSError, ValueError, RuntimeError) as exc:
        print(f"check-smells.py: {exc}", file=sys.stderr)
        return 2

    findings = run_audits(files, rules)
    if changed_set is not None:
        findings = [f for f in findings if f.files & changed_set]

    tree_counts: dict[str, int] = defaultdict(int)
    for fi in files:
        tree_counts[fi.tree] += 1
    changed_counts: dict[str, int] | None = None
    if changed_set is not None:
        changed_counts = defaultdict(int)
        for rel in changed_set:
            changed_counts[file_tree_mod(rel)[0]] += 1

    use_color = not args.no_color and sys.stdout.isatty() and "NO_COLOR" not in os.environ
    print_report(
        findings,
        summary=args.summary,
        top_n=None if args.all else args.top,
        tree_counts=tree_counts,
        changed_counts=changed_counts,
        color=use_color,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
