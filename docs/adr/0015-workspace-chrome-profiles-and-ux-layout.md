# ADR-0015: Workspace Chrome, Per-Tool Asset Filter Profiles & `src/ux/` View Layout

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-15 |
| **Status** | Accepted |
| **Modules** | [`src/chrome.md`](../../src/chrome.md), [`src/assets.md`](../../src/assets.md), [`src/map.md`](../../src/map.md), [`src/engine.md`](../../src/engine.md), [`docs/chrome.md`](../chrome.md) |

## Context

Implementing [ADR-0007](0007-editor-workspace-chrome.md) (vertical-first
workspace chrome, overlay drawers, `24px` bottom status bar, Unified Scene
drawer) alongside the editor canvas, Map & Grid drawer, and History drawer
required resolving concrete interaction rules, persistence boundaries, shader
support, and `src/ux/` file organization before migrating views off the legacy
top toolbar (`ux_toolbar.c`).

## Decision

1. **Startup & legacy sandboxes**:
   - Launch directly into `ux_view_editor` (`Select` tool active).
   - Keep `ux_view_showcase` and `ux_view_light` registered strictly for
     headless automation scripts and unit tests (no UI entries in the Locus `≡`
     menu; their legacy `Alt+1`, `Alt+2`, and `L` bindings are retired so
     `Alt+1..0`, `L`, and `X` belong to layers, Lighting, and Assets).
2. **Independent active tool vs. structure drawers & overlay geometry**:
   - Canvas (`ux_slot_back`) spans `(x = rail_w, y = 0, w = win_w - rail_w,
     h = win_h - status_h)`. `ux_slot_left` (`~250px` default, right-edge
     resizable) and `ux_slot_right` (left-edge resizable) overlay the canvas
     using opaque `ui_st.bg.panel` surfaces and `1px` `border.strong` borders
     with zero canvas reflow.
   - A centralized `struct ux_editor` state owned by `ux_view_editor`
     (`src/ux/editor/editor.h`) owns the active `struct map`, `struct hist_tree`,
     camera, active tool, status toggles, and change generation counters.
   - Separate `ux_slot_left` views (`ux_view_tool`, `ux_view_map` `M`,
     `ux_view_scene` `Y`, `ux_view_history` `H`) share `ux_editor`. The middle
     rail always highlights the single active drawing tool (`V..L`). Toggling
     `M`/`Y`/`H` opens that structure drawer *without* changing the active tool;
     toggling it off restores the previous Left Drawer state (active tool drawer
     or collapsed). Clicking the already-active tool icon toggles its tool
     drawer.
3. **Rail shortcut badges & live status-bar behavior**:
   - `38px` 1-col Left Icon Rail renders `28x28` buttons with a small
     bottom-right monospace shortcut badge dynamically derived from
     `ui_cmd_shortcut(cmd)` (omitted if unbound or a multi-key chord) plus hover
     tooltips.
   - `ux_log()` messages temporarily replace the center Live Contextual Hints
     strip in `ux_view_status` (`4s` info / `6s` warn & error, semantic icon +
     color, click to dismiss early, `engine_wake_at()`), then restore live hints.
   - Bottom-bar **Level** and **Layer** quick-switchers open transient
     `ui_overlay_popup` popovers: clicking inline eye/lock toggles keeps the
     popover open; clicking a level/layer activates it and closes; outside click
     or `Esc` dismisses.
4. **All 9 tools selectable & per-tool saved Assets filter profiles**:
   - All 9 rail tools (`V, A, B, P, W, D, O, T, L`) are selectable immediately
     (activating their `cmds.toml` tool scope, live hints, and Right Assets
     auto-filtering; unimplemented tools display a terse placeholder drawer
     until their respective stages land).
   - Right Assets drawer (`X`) auto-opens on asset-backed tools (`A, B, P, W, D,
     O, L`) and auto-hides on non-asset tools (`V, T`) unless pinned/hidden by
     the user.
   - `~/.locus/assets.cfg` persists independent `struct assets_ui_cfg` filter
     profiles per tool/context key (e.g., `area`, `brush`, `path`, `wall`,
     `portal`, `object`, `light`, `level_bg`), plus the default `(ui ...)`
     profile for no-tool / all-assets browsing, so switching tools restores
     each tool's search query, tags, packs, and kind filter cleanly.
