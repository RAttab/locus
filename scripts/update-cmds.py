#!/usr/bin/env python3
"""Generate Locus's built-in UX scope & command tables from src/ux/cmds.toml.

Usage:
    python3 scripts/update-cmds.py [--manifest PATH] [--header PATH] [--source PATH] [--check]
"""

from __future__ import annotations

import argparse
import re
import sys
import tomllib
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MANIFEST = ROOT / "src/ux/cmds.toml"
DEFAULT_HEADER = ROOT / "src/ux/ux_cmd_db.h"
DEFAULT_SOURCE = ROOT / "src/ux/ux_cmd_db.c"
ICONS_MANIFEST = ROOT / "res/icons/manifest.toml"
UX_HEADER = ROOT / "src/ux/ux.h"

IDENT_RE = re.compile(r"^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)*$")
SNAKE_RE = re.compile(r"^[a-z][a-z0-9_]*$")

SCOPE_KINDS = frozenset({"global", "canvas", "mode", "panel"})
CMD_KINDS = frozenset({"action", "toggle", "hint"})
SCOPE_FIELDS = frozenset({"label", "kind", "parent", "view"})
CMD_FIELDS = frozenset(
    {"label", "category", "kind", "fixed", "repeat", "icon", "shortcut", "hint"}
)
RESERVED_SCOPE_SLUGS = frozenset({"nil", "len", "builtin_len", "stack_cap"})
RESERVED_CMD_SLUGS = frozenset({"nil", "len", "builtin_len", "action", "toggle", "hint"})
DEFAULT_VIEWS = frozenset(
    {"nil", "toolbar", "status", "editor", "showcase", "light", "shortcuts"}
)

MOD_ALT = 1 << 0
MOD_CTRL = 1 << 1
MOD_SHIFT = 1 << 2

EV_KEY_SPACE = ord(" ")
EV_KEY_ESCAPE = 256
EV_KEY_RETURN = 257
EV_KEY_TAB = 258
EV_KEY_BACKSPACE = 259
EV_KEY_INSERT = 260
EV_KEY_DELETE = 261
EV_KEY_RIGHT = 262
EV_KEY_LEFT = 263
EV_KEY_DOWN = 264
EV_KEY_UP = 265
EV_KEY_PAGE_UP = 266
EV_KEY_PAGE_DOWN = 267
EV_KEY_HOME = 268
EV_KEY_END = 269
EV_KEY_F1 = 270

SPECIAL_KEYS: dict[str, int] = {
    "space": EV_KEY_SPACE,
    "esc": EV_KEY_ESCAPE,
    "escape": EV_KEY_ESCAPE,
    "enter": EV_KEY_RETURN,
    "return": EV_KEY_RETURN,
    "tab": EV_KEY_TAB,
    "bksp": EV_KEY_BACKSPACE,
    "backspace": EV_KEY_BACKSPACE,
    "ins": EV_KEY_INSERT,
    "insert": EV_KEY_INSERT,
    "del": EV_KEY_DELETE,
    "delete": EV_KEY_DELETE,
    "right": EV_KEY_RIGHT,
    "left": EV_KEY_LEFT,
    "down": EV_KEY_DOWN,
    "up": EV_KEY_UP,
    "pgup": EV_KEY_PAGE_UP,
    "pageup": EV_KEY_PAGE_UP,
    "pgdn": EV_KEY_PAGE_DOWN,
    "pagedown": EV_KEY_PAGE_DOWN,
    "home": EV_KEY_HOME,
    "end": EV_KEY_END,
}

