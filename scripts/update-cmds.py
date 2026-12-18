#!/usr/bin/env python3
"""Generate Locus's built-in UX scope & command tables from src/chrome/cmds.toml.

Usage:
    python3 scripts/update-cmds.py [--manifest PATH] [--header PATH] [--source PATH] [--check]
"""

from __future__ import annotations

import argparse
import heapq
import re
import sys
import tomllib
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MANIFEST = ROOT / "src/chrome/cmds.toml"
DEFAULT_HEADER = ROOT / "src/chrome/cmd_db.h"
DEFAULT_SOURCE = ROOT / "src/chrome/cmd_db.c"
ICONS_MANIFEST = ROOT / "res/icons/manifest.toml"
CHROME_HEADER = ROOT / "src/chrome/chrome.h"

IDENT_RE = re.compile(r"^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)*$")
SNAKE_RE = re.compile(r"^[a-z][a-z0-9_]*$")

STR_MAX = 1024
MAX_MODE_DEPTH = 5

SCOPE_KINDS = frozenset({"global", "canvas", "mode", "panel"})
CMD_KINDS = frozenset({"action", "toggle", "hint"})
SCOPE_FIELDS = frozenset({"label", "kind", "parent", "view"})
CMD_FIELDS = frozenset(
    {"label", "category", "kind", "fixed", "repeat", "icon", "shortcut", "hint"}
)
RESERVED_SCOPE_SLUGS = frozenset({"nil", "len", "builtin_len", "stack_cap", "str_max"})
RESERVED_CMD_SLUGS = frozenset({"nil", "len", "builtin_len", "action", "toggle", "hint"})

MOD_ALT = 1 << 0
MOD_CTRL = 1 << 1
MOD_SHIFT = 1 << 2

