/* workspace.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types & tool metadata
// -----------------------------------------------------------------------------

enum chrome_assets_pin : uint8_t
{
    chrome_assets_pin_auto = 0,
    chrome_assets_pin_open,
    chrome_assets_pin_closed,
};
static_assert(sizeof(enum chrome_assets_pin) == 1);

struct chrome_tool_ui_info
{
    enum icon_id icon;
    ui_cmd_t cmd;
    ui_scope_t scope;
    const char *rail_id;
    const char *title;
};

const struct chrome_tool_ui_info *chrome_tool_ui_info(enum session_tool);


// -----------------------------------------------------------------------------
// workspace orchestration
// -----------------------------------------------------------------------------

constexpr size_t chrome_recent_max = 8;
constexpr size_t chrome_session_max_sections = 128;

struct chrome_section_cfg
{
    struct strbuf id;
    bool open;
};
typedef arr(struct chrome_section_cfg) chrome_section_cfg_arr;

struct chrome_session_cfg
{
    struct strbuf last_map;
    struct { double x, y, zoom; bool valid; } cam;
    uint64_t active_level_seq, active_layer_seq;
    enum session_tool tool;
    enum chrome_view left_view, right_view;
    unit left_w, right_w;
    struct { bool snap, grid, lighting, ruler, coords, hi; bool has_toggles; } toggles;
    chrome_section_cfg_arr sections;
    strbuf_arr recent;
};

void chrome_workspace_init(void);
void chrome_workspace_reset(void);
void chrome_workspace_close(void);
void chrome_workspace_poll_background(void);
void chrome_workspace_check_vram_notice(void);
void chrome_workspace_event(void);
void chrome_workspace_startup(struct str cli_map_path);
void chrome_workspace_shutdown(void);

// session_cfg
void chrome_session_cfg_free(struct chrome_session_cfg *);
void chrome_session_cfg_push_recent(struct chrome_session_cfg *, struct str path);
[[nodiscard]] bool chrome_session_cfg_load_mem(
        struct chrome_session_cfg *, struct str name, struct str src);
[[nodiscard]] bool chrome_session_cfg_load(
        struct chrome_session_cfg *, struct str path);
[[nodiscard]] bool chrome_session_cfg_save_mem(
        const struct chrome_session_cfg *, struct strbuf *out);
[[nodiscard]] bool chrome_session_cfg_save(
        const struct chrome_session_cfg *, struct str path);
void chrome_session_cfg_capture(struct chrome_session_cfg *out);
void chrome_session_cfg_apply(const struct chrome_session_cfg *, bool load_map);

// autosave
void chrome_autosave_set_dir(struct str dir);
void chrome_autosave_tick(void);
void chrome_autosave_tick_at(sys_ts now);
void chrome_autosave_clear(void);
[[nodiscard]] bool chrome_autosave_has_recovery(void);
[[nodiscard]] bool chrome_autosave_recover(void);
void chrome_autosave_discard(void);
[[nodiscard]] bool chrome_autosave_write_now(void);
void chrome_autosave_prompt_recovery(void);

// file_ops & recent files
const strbuf_arr *chrome_recent_files(void);
void chrome_recent_push(struct str path);
void chrome_recent_clear(void);
void chrome_file_set_default_dir(struct str dir);
void chrome_file_dialog_dir(struct strbuf *out);
void chrome_file_sanitize_name(struct str name, struct strbuf *out);
[[nodiscard]] bool chrome_render_map_thumb(uint32_t max_px, u8_arr *out_webp);
[[nodiscard]] bool chrome_file_preview_load(
        void *ctx, struct str path, struct ui_file_preview *out);
[[nodiscard]] bool chrome_file_open_path(struct str path);
[[nodiscard]] bool chrome_file_save_interactive(bool force_save_as);
void chrome_file_request_new(void);
void chrome_file_request_open(void);
void chrome_file_request_open_recent(struct str path);
void chrome_file_request_quit(void);
bool chrome_file_can_close_now(void);
struct rect chrome_file_modal_rect(void);
bool chrome_file_menu_is_open(void);
struct rect chrome_file_elem(struct str elem);

void chrome_workspace_set_tool(enum session_tool, bool from_rail_click);
void chrome_workspace_set_curve_edit(bool active);
bool chrome_workspace_group_edit(void);
void chrome_workspace_set_group_edit(bool active);
bool chrome_workspace_text_edit(void);
void chrome_workspace_set_text_edit(bool active);
bool chrome_workspace_area_pick(void);
void chrome_workspace_set_area_pick(bool active);
bool chrome_workspace_area_bool(void);
void chrome_workspace_set_area_bool(bool active);
bool chrome_workspace_area_inspect(void);
void chrome_workspace_set_area_inspect(bool active);
bool chrome_workspace_area_brush(void);
void chrome_workspace_set_area_brush(bool active);
void chrome_workspace_clear_area_modes(void);
void chrome_workspace_toggle_left(enum chrome_view drawer_view);
void chrome_workspace_toggle_assets(void);
enum chrome_assets_pin chrome_workspace_assets_pin(void);

void chrome_workspace_begin_level_bg_pick(map_id level_id);
void chrome_workspace_begin_entity_pick(const map_id *ids, size_t len, enum asset_kind kind);
bool chrome_workspace_begin_area_op_pick(map_id op_id, enum asset_kind kind);
bool chrome_workspace_begin_scatter_palette_pick(map_id op_id);
bool chrome_workspace_begin_stamp_set_pick(void);

void chrome_workspace_on_slot_change(enum chrome_slot, enum chrome_view old_view, enum chrome_view new_view);
void chrome_workspace_on_session_change(uint32_t topics);