SPECIAL_KEY_ENUM: dict[int, str] = {
    EV_KEY_SPACE: "ev_key_space",
    EV_KEY_ESCAPE: "ev_key_escape",
    EV_KEY_RETURN: "ev_key_return",
    EV_KEY_TAB: "ev_key_tab",
    EV_KEY_BACKSPACE: "ev_key_backspace",
    EV_KEY_INSERT: "ev_key_insert",
    EV_KEY_DELETE: "ev_key_delete",
    EV_KEY_RIGHT: "ev_key_right",
    EV_KEY_LEFT: "ev_key_left",
    EV_KEY_DOWN: "ev_key_down",
    EV_KEY_UP: "ev_key_up",
    EV_KEY_PAGE_UP: "ev_key_page_up",
    EV_KEY_PAGE_DOWN: "ev_key_page_down",
    EV_KEY_HOME: "ev_key_home",
    EV_KEY_END: "ev_key_end",
    **{EV_KEY_F1 + i: f"ev_key_f{i + 1}" for i in range(12)},
}

SPECIAL_KEY_FMT: dict[int, str] = {
    EV_KEY_SPACE: "Space",
    EV_KEY_ESCAPE: "Esc",
    EV_KEY_RETURN: "Enter",
    EV_KEY_TAB: "Tab",
    EV_KEY_BACKSPACE: "Backspace",
    EV_KEY_INSERT: "Ins",
    EV_KEY_DELETE: "Del",
    EV_KEY_RIGHT: "Right",
    EV_KEY_LEFT: "Left",
    EV_KEY_DOWN: "Down",
    EV_KEY_UP: "Up",
    EV_KEY_PAGE_UP: "PgUp",
    EV_KEY_PAGE_DOWN: "PgDn",
    EV_KEY_HOME: "Home",
    EV_KEY_END: "End",
    **{EV_KEY_F1 + i: f"F{i + 1}" for i in range(12)},
}

# Mirrors str_keycode_shift() in src/utils/str.c.
US_SHIFT_MAP: dict[str, str] = {
    "`": "~",
    "1": "!",
    "2": "@",
    "3": "#",
    "4": "$",
    "5": "%",
    "6": "^",
    "7": "&",
    "8": "*",
    "9": "(",
    "0": ")",
    "-": "_",
    "=": "+",
    "[": "{",
    "]": "}",
    ";": ":",
    ",": "<",
    ".": ">",
    "/": "?",
    "\\": "|",
    "'": '"',
}

SHIFTED_PUNCT = frozenset('~!@#$%^&*()_+{}<>?|"') | frozenset({":"})


@dataclass(frozen=True)
class ScopeSpec:
    name: str
    slug: str
    label: str
    kind: str
    parent: str | None
    view: str


@dataclass(frozen=True)
class Shortcut:
    key: int
    mods: int

    @property
    def is_nil(self) -> bool:
        return self.key == 0 and self.mods == 0


@dataclass(frozen=True)
class CmdSpec:
    name: str
    slug: str
    label: str
    category: str
    scope: str
    kind: str
    fixed: bool
    repeat: bool
    icon: str
    shortcut: Shortcut
    hint: str


def die(msg: str) -> None:
    print(f"error: {msg}", file=sys.stderr)
    sys.exit(1)


def load_valid_icons() -> set[str] | None:
    if not ICONS_MANIFEST.is_file():
        return None
    try:
        with ICONS_MANIFEST.open("rb") as f:
            data = tomllib.load(f)
    except tomllib.TOMLDecodeError as exc:
        die(f"failed to parse {ICONS_MANIFEST}: {exc}")
    icons = data.get("icons", {})
    if not isinstance(icons, dict):
        die(f"{ICONS_MANIFEST}: [icons] must be a table")
    return set(icons.keys())


def load_valid_views() -> set[str]:
    if not UX_HEADER.is_file():
        return set(DEFAULT_VIEWS)
    text = UX_HEADER.read_text(encoding="utf-8")
    m = re.search(r"enum\s+ux_view\s*:\s*\w+\s*\{([^}]*)\}", text)
    if not m:
        return set(DEFAULT_VIEWS)
    views: set[str] = set()
    for sym in re.findall(r"\bux_view_([a-z][a-z0-9_]*)\b", m.group(1)):
        if sym != "len":
            views.add(sym)
    return views or set(DEFAULT_VIEWS)


