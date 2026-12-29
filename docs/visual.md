# Visual Language & UI Style Guide

Locus uses a **dark drafting-table** aesthetic: compact, high-clarity desktop
tooling where neutral graphite chrome steps back so map artwork, textures, and
lighting remain the visual focus.

## Core Principles

- **Compact precision-tool ergonomics**: Tuned for dense desktop map authoring
  (Blender / Godot / Inkscape density)—tight radii (`3px`), crisp `1px` SDF
  hairlines, recessed input/list wells, and zero decorative chrome.
- **Neutral chrome, deliberate accents**: Surfaces stay neutral cool-graphite so
  they never skew color perception of map terrain or lighting. Accent hues carry
  strict semantic meaning (selection/focus vs. primary action vs. danger).
- **The Motivated Move**: Every border, color change, badge, icon, or animation
  must communicate state, hierarchy, or affordance. If removing an element loses
  no information, cut it.
- **No per-view style overrides**: Views reference shared presets and tokens in
  `ui_st` ([`src/ui/ui_style.c`](../src/ui/ui_style.c)), and editor canvas
  renderers reference `editor_st` ([`src/editor/style.c`](../src/editor/style.c));
  never hardcode ad-hoc RGBA literals or magic stroke widths in
  `src/{chrome,panels,editor}/` (scene artwork such as lighting markers in
  `panels/light/light.c` is outside UI chrome).
- **Explicit units (Imperial / Metric, keep PPI)**: Every non-grid-cell physical
  or world measurement in UI controls displays explicit units following the
  global `Imperial`/`Metric` preference (`Preferences → General`), except image
  resolution which always stays in `PPI`. Domain structs and presets store
  canonical unit-neutral values rather than baked display units.

## Anti-Patterns (LLM UI Smells)

All UI components and views must pass this audit before merging:

| Anti-Pattern | Rule for Locus |
| :--- | :--- |
| **Monospace eyebrows & tactical furniture** | Never place decorative ALL-CAPS or monospace tags (`01 // INSPECTOR`, `// PROPERTIES`) above headings. |
| **Pulsing badges & fake telemetry** | Never animate status dots or display static `LIVE` / `READY` / `ACTIVE` pills. Motion is allowed only for genuine in-flight work (e.g. indeterminate `ui_progress`). |
| **Purple/aurora monoculture & glassmorphism** | No indigo/violet SaaS gradients, ambient radial glows, frosted blurs, or drop-shadow glow rings. Depth comes from stepped flat surfaces and `1px` borders. |
| **Cardception & fingernail borders** | Never nest bordered cards inside cards or add decorative accent bars on card edges. Separate inspector sections with `ui_sep_section()` (`1px` hairline + `ui_st.sep.section_pad` vertical breathing room). |
| **Icon & emoji clutter** | Never use Unicode emojis in UI copy. Do not attach decorative icons to every label or section heading—use icons only where they speed recognition (toolbars, menus, layer flags, file types). |
| **Performative copy, jargon & cryptic abbreviations** | Keep labels, tooltips, and status text literal, plain, and self-explanatory (`Angle` not `Rot`, `Cast shadows`, `Export PNG`). Never write marketing copy, leak implementation details (`GPU-accelerated`, `OpenGL 4.5`), expose internal data-model jargon (`No linked border`), or manually repeat `(K)` shortcut suffixes on `.cmd`-bound tooltips. |
| **Second-order "tasteful AI" tropes** | No warm oatmeal/paper themes, editorial serifs, or terracotta/sage indie-SaaS styling. |

## Color System (`ui_st.rgba`)

All colors are defined in sRGB and unpacked to linear premultiplied RGBA by the
renderer ([`res/res.md`](../res/res.md)).

### Surfaces & Borders

| Token | Hex | Role |
| :--- | :--- | :--- |
| `bg.canvas` | `#111317` | Viewport / map surround behind workspace |
| `bg.well` | `#121419` | Recessed inputs, sliders, lists, trees, progress tracks |
| `bg.panel` | `#191C22` | Docked panels, modals, context menus, popovers |
| `bg.header` | `#1E222A` | Toolbars, panel titlebars, tab strips, status bar |
| `bg.ctrl.base` | `#242933` | Idle buttons, dropdown triggers, scrollbar thumb |
| `bg.ctrl.hover` | `#2D3340` | Hovered buttons, triggers, list/tree rows |
| `bg.ctrl.pressed` | `#1C2028` | Pressed buttons and active drags |
| `bg.ctrl.disabled` | `#1D2129` | Disabled interactive controls |
| `bg.backdrop` | `#0000008C` | Modal dimming scrim (~55% black) |
| `border.subtle` | `#242933` | Hairline dividers inside panels and menus |
| `border.base` | `#2E3440` | Default `1px` border on panels, inputs, buttons |
| `border.strong` | `#444D5E` | Hovered borders, floating menus, color swatches, modals |
| `border.focus` | `#38BDF8` | `1px` keyboard focus ring and active input outline |

