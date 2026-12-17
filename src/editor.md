# Module: `editor`

Interactive map canvas (`ux_view_editor`), shared left tool-options drawer host
(`ux_view_tool`), and modular per-tool dispatch vtable (`struct editor_tool_ops`).
Built on [`session`](session.md), [`ui`](ui.md), and [`ux`](ux.md) with zero
compile or link dependencies on [`panels`](panels.md).

> [`editor.h`](editor.h) exposes [`editor/editor.h`](editor/editor.h) (`struct editor_tool_ops`,
> `editor_register()`, `editor_set_tool_ops()`). [`editor.c`](editor.c) compiles
> `editor/*.c` and `editor/tools/*.c` as one unity translation unit (`build/obj/editor.o`).

## Files

| File | Role |
| :--- | :--- |
| [`editor.h`](editor.h), [`editor.c`](editor.c) | Umbrella header (`common.h`, `session.h`, `ui.h`, `ux.h`, `editor/editor.h`) and unity TU. |
| [`editor/editor.h`](editor/editor.h) | Public `struct editor_tool_ops` vtable (`topics`, `init`, `free`, `enter`, `exit`, `build`, `sync`, `panel_event`, `panel_elem`, `panel_elem_list`, `canvas_event`, `canvas_render`), `editor_register()`, and `editor_set_tool_ops()`. |
| [`editor/editor.c`](editor/editor.c) | Refcounted `struct editor` host (`ux_view_editor` marked `.default_back = true` on `ux_slot_back`), tool vtable registry (`editor_set_tool_ops()`), and `enter`/`exit` transitions on tool switch or canvas hide/show. |
| [`editor/canvas.c`](editor/canvas.c) | Canvas input & command handling: undo/redo, `editor.pick` apply/cancel, `editor.ruler` drag, layer slot hotkeys `Alt+1..4`, Space/Right-drag pan, wheel/ctrl-wheel zoom, `=`/`-`/`Ctrl+0`/`Ctrl+1`, `Ctrl+B` bookmark via `ux_show_arg(ux_view_history, 1)`, and `canvas_event` delegation to active `editor_tool_ops`. |
| [`editor/render.c`](editor/render.c) | Canvas viewport renderer: paper/grid frame, square/hex grid lines, level background texture & `bg_pick` live draft preview, multi-level `render_target_blur()`, `canvas_render` delegation (`editor_tool_layers = 4` reserved layers), ruler overlay, cursor readout pill, and active-layer indicator pill. |
| [`editor/tool_panel.c`](editor/tool_panel.c) | Left tool options drawer (`ux_view_tool` on `ux_slot_left`, `ux_drawer_alloc()`): retains one `.hidden` `ui_col` subtree per `enum session_tool` (`select.`..`light.`), toggles visibility via `ui_node_visible()` without rebuilding, resolves both `<tool>.<id>` and unprefixed `<id>` for active tool, and forwards `sync`/`panel_*` hooks to active `editor_tool_ops`. |
| [`editor/tools/stub.c`](editor/tools/stub.c) | Default `editor_stub_tool_ops` implementation for `Select..Light` rendering tool title, live shortcut binding badge, and milestone guidance copy. |

## Contracts

- **Module DAG isolation**: `src/editor*` never `#include`s `panels.h` and exports
  zero `panels_*` undefined symbols in `build/obj/editor.o`. Cross-view triggers
  such as `Ctrl+B` dispatch cleanly via `ux_show_arg(ux_view_history, 1)`.
- **Zero-rebuild tool switching**: `editor_tool_panel_init()` constructs all 9
  tool subtrees once inside prefixed `ui_col` containers (`"select."`..`"light."`)
  and toggles `ui_node_visible()` on `session_topic_tool`, forwarding `sync`
  only when `ops->topics | ux_topic_cmds` match.
- **Hot-swappable tool implementations**: `editor_set_tool_ops(tool, ops)` can
  be called before or after `editor_register()`, cleanly invoking `exit`/`free` on
  the previous slot, rebuilding the tool's `ui_col` subtree, and calling `init`/
  `sync`/`enter` on the new ops.