def _require_str(raw: dict, key: str, ctx: str, *, allow_empty: bool = False) -> str:
    val = raw.get(key)
    if not isinstance(val, str):
        die(f"{ctx}.{key} must be a string")
    if not allow_empty and not val:
        die(f"{ctx}.{key} must not be empty")
    return val


def _optional_str(raw: dict, key: str, default: str, ctx: str) -> str:
    if key not in raw:
        return default
    val = raw[key]
    if not isinstance(val, str):
        die(f"{ctx}.{key} must be a string")
    return val


def _optional_bool(raw: dict, key: str, default: bool, ctx: str) -> bool:
    if key not in raw:
        return default
    val = raw[key]
    if not isinstance(val, bool):
        die(f"{ctx}.{key} must be a boolean")
    return val


def _check_ident(name: str, what: str, reserved: frozenset[str], bad_prefixes: tuple[str, ...]) -> str:
    if not IDENT_RE.match(name):
        die(
            f"invalid {what} name '{name}': must match [a-z][a-z0-9_]*(\\.[a-z][a-z0-9_]*)*"
        )
    slug = name.replace(".", "_")
    if slug in reserved or slug.startswith(bad_prefixes):
        die(f"{what} '{name}' maps to reserved C identifier suffix '{slug}'")
    return slug


def shortcut_norm(key: int, mods: int) -> Shortcut:
    if key == 0:
        return Shortcut(0, 0)
    mods &= MOD_CTRL | MOD_ALT | MOD_SHIFT
    if ord("A") <= key <= ord("Z"):
        key += 32

    if mods == MOD_SHIFT:
        ch = chr(key)
        is_alnum = ("a" <= ch <= "z") or ("0" <= ch <= "9")
        if 33 <= key <= 126 and not is_alnum:
            shifted = US_SHIFT_MAP.get(ch, ch)
            if shifted != ch:
                return Shortcut(ord(shifted), 0)
            if ch in SHIFTED_PUNCT:
                return Shortcut(key, 0)

    return Shortcut(key, mods)


def shortcut_parse(raw: str, ctx: str) -> Shortcut:
    if not raw:
        die(f"{ctx}: empty shortcut")

    mods = 0
    rem = raw
    while len(rem) > 1:
        plus = rem.find("+")
        if plus < 0:
            break
        if plus == 0:
            die(f"{ctx}: invalid shortcut '{raw}'")
        tok = rem[:plus].lower()
        if tok == "ctrl":
            bit = MOD_CTRL
        elif tok == "alt":
            bit = MOD_ALT
        elif tok == "shift":
            bit = MOD_SHIFT
        else:
            die(f"{ctx}: unsupported modifier '{rem[:plus]}' in shortcut '{raw}'")
        if mods & bit:
            die(f"{ctx}: duplicate modifier '{rem[:plus]}' in shortcut '{raw}'")
        mods |= bit
        rem = rem[plus + 1 :]
        if not rem:
            die(f"{ctx}: trailing '+' in shortcut '{raw}'")

    key = 0
    if len(rem) == 1:
        code = ord(rem)
        if code < 33 or code > 126:
            die(f"{ctx}: invalid key '{rem}' in shortcut '{raw}'")
        key = code
    elif rem[0] in ("f", "F") and len(rem) in (2, 3):
        if len(rem) == 2 and "1" <= rem[1] <= "9":
            key = EV_KEY_F1 + (ord(rem[1]) - ord("1"))
        elif len(rem) == 3 and rem[1] == "1" and "0" <= rem[2] <= "2":
            key = EV_KEY_F1 + 9 + (ord(rem[2]) - ord("0"))
        else:
            die(f"{ctx}: invalid key '{rem}' in shortcut '{raw}'")
    else:
        key = SPECIAL_KEYS.get(rem.lower(), 0)
        if key == 0:
            die(f"{ctx}: unknown key '{rem}' in shortcut '{raw}'")

    return shortcut_norm(key, mods)


