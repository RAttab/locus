#!/usr/bin/env python3
"""csym.py — Shared lightweight C23 & GLSL 450 symbol and usage indexer.

Built on top of scripts/clex.py to provide one canonical symbol/usage index
for scripts/check-style.py, scripts/check-smells.py, and scripts/review-packet.py:
  - Global declarations & definitions (header prototypes, non-static funcs,
    enums/constexpr integer values, C/GLSL structs & fields).
  - Local file/TU symbols (static functions, struct field read/write sites).
  - Cross-repo identifier & field reference locations.

Usage (diagnostic CLI):
    python3 scripts/csym.py [--symbol NAME] [--struct NAME]
"""

import argparse
import re
from collections import defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from clex import (
    C_KEYWORDS,
    GLSL_EXTS,
    GLSL_KEYWORDS,
    Tok,
    collect_files,
    skip_balanced,
    strip_attrs,
    tokenize,
)

# -----------------------------------------------------------------------------
# constants & regexes
# -----------------------------------------------------------------------------

# Default source trees indexed by build_index().
DEFAULT_INDEX_ROOTS = ("src", "res/shaders", "bench", "test")

# C integer literal suffix stripper used by _eval_int_expr().
INT_LIT_RE = re.compile(r"^(0[xX][0-9a-fA-F']+|0[bB][01']+|[0-9][0-9']*)[uUlL]*$")

# Compound and simple assignment operators identifying writes to an identifier/field.
ASSIGN_SINGLE = frozenset({"="})
ASSIGN_COMPOUND_PREFIX = frozenset({"+", "-", "*", "/", "%", "&", "|", "^"})

# `#define` macro body identifier extractor so macro-wrapped APIs are counted as used.
PP_DEFINE_RE = re.compile(r"^#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)(?:\([^)]*\))?\s+(.*)$", re.DOTALL)
PP_IDENT_RE = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]*)\b")

# Tokens that can precede a function prototype/definition return type.
DECL_SKIP_QUAL = frozenset({
    "extern", "static", "inline", "const", "constexpr", "volatile",
    "restrict", "unsigned", "signed", "struct", "enum", "union", "void",
    "bool", "char", "short", "int", "long", "float", "double", "auto",
})

# Shader filename matcher for cross-checking res/res.md and src/engine/shaders.c.
SHADER_NAME_RE = re.compile(r"\b([a-z][a-z0-9_]*\.(?:vert|frag|comp))\b")


# -----------------------------------------------------------------------------
# dataclasses
# -----------------------------------------------------------------------------


@dataclass(frozen=True, slots=True)
class SymDecl:
    """A single function, constant, or type declaration/definition."""

    name: str
    kind: str  # 'func_decl', 'func_def', 'enum_const', 'constexpr', 'glsl_const'
    file: str
    line: int
    module: str
    is_static: bool
    is_header: bool
    value: int | None = None


@dataclass(frozen=True, slots=True)
class StructField:
    """A named field inside a C or GLSL struct."""

    name: str
    struct_name: str
    file: str
    line: int
    module: str
    is_header: bool
    is_glsl: bool


@dataclass(frozen=True, slots=True)
class StructDef:
    """Top-level C or GLSL struct definition and its collected field names."""

    name: str
    file: str
    line: int
    module: str
    is_glsl: bool
    fields: tuple[StructField, ...]


@dataclass(frozen=True, slots=True)
class SymRef:
    """A single identifier or member-access usage site."""

    name: str
    file: str
    line: int
    kind: str  # 'call', 'ident', 'field_read', 'field_write'
    is_write: bool


@dataclass(slots=True)
class SymIndex:
    """Repository-wide symbol declarations, enum values, structs, and usage sites."""

    files: list[str] = field(default_factory=list)
    decls: dict[str, list[SymDecl]] = field(default_factory=lambda: defaultdict(list))
    enums: dict[str, int] = field(default_factory=dict)
    glsl_consts: dict[str, list[SymDecl]] = field(default_factory=lambda: defaultdict(list))
    structs: dict[str, list[StructDef]] = field(default_factory=lambda: defaultdict(list))
    ident_refs: dict[str, list[SymRef]] = field(default_factory=lambda: defaultdict(list))
    field_refs: dict[str, list[SymRef]] = field(default_factory=lambda: defaultdict(list))
    sizeof_asserts: dict[str, set[str]] = field(default_factory=lambda: defaultdict(set))

    def callers(self, name: str) -> list[SymRef]:
        """Return all non-declaration references to `name` across the indexed repo."""
        return list(self.ident_refs.get(name, ()))


