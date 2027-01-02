# Architecture Decision Records (ADRs)

Append-only record of major architectural, rendering, and UX decisions in
Locus—capturing context, rejected alternatives, tradeoffs, and offline UI mocks
([`mocks/`](mocks/0007-workspace-layout.html)) so [`docs/project.md`](../project.md)
and [`docs/chrome.md`](../chrome.md) remain terse present-tense references.

When revisiting a settled decision, write a new ADR and mark the old record
`Superseded by ADR-NNNN` rather than deleting history.

## Index

| ID | Date | Title | Status | Mocks |
| :--- | :--- | :--- | :--- | :--- |
| [ADR-0001](0001-geom-pipeline.md) | 2026-12-03 | Standalone `geom` 2D Geometry & Exact Boolean Pipeline | Accepted | — |
| [ADR-0002](0002-gpu-2d-lighting.md) | 2026-12-05 | Hybrid Physical + Cartographic GPU 2D Lighting & CPU Visibility | Accepted | — |
| [ADR-0003](0003-embedded-icon-atlas.md) | 2026-12-08 | Embedded HiDPI UI Icon Atlas Pipeline | Accepted | — |
| [ADR-0004](0004-ui-visual-language-and-layout.md) | 2026-12-08 | Dark Drafting-Table Visual Language & Retained `ui_layout` DSL | Accepted | [Density](mocks/0004-ui-density.html), [App Icon](mocks/0004-app-icon.html) |
| [ADR-0005](0005-scoped-commands-and-shortcuts.md) | 2026-12-11 | TOML-Driven Scoped Command Registry & Keybinding Dispatch | Accepted | — |
| [ADR-0006](0006-assets-database-and-packs.md) | 2026-12-11 | Indexed Asset Database, `.dungeondraft_pack` Support & Browser | Accepted | — |
| [ADR-0007](0007-editor-workspace-chrome.md) | 2026-12-14 | Vertical-First Workspace Chrome, Overlay Drawers & Unified Scene Panel | Accepted (partially superseded by ADR-0017) | [Layout](mocks/0007-workspace-layout.html), [Scene](mocks/0007-scene-layers.html) |
| [ADR-0008](0008-world-grid-and-height-layers.md) | 2026-12-14 | `double` Grid-Cell World Space & Height-Class Layer Model | Accepted | — |
| [ADR-0009](0009-parametric-areas-and-curves.md) | 2026-12-14 | Live Parametric Areas, Universal Select & Direct Curve Handles | Accepted | [Curves](mocks/0009-area-curve-handles.html) |
| [ADR-0010](0010-terrain-brush-masks.md) | 2026-12-14 | Stacked Per-Layer `R8` Soft-Mask Terrain Brush | Accepted | [Brush](mocks/0010-terrain-brush.html) |
| [ADR-0011](0011-walls-portals-props-and-text.md) | 2026-12-14 | Walls, Non-Destructive Portals, Objects/Prefabs & System Fonts | Accepted (partially superseded by ADR-0017) | — |
| [ADR-0012](0012-lighting-elevation-gizmo.md) | 2026-12-14 | Unified Lighting Drawer & On-Canvas Elevation Stem Gizmo | Accepted | [Gizmo](mocks/0012-lighting-gizmo.html) |
| [ADR-0013](0013-history-input-persistence-and-export.md) | 2026-12-14 | Branching History, Input Grammar, `.locus` Persistence & Print Export | Accepted | — |
| [ADR-0014](0014-map-foundation-bvh-and-history.md) | 2026-12-14 | Headless `map` Module, Dynamic BVH, Ryū Float I/O & Branching History | Accepted | — |
| [ADR-0015](0015-workspace-chrome-profiles-and-ux-layout.md) | 2026-12-15 | Workspace Chrome, Per-Tool Asset Filter Profiles & `src/chrome/` View Layout | Accepted | — |
| [ADR-0016](0016-ux-module-split-session-hub-and-ui-ergonomics.md) | 2026-12-17 | 4-Layer UX Module Split, Headless `session` Hub & `ui` Ergonomics | Accepted | — |
| [ADR-0017](0017-curves-paths-walls-portals-and-select.md) | 2026-12-18 | Direct Curve Handles, Unified Path/Wall/Portal Geometry & Select Inspector Split | Accepted | — |
| [ADR-0018](0018-parametric-areas-and-extrusions.md) | 2026-12-21 | Parametric Multi-Ring Areas, Live Extrusions & Scatter | Accepted | — |
| [ADR-0019](0019-objects-groups-prefabs-and-text.md) | 2026-12-22 | Objects, Red-Channel Recoloring, Cross-Layer Groups, Prefabs, Universal Clipboard & System Fonts | Accepted | — |
| [ADR-0020](0020-level-lighting-cookies-presets-and-gizmo.md) | 2026-12-23 | Level Lighting, Shadowed Cookies, Ambiance Presets & Elevation Gizmo | Accepted | [Gizmo](mocks/0012-lighting-gizmo.html) |
| [ADR-0021](0021-io-module-persistence-and-export.md) | 2026-12-25 | Pure Headless `io` Module, `.locus` & Dungeondraft I/O, Export Presets & Session Restore | Accepted | — |
| [ADR-0022](0022-terrain-brush-and-area-brush.md) | 2026-12-28 | Sparse `R8` Terrain Brush Masks, GPU Chunk Atlas & Multi-Ring Area Circle Brush | Accepted | [Brush](mocks/0010-terrain-brush.html) |
| [ADR-0023](0023-bench-and-perf-hud.md) | 2026-12-29 | Two-Tier Telemetry, VRAM Accounting, `F3` Performance HUD & `bench/` Suite | Accepted | [Perf HUD](mocks/0023-perf-hud.html) |
| [ADR-0024](0024-perf-lighting-cache-quality-and-vram-lru.md) | 2026-12-29 | Tiled Lighting Cache, Quality Tiers, Interaction Draft Mode & VRAM LRU | Accepted | — |
