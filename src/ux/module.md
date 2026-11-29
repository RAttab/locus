# Module: `ux`

Where all concrete user interfaces in Locus are built and controlled. While
[`ui`](../ui/module.md) provides reusable, domain-agnostic widgets (`ui_button`,
`ui_tree`, `ui_panel`), `ux` implements every actual screen and panel of the
application (`ux_*` views: map canvas, toolbar, status bar, and upcoming layer,
asset, and tool inspectors), wires them to [`editor`](../editor/module.md)
state, and coordinates view visibility, screen slots, global shortcuts, and
status logging.

## Files

| File | Role |
| :--- | :--- |
| [`../ux.h`](../ux.h) | Umbrella header (`common.h`, `ui.h`, `ux/types.h`, `ux/ux.h`). |
| [`../ux.c`](../ux.c) | Unity translation unit `#include`-ing `ux/ux.c`. |
| [`types.h`](types.h) | `enum status_type : uint8_t` (`st_info`, `st_warn`, `st_error`). |
| [`ux.h`](ux.h) | Slot/view enums, `struct ux_view_state` interface, visibility & logging APIs. |
| [`ux.c`](ux.c) | Slot manager, event/render frame dispatchers, `ux_show`/`hide`/`toggle`, `ux_log*`. |
| [`ux_toolbar.c`](ux_toolbar.c) | Draft top toolbar (`new`, `open`, `save` buttons) — *not yet `#include`d in `src/ux.c`*. |
| [`ux_views.h`](ux_views.h) | Stale view declarations from pre-extraction codebase — *unreferenced*. |

## Slots & Views Architecture

`ux` maintains a static registry `ux.views[ux_view_len]` of `struct ux_view_state`
objects and an active slot table `ux.slots[ux_slot_len]`:

- **Fixed chrome views** (always active, not slot-managed):
  - `ux_view_toolbar`: Full-width top bar (`ui_layout_up_down`).
  - `ux_view_status`: Full-width bottom status bar (`ui_layout_down_up`).
- **Dockable slots (`enum ux_slot` bitmask)**:
  - `ux_slot_back` (`1 << 0`): Full-window background canvas (e.g., `ux_view_editor`).
  - `ux_slot_left` (`1 << 3`): Left side panel docked between toolbar and status bar.
  - `ux_slot_right` (`1 << 1`): Right side panel docked between toolbar and status bar.

Each view populates a `struct ux_view_state`:
- `state`: Opaque view-owned state pointer.
- `slots`: Bitmask of `enum ux_slot` positions the view is allowed to occupy.
- `panel`: Optional `struct ui_panel *` managed automatically on show/hide/event/render.
- `fn`: Optional callbacks `{ free, show, hide, event, render }`.

## Event vs. Render Ordering

Input priority is the **exact inverse** of draw depth so floating UI panels
consume clicks/keys before the canvas sees them:

| Phase | Order |
| :--- | :--- |
| **`ux_event()`** | `ux_event_shortcuts()` (`Alt+<key>`) -> `toolbar` -> `status` -> `slot_left` -> `slot_right` -> `slot_back` |
| **`ux_render()`** | `slot_back` (base layers) -> `render_layer_push_max()` -> `toolbar`, `status`, `slot_left`, `slot_right` -> `render_layer_push_max()` -> `ui_tooltip_render()` |

If a view has an attached `panel`, `ux_event()` runs `ui_panel_event()` before
`state->fn.event()` (auto-hiding on close button or skipping if hidden) and
`ui_panel_event_consume()` afterward to swallow unhandled keys/clicks inside the
panel bounds. `ux_cursor_panel()` returns whichever visible panel currently
contains the mouse cursor.

## Status Logging

`ux_log(type, fmt, ...)`, `ux_logv()`, and `ux_log_msg()` format `<inf>`,
`<wrn>`, or `<err>` messages (up to 256 bytes; no-op before `ux_init()`).
Currently writes to `stderr` until `ux_view_status` is wired.

## Gotchas

- `ux` is mid-transition: `ux_toolbar_alloc()` is called in `ux_init()` without
  `ux_toolbar.c` being included, and `ux_reset()` calls `ux_show(ux_view_editor)`
  before an editor view allocator is registered (see
  [`docs/todo.md`](../../docs/todo.md)).