# -----------------------------------------------------------------------------
# pure helpers
# -----------------------------------------------------------------------------


def file_module(rel: str) -> str:
    """Return the logical Locus module name for a repo-relative path."""
    parts = rel.split("/")
    if len(parts) >= 2 and parts[0] == "src":
        return Path(parts[1]).stem
    if parts[0] == "res":
        return "shaders"
    return parts[0]


def _parse_int_lit(val: str) -> int | None:
    """Parse a C/GLSL integer literal (decimal, hex, binary, C23 digit seps)."""
    m = INT_LIT_RE.match(val)
    if not m:
        return None
    raw = m.group(1).replace("'", "")
    try:
        return int(raw, 0)
    except ValueError:
        return None


def _strip_leading_cast(toks: list[Tok], a: int, b: int) -> int:
    """Advance `a` past a leading C type cast like `(uint32_t)` if present."""
    if a >= b or toks[a].val != "(":
        return a
    close = skip_balanced(toks, a, "(", ")")
    if close >= b or close <= a + 1:
        return a
    # A cast contains only type/qualifier identifiers and `*` (no literals or operators).
    for k in range(a + 1, close - 1):
        tk = toks[k]
        if tk.kind == "id" or tk.val == "*":
            continue
        return a
    return close


def _eval_int_expr(toks: list[Tok], a: int, b: int, known: dict[str, int]) -> int | None:
    """Evaluate simple integer constant expressions (`0xFF`, `1U << 3`, `a | b`, `-1`)."""
    # Strip outer balanced parentheses and leading C casts like `(uint32_t)`.
    while a < b:
        if toks[a].val == "(" and skip_balanced(toks, a, "(", ")") == b:
            a += 1
            b -= 1
            continue
        next_a = _strip_leading_cast(toks, a, b)
        if next_a != a:
            a = next_a
            continue
        break
    if a >= b:
        return None

    # Single token: literal or known enum/constant.
    if a + 1 == b:
        t = toks[a]
        if t.kind == "num":
            return _parse_int_lit(t.val)
        if t.kind == "id":
            return known.get(t.val)
        return None

    # Binary operator split at top-level precedence (lowest precedence first),
    # run before unary prefix operators so `-1 + 2` and `~a | b` bind correctly.
    for ops in (("|",), ("^",), ("&",), ("<<", ">>"), ("+", "-"), ("*",)):
        depth = 0
        for i in range(b - 1, a, -1):
            v = toks[i].val
            if v in (")", "]"):
                depth += 1
            elif v in ("(", "["):
                depth -= 1
            elif depth != 0 or toks[i].kind != "sym":
                continue
            else:
                # Handle two-token `<<` and `>>` emitted by clex.tokenize().
                if ops == ("<<", ">>"):
                    if i - 1 <= a or toks[i - 1].kind != "sym" or toks[i - 1].val != v or v not in ("<", ">"):
                        continue
                    op = v + v
                    lhs_end = i - 1
                else:
                    if v not in ops:
                        continue
                    # Skip unary `+`/`-` immediately following another operator or open delimiter.
                    if v in ("+", "-") and toks[i - 1].kind == "sym" and toks[i - 1].val not in (")", "]"):
                        continue
                    op = v
                    lhs_end = i
                lhs = _eval_int_expr(toks, a, lhs_end, known)
                rhs = _eval_int_expr(toks, i + 1, b, known)
                if lhs is None or rhs is None:
                    return None
                if op == "|":
                    return lhs | rhs
                if op == "^":
                    return lhs ^ rhs
                if op == "&":
                    return lhs & rhs
                if op == "<<":
                    return lhs << rhs
                if op == ">>":
                    return lhs >> rhs
                if op == "+":
                    return lhs + rhs
                if op == "-":
                    return lhs - rhs
                if op == "*":
                    return lhs * rhs

    # Handle unary + / - / ~ after binary splits.
    if toks[a].kind == "sym" and toks[a].val in ("-", "+", "~") and a + 1 < b:
        sub = _eval_int_expr(toks, a + 1, b, known)
        if sub is None:
            return None
        if toks[a].val == "-":
            return -sub
        if toks[a].val == "~":
            return ~sub & 0xFFFFFFFF
        return sub

    return None


