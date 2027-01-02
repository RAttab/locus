/* ui_cmd.h
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// command registry
// -----------------------------------------------------------------------------

constexpr size_t ui_cmd_str_max = ui_scope_str_max;

struct ui_cmd_spec
{
    struct str name;       // Stable config id ("file.save", "view.assets", "area.square")
    struct str label;      // Display label ("Toggle Lighting")
    struct str category;   // Grouping ("File", "View", "Lighting", "Showcase", "Help")
    struct str hint;       // Passive input hint for ui_cmd_hint ("Left Drag", "Shift+Wheel")
    enum icon_id icon;

    ui_scope_t scope;      // 0 -> ui_scope_global
    enum ui_cmd_kind kind;
    enum ui_cmd_flags flags;
    struct ui_shortcut shortcut; // Default keyboard binding (nil if none/hint)
};

struct ui_cmd_info
{
    ui_cmd_t id;
    struct strbuf name;
    struct strbuf label;
    struct strbuf category;
    struct strbuf hint;
    enum icon_id icon;

    ui_scope_t scope;
    enum ui_cmd_kind kind;
    enum ui_cmd_flags flags;
    struct ui_shortcut default_sc;
    struct ui_shortcut shortcut;
    bool custom; // shortcut differs from default_sc
};

ui_cmd_t ui_cmd_add(struct ui_cmd_spec); // For dynamic modes & unit tests
#define ui_cmd(...) ui_cmd_add((struct ui_cmd_spec) { __VA_ARGS__ })

ui_cmd_t ui_cmd_find(struct str name);
const struct ui_cmd_info *ui_cmd_info(ui_cmd_t);
size_t ui_cmd_count(void);
ui_cmd_t ui_cmd_at(size_t ix);
struct ui_shortcut ui_cmd_shortcut(ui_cmd_t);
bool ui_cmd_is_mutable(const struct ui_cmd_info *);


// -----------------------------------------------------------------------------
// lifecycle, dispatch & polling
// -----------------------------------------------------------------------------

void ui_cmd_init(void);
void ui_cmd_close(void);
void ui_cmd_reset_scopes(void);
uint32_t ui_cmd_gen(void);
uint32_t ui_cmd_epoch(void);

bool ui_cmd_dispatch(void);             // Pre-resolves winning command for this frame
ui_cmd_t ui_cmd_triggered(void);        // Peek current frame's triggered command (ui_cmd_nil if none)
bool ui_cmd_poll(ui_cmd_t);             // Returns true & consumes if cmd triggered this frame
ui_cmd_t ui_cmd_poll_scope(ui_scope_t); // Returns & consumes triggered cmd if in scope

// Returns up to `cap` active ui_cmd_hint IDs ordered top-down across active
// non-panel scopes (modes -> canvas -> global).
size_t ui_cmd_active_hints(ui_cmd_t *out, size_t cap);


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

struct ui_cmd_conflict
{
    ui_cmd_t a, b;
    enum ui_cmd_conflict_kind kind;
};
typedef arr(struct ui_cmd_conflict) ui_cmd_conflict_arr;

bool ui_cmd_bind(ui_cmd_t, struct ui_shortcut sc); // Fails on ui_cmd_flag_fixed or ui_cmd_hint
bool ui_cmd_unbind(ui_cmd_t);
void ui_cmd_reset_binding(ui_cmd_t);
void ui_cmd_reset_all_bindings(void);

enum ui_cmd_conflict_kind ui_cmd_check_conflict(
        ui_cmd_t, struct ui_shortcut sc, ui_cmd_t *other_out);
size_t ui_cmd_list_conflicts(ui_cmd_conflict_arr *out, bool include_shadows);