### Ink & Semantic Accents

| Token | Hex | Role |
| :--- | :--- | :--- |
| `fg.base` | `#E2E6EE` | Primary readable text and active icons |
| `fg.strong` | `#FFFFFF` | Selected rows, active tabs, active toggle labels |
| `fg.muted` | `#8E97A8` | Form field labels, units, shortcut hints, secondary icons |
| `fg.disabled` | `#5A6270` | Disabled text, icons, and inactive menu items |
| `fg.inverse` | `#121419` | Dark text placed over high-luminance fills (`primary`) |
| `accent.fg` | `#38BDF8` | Focus ring, active tab underline, checkbox check, progress fill |
| `accent.bg` | `#1B3446` | Active toggle button fill, slider progress fill, checked box fill |
| `accent.border` | `#2C7CA8` | Border for active toggles and slider fill edge |
| `select.bg` | `#203344` | Selected list/tree row, hovered context menu item |
| `select.hover` | `#263E52` | Hovered selected row |
| `primary.bg` | `#E5A028` | Primary CTA buttons (e.g. `Apply`, `Save`, `Open` in dialogs) |
| `primary.hover` | `#F0B03C` | Hovered primary CTA |
| `primary.border` | `#F0B443` | Primary CTA hairline border |
| `pick.fg` | `#F0B443` | Warm amber ink for live-audition picking subtitles, banner hints, and status bar hints |
| `pick.bg` | `#332512` | Warm amber tint for picking asset slots, pick banner surface, and selected picking tiles |
| `pick.hover` | `#402E17` | Hovered picking asset slot / tile fill |
| `pick.border.base` | `#E5A028` | `1px` amber border on picking asset slots, Assets drawer (`panel.docked_pick`), selected pick tile (`tile_grid.pick`), and canvas map frame |
| `pick.border.muted` | `#80581D` | Muted amber hairline framing the Assets pick banner |
| `status.ok` | `#4ADE80` | Success indicator |
| `status.warn` | `#E5A028` | Non-fatal warnings |
| `status.error` | `#EB6B6B` | Validation errors, destructive menu items (`Delete`) |
| `danger.bg` | `#3A1D22` | Destructive button fill |
| `danger.border` | `#8C343A` | Destructive button border |

Legacy Legion palette entries (`in`, `out`, `work`, `waiting`, `working`,
`map.sector`, `map.area`, and label leading-zero dimming) are retired.

## Typography (`ui_st.font`)

Locus embeds **IBM Plex Sans** (`font_face_ui*`) and **IBM Plex Mono**
(`font_face_mono*`) via `#embed` ([`res/res.md`](../res/res.md)).

| Role | Face | Size (DIP) | Usage |
| :--- | :--- | :--- | :--- |
| `font.base` | IBM Plex Sans Regular | `13` | Buttons, inputs, dropdowns, checkboxes, body copy |
| `font.bold` | IBM Plex Sans Bold | `13` | Primary buttons, modal titles |
| `font.small` | IBM Plex Sans Regular | `12` | Form labels, list/tree/menu rows, tooltips |
| `font.header` | IBM Plex Sans Bold | `12` | Panel titles, collapsible section headers, active tabs |
| `font.caption` | IBM Plex Sans Regular | `11` | Status bar messages, secondary helper text |
| `font.mono` | IBM Plex Mono Regular | `12` | Slider values, coordinates, hex colors, DPI readouts |
| `font.mono_sm` | IBM Plex Mono Regular | `11` | Menu keyboard shortcut hints (`Ctrl+D`), status coords |

Rule: **Never** use `font.mono` for prose labels or headings—reserve monospace
strictly for tabular numbers, coordinates, hex codes, file paths, and shortcuts.

## Geometry, Spacing, & Density

