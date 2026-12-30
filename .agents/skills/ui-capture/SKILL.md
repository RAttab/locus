---
name: ui-capture
description: Runs Locus in headless EGL mode to execute S-expression UI scripts and capture PNG, WebP, or JPEG screenshots for visual inspection. Use when verifying UI layout, DPI scaling, hover/focus/click interactions, or rendering output without a display server.
---

# UI Capture

Run `build/locus` headlessly via EGL (`EGL_PLATFORM_DEVICE_EXT` via
`eglQueryDevicesEXT`, falling back to `EGL_PLATFORM_SURFACELESS_MESA`) to script
input/visibility changes and inspect rendered frames.

## Build & CLI Flags (`src/locus/main.c`, `src/engine/headless.c`)

Build `build/locus` first with `make locus`. Any headless, script, scale, size, DPI,
MSAA, or shot flag enables headless mode automatically:

| Flag | Argument | Notes |
| :--- | :--- | :--- |
| `-H, --headless` | — | Windowless EGL OpenGL 4.5 Core mode. |
| `-S, --size` | `<WxH>` | Logical DIP viewport in `1..32768` (default `1280x800`). |
| `-x, --scale` | `<S>` | DPI content scale in `(0, 16]` (default `1.0`). |
| `--no-msaa` | — | Disable 4x MSAA on the headless root `render_target`. |
| `-s, --script` | `<path>` | Run S-expression script file (`-` reads `stdin`, 1 MiB cap). |
| `-e, --eval` | `<expr>` | Run inline S-expression script (1 MiB cap; runs after `-s` if both passed). |
| `-o, --shot` | `<path>` | Call `engine_step()` + `chrome_drain_assets()` + `engine_capture()` after scripts and save image. |
| `--shot-dir` | `<dir>` | Base directory for relative `(shot "...")` paths (creates parent dirs; rejects `..`). |
| `--assets-dir` | `<dir>` | Isolated assets root scanned synchronously at startup (skips `~/.locus` assets/cache). |
| `--dpi` | `<N>` | Default print DPI in `0..65535` (default `0`; used by `-o` and `(shot ...)` without DPI). |
| `--software` | — | Sets `LIBGL_ALWAYS_SOFTWARE=1` (llvmpipe fallback if hardware EGL fails). |

## S-Expression Script Syntax (`src/chrome/script.c`)

Parsed via `utils/config` (`;` line comments, stops on first error; 0-byte scripts
are valid no-ops):

- **Frame semantics**: Frame 0 auto-renders on the first input or `(pos ...)`
  lookup. Primitive input/`chrome.*` commands batch onto the pending frame
  (`frame_dirty = true`) until `(frame [n])`. `(pos ...)`, `(shot ...)`,
  `(click ...)`, `(press ...)`, and `(drag ...)` auto-flush pending state first.

### Argument Forms

| Form | Syntax | Notes |
| :--- | :--- | :--- |
| `<pos>` | `(<x> <y>)` \| `(pos <view>[.<elem>] [(<dx> <dy>)])` | Logical DIP coords, or center of visible element (`<view>` alone defaults to `panel`; quotes allowed around `"<view>.<elem>"`; optional integer offset `(<dx> <dy>)`). |
| `<btn>` | `left` \| `right` \| `middle` | Mouse button (`enum ev_button_code`). |
| `<mods>` | Zero or more of `alt`, `ctrl`, `shift` | Bitwise-ORed `enum ev_mods`. |
| `<key>` | Printable ASCII char/string (`a`, `"-"`, `" "`) or name | Specials: `space`, `escape`, `return`, `tab`, `backspace`, `insert`, `delete`, `right`, `left`, `down`, `up`, `page_up`, `page_down`, `home`, `end`, `f1`..`f12`. |
| `<view>` | Registered `chrome_view_str()` name (e.g. `rail`, `status`, `editor`, `tool`, `map`, `scene`, `history`, `showcase`, `assets`, `light`, `shortcuts`, `new_map`, `export`, `prefs`, `perf_hud`) | Must be registered in `chrome.views[]`. |
| `<slot>` | `back` \| `right` \| `left` | Must be supported in `chrome.views[view].slots`. |

### Command Reference

