---
name: code-review
description: Thorough pre-gate and on-demand code review checklist for Locus covering C23 memory/numeric safety, OpenGL 4.5 & GLSL 450 invariants, internal library reuse, UI/UX contracts, test/fuzz/Valgrind hygiene, style compliance, and doc/skill synchronization. Load when auditing `git log -p master..<stage>` or reviewing substantial changes.
---

# Code Review Checklist (`pro` Pre-Gate Audit)

Inspect `git log --stat master..<stage>` and `git diff master..<stage>` (skip line-by-line review of generated `src/engine/glad/gl.{h,c}` except verifying the requested OpenGL version header).

## 1. C23 Safety, Lifetimes & Numeric Edge Cases
- **Overflow & signedness**: Check signed `int64_t` / `unit` arithmetic (`x + w`, `a - b`, shifts) for UB; prefer `ckd_add`/`ckd_sub`/`ckd_mul` or `double` intermediate math on wide coordinate bounds (`INT64_MIN`/`INT64_MAX`).
- **Non-finite floats**: Check all public float/double entry points (`angle`, `scale`, `radius`, `width`, `uv`, `proj`, `falloff`, `spread`) against `NaN`, `±Inf`, zero, and negative values (never emit non-finite floats into GPU buffers or divide by `<= 0`).
- **Bounds & off-by-one**: Verify capacity asserts (`<= cap` vs `< cap`), `uint32_t`/`GLsizei` count ceilings, buffer/string NUL termination, and zero-length inputs.
- **Container contracts**:
  - `htable` and `hset` never receive key `0` (`assert(key)`).
  - `vec*`, `ring*`, and `hset` return pointers are always captured on mutating calls.
  - `arr(T)` / `strbuf` / `mem_alloc*` ownership is paired with cleanup/free on every path (including early error returns).
- **Control flow bugs**: Watch for accidental short-circuiting of side-effectful calls (`if (a_event() || b_event())`), missing `break`s, or stale state across reset/re-init cycles.

## 2. OpenGL 4.5, Shaders & Color-Space Invariants
- **Color space & premultiplied alpha**:
  - Color targets (`srgb8`) and linear HDR targets (`rgba16f`) both convert `struct rgba` inputs via sRGB→linear premultiplied on draw and clear (`glClearColor`), and un-premultiply properly in `render_target_read()`.
  - `render_blend_add` does not blow past `alpha = 1.0` on floating-point `rgba16f` targets.
  - Multi-element shapes (e.g., fill + stroke) render in a single quad or composite cleanly under all blend modes (`over`, `add`, `mul`, `erase`, `copy`) without double-blending AA edges.
- **ABI & GLSL layout**:
  - Every CPU struct uploaded to SSBO/VBO (`gpu_quad`, `gpu_mesh_vert`) has a `static_assert(sizeof(...) == ...)` matching GLSL `std430` / vertex attrib formats, and shader `const uint` discriminants/flag bits match C enums.
  - Shaders validate under `make shaders` (`glslang --glsl-version 450`).
- **GL lifecycle & state hygiene**:
  - `glDetachShader` before `glDeleteShader`; every `glCreate*`/`glGen*` resource has a matching `glDelete*` on close/resize.
  - Layer, clip, projection, and pass stacks balance cleanly; `glScissor` subtracts non-zero `area.{x,y}` origins; nested `render_target_begin/end` preserves outer pass state and restores FBO + viewport.

## 3. Internal Library Reuse
Flag hand-rolled loops, allocators, parsers, or raw syscalls where Locus already provides an internal utility:
- `utils`: `arr*`, `vec*`, `ring*`, `htable`, `hset`, `bits`, `heap`, `str_*`, `strbuf_*`, `mfile_*`, `config`/`token`, `image_*`, `color` (`rgba_*`, `srgb_*`), `fs`/`path_*`, `rng_*`, `errf`/`failf`.
- `engine` / `ui`: `engine_area`/`viewport`/`scale`, `render_proj`, `ui_layout*`, `ui_focus*`, `ui_str*`.

## 4. UI / UX & Event Contracts
- `ui_panel_render()` leaves 3 layers pushed for `ux_render()` to pop; all other widgets balance their own `render_layer_push/pop` and `render_clip_push/pop`.
- Focusable widgets register in `ui_focus` in logical Tab order and hide cleanly when inactive/switched tabs.
- `ux_*_elem()` returns `rect_nil()` when hidden and accurate `w.r` when visible; `ux_view_str` / `ux_view_parse` stay symmetric.
- 1px borders align on pixel centers (use `render_rect` fills/strokes rather than integer-boundary `render_line` hairlines) and look crisp at both 1× and 2× HiDPI.

## 5. Testing, Fuzzing & Valgrind Hygiene
- Every new/changed behavior has deterministic tests and headless GL pixel assertions (not just CPU struct checks) covering boundary inputs, negative/error paths, and non-default options/formats.
- Fuzz harnesses call `test_fuzz_open()` (`__AFL_INIT()`) **before** multi-threaded EGL/Mesa init (`engine_init_headless()`), bound persistent-loop caches, and clean temp dirs.
- Any `locus.supp` additions are narrowly scoped to verified external driver frames (e.g., `obj:*/libgallium-*.so`), never masking Locus uninitialized reads or leaks.

## 6. Style & Documentation Sync
- Verify [`docs/style.md`](../../../docs/style.md): centralized `#include`s in `src/<mod>.{h,c}` (none inside `src/<mod>/*.{h,c}`), strict `snake_case`, `#pragma once`, `constexpr`, `nullptr`, section banners, flat control flow, and explanatory comments on non-trivial math/algorithms (cross-referencing `algos/` where applicable).
- Run the **Change → Affected Docs Matrix** in `.agents/skills/sync-docs/SKILL.md` and confirm `./scripts/check-docs.sh` passes with zero broken links and zero stale symbol/version references.

## Output Format
Return a concise, prioritized report with **only real, actionable findings** (no filler or praise):
1. **Critical / Bug** — correctness, crash, UB, leak, visual/color corruption.
2. **Moderate / Edge Case** — boundary failure, missing coverage, non-trivial contract risk.
3. **Minor / Polish & Docs** — alignment, cleanup, style/doc/skill drift.

Cite exact `path:line` and concrete fix for each item. If a category has no issues, omit or state clean in one line.
