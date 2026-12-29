# ADR-0020: Level Lighting, Shadowed Cookies, Ambiance Presets & Elevation Gizmo

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-23 |
| **Status** | Accepted |
| **Modules** | [`src/engine.md`](../../src/engine.md), [`src/map.md`](../../src/map.md), [`src/session.md`](../../src/session.md), [`src/chrome.md`](../../src/chrome.md), [`src/panels.md`](../../src/panels.md), [`src/editor.md`](../../src/editor.md) |
| **Refines** | [ADR-0002](0002-gpu-2d-lighting.md), [ADR-0012](0012-lighting-elevation-gizmo.md), [ADR-0019](0019-objects-groups-prefabs-and-text.md) |

## Context

Connecting `engine/light` into the live map editor (`chrome_view_editor`) requires
bridging five concrete gaps between the standalone lighting engine and the
interactive authoring model:

1. **Sub-pixel camera alignment & ambient/height edge cases**: `render_light`
   previously accepted integer `struct rect` world bounds (`world_area`,
   `roof_mask`, `obj_tex`/`obj_layer`), clamped `ambient.intensity == 0.0f` to
   `1.0f`, shared one ambient intensity between outdoor and indoor lighting, and
   dropped `INFINITY` heights in `render_light_obj_*()`.
2. **Shadowed light cookies (`asset_kind_light`)**: Dungeondraft
   `textures/lights/*.png` sprites act as gobos/glow cookies that must be clipped by
   walls and object shadows without requiring bindless textures or breaking GL 4.5
   core uniform sampler rules.
3. **Pass 1 height stamping & lit/unlit compositing boundary**: Elevated
   height-class layers (`shadow_h > 0`, including `∞` layers like `Walls` holding
   pillars) can carry Objects, Area Scatters, Area Floors, and Paths, while Grid
   lines, non-printable layers (`GM Notes`), highlights, and gizmos must remain
   readable over dark scenes.
4. **Lighting presets & performance quality**: Authors routinely switch between
   `Dawn`, `Day`, `Dusk`, `Night`, and `Dungeon` ambiance and customize presets
   alongside Map Presets and Default Layers, while interactive lightmap scale
   (`1.0x` vs `0.5x`) is a viewport preference rather than map art state.
5. **Zoom-safe ergonomics & full entity integration**: Light sources are
   level-scoped (no `layer_id`) yet should group (`Ctrl+G`), copy/paste, and save
   into `.prefab` bundles alongside furniture/props, while never overriding bare
   `Wheel` / `Ctrl+Wheel` map zoom or cluttering non-lighting tools.

## Decision

1. **`engine/light` sub-pixel `render_proj`, independent ambient, `∞` height clamp &
   sorted-run cookies**:
   - Upgrade `render_light` world regions (`opts.world_area`, `render_light_resize`,
     `env.roof_area`, `render_light_obj_{tex,layer}`) to `double`
     `struct render_proj` (keeping `render_target.area` unchanged).
   - Split `render_light_env.ambient` into independent `{ color, intensity }`
     structs for `out` and `in` where `0.0f` remains strictly black; accept positive
     `INFINITY` in `render_light_obj_*` and clamp to `65000.0f` (`GL_RG16F` safe
     ceiling).
   - Add optional `cookie.{tex, uv}` to `render_light_src` and pack `cookie_uv[4]`
     into 112-byte `gpu_light`. Sort `statics` and `dyns` independently by
     `cookie.tex`, bind a single
     `layout(binding = 6) uniform sampler2D u_cookie_tex`, and issue one
     `glDrawArraysInstanced` per contiguous texture run (`light_accum_flag_cookie`).
     `light_accum.frag` rotates world offset by `angle`, clips outside `[0, 1]^2`,
     and multiplies `i_rad *= cookie.rgb` **before** `t_wall * v_obj` shadows.
2. **Reused padded `RGBA8` scratch height stamping & lit/unlit compositing split**:
   - Allocate one reused linear `render_target_fmt_rgba8` scratch FBO matched 1:1 to
     `render_light_height_viewport()` / `render_light_pad_area()`. For each visible
     printable layer with `shadow_h > 0` containing non-wall/portal/text art
     (`Object`, `Area → Floor`/`Scatter`, `Path`), render into `h_scratch` culled to
     `pad_world` and stamp via `render_light_obj_layer()`. Walls/Portals submit
     analytic segments via `map_level_extract_lights(..., printable_only = true)`;
     `Area.roofed` polygons paint the `R8` `roof_mask` and supply `env.roof_height`
     (from roofed Area wall layers, defaulting to `3.0` when roofed Areas exist) so
     flat roofs block sunbeams from entering through roofs and exiting south/east
     windows.
   - Render `blur_below`, level `bg`, and visible printable layers (including
     printable `Text`) into offscreen `albedo` and composite via
     `render_light_composite()`; draw Grid, non-printable layers (`GM Notes`),
     highlights, outlines, and gizmos unlit on top.
   - Add `session_topic_lights` so light/env edits skip wall/height/AO/roof
     rebuilds, and isolate actively dragged lights via `editor_set_dyn_light()` →
     `render_light_dyn_*()` against cached `static_lm`.