SPECIAL_KEYS: dict[str, str] = {
    "space": "ev_key_space",
    "esc": "ev_key_escape",
    "escape": "ev_key_escape",
    "enter": "ev_key_return",
    "return": "ev_key_return",
    "tab": "ev_key_tab",
    "bksp": "ev_key_backspace",
    "backspace": "ev_key_backspace",
    "ins": "ev_key_insert",
    "insert": "ev_key_insert",
    "del": "ev_key_delete",
    "delete": "ev_key_delete",
    "right": "ev_key_right",
    "left": "ev_key_left",
    "down": "ev_key_down",
    "up": "ev_key_up",
    "pgup": "ev_key_page_up",
    "pageup": "ev_key_page_up",
    "page_up": "ev_key_page_up",
    "pgdn": "ev_key_page_down",
    "pagedown": "ev_key_page_down",
    "page_down": "ev_key_page_down",
    "home": "ev_key_home",
    "end": "ev_key_end",
    **{f"f{i}": f"ev_key_f{i}" for i in range(1, 13)},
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

SHIFTED_PUNCT = frozenset(US_SHIFT_MAP.values())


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
    key: str
    mods: int

    @property
    def is_nil(self) -> bool:
        return not self.key and self.mods == 0


HINT_BARE_ICON_WORDS: dict[str, str] = {
    "click": "{mouse_left}",
    "drag": "{mouse_left:Drag}",
    "left drag": "{mouse_left:Drag}",
    "left-drag": "{mouse_left:Drag}",
    "right-click": "{mouse_right}",
    "right click": "{mouse_right}",
    "right-drag": "{mouse_right:Drag}",
    "right drag": "{mouse_right:Drag}",
    "dblclick": "{mouse_left:2×}",
    "dbl-click": "{mouse_left:2×}",
    "wheel": "{mouse_wheel}",
    "enter": "{key_enter}",
    "return": "{key_enter}",
    "space": "{key_space}",
    "shift": "{key_shift}",
    "arrows": "{key_arrows}",
}

HINT_ICON_PLAIN: dict[str, str] = {
    "key_space": "Space",
    "key_shift": "Shift",
    "key_enter": "Enter",
    "key_arrows": "Arrows",
}


@dataclass(frozen=True)
class HintTok:
    kind: str  # "keycap" | "mouse" | "plus" | "slash"
    icon: str  # "nil" or icon name in res/icons/manifest.toml
    text: str


@dataclass(frozen=True)
class HintItem:
    toks: tuple[HintTok, ...]
    action: str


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
    hint_items: tuple[HintItem, ...] = ()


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
    if not CHROME_HEADER.is_file():
        die(f"chrome header not found: {CHROME_HEADER}")
    text = CHROME_HEADER.read_text(encoding="utf-8")
    m = re.search(r"enum\s+chrome_view\s*:\s*\w+\s*\{([^}]*)\}", text)
    if not m:
        die(f"failed to parse enum chrome_view from {CHROME_HEADER}")
    views = {
        sym
        for sym in re.findall(r"\bchrome_view_([a-z][a-z0-9_]*)\b", m.group(1))
        if sym != "len"
    }
    if not views:
        die(f"no chrome_view entries found in {CHROME_HEADER}")
    return views


def _check_str_bounds(val: str, ctx: str) -> str:
    if "\0" in val:
        die(f"{ctx} must not contain NUL bytes")
    if len(val.encode("utf-8")) >= STR_MAX:
        die(f"{ctx} exceeds max length ({STR_MAX - 1} bytes)")
    return val


def _require_str(raw: dict, key: str, ctx: str, *, allow_empty: bool = False) -> str:
    val = raw.get(key)
    if not isinstance(val, str):
        die(f"{ctx}.{key} must be a string")
    if not allow_empty and not val:
        die(f"{ctx}.{key} must not be empty")
    return _check_str_bounds(val, f"{ctx}.{key}")


def _optional_str(raw: dict, key: str, default: str, ctx: str) -> str:
    if key not in raw:
        return default
    val = raw[key]
    if not isinstance(val, str):
        die(f"{ctx}.{key} must be a string")
    return _check_str_bounds(val, f"{ctx}.{key}")


def _optional_bool(raw: dict, key: str, default: bool, ctx: str) -> bool:
    if key not in raw:
        return default
    val = raw[key]
    if not isinstance(val, bool):
        die(f"{ctx}.{key} must be a boolean")
    return val


def _check_ident(name: str, what: str, reserved: frozenset[str], bad_prefixes: tuple[str, ...]) -> str:
    _check_str_bounds(name, f"{what} '{name}'")
    if not IDENT_RE.match(name):
        die(
            f"invalid {what} name '{name}': must match [a-z][a-z0-9_]*(\\.[a-z][a-z0-9_]*)*"
        )
    slug = name.replace(".", "_")
    if slug in reserved or slug.startswith(bad_prefixes):
        die(f"{what} '{name}' maps to reserved C identifier suffix '{slug}'")
    return slug


def shortcut_norm(key: str, mods: int) -> Shortcut:
    if not key:
        return Shortcut("", 0)
    mods &= MOD_CTRL | MOD_ALT | MOD_SHIFT
    if len(key) > 1:
        return Shortcut(key, mods)

    if "A" <= key <= "Z":
        key = key.lower()

    if mods == MOD_SHIFT:
        is_alnum = ("a" <= key <= "z") or ("0" <= key <= "9")
        if 33 <= ord(key) <= 126 and not is_alnum:
            shifted = US_SHIFT_MAP.get(key, key)
            if shifted != key:
                return Shortcut(shifted, 0)
            if key in SHIFTED_PUNCT:
                return Shortcut(key, 0)

    return Shortcut(key, mods)


def _parse_key_token(rem: str, raw: str, ctx: str) -> str:
    if len(rem) == 1:
        code = ord(rem)
        if code < 33 or code > 126:
            die(f"{ctx}: invalid key '{rem}' in shortcut '{raw}'")
        return rem

    key = SPECIAL_KEYS.get(rem.lower(), "")
    if not key:
        die(f"{ctx}: unknown key '{rem}' in shortcut '{raw}'")
    return key


def shortcut_parse(raw: str, ctx: str) -> Shortcut:
    if not raw:
        die(f"{ctx}: empty shortcut")

    mod_bits = {"ctrl": MOD_CTRL, "alt": MOD_ALT, "shift": MOD_SHIFT}
    mods = 0
    rem = raw
    while len(rem) > 1:
        plus = rem.find("+")
        if plus < 0:
            break
        if plus == 0:
            die(f"{ctx}: invalid shortcut '{raw}'")
        tok = rem[:plus].lower()
        if tok not in mod_bits:
            die(f"{ctx}: unsupported modifier '{rem[:plus]}' in shortcut '{raw}'")
        bit = mod_bits[tok]
        if mods & bit:
            die(f"{ctx}: duplicate modifier '{rem[:plus]}' in shortcut '{raw}'")
        mods |= bit
        rem = rem[plus + 1 :]
        if not rem:
            die(f"{ctx}: trailing '+' in shortcut '{raw}'")

    return shortcut_norm(_parse_key_token(rem, raw, ctx), mods)


def _topo_sort_scopes(scopes: list[ScopeSpec]) -> list[ScopeSpec]:
    order = {s.name: idx for idx, s in enumerate(scopes)}
    children: dict[str, list[ScopeSpec]] = {s.name: [] for s in scopes}
    for s in scopes[1:]:
        assert s.parent is not None
        children[s.parent].append(s)

    sorted_scopes: list[ScopeSpec] = []
    ready: list[tuple[int, ScopeSpec]] = [(0, scopes[0])]
    while ready:
        _, spec = heapq.heappop(ready)
        sorted_scopes.append(spec)
        for child in children[spec.name]:
            heapq.heappush(ready, (order[child.name], child))

    if len(sorted_scopes) != len(scopes):
        seen = {s.name for s in sorted_scopes}
        missing = [s.name for s in scopes if s.name not in seen]
        die(f"scope parent cycle detected involving: {', '.join(missing)}")
    return sorted_scopes


def _parse_scope(
    name: str,
    raw: object,
    valid_views: set[str],
    slug_to_name: dict[str, str],
    used_views: dict[str, str],
) -> ScopeSpec:
    slug = _check_ident(name, "scope", RESERVED_SCOPE_SLUGS, ("kind_",))
    if slug in slug_to_name:
        die(f"scope '{name}' collides with '{slug_to_name[slug]}' on C identifier chrome_scope_{slug}")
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
        die(f"scopes.{name}.view '{view}' is not a valid chrome_view (expected one of {sorted(valid_views)})")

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
        if kind == "mode" and view != "nil":
            die(f"scopes.{name}: kind='mode' cannot own a view (got '{view}')")
        if kind in ("canvas", "panel") and parent != "global":
            die(f"scopes.{name}: kind='{kind}' must have parent 'global' (got '{parent}')")

    if view != "nil":
        if view in used_views:
            die(f"view '{view}' is already owned by scope '{used_views[view]}' (duplicate on '{name}')")
        used_views[view] = name

    return ScopeSpec(name=name, slug=slug, label=label, kind=kind, parent=parent, view=view)


def _validate_scope_hierarchy(sorted_scopes: list[ScopeSpec], by_name: dict[str, ScopeSpec]) -> None:
    for spec in sorted_scopes:
        if spec.kind != "mode":
            continue
        depth = 0
        cur: ScopeSpec | None = spec
        while cur is not None and cur.kind == "mode":
            depth += 1
            if depth > MAX_MODE_DEPTH:
                die(f"scopes.{spec.name}: mode chain depth exceeds max {MAX_MODE_DEPTH}")
            assert cur.parent is not None
            cur = by_name[cur.parent]
        if cur is not None and cur.kind == "panel":
            die(f"scopes.{spec.name}: mode cannot have panel scope '{cur.name}' as ancestor")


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
        spec = _parse_scope(name, raw, valid_views, slug_to_name, used_views)
        scopes.append(spec)
        by_name[name] = spec

    for spec in scopes:
        if spec.parent is not None and spec.parent not in by_name:
            die(f"scopes.{spec.name}.parent references unknown scope '{spec.parent}'")

    sorted_scopes = _topo_sort_scopes(scopes)
    _validate_scope_hierarchy(sorted_scopes, by_name)
    return sorted_scopes


def _hint_find_top_level(s: str, needle: str, ctx: str) -> int:
    depth = 0
    for i, ch in enumerate(s):
        if ch == "{":
            if depth > 0:
                die(f"{ctx}: nested '{{' in hint '{s}'")
            depth = 1
        elif ch == "}":
            if depth == 0:
                die(f"{ctx}: unmatched '}}' in hint '{s}'")
            depth = 0
        elif depth == 0 and ch == needle:
            return i
    if depth != 0:
        die(f"{ctx}: unclosed '{{' in hint '{s}'")
    return -1


def _hint_parse_atom(atom: str, valid_icons: set[str] | None, ctx: str) -> HintTok:
    if atom.startswith("{"):
        if not atom.endswith("}") or "{" in atom[1:-1] or "}" in atom[1:-1]:
            die(f"{ctx}: malformed icon macro '{atom}' (expected '{{icon}}' or '{{icon:text}}')")
        inner = atom[1:-1]
        if ":" in inner:
            icon, suffix = inner.split(":", 1)
            if not suffix:
                die(f"{ctx}: empty suffix in icon macro '{atom}'")
        else:
            icon, suffix = inner, ""
        if not SNAKE_RE.match(icon) or icon in ("nil", "len"):
            die(f"{ctx}: invalid icon name '{icon}' in hint macro '{atom}'")
        if valid_icons is not None and icon not in valid_icons:
            die(f"{ctx}: hint icon '{icon}' is not defined in res/icons/manifest.toml")
        kind = "mouse" if icon.startswith("mouse_") else "keycap"
        return HintTok(kind=kind, icon=icon, text=suffix)

    if "{" in atom or "}" in atom:
        die(f"{ctx}: malformed braces in hint token '{atom}'")
    suggestion = HINT_BARE_ICON_WORDS.get(atom.lower())
    if suggestion:
        die(f"{ctx}: bare hint word '{atom}' must use explicit icon macro '{suggestion}'")
    return HintTok(kind="keycap", icon="nil", text=atom)


def _hint_tokenize_keys(keys: str, valid_icons: set[str] | None, ctx: str) -> tuple[HintTok, ...]:
    toks: list[HintTok] = []
    depth = 0
    start = 0
    expect_atom = True

    for i in range(len(keys) + 1):
        ch = keys[i] if i < len(keys) else ""
        if ch == "{":
            if depth > 0:
                die(f"{ctx}: nested '{{' in hint keys '{keys}'")
            depth = 1
            continue
        if ch == "}":
            if depth == 0:
                die(f"{ctx}: unmatched '}}' in hint keys '{keys}'")
            depth = 0
            continue
        if i < len(keys) and (depth > 0 or ch not in ("+", "/")):
            continue

        atom = keys[start:i].strip()
        if not atom:
            die(f"{ctx}: empty token in hint keys '{keys}'")
        toks.append(_hint_parse_atom(atom, valid_icons, ctx))
        expect_atom = False

        if ch == "+":
            toks.append(HintTok(kind="plus", icon="nil", text=""))
            expect_atom = True
        elif ch == "/":
            toks.append(HintTok(kind="slash", icon="nil", text=""))
            expect_atom = True
        start = i + 1

    if depth != 0:
        die(f"{ctx}: unclosed '{{' in hint keys '{keys}'")
    if expect_atom or not toks:
        die(f"{ctx}: trailing operator or empty hint keys '{keys}'")
    return tuple(toks)


def _hint_tok_plain(tok: HintTok) -> str:
    if tok.kind == "plus":
        return "+"
    if tok.kind == "slash":
        return " / "
    if tok.icon == "nil":
        return tok.text
    if tok.icon == "mouse_left":
        if not tok.text:
            return "Click"
        if tok.text == "Drag":
            return "Left-Drag"
        if tok.text == "2×":
            return "Dbl-Click"
        return f"Left-{tok.text}"
    if tok.icon == "mouse_right":
        if not tok.text:
            return "Right-Click"
        return f"Right-{tok.text}"
    if tok.icon == "mouse_wheel":
        return f"Wheel {tok.text}" if tok.text else "Wheel"
    if tok.icon in HINT_ICON_PLAIN:
        base = HINT_ICON_PLAIN[tok.icon]
        return f"{base} {tok.text}" if tok.text else base
    return tok.text if tok.text else tok.icon


def parse_hint(
    raw_hint: str, label: str, valid_icons: set[str] | None, ctx: str
) -> tuple[str, tuple[HintItem, ...]]:
    items: list[HintItem] = []
    plain_parts: list[str] = []

    for seg in raw_hint.split("·"):
        seg = seg.strip()
        if not seg:
            die(f"{ctx}: empty segment in hint '{raw_hint}'")
        colon = _hint_find_top_level(seg, ":", ctx)
        if colon >= 0:
            keys_raw = seg[:colon].strip()
            action = seg[colon + 1 :].strip()
            if not keys_raw or not action:
                die(f"{ctx}: malformed 'keys: action' segment '{seg}' in hint")
            if "{" in action or "}" in action:
                die(f"{ctx}: braces are not allowed in hint action '{action}'")
            has_explicit_action = True
        else:
            keys_raw = seg
            action = label
            has_explicit_action = False

        toks = _hint_tokenize_keys(keys_raw, valid_icons, ctx)
        items.append(HintItem(toks=toks, action=action))
        keys_plain = "".join(_hint_tok_plain(t) for t in toks)
        plain_parts.append(f"{keys_plain}: {action}" if has_explicit_action else keys_plain)

    if not items:
        die(f"{ctx}: hint '{raw_hint}' defines no items")
    plain = _check_str_bounds(" · ".join(plain_parts), f"{ctx}.hint")
    return plain, tuple(items)


def _parse_cmd_shortcut(
    raw: dict,
    kind: str,
    fixed: bool,
    repeat: bool,
    label: str,
    valid_icons: set[str] | None,
    ctx: str,
) -> tuple[Shortcut, str, tuple[HintItem, ...], str]:
    sc_raw = _optional_str(raw, "shortcut", "", ctx)
    hint_raw = _optional_str(raw, "hint", "", ctx)
    if kind == "hint":
        if not hint_raw:
            die(f"{ctx}: kind='hint' requires a non-empty 'hint'")
        if sc_raw:
            die(f"{ctx}: kind='hint' must not specify a 'shortcut'")
        if fixed or repeat:
            die(f"{ctx}: kind='hint' cannot set 'fixed' or 'repeat'")
        hint_plain, hint_items = parse_hint(hint_raw, label, valid_icons, ctx)
        return Shortcut("", 0), hint_plain, hint_items, ""

    if hint_raw:
        die(f"{ctx}: only kind='hint' may specify a 'hint'")
    sc = shortcut_parse(sc_raw, ctx) if sc_raw else Shortcut("", 0)
    return sc, "", (), sc_raw


def _parse_cmd(
    scope_spec: ScopeSpec,
    name: str,
    raw: object,
    valid_icons: set[str] | None,
    name_to_scope: dict[str, str],
    slug_to_name: dict[str, str],
    seen_shortcuts: dict[tuple[str, str, int], str],
) -> CmdSpec:
    ctx = f"cmds.{scope_spec.name}.{name}"
    if not isinstance(raw, dict) or any(isinstance(v, dict) for v in raw.values()):
        die(f"{ctx}: must be a flat command table (quote dotted command names)")
    if "scope" in raw:
        die(f"{ctx}: redundant 'scope' field (already grouped under [cmds.{scope_spec.name}])")
    unknown = set(raw.keys()) - CMD_FIELDS
    if unknown:
        die(f"{ctx} has unknown field(s): {', '.join(sorted(unknown))}")

    if name in name_to_scope:
        die(f"duplicate command '{name}' in scopes '{name_to_scope[name]}' and '{scope_spec.name}'")
    name_to_scope[name] = scope_spec.name

    slug = _check_ident(name, "command", RESERVED_CMD_SLUGS, ("flag_", "conflict_"))
    if slug in slug_to_name:
        die(f"command '{name}' collides with '{slug_to_name[slug]}' on C identifier chrome_cmd_{slug}")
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

    sc, hint, hint_items, sc_raw = _parse_cmd_shortcut(
        raw, kind, fixed, repeat, label, valid_icons, ctx
    )
    if not sc.is_nil:
        sc_key = (scope_spec.name, sc.key, sc.mods)
        if sc_key in seen_shortcuts:
            die(
                f"duplicate shortcut '{sc_raw}' in scope '{scope_spec.name}' "
                f"for commands '{seen_shortcuts[sc_key]}' and '{name}'"
            )
        seen_shortcuts[sc_key] = name

    return CmdSpec(
        name=name, slug=slug, label=label, category=category, scope=scope_spec.name,
        kind=kind, fixed=fixed, repeat=repeat, icon=icon, shortcut=sc, hint=hint,
        hint_items=hint_items,
    )


def parse_cmds(
    raw_cmds: object, scopes_by_name: dict[str, ScopeSpec], valid_icons: set[str] | None
) -> list[CmdSpec]:
    if not isinstance(raw_cmds, dict) or not raw_cmds:
        die("manifest must define non-empty [cmds.<scope>] tables")

    cmds: list[CmdSpec] = []
    name_to_scope: dict[str, str] = {}
    slug_to_name: dict[str, str] = {}
    seen_shortcuts: dict[tuple[str, str, int], str] = {}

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
            cmds.append(
                _parse_cmd(
                    scope_spec, name, raw, valid_icons,
                    name_to_scope, slug_to_name, seen_shortcuts,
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


def c_str_lit(val: str) -> str:
    return f"str_lit({c_str(val)})"


def c_key(key: str) -> str:
    if len(key) > 1:
        return key
    if key == "\\":
        return "'\\\\'"
    if key == "'":
        return "'\\''"
    return f"'{key}'"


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
        flags.append("ui_cmd_flag_repeat")
    if cmd.fixed:
        flags.append("ui_cmd_flag_fixed")
    return " | ".join(flags) if flags else "ui_cmd_flag_nil"


def render_header(scopes: list[ScopeSpec], cmds: list[CmdSpec]) -> str:
    lines = [
        "/* cmd_db.h",
        "   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-cmds.py from src/chrome/cmds.toml. Do not edit.",
        "",
        "#pragma once",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// scopes & commands",
        "// -----------------------------------------------------------------------------",
        "",
        "enum chrome_scope_id : uint16_t",
        "{",
        "    chrome_scope_nil = 0,",
        f"    chrome_scope_{scopes[0].slug} = 1,",
        *[f"    chrome_scope_{s.slug}," for s in scopes[1:]],
        "    chrome_scope_builtin_len,",
        "};",
        "static_assert(sizeof(enum chrome_scope_id) == 2);",
        "static_assert(chrome_scope_nil == ui_scope_nil);",
        f"static_assert(chrome_scope_{scopes[0].slug} == ui_scope_global);",
        "",
        "enum chrome_cmd_id : uint32_t",
        "{",
        "    chrome_cmd_nil = 0,",
        *[f"    chrome_cmd_{c.slug}," for c in cmds],
        "    chrome_cmd_builtin_len,",
        "};",
        "static_assert(sizeof(enum chrome_cmd_id) == 4);",
        "static_assert(chrome_cmd_nil == ui_cmd_nil);",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// hints",
        "// -----------------------------------------------------------------------------",
        "",
        "enum chrome_hint_tok_kind : uint8_t",
        "{",
        "    chrome_hint_tok_keycap = 0,",
        "    chrome_hint_tok_mouse,",
        "    chrome_hint_tok_plus,",
        "    chrome_hint_tok_slash,",
        "};",
        "static_assert(sizeof(enum chrome_hint_tok_kind) == 1);",
        "",
        "struct chrome_hint_tok",
        "{",
        "    enum chrome_hint_tok_kind kind;",
        "    enum icon_id icon;",
        "    struct str text;",
        "};",
        "",
        "struct chrome_hint_item_spec",
        "{",
        "    uint16_t tok_off;",
        "    uint16_t tok_len;",
        "    struct str action;",
        "};",
        "",
        "struct chrome_hint_span",
        "{",
        "    uint16_t item_off;",
        "    uint16_t item_len;",
        "};",
        "",
    ]
    return "\n".join(lines)


def render_source(scopes: list[ScopeSpec], cmds: list[CmdSpec]) -> str:
    scope_slugs = {s.name: s.slug for s in scopes}

    lines = [
        "/* cmd_db.c",
        "   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026",
        "   FreeBSD-style copyright and disclaimer apply",
        "*/",
        "",
        "// Generated by scripts/update-cmds.py from src/chrome/cmds.toml. Do not edit.",
        "",
        "",
        "// -----------------------------------------------------------------------------",
        "// builtins",
        "// -----------------------------------------------------------------------------",
        "",
        "static const struct ui_scope_spec chrome_builtin_scopes[chrome_scope_builtin_len] = {",
    ]

    for s in scopes:
        parent_expr = f"chrome_scope_{scope_slugs[s.parent]}" if s.parent is not None else "chrome_scope_nil"
        lines += [
            f"    [chrome_scope_{s.slug}] = {{",
            f"        .name   = {c_str_lit(s.name)},",
            f"        .label  = {c_str_lit(s.label)},",
            f"        .kind   = ui_scope_kind_{s.kind},",
            f"        .parent = {parent_expr},",
            "    },",
        ]

    lines += [
        "};",
        "",
        "static const enum chrome_view chrome_builtin_scope_views[chrome_scope_builtin_len] = {",
        *[f"    [chrome_scope_{s.slug}] = chrome_view_{s.view}," for s in scopes],
        "};",
        "",
        "static const struct ui_cmd_spec chrome_builtin_cmds[chrome_cmd_builtin_len] = {",
    ]

    for c in cmds:
        sc_expr = (
            "{ 0 }"
            if c.shortcut.is_nil
            else f"{{ .key = {c_key(c.shortcut.key)}, .mods = {c_mods(c.shortcut.mods)} }}"
        )
        lines += [
            f"    [chrome_cmd_{c.slug}] = {{",
            f"        .name     = {c_str_lit(c.name)},",
            f"        .label    = {c_str_lit(c.label)},",
            f"        .category = {c_str_lit(c.category)},",
            *([f"        .hint     = {c_str_lit(c.hint)},"] if c.hint else []),
            f"        .icon     = icon_{c.icon},",
            f"        .scope    = chrome_scope_{scope_slugs[c.scope]},",
            f"        .kind     = ui_cmd_{c.kind},",
            f"        .flags    = {c_flags(c)},",
            f"        .shortcut = {sc_expr},",
            "    },",
        ]

    lines += ["};", ""]

    all_toks: list[HintTok] = []
    all_items: list[tuple[int, int, str]] = []
    cmd_spans: list[tuple[str, int, int]] = []
    for c in cmds:
        if not c.hint_items:
            continue
        item_off = len(all_items)
        for item in c.hint_items:
            tok_off = len(all_toks)
            all_toks.extend(item.toks)
            all_items.append((tok_off, len(item.toks), item.action))
        cmd_spans.append((c.slug, item_off, len(c.hint_items)))

    lines += ["static const struct chrome_hint_tok chrome_builtin_hint_toks[] = {"]
    for tok in all_toks:
        fields = [f".kind = chrome_hint_tok_{tok.kind}"]
        if tok.icon != "nil":
            fields.append(f".icon = icon_{tok.icon}")
        if tok.text:
            fields.append(f".text = {c_str_lit(tok.text)}")
        lines.append(f"    {{ {', '.join(fields)} }},")
    lines += ["};", "", "static const struct chrome_hint_item_spec chrome_builtin_hint_items[] = {"]
    for tok_off, tok_len, action in all_items:
        lines.append(
            f"    {{ .tok_off = {tok_off}, .tok_len = {tok_len}, .action = {c_str_lit(action)} }},"
        )
    lines += ["};", "", "static const struct chrome_hint_span chrome_builtin_hint_spans[chrome_cmd_builtin_len] = {"]
    for slug, item_off, item_len in cmd_spans:
        lines.append(f"    [chrome_cmd_{slug}] = {{ .item_off = {item_off}, .item_len = {item_len} }},")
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
