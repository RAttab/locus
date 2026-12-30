# UX — Workspace & Interaction Design

Target user experience, workspace chrome, panel layout, and input grammar for
the Locus map editor. Visual styling adheres strictly to
[`docs/visual.md`](visual.md); domain semantics live in
[`docs/project.md`](project.md); current implementation details live in
[`src/chrome.md`](../src/chrome.md), [`src/panels.md`](../src/panels.md), and
[`src/editor.md`](../src/editor.md).

## Ergonomic Principles

- **Maximize vertical space**: Desktop displays have far more horizontal room
  than vertical (and vertical height contends with window chrome and taskbars).
  Locus uses **no top toolbar**—filename and unsaved `*` state live in the OS
  window titlebar.
- **Zero canvas reflow**: Tool and Assets drawers open as **full-height
  overlays** over the map canvas so toggling panels never pans or shifts the
  map.
- **Keyboard for UX, mouse for canvas**: Bare letter keys switch tools and
  sub-modes (`ui_scope`/`ui_cmd`), `Alt+1..9, Alt+0` switches height-class layers, and
  canvas authoring stays mouse-centric without requiring middle-click.
- **Instant resume**: Reopening Locus restores the exact prior session (map,
  camera, level, layer, active tool/options, drawers, filters, and toggles).

## Workspace Chrome Layout

```text
┌────┬──────────────────────┬─────────────────────────────┬──────────────────┐
│ ≡  │                      │                             │                  │
│────│  Left Drawer         │                             │  Right Drawer    │
│ V  │  (Overlay, full-H)   │                             │  (Overlay,       │
│ A  │                      │         Map Canvas          │   full-H,        │
│ B  │  Active Tool Options │       (chrome_slot_back)    │   resizable)     │
│ P  │  OR                  │                             │                  │
│ W  │  Map / Scene / Hist  │                             │  Assets Browser  │
│ D  │                      │                             │  (auto-filtered  │
│ O  │                      │                             │   to active      │
│ T  │                      │                             │   tool kind)     │
│ L  │                      │                             │                  │
│    │                      │                             │                  │
│────│                      │                             │                  │
│ M  │                      │                             │                  │
│ Y  │                      │                             │                  │
│ H  │                      │                             │                  │
│ X  │                      │                             │                  │
├────┴──────────────────────┴─────────────────────────────┴──────────────────┤
│ [L1: Ground ▾] [[3] Tables ▾] │ Live Contextual Hints │ 10,07 │ toggles │% │
└────────────────────────────────────────────────────────────────────────────┘
```

### 1. Left Icon Rail (`38px` wide, 1-column, icon + corner shortcut badge + tooltips)

Every rail button carries a tooltip with its shortcut (`ui_tooltip_set_cmd()`)
and tool/drawer buttons render a small bottom-right monospace corner badge
derived dynamically from `ui_cmd_shortcut()` when bound to a single key.

