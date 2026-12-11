/* ux_cmd.h
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// scope
// -----------------------------------------------------------------------------

constexpr size_t ux_scope_stack_cap = 8;

struct ux_scope_spec
{
    const char *name;      // Stable id ("global", "light", "area", "area.square")
    const char *label;     // Display label ("Global", "Lighting", "Area Tool", "Square")
    enum ux_scope_kind kind;
    ux_scope_t parent;     // 0 -> ux_scope_global (except global itself)
    enum ux_view view;     // Owning view for canvas/panel scopes (ux_view_nil if none)
};

ux_scope_t ux_scope_add(struct ux_scope_spec); // For dynamic modes & unit tests
#define ux_scope(...) ux_scope_add((struct ux_scope_spec) { __VA_ARGS__ })

ux_scope_t ux_scope_find(struct str name);
const struct ux_scope_spec *ux_scope_info(ux_scope_t);
ux_scope_t ux_scope_for_view(enum ux_view);

void ux_scope_set_canvas(ux_scope_t); // Prunes active modes owned by a different canvas
// Canvas-owned modes require their ancestor canvas scope to be active.
void ux_scope_set_mode(ux_scope_t); // Replaces sibling modes, preserves/auto-pushes ancestors
void ux_scope_push(ux_scope_t);
void ux_scope_pop(ux_scope_t);      // Pops scope and any child scopes above it
void ux_scope_clear_modes(void);

bool ux_scope_is_active(ux_scope_t);
size_t ux_scope_active_stack(ux_scope_t *out, size_t cap); // Lowest (global) -> highest

enum ux_cmd_conflict_kind ux_scope_relation(ux_scope_t a, ux_scope_t b);


// -----------------------------------------------------------------------------
// command registry
// -----------------------------------------------------------------------------

struct ux_cmd_spec
{
    const char *name;      // Stable config id ("file.save", "view.light", "area.square")
    const char *label;     // Display label ("Toggle Lighting")
    const char *category;  // Grouping ("File", "View", "Lighting", "Showcase", "Help")
    const char *hint;      // Passive input hint for ux_cmd_hint ("Left Drag", "Shift+Wheel")
    enum icon_id icon;

    ux_scope_t scope;      // 0 -> ux_scope_global
    enum ux_cmd_kind kind;
    enum ux_cmd_flags flags;
    struct ui_shortcut shortcut; // Default keyboard binding (nil if none/hint)
};

struct ux_cmd_info
{
    ux_cmd_t id;
    const char *name;
    const char *label;
    const char *category;
    const char *hint;
    enum icon_id icon;

    ux_scope_t scope;
    enum ux_cmd_kind kind;
    enum ux_cmd_flags flags;
    struct ui_shortcut default_sc;
    struct ui_shortcut shortcut;
    bool custom; // shortcut differs from default_sc
};

ux_cmd_t ux_cmd_add(struct ux_cmd_spec); // For dynamic modes & unit tests
#define ux_cmd(...) ux_cmd_add((struct ux_cmd_spec) { __VA_ARGS__ })

ux_cmd_t ux_cmd_find(struct str name);
const struct ux_cmd_info *ux_cmd_info(ux_cmd_t);
size_t ux_cmd_count(void);
ux_cmd_t ux_cmd_at(size_t ix);
struct ui_shortcut ux_cmd_shortcut(ux_cmd_t);


// -----------------------------------------------------------------------------
// lifecycle, dispatch & polling
// -----------------------------------------------------------------------------

void ux_cmd_init(void);
void ux_cmd_close(void);
void ux_cmd_reset_scopes(void);
uint32_t ux_cmd_gen(void);

bool ux_cmd_dispatch(void);             // Pre-resolves winning command for this frame
ux_cmd_t ux_cmd_triggered(void);        // Peek current frame's triggered command (ux_cmd_nil if none)
bool ux_cmd_poll(ux_cmd_t);             // Returns true & consumes if cmd triggered this frame
ux_cmd_t ux_cmd_poll_scope(ux_scope_t); // Returns & consumes triggered cmd if in scope


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

struct ux_cmd_conflict
{
    ux_cmd_t a, b;
    enum ux_cmd_conflict_kind kind;
};
typedef arr(struct ux_cmd_conflict) ux_cmd_conflict_arr;

bool ux_cmd_bind(ux_cmd_t, struct ui_shortcut sc); // Fails on ux_cmd_flag_fixed or ux_cmd_hint
bool ux_cmd_unbind(ux_cmd_t);
void ux_cmd_reset_binding(ux_cmd_t);
void ux_cmd_reset_all_bindings(void);

enum ux_cmd_conflict_kind ux_cmd_check_conflict(
        ux_cmd_t, struct ui_shortcut sc, ux_cmd_t *other_out);
size_t ux_cmd_list_conflicts(ux_cmd_conflict_arr *out, bool include_shadows);


// -----------------------------------------------------------------------------
// widget & menu sync
// -----------------------------------------------------------------------------

void ux_menu_cmd(ux_cmd_t);
void ux_menu_cmd_opts(ux_cmd_t, struct ui_menu_item_opts overrides);
#define ux_menu_item(id, ...) \
    ux_menu_cmd_opts((id), (struct ui_menu_item_opts) { __VA_ARGS__ })
ux_cmd_t ux_menu_poll(const void *owner, ux_scope_t scope);


// -----------------------------------------------------------------------------
// config persistence (~/.locus/config)
// -----------------------------------------------------------------------------

// Resolves ~/.locus/config into out; returns false if HOME is unset/empty.
[[nodiscard]] bool ux_cmd_config_path(struct strbuf *out);

// Loads (keybindings ...) overrides from path (nullptr -> ~/.locus/config).
// Missing file returns true silently; malformed entries log <wrn> and are
// skipped; returns false on I/O or S-expression syntax/type errors.
[[nodiscard]] bool ux_cmd_config_load(const char *path);
[[nodiscard]] bool ux_cmd_config_load_mem(const char *name, const char *src, size_t len);

// Atomically saves delta-only (keybindings ...) overrides plus retained pending
// unknowns to path (nullptr -> ~/.locus/config), preserving unrelated forms and
// comments verbatim.
[[nodiscard]] bool ux_cmd_config_save(const char *path);
[[nodiscard]] bool ux_cmd_config_save_mem(struct strbuf *out);


// -----------------------------------------------------------------------------
// shortcut reference modal (?)
// -----------------------------------------------------------------------------

void ux_shortcuts_open(void);
void ux_shortcuts_close_modal(void);
bool ux_shortcuts_is_open(void);