All dimensions are in logical device-independent pixels (DIPs) rendered via
analytic SDF primitives (`render_rect` with `stroke_width = 1.0f`).

| Metric | Value (DIP) | Notes |
| :--- | :--- | :--- |
| Control height (`ctrl_h`) | `26` | Buttons, inputs, dropdowns, sliders, color swatches |
| Compact row height (`row_h`) | `24` | List items, tree rows, menu items, checkboxes |
| Header / tab height (`bar_h`) | `26` | Panel titlebars, tab bars |
| Toolbar height | `32` | Top/tool chrome strips (`24px` icon/action buttons inside) |
| Status bar height | `24` | Bottom status strip |
| Checkbox box | `14 x 14` | Centered vertically inside `row_h` |
| Progress track height | `6` | Full width of parent slot |
| Splitter handle hit/visual | `6` hit / `1` line | Highlights `border.strong` on hover, `accent.fg` on drag |
| Corner radius: controls | `3` | Buttons, inputs, sliders, dropdowns, wells, checkboxes |
| Corner radius: panels | `3` | Framed panels (`0` when edge-to-edge docked) |
| Corner radius: popups/modals | `4` | Context menus, dropdown popovers, color picker, modals |
| Corner radius: inner rows | `2` | Selected/hovered row inside a `3px` well or `4px` menu |
| Padding: panel | `8` | Outer inset inside panels and modals |
| Padding: control (`pad.ctrl`) | `8 x 4` | Horizontal x vertical inside buttons, inputs, dropdowns |
| Padding: menu / well | `4` / `3` | Inner frame around menu items or list/tree rows |
| Gaps (`xs` / `sm` / `md` / `lg`) | `2` / `4` / `6` / `10` | Tight pairs / button & form rows / medium spacing / section breaks (`ui_sep_section()` adds `ui_st.sep.section_pad = 6` each side of the hairline) |

## Interaction States & Iconography

- **State progression**: Controls step cleanly through `idle` (`bg.ctrl`,
  `border.base`) -> `hover` (`bg.ctrl_hover`, `border.strong`) -> `pressed`
  (`bg.ctrl_pressed`). Active/toggled controls switch to `accent.bg` +
  `accent.border` + `fg.strong`. Disabled controls drop to `bg.ctrl_disabled` +
  `fg.disabled` (color swatches dim their displayed fill toward `bg.ctrl_disabled`
  while preserving hue readability) and ignore hover/click/focus; when an active
  filter restricts valid choices, disable incompatible buttons rather than
  leaving them interactive.
- **Keyboard focus**: Focused interactive widgets draw a crisp `1px`
  `border.focus` (`#38BDF8`) stroke matching the widget's corner radius. Never
  use diffuse glow rings.
- **Icons** ([`res/icons/manifest.toml`](../res/icons/manifest.toml)):
  - Default size: `14px` inside compact controls, menus, and rows (`icon_sm`); `16px`
    inside toolbar buttons (`icon_md`).
  - Use `icon_style_outline` for idle controls and `icon_style_filled` for
    active/selected tool toggles where emphasis helps scan speed.
  - Monochrome icons inherit widget ink (`fg.base`, `fg.muted`, `fg.strong`, or
    `fg.disabled`). Multicolor icons (`icon_is_color()`) render untinted.
  - Icon-only buttons **must** define a concise `.tooltip` (with shortcut if any,
    e.g. `"Wall Tool (W)"`).

## Canvas, Map & Direct-Manipulation Visual Language

Map artwork is the hero; every canvas overlay must remain immediately legible
without visually competing with textures or lighting:

- **Grid & map frame hierarchy**: Grid hairlines stay quiet and low-contrast so
  terrain, paths, and walls read first; the map bounds frame is clearly heavier
  than internal grid lines, and switches to warm amber (`pick.border`) during
  level-background live audition.
- **Direct curve & Bezier gizmos**:
  - Anchors, tangent handles, and guide lines appear **only** while drawing or
    editing nodes—never clutter idle unselected curves.
  - Active handles/anchors must maintain crisp figure-ground contrast against
    both dark stone and bright floor/lava textures (dark outer stroke + bright
    accent core/ring).
  - Curve endpoints, joins (`Miter` / `Bevel` / `Round`), tapers (`Fade` /
    `Triangle`), and wall end-caps must join cleanly with zero folded spikes,
    pinched bowties, unintended notches, or texture seams.
