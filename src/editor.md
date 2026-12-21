# Module: `editor`

Interactive map canvas (`chrome_view_editor`), shared left tool-options drawer host
(`chrome_view_tool`), and modular per-tool dispatch vtable (`struct editor_tool_ops`).
Built on [`session`](session.md), [`ui`](ui.md), and [`chrome`](chrome.md) with zero
compile or link dependencies on [`panels`](panels.md).

> [`editor.h`](editor.h) exposes [`editor/editor.h`](editor/editor.h) (`struct editor_tool_ops`,
> `editor_register()`, `editor_set_tool_ops()`). [`editor.c`](editor.c) compiles
> `editor/*.c` and `editor/tools/*.c` as one unity translation unit (`build/obj/editor.o`).

## Files

| File | Role |
| :--- | :--- |
| [`editor.h`](editor.h), [`editor.c`](editor.c) | Umbrella header (`common.h`, `session.h`, `ui.h`, `chrome.h`, `editor/editor.h`) and unity TU. |
| [`editor/editor.h`](editor/editor.h) | Public `struct editor_tool_ops` vtable (`topics`, `init`, `free`, `enter`, `exit`, `layout`, `sync`, `panel_event`, `panel_elem`, `panel_elem_list`, `canvas_event`, `canvas_render`, optional `cancel_drag`, `inspect_tool`, `set_inspect`, `debug_dump`), `editor_register()`, and `editor_set_tool_ops()`. |
| [`editor/internal.h`](editor/internal.h) | Module-private declarations shared across `editor/*.c` and `editor/tools/*.c`: `struct editor`, mesh/area-geom/scatter cache, `editor_right_clicked()`, `editor_left_released()`, `editor_effective_snap()`, `editor_snap_curve_pt()`, `editor_entity_unlocked()`, `editor_any_unlocked()`, `editor_{op_,}asset_slot_{sync,event}()`, `editor_poll_tool_asset()`, `editor_resolve_portal_host()`, `editor_find_wall_snap()`, `struct editor_curve_edit`, `editor_curve_*()`, `editor_curve_target_*()`, `editor_curve_tool_*()`, `editor_render_invalidate()`, `editor_render_{area_op,empty_areas}()`, `editor_cache_area_geom()`, `editor_draw_*_preview()`, and concrete `editor_{select,path,wall,portal}_tool_ops`. |
| [`editor/editor.c`](editor/editor.c) | Refcounted `struct editor` host (`chrome_view_editor` marked `.default_back = true` on `chrome_slot_back`), `editor_init_tools()` / `editor_set_tool_ops()` vtable registry, shared asset-slot/wall-snap (including `map_kind_area_op` rings)/curve-tool helpers, entity cache invalidation on `session_topic_*`, and `enter`/`exit` transitions on tool switch or canvas hide/show. |
| [`editor/canvas.c`](editor/canvas.c) | Canvas input & command handling: undo/redo, `editor.pick` apply/cancel, `editor.ruler` drag, layer slot hotkeys `Alt+1..4`, Space/Right-drag pan vs. short right-click (`editor_right_clicked()`), `editor_effective_snap()` (`Shift` invert) & `editor_snap_curve_pt()` magnetic vertex/grid snap (including Area ring vertices), `canvas_event` delegation to active `editor_tool_ops` (which gets first dibs on wheel/mouse events), fallback bare-wheel / `Ctrl+Wheel` zoom to cursor, `=`/`-`/`Ctrl+0`/`Ctrl+1`, and `Ctrl+B` bookmark via `chrome_show_arg(chrome_view_history, 1)`. |
| [`editor/curve_edit.c`](editor/curve_edit.c), [`editor/curve_target.c`](editor/curve_target.c), [`editor/curve_render.c`](editor/curve_render.c) | Shared direct curve draw & edit controller (`editor_curve_start_draw()`, `editor_curve_bind_{entity,area_ring}()`, `editor_curve_event()`, `editor_curve_render()`): `curve_target.c` abstracts standalone Path/Wall curves (`ring_id == 0`, `>= 2` pts) and multi-ring Area curves (`ring_id > 0`, `>= 3` pts); click/pull C¹ Bezier drawing, loop-close snap, `Backspace`/`Enter`/short-right-click, and screen-space direct handle editing (cubic/quad tangent handles, vertices, inner corner fillets, edge midpoint bulges, off-center cubic bends, vertex/handle delete, smooth toggle, sibling ring outlines, and live amber/red geometry limit & `cross_hits` centerline highlights). |
| [`editor/render.c`](editor/render.c), [`editor/render_entities.c`](editor/render_entities.c), [`editor/render_areas.c`](editor/render_areas.c) | Canvas viewport renderer: paper/grid frame, square/hex grid lines, level background texture (`assets_db_tex_get()` canvas LRU with thumb fallback) & `bg_pick` live draft preview, multi-level `render_target_blur()`, world-space `render_proj` entity & Area extrusion rendering with bounded mesh/geom/scatter caching (`editor_render_entities()`, `editor_render_area_op()` for Floor+border, Wall+hosted portals, Path, Scatter with live-audition pick overrides, and `editor_render_empty_areas()` wireframes/wash), `wall_end` caps, hosted/freestanding portal poses & state badges, `alpha_mask` Highlight Tint wash (`session_highlight_active()`), tool preview helpers (`editor_draw_*_preview()`), `canvas_render` delegation (`editor_tool_layers = 4` reserved layers), ruler overlay, cursor readout pill, and active-layer indicator pill. |
| [`editor/tool_panel.c`](editor/tool_panel.c) | Left tool options drawer (`chrome_view_tool` on `chrome_slot_left`, `chrome_drawer_alloc()`): mounts each tool's owned `ui_layout_tree` via `ui_sublayout()` (`select.` at top, scrollable `area.`..`light.` container below), toggles visibility via `ui_node_visible()` without rebuilding, resolves `<tool>.<id>` and unprefixed `<id>` (falling back from `select.` to the delegated inspector sub-tool), and drives dual-subtree `Select → Inspector` reuse via `inspect_tool` / `set_inspect`. |
| [`editor/tools/select_tree.c`](editor/tools/select_tree.c), [`editor/tools/select.c`](editor/tools/select.c) | Universal `Select` (`V`) tool: pinned Selection Filters (Path/Wall/Portal icon toggles with `Alt+Click` solo + Layer scope dropdown governing both canvas picking and tree), `Objects` searchable multi-select Layer → Entity (+ nested Portal) `ui_tree` with `16×16` thumbs, amber/red geometry-limit warning badges & Layer bulk-select, `Inspector` shared header (summary, geometry-limit reason label, Layer move, Delete, mixed kind chips) + delegated tool subtree reuse, canvas pick/marquee/move/portal slide/double-click node edit, and `Delete`/`Ctrl+A`/`Esc`/arrow nudge. |
| [`editor/tools/path.c`](editor/tools/path.c) | Dual-mode `Path` (`P`) Creation tool & Inspector (`set_inspect`): `chrome_asset_slot` (tool binding or amber live-audition entity pick), uniform `Scale` (`1.00x` = natural `256 px/cell` size), Join (`Miter`/`Bevel`/`Round`), Tint, `Flip` (`F`), `Closed` (`C`), `Auto-Smooth` (`S`), Start/End fade/triangle/taper controls, and shared `editor_curve_edit` canvas draw + immediate post-finish handle editing. |
| [`editor/tools/wall.c`](editor/tools/wall.c) | Dual-mode `Wall` (`W`) Creation tool & Inspector (`set_inspect`): `chrome_asset_slot` with automatic `session_resolve_wall_end()` cap lookup, uniform `Scale` (`1.00x` = natural `256 px/cell` size), `Flip` (`F`), Join, Height (`Infinite`/`Layer`), Light (`Opaque`/`Translucent`/`None` + tint/opacity), `End Caps` (`E`), `Closed` (`C`), `Auto-Smooth` (`S`), Tint, and shared `editor_curve_edit` draw + post-finish handle editing. |
| [`editor/tools/portal.c`](editor/tools/portal.c) | Dual-mode `Portal` (`D`) Creation tool & Inspector (`set_inspect`): `chrome_asset_slot`, uniform `Scale` (`1.00x` = natural `256 px/cell` size), `Angle` (`0–360°` freestanding rotation; shows evaluated wall tangent & disables for wall-hosted portals), `Offset` (lateral wall-normal offset), `Flip` (`F`), `Cut Wall` (`C`) + `Cut W` cutout width multiplier, Light (`Closed`/`Open`/`Window` + tint/opacity), `Snap to Walls` (`S`), magnetic wall snapping with live non-destructive split preview, click/drag-to-scale placement, freestanding `Alt`/empty placement, idle `Esc` -> `Select`, and `Wheel`/`Shift+Wheel`/`Alt+Wheel` rotation, scale, & flip controls. |
| [`editor/tools/stub.c`](editor/tools/stub.c) | Default `editor_stub_tool_ops` placeholder for unimplemented tools (`Area`, `Brush`, `Object`, `Text`, `Light`) rendering tool title, live shortcut binding badge, and milestone copy. |