3. **Level-scoped `map_light`, Lighting Presets & `.prefab` v2**:
   - `map_level` owns `struct map_light_env lighting` (including `smooth_obj_edges`
     default `true`, `soft_obj_shadows` default `true`, `denoise_shadows` default
     `false`, and `grade` mood/stylization controls: `exposure`, `knee`,
     `shadow_desat`, `shadow_floor`, `bands`) and `map_light_arr lights`
     (`Point`/`Cone`, `falloff` `smooth`/`tabletop`/`sharp`, `enabled`, `pos`, `z`,
     `radius.{outer,core,source}`, `intensity`, `color.{center,edge}`, `angle`,
     `cone.{spread,soft}`, optional `cookie`, `group_id`). Default `Walls` layer
     `shadow_h` is `3.0`, paired with default `Wall` `Height = Layer`
     (`map_wall_height_layer`).
   - `map_light_bounds()` uses a tight marker box (`<= 0.75` cells) so marquee
     selection and Group/Prefab bounds stay compact. Uniform Group/Prefab scaling
     scales `radius.{outer,core,source}` while preserving `z` elevation.
   - Ship 5 built-in presets (`Dawn`, `Day` [default], `Dusk`, `Night`, `Dungeon`) +
     up to 64 user presets persisted in `~/.locus/locus.cfg` as
     `(light-presets ...)` and edited in **Preferences → Lighting Presets** (plus
     `light_scale` `1.0x`/`0.5x` in **Preferences → General**).
   - Enable `map_kind_light` in `map_kind_groupable()`, `map_bundle`,
     `map_hist_resize()`, `map_validate()`, and `.prefab` (`map_prefab_version = 2`,
     backward-compatible with v1).
4. **Zoom-safe `Lighting (L)` drawer, gizmo & `Select (V)` integration**:
   - Entering `Lighting (L)` auto-enables the bottom-bar `Lighting` toggle
     (`Shift+L` still toggles manually) and keeps the Right Assets drawer closed
     (`auto_open_assets = false` on `session_tool_light`); clicking the `Cookie`
     slot opens Assets filtered to `Lights` (with warm-amber live-audition picking
     when editing an existing light).
   - 3-tab `Lighting (L)` drawer (`Sources` with `Falloff`, `Ambiance` with preset
     selector/`Save as Preset`/`Manage…`, `Obj Edges`
     `Smooth`/`Soft Penumbra`/`Denoise`, and `Tone & Style` controls, and
     `Layer Heights` with inline sliders + `∞` toggle); `Select (V)` adds an 8th
     `Light` kind filter, `Lights` tree top group, and standalone `Sources`
     Inspector reuse.
   - Unselected light markers appear in `L` and `V` (when the `Light` filter is on)
     and hide in other drawing tools. The elevation stem gizmo (`⊕`, vertical stem +
     `⊙` + `z` pill, radius/core rings, cone aim/spread handles) operates in both
     `L` and `V`.
   - Click empty canvas in `L` places the active mode (`Point`/`Cone`) and selects
     it; drag places & sizes `radius` (and aims if `Cone`). Bare `Wheel` and
     `Ctrl+Wheel` **always** zoom the canvas; modifier-wheel (`Shift+Wheel` =
     `z ±0.25g`, `Shift+Alt+Wheel` = `z ±0.05g`, `Alt+Wheel` = `Radius ±0.5g`)
     scrubs the selected light.

## Alternatives Considered

- **Unshadowed additive cookie overlays**: Rejected; cookies bleeding through solid
  dungeon walls break spatial readability.
- **GLSL sampler array `u_cookie_tex[8]` with `switch` ladder**: Rejected; violates
  GL 4.5 core dynamically-uniform sampler indexing rules and caps unique cookies.
- **Per-entity `render_light_obj_mesh()` stamping**: Rejected; duplicates
  `mesh.frag` taper/AA/border logic and thrashes FBO state on dense scatter areas.
- **Global `render_target.area` float migration**: Rejected; unnecessary blast
  radius outside `engine/light`.
- **Scaling `z` during uniform Group/Prefab scale**: Rejected; distorts fixture
  elevation and shadow lengths unexpectedly.
- **Bare `Wheel` overriding canvas zoom in `Lighting (L)`**: Rejected; breaks
  universal zoom muscle memory across canvas tools.

## Consequences

- **Positive**: Zero cookie-count limit under strict GL 4.5 core, 100% reuse of
  `editor_render_entities()` for heightfield shadows (automatically covering future
  terrain masks), sub-pixel jitter-free lighting while panning/zooming, full
  Group/Prefab/Select parity for lit props, and zero zoom-control surprises.
- **Tradeoff**: `struct gpu_light` grows from 96 to 112 bytes, `editor` retains one
  extra linear `RGBA8` scratch FBO for Pass 1 height stamping when lighting is
  enabled, and `.prefab` bumps to `version 2` (still reading v1 cleanly).
