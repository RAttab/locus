# ADR-0013: Branching History, Input Grammar, `.locus` Persistence & Print Export

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-14 |
| **Status** | Accepted |
| **Modules** | [`docs/project.md`](../project.md), [`docs/chrome.md`](../chrome.md), `src/editor/`, `src/ux/` |

## Context

Four cross-cutting workflow decisions needed locking down before implementation:
undo/redo history ("bit like version control"), reconciling bare mouse-wheel
tool adjustments with canvas zoom and pan without middle-click wheel slips,
cross-OS deterministic `.locus` file serialization, and print-first export.

## Decision

1. **In-memory Branching Undo Tree (`H` drawer)**:
   - Coalesces continuous drags/strokes into compact reversible command deltas.
   - Displays as a clean linear timeline until an edit diverges after undo,
     preserving the undone tail as a selectable branch alongside named
     **Session Bookmarks**. Kept in memory (not bloated into `.locus` files).
2. **No-Middle-Click Pan & Context-Smart Mouse Wheel**:
   - **Pan**: `Space+Left-Drag` or `Right-Drag` (`> 4px` drag threshold; short
     right-click cancels active draw or opens context menu). Middle-click is
     never required, avoiding accidental scroll-wheel triggers.
   - **Zoom**: `Ctrl+Wheel` always zooms to cursor in every tool (plus `+`/`-`,
     `Ctrl+0` fit).
   - **Bare `Wheel`**: Zooms in `Select`/`Area`/`Wall`/`Path`/`Text`; adjusts
     the active tool parameter in `Object`/`Portal` (`15°` rotate / `Shift`
     `1°` / `Alt` scale), `Brush` (radius / `Shift` softness / `Alt` strength),
     and `Light` (`0.25g` height / `Shift` `0.05g` / `Alt` radius).
3. **Versioned S-Expression `.locus` Single File & Session Restore**:
   - Single file using `utils/config.h` + `file_write_atomic()` with
     locale-independent C-locale exact IEEE-754 float round-trip formatting,
     inline base64 lossless WebP `R8` brush masks, and canonical asset URIs +
     cached `(w, h)` so missing packs show non-destructive placeholders and
     warnings without losing data on save.
   - `~/.locus/locus.cfg` `(session ...)` restores last map, camera, level,
     layer, tool/options, drawer states, and status toggles on launch; periodic
     `~/.locus/autosave/` snapshots provide crash recovery without overwriting
     manual saves.
4. **Print-First & Portable Map Export (`Ctrl+E`)**:
   - **Print image export**: Export single or batch-all levels to PNG/WebP/JPEG
     via offscreen `render_target` at map or override `GridPPI`, toggling grid,
     lighting, and non-print layers. Built-in **ANSI Engineering (`18×24"`,
     `24×36"`, `36×48"`)** and **ISO/US (`A4`–`A1`, `Letter`, `Tabloid`)**
     presets split large maps into multi-sheet tiles with live tile preview,
     overlap margins, and corner crop/alignment marks.
   - **Portable `.locus` export**: Collects and deduplicates every asset
     referenced by the map (including companion `wall_end` caps and light
     cookies) and writes a self-contained `.locus` file containing an optional
     `(embedded-assets ...)` section with original encoded image bytes and
     asset flags. Opening a portable `.locus` file falls back automatically to
     its embedded assets when local packs are absent, making archival and
     cross-machine sharing effortless while keeping normal working saves
     lightweight.
   - UVTT / FoundryVTT export tracked in post-v1 backlog.

## Options Considered

- **Linear undo list or persistent on-disk history in `.locus`**: Linear lists
  silently drop exploratory branches; on-disk history bloats save files
  (especially with raster brush strokes).
- **Middle-drag pan**: Explicitly rejected due to accidental scroll triggers
  when pressing scroll-wheel buttons.
- **Bare `Wheel` always zooms (`Alt+Wheel` for all tool params)**: Rejected;
  breaks one-handed mouse-centric object rotation, brush sizing, and light
  elevation.
- **Custom binary `.locus` container or v1 PDF output**: Rejected for v1;
  S-expressions reuse `utils/config` with zero new dependencies and stay
  human-inspectable/diffable, while tiled PNG/WebP/JPEG covers engineering
  print workflows cleanly.

## Consequences

- Every session resumes cleanly with zero setup friction, and `.locus` files
  remain deterministic, inspectable, and resilient to missing asset packs.
