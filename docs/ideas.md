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