- **Selection vs. Highlight Tint wash**:
  - Standard selection outlines (`accent.fg`) stay crisp around the entity
    centerline/bounds without obscuring fine detail.
  - When Highlight Selection / Highlight Active Layer is enabled, the
    configurable RGBA `Highlight Tint` wash tints selected/highlighted entities
    via alpha-masked modulation so silhouette/alpha transparency is preserved
    (never solid opaque bounding quads) and stays readable over both dark and
    light artwork.
- **Transparent-asset wells**: Asset browser tiles, `26×26` asset slots, and
  `16×16` outliner thumbnails render transparent PNGs over a subtle dark
  checkerboard/recessed well (`bg.well`) so both dark silhouettes (obsidian,
  iron) and light sprites remain legible.
- **Live-audition picking vs. active binding**: Tool asset binding uses cool
  selection blue (`accent.*`); live-audition picking shifts the active slot,
  Assets drawer border/banner, selected tile, and status-bar hints to warm amber
  (`pick.*`) so the two modes are unmistakable at a glance.

### Editor Canvas Style Tokens (`editor_st`)

Canvas-space fallbacks, gizmos, overlays, and selection washes live in the
module-private `editor_st` singleton ([`src/editor/style.h`](../src/editor/style.h),
[`src/editor/style.c`](../src/editor/style.c)), initialized from `ui_st` in
`editor_register()`:

- **Untextured fallback palette (`editor_st.untex`)**: neutral blue-slate fills
  so untextured drafts remain legible over `bg.well` without clashing with
  selection blue or warning amber:
  `floor` (`#62728488`), `path` (`#8A95A5CC`), `scatter` (`#8A95A5CC`),
  `wall` (`#C8CED8FF`), and `portal` (`#3B4252DC`).
- **Translucent alpha tiers**:
  - Wash fills: `editor_wash_subtle` (`20`), `editor_wash_base` (`34`),
    `editor_wash_strong` (`56`).
  - Secondary strokes & dark casings: `editor_alpha_dim` (`120`),
    `editor_alpha_mid` (`160`), `editor_alpha_strong` (`190`),
    `editor_alpha_casing` (`215`).
- **Stroke width scale (DIP)**: `hairline` (`1.0`), `thin` (`1.2`), `base`
  (`1.5`), `em` (`1.8`), `active` (`2.2`), and `heavy` (`2.8`), paired with
  dark `bg.canvas` casings/halos on active curve centerlines, tangent arms,
  vertices, handles, and fillets.

## Layout Rhythm, Form Alignment & Density Limits

- **Container bounds & zero overflow**: Every button, chip, slider, dropdown,
  and label must fit strictly inside its parent drawer, modal, or well with
  consistent `8px` outer padding (`pad.panel`). Never let rows of buttons or
  filter chips bleed past a panel border.
- **Form column alignment**: Inspector label-control rows align to consistent
  left label widths and uniform right edges (`26px` `ctrl_h`, `4px` vertical row
  gap). Avoid jagged multi-column rows or orphan single-checkbox lines when
  pairing fits cleanly.
- **Section cadence & zero double-borders**: Separate logical groups with a
  single `ui_sep_section()` (`1px` subtle hairline + `6px` breathing room each
  side). Never stack adjacent `1px` borders or nest bordered cards inside cards.
- **Scrollbar clearance & empty states**: Scrollable lists, trees, and tile
  grids reserve `ui_scroll_track_w()` up front so scrollbars never overlap
  trailing icons, badges, or values, and cap dynamic list heights inside a
  scrollable container with full-row click + hover highlight up to trailing
  action buttons. Empty states use muted body copy (`fg.muted`) with clear
  next-action phrasing (never blank black voids).
- **Scale & multiplier sliders**: Any slider whose range spans `< 1.0` to
  `> 1.0` (e.g., `0.1..8.0` texture/object scale) uses `.log = true` so values
  below `1.0` are not cramped against the left edge.
- **Modal & dialog footers**: Right-align primary CTAs (`primary.bg`) with
  `Cancel` immediately to their left; isolate destructive actions (`danger.*`)
  away from the primary button.
- **Density & badge restraint**: Keep toolbars and drawers scannable—avoid more
  than 3–4 compact buttons/chips in one narrow drawer row (`<= 280px`), and use
  pills/badges only for genuine active state (e.g. `Current`, `Active: <Layer>`,
  colorable icon) rather than static decoration.