## Contracts

- **Module DAG isolation**: `src/editor*` never `#include`s `panels.h` and exports
  zero `panels_*` undefined symbols in `build/obj/editor.o`. Cross-view triggers
  such as `Ctrl+B` dispatch cleanly via `chrome_show_arg(chrome_view_history, 1)`.
- **Zero-rebuild tool switching & dual-subtree Inspector reuse**: each tool owns
  its own `ui_layout_tree` (built in `init()`, torn down via
  `ui_layout_free_widgets()` + `ui_layout_tree_free()` in `free()`).
  `editor_tool_panel_init()` mounts all 9 tool layouts once via prefixed
  `ui_sublayout()` slots (`"select."` above a scrollable container holding
  `"area."`..`"light."`) and toggles `ui_node_visible()` on `session_topic_tool`
  / `session_topic_selection`. When `Select → Inspector` shows a homogeneous
  editable selection, `tool_panel.c` calls `set_inspect(ids, len)` and reveals
  the target tool's mounted sublayout directly beneath `Select`'s header strip
  without duplicating any controls.
- **Hot-swappable tool implementations**: `editor_set_tool_ops(tool, ops)` can
  be called before or after `editor_register()`, cleanly detaching the old slot
  via `ui_layout_set_sublayout()`, invoking `exit`/`free` on the previous tool,
  and calling `init`/mount/`sync`/`enter` on the new ops.