def _write_kind_after(toks: list[Tok], idx: int) -> str:
    """Return `'write'` for plain `=`, `'rw'` for compound assign/`++`/`--`, else `''`."""
    n = len(toks)
    j = idx + 1
    # Allow trailing array subscript `[...]` before assignment operator.
    while j < n and toks[j].val == "[":
        j = skip_balanced(toks, j, "[", "]")
    if j < n and toks[j].kind == "sym":
        v0 = toks[j].val
        v1 = toks[j + 1].val if j + 1 < n and toks[j + 1].kind == "sym" else ""
        v2 = toks[j + 2].val if j + 2 < n and toks[j + 2].kind == "sym" else ""
        if v0 in ASSIGN_SINGLE:
            return "write"
        if v0 in ASSIGN_COMPOUND_PREFIX and v1 == "=":
            return "rw"
        if (v0, v1) in (("+", "+"), ("-", "-")):
            return "rw"
        if (v0, v1, v2) in (("<", "<", "="), (">", ">", "=")):
            return "rw"
    # Check prefix `++x` / `--x` (lexed as two adjacent `+` or `-` tokens).
    if idx >= 2 and toks[idx - 1].kind == "sym" and toks[idx - 2].kind == "sym":
        if (toks[idx - 2].val, toks[idx - 1].val) in (("+", "+"), ("-", "-")):
            return "rw"
    return ""


def _is_address_taken(toks: list[Tok], idx: int) -> bool:
    """Return True when `&obj.field` or `&obj->field` takes the field's address."""
    # Walk backwards over member chains (`a.b.c` / `a->b->c`) to see if preceded by unary `&`.
    j = idx
    while j >= 2 and toks[j - 1].val in (".", "->") and toks[j - 2].kind == "id":
        j -= 2
    if j >= 1 and toks[j - 1].val == "&":
        prev = toks[j - 2].val if j >= 2 else ""
        if prev not in (")", "]") and (j < 2 or toks[j - 2].kind not in ("id", "num")):
            return True
    return False


# -----------------------------------------------------------------------------
# C & GLSL declaration parsers
# -----------------------------------------------------------------------------


def _scan_enum(
    toks: list[Tok],
    i: int,
    rel: str,
    mod: str,
    is_header: bool,
    idx: SymIndex,
) -> int:
    """Parse a C `enum` block starting at keyword `enum` and return the index after `}`."""
    n = len(toks)
    j = i + 1
    if j < n and toks[j].kind == "id":
        j += 1
    # C23 fixed underlying type `enum foo : uint32_t { ... }`.
    if j < n and toks[j].val == ":":
        j += 1
        while j < n and toks[j].val not in ("{", ";"):
            j += 1
    if j >= n or toks[j].val != "{":
        return j
    end = skip_balanced(toks, j, "{", "}")
    cur_val: int | None = 0
    k = j + 1
    while k < end - 1:
        if toks[k].kind != "id":
            k += 1
            continue
        name = toks[k].val
        line = toks[k].line
        k += 1
        val = cur_val
        if k < end - 1 and toks[k].val == "=":
            k += 1
            expr_start = k
            depth = 0
            while k < end - 1:
                if toks[k].val in ("(", "["):
                    depth += 1
                elif toks[k].val in (")", "]"):
                    depth -= 1
                elif depth == 0 and toks[k].val == ",":
                    break
                k += 1
            val = _eval_int_expr(toks, expr_start, k, idx.enums)
        if val is not None:
            idx.enums[name] = val
            cur_val = val + 1
        else:
            cur_val = None
        idx.decls[name].append(SymDecl(
            name=name, kind="enum_const", file=rel, line=line,
            module=mod, is_static=False, is_header=is_header, value=val,
        ))
        while k < end - 1 and toks[k].val != ",":
            k += 1
        if k < end - 1 and toks[k].val == ",":
            k += 1
    return end


