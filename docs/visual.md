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
  `ui_st` ([`src/ui/ui_style.c`](../src/ui/ui_style.c)); never hardcode ad-hoc
  RGBA literals for UI chrome in `src/{chrome,panels,editor}/` (map-canvas scene overlays such as
  visibility polygons, light sources, and torch markers in `panels/light/light.c` are
  scene artwork rather than UI chrome).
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
| **Performative copy & context leakage** | Keep labels, tooltips, and status text literal and terse (`Cast shadows`, `Export PNG`). Never write marketing copy or leak implementation details (`GPU-accelerated`, `OpenGL 4.5`) into UI chrome. |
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
| `bg.ctrl` | `#242933` | Idle buttons, dropdown triggers, scrollbar thumb |
| `bg.ctrl_hover` | `#2D3340` | Hovered buttons, triggers, list/tree rows |
| `bg.ctrl_pressed` | `#1C2028` | Pressed buttons and active drags |
| `bg.ctrl_disabled` | `#1D2129` | Disabled interactive controls |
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
| `pick.border` | `#E5A028` | `1px` amber border on picking asset slots, Assets drawer (`panel.docked_pick`), selected pick tile (`tile_grid_pick`), and canvas map frame |
| `pick.border_muted` | `#80581D` | Muted amber hairline framing the Assets pick banner |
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
  `fg.disabled` and ignore hover/click/focus.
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

## Pre-Ship Visual Review Checklist

Run headless `chrome_script` captures at `1x` and `2x` HiDPI scales
([`ui-capture`](../.agents/skills/ui-capture/SKILL.md)) and verify:

- [ ] Every visible border, fill, badge, icon, and animation communicates state.
- [ ] All text and icons stay crisp and vertically centered at both `1x` and `2x`.
- [ ] Focus rings, hover states, active toggles, and disabled states are clearly
      distinguishable without relying on glow or gradients.
- [ ] Popups, context menus, dropdowns, and tooltips clamp/flip cleanly inside
      the viewport and never clip behind panels.
- [ ] Zero forbidden LLM UI smells (eyebrows, pulsing static badges, cardception,
      emojis, marketing copy, or ad-hoc per-view RGB literals).