| Command | Category | Effect |
| :--- | :--- | :--- |
| `(chrome.reset)` | Primitive | Calls `chrome_reset()`. |
| `(chrome.show <view> [<slot>])` | Primitive | Calls `chrome_show()` or `chrome_show_slot()`. |
| `(chrome.hide <view>)` | Primitive | Calls `chrome_hide()`. |
| `(chrome.toggle <view>)` | Primitive | Calls `chrome_toggle()`. |
| `(mouse <pos>)` | Primitive | Injects cursor move (`in = true`). |
| `(mouse.leave <pos>)` | Primitive | Injects cursor leave (`in = false`). |
| `(button <down\|up> <btn> [<mods>...])` | Primitive | Injects mouse button state. |
| `(key <down\|up\|repeat> <key> [<mods>...])` | Primitive | Injects keyboard event. |
| `(text "<utf8>")` | Primitive | Decodes UTF-8 and injects codepoints via `ev_inject_text()`. |
| `(scroll (<dx> <dy>))` | Primitive | Injects floating-point scroll delta. |
| `(frame [<n>])` | Barrier | Steps `n` frames (`1..10000`, default `1`). |
| `(click <btn> <pos> [<mods>...])` | Sugar | Flushes, steps `mouse` + `button down`, then steps `button up`. |
| `(dblclick <btn> <pos> [<mods>...])` | Sugar | Flushes, steps `mouse` + `button down` (`clicks = 2`), then steps `button up` (`clicks = 2`), avoiding wall-clock timing flakiness under `--software`. |
| `(press <key> [<mods>...])` | Sugar | Flushes, steps `key down`, then steps `key up`. |
| `(drag <btn> <pos0> <pos1> [<steps>])` | Sugar | Flushes, steps press at `pos0`, `steps` (`1..1000`, default `1`) move frames, then release at `pos1`. |
| `(shot "<path>" [<dpi>])` | Output | Flushes, drains pending async asset scan/decodes (`chrome_drain_assets()`), reads headless FBO, and writes `.png`, `.webp`, or `.jpg`/`.jpeg` (relative paths resolve under `--shot-dir` when set; format from extension, default PNG; `dpi` in `1..65535`). |
| `(load "<path>")` | Map I/O | Loads a `.locus` or `.dungeondraft_map` file (`"..."` or `$"..."`) via `session_load_locus()` / `session_import_dd()` and marks the frame dirty. |
| `(save "<path>")` | Map I/O | Saves the active map to a `.locus` file (`"..."` or `$"..."`) via `session_save_locus()`. |

## Step-by-Step Workflow

1. Build the binary:
   ```sh
   make locus
   ```
2. Run a capture script writing outputs to `/tmp/` (avoid polluting the repo):
   ```sh
   ./build/locus -H -S 1280x800 --no-msaa -e '
     (chrome.reset)
     (shot "/tmp/locus_01_init.png")
     (mouse (pos rail.menu_btn))
     (shot "/tmp/locus_02_hover.png")
     (click left (pos rail.menu_btn))
     (shot "/tmp/locus_03_click.webp")
   '
   ```
   - For HiDPI checks, add `-x 2` (`--scale 2`) and inspect physical resolution (`2560x1600`).
   - For multi-step workflows, pipe via `-s -` or pass a `.cfg` file with
     `-s path/to/script.cfg`, or append `-o /tmp/out.png` for a final capture.
   - Curated Workspace, Export, Curves, Assets, Perf HUD, and Widget capture
     scripts live in `test/chrome/captures/` (`workspace.cfg`,
     `workspace_drawers.cfg`, `export_modal.cfg`, `assets.cfg`, `curves.cfg`,
     `ribbon_stress.cfg`, `perf_hud.cfg`, `widgets.cfg`).
   - **Asset picking in `.cfg` scripts**: Never rely on multi-row/multi-column pixel
     offsets inside `assets.assets_grid` when a test depends on a specific named
     asset (grid/strip mode or tile-size changes silently pick different assets).
     Instead, filter via `assets.assets_search` and click row-0 col-0 `(-140 -240)`
     (which lands inside tile 0 in both full-width strip and multi-column square
     grids):
     ```lisp
     (click left (pos assets.assets_search))
     (press a ctrl)
     (text "vault_wall")
     (frame)
     (click left (pos assets.assets_grid (-140 -240)))
     (frame)
     ```
   - For full delta-checked visual review with procedural SVG test assets
     (`build/visual/assets/`), `1x`/`2x` HiDPI shots, `master` pixel-diff skipping,
     and an offline HTML review gallery (`build/visual/report.html`), run:
     ```sh
     make visual                              # full delta-checked suite vs. master
     make visual VISUAL_SCRIPTS="curves"      # filter specific script(s)
     make visual VISUAL_BASE=none             # capture all without master baseline
     ```
   - If hardware EGL context initialization fails in an isolated environment, add `--software`.
3. Inspect each captured PNG/WebP/JPEG directly with `read_file` to visually verify
   layout bounds, text sharpness, clipping, hover/focus highlights, and z-layering.

## Verification

1. Confirm `build/locus` exits `0` and produces non-empty output images at the
   expected dimensions (`size * scale`):
   ```sh
   file /tmp/locus_01_init.png
   ```
2. Visually inspect the captured image(s) via `read_file`.
3. Run the automated script & headless screenshot test suite when modifying
   `chrome_script` or views:
   ```sh
   make TEST_ARGS="-s script" test-chrome
   ```