def _collect_struct_fields(
    toks: list[Tok],
    brace_a: int,
    brace_b: int,
    struct_name: str,
    rel: str,
    mod: str,
    is_header: bool,
    is_glsl: bool,
    out: list[StructField],
) -> None:
    """Extract named member fields inside `toks[brace_a:brace_b]` (recursing into anon structs)."""
    i = brace_a + 1
    stmt_start = i
    while i < brace_b - 1:
        t = toks[i]
        if t.val == "{":
            sub_end = skip_balanced(toks, i, "{", "}")
            # Recurse into nested struct/union body, recording its own fields too.
            sub_name = struct_name
            after = sub_end
            if after < brace_b - 1 and toks[after].kind == "id":
                sub_name = f"{struct_name}.{toks[after].val}"
                out.append(StructField(
                    name=toks[after].val, struct_name=struct_name,
                    file=rel, line=toks[after].line, module=mod,
                    is_header=is_header, is_glsl=is_glsl,
                ))
            _collect_struct_fields(
                toks, i, sub_end, sub_name, rel, mod, is_header, is_glsl, out,
            )
            i = sub_end
            while i < brace_b - 1 and toks[i].val != ";":
                i += 1
            stmt_start = i + 1
            i += 1
            continue
        if t.val == ";":
            _extract_decl_names(
                toks, stmt_start, i, struct_name, rel, mod, is_header, is_glsl, out,
            )
            stmt_start = i + 1
        i += 1


def _extract_decl_names(
    toks: list[Tok],
    a: int,
    b: int,
    struct_name: str,
    rel: str,
    mod: str,
    is_header: bool,
    is_glsl: bool,
    out: list[StructField],
) -> None:
    """Extract declarator field names from a single struct member statement `toks[a:b]`."""
    if a >= b:
        return
    if toks[a].kind == "id" and toks[a].val in ("static_assert", "locus_pad"):
        return
    # Split comma-separated declarators at top paren/bracket depth.
    parts: list[tuple[int, int]] = []
    cur = a
    depth = 0
    for k in range(a, b):
        v = toks[k].val
        if v in ("(", "["):
            depth += 1
        elif v in (")", "]"):
            depth -= 1
        elif depth == 0 and v == ",":
            parts.append((cur, k))
            cur = k + 1
    parts.append((cur, b))

    for pa, pb in parts:
        # Handle function pointer member: `ret (*name)(args)`.
        name_tok: Tok | None = None
        for k in range(pa, pb - 1):
            if toks[k].val == "(" and k + 2 < pb and toks[k + 1].val == "*" and toks[k + 2].kind == "id":
                name_tok = toks[k + 2]
                break
        if name_tok is None:
            # Strip trailing `[...]` and bitfield `: N`.
            end = pb
            for k in range(pa, pb):
                if toks[k].val in ("[", ":"):
                    end = k
                    break
            for k in range(end - 1, pa - 1, -1):
                if toks[k].kind == "id" and toks[k].val not in C_KEYWORDS and toks[k].val not in GLSL_KEYWORDS:
                    name_tok = toks[k]
                    break
        if name_tok is not None:
            out.append(StructField(
                name=name_tok.val, struct_name=struct_name,
                file=rel, line=name_tok.line, module=mod,
                is_header=is_header, is_glsl=is_glsl,
            ))