def shortcut_fmt(sc: Shortcut) -> str:
    if sc.is_nil:
        return ""
    if sc.key in SPECIAL_KEY_FMT:
        key_name = SPECIAL_KEY_FMT[sc.key]
    else:
        key_name = chr(sc.key).upper() if "a" <= chr(sc.key) <= "z" else chr(sc.key)

    parts: list[str] = []
    if sc.mods & MOD_CTRL:
        parts.append("Ctrl")
    if sc.mods & MOD_ALT:
        parts.append("Alt")
    if sc.mods & MOD_SHIFT:
        parts.append("Shift")
    parts.append(key_name)
    return "+".join(parts)


def _validate_scope_cycles(scopes: dict[str, ScopeSpec]) -> None:
    verified: set[str] = set()
    for name in scopes:
        chain: list[str] = []
        visiting: set[str] = set()
        cur: str | None = name
        while cur is not None:
            if cur in verified:
                break
            if cur in visiting:
                idx = chain.index(cur)
                cycle = " -> ".join([*chain[idx:], cur])
                die(f"scope parent cycle detected: {cycle}")
            visiting.add(cur)
            chain.append(cur)
            cur = scopes[cur].parent
        verified.update(chain)


def parse_scopes(raw_scopes: object, valid_views: set[str]) -> list[ScopeSpec]:
    if not isinstance(raw_scopes, dict) or not raw_scopes:
        die("manifest must define a non-empty [scopes] table")

    keys = list(raw_scopes.keys())
    if keys[0] != "global":
        die("'global' scope must exist and be the first entry in [scopes]")

    scopes: list[ScopeSpec] = []
    by_name: dict[str, ScopeSpec] = {}
    slug_to_name: dict[str, str] = {}
    used_views: dict[str, str] = {}

    for name, raw in raw_scopes.items():
        slug = _check_ident(name, "scope", RESERVED_SCOPE_SLUGS, ("kind_",))
        if slug in slug_to_name:
            die(f"scope '{name}' collides with '{slug_to_name[slug]}' on C identifier ux_scope_{slug}")
        slug_to_name[slug] = name

        if not isinstance(raw, dict):
            die(f"scopes.{name} must be a table (quote dotted keys if needed)")
        unknown = set(raw.keys()) - SCOPE_FIELDS
        if unknown:
            die(f"scopes.{name} has unknown field(s): {', '.join(sorted(unknown))}")

        label = _require_str(raw, "label", f"scopes.{name}")
        kind = _optional_str(raw, "kind", "mode", f"scopes.{name}")
        if kind not in SCOPE_KINDS:
            die(f"scopes.{name}.kind must be one of {sorted(SCOPE_KINDS)} (got '{kind}')")

        view = _optional_str(raw, "view", "nil", f"scopes.{name}")
        if view not in valid_views:
            die(f"scopes.{name}.view '{view}' is not a valid ux_view (expected one of {sorted(valid_views)})")

        if name == "global":
            if kind != "global":
                die("scopes.global.kind must be 'global'")
            if "parent" in raw and raw["parent"] not in ("", "nil"):
                die("scopes.global must not specify a parent")
            if view != "nil":
                die("scopes.global.view must be 'nil'")
            parent: str | None = None
        else:
            if kind == "global":
                die(f"scopes.{name}.kind cannot be 'global' (only 'global' scope uses kind 'global')")
            parent = _optional_str(raw, "parent", "global", f"scopes.{name}")
            if not parent or parent == "nil":
                die(f"scopes.{name}.parent must name an existing scope")

        if view != "nil":
            if view in used_views:
                die(f"view '{view}' is already owned by scope '{used_views[view]}' (duplicate on '{name}')")
            used_views[view] = name

        spec = ScopeSpec(name=name, slug=slug, label=label, kind=kind, parent=parent, view=view)
        scopes.append(spec)
        by_name[name] = spec

    for spec in scopes:
        if spec.parent is not None and spec.parent not in by_name:
            die(f"scopes.{spec.name}.parent references unknown scope '{spec.parent}'")

    _validate_scope_cycles(by_name)
    return scopes