| Group | Item | Key | Action |
| :--- | :--- | :--- | :--- |
| **App** | **Locus Menu (`≡`)** | — | Dropdown: New (`Ctrl+N`), Open (`Ctrl+O`), Save (`Ctrl+S`), Save As (`Ctrl+Shift+S`), Export (`Ctrl+E`), Preferences & Presets (`Ctrl+,`), Shortcuts (`?`), Performance HUD (`F3`), Quit. |
| **Tools** | **Select / Edit** | `V` | Collapsible Selection Filters (Kind + Layer scope), searchable `Items` tree (`Areas` & `Groups` top groups + Layer hierarchy, `16×16` thumbs, Layer bulk-select, cross-layer/Z-order drag-and-drop) & `Inspector` (reusing active entity tool controls, including in-place Area boolean reshaping), canvas pick/marquee/move/portal-slide, and double-click curve/text/group edit. |
| | **Area** | `A` | Abstract multi-ring shape creation (`R` Rect, `E` Ellipse, `C` Curve/Poly, `F` Freehand, `Shift+B` Circle Brush with `Radius`/`Roughness`), booleans (`1`–`4`, auto-switching to `Union` after creating an Area, `Alt+Drag` Subtract), curve editing, and live extrusions/scatters (`[All \| Pick]` ring/island targeting). |
| | **Terrain Brush** | `B` | Stacked per-layer sparse `R8` soft-mask floor brush (`1` Paint / `2` Erase with `Active`/`All` scope / `3` Smooth, `floor` assets, per-layer mask stack). |
| | **Path** | `P` | Direct textured polyline/curve paths (`path` assets). |
| | **Wall** | `W` | Direct top-down or perspective walls (`wall` assets). |
| | **Portal** | `D` | Non-destructive wall-splitting doors & windows (`portal` assets). |
| | **Object** | `O` | Object/furniture stamps, variation jitter, and Prefabs (`object` / `prefab` assets). |
| | **Text** | `T` | World-space labels & callouts using system/embedded fonts. |
| | **Lighting** | `L` | Level ambiance, Sun/Moon, light sources (`light` assets), and Layer shadow heights. |
| **Drawers** | **Map & Grid** | `M` | Map name, summary & `Save as Preset`, 4-edge expand/crop (grid cells), harmonized Grid & Scale controls (`Grid Type`, cell scale/unit, physical cell size `1.0"`/`0.5"` or `25mm`/`12.5mm` per global Imperial/Metric unit setting, `150`/`300` PPI), line style/color, snap divisions. |
| *(bottom)* | **Scene** | `Y` | Levels (list, floor background, blur level below) and Height-Class Layers (`[1..9,0]` slot, shadow height, visibility, lock, print/export). |
| | **History** | `H` | Branching undo/redo tree and named session bookmarks. |
| | **Assets Toggle** | `X` | Show/hide the Right Assets drawer (auto-opens on asset-backed tools). |

### 2. Overlay Drawers

- **Left Drawer (`~250px` wide, full vertical height above status bar)**: Opens
  immediately right of the Left Rail. Clicking the active rail button or
  pressing the drawer collapse shortcut hides it to maximize canvas view.
- **Right Assets Drawer (`~300–360px` wide, resizable left edge, full height)**:
  Implemented by `panels/assets` (`chrome_view_assets`). Auto-filters to the active
  tool's required asset kind (`floor` for Brush/Level background/Area floor, `wall`
  for Wall/Area wall, `path` for Path/Area path, `portal` for Portal, `object` for
  Object/Area scatter, `light` for Lighting, plus `Prefabs`) and persists
  independent filter profiles per tool/context in `~/.locus/assets.cfg`
  (`(ui-profiles ...)`). Hidden automatically when no asset-using mode is active
  (unless pinned via `X`). Supports two visually distinct Left ↔ Right interaction
  modes paired with left-panel `chrome_asset_slot` controls:
  - **Tool-Binding (cool blue `accent`)**: Single-click immediately updates the
    active drawing tool's asset.
  - **Live-Audition Picking (warm amber `pick`)**: Used when editing an existing
    entity or level property (starting with Level Floor in `Scene`). Clicking a
    slot opens Assets with an amber drawer outline, compact `Cancel` / `Apply`
    pick banner, amber tile selection, and a `"Current"` badge on the pre-pick
    asset, while framing the map in a `1px` amber border and switching the
    status bar to an amber hint. Single-click or Arrow keys preview the asset
    live on the canvas without mutating map state or history (suppressing the
    large hover preview popover in favor of a compact tooltip); `Scale` / `Tint`
    edits stay live on the draft preview; `Apply`, double-click, or `Enter`
    commits as one undo step; `Esc`, `Cancel`, switching tools/levels, or
    closing Assets reverts cleanly and restores Assets to the active tool's
    state.

### 3. Compact Bottom Status Bar (`24px` high)

| Zone | Controls |
| :--- | :--- |
| **Left** | **Active Level** quick-switcher (`L1: Ground ▾`) and **Active Layer** quick-switcher (`[3] Tables ▾`). Clicking either opens a compact popover with inline visibility (eye) and lock toggles so routine switching never leaves the active drawing tool. |
| **Center** | **Live Contextual Control Hints**, centered and populated dynamically from active `ui_cmd` `kind = "hint"` entries as bright mouse/key icons & rounded keycap pills paired with muted action labels (switching to warm-amber badges during live-audition picking). Timed `chrome_log()` status messages (`4 s` info, `6 s` warn/error, click-to-dismiss) temporarily override this strip. |
| **Right** | **Cursor Grid Coordinates** (`font.mono_sm`), **6 Compact Toggles** (`Snap`, `Grid`, `Lighting`, interactive drag-to-measure `Ruler` `U`, `Coord-on-Cursor`, alpha-masked `Highlight` wash with configurable `Highlight Tint`), and **Zoom Switcher** (`100% ▾`, with Fit / 100% / presets). |