def _scan_glsl_file(toks: list[Tok], rel: str, idx: SymIndex) -> None:
    """Extract `const uint` / `const int` constants and `struct` defs from a GLSL file."""
    n = len(toks)
    known = dict(idx.enums)
    i = 0
    while i < n:
        t = toks[i]
        if t.kind == "id" and t.val == "const" and i + 4 < n:
            if toks[i + 1].val in ("uint", "int") and toks[i + 2].kind == "id" and toks[i + 3].val == "=":
                name = toks[i + 2].val
                line = toks[i + 2].line
                j = i + 4
                while j < n and toks[j].val != ";":
                    j += 1
                val = _eval_int_expr(toks, i + 4, j, known)
                if val is not None:
                    known[name] = val
                decl = SymDecl(
                    name=name, kind="glsl_const", file=rel, line=line,
                    module="shaders", is_static=False, is_header=False, value=val,
                )
                idx.glsl_consts[name].append(decl)
                idx.decls[name].append(decl)
                i = j + 1
                continue
        if t.kind == "id" and t.val == "struct" and i + 2 < n and toks[i + 1].kind == "id" and toks[i + 2].val == "{":
            sname = toks[i + 1].val
            sline = toks[i + 1].line
            end = skip_balanced(toks, i + 2, "{", "}")
            fields: list[StructField] = []
            _collect_struct_fields(toks, i + 2, end, sname, rel, "shaders", False, True, fields)
            idx.structs[sname].append(StructDef(
                name=sname, file=rel, line=sline, module="shaders",
                is_glsl=True, fields=tuple(fields),
            ))
            i = end
            continue
        i += 1


def _scan_c_stmt_decl(
    toks: list[Tok],
    stmt_a: int,
    stmt_b: int,
    term: str,
    is_static: bool,
    is_constexpr: bool,
    rel: str,
    mod: str,
    is_header: bool,
    idx: SymIndex,
    decl_tok_idxs: set[int],
) -> None:
    """Record a top-level `constexpr` constant or function decl/def from `toks[stmt_a:stmt_b]`."""
    if is_constexpr and term == ";":
        eq_idx = next((k for k in range(stmt_a, stmt_b) if toks[k].val == "="), -1)
        if eq_idx > stmt_a and toks[eq_idx - 1].kind == "id":
            cname = toks[eq_idx - 1].val
            val = _eval_int_expr(toks, eq_idx + 1, stmt_b, idx.enums)
            if val is not None:
                idx.enums[cname] = val
            idx.decls[cname].append(SymDecl(
                name=cname, kind="constexpr", file=rel, line=toks[eq_idx - 1].line,
                module=mod, is_static=is_static, is_header=is_header, value=val,
            ))
            decl_tok_idxs.add(eq_idx - 1)
        return

    if stmt_b < 2 or toks[stmt_b - 1].val != ")":
        return
    # Walk back from closing `)` to its matching `(`.
    depth = 0
    open_p = -1
    for k in range(stmt_b - 1, stmt_a - 1, -1):
        if toks[k].val == ")":
            depth += 1
        elif toks[k].val == "(":
            depth -= 1
            if depth == 0:
                open_p = k
                break
    if open_p <= stmt_a or toks[open_p - 1].kind != "id":
        return
    fname = toks[open_p - 1].val
    if fname in C_KEYWORDS or fname in ("static_assert", "locus_pad"):
        return
    if any(toks[k].val == "=" for k in range(stmt_a, open_p)):
        return
    decl_tok_idxs.add(open_p - 1)
    idx.decls[fname].append(SymDecl(
        name=fname,
        kind="func_def" if term == "{" else "func_decl",
        file=rel,
        line=toks[open_p - 1].line,
        module=mod,
        is_static=is_static,
        is_header=is_header,
    ))


