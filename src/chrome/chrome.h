/* chrome.h
   Rémi Attab (remi.attab@gmail.com), 14 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// slot
// -----------------------------------------------------------------------------

enum chrome_slot : uint8_t
{
    chrome_slot_nil = 0U,

    chrome_slot_back      = 1U << 0,
    chrome_slot_right     = 1U << 1,
    chrome_slot_left      = 1U << 3,

    chrome_slot_len = 4U,
};

const char *chrome_slot_str(enum chrome_slot);
enum chrome_slot chrome_slot_parse(struct str);


// -----------------------------------------------------------------------------
// view
// -----------------------------------------------------------------------------

enum chrome_view : uint8_t
{
    chrome_view_nil = 0,

    chrome_view_rail,
    chrome_view_status,
    chrome_view_editor,
    chrome_view_tool,
    chrome_view_map,
    chrome_view_scene,
    chrome_view_history,
    chrome_view_showcase,
    chrome_view_assets,
    chrome_view_light,
    chrome_view_shortcuts,
    chrome_view_new_map,
    chrome_view_prefs,
    chrome_view_export,
    chrome_view_perf_hud,

    chrome_view_len,
};

enum chrome_topic : uint32_t
{
    chrome_topic_slots = 1U << 24,
    chrome_topic_cmds  = 1U << 25,
};
static_assert(sizeof(enum chrome_topic) == 4);

enum chrome_prefs_tab : uint64_t
{
    chrome_prefs_tab_general       = 1,
    chrome_prefs_tab_presets       = 2,
    chrome_prefs_tab_layers        = 3,
    chrome_prefs_tab_light_presets = 4,
    chrome_prefs_tab_export        = 5,
    chrome_prefs_tab_palettes      = 6,
};

const char *chrome_view_str(enum chrome_view);
enum chrome_view chrome_view_parse(struct str);


typedef void (*chrome_state_fn) (void *);
typedef void (*chrome_show_arg_fn) (void *, uint64_t arg);
typedef void (*chrome_sync_fn) (void *, uint32_t dirty);
typedef void (*chrome_event_fn) (void *);
typedef void (*chrome_render_fn) (void *, struct rect area);
typedef struct rect (*chrome_elem_fn) (void *, struct str elem);
typedef void (*chrome_elem_list_fn) (void *, ui_id_arr *out);
typedef void (*chrome_debug_fn) (void *, struct strbuf *out);
typedef bool (*chrome_draft_settle_fn) (void *);

struct chrome_view_state
{
    void *state;
    enum chrome_view view;
    enum chrome_slot slots;
    ui_scope_t scope;
    uint32_t topics, dirty;
    bool no_auto_show;
    bool default_back;
    bool visible;
    struct ui_panel *panel;
    struct ui_modal *modal;

    struct // style: flat
    {
        chrome_state_fn free, show, hide;
        chrome_show_arg_fn show_arg;
        chrome_sync_fn sync;
        chrome_event_fn event;
        chrome_render_fn layout, render;
        chrome_elem_fn elem;
        chrome_elem_list_fn elem_list;
        chrome_debug_fn debug_dump;
    } fn;
};


// -----------------------------------------------------------------------------
// chrome
// -----------------------------------------------------------------------------

void chrome_init(struct chrome_opts);
void chrome_close(void);
void chrome_register(const struct chrome_view_state *);
void chrome_set_level_renderer(io_level_render_fn fn, void *ctx);
io_level_render_fn chrome_level_renderer(void **out_ctx);
void chrome_set_draft_settler(chrome_draft_settle_fn fn, void *ctx);
bool chrome_close_req(void *ctx);
bool chrome_is_user_cfg(void);

void *chrome_state(enum chrome_view);
enum chrome_view chrome_slot(enum chrome_slot);
bool chrome_view_exists(enum chrome_view);
bool chrome_visible(enum chrome_view);
struct ui_panel *chrome_cursor_panel(void);
bool chrome_point_occluded(struct pos p);
struct ui_panel *chrome_drawer_alloc(
        const char *title, enum ui_panel_edge resize_edge,
        unit def_w, unit min_w, unit max_w);

void chrome_event(void);
void chrome_render(void);

void chrome_reset(void);
void chrome_show(enum chrome_view);
void chrome_show_arg(enum chrome_view, uint64_t arg);
void chrome_show_slot(enum chrome_view, enum chrome_slot);
void chrome_hide(enum chrome_view);
void chrome_toggle(enum chrome_view);
void chrome_sync_view(enum chrome_view);

struct rect chrome_elem_rect(enum chrome_view, struct str elem);
bool chrome_elem_pos(enum chrome_view, struct str elem, struct pos *out);
void chrome_elem_list(enum chrome_view, ui_id_arr *out);


// -----------------------------------------------------------------------------
// script
// -----------------------------------------------------------------------------

[[nodiscard]] bool chrome_script_run_mem_opts(
        const char *name, const char *src, size_t len, struct chrome_script_opts opts);
[[nodiscard]] bool chrome_script_run_file_opts(
        const char *path, struct chrome_script_opts opts);
[[nodiscard]] bool chrome_script_run_mem(
        const char *name, const char *src, size_t len, uint32_t default_dpi);
[[nodiscard]] bool chrome_script_run_file(const char *path, uint32_t default_dpi);
void chrome_drain_assets(void);


// -----------------------------------------------------------------------------
// log
// -----------------------------------------------------------------------------

void chrome_log_msg(enum status_type, const char *msg, size_t len);
void chrome_logv(enum status_type, const char *fmt, va_list);
[[gnu::format(printf, 2, 3)]]
void chrome_log(enum status_type, const char *fmt, ...);


// -----------------------------------------------------------------------------
// views
// -----------------------------------------------------------------------------

void chrome_rail_init(struct chrome_view_state *);
void chrome_status_init(struct chrome_view_state *);
void chrome_shortcuts_init(struct chrome_view_state *);
void chrome_perf_hud_dump(struct strbuf *out);