## Key Panel Designs

### Unified Scene Drawer (`Y`) & Select Items (`V`)

- **Scene (`Y`) — Levels & Layers**:
  - **Levels section (top)**: Ordered list of levels (add, remove, reorder),
    background selector (`floor` asset picker or Transparent), and **"Show & blur
    level below"** toggle when transparent.
  - **Layers section (main)**: Ordered **Layer** rows displaying shortcut
    badge (`[1]`–`[9]`, `[0]`), shadow height readout (`1.0`, `∞`, omitted when
    `0.0`), visibility eye, lock toggle, and print/export toggle.
- **Select (`V`) — Selection Filters & `Items | Inspector` tabs**:
  - **Collapsible Selection Filters (top)**: `Filters` section with 9 kind icon
    toggles (`Path`, `Wall`, `Portal`, `Area`, `Object`, `Group`, `Text`, `Light`,
    `Brush`, with `Shift+Click` / `Alt+Click` to solo), `Reset` button, and `Layer`
    scope dropdown governing both canvas picking/marquee and the `Items` tree (Brush
    masks appear in `Items` for Z-order/Layer/Inspector editing but ignore canvas
    clicks/marquee).
  - **`Items` tab**: Searchable `Areas` top group (Area → Extrusions → nested
    hosted Portals), `Groups` top group (hierarchical Group → nested
    Group/members with compact layer tags), and `Lights` top group plus Layer
    → Entity (+ nested hosted Portal) `ui_tree` with `16×16` asset thumbnails,
    kind badges, `Ctrl`/`Shift` multi-select, double-click to inspect & center,
    and clicking a Layer/`Areas`/`Groups`/`Lights` header row to bulk-select
    matching unlocked items.
  - **`Inspector` tab**: Shared header strip (summary, Layer move, Z-order
    `Order` icon row `stack_{back,backward,forward,front}`, Delete, clickable
    kind chips on mixed selection; `Layer` and `Order` hide for Lights), `Group`
    inspector (`Name`, member summary, `Ungroup`, and `Save as Prefab...` modal),
    plus zero-duplication reuse of the matching tool's controls (`Area`, `Path`,
    `Wall`, `Portal`, `Object`, `Text`, and standalone `Light` `Sources` without
    tabs, including warm-amber live audition asset swapping) for single and
    homogeneous multi-selects.

### Lighting Drawer (`L`) & On-Canvas Light Gizmo

- **Drawer tabs/sections**:
  1. **Sources**: Point vs. Cone selector, Enabled toggle, Falloff (`Smooth`,
     `Tabletop`, `Sharp`), per-light `Bands` (`Default`/`Off`/`2–6 Bands`),
     Height `z`, Radius, Core Radius, Intensity, Softness (`source_radius`),
     Color (plus conditional Rim color when `core > 0`), Angle (`Cone` or
     cookie), Cone Spread / Edge Soft, and light cookie asset picker.
  2. **Ambiance**: Built-in (`Dawn`/`Day`/`Dusk`/`Night`/`Dungeon`) and user
     presets (inline `Save` + `Manage…` opening `Preferences -> Lighting Presets`)
     above five collapsible sections (`Outdoor Ambient`, `Indoor Ambient`,
     `Sun / Moon`, `Shadows & AO`, and `Tone & Style`, collapsed by default):
     Outdoor & Indoor ambient (enabled, tint, brightness), Sun/Moon (enabled,
     tint, intensity, `Indoor` roof pass-through multiplier, azimuth, elevation,
     softness), Shadows & AO (`Walls` `Hard Walls`, `Objects` `Object Shadows`,
     `Obj Edges` `Smooth` / `Soft Penumbra`, `Lightmap` `Denoise`, Contact AO),
     and `Tone & Style` (`Exposure`, `Highlights`, `Shadow Desat`,
     `Shadow Floor`, `Style Bands`, `Band Scope` `All`/`Indoors`/`Local Lights`,
     `Band Soft`).
  3. **Layer Heights**: Compact list of every layer in the active level with an
     inline height slider and `∞` toggle so all shadow-casting height classes
     can be tuned live alongside lights and sun.
