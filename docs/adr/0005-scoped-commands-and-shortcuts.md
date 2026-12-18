# ADR-0005: TOML-Driven Scoped Command Registry & Keybinding Dispatch

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-11 |
| **Status** | Accepted |
| **Modules** | [`src/chrome/cmds.toml`](../../src/chrome/cmds.toml), `src/ui/ui_{scope,cmd,shortcut}.*`, `src/chrome/{cmd_cfg,shortcuts}.c` |

## Context

Locus's UX relies on bare-letter shortcuts that change meaning by active tool
and sub-mode (e.g., `A` for Area, `S` for Square inside Area), global fixed
system shortcuts (`Ctrl+S`, `?`), user remapping, conflict detection, and
passive mouse/modifier control hints (`Wheel`, `Shift+Wheel`) shown in `?` help
and the status bar.

## Decision

1. **Declarative `cmds.toml` manifest + `make cmds` codegen**: Built-in scopes
   and commands are declared concisely in [`src/chrome/cmds.toml`](../../src/chrome/cmds.toml)
   and compiled by `scripts/update-cmds.py` into `src/chrome/cmd_db.{h,c}`,
   validating conflicts at generation time (`cmds-check` in `make check`).
2. **Frame pre-resolution + polling-first widget activation**: `ux_event()`
   runs `ui_cmd_dispatch()` once per frame (skipping keys owned by focused
   widgets via `ui_focus_wants_key()`), consumes the winning `ev_key`, and
   latches the triggered command. Widgets (`ui_button`, `ui_checkbox`) and menus
   just bind `.cmd` and keep a single polling code path (no action callbacks).
3. **Hierarchical active scope stack**: Priority order
   `global < canvas < mode (up to 5) < focused panel`. Inner scopes shadow outer
   scopes at runtime; conflict checking distinguishes hard **`same`**-scope
   collisions from cross-scope **`shadow`** notices, while mutually exclusive
   sibling modes never conflict.
4. **Fixed system shortcuts + delta-only `~/.locus/locus.cfg` persistence**:
   System commands (`Ctrl+N/O/S`, `?`) carry `fixed = true` (rejected on remap).
   User overrides save as delta-only `(keybindings ...)` via
   `config_splice_form()`, coexisting with `(window ...)` and future
   `(session ...)`.
5. **Passive `kind = "hint"` entries**: Mouse/modifier hints (`Left Drag`,
   `Wheel`, `Shift+Wheel`) live in the same registry—skipped by keyboard
   dispatch/conflict checks, surfaced in `?` help and the bottom-bar hint strip.
6. **Input ergonomics**: Canonicalize shifted punctuation (`Shift+/` → `?`);
   `Escape` blurs a focused bare `ui_input` so single-letter tool shortcuts
   resume immediately without clicking away. Ship a read-only `?` modal with
   live filter and `All`/`Active`/`Conflicts` tabs.

## Options Considered

- **Decentralized per-view `init()` registration or widget-owned shortcuts**:
  Rejected; makes global conflict validation, `?` help introspection, and
  consistent menu/button sharing brittle.
- **Hand-maintained C descriptor table or X-macros**: Initially prototyped as a
  hand-written C table, then replaced by `cmds.toml` + `make cmds` (matching
  `res/icons/manifest.toml`) before editor commands scaled up.
- **Forbidding mode scopes from shadowing globals**: Rejected; bare-letter
  sub-mode shortcuts require inner-wins shadowing with explicit shadow notices.
- **Interactive key-capture remapping inside `?` modal in v1**: Deferred;
  read-only `?` modal + `~/.locus/locus.cfg` covers inspection and remapping
  with minimal complexity.

## Consequences

- Adding any editor tool shortcut or contextual mouse hint is a 1-line edit in
  `src/ux/cmds.toml` + `make cmds`, automatically populating tooltips, `?` help,
  and the status-bar hint strip.