- **Mode switches vs. tabs**: Use a recessed segmented toggle bar (`ui_row` in
  `bg.well` + `border.base` containing `ui_btn_toolbar` toggles) for mutually
  exclusive tool modes (e.g., `Single` | `Variation`)—never `ui_tabs` for mode
  switches, and keep advanced modes opt-in so the common single-item workflow
  stays uncluttered.
- **Single-line icon filter/action bars**: Keep related compact icon toggles
  (`Select` kind filters, `Assets` kind filters, `Order` stack buttons) on a
  single row (`ui_icon_md` = `16px` for `ui_btn_toolbar` icons so glyphs sample
  1:1) with a `ui_rule()` separating header filter blocks from `ui_tabs` below.

## Text Integrity, Contrast & Truncation

- **Zero clipping or glyph overlap**: Text must never clip against widget
  borders, collide with icons/caret/units, or overlap sibling controls at `1x`
  or `2x` HiDPI.
- **Clean truncation**: Long asset, layer, or preset names inside fixed-width
  cells/rows truncate cleanly (ellipsis or clipped within inner padding) with
  full text available on hover/tooltip—never spill outside the cell.
- **Tabular numeric alignment**: Coordinates, slider readouts, hex codes, zoom
  percentages, shortcut hints, and counts use `font.mono` / `font.mono_sm` and
  stay right-aligned or column-aligned without jitter.
- **Contrast over artwork**: Any text or icon badge drawn over the map canvas
  or asset thumbnails (e.g. ruler measurement, cursor coords, `Current` badge,
  `Active: <Layer>` badge) sits inside a dark high-contrast pill/scrim (`bg.panel`
  or `bg.well` + `1px` border).

## Track D Visual Review Protocol & Severity Rubric

Visual review (**Track D** in [`code-review`](../.agents/skills/code-review/SKILL.md))
runs `make visual` (`--software --no-msaa` with procedural SVG test assets in
`build/visual/assets/` and `master`-vs-working-tree delta checking) and inspects
only `NEW` and `CHANGED` screenshots at `1x` and `2x` HiDPI.

Track D focuses strictly on **perceptual, ergonomic, and holistic visual quality**
that deterministic unit tests and fuzzers cannot catch—layout overflow, visual
clutter, hierarchy, contrast, truncation, optical centering, theme coherence,
and rendering artifacts:

| Severity | Criteria | Required Action |
| :--- | :--- | :--- |
| **Critical** | Broken layout or widget overflow past panel/viewport bounds; clipped or overlapping text/icons; unreadable text/gizmo contrast; wrong z-order or occlusion; broken canvas geometry/rendering artifact (miter spikes, folded kinks, seam gaps, alpha halos, missing caps/tapers); wrong semantic accent (`pick` vs. `accent` vs. `danger`). | Must fix before human review gate. For any **rendering artifact**, also add a targeted headless GL regression test in `test/<mod>/` locking the fix. |
| **Moderate** | Jagged or misaligned form columns; cramped or uneven padding/section dividers; double hairlines; scrollbar overlapping row content; ambiguous hover/focus/active/disabled states; awkward truncation or overly dense control rows; HiDPI (`2x`) blur, stroke drift, or misalignment; forbidden LLM UI smells. | Must fix unless a concrete platform/layout constraint is documented. |
| **Skip (Anti-Nitpick)** | Subjective aesthetic preferences not backed by a rule above, or `1px` taste tweaks on clean layouts. | Drop—returning **`Clean — no actionable visual findings`** is preferred when screenshots conform to this guide. |

### Pre-Ship Visual Checklist

- [ ] Zero widgets, chips, popups, or text overflowing or clipping past panel/viewport bounds.
- [ ] Canvas geometry (paths, tapers, walls, end-caps, portals, Bezier handles,
  highlight wash) renders cleanly without kinks, spikes, seams, or contrast loss.
- [ ] All text, icons, and thumbnails stay crisp, optically centered, and legible
  over their wells/scrims at both `1x` and `2x` HiDPI.
- [ ] Focus rings, hover states, active toggles, live-audition amber (`pick.*`), and
  disabled states are immediately distinguishable without glow or gradients.
- [ ] Zero forbidden LLM UI smells (eyebrows, pulsing static badges, cardception,
  emojis, marketing copy, or ad-hoc per-view RGB literals).