def parse_cmds(
    raw_cmds: object, scopes_by_name: dict[str, ScopeSpec], valid_icons: set[str] | None
) -> list[CmdSpec]:
    if not isinstance(raw_cmds, dict) or not raw_cmds:
        die("manifest must define non-empty [cmds.<scope>] tables")

    cmds: list[CmdSpec] = []
    name_to_scope: dict[str, str] = {}
    slug_to_name: dict[str, str] = {}
    seen_shortcuts: dict[tuple[str, int, int], str] = {}

    for scope_name, scope_cmds in raw_cmds.items():
        if scope_name not in scopes_by_name:
            die(
                f"cmds.{scope_name}: unknown scope "
                "(quote dotted scopes like [cmds.\"area.square\"])"
            )
        if not isinstance(scope_cmds, dict):
            die(f"cmds.{scope_name} must be a table of commands")

        scope_spec = scopes_by_name[scope_name]
        for name, raw in scope_cmds.items():
            ctx = f"cmds.{scope_name}.{name}"
            if not isinstance(raw, dict) or any(isinstance(v, dict) for v in raw.values()):
                die(f"{ctx}: must be a flat command table (quote dotted command names)")
            if "scope" in raw:
                die(f"{ctx}: redundant 'scope' field (already grouped under [cmds.{scope_name}])")
            unknown = set(raw.keys()) - CMD_FIELDS
            if unknown:
                die(f"{ctx} has unknown field(s): {', '.join(sorted(unknown))}")

            if name in name_to_scope:
                die(
                    f"duplicate command '{name}' in scopes "
                    f"'{name_to_scope[name]}' and '{scope_name}'"
                )
            name_to_scope[name] = scope_name

            slug = _check_ident(name, "command", RESERVED_CMD_SLUGS, ("flag_", "conflict_"))
            if slug in slug_to_name:
                die(
                    f"command '{name}' collides with '{slug_to_name[slug]}' "
                    f"on C identifier ux_cmd_{slug}"
                )
            slug_to_name[slug] = name

            label = _require_str(raw, "label", ctx)
            category = _optional_str(raw, "category", scope_spec.label, ctx)
            if not category:
                die(f"{ctx}.category must not be empty")

            kind = _optional_str(raw, "kind", "action", ctx)
            if kind not in CMD_KINDS:
                die(f"{ctx}.kind must be one of {sorted(CMD_KINDS)} (got '{kind}')")

            fixed = _optional_bool(raw, "fixed", False, ctx)
            repeat = _optional_bool(raw, "repeat", False, ctx)

            icon = _optional_str(raw, "icon", "nil", ctx)
            if not SNAKE_RE.match(icon) or icon == "len":
                die(f"{ctx}.icon '{icon}' must be a valid snake_case icon name")
            if icon != "nil" and valid_icons is not None and icon not in valid_icons:
                die(f"{ctx}.icon '{icon}' is not defined in res/icons/manifest.toml")

            sc_raw = _optional_str(raw, "shortcut", "", ctx)
            hint = _optional_str(raw, "hint", "", ctx)

            if kind == "hint":
                if not hint:
                    die(f"{ctx}: kind='hint' requires a non-empty 'hint'")
                if sc_raw:
                    die(f"{ctx}: kind='hint' must not specify a 'shortcut'")
                if fixed or repeat:
                    die(f"{ctx}: kind='hint' cannot set 'fixed' or 'repeat'")
                sc = Shortcut(0, 0)
            else:
                if hint:
                    die(f"{ctx}: only kind='hint' may specify a 'hint'")
                sc = shortcut_parse(sc_raw, ctx) if sc_raw else Shortcut(0, 0)

            if not sc.is_nil:
                sc_key = (scope_name, sc.key, sc.mods)
                if sc_key in seen_shortcuts:
                    die(
                        f"duplicate shortcut '{shortcut_fmt(sc)}' in scope '{scope_name}' "
                        f"for commands '{seen_shortcuts[sc_key]}' and '{name}'"
                    )
                seen_shortcuts[sc_key] = name

            cmds.append(
                CmdSpec(
                    name=name,
                    slug=slug,
                    label=label,
                    category=category,
                    scope=scope_name,
                    kind=kind,
                    fixed=fixed,
                    repeat=repeat,
                    icon=icon,
                    shortcut=sc,
                    hint=hint,
                )
            )

    if not cmds:
        die("manifest defines no commands")

    return cmds


