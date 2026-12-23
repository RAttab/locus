/* curve.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// snap & curve edit types
// -----------------------------------------------------------------------------

struct editor_snap_pt
{
    struct pt world;
    bool snapped_vert;
    bool snapped_grid;
};

struct editor_wall_snap
{
    map_id wall_id;
    uint32_t ring_id;
    struct map_curve_sample smp;
};

struct editor_curve_limit
{
    enum path_limit_level lvl;
    enum path_limit_flags flags;
};

enum editor_curve_mode : uint8_t
{
    editor_curve_idle = 0,
    editor_curve_draw,
    editor_curve_edit,
};

enum editor_curve_hit_kind : uint8_t
{
    editor_curve_hit_none = 0,
    editor_curve_hit_handle,
    editor_curve_hit_vert,
    editor_curve_hit_fillet,
    editor_curve_hit_mid,
    editor_curve_hit_edge,
};

struct editor_curve_hit
{
    enum editor_curve_hit_kind kind;
    size_t vert_ix;
    struct map_seg_pos seg;
    uint8_t handle_ix; // 1 or 2
    struct pt world;
};

struct editor_curve_edit
{
    enum editor_curve_mode mode;
    map_id entity_id;
    uint32_t ring_id;
    struct map_curve draft;
    struct map_curve_flat flat;
    hist_id last_hist;

    struct
    {
        bool pulling;
        bool pull_moved;
        bool has_c1;
        struct pt c1;
        struct pt cursor_world;
        bool close_hover;
    } draw;

    struct editor_snap_pt snap;
    struct editor_curve_hit hover;
    struct editor_curve_hit active;

    struct
    {
        bool pending;
        bool active;
        struct pos start_px;
        uint64_t coalesce_key;
    } drag;
};


// -----------------------------------------------------------------------------
// snapping, curve_edit & curve_render
// -----------------------------------------------------------------------------

struct editor_snap_pt editor_snap_curve_pt(
        const struct map *m,
        struct pt world,
        map_id skip_entity_id,
        size_t skip_vert_ix,
        double px_per_cell);
bool editor_find_wall_snap(
        const struct map *m,
        struct pt world,
        double rad_world,
        struct editor_wall_snap *out);

void editor_curve_edit_free(struct editor_curve_edit *);
void editor_curve_start_draw(
        struct editor_curve_edit *, struct pt start_world, bool pull);
void editor_curve_set_draft_flags(
        struct editor_curve_edit *, bool closed, bool catmull_rom);
bool editor_curve_bind_entity(struct editor_curve_edit *, map_id id);
bool editor_curve_bind_area_ring(
        struct editor_curve_edit *, map_id area_id, uint32_t ring_id);
const struct map_curve *editor_curve_target_get(const struct editor_curve_edit *);
bool editor_curve_target_unlocked(const struct map *, const struct editor_curve_edit *);
size_t editor_curve_target_min_pts(const struct editor_curve_edit *);
bool editor_curve_target_commit(
        struct editor_curve_edit *, const struct map_curve *,
        struct str label, uint64_t coalesce_key);
bool editor_curve_target_insert(
        struct editor_curve_edit *, uint32_t seg_ix, double seg_t, size_t *out_vert_ix);
bool editor_curve_target_del(struct editor_curve_edit *, size_t vert_ix);
void editor_curve_clear(struct editor_curve_edit *);
void editor_curve_cancel_drag(struct editor_curve_edit *);
bool editor_curve_del_selected_vert(struct editor_curve_edit *);
void editor_curve_event(
        struct editor_curve_edit *, struct rect area,
        bool *out_finished, bool *out_canceled);
void editor_curve_render(
        const struct editor_curve_edit *, render_layer base, struct rect area);
void editor_curve_draw_dashed(
        render_layer layer, struct pt a_w, struct pt b_w,
        struct rgba color, float width, double ppc);

bool editor_curve_tool_canvas_event(
        struct editor_curve_edit *ce,
        struct rect area,
        bool def_closed,
        bool def_catmull,
        struct map_curve *out_curve);
void editor_curve_tool_render_snap(
        const struct editor_curve_edit *ce, render_layer base, struct rect area);
void editor_curve_limit_sync(
        const struct editor_curve_edit *ce,
        bool inspecting,
        struct ui_layout_tree *tree,
        ui_node node,
        struct ui_label *lbl,
        struct editor_curve_limit *cache);
