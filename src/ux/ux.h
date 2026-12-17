/* ux.h
   Rémi Attab (remi.attab@gmail.com), 14 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// slot
// -----------------------------------------------------------------------------

enum ux_slot : uint8_t
{
    ux_slot_nil = 0U,

    ux_slot_back      = 1U << 0,
    ux_slot_right     = 1U << 1,
    ux_slot_left      = 1U << 3,

    ux_slot_len = 4U,
};

const char *ux_slot_str(enum ux_slot);
enum ux_slot ux_slot_parse(struct str);


// -----------------------------------------------------------------------------
// view
// -----------------------------------------------------------------------------

enum ux_view : uint8_t
{
    ux_view_nil = 0,

    ux_view_rail,
    ux_view_status,
    ux_view_editor,
    ux_view_tool,
    ux_view_map,
    ux_view_scene,
    ux_view_history,
    ux_view_showcase,
    ux_view_assets,
    ux_view_light,
    ux_view_shortcuts,
    ux_view_new_map,
    ux_view_prefs,

    ux_view_len,
};

enum ux_topic : uint32_t
{
    ux_topic_slots = 1U << 24,
    ux_topic_cmds  = 1U << 25,
};
static_assert(sizeof(enum ux_topic) == 4);

enum ux_prefs_tab : uint64_t
{
    ux_prefs_tab_general = 1,
    ux_prefs_tab_presets = 2,
    ux_prefs_tab_layers  = 3,
};

const char *ux_view_str(enum ux_view);
enum ux_view ux_view_parse(struct str);


typedef void (*ux_state_fn) (void *);
typedef void (*ux_show_arg_fn) (void *, uint64_t arg);
typedef void (*ux_sync_fn) (void *, uint32_t dirty);
typedef void (*ux_event_fn) (void *);
typedef void (*ux_render_fn) (void *, struct rect area);
typedef struct rect (*ux_elem_fn) (void *, struct str elem);
typedef void (*ux_elem_list_fn) (void *, ui_id_arr *out);

struct ux_view_state
{
    void *state;
    enum ux_view view, parent;
    enum ux_slot slots;
    ui_scope_t scope;
    uint32_t topics, dirty;
    bool no_auto_show;
    bool default_back;
    struct ui_panel *panel;
    struct ui_modal *modal;

    struct
    {
        ux_state_fn free, show, hide;
        ux_show_arg_fn show_arg;
        ux_sync_fn sync;
        ux_event_fn event;
        ux_render_fn layout, render;
        ux_elem_fn elem;
        ux_elem_list_fn elem_list;
    } fn;
};


// -----------------------------------------------------------------------------
// ux
// -----------------------------------------------------------------------------

void ux_init(void);
void ux_close(void);
void ux_register(const struct ux_view_state *);
void ux_unregister(enum ux_view);

void *ux_state(enum ux_view);
enum ux_view ux_slot(enum ux_slot);
bool ux_view_exists(enum ux_view);
struct ui_panel *ux_cursor_panel(void);
bool ux_point_occluded(struct pos p);
struct ui_panel *ux_drawer_alloc(
        const char *title, enum ui_panel_edge resize_edge,
        unit def_w, unit min_w, unit max_w);

void ux_event(void);
void ux_render(void);

void ux_reset(void);
void ux_show(enum ux_view);
void ux_show_arg(enum ux_view, uint64_t arg);
void ux_show_slot(enum ux_view, enum ux_slot);
void ux_hide(enum ux_view);
void ux_toggle(enum ux_view);
void ux_sync_view(enum ux_view);

struct rect ux_elem_rect(enum ux_view, struct str elem);
bool ux_elem_pos(enum ux_view, struct str elem, struct pos *out);
void ux_elem_list(enum ux_view, ui_id_arr *out);


// -----------------------------------------------------------------------------
// script
// -----------------------------------------------------------------------------

[[nodiscard]] bool ux_script_run_mem(
        const char *name, const char *src, size_t len, uint32_t default_dpi);
[[nodiscard]] bool ux_script_run_file(const char *path, uint32_t default_dpi);


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void ux_log_msg(enum status_type, const char *msg, size_t len);
void ux_logv(enum status_type, const char *fmt, va_list);
[[gnu::format(printf, 2, 3)]]
void ux_log(enum status_type, const char *fmt, ...);


// -----------------------------------------------------------------------------
// views
// -----------------------------------------------------------------------------

void ux_rail_init(struct ux_view_state *);
void ux_status_init(struct ux_view_state *);
void ux_editor_init(struct ux_view_state *);
void ux_tool_init(struct ux_view_state *);
void ux_map_init(struct ux_view_state *);
void ux_scene_init(struct ux_view_state *);
void ux_history_init(struct ux_view_state *);
void ux_history_focus_bookmark(void);
void ux_showcase_init(struct ux_view_state *);
void ux_assets_init(struct ux_view_state *);
void ux_light_init(struct ux_view_state *);
void ux_shortcuts_init(struct ux_view_state *);
void ux_new_map_init(struct ux_view_state *);
void ux_prefs_init(struct ux_view_state *);
