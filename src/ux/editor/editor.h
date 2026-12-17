/* editor.h
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

enum ux_tool : uint8_t
{
    ux_tool_select = 0, // V
    ux_tool_area,       // A
    ux_tool_brush,      // B
    ux_tool_path,       // P
    ux_tool_wall,       // W
    ux_tool_portal,     // D
    ux_tool_object,     // O
    ux_tool_text,       // T
    ux_tool_light,      // L
    ux_tool_len,
};
static_assert(sizeof(enum ux_tool) == 1);
static_assert((int) ux_tool_len == (int) session_tool_len);

enum ux_assets_pin : uint8_t
{
    ux_assets_pin_auto = 0,
    ux_assets_pin_open,
    ux_assets_pin_closed,
};
static_assert(sizeof(enum ux_assets_pin) == 1);

struct ux_editor;


// -----------------------------------------------------------------------------
// state & generation counters
// -----------------------------------------------------------------------------

struct ux_editor *ux_editor(void);
struct map *ux_editor_map(void);
struct hist_tree *ux_editor_hist(void);
bool ux_editor_dirty(void);

uint32_t ux_editor_map_gen(void);
uint32_t ux_editor_hist_gen(void);
uint32_t ux_editor_view_gen(void);


// -----------------------------------------------------------------------------
// tool & drawer orchestration
// -----------------------------------------------------------------------------

enum ux_tool ux_editor_tool(void);
bool ux_editor_tool_is_asset_backed(enum ux_tool);
bool ux_editor_bare_wheel_zoom(enum ux_tool);
void ux_editor_set_tool(enum ux_tool, bool from_rail_click);
void ux_editor_toggle_left_drawer(enum ux_view drawer_view);
void ux_editor_toggle_assets_drawer(void);
enum ux_assets_pin ux_editor_assets_pin(void);

struct ux_level_bg_preview
{
    bool active;
    bool has_asset;
    asset_id asset_id;
    struct str name;
    struct str uri;
    uint32_t w, h;
    double scale;
    struct rgba tint;
};

void ux_editor_begin_level_bg_pick(map_id level_id);
void ux_editor_apply_level_bg_pick(void);
void ux_editor_cancel_level_bg_pick(void);
map_id ux_editor_picking_level_bg(void);
bool ux_editor_level_bg_preview(map_id level_id, struct ux_level_bg_preview *out);
void ux_editor_set_level_bg_preview_props(double scale, struct rgba tint);


// -----------------------------------------------------------------------------
// status toggles & viewport
// -----------------------------------------------------------------------------

bool ux_editor_snap(void);
bool ux_editor_grid(void);
bool ux_editor_lighting(void);
bool ux_editor_ruler(void);
bool ux_editor_coords_on_cursor(void);
bool ux_editor_highlight_active(void);
void ux_editor_set_snap(bool);
void ux_editor_set_grid(bool);
void ux_editor_set_lighting(bool);
void ux_editor_set_ruler(bool);
void ux_editor_set_coords_on_cursor(bool);
void ux_editor_set_highlight_active(bool);

struct map_cell ux_editor_cursor_cell(bool *in_canvas_out);
struct pt ux_editor_cursor_world(bool *in_canvas_out);
double ux_editor_zoom(void);
void ux_editor_set_zoom(double zoom);
void ux_editor_zoom_step(double factor, struct pos pivot_px);
void ux_editor_zoom_fit(void);
void ux_editor_center_on(struct pt world);


// -----------------------------------------------------------------------------
// history & titlebar
// -----------------------------------------------------------------------------

void ux_editor_undo(void);
void ux_editor_redo(void);
void ux_editor_jump_hist(hist_id target);
void ux_editor_add_bookmark(struct str name);
void ux_editor_add_bookmark_at(hist_id target, struct str name);
void ux_editor_del_bookmark(struct str name);
void ux_editor_coalesce_break(void);


// -----------------------------------------------------------------------------
// history-backed map & scene mutators
// -----------------------------------------------------------------------------

bool ux_editor_set_map_name(struct str name);
bool ux_editor_set_grid_props(const struct map_grid *, uint64_t coalesce_key);
bool ux_editor_resize_map(int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom);

map_id ux_editor_add_level(struct str name, size_t at_ix);
bool ux_editor_del_level(map_id);
bool ux_editor_move_level(map_id, size_t to_ix);
bool ux_editor_rename_level(map_id, struct str name);
bool ux_editor_set_level_bg(
        map_id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key);

map_id ux_editor_add_layer(map_id level_id, const struct map_layer_def *, size_t at_ix);
bool ux_editor_del_layer(map_id layer_id);
bool ux_editor_move_layer(map_id layer_id, size_t to_ix);
bool ux_editor_rename_layer(map_id layer_id, struct str name);
bool ux_editor_set_layer_slot(map_id layer_id, uint8_t slot);
bool ux_editor_set_layer_height(map_id layer_id, double shadow_h, uint64_t coalesce_key);
bool ux_editor_set_active_level(map_id level_id);
bool ux_editor_set_active_layer(map_id layer_id);

bool ux_editor_set_layer_visible(map_id layer_id, bool visible);
bool ux_editor_set_layer_locked(map_id layer_id, bool locked);
bool ux_editor_set_layer_printable(map_id layer_id, bool printable);


// -----------------------------------------------------------------------------
// document reset & modals
// -----------------------------------------------------------------------------

void ux_editor_reset_map(struct map *owned_map);
void ux_editor_open_new_map(void);
void ux_editor_open_prefs(void);
void ux_editor_open_prefs_presets(void);
void ux_editor_open_prefs_layers(void);
void ux_editor_set_cfg_path(struct str path);
enum map_unit_system ux_editor_unit_system(void);
const struct map_preset_cfg *ux_editor_presets(void);
bool ux_editor_upsert_preset(const struct map_preset_def *);
const map_layer_def_arr *ux_editor_default_layers(void);