def load_manifest(path: Path) -> tuple[list[ScopeSpec], list[CmdSpec]]:
    if not path.is_file():
        die(f"manifest not found: {path}")

    try:
        with path.open("rb") as f:
            data = tomllib.load(f)
    except tomllib.TOMLDecodeError as exc:
        die(f"failed to parse {path}: {exc}")

    unknown_top = set(data.keys()) - {"scopes", "cmds"}
    if unknown_top:
        die(f"{path}: unexpected top-level section(s): {', '.join(sorted(unknown_top))}")

    valid_views = load_valid_views()
    valid_icons = load_valid_icons()
    scopes = parse_scopes(data.get("scopes"), valid_views)
    cmds = parse_cmds(data.get("cmds"), {s.name: s for s in scopes}, valid_icons)
    return scopes, cmds


def c_str(val: str) -> str:
    out = ['"']
    for ch in val:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ord(ch) < 32 or ord(ch) == 127:
            out.append(f"\\x{ord(ch):02x}")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def c_key(key: int) -> str:
    if key in SPECIAL_KEY_ENUM:
        return SPECIAL_KEY_ENUM[key]
    ch = chr(key)
    if ch == "\\":
        return "'\\\\'"
    if ch == "'":
        return "'\\''"
    return f"'{ch}'"


def c_mods(mods: int) -> str:
    bits: list[str] = []
    if mods & MOD_CTRL:
        bits.append("ev_mods_ctrl")
    if mods & MOD_ALT:
        bits.append("ev_mods_alt")
    if mods & MOD_SHIFT:
        bits.append("ev_mods_shift")
    return " | ".join(bits) if bits else "ev_mods_nil"


def c_flags(cmd: CmdSpec) -> str:
    flags: list[str] = []
    if cmd.repeat:
        flags.append("ux_cmd_flag_repeat")
    if cmd.fixed:
        flags.append("ux_cmd_flag_fixed")
    return " | ".join(flags) if flags else "ux_cmd_flag_nil"


def render_header(scopes: list[ScopeSpec], cmds: list[CmdSpec]) -> str:
    lines = [
        "/* ux_cmd_db.h",
        "   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-cmds.py from src/ux/cmds.toml. Do not edit.",
        "",
        "#pragma once",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// scopes & commands",
        "// -----------------------------------------------------------------------------",
        "",
        "enum ux_scope_id : uint16_t",
        "{",
        "    ux_scope_nil = 0,",
        f"    ux_scope_{scopes[0].slug} = 1,",
        *[f"    ux_scope_{s.slug}," for s in scopes[1:]],
        "    ux_scope_builtin_len,",
        "};",
        "typedef uint16_t ux_scope_t;",
        "static_assert(sizeof(enum ux_scope_id) == 2);",
        "",
        "enum ux_cmd_id : uint32_t",
        "{",
        "    ux_cmd_nil = 0,",
        *[f"    ux_cmd_{c.slug}," for c in cmds],
        "    ux_cmd_builtin_len,",
        "};",
        "typedef uint32_t ux_cmd_t;",
        "static_assert(sizeof(enum ux_cmd_id) == 4);",
        "",
    ]
    return "\n".join(lines)