- **On-canvas gizmo** (selected light in `L` or `V`):
  - **Ground crosshair (`⊕`)**: Drag to move `(x, y)` with live shadow updates.
  - **Outer dashed ring**: Drag to resize `Radius` (inner subtle ring previews
    `Core Radius`; cone lights add aim and spread handles on the ring).
  - **Vertical elevation stem & bulb (`⊙` + `z: 1.80` badge)**: Rises vertically
    from `⊕` in proportion to world height `z`. Drag `⊙` up/down (or scroll
    `Shift+Wheel` / `Shift+Alt+Wheel`, `Alt+Wheel` for Radius, leaving bare
    `Wheel` free to zoom) to adjust height live without any floating popover
    obscuring cast shadows.

### History Drawer (`H`)

Displays the in-memory **branching undo tree** (`Ctrl+Z` / `Ctrl+Y` or
`Ctrl+Shift+Z`). Unbranched edits render as a compact vertical timeline;
diverging after an undo preserves the old path as a selectable branch. Clicking
any node jumps immediately to that state; users can pin named **Session
Bookmarks** for quick A/B layout comparisons.

## Canvas Interaction & Input Grammar

### Select vs. Create & Direct Curve Editing

- **Universal `Select` (`V`)**: Click selects any unlocked item passing active
  Selection Filters (marquee drag multi-selects; arrow keys nudge; `Ctrl+A`
  selects all filtered unlocked entities); dragging a single hosted portal slides
  or re-anchors it (`Alt` detaches freestanding); double-click on an Area, Wall,
  or Path enters direct node/curve editing, double-click on a Group enters
  nested group isolation (`editor.group_edit`), and double-click on a Text
  label enters inline on-canvas editing (`editor.text_edit`: `Enter` newline,
  `Ctrl+Enter` / `Esc` / click-outside commits).
- **Immediate post-draw handles (`Path` `P`, `Wall` `W`)**: After finishing a
  curve, the created entity stays selected with live handles immediately
  draggable; clicking empty space starts a new curve, while `Esc` exits live
  editing.
- **Context-smart `Area` (`A`)**: Shape sub-keys (`R` Rect, `E` Ellipse, `C` Curve /
  Poly, `F` Freehand, `Shift+B` Circle Brush with `Radius`/`Roughness`, bare `Wheel`
  Radius, `Shift+Wheel` Roughness, and multi-ring pillar-hole loops) and Boolean
  mode (`1` New, `2` Union, `3` Subtract, `4` Intersect, plus `Alt+Drag` momentary
  Subtract and `Shift` grid-snap invert). After drawing in `New` mode, the Area
  stays selected and switches to `Union` so the next drag immediately reshapes it,
  while clicking any ring edge enters direct curve editing (and
  `Select -> Inspector` also exposes in-place `Union`/`Subtract`/`Intersect`
  reshaping for a single selected Area). `Esc` cancels an active drag, exits ring
  editing, or deselects and resets to `New`.
- **Direct Curve Handles** (shared across Areas, Walls, and Paths—zero curve
  sub-modes):
  - **Vertex dot**: Drag to move; `Delete`/`Backspace` removes; double-click
    toggles sharp ↔ smooth tangent.
  - **Inner corner ring (on hover/select)**: Drag inward to round/fillet corner
    with live radius.
  - **Edge midpoint diamond (on hover)**: Drag to bulge into a circular arc;
    double-click resets straight.
  - **Off-center edge**: Drag to bend into a Bezier (revealing tangent
    handles); double-click inserts a new vertex.
  - **Auto-Smooth toggle (`S`)**: Keeps all vertices C¹-tangent automatically
    (centripetal Catmull-Rom spline).
  - **Self-intersection feedback**: Crossing segments highlight immediately in
    `status.error` (`#EB6B6B`).

### Navigation, Mouse Wheel & Shortcuts

Middle-click is **never required** for panning (avoiding accidental wheel
scrolls). All bindings register in [`src/chrome/cmds.toml`](../src/chrome/cmds.toml),
surface in the `?` Shortcuts modal, and are user-remappable in
`~/.locus/locus.cfg`:

| Input | Scope | Action |
| :--- | :--- | :--- |
| `Space+Left-Drag` or `Right-Drag` (`> 4px`) | Canvas (all tools) | Pan viewport. (Short right-click `≤ 4px` cancels active draw or opens context menu.) |
| `Ctrl+Wheel`, `+` / `-`, `Ctrl+0` | Canvas (all tools) | Zoom to cursor / step zoom / fit map to viewport. |
| `Wheel` (bare) | `Select`, `Area`, `Wall`, `Path`, `Text`, `Light` | Zoom to cursor. |
| `Wheel` / `Shift+Wheel` / `Alt+Wheel` | `Portal` | Freestanding: rotate `±15°` / fine rotate `±1°` / adjust scale (`±0.1`). Wall-snapped: flip orientation / adjust scale. (`F` flips, `C` toggles Cut Wall, `S` toggles Snap to Walls, idle `Esc` returns to Select.) |
| `;` / `G` / `Shift+L` / `U` / `Shift+C` / `Shift+H` | Canvas (all tools) | Toggle status-bar options: Grid Snap, Grid, Lighting, Ruler, Cursor Coords, Highlight Selection / Active Layer. |
| `C` / `S` / `F` / `E` | `Path`, `Wall` | Toggle `Closed` (`C`), `Auto-Smooth` (`S`); on `Wall` also `Flip` (`F`) and `End Caps` (`E`). |
| `Wheel` / `Shift+Wheel` / `Alt+Wheel` | `Object` | Coarse rotate (`15°`) / Fine rotate (`1°`) / Scale. |
| `Wheel` / `Shift+Wheel` / `Alt+Wheel` | `Brush` | Radius / Softness / Strength. |
| `Shift+Wheel` / `Shift+Alt+Wheel` / `Alt+Wheel` | `Light` & `Select` (single light) | Height (`±0.25g`) / Fine height (`±0.05g`) / Radius (`±0.5g`) (`Wheel` zooms). |
| `Alt+1`..`Alt+9`, `Alt+0` | Canvas (all tools) | Switch active Layer by shortcut slot. |
| `PgUp` / `PgDn` | Canvas (all tools) | Switch active Level up / down (clamped at top/bottom; lists/tables/history graph keep paging when focused). |
| `R` / `E` / `C` / `F` / `Shift+B` | `Area` | Switch shape mode: `Rect` / `Ellipse` / `Curve` / `Freehand` / `Circle Brush` (`S` toggles Auto-Smooth; in `Circle Brush`, `Wheel` = Radius, `Shift+Wheel` = Roughness). |
| `1` / `2` / `3` | `Brush` | Switch brush mode: `Paint` / `Erase` / `Smooth`. |
| `1` / `2` / `3` / `4` | `Area` | Switch boolean mode: `New` / `Union` / `Subtract` / `Intersect`. |
| `Alt+Drag` | `Brush` / `Area` | Momentary Erase (`Brush`) / Subtract (`Area`) (`Shift` inverts grid snap). |
| `Ctrl+Z` / `Ctrl+Shift+Z` (`Ctrl+Y`) | Global | Undo / Redo along active history branch. |
| `Ctrl+G` / `Ctrl+Shift+G` | `Select` | Group / Ungroup selection. |
| `F3` / `Shift+F3` / `Ctrl+Shift+F3` | Global | Toggle Performance HUD (`F3`), pause/resume HUD capture (`Shift+F3`, opening paused if hidden), or start/stop live frame/GPU telemetry + Linux `perf` FIFO recording (`Ctrl+Shift+F3`). |
| `?` | Global | Open Shortcuts & Controls reference modal. |
| `F12` | Everywhere (incl. modals/popups/text edit) | Save a full-UI debug screenshot and active-level geometry/state dump to `debug/debug_<timestamp>.{png,txt}`. |

## Session Restore & Crash Recovery

- **Session state (`~/.locus/locus.cfg`)**: Stored via `config_splice_form()`
  alongside `(window ...)` and `(keybindings ...)`. Restores Locus as close to
  its closing state as possible (last opened `.locus` path, viewport, active
  map/tool context and options, panel/drawer layout and geometry, and workspace
  toggles) so work resumes with zero setup (while `~/.locus/assets.cfg`
  persists asset browser profiles and filters).
- **Autosave (`~/.locus/autosave/`)**: Periodic atomic recovery snapshots for
  dirty maps; never overwrites the user's manual save file, and prompts to
  recover if Locus exited uncleanly.