5. **Interactive Ruler mode, GPU lower-level blur & git-style History graph**:
   - The `Ruler` status-bar toggle pushes an interactive drag-to-measure mode
     (`editor.ruler` scope): left-drag draws a temporary canvas measurement line
     with Euclidean & grid distance in map units (`ft`/`m`/`mi`/`km`/`cells`),
     `Shift` snaps, and `Esc` or clicking Ruler exits.
   - Transparent level underlay (**"Show & blur level below"**) renders via a
     reusable 2-pass separable Gaussian blur in `engine` (`blur.frag` reusing
     `light_fs.vert` + half-res offscreen `render_target`), composited slightly
     dimmed beneath the active level.
   - **History (`H`)** renders a compact git-style vertical branch graph inside
     a `ui_scroll` well (single vertical spine for linear edits, parallel branch
     lanes on divergence, active spine highlighted, click-to-jump) plus a top
     Bookmarks quick-jump section when bookmarks exist.
   - **Locus `≡` menu** wires a live **New Map (`Ctrl+N`)** modal and a live
     **Preferences & Presets** modal (persisting `(default-layers ...)` and
     `(map-presets ...)` in `~/.locus/locus.cfg`); `Open`/`Save`/`Save As`/
     `Export` appear disabled until the `Persist` stage. All Map (`M`) and Scene
     (`Y`) edits are history-backed from day one.
   - **Harmonized Grid / Print sizing, Unit System & User Map Presets**: A shared
     `ux_grid_form` component (`src/ux/ux_grid_form.c`) unifies **New Map**,
     **Preferences → Map Presets**, and **Map & Grid (`M`)** with identical
     labels, inline `ui_input` `.suffix` unit tags (`in`/`mm`/`PPI`/`px`),
     quick-select chips (`1.0"`/`0.5"` in Imperial, `25mm`/`12.5mm` in Metric;
     `70`/`100`/`140` px/cell in `Grid / VTT` mode, `150`/`300` PPI in
     `Print / Paper` mode and `Map & Grid`), and summaries. Drawing tools
     operate in unitless grid cells while physical print sizes follow a global
     **`Imperial` | `Metric`** preference (`Preferences → General`, persisted as
     `(units imperial|metric)` in `~/.locus/locus.cfg`; resolution stays in
     `PPI`). `New Map` (auto-fitting its height to active mode) and `Map Presets`
     provide a 2-way `Grid / VTT` vs. `Print / Paper` sizing toggle
     (single-sheet ISO/US/ANSI paper catalog + Custom `in`/`mm`, Portrait/Landscape
     swap, and margin deriving `W × H` cells via `map_paper_fit_cells()`).
     Built-in presets are read-only (duplicable / settable as default); user
     presets can be saved/updated inline in `New Map`, snapshotted from
     `Map & Grid`, or managed in `Preferences → Map Presets`.
6. **`src/ux/` view file organization convention**:
   - Multi-file views live in `src/ux/<view>/`: optional `<view>.h` (cross-view
     API included in `src/ux.h`), `ui.c` (state struct + widgets +
     `ui_layout_build`), cohesive feature/sub-component `.c` files (e.g.,
     `render.c` for canvas/graph views, `popovers.c`, `prefs.c`, `hist.c`,
     `new_map.c` — each `<= ~600` lines), and `<view>.c` (lifecycle, top-level
     event dispatch, element lookup).
   - Small self-contained views (`<= ~450` lines) may remain a single
     `src/ux/ux_<name>.c` file.
7. **Two-mode Left ↔ Right Assets interaction & Live-Audition Picking**
   ([mock](mocks/0015-asset-picker-modes.html)):
   - Left-panel asset bindings use a reusable `ux_asset_slot` widget (`34px`
     row with `26×26` swatch, name, subtitle, and optional paired Clear `×`).
   - **Tool-Binding** uses cool blue (`ui_st.accent`): single-click in Assets
     immediately updates the active drawing tool's asset.
   - **Live-Audition Picking** (Level Floor in `Scene`, reusable by future
     property pickers) uses warm amber (`ui_st.pick`) across the active
     `ux_asset_slot`, the Right Assets drawer outline (`panel.docked_pick`) and
     `Cancel`/`Apply` pick banner, tile selection (`tile_grid_pick`, with a
     quiet `"Current"` corner tag on the pre-pick tile), the `1px` canvas map
     frame, and the bottom status bar hint (`editor.pick` scope). Single-click
     or Arrow keys preview live on-canvas with zero map/history mutation
     (replacing the floating hover preview popover with a compact tooltip);
     draft `Scale`/`Tint` edits stay live; `Apply`/double-click/`Enter` commits
     as 1 undo step; `Esc`/`Cancel`/tool or level switch/closing Assets reverts
     cleanly and restores Assets to the active tool's profile.

## Options Considered

- **Single `ux_view_left_drawer` container swapping internal pages**: Rejected;
  separate `ux_slot_left` views integrate natively with `ux_show()`/`ux_toggle()`,
  slot eviction, and `(ux.show scene)` / `(pos scene.layers)` automation scripts.
- **Single shared `assets.cfg` `(ui ...)` filter overwritten on tool switch**:
  Rejected; switching from `Brush` (`"stone"`) to `Object` (`"table"`) and back
  would clobber per-tool search/tag/pack state.
- **Viewport edge rulers instead of drag-to-measure Ruler**: Rejected; direct
  on-canvas distance measurement in map units is immediately useful for TTRPG
  room spans and spell/movement ranges.
- **Strict phase-split (`layout.c`/`event.c`/`render.c`) per `src/ux/` view**:
  Rejected; retained `ui_layout_build` drawers have minimal custom `render()`
  code, whereas vertical sub-component files match existing `src/ux/assets/` and
  keep feature edits localized.

## Consequences

- `src/ux/ux_toolbar.c` is replaced by `src/ux/ux_rail.c` and `src/ux/status/`.
- `assets.cfg` gains backward-compatible `(ui-profiles (profile "<key>" ...) ...)`
  forms alongside `(ui ...)`.
- `engine` gains a reusable `render_target_blur()` helper and embedded
  `res/shaders/blur.frag`.
- `map` gains the paper catalog (`map_paper_*`, `map_paper_fit_cells()`) and
  `(map-presets ...)` user preset persistence in `src/map/preset.{h,c}`.
- `ux` shares grid/sizing controls across `New Map`, `Preferences → Map Presets`,
  and `Map & Grid` via `src/ux/ux_grid_form.c`.