def render_source(scopes: list[ScopeSpec], cmds: list[CmdSpec]) -> str:
    scope_slugs = {s.name: s.slug for s in scopes}

    lines = [
        "/* ux_cmd_db.c",
        "   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-cmds.py from src/ux/cmds.toml. Do not edit.",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// builtins",
        "// -----------------------------------------------------------------------------",
        "",
        "static const struct ux_scope_spec ux_builtin_scopes[ux_scope_builtin_len] = {",
    ]

    for s in scopes:
        parent_expr = f"ux_scope_{scope_slugs[s.parent]}" if s.parent is not None else "ux_scope_nil"
        lines += [
            f"    [ux_scope_{s.slug}] = {{",
            f"        .name   = {c_str(s.name)},",
            f"        .label  = {c_str(s.label)},",
            f"        .kind   = ux_scope_kind_{s.kind},",
            f"        .parent = {parent_expr},",
            f"        .view   = ux_view_{s.view},",
            "    },",
        ]

    lines += [
        "};",
        "",
        "static const struct ux_cmd_spec ux_builtin_cmds[ux_cmd_builtin_len] = {",
    ]

    for c in cmds:
        hint_expr = c_str(c.hint) if c.hint else "nullptr"
        sc_expr = (
            "{ 0 }"
            if c.shortcut.is_nil
            else f"{{ .key = {c_key(c.shortcut.key)}, .mods = {c_mods(c.shortcut.mods)} }}"
        )
        lines += [
            f"    [ux_cmd_{c.slug}] = {{",
            f"        .name     = {c_str(c.name)},",
            f"        .label    = {c_str(c.label)},",
            f"        .category = {c_str(c.category)},",
            f"        .hint     = {hint_expr},",
            f"        .icon     = icon_{c.icon},",
            f"        .scope    = ux_scope_{scope_slugs[c.scope]},",
            f"        .kind     = ux_cmd_{c.kind},",
            f"        .flags    = {c_flags(c)},",
            f"        .shortcut = {sc_expr},",
            "    },",
        ]

    lines += ["};", ""]
    return "\n".join(lines)


def _display_path(path: Path) -> str:
    try:
        return path.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        return path.as_posix()


def check_outputs(header: Path, source: Path, header_text: str, source_text: str) -> None:
    stale: list[str] = []
    for path, expected in ((header, header_text), (source, source_text)):
        if not path.is_file():
            stale.append(f"{_display_path(path)} (missing)")
        elif path.read_text(encoding="utf-8") != expected:
            stale.append(_display_path(path))

    if stale:
        die(f"generated command tables are out of date ({', '.join(stale)}); run 'make cmds'")


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Generate built-in UX scope & command C tables from cmds.toml."
    )
    parser.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST, help="Path to cmds.toml")
    parser.add_argument("--header", type=Path, default=DEFAULT_HEADER, help="Output header path")
    parser.add_argument("--source", type=Path, default=DEFAULT_SOURCE, help="Output source path")
    parser.add_argument(
        "--check",
        action="store_true",
        help="Verify generated files match manifest without writing",
    )
    args = parser.parse_args()

    scopes, cmds = load_manifest(args.manifest)
    header_text = render_header(scopes, cmds)
    source_text = render_source(scopes, cmds)

    if args.check:
        check_outputs(args.header, args.source, header_text, source_text)
        return

    args.header.parent.mkdir(parents=True, exist_ok=True)
    args.source.parent.mkdir(parents=True, exist_ok=True)
    args.header.write_text(header_text, encoding="utf-8")
    args.source.write_text(source_text, encoding="utf-8")
    print(
        f"[cmds] generated {len(scopes)} scopes, {len(cmds)} cmds -> "
        f"{_display_path(args.header)}, {_display_path(args.source)}"
    )


if __name__ == "__main__":
    main()
