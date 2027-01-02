/* select_filter.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & shared select_tool state
// -----------------------------------------------------------------------------

constexpr uint64_t select_tab_objects   = 1;
constexpr uint64_t select_tab_inspector = 2;

constexpr uint64_t select_layer_all    = 1;
constexpr uint64_t select_layer_active = 2;

constexpr uint64_t select_tree_areas_group  = (0xFFULL << 56) | 1ULL;
constexpr uint64_t select_tree_groups_group = (0xFFULL << 56) | 2ULL;
constexpr uint64_t select_tree_lights_group = (0xFFULL << 56) | 3ULL;

constexpr size_t select_kind_count = 9;

enum select_kind_bit : uint16_t
{
    select_kind_path   = 1U << 0,
    select_kind_wall   = 1U << 1,
    select_kind_portal = 1U << 2,
    select_kind_area   = 1U << 3,
    select_kind_object = 1U << 4,
    select_kind_group  = 1U << 5,
    select_kind_text   = 1U << 6,
    select_kind_light  = 1U << 7,
    select_kind_brush  = 1U << 8,
    select_kind_all    = (1U << select_kind_count) - 1U,
};

enum select_drag_kind : uint8_t
{
    select_drag_none = 0,
    select_drag_pending_move,
    select_drag_move,
    select_drag_portal,
    select_drag_marquee,
};

enum select_gizmo_drag : uint8_t
{
    select_gizmo_none = 0,
    select_gizmo_scale,
    select_gizmo_rotate,
};

struct select_tool
{
    struct ui_layout_tree layout;

    enum select_kind_bit kind_mask;
    map_id layer_scope;
    struct strbuf search_last;
    const struct map *last_map;
    map_id last_level;
    struct hset *seen_nodes;
    map_id last_tree_anchor;
    struct { size_t items, ops; } shown;
    struct { size_t sel_count; bool is_obj; } last_tab;

    struct
    {
        const struct map *m;
        map_id lvl_id;
        uint64_t tree_gen;
        uint64_t edit_gen;
        uint64_t assets_gen;
        uint64_t tex_gen;
        enum select_kind_bit kind_mask;
        map_id layer_scope;
        struct strbuf search;
        bool had_pending_thumbs;
        bool dirty;
        bool valid;
    } tree_cache;

    map_id_arr group_stack;
    map_id foc_group_name;

    struct
    {
        ui_node objects, inspector;
        struct
        {
            ui_node empty, body, layer, zorder, limit, mixed;
            struct { ui_node root, name, save; } group;
        } insp;
    } nodes;

    struct editor_curve_edit curve;
    struct editor_prefab_modal prefab_modal;

    struct
    {
        enum select_drag_kind kind;
        struct { struct pos px; struct pt world; } start;
        struct pt cur_world, applied;
        bool shift;
        uint64_t ckey;
        hist_id hist;
        map_id hit_id;
        struct { map_id id; double angle; } portal;
    } drag;

    struct
    {
        enum select_gizmo_drag drag_kind;
        uint8_t hover_part;
        uint8_t active_corner;
        struct pt pivot, diag_dir;
        double start_dist;
        double base_angle;
        double prev_mouse_ang, raw_da;
        struct { double da, scale; } applied;
        struct { double lo, hi; } scale_limit;
        uint64_t ckey;
        hist_id hist;
    } gizmo;

    struct
    {
        struct
        {
            struct ui_section sec;
            struct ui_button kinds[select_kind_count], reset;
            struct ui_dropdown layer;
        } filter;

        struct ui_tabs tabs;

        struct ui_input search;
        struct { struct ui_button all, clear; } sel;
        struct ui_label count_lbl;
        struct ui_tree tree;

        struct
        {
            struct ui_label empty, summary, limit;
            struct ui_dropdown layer;
            struct ui_button del;
            struct { struct ui_button back, backward, forward, front; } zorder;
        } insp;

        struct
        {
            struct ui_input name;
            struct ui_label members;
            struct ui_button ungroup, save_prefab;
        } group;

        struct
        {
            struct ui_button paths, walls, portals, areas, objects, groups, texts, lights, brushes;
        } chips;
    } ui;
};

static void select_switch_tab(struct select_tool *, uint64_t tab);
static void select_focus_search(struct select_tool *);
static void select_sync_filters(struct select_tool *);
static bool select_tool_is_dragging(const void *);


// -----------------------------------------------------------------------------
// filter, bounds & entity metadata helpers
// -----------------------------------------------------------------------------

static void select_collect_unlocked_sel(const struct map *m, map_id_arr *out)
{
    if (!m) return;
    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    for (size_t i = 0; i < n; ++i) {
        if (editor_entity_unlocked(m, ids[i])) arr_push(out, ids[i]);
    }
}

static void select_delete_unlocked_sel(const struct map *m)
{
    if (!m || !session_select_count()) return;
    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    select_collect_unlocked_sel(m, &unlocked);
    if (unlocked.len) (void) session_del_entities(unlocked.v, unlocked.len);
}

static bool select_tree_layer_in_scope(
        const struct select_tool *st, const struct map_level *lvl, map_id lid)
{
    if (st->layer_scope == select_layer_active) return lid == lvl->active_layer;
    if (st->layer_scope != select_layer_all) return lid == st->layer_scope;
    return true;
}

static bool select_group_in_layer_scope(
        const struct select_tool *st, const struct map *m,
        const struct map_level *lvl, map_id gid)
{
    if (st->layer_scope == select_layer_all) return true;
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    map_group_collect_leaves(m, gid, &leaves);
    for (size_t i = 0; i < leaves.len; ++i) {
        if (map_id_kind(leaves.v[i]) == map_kind_light) return true;
        if (select_tree_layer_in_scope(st, lvl, map_entity_layer_id(m, leaves.v[i])))
            return true;
    }
    return false;
}

static bool editor_select_passes_filter(
        const struct select_tool *st, const struct map *m, map_id id)
{
    if (!st || !m || !id) return false;
    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl) return false;

    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_area) {
        if ((st->kind_mask & select_kind_area) == 0 ||
            map_entity_level_id(m, id) != lvl->id)
            return false;
        if (st->layer_scope == select_layer_all) return true;
        const struct map_area *area = map_area_get_c(m, id);
        if (!area) return false;
        for (size_t i = 0; i < area->ops.len; ++i) {
            if (select_tree_layer_in_scope(st, lvl, area->ops.v[i].layer_id))
                return true;
        }
        return false;
    }

    if (kind == map_kind_group) {
        if ((st->kind_mask & select_kind_group) == 0 ||
            map_entity_level_id(m, id) != lvl->id)
            return false;
        return select_group_in_layer_scope(st, m, lvl, id);
    }

    if (kind == map_kind_light) {
        return (st->kind_mask & select_kind_light) != 0 &&
               map_entity_level_id(m, id) == lvl->id;
    }

    enum select_kind_bit bit = 0;
    switch (kind)
    {
    case map_kind_path:   { bit = select_kind_path; break; }
    case map_kind_wall:   { bit = select_kind_wall; break; }
    case map_kind_portal: { bit = select_kind_portal; break; }
    case map_kind_object: { bit = select_kind_object; break; }
    case map_kind_text:   { bit = select_kind_text; break; }
    case map_kind_brush:  { bit = select_kind_brush; break; }
    default:              { return false; }
    }
    if ((st->kind_mask & bit) == 0) return false;

    map_id lid = map_entity_layer_id(m, id);
    const struct map_level *ent_lvl = nullptr;
    const struct map_layer *lyr = map_layer_c(m, lid, &ent_lvl);
    if (!lyr || ent_lvl != lvl) return false;
    return select_tree_layer_in_scope(st, lvl, lid);
}

static enum icon_id select_kind_icon(enum map_kind kind)
{
    switch (kind)
    {
    case map_kind_path:   { return icon_curve; }
    case map_kind_wall:   { return icon_wall; }
    case map_kind_portal: { return icon_door; }
    case map_kind_area:   { return icon_polygon; }
    case map_kind_object: { return icon_stamp; }
    case map_kind_group:  { return icon_folder; }
    case map_kind_text:   { return icon_text; }
    case map_kind_light:  { return icon_light; }
    case map_kind_brush:  { return icon_paint; }
    default:              { return icon_select; }
    }
}

static struct str select_asset_or_fallback(
        struct assets_db *db, const struct strbuf *name, const struct map_asset_ref *ref,
        const char *fallback)
{
    if (name && !strbuf_empty(name)) return strbuf_str(name);
    if (ref && !strbuf_empty(&ref->uri)) {
        asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
            return info.name;
    }
    return make_str_cstr(fallback);
}

static void select_format_text_label(const struct map_text *t, struct strbuf *out)
{
    if (!t || strbuf_empty(&t->text)) {
        strbuf_set_cstr(out, "Text");
        return;
    }

    constexpr size_t max_chars = 28;
    struct str src = strbuf_str(&t->text);
    const char *it = src.str;
    const char *end = src.str + src.len;
    size_t n = 0;
    while (it < end) {
        if (n >= max_chars) {
            strbuf_append_cstr(out, "...");
            return;
        }
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\r' || cp == '\n')
            strbuf_push(out, ' ');
        else
            (void) strbuf_push_utf8(out, cp);
        n++;
    }
}

static struct str select_entity_display_name(
        const struct map *m, struct assets_db *db, map_id id)
{
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return select_asset_or_fallback(db, p ? &p->name : nullptr, p ? &p->style.asset : nullptr, "Path");
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return select_asset_or_fallback(db, w ? &w->name : nullptr, w ? &w->style.asset : nullptr, "Wall");
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return select_asset_or_fallback(db, ptl ? &ptl->name : nullptr, ptl ? &ptl->asset : nullptr, "Portal");
    }
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(m, id);
        return select_asset_or_fallback(db, o ? &o->name : nullptr, o ? &o->asset : nullptr, "Object");
    }
    case map_kind_group: {
        const struct map_group *g = map_group_get_c(m, id);
        return (g && !strbuf_empty(&g->name)) ? strbuf_str(&g->name) : str_lit("Group");
    }
    case map_kind_light: {
        const struct map_light *l = map_light_get_c(m, id);
        return select_asset_or_fallback(db, l ? &l->name : nullptr, l ? &l->cookie : nullptr, "Light");
    }
    case map_kind_area: {
        const struct map_area *a = map_area_get_c(m, id);
        return select_asset_or_fallback(db, a ? &a->name : nullptr, nullptr, "Area");
    }
    case map_kind_brush: {
        const struct map_brush *br = map_brush_get_c(m, id);
        return select_asset_or_fallback(
                db, br ? &br->name : nullptr, br ? &br->asset : nullptr, "Terrain Brush");
    }
    case map_kind_area_op: {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (!op) return str_lit("Extrusion");
        const struct map_asset_ref *ref = map_entity_asset_c(m, id);
        if (!ref && op->kind == map_area_op_scatter && op->scatter.palette.len)
            ref = &op->scatter.palette.v[0].asset;
        return select_asset_or_fallback(db, &op->name, ref, area_op_kind_label(op->kind));
    }
    default: { return str_lit("Item"); }
    }
}

static void select_entity_format_name(
        const struct map *m, struct assets_db *db, map_id id, struct strbuf *out)
{
    if (map_id_kind(id) == map_kind_text) {
        select_format_text_label(map_text_get_c(m, id), out);
        return;
    }
    if (map_id_kind(id) == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op && strbuf_empty(&op->name) &&
            op->kind == map_area_op_scatter && op->scatter.palette.len > 1)
        {
            struct str first = select_asset_or_fallback(
                    db, nullptr, &op->scatter.palette.v[0].asset, area_op_kind_label(op->kind));
            strbuf_setf(out, "%.*s +%zu", str_fmt(first), op->scatter.palette.len - 1U);
            return;
        }
    }
    strbuf_set(out, select_entity_display_name(m, db, id));
}
