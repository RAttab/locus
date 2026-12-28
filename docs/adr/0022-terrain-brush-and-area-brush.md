# ADR-0022: Sparse `R8` Terrain Brush Masks, GPU Chunk Atlas & Multi-Ring Area Circle Brush

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-28 |
| **Status** | Accepted |
| **Modules** | `src/map/`, `src/engine/`, `res/shaders/`, `res/icons/`, `src/io/`, `src/session/`, `src/editor/`, `src/chrome/` |
| **Refines** | [ADR-0010](0010-terrain-brush-masks.md), [ADR-0018](0018-parametric-areas-and-extrusions.md), [ADR-0021](0021-io-module-persistence-and-export.md) |

## Context

[ADR-0010](0010-terrain-brush-masks.md) established stacked per-layer `R8`
terrain alpha masks at a high level, leaving concrete chunk storage, GPU
compositing, undo compression, `.locus` mask serialization, `Select` tool
interaction, and cave-carving ergonomics to the implementation stage. In
addition, manual cave carving with live Area wall/floor/scatter extrusions
benefits from a circular brush shape mode inside `Area` (`A`) that sweeps a
disc along a pointer stroke and outputs editable multi-ring curves.

## Decision

1. **First-class `map_kind_brush` items with sparse `64×64` `R8` chunks**:
   - Terrain masks live in `lvl->brushes` and participate in `layer->items`
     Z-order alongside Area floors, Paths, Walls, Objects, and Texts, with
     per-mask `floor` asset ref, `Scale`, `Angle`, `Tint`, and an integer
     grid-cell `origin { x, y }`.
   - Masks store sparse `64×64` `R8` chunks at `32 px/cell` (`2×2` grid cells
     per chunk, hard-capped at `16384` chunks per mask), supporting overhanging
     paint outside `[0..W]×[0..H]`. `map_resize()` shifts `origin` by
     `(+d_left, +d_top)` in O(1) with zero pixel copying, zero resampling loss,
     and bit-exact undo.
   - Painting with a `floor` asset auto-targets the topmost matching mask on the
     active layer (or creates a new top mask on first paint); the `Brush` drawer
     lists active-layer masks with `↑`/`↓` reorder, `+ New` (to stack duplicate
     materials higher), and delete. Fully erased masks free all zeroed chunks
     immediately while remaining listed until explicitly deleted or undone.
2. **Dab accumulation, self-inverse XOR+RLE undo & layer-height shadows**:
   - Modes: `Paint` (`1`), `Erase` (`2`, with `[ Active | All ]` target scope
     obeyed by `Alt+Drag`), and `Smooth` (`3`, active mask alpha blur).
   - Flow accumulation (`Strength`), radial `Softness`, and single world-space
     `Noise Edge` (`0–100%`, frequency scaling inversely with brush radius).
   - Live strokes lazily snapshot pre-stroke chunks; commit computes
     self-inverse `orig[i] ^ cur[i]` zero-run RLE deltas (`map_brush_delta`)
     across all touched masks (optionally paired with auto-created mask
     creation in one undo step).
   - Rendering through the unified `editor_render_entities()` pipeline means
     masks painted on `shadow_h > 0` layers automatically stamp heights and
     receive contact AO, while `shadow_h == 0` layers stay albedo-only, with
     100% Canvas–Export WYSIWYG parity.
3. **Paged `1024×1024` `GL_R8` GPU chunk atlas & `brush_mask` shader**:
   - `engine` adds `render_tex_r8_alloc()`, `render_tex_r8_update()`, and
     `render_masked()` (`render_cmd_quad_masked` + GLSL 450
     `res/shaders/brush_mask.{vert,frag}` pulling from the existing `gpu_quad`
     SSBO with dual-texture binding `u_tex` + `u_mask`).
   - `editor/render_brush.c` caches dirty chunks in `1024×1024` `GL_R8` atlas
     pages (`15×15 = 225` slots of `66×66` px: `64×64` core + `1 px` neighbor
     border for seamless `GL_LINEAR` filtering), coalescing all visible chunks
     on a page into a single draw call.
4. **`.locus` macro-tile lossless WebP persistence & `Select` integration**:
   - `.locus` v1 serializes non-empty masks under `(brushes ...)` as auto-tiled
     `<= 4096×4096 px` lossless WebP blobs (`(tile <ox> <oy> %"...")`) via
     `utils/image` (`make_rgba(v, v, v, 255)`), staying well below WebP's
     `16383 px` dimension limit while compressing far tighter than per-chunk
     headers. Brush floor assets embed transitively in `(embedded-assets ...)`;
     `.dungeondraft_map` export warns and skips brushes.
   - `Select` (`V`) widens its filter bitmask to `uint16_t` with a 9th `Brush`
     toggle (`icon_paint`), shows masks in `Items` (Z-order drag, Layer move,
     Delete, and `Inspector` reuse of `Brush`'s material/asset controls), and
     ignores `map_kind_brush` on canvas click/marquee picking so terrain never
     interferes with selecting props. Excluded from Groups, Clipboard, and
     Prefabs.
5. **Multi-ring `Area` Circle Brush (`Shift+B`) for cave carving**:
   - 5th shape mode in `Area` (`A`) `Reshape` (also active in `Select → Area
     Inspector` booleans) with conditional `Radius` & `Roughness` (`0–100%`)
     sliders, bare `Wheel` = `Radius` / `Shift+Wheel` = `Roughness` /
     `Ctrl+Wheel` = Zoom, unsnapped freehand drag, and single-click alcove
     stamping.
   - `map_area_shape_brush()` sweeps round-capped convex capsules via balanced
     binary-tree `poly_bool_union`, applies optional deterministic rocky normal
     perturbation + `poly_clean()`, and simplifies each ring with closed-loop
     RDP into multi-ring closed `map_curve`s (`catmull_rom` following
     `Auto-Smooth (S)`), preserving interior pillar holes in a single stroke
     through `map_area_apply_bool_curves()`.

## Options Considered

- **1 GL texture per `64×64` chunk**: Rejected; breaks draw-call batching (1
  draw call per chunk) and creates GL object churn during live strokes.
- **Per-`64×64`-chunk WebP blobs in `.locus`**: Rejected; hundreds of WebP
  headers bloat save files relative to `<= 4096×4096` macro-tiles.
- **Raster `R8` + Marching Squares for `Area` Circle Brush**: Rejected;
  introduces grid-quantized staircase contours compared to exact vector capsule
  union via `geom/bool`.

## Consequences

- `src/map` gains `brush.{h,c}`, `brush_paint.c`, `map_brushes.c`, and
  multi-ring `map_area_shape_brush()` / `map_area_apply_bool_curves()`.
- `src/engine` gains `GL_R8` texture primitives and `render_masked()` with
  `res/shaders/brush_mask.{vert,frag}`, while `res/icons/manifest.toml` (and
  generated `src/engine/icons_db.{h,c}`) owns the `paint` / `blur` UI icons.
- `src/editor/tools/stub.c` is no longer needed for `session_tool_brush` (all 9
  core tools are now concrete implementations).
