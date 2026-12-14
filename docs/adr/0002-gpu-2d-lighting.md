# ADR-0002: Hybrid Physical + Cartographic GPU 2D Lighting & CPU Visibility

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-05 |
| **Status** | Accepted |
| **Modules** | `src/engine/light*.c`, `src/geom/vis*.c`, [`algos/index.html`](../../algos/index.html) |

## Context

TTRPG battlemaps span bright sunlit outdoor scenes (requiring readable grounding
shadows) and moody torchlit dungeons (requiring colored light mixing and soft
wall penumbras). Light radii must match exact tabletop grid distances while
still casting plausible 3D-projected shadows from walls and objects of varying
heights.

## Decision

1. **Hybrid physical + cartographic HDR lightmap (`GL_RGBA16F`)**: Additive
   radiance combining Outdoor/Indoor ambient (split via optional `R8`
   `roof_mask`), directional Sun/Moon (azimuth & elevation), and local Point &
   Spotlight Cone lights supporting both smooth power and TTRPG dual-zone
   bright/dim falloff.
2. **2D horizontal falloff + 3D shadow projection**: Height `z` uses the same
   world units as `(x, y)`. Radial illumination falloff stays strictly 2D
   horizontal (preserving exact tabletop bright/dim grid radii), while `z`
   governs shadow length, receiver clearance, and soft tip falloff.
3. **Walls with height, transmission & soft penumbras**: Support both infinite
   and finite-height walls plus optional RGB tint/opacity (stained glass,
   foliage) and per-wall light-bleed so lit wall faces stay visible. Distance-
   widening soft penumbras derive from each light's `source_radius` (collapsing
   cleanly to hard shadows when `0`).
4. **Grounded height-buffer object shadows + contact AO**: Stamp per-object
   `(height, opacity)` into an overscan-padded `GL_RG16F` target with `GL_MAX`
   blending, build a `2x2 max()` mip pyramid for mip-accelerated raymarching,
   and run a cached `GL_R8` height-aware contact-AO grounding pass.
5. **Identity-knee soft-shoulder compositing**: Linear multiply with identity
   response below knee (`k = 0.80` default) preserving authored map colors under
   neutral `1.0` lighting, with smooth highlight roll-off above `1.0`.
6. **Configurable resolution scale & overscan**: `1.0x` default (crisp print
   export), optional `0.5x` interactive mode, world-space overscan preventing
   off-screen shadow popping, and static/dynamic pass caching.
7. **Standalone CPU 2D visibility polygon (`geom/vis`)**: Build a robust
   angular-sweep visibility polygon (`vis_poly()`) in `geom` handling arbitrary
   crossing/collinear segments (with AFL++ fuzzing) alongside the GPU pipeline.

## Options Considered

- **Strict atmospheric/moody or stylized print-only lighting**: Rejected;
  Locus must handle both dark dungeons and daylit overland maps cleanly.
- **3D distance + Lambertian `cos(θ)` light falloff**: Rejected; raising a
  torch would shrink its tabletop bright/dim grid radius unexpectedly.
- **Full 3D elevated height slabs (`[z_min, z_max]`) in v1**: Deferred to
  [`docs/ideas.md`](../ideas.md) because `GL_MAX` blending breaks on overlapping
  elevated vs. grounded slabs.
- **Area/segment lights and one-way cliff occluders in v1**: Deferred to
  [`docs/ideas.md`](../ideas.md).
- **ACES/Reinhard global tone mapping or raw `[0, 1]` clamp**: Rejected; ACES
  shifts authored sRGB colors under neutral `1.0` light, while raw clamping
  clips overlapping lights harshly.
- **GPU-only lighting with no CPU `geom/vis`**: Rejected; a general-purpose
  CPU visibility polygon is valuable for editor line-of-sight and tooling.

## Consequences

- `engine/light` supports 64+ lights and 2,000+ walls interactively with pass
  caching and zero color shift under neutral daylight.
- `geom/vis` provides reusable exact CPU visibility polygons (`_Float128`
  predicates + Iterated Snap Rounding) verified by `vis_fuzz`.
