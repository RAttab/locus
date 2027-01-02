/* session.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

void session_init(struct session_opts);
void session_close(void);
bool session_initialized(void);
void session_tick(void);
void session_emit(uint32_t topics);
const struct session_light_edit *session_light_edits(size_t *out_len);
enum session_light_domain session_light_domains(void);
void session_clear_dirty(void);


// -----------------------------------------------------------------------------
// tools
// -----------------------------------------------------------------------------

const struct session_tool_info *session_tool_info(enum session_tool);
enum session_tool session_tool(void);
void session_set_tool(enum session_tool);
bool session_tool_is_asset_backed(enum session_tool);


// -----------------------------------------------------------------------------
// document & config
// -----------------------------------------------------------------------------

struct map *session_map(void);
struct hist_tree *session_hist(void);
bool session_dirty(void);
void session_reset_map(struct map *owned);
struct str session_map_export_preset(void);
void session_set_map_export_preset(struct str name);
bool session_map_export_opts(struct io_print_opts *out, struct str *opt_out_preset);
void session_set_map_export_opts(
        const struct io_print_opts *, struct str preset);
void session_set_cfg_path(struct str path);

struct session_missing_asset
{
    struct strbuf uri;
    uint32_t count;
    map_id_arr entities; // unique entity IDs on active level referencing this missing URI
};
typedef arr(struct session_missing_asset) session_missing_asset_arr;
void session_missing_asset_arr_free(session_missing_asset_arr *);

struct io_asset_resolver session_asset_resolver(void);
struct str session_file_path(void);
bool session_is_portable(void);
const io_embed_asset_arr *session_embeds(void);
void session_set_file_path(struct str path);
void session_set_portable(bool portable);
[[nodiscard]] bool session_load_locus_mem(
        struct str name, struct str src, struct io_report *opt_out_rep);
[[nodiscard]] bool session_load_locus(struct str path, struct io_report *opt_out_rep);
[[nodiscard]] bool session_save_locus_mem(
        bool portable, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out, struct io_report *opt_out_rep);
[[nodiscard]] bool session_save_locus(
        struct str path, bool portable, const uint8_t *thumb_webp, size_t thumb_len,
        struct io_report *opt_out_rep);
[[nodiscard]] bool session_import_dd(struct str path, struct io_report *opt_rep);
[[nodiscard]] bool session_export_dd(struct str path, struct io_report *opt_rep);
void session_collect_missing_assets(session_missing_asset_arr *out);

enum map_unit_system session_unit_system(void);
const struct map_preset_cfg *session_presets(void);
const struct map_light_preset_cfg *session_light_presets(void);
const struct io_export_preset_cfg *session_export_presets(void);
const struct map_palette_cfg *session_palettes(void);
const struct map_prefs_cfg *session_prefs(void);
struct rgba session_highlight_tint(void);
uint32_t session_gpu_cache_mb(void);
uint32_t session_autosave_sec(void);
enum map_light_quality session_light_quality(void);
enum map_draft_mode session_draft_mode(void);
bool session_backup_on_save(void);
bool session_nonprint_outline(void);
bool session_upsert_preset(const struct map_preset_def *);
bool session_upsert_light_preset(const struct map_light_preset_def *);
bool session_upsert_export_preset(const struct io_export_preset_def *);
bool session_upsert_palette(const struct map_palette *);

struct session_prefs_update
{
    const struct map_preset_cfg *presets;
    const map_layer_def_arr *default_layers;
    const struct map_prefs_cfg *prefs;
    const struct map_light_preset_cfg *light_presets;
    const struct io_export_preset_cfg *export_presets;
    const struct map_palette_cfg *palettes;
};
bool session_apply_prefs(struct session_prefs_update);
const map_layer_def_arr *session_default_layers(void);


// -----------------------------------------------------------------------------
// viewport toggles, camera & cursor
// -----------------------------------------------------------------------------

// 1.0 zoom (100%) == 64 DIP/cell; default 0.75 == 48 DIP/cell; clamped [4..512] DIP/cell.
constexpr double session_base_px_per_cell    = 64.0;
constexpr double session_default_px_per_cell = 48.0;
constexpr double session_min_px_per_cell     = 4.0;
constexpr double session_max_px_per_cell     = 512.0;
constexpr double session_default_zoom = session_default_px_per_cell / session_base_px_per_cell;
constexpr double session_min_zoom     = session_min_px_per_cell / session_base_px_per_cell;
constexpr double session_max_zoom     = session_max_px_per_cell / session_base_px_per_cell;

bool session_snap(void);
bool session_grid(void);
bool session_lighting(void);
bool session_ruler(void);
bool session_coords_on_cursor(void);
bool session_highlight_active(void);
void session_set_snap(bool);
void session_set_grid(bool);
void session_set_lighting(bool);
void session_set_ruler(bool);
void session_set_coords_on_cursor(bool);
void session_set_highlight_active(bool);

struct pt session_cam_center(void);
void session_set_cam_center(struct pt);
double session_zoom(void);
void session_set_zoom(double zoom);
void session_zoom_step(double factor, struct pos pivot_px);
void session_zoom_fit(void);
void session_center_on(struct pt world);

struct rect session_canvas_rect(void);
void session_set_canvas_rect(struct rect);
struct pt session_screen_to_world(struct pos);
struct pt session_world_to_screen_pt(struct pt world);
struct pos session_world_to_screen(struct pt world);

void session_set_cursor(struct pt world, bool in_canvas);
struct pt session_cursor_world(bool *in_canvas_out);
struct map_cell session_cursor_cell(bool *in_canvas_out);


// -----------------------------------------------------------------------------
// selection & assets live-audition pick
// -----------------------------------------------------------------------------

size_t session_select_count(void);
const map_id *session_select_ids(void);
bool session_is_selected(map_id);
enum map_kind session_select_common_kind(void); // map_kind_nil if 0 or mixed
void session_select_clear(void);
void session_select_set(const map_id *ids, size_t len);
void session_select_add(map_id id);
void session_select_toggle(map_id id);

struct assets_db *session_assets_db(void);
void session_set_assets_db(struct assets_db *owned);
struct str session_assets_ctx_name(enum session_assets_ctx);
void session_set_assets_ctx(enum session_assets_ctx, enum asset_kind);
enum session_assets_ctx session_assets_ctx(void);
enum asset_kind session_assets_default_kind(void);
uint32_t session_asset_kind_mask(enum asset_kind slot_kind);
uint32_t session_assets_allowed_kinds(void);
asset_id session_selected_asset(void);
void session_set_selected_asset(asset_id);

enum session_pick_kind session_pick_kind(void);
uint64_t session_pick_gen(void);
bool session_pick_begin_level_bg(map_id level_id);
bool session_pick_begin_entities(const map_id *ids, size_t len, enum asset_kind kind);
bool session_pick_begin_area_op(map_id op_id, enum asset_kind kind);
bool session_pick_begin_scatter_palette(map_id op_id);
bool session_pick_begin_stamp_set(void);
bool session_pick_preview_asset(asset_id);
bool session_pick_toggle_asset(asset_id);
bool session_pick_has_asset(asset_id);
const struct map_scatter_entry *session_pick_palette(size_t *out_len);
void session_pick_set_level_bg_props(double scale, struct rgba tint);
bool session_pick_apply(void);
void session_pick_cancel(void);
map_id session_picking_level_bg(void);
bool session_picking_entity(map_id entity_id);
bool session_picking_area_op(map_id op_id);
bool session_picking_portal_host(map_id host_id);
const map_id *session_pick_entity_ids(size_t *out_len);
map_id session_pick_area_op_id(void);
bool session_pick_preview(struct session_pick_preview *out);
bool session_pick_level_bg_preview(map_id level_id, struct session_pick_preview *out);
bool session_pick_entity_asset(map_id entity_id, struct map_asset_ref *out);
bool session_pick_area_op_asset(
        map_id op_id, struct map_asset_ref *out_asset, struct map_asset_ref *opt_out_linked);
bool session_pick_active(void);
struct str session_pick_target_label(void);
bool session_pick_can_apply(void);
bool session_resolve_wall_end(asset_id wall_aid, struct map_asset_ref *out);
bool session_resolve_floor_border(asset_id floor_aid, struct map_asset_ref *out);

bool session_stamp_set_toggle(asset_id);
void session_stamp_set_clear(void);
bool session_stamp_set_has(asset_id);
const asset_id *session_stamp_set_ids(size_t *out_len);
void session_stamp_set_set(const asset_id *ids, size_t len);


// -----------------------------------------------------------------------------
// history & map/scene mutators
// -----------------------------------------------------------------------------

void session_undo(void);
void session_redo(void);
void session_jump_hist(hist_id target);
void session_add_bookmark(struct str name);
void session_add_bookmark_at(hist_id target, struct str name);
void session_del_bookmark(struct str name);
void session_coalesce_break(void);

bool session_set_map_name(struct str name);
bool session_set_map_palette(const struct map_palette *, struct str label);
bool session_set_grid_props(const struct map_grid *, uint64_t coalesce_key);
bool session_resize_map(int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom);

map_id session_add_level(struct str name, size_t at_ix);
bool session_del_level(map_id);
bool session_move_level(map_id, size_t to_ix);
bool session_rename_level(map_id, struct str name);
bool session_set_level_bg(
        map_id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key);

map_id session_add_layer(map_id level_id, const struct map_layer_def *, size_t at_ix);
bool session_del_layer(map_id layer_id);
bool session_move_layer(map_id layer_id, size_t to_ix);
bool session_rename_layer(map_id layer_id, struct str name);
bool session_set_layer_slot(map_id layer_id, uint8_t slot);
bool session_set_layer_height(map_id layer_id, double shadow_h, uint64_t coalesce_key);
bool session_set_layer_visible(map_id layer_id, bool visible);
bool session_set_layer_locked(map_id layer_id, bool locked);
bool session_set_layer_printable(map_id layer_id, bool printable);

bool session_set_active_level(map_id level_id);
bool session_set_active_layer(map_id layer_id);


// -----------------------------------------------------------------------------
// entity mutators
// -----------------------------------------------------------------------------

[[nodiscard]] map_id session_add_path(map_id layer_id, const struct map_path *);
[[nodiscard]] map_id session_add_wall(map_id layer_id, const struct map_wall *);
[[nodiscard]] map_id session_add_portal(map_id layer_id, const struct map_portal *);
[[nodiscard]] map_id session_add_object(map_id layer_id, const struct map_object *);
[[nodiscard]] map_id session_add_text(map_id layer_id, const struct map_text *);
[[nodiscard]] map_id session_add_light(map_id level_id, const struct map_light *);

[[nodiscard]] bool session_set_entity_curve(
        map_id id, const struct map_curve *, struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_walls_curve_flags(
        const map_id *ids, size_t len,
        bool set_closed, bool closed,
        bool set_catmull, bool catmull,
        struct str label);
[[nodiscard]] bool session_curve_insert_vert(
        map_id id, uint32_t seg_ix, double seg_t, size_t *out_vert_ix);
[[nodiscard]] bool session_curve_del_vert(map_id id, size_t vert_ix);

[[nodiscard]] bool session_set_paths_props(
        const map_id *ids, size_t len, const struct map_path *vals,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_walls_props(
        const map_id *ids, size_t len, const struct map_wall *vals,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_portals_props(
        const map_id *ids, size_t len, const struct map_portal *vals,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_objects_props(
        const map_id *ids, size_t len, const struct map_object *vals,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_texts_props(
        const map_id *ids, size_t len, const struct map_text *vals,
        struct str label, uint64_t coalesce_key);
void session_sync_text_dim(map_id id, double w, double h);
[[nodiscard]] bool session_set_level_lighting(
        map_id level_id, const struct map_light_env *env,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_lights_props(
        const map_id *ids, size_t len, const struct map_light *vals,
        struct str label, uint64_t coalesce_key);

[[nodiscard]] bool session_move_entities(
        const map_id *ids, size_t len, double dx, double dy, uint64_t coalesce_key);
[[nodiscard]] bool session_transform_entities(
        const map_id *ids, size_t len, struct pt pivot,
        double d_angle, double scale_factor,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_reorder_entities(
        const map_id *ids, size_t len, enum map_zorder_op);
[[nodiscard]] bool session_set_entities_layer(
        const map_id *ids, size_t len, map_id layer_id);
bool session_entity_is_movable_layer_item(const struct map *, map_id);
[[nodiscard]] bool session_move_entities_to_layer_pos(
        const map_id *ids, size_t len, map_id target_layer_id, size_t insert_ix);
[[nodiscard]] bool session_del_entities(const map_id *ids, size_t len);


// -----------------------------------------------------------------------------
// groups, prefabs & clipboard
// -----------------------------------------------------------------------------

[[nodiscard]] map_id session_group_selection(struct str name, map_id parent_group_id);
[[nodiscard]] bool session_ungroup_selection(void);
[[nodiscard]] bool session_rename_group(map_id group_id, struct str name);
[[nodiscard]] map_id session_stamp_prefab(
        const struct map_bundle *, struct map_bundle_stamp_opts);

[[nodiscard]] bool session_clipboard_copy(const map_id *ids, size_t len);
[[nodiscard]] bool session_clipboard_cut(const map_id *ids, size_t len);
[[nodiscard]] bool session_clipboard_paste(bool has_world_pos, struct pt world_pos);
[[nodiscard]] bool session_clipboard_duplicate(const map_id *ids, size_t len);
[[nodiscard]] bool session_clipboard_has_data(void);


// -----------------------------------------------------------------------------
// brush mutators & live stroke
// -----------------------------------------------------------------------------

enum session_brush_prop_mask : uint32_t
{
    session_brush_prop_name  = 1U << 0,
    session_brush_prop_asset = 1U << 1,
    session_brush_prop_scale = 1U << 2,
    session_brush_prop_angle = 1U << 3,
    session_brush_prop_tint  = 1U << 4,
};

struct session_brush_props
{
    struct str name;
    struct map_asset_ref asset;
    double scale;
    double angle;
    struct rgba tint;
};

[[nodiscard]] map_id session_add_brush(map_id layer_id, const struct map_brush *src);
[[nodiscard]] bool session_set_brushes_props(
        const map_id *ids, size_t len, enum session_brush_prop_mask mask,
        const struct session_brush_props *props,
        uint64_t coalesce_key, struct str label);

[[nodiscard]] map_id session_brush_stroke_begin(
        map_id layer_id, map_id opt_brush_id,
        const struct map_brush *opt_create_src, bool all_layer_masks);
[[nodiscard]] bool session_brush_stroke_dab(
        struct pt world, const struct map_brush_dab *dab);
[[nodiscard]] bool session_brush_stroke_seg(
        struct pt from, struct pt to, const struct map_brush_dab *dab, double *acc_dist);
[[nodiscard]] hist_id session_brush_stroke_commit(struct str label);
void session_brush_stroke_cancel(void);
[[nodiscard]] bool session_brush_stroke_active(void);


// -----------------------------------------------------------------------------
// area mutators
// -----------------------------------------------------------------------------

[[nodiscard]] map_id session_add_area(map_id level_id, const struct map_area *src);
[[nodiscard]] bool session_set_area_props(map_id area_id, struct str name, bool roofed);
[[nodiscard]] bool session_set_area_ring_curve(
        map_id area_id, uint32_t ring_id, const struct map_curve *curve,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_area_ring_insert_vert(
        map_id area_id, uint32_t ring_id, uint32_t seg_ix, double seg_t, size_t *out_vert_ix);
[[nodiscard]] bool session_area_ring_del_vert(
        map_id area_id, uint32_t ring_id, size_t vert_ix);
[[nodiscard]] enum map_area_bool_status session_area_apply_bool(
        map_id area_id, const struct map_curve *operand, enum map_area_bool_op op);
[[nodiscard]] enum map_area_bool_status session_area_apply_bool_curves(
        map_id area_id, const struct map_curve *operands, size_t operand_len,
        enum map_area_bool_op op);

[[nodiscard]] map_id session_add_area_op(
        map_id area_id, map_id layer_id, const struct map_area_op *src);
[[nodiscard]] bool session_del_area_op(map_id op_id);
[[nodiscard]] bool session_move_area_op(map_id op_id, size_t to_ix);
[[nodiscard]] bool session_set_area_op_props(
        map_id op_id, const struct map_area_op *val,
        struct str label, uint64_t coalesce_key);
[[nodiscard]] bool session_set_area_op_target(
        map_id op_id, enum map_area_target_mode mode,
        const uint32_t *ring_ids, size_t len, struct str label);
[[nodiscard]] bool session_detach_area_op(map_id op_id, map_id_arr *opt_out_ids);
