# Ideas (`ideas.md`)

Parked ideas and design notes to revisit if current patterns become cumbersome.

---

## Automatic `ui_widget` Focus Registration via Struct Scanning

If manual `ui_focus_register()` / `ui_focus_register_n()` calls grow tedious across large `ux_*` views:

- **Mechanism**: Widen `ui_widget_magic` in [`src/ui/types.h`](../src/ui/types.h) to a random 64-bit value aligned to `alignof(struct ui_widget)` (8 bytes), add a `bool tabbable` flag set by focusable widget constructors (`ui_input_new`, `ui_button_new`, etc.), and expose a single helper `ui_focus_scan(panel, ux, sizeof(*ux))` (or macro `ui_focus_register_struct(panel, ux)`).
- **Scan**: Walk `[base, base + size - sizeof(struct ui_widget)]` in 8-byte steps using `memcpy()` to inspect candidate magic words (avoiding strict-aliasing UB), registering each matching `w->tabbable` widget in struct field order.
- **Caveats to account for**:
  - **Nested composite widgets**: Internal sub-widgets (e.g., spinbox `+`/`-` buttons, panel close button) must clear `tabbable` or be skipped so blind scanning does not register them.
  - **Heap-allocated widgets**: Dynamic rows/collections allocated outside `*ux` still require explicit `ui_focus_register()`.
  - **Layout coupling**: Reordering fields in `struct ux_*` changes Tab order.
  - **Padding & provenance**: Safe with `mem_alloc_t()` / `-ftrivial-auto-var-init=zero`, though pointer-provenance strictness under future sanitizers/compilers should be verified.
  - **Section lists**: Collapsible sections already maintain `void *section[]` arrays for `ui_widget_visible_n()`, which can be passed straight to `ui_focus_register_n()` without scanning.

---

## Rename Execution Tier Tags to `light`, `balanced`, and `heavy`

If the periodic-table tier tags (`[hydrogen]`, `[neon]`, `[design]`) feel opaque when reading [`docs/todo.md`](todo.md) or onboarding new skills:

- **Mechanism**: Replace the task/model tier tags across [`docs/todo.md`](todo.md), [`AGENTS.md`](../AGENTS.md), and workspace skills ([`stage-loop`](../.agents/skills/stage-loop/SKILL.md), [`backlog`](../.agents/skills/backlog/SKILL.md), [`debug`](../.agents/skills/debug/SKILL.md), [`code-review`](../.agents/skills/code-review/SKILL.md)) with self-descriptive compute-weight names:
  - `[hydrogen]` → `[light]` (maps to `Model: "flash_lite"`).
  - `[neon]` → `[balanced]` (maps to `Model: "flash"`).
  - `[design]` / `pro` → `[heavy]` (maps to `Model: "pro"`).
- **Caveats to account for**:
  - **Approval-gate distinction**: Currently `[design]` carries two meanings—using the `pro` model *and* pausing for human approval before coding. Splitting or keeping an explicit gate note (e.g., `[heavy]` + design gate) avoids accidentally skipping the human review pause on architectural specs or triggering an unnecessary pause on `[heavy]` debugging/audit tasks.
  - **Tool API enum names**: `invoke_subagent` still takes literal `"flash_lite"`, `"flash"`, and `"pro"` strings for its `Model` parameter, so the routing table in [`stage-loop`](../.agents/skills/stage-loop/SKILL.md) must keep the explicit tag → `Model` mapping.

---

## Area & Segment Light Sources (`engine/light`)

If battlemap authoring needs extended linear or polygonal emitters (lava rivers, glowing runes, window strips, fireplaces) where chains of point lights feel clunky or show hot-spot scalloping:

- **Mechanism**: Add a segment-light primitive (`(a, b, z, radius, source_radius, color)`) to the `engine/light` SSBO pipeline described in [`algos/lighting.html`](../algos/lighting.html#sec6-spec). Evaluate capsule distance from receiver `P` to segment `ab` for 2D falloff, and project each occluding wall onto the segment's angular span (or sample a small stratified set of emitter points along `ab`) for soft penumbras.
- **Caveats to account for**:
  - **Wall projection complexity**: Unlike a disk emitter (where `u(Q)` projects onto a fixed transverse bar at distance `d_L`), an oblique line emitter varies in distance across its length, so wall occlusion must either integrate analytically over the segment or subdivide into virtual point emitters.
  - **Object raymarch fan-out**: Marching the `RG16F` height buffer toward a single closest point on `ab` can produce abrupt shadow jumps near segment bends unless softened or multi-sampled.

---

## One-Way Directional Wall Occluders (`engine/light`)

If multi-elevation outdoor or cavern maps need cliffs, balconies, and terraces that let light shine downward from high ground while blocking light coming up from low ground:

- **Mechanism**: Add a signed one-way flag bit to `struct render_light_wall` / `gpu_wall` (see [`algos/lighting.html`](../algos/lighting.html#sec6-gpu)) using the segment's left-hand normal `n = pt_perp_left(b - a)`. Skip wall occlusion in `light_accum.frag` whenever the light lies on the pass-through side (`dot(L - a, n) > 0`, or sun direction aligns with `n`).
- **Caveats to account for**:
  - **Winding consistency**: Artists need clear visual directional ticks in the editor (matching `geom` Y-down `path_align_left` orientation) so one-way walls are not drawn backwards by accident.
  - **Global sun & finite height interaction**: Decide whether a one-way cliff casts a finite-height shadow when the sun shines from the *high* side onto the *low* side (yes—a cliff edge still casts a drop shadow down onto the lower basin!) vs. zero shadow when shining from the high side onto the high plateau.

---

## Detached Elevated Object Height Slabs (`z_min > 0`)

If maps frequently need floating canopies, hanging chandeliers, bridges, or archways that cast detached shadows offset from their footprint while allowing light to pass underneath:

- **Mechanism**: Widen the Pass 1 height buffer (see [`algos/lighting.html`](../algos/lighting.html#sec4-buffer)) from `GL_RG16F` `(z_top, opacity)` to `GL_RGBA16F` `(z_top, z_min, opacity, 0)`, and test `z_ray(s) ∈ [z_min, z_top]` (with vertical penumbra band `±Δz_pen`) during Pass 3 heightfield raymarching instead of `z_ray(s) ≤ z_top`.
- **Caveats to account for**:
  - **`GL_MAX` blending breaks on `z_min`**: Taking `max()` independently on `z_top` and `z_min` when a grounded pillar (`[0, 3.0]`) overlaps a floating canopy (`[2.0, 4.0]`) would falsely produce `[2.0, 4.0]`, letting light leak under the solid pillar! Overlapping elevated slabs require either a separate elevated layer pass or depth-sorted custom blending.
  - **Mip pyramid validity**: The max-height mip pyramid still safely accelerates skipping when `z_ray > max(z_top)`, and can store `(max(z_top), min(z_min))` to skip rays passing strictly underneath canopies too.

---

## Coarse 2D Screen-Tile Wall Binning for Global Sun & Giant Lights

If profiling large outdoor maps (`> 100` sun-visible walls, or massive full-screen lights) shows per-fragment wall loops in `light_accum.frag` bottlenecking frame time (especially on CPU / `llvmpipe`):

- **Mechanism**: Partition the viewport into coarse screen tiles (e.g., `16×16` tiles) on the CPU (or a compute shader) during wall culling in `engine/light_cull.c`, binning each wall segment only into tiles overlapping its extruded shadow bounding box along the sun direction (see [`algos/lighting.html`](../algos/lighting.html#sec3-terms)). Each sun fragment indexes its tile's slice `(tile_wall_offset, tile_wall_count)` instead of looping over all viewport-visible walls.
- **Caveats to account for**:
  - **Shadow-box projection bounds**: For finite-height walls under sun elevation `θ`, the extruded shadow box extends `(h_w / tan(θ))` along `(cos φ, sin φ)` (plus angular penumbra pad `tan(β_sun)`). Infinite walls (`h_w = ∞`) extend to the viewport edge along the sun vector.
  - **CPU culling cost vs. payoff**: Only worth activating above a wall-count threshold (e.g., `> 64` sun-visible walls); below that, a flat culled list avoids tile-binning overhead and keeps cache locality high.
