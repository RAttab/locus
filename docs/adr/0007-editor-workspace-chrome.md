# ADR-0007: Vertical-First Workspace Chrome, Overlay Drawers & Unified Scene Panel

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted (partially superseded by ADR-0017) |
| **Modules** | [`docs/chrome.md`](../chrome.md), `src/ux/` |
| **Mocks** | [`mocks/0007-workspace-layout.html`](mocks/0007-workspace-layout.html), [`mocks/0007-scene-layers.html`](mocks/0007-scene-layers.html) |

## Context

Widescreen displays have far more horizontal than vertical space, and vertical
area already competes with OS window decorations and taskbars. The initial
vision draft placed ~18 actions (File, Undo/Redo, Map/Levels/Layers, Export,
and all drawing tools) in one vertical column, left Grid Coords, Contextual
Control Hints, and the Scene Outliner tree unplaced, and needed a clean way to
manage Levels and Layers without stealing space from the Right Assets browser.

## Decision

1. **No top toolbar; compact `38px` 1-column Left Icon Rail**
   ([Layout Mock, Option A](mocks/0007-workspace-layout.html)):
   - Top **Locus Menu (`≡`)** holds infrequent app/file commands (New, Open,
     Save, Save As, Export, Preferences, Default Layers, `?` Shortcuts, Quit),
     keeping `Ctrl+N/O/S/E/Z/Y` globally bound. Filename + dirty `*` live in
     the OS window titlebar.
   - Middle: 9 bare-letter drawing tools (`V` Select, `A` Area, `B` Brush,
     `P` Path, `W` Wall, `D` Portal, `O` Object, `T` Text, `L` Lighting).
   - Bottom-anchored: 4 structure/utility drawers (`M` Map/Grid, `Y` Scene,
     `H` History, `X` Assets toggle) — 14 compact icons total, fitting 720p+
     comfortably.
2. **Full-height floating overlay drawers**: Left Tool/Inspector drawer and
   Right Assets drawer open *over* the canvas so toggling panels never pans or
   reflows the map viewport.
3. **Single `24px` bottom status bar** resolving all open slots at zero extra
   vertical height:
   - **Left**: Active **Level** and **Layer** quick-switchers opening compact
     popovers with inline visibility (eye) and lock toggles.
   - **Center**: Live **Contextual Control Hints** populated from active
     `ui_cmd` `hint` entries for the current tool/mode.
   - **Right**: Monospace cursor grid coordinates, 6 compact toggles (`Snap`,
     `Grid`, `Lighting`, `Ruler`, `Coord-on-Cursor`, `Highlight Active`), and
     Zoom switcher.
4. **Unified Scene Left Drawer (`Y`)**
   ([Scene Mock, Option A](mocks/0007-scene-layers.html)):
   Combines the **Levels** list (with floor background & transparent blur-below
   toggle) above a filterable **Layers & Outliner `ui_tree`** where each Layer
   expands to show its items, plus a top-level virtual `Areas` group for
   cross-layer abstract Areas—keeping the Right Assets panel 100% full-height.

## Options Considered

- **Full 18-icon single rail + docked (shrinking) panes + canvas HUD pill**
  ([Layout Mock, Option B](mocks/0007-workspace-layout.html)): Rejected; 18
  icons crowd 768–900p screens, and docked panels visually shift the canvas on
  toggle.
- **2-column left tool strip + `26px` top micro-bar**
  ([Layout Mock, Option C](mocks/0007-workspace-layout.html)): Rejected; spends
  `26px` of vertical space and `30px` extra horizontal rail width.
- **Separate Levels / Layers / Outliner tabs**
  ([Scene Mock, Option B](mocks/0007-scene-layers.html)): Rejected; duplicates
  the layer hierarchy across two tabs.
- **Split Right Panel (Assets top / Scene bottom)**
  ([Scene Mock, Option C](mocks/0007-scene-layers.html)): Rejected; cuts Assets
  browsing height in half when browsing thousands of assets.

## Consequences

- Canvas occupies the full window height minus only the `24px` status bar.
- Routine Level/Layer switching (`Alt+1..9` or bottom-bar quick popovers) never
  forces leaving the active drawing tool.