def _scan_c_top_level(toks: list[Tok], rel: str, mod: str, is_header: bool, idx: SymIndex) -> set[int]:
    """Scan top-level C declarations (enums, structs, constexprs, funcs, static_asserts).

    Returns token indices that belong to declarations (so reference collection skips them).
    """
    n = len(toks)
    decl_tok_idxs: set[int] = set()
    i = 0
    while i < n:
        t = toks[i]
        if t.kind == "pp":
            i += 1
            continue
        if t.val == "[[":
            i = skip_balanced(toks, i, "[[", "]]")
            continue
        if t.kind == "id" and t.val == "enum":
            i = _scan_enum(toks, i, rel, mod, is_header, idx)
            continue
        if t.kind == "id" and t.val == "static_assert" and i + 1 < n and toks[i + 1].val == "(":
            end = skip_balanced(toks, i + 1, "(", ")")
            for k in range(i + 2, end - 2):
                if toks[k].val == "sizeof" and k + 3 < end and toks[k + 1].val == "(" and toks[k + 2].val == "struct":
                    if toks[k + 3].kind == "id":
                        idx.sizeof_asserts[toks[k + 3].val].add(rel)
            i = end
            continue
        if t.kind == "id" and t.val == "struct" and i + 2 < n and toks[i + 1].kind == "id" and toks[i + 2].val == "{":
            sname = toks[i + 1].val
            sline = toks[i + 1].line
            end = skip_balanced(toks, i + 2, "{", "}")
            fields: list[StructField] = []
            _collect_struct_fields(toks, i + 2, end, sname, rel, mod, is_header, False, fields)
            idx.structs[sname].append(StructDef(
                name=sname, file=rel, line=sline, module=mod,
                is_glsl=False, fields=tuple(fields),
            ))
            i = end
            continue

        # Capture top-level statement up to `;` or `{ ... }`.
        stmt_a = i
        is_static = False
        is_typedef = False
        is_constexpr = False
        while i < n and toks[i].val not in (";", "{"):
            if toks[i].val == "(":
                i = skip_balanced(toks, i, "(", ")")
                continue
            if toks[i].val == "[[":
                i = skip_balanced(toks, i, "[[", "]]")
                continue
            if toks[i].kind == "id":
                is_static = is_static or toks[i].val == "static"
                is_typedef = is_typedef or toks[i].val == "typedef"
                is_constexpr = is_constexpr or toks[i].val == "constexpr"
            i += 1
        if i >= n:
            break

        term = toks[i].val
        stmt_b = i
        i = skip_balanced(toks, i, "{", "}") if term == "{" else i + 1
        if not is_typedef:
            _scan_c_stmt_decl(
                toks, stmt_a, stmt_b, term, is_static, is_constexpr,
                rel, mod, is_header, idx, decl_tok_idxs,
            )
    return decl_tok_idxs


def _scan_c_refs(toks: list[Tok], rel: str, decl_tok_idxs: set[int], idx: SymIndex) -> None:
    """Record identifier references and `.field` / `->field` read/write sites."""
    n = len(toks)
    for i, t in enumerate(toks):
        if t.kind == "pp":
            m = PP_DEFINE_RE.match(t.val)
            if m:
                macro_name = m.group(1)
                for ident in PP_IDENT_RE.findall(m.group(2)):
                    if ident != macro_name and ident not in C_KEYWORDS:
                        idx.ident_refs[ident].append(SymRef(ident, rel, t.line, "ident", False))
            continue
        if t.kind != "id" or i in decl_tok_idxs or t.val in C_KEYWORDS:
            continue

        prev_val = toks[i - 1].val if i > 0 else ""
        next_val = toks[i + 1].val if i + 1 < n else ""

        # Member access (`obj.field`, `ptr->field`) or designated initializer (`.field =`).
        if prev_val in (".", "->"):
            is_desig = (prev_val == "." and next_val == "=")
            # Designated initializer `.field =` is a plain write; otherwise inspect operator.
            wkind = "write" if is_desig else _write_kind_after(toks, i)
            addr_taken = (not is_desig) and _is_address_taken(toks, i)
            if addr_taken:
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_write", True))
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_read", False))
            elif wkind == "rw":
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_write", True))
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_read", False))
            elif wkind == "write":
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_write", True))
            else:
                idx.field_refs[t.val].append(SymRef(t.val, rel, t.line, "field_read", False))
            continue

        # Skip struct/enum/union tag names right after the keyword.
        if prev_val in ("struct", "enum", "union"):
            continue

        kind = "call" if next_val == "(" else "ident"
        idx.ident_refs[t.val].append(SymRef(t.val, rel, t.line, kind, False))


# -----------------------------------------------------------------------------
# public index builder
# -----------------------------------------------------------------------------


