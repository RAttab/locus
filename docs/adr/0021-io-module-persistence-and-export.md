# ADR-0021: Pure Headless `io` Module, `.locus` & Dungeondraft I/O, Export Presets & Session Restore

| Field | Value |
| :--- | :--- |
| **Date** | 2026-12-25 |
| **Status** | Accepted |
| **Modules** | `src/io/`, `src/map/`, `src/utils/`, `src/assets/`, `src/session/`, `src/engine/`, `src/ui/`, `src/chrome/`, `src/panels/`, `src/editor/`, `src/locus/` |
| **Refines** | [ADR-0013](0013-history-input-persistence-and-export.md), [ADR-0016](0016-ux-module-split-session-hub-and-ui-ergonomics.md), [ADR-0019](0019-objects-groups-prefabs-and-text.md) |

## Context

Locus needed native `.locus` persistence (unified with `.prefab` and `F12` debug
dumps), desktop file lifecycle and crash recovery, multi-sheet print export
with reusable global presets, and bidirectional Dungeondraft
(`.dungeondraft_map`) import/export—with clean room for future UVTT/Foundry VTT
export—without breaking the module DAG (`session` zero-`engine` isolation and
`panels`/`editor` mutual isolation).

## Decision

1. **Pure headless `src/io.{h,c}` module**:
   - Depends strictly on `common`, `utils`, `geom`, and `map` (zero `assets`,
     `engine`, `ui`, or `chrome` linkage; `test/io` links `OBJECTS_NO_ENGINE` +
     `map.o` + `io.o`).
   - Owns one canonical entity S-expression codec shared by `.locus` v1,
     `.prefab` v1 (migrated from `src/map/prefab*.{h,c}` while `map/bundle`
     stays in `map/`), and `F12` `chrome_workspace_debug_dump()`, plus
     `.dungeondraft_map` JSON import/export, print-sheet tiling/crop-marks/
     size-cap estimation/encoding, and `(export-presets ...)`.
   - Bridges asset resolution (`struct io_asset_resolver` implemented by
     `session` over `assets_db`) and offscreen tile rasterization
     (`io_level_render_fn` implemented by `editor` and wired by `locus`) through
     explicit narrow callbacks.
2. **First-class S-expression literal types & `.locus` v1 schema**:
   - Extend `utils/token` & `utils/config` with three native literal types whose
     prefixes are disjoint from `token_sym_char()`: `token_color`
     (`#RRGGBB`/`#RRGGBBAA` parsed directly into `struct rgba`), `token_bytes`
     (`%"<base64>"` zero-copy base64 slice decoded via `b64_decode()`), and
     `token_path` (`$"<path-or-uri>"` control-char-validated path/URI literal
     supporting spaces), keeping `sizeof(struct token) == 32` and retaining
     legacy quoted-string read compatibility for existing `locus.cfg`/`.prefab`
     files.
   - Strict major version rejection (`version > 1`), warn-and-skip unknown
     optional keys/forms within `version == 1` (forward-compatible with future
     Brush `R8` masks and Guides), exact entity `map_id_seq` preservation,
     header-first optional `<= 384×384` WebP map thumbnail (`(thumb %"...")`)
     with fast `io_locus_probe()` stopping before `(levels ...)`, and in-memory
     `hist_tree` only (reaffirming ADR-0013).
   - Opening a `.locus` with `(embedded-assets ...)` mounts a map-scoped
     fallback overlay in `assets_db` (local packs take precedence) and sets a
     sticky portable flag so regular `Ctrl+S` preserves embedded payloads (and
     never drops locally missing assets).
   - Missing assets render as non-destructive amber-tinted drafting
     placeholders at cached `(w, h)` and list in a collapsible `Scene` warning
     banner with click-to-select.
3. **Desktop file lifecycle, session restore & crash autosave**:
   - Unified `Ctrl+O` (auto-detecting `.locus` vs `.dungeondraft_map`, backed
     by a `ui_file_dialog` right-hand preview pane with built-in
     `.png`/`.webp`/`.jpg`/`.jpeg` image previews via `utils/image`, custom
     `ui_file_preview_ops` hooks for `.locus`/`.dungeondraft_map`, and
     `;`-separated multi-extension filters), `Ctrl+S`/`Ctrl+Shift+S` (embedding
     an active-level WebP thumbnail), dirty `Save`/`Discard`/`Cancel` guard
     including window `X` close (`engine_host.close_req`), Recent Files (last 8)
     in the `≡` menu, positional CLI map argument, and `(load)`/`(save)` script
     commands.
   - `~/.locus/locus.cfg` `(session ...)` restores last saved map path, camera,
     active level/layer, active tool, open drawers & widths, status toggles, and
     recent files (leaving per-tool creation defaults fresh).
   - Debounced dirty-only atomic autosaves in `~/.locus/autosave/` (~30s idle /
     2 min periodic, without re-bundling unchanged embeds) drive a startup
     `Recover`/`Discard` crash prompt.
4. **Unified `Export` (`Ctrl+E`) modal & `(export-presets ...)`**:
   - Single modal supporting **Print / Image**, **Portable `.locus`**, and
     **Dungeondraft (`.dungeondraft_map`)** with an inline miniature sheet-tile
     preview, optional file-size cap advisor + JPEG/WebP quality auto-tuning,
     white printer-friendly margins with dark corner crop/alignment marks and
     corner labels (`<base>_r1c1.ext`), and frame-paced tile-by-tile progress +
     `Cancel`.
   - Built-in + up to 64 user Print-Image presets persisted under
     `(export-presets ...)` in `~/.locus/locus.cfg`, mirrored in a fifth
     `Export Presets` tab in `Preferences & Presets`.
5. **Bidirectional Dungeondraft `.dungeondraft_map` (Format 3) codec**:
   - Streaming `struct json_writer` in `utils/json` paired with existing
     `json_parse()` for zero-DOM export.
   - High-fidelity mapping for grid/levels (`world.levels` JSON object),
     Z-bucketed layer mapping (`-400..900` ↔ Locus height-class layers, also
     preserving rare custom integer layers), ARGB↔RGBA hex conversion, walls +
     nested/freestanding portals, objects + `custom_color`, local-`edit_points`
     paths, patterns ↔ Areas, lights/ambient, and texts, with explicit summary
     warnings for deferred/lossy features (`terrain`/`water`/`cave`/`roofs`/
     `materials`/`tiles` on import; `hex`/cones/cookies/groups/loose assets on
     export) documented in `README.md` toward eventual full DD parity.

## Options Considered

- **Depending on `assets` / `engine` directly from `src/io/`**: Rejected; pulls
  GLFW/EGL/GL into `io` and breaks `session`'s zero-`engine` link boundary.
- **Persisting `hist_tree` undo deltas in `.locus`**: Rejected; freezes 31+
  internal command structs into permanent file schemas and bloats saves once
  Brush strokes land.
- **Building a full `json_doc` DOM for DD export**: Rejected; streaming
  `json_writer` avoids multi-MB duplicate allocations and serves future VTT
  exports directly.

## Consequences

- All map codecs, print tiling, and future VTT exports live in one isolated,
  fast-to-fuzz headless `io` module while keeping `session`, `panels`, and
  `editor` DAG boundaries intact.
- Existing `map_prefab_*` callers migrate to `io_prefab_*`, and `F12` debug
  dumps stay permanently synchronized with `.locus` serialization.