def build_index(roots: tuple[str, ...] = DEFAULT_INDEX_ROOTS) -> SymIndex:
    """Build a repository-wide C23 & GLSL 450 symbol and usage index."""
    idx = SymIndex()
    rels = collect_files([], roots)
    idx.files = rels

    # Pass 1: headers and C files first so C enum/constexpr values are populated
    # before GLSL files are scanned.
    c_files = [r for r in rels if not r.endswith(GLSL_EXTS)]
    glsl_files = [r for r in rels if r.endswith(GLSL_EXTS)]

    for rel in c_files:
        src = Path(rel).read_text(encoding="utf-8", errors="replace")
        toks, _ = tokenize(src)
        toks = strip_attrs(toks)
        mod = file_module(rel)
        is_header = rel.endswith(".h")
        decl_idxs = _scan_c_top_level(toks, rel, mod, is_header, idx)
        _scan_c_refs(toks, rel, decl_idxs, idx)

    for rel in glsl_files:
        src = Path(rel).read_text(encoding="utf-8", errors="replace")
        toks, _ = tokenize(src)
        _scan_glsl_file(toks, rel, idx)

    return idx


# -----------------------------------------------------------------------------
# CLI diagnostics
# -----------------------------------------------------------------------------


def _run_self_test() -> None:
    """Run built-in unit checks covering expression evaluation, GLSL consts, and field writes."""
    def ev(expr: str, known: dict[str, int] | None = None) -> int | None:
        toks, _ = tokenize(expr)
        return _eval_int_expr(toks, 0, len(toks), known or {})

    assert ev("-1 + 2") == 1
    assert ev("1 + -2") == -1
    assert ev("~1 | 2") == ((~1 & 0xFFFFFFFF) | 2)
    assert ev("(uint32_t) 7") == 7
    assert ev("(uint32_t) (1U << 3)") == 8
    assert ev("(1U << 1) | (1U << 3)") == 10
    assert ev("a + 4", {"a": 12}) == 16

    # GLSL intra-file constant chaining.
    gidx = SymIndex()
    gtoks, _ = tokenize("const uint a = 1u << 2; const uint b = a | 1u;")
    _scan_glsl_file(gtoks, "res/shaders/test.frag", gidx)
    assert gidx.glsl_consts["a"][0].value == 4
    assert gidx.glsl_consts["b"][0].value == 5

    # Indexed plain write (`s.arr[i] = 1`) must not emit a spurious field_read.
    cidx = SymIndex()
    ctoks, _ = tokenize("void f(struct s *p) { p->arr[0] = 1; p->cnt += 2; }")
    decls = _scan_c_top_level(ctoks, "src/t.c", "t", False, cidx)
    _scan_c_refs(ctoks, "src/t.c", decls, cidx)
    assert [r.kind for r in cidx.field_refs["arr"]] == ["field_write"]
    assert sorted(r.kind for r in cidx.field_refs["cnt"]) == ["field_read", "field_write"]


def main(argv: list[str] | None = None) -> int:
    """Inspect symbol declarations, callers, or struct field usage from the CLI."""
    ap = argparse.ArgumentParser(description="Inspect Locus C23/GLSL symbol and usage index.")
    ap.add_argument("--symbol", help="Print declarations and usage sites for a symbol")
    ap.add_argument("--struct", dest="struct_name", help="Print fields and read/write counts for a struct")
    ap.add_argument("--self-test", action="store_true", help="Run built-in analyzer self-tests")
    args = ap.parse_args(argv)

    if args.self_test:
        _run_self_test()
        return 0

    idx = build_index()
    if args.symbol:
        print(f"Declarations of {args.symbol}:")
        for d in idx.decls.get(args.symbol, ()):
            val = f" = {d.value}" if d.value is not None else ""
            print(f"  {d.file}:{d.line}  [{d.kind}]{val}")
        refs = idx.callers(args.symbol)
        print(f"References ({len(refs)}):")
        for r in refs[:40]:
            print(f"  {r.file}:{r.line}  [{r.kind}]")
        return 0

    if args.struct_name:
        for sd in idx.structs.get(args.struct_name, ()):
            print(f"struct {sd.name} ({sd.file}:{sd.line}):")
            for f in sd.fields:
                refs = idx.field_refs.get(f.name, ())
                rds = sum(1 for r in refs if not r.is_write)
                wrs = sum(1 for r in refs if r.is_write)
                print(f"  {f.struct_name}.{f.name:<24} reads={rds:<4} writes={wrs}")
        return 0

    print(
        f"Indexed {len(idx.files)} files: "
        f"{len(idx.decls)} symbols, {len(idx.enums)} int consts, "
        f"{len(idx.structs)} structs, {len(idx.field_refs)} field names."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
