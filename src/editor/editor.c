/* editor.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// forward declarations & shared state
// -----------------------------------------------------------------------------

static void editor_tool_panel_init(struct chrome_view_state *, struct editor *);
static void editor_tool_panel_mount_slot(struct editor *, enum session_tool);
static void editor_light_on_session_change(struct editor *, uint32_t dirty);
static const struct editor_tool_ops editor_stub_tool_ops;

static const struct editor_tool_ops *editor_tool_ops_table[session_tool_len] = {0};
static struct editor *editor_active = nullptr;

bool editor_right_clicked(void)
{
    return editor_active && editor_active->short_right_click;
}

void editor_set_curve_edit_target(map_id id, uint32_t ring_id)
{
    if (editor_active) {
        editor_active->curve_edit.entity = id;
        editor_active->curve_edit.ring = id ? ring_id : 0;
    }
    chrome_workspace_set_curve_edit(id != map_id_nil);
}

void editor_set_curve_edit_entity(map_id id)
{
    editor_set_curve_edit_target(id, 0);
}

map_id editor_curve_edit_entity(void)
{
    return editor_active ? editor_active->curve_edit.entity : map_id_nil;
}

uint32_t editor_curve_edit_ring(void)
{
    return editor_active ? editor_active->curve_edit.ring : 0;
}

void editor_set_portal_preview(const struct map_portal *ptl)
{
    if (editor_active) editor_active->preview_portal = ptl;
}

void editor_render_invalidate(void)
{
    if (editor_active) editor_mesh_cache_invalidate(&editor_active->cache);
}

static const struct editor_tool_ops *editor_ops_for(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return editor_tool_ops_table[tool] ? editor_tool_ops_table[tool] : &editor_stub_tool_ops;
}

static struct editor_tool_slot *editor_active_slot(struct editor *ed)
{
    assert(ed->active_tool < session_tool_len);
    return &ed->tools[ed->active_tool];
}

static void editor_release(struct editor *ed)
{
    if (!ed) return;
    assert(ed->refs > 0);
    if (--ed->refs > 0) return;

    for (size_t i = 0; i < session_tool_len; ++i) {
        const struct editor_tool_ops *ops = ed->tools[i].ops;
        if (ops && ops->free && ed->tools[i].state)
            ops->free(ed->tools[i].state);
    }
    strbuf_free(&ed->text_edit.buf);
    strbuf_free(&ed->text_edit.orig);
    mem_free(ed);
}

static void editor_cancel_drags(struct editor *ed)
{
    if (!ed) return;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    editor_set_dyn_light(map_id_nil);
    editor_light_gizmo_cancel();
    struct editor_tool_slot *slot = editor_active_slot(ed);
    if (slot->ops && slot->ops->cancel_drag)
        slot->ops->cancel_drag(slot->state);
}

static void editor_sync_active_tool(struct editor *ed)
{
    enum session_tool next = session_tool();
    if (ed->active_tool == next) return;

    editor_text_edit_commit();
    struct editor_tool_slot *old_slot = editor_active_slot(ed);
    if (ed->tool.entered && old_slot->ops && old_slot->ops->exit)
        old_slot->ops->exit(old_slot->state);
    if (old_slot->ops && old_slot->ops->set_inspect)
        old_slot->ops->set_inspect(old_slot->state, nullptr, 0);

    ed->ruler_drag.active = false;
    ed->short_right_click = false;
    editor_set_curve_edit_entity(map_id_nil);
    ed->preview_portal = nullptr;
    ed->active_tool = next;

    struct editor_tool_slot *new_slot = editor_active_slot(ed);
    if (new_slot->ops && new_slot->ops->set_inspect)
        new_slot->ops->set_inspect(new_slot->state, nullptr, 0);
    if (ed->tool.entered && new_slot->ops && new_slot->ops->enter)
        new_slot->ops->enter(new_slot->state);
}


// -----------------------------------------------------------------------------
// view callbacks & registration
// -----------------------------------------------------------------------------

static void editor_view_free(void *state)
{
    struct editor *ed = state;
    if (ed->tool.entered) {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->exit) slot->ops->exit(slot->state);
        ed->tool.entered = false;
    }
    if (editor_active == ed) {
        editor_set_curve_edit_entity(map_id_nil);
        ed->preview_portal = nullptr;
        editor_active = nullptr;
    }
    memset(editor_tool_ops_table, 0, sizeof(editor_tool_ops_table));
    editor_light_gizmo_cancel();
    editor_light_free(ed);
    editor_blur_free(ed);
    editor_brush_gpu_free(ed);
    editor_mesh_cache_free(ed);
    editor_release(ed);
}

static void editor_view_show(void *state)
{
    struct editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    ed->short_right_click = false;
    editor_set_curve_edit_entity(map_id_nil);
    ed->preview_portal = nullptr;
    editor_sync_active_tool(ed);
    if (!ed->tool.entered) {
        ed->tool.entered = true;
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->enter) slot->ops->enter(slot->state);
    }
    engine_redraw();
}

static void editor_view_hide(void *state)
{
    struct editor *ed = state;
    editor_text_edit_commit();
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    ed->short_right_click = false;
    editor_set_curve_edit_entity(map_id_nil);
    ed->preview_portal = nullptr;
    if (ed->tool.entered) {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->exit) slot->ops->exit(slot->state);
        ed->tool.entered = false;
    }
    editor_set_dyn_light(map_id_nil);
    editor_light_gizmo_cancel();
}

static void editor_view_sync(void *state, uint32_t dirty)
{
    struct editor *ed = state;
    editor_light_on_session_change(ed, dirty);
    if (dirty & session_topic_tool)
        editor_sync_active_tool(ed);
    if (dirty & session_topic_levels) {
        editor_text_edit_commit();
        editor_cancel_drags(ed);
        const struct map *m = session_map();
        map_id ce_id = ed->curve_edit.entity;
        if (!m || !ce_id || map_entity_level_id(m, ce_id) != m->active_level)
            editor_set_curve_edit_entity(map_id_nil);
    }
    if (dirty & (session_topic_entities | session_topic_layers | session_topic_history))
        editor_text_edit_cancel_if_missing();
    if ((dirty & session_topic_pick) && session_pick_active())
        editor_text_edit_commit();
    bool tool_closed = chrome_slot(chrome_slot_left) != chrome_view_tool;
    uint32_t fwd = session_topic_tool | session_topic_assets | session_topic_selection;
    if (tool_closed) fwd |= session_topic_levels | session_topic_layers | session_topic_lights;
    bool run_sync = (ed->active_tool != session_tool_select && (dirty & fwd))
        || (ed->active_tool == session_tool_select && tool_closed
            && (dirty & (session_topic_levels | session_topic_layers |
                          session_topic_entities | session_topic_lights)));
    if (run_sync)
    {
        struct editor_tool_slot *slot = editor_active_slot(ed);
        if (slot->ops && slot->ops->sync) {
            uint32_t pass = dirty & (slot->ops->topics | chrome_topic_cmds);
            if (dirty & session_topic_tool)
                pass |= (slot->ops->topics & session_topic_assets);
            if (pass) slot->ops->sync(slot->state, pass);
        }
    }
    if ((dirty & session_topic_viewport) && !session_ruler())
        ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    if (dirty & (session_topic_entities | session_topic_map_meta |
                 session_topic_levels | session_topic_pick))
    {
        editor_mesh_cache_invalidate(&ed->cache);
    }
}

static void editor_view_event(void *state)
{
    editor_canvas_event(state);
}

static void editor_view_render(void *state, struct rect area)
{
    struct editor *ed = state;
    session_set_canvas_rect(area);
    editor_canvas_render(ed, area);
}

static struct rect editor_view_elem(void *, struct str elem)
{
    if (str_eq(elem, str_lit("canvas")) || str_eq(elem, str_lit("panel")))
        return editor_canvas_rect();
    return rect_nil();
}

static void editor_view_elem_list(void *, ui_id_arr *out)
{
    struct rect r = editor_canvas_rect();
    if (r.w > 0 && r.h > 0) arr_push(out, "canvas");
}

static void editor_view_debug_dump(void *state, struct strbuf *out)
{
    const struct editor *ed = state;
    const struct editor_tool_slot *slot = &ed->tools[ed->active_tool];
    if (slot->ops && slot->ops->debug_dump && slot->state)
        slot->ops->debug_dump(slot->state, out);
}

static struct editor *editor_alloc(void)
{
    struct editor *ed = mem_alloc_t(ed);
    ed->refs = 2;
    ed->active_tool = session_tool();
    for (size_t i = 0; i < session_tool_len; ++i)
        ed->tool.nodes[i] = ui_node_nil;

    for (enum session_tool t = 0; t < session_tool_len; ++t) {
        const struct editor_tool_ops *ops = editor_ops_for(t);
        ed->tools[t] = (struct editor_tool_slot) {
            .ops = ops,
            .state = ops->init ? ops->init(t) : nullptr,
        };
    }
    return ed;
}

static void editor_init_tools(void)
{
    if (!editor_tool_ops_table[session_tool_select])
        editor_tool_ops_table[session_tool_select] = &editor_select_tool_ops;
    if (!editor_tool_ops_table[session_tool_area])
        editor_tool_ops_table[session_tool_area] = &editor_area_tool_ops;
    if (!editor_tool_ops_table[session_tool_brush])
        editor_tool_ops_table[session_tool_brush] = &editor_brush_tool_ops;
    if (!editor_tool_ops_table[session_tool_path])
        editor_tool_ops_table[session_tool_path] = &editor_path_tool_ops;
    if (!editor_tool_ops_table[session_tool_wall])
        editor_tool_ops_table[session_tool_wall] = &editor_wall_tool_ops;
    if (!editor_tool_ops_table[session_tool_portal])
        editor_tool_ops_table[session_tool_portal] = &editor_portal_tool_ops;
    if (!editor_tool_ops_table[session_tool_object])
        editor_tool_ops_table[session_tool_object] = &editor_object_tool_ops;
    if (!editor_tool_ops_table[session_tool_text])
        editor_tool_ops_table[session_tool_text] = &editor_text_tool_ops;
    if (!editor_tool_ops_table[session_tool_light])
        editor_tool_ops_table[session_tool_light] = &editor_light_tool_ops;
}

void editor_register(void)
{
    editor_style_init();
    editor_init_tools();
    struct editor *ed = editor_alloc();
    editor_active = ed;

    struct chrome_view_state editor_vs = {
        .state = ed,
        .view = chrome_view_editor,
        .slots = chrome_slot_back,
        .topics = session_topic_tool
            | session_topic_viewport
            | session_topic_pick
            | session_topic_map_meta
            | session_topic_levels
            | session_topic_layers
            | session_topic_entities
            | session_topic_history
            | session_topic_selection
            | session_topic_assets
            | session_topic_lights,
        .default_back = true,
        .fn = {
            .free = editor_view_free,
            .show = editor_view_show,
            .hide = editor_view_hide,
            .sync = editor_view_sync,
            .event = editor_view_event,
            .render = editor_view_render,
            .elem = editor_view_elem,
            .elem_list = editor_view_elem_list,
            .debug_dump = editor_view_debug_dump,
        },
    };
    chrome_register(&editor_vs);

    struct chrome_view_state tool_vs = {0};
    editor_tool_panel_init(&tool_vs, ed);
    chrome_register(&tool_vs);
}

void editor_set_tool_ops(enum session_tool tool, const struct editor_tool_ops *ops)
{
    assert(tool < session_tool_len);
    editor_tool_ops_table[tool] = ops;
    if (!editor_active) return;

    struct editor *ed = editor_active;
    struct editor_tool_slot *slot = &ed->tools[tool];
    const struct editor_tool_ops *next_ops = editor_ops_for(tool);

    if (ed->tool.entered && ed->active_tool == tool && slot->ops && slot->ops->exit)
        slot->ops->exit(slot->state);

    if (ed->tool.panel && ed->tool.nodes[tool] != ui_node_nil)
        ui_layout_set_sublayout(&ed->tool.panel->layout, ed->tool.nodes[tool], nullptr);

    if (slot->ops && slot->ops->free && slot->state)
        slot->ops->free(slot->state);

    slot->ops = next_ops;
    slot->state = next_ops->init ? next_ops->init(tool) : nullptr;
    editor_tool_panel_mount_slot(ed, tool);

    if (next_ops->sync)
        next_ops->sync(slot->state, session_topic_all | chrome_topic_cmds);
    if (ed->tool.entered && ed->active_tool == tool && next_ops->enter)
        next_ops->enter(slot->state);
}


// -----------------------------------------------------------------------------
// shared tool, asset-slot & wall-snap helpers
// -----------------------------------------------------------------------------

struct str editor_uri_basename(struct str uri)
{
    for (size_t i = uri.len; i > 0; --i) {
        if (uri.str[i - 1] == '/' || uri.str[i - 1] == '\\')
            return str_drop_head(uri, i);
    }
    return uri;
}

struct str editor_utf8_prefix_cp(struct str s, size_t max_cps, bool *out_trunc)
{
    const char *it = s.str;
    const char *end = s.str + s.len;
    size_t n = 0;
    while (it < end && n < max_cps) {
        (void) str_utf8_decode(&it, end);
        n++;
    }
    if (out_trunc) *out_trunc = (it < end);
    return make_str(s.str, (size_t) (it - s.str));
}

static void editor_layer_dropdown_label(
        const struct map_layer *l, struct strbuf *out)
{
    strbuf_clear(out);
    if (l->slot > 0) strbuf_fmt(out, "[%u] ", l->slot == 10 ? 0U : l->slot);
    strbuf_append(out, strbuf_str(&l->name));
}

static bool editor_layer_dropdown_matches(
        const struct ui_dropdown *dd, const struct map_level *lvl,
        bool include_scopes, bool disable_locked)
{
    if (dd->items.v) return false;
    size_t scopes = include_scopes ? 2U : 0U;
    size_t want = scopes + (lvl ? lvl->layers.len : 0U);
    if (dd->dyn.len != want) return false;

    if (include_scopes) {
        static const struct { uint64_t id; struct str label; } s_items[2] = {
            { 1, str_lit("All Layers") },
            { 2, str_lit("Active Layer") },
        };
        for (size_t i = 0; i < 2; ++i) {
            const struct ui_dropdown_dyn *d = &dd->dyn.v[i];
            if (d->id != s_items[i].id || d->icon != icon_nil || d->disabled ||
                !str_eq(strbuf_str(&d->text), s_items[i].label))
                return false;
        }
    }
    if (!lvl) return true;

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
        const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
        const struct ui_dropdown_dyn *d = &dd->dyn.v[scopes + vis];
        enum icon_id icon = (disable_locked && l->locked) ? icon_lock : icon_nil;
        bool disabled = disable_locked && l->locked;
        if (d->id != l->id || d->icon != icon || d->disabled != disabled)
            return false;
        editor_layer_dropdown_label(l, &sb);
        if (!str_eq(strbuf_str(&d->text), strbuf_str(&sb)))
            return false;
    }
    return true;
}

void editor_populate_layer_dropdown(
        struct ui_dropdown *dd, const struct map_level *lvl,
        bool include_scopes, bool disable_locked)
{
    if (editor_layer_dropdown_matches(dd, lvl, include_scopes, disable_locked))
        return;

    ui_dropdown_clear(dd);
    if (include_scopes) {
        ui_dropdown_add(dd, (struct ui_dropdown_item) { .id = 1, .text = "All Layers" });
        ui_dropdown_add(dd, (struct ui_dropdown_item) { .id = 2, .text = "Active Layer" });
    }
    if (!lvl) return;

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
        const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
        editor_layer_dropdown_label(l, &sb);
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = l->id,
            .str = strbuf_str(&sb),
            .icon = (disable_locked && l->locked) ? icon_lock : icon_nil,
            .disabled = disable_locked && l->locked,
        });
    }
}

bool editor_layer_unlocked_visible(
        const struct map *m, map_id layer_id, bool require_visible)
{
    if (!m || !layer_id) return false;
    const struct map_level *lvl = nullptr;
    const struct map_layer *lyr = map_layer_c(m, layer_id, &lvl);
    if (!lyr || !lvl || lvl->id != m->active_level) return false;
    if (lyr->locked) return false;
    return !require_visible || lyr->visible;
}

bool editor_entity_unlocked(const struct map *m, map_id id)
{
    if (!m || !id) return false;
    if (map_id_kind(id) == map_kind_light)
        return map_entity_level_id(m, id) == m->active_level;
    if (map_id_kind(id) == map_kind_area) {
        if (map_entity_level_id(m, id) != m->active_level) return false;
        const struct map_area *area = map_area_get_c(m, id);
        if (!area) return false;
        if (!area->ops.len) return true;
        for (size_t i = 0; i < area->ops.len; ++i) {
            if (editor_layer_unlocked_visible(m, area->ops.v[i].layer_id, false))
                return true;
        }
        return false;
    }
    if (map_id_kind(id) == map_kind_group) {
        if (map_entity_level_id(m, id) != m->active_level || !map_group_get_c(m, id))
            return false;
        locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
        map_group_collect_leaves(m, id, &leaves);
        for (size_t i = 0; i < leaves.len; ++i) {
            if (map_id_kind(leaves.v[i]) == map_kind_light) continue;
            if (!editor_layer_unlocked_visible(m, map_entity_layer_id(m, leaves.v[i]), false))
                return false;
        }
        return true;
    }
    return editor_layer_unlocked_visible(m, map_entity_layer_id(m, id), false);
}

bool editor_any_unlocked(const struct map *m, const map_id *ids, size_t len)
{
    if (!m || !ids) return false;
    for (size_t i = 0; i < len; ++i) {
        if (editor_entity_unlocked(m, ids[i])) return true;
    }
    return false;
}

struct str editor_resolve_asset_label(
        struct assets_db *db, const struct map_asset_ref *ref, asset_id *out_aid)
{
    struct str uri = strbuf_str(&ref->uri);
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(uri);
    if (out_aid) *out_aid = aid;
    struct assets_info info = {0};
    if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
        return info.name;
    return editor_uri_basename(uri);
}

static void editor_asset_slot_set_pick_preview(
        struct chrome_asset_slot *slot, const char *kind_label)
{
    struct session_pick_preview prev = {0};
    (void) session_pick_preview(&prev);
    asset_id aid = asset_id_nil;
    struct str name = str_lit("None");
    char sub_buf[64] = {0};
    struct str sub = str_nil();
    if (prev.has_asset) {
        aid = prev.asset_id;
        name = prev.name.len ? prev.name : editor_uri_basename(prev.uri);
        sub = str_lit("Previewing\xe2\x80\xa6");
    }
    else {
        snprintf(sub_buf, sizeof(sub_buf), "Select %s\xe2\x80\xa6", kind_label);
        sub = make_str_cstr(sub_buf);
    }
    chrome_asset_slot_set(slot, aid, name, sub, chrome_asset_slot_picking);
}

static void editor_asset_slot_sync_default(
        struct chrome_asset_slot *slot,
        struct assets_db *db,
        const char *kind_label,
        const struct map_asset_ref *default_ref)
{
    asset_id aid = asset_id_nil;
    enum chrome_asset_slot_mode mode = chrome_asset_slot_idle;
    struct str name = str_lit("Default (Untextured)");
    char sub_buf[64] = {0};
    struct str sub = str_lit("Click to browse assets");
    if (default_ref && !strbuf_empty(&default_ref->uri)) {
        name = editor_resolve_asset_label(db, default_ref, &aid);
        snprintf(sub_buf, sizeof(sub_buf), "%s \xc2\xb7 Active tool", kind_label);
        sub = make_str_cstr(sub_buf);
        mode = chrome_asset_slot_active;
    }
    chrome_asset_slot_set(slot, aid, name, sub, mode);
}

static void editor_asset_slot_set_ref(
        struct chrome_asset_slot *slot,
        struct assets_db *db,
        const char *kind_label,
        const struct map_asset_ref *ref,
        bool uniform)
{
    asset_id aid = asset_id_nil;
    struct str name = str_lit("Default (Untextured)");
    char sub_buf[64] = {0};
    struct str sub = str_lit("Click to pick");
    if (!uniform) {
        name = str_lit("Mixed");
        sub = str_lit("Click to replace all");
    }
    else if (ref && !strbuf_empty(&ref->uri)) {
        name = editor_resolve_asset_label(db, ref, &aid);
        snprintf(sub_buf, sizeof(sub_buf), "%s \xc2\xb7 Click to change", kind_label);
        sub = make_str_cstr(sub_buf);
    }
    chrome_asset_slot_set(slot, aid, name, sub, chrome_asset_slot_idle);
}

void editor_asset_slot_sync(
        struct chrome_asset_slot *slot,
        const char *kind_label,
        bool inspecting,
        const map_id *inspect_ids,
        size_t inspect_len,
        const struct map_asset_ref *default_ref)
{
    assert(slot && kind_label);
    struct assets_db *db = session_assets_db();
    const struct map *m = session_map();

    ui_widget_disabled(&slot->w, inspecting && !editor_any_unlocked(m, inspect_ids, inspect_len));

    if (inspecting && inspect_len > 0) {
        if (session_pick_active()) {
            for (size_t i = 0; i < inspect_len; ++i) {
                if (session_picking_entity(inspect_ids[i])) {
                    editor_asset_slot_set_pick_preview(slot, kind_label);
                    return;
                }
            }
        }

        const struct map_asset_ref *first_ref = nullptr;
        bool uniform = true;
        for (size_t i = 0; m && i < inspect_len; ++i) {
            const struct map_asset_ref *ri = map_entity_asset_c(m, inspect_ids[i]);
            if (!ri) continue;
            if (!first_ref) {
                first_ref = ri;
            }
            else if (!str_eq(strbuf_str(&ri->uri), strbuf_str(&first_ref->uri))) {
                uniform = false;
                break;
            }
        }
        editor_asset_slot_set_ref(slot, db, kind_label, first_ref, uniform);
        return;
    }

    editor_asset_slot_sync_default(slot, db, kind_label, default_ref);
}

void editor_op_asset_slot_sync(
        struct chrome_asset_slot *slot,
        const char *kind_label,
        map_id op_id,
        const struct map_asset_ref *cur_ref)
{
    assert(slot && kind_label && op_id != map_id_nil);
    struct assets_db *db = session_assets_db();
    const struct map *m = session_map();

    ui_widget_disabled(&slot->w, !editor_entity_unlocked(m, op_id));
    if (session_picking_area_op(op_id)) {
        editor_asset_slot_set_pick_preview(slot, kind_label);
        return;
    }
    const struct map_asset_ref *ref = cur_ref ? cur_ref : (m ? map_entity_asset_c(m, op_id) : nullptr);
    editor_asset_slot_set_ref(slot, db, kind_label, ref, true);
}

void editor_op_asset_slot_event(
        struct chrome_asset_slot *slot, enum asset_kind kind, map_id op_id)
{
    assert(slot);
    if (!chrome_asset_slot_event(slot)) return;
    if (op_id == map_id_nil) {
        chrome_workspace_toggle_assets();
        return;
    }

    const struct map *m = session_map();
    if (!editor_entity_unlocked(m, op_id)) return;
    if (session_picking_area_op(op_id))
        session_pick_cancel();
    else
        (void) chrome_workspace_begin_area_op_pick(op_id, kind);
}

void editor_asset_slot_event(
        struct chrome_asset_slot *slot,
        enum asset_kind kind,
        bool inspecting,
        const map_id *ids,
        size_t len)
{
    assert(slot);
    if (!chrome_asset_slot_event(slot)) return;
    if (!inspecting || !len) {
        chrome_workspace_toggle_assets();
        return;
    }

    const struct map *m = session_map();
    locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
    for (size_t i = 0; i < len; ++i) {
        if (editor_entity_unlocked(m, ids[i])) arr_push(&unlocked, ids[i]);
    }
    if (!unlocked.len) return;

    if (session_picking_entity(unlocked.v[0]))
        session_pick_cancel();
    else
        chrome_workspace_begin_entity_pick(unlocked.v, unlocked.len, kind);
}

bool editor_poll_tool_asset(
        enum session_tool tool,
        enum asset_kind kind,
        asset_id *last_sel,
        struct map_asset_ref *dst_ref,
        struct map_asset_ref *opt_wall_end)
{
    assert(last_sel && dst_ref);
    asset_id sel = session_selected_asset();
    if (sel == *last_sel) return false;
    *last_sel = sel;

    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (!sel || !db || session_pick_active() || session_tool() != tool) return false;
    uint32_t mask = session_asset_kind_mask(kind);
    if (!assets_db_info(db, sel, &info) || (mask && !(mask & asset_kind_bit(info.kind))))
        return false;

    map_asset_ref_set(dst_ref, info.uri, info.w, info.h);
    if (opt_wall_end && !session_resolve_wall_end(sel, opt_wall_end))
        map_asset_ref_clear(opt_wall_end);
    return true;
}

struct editor_wall_snap_order
{
    size_t layer_ix;
    size_t item_ix;
};

struct editor_wall_snap_ctx
{
    const struct map *m;
    const struct map_level *lvl;
    struct pt world;
    double tol;
    double max_d2;
    struct {
        double d2;
        struct editor_wall_snap_order z;
    } best;
    map_id wall_id;
    uint32_t ring_id;
    struct map_curve_sample smp;
    bool found;
};

static struct editor_wall_snap_order editor_wall_snap_z(
        const struct map_level *lvl, map_id layer_id, map_id host_id)
{
    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *l = &lvl->layers.v[li];
        if (l->id != layer_id) continue;
        for (size_t ii = 0; ii < l->items.len; ++ii) {
            if (l->items.v[ii] == host_id)
                return (struct editor_wall_snap_order) { .layer_ix = li, .item_ix = ii };
        }
        return (struct editor_wall_snap_order) { .layer_ix = li, .item_ix = 0 };
    }
    return (struct editor_wall_snap_order) {0};
}

static bool editor_wall_snap_above(
        struct editor_wall_snap_order a, struct editor_wall_snap_order b)
{
    return a.layer_ix != b.layer_ix ? (a.layer_ix > b.layer_ix) : (a.item_ix > b.item_ix);
}

static void editor_wall_snap_curve(
        struct editor_wall_snap_ctx *ctx,
        map_id layer_id,
        map_id host_id,
        uint32_t ring_id,
        const struct map_curve *curve)
{
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(curve, ctx->tol, &flat)) return;

    struct map_curve_sample smp = {0};
    double d2 = INFINITY;
    if (!map_curve_closest(&flat, ctx->world, &smp, &d2)) return;

    constexpr double tie_eps = 1e-9;
    bool take = false;
    struct editor_wall_snap_order z = {0};
    if (!ctx->found) {
        take = (d2 <= ctx->best.d2);
        if (take) z = editor_wall_snap_z(ctx->lvl, layer_id, host_id);
    }
    else if (d2 + tie_eps < ctx->best.d2) {
        take = true;
        z = editor_wall_snap_z(ctx->lvl, layer_id, host_id);
    }
    else if (d2 <= ctx->max_d2 && fabs(d2 - ctx->best.d2) <= tie_eps) {
        z = editor_wall_snap_z(ctx->lvl, layer_id, host_id);
        take = editor_wall_snap_above(z, ctx->best.z);
    }

    if (take) {
        ctx->best.d2 = d2;
        ctx->best.z = z;
        ctx->wall_id = host_id;
        ctx->ring_id = ring_id;
        ctx->smp = smp;
        ctx->found = true;
    }
}

static bool editor_wall_snap_visit(bvh_node, struct bbox, uint64_t val, void *raw)
{
    struct editor_wall_snap_ctx *ctx = raw;
    map_id id = (map_id) val;
    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(ctx->m, id);
        if (!w || !editor_layer_unlocked_visible(ctx->m, w->layer_id, true))
            return true;
        editor_wall_snap_curve(ctx, w->layer_id, id, 0, &w->curve);
        return true;
    }
    if (kind == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(ctx->m, id, &area);
        if (!op || !area || op->kind != map_area_op_wall) return true;
        if (!editor_layer_unlocked_visible(ctx->m, op->layer_id, true))
            return true;
        for (size_t i = 0; i < area->rings.len; ++i) {
            const struct map_area_ring *ring = &area->rings.v[i];
            if (!map_area_op_targets_ring(op, ring->id)) continue;
            editor_wall_snap_curve(ctx, op->layer_id, op->id, ring->id, &ring->curve);
        }
        return true;
    }
    return true;
}

bool editor_find_wall_snap(
        const struct map *m,
        struct pt world,
        double rad_world,
        struct editor_wall_snap *out)
{
    if (!m || !pt_finite(world) || !f64_is_pos(rad_world)) return false;
    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl) return false;

    double max_d2 = rad_world * rad_world;
    struct editor_wall_snap_ctx ctx = {
        .m = m,
        .lvl = lvl,
        .world = world,
        .tol = editor_curve_tol(editor_px_per_cell()),
        .max_d2 = max_d2,
        .best = { .d2 = max_d2 },
    };
    (void) bvh_query_radius(&lvl->spatial, world, rad_world, editor_wall_snap_visit, &ctx);
    if (!ctx.found) return false;

    if (out) {
        *out = (struct editor_wall_snap) {
            .wall_id = ctx.wall_id,
            .ring_id = ctx.ring_id,
            .smp = ctx.smp,
        };
    }
    return true;
}

bool editor_curve_tool_canvas_event(
        struct editor_curve_edit *ce,
        struct rect area,
        bool def_closed,
        bool def_catmull,
        struct map_curve *out_curve)
{
    assert(ce && out_curve);
    *out_curve = (struct map_curve) {0};
    const struct map *m = session_map();
    if (!m) return false;

    if (ce->mode == editor_curve_draw) {
        bool fin = false, can = false;
        editor_curve_event(ce, area, &fin, &can);
        if (can) {
            editor_curve_clear(ce);
            return false;
        }
        if (fin) {
            *out_curve = map_curve_clone(&ce->draft);
            editor_curve_clear(ce);
            return true;
        }
        return false;
    }

    if (ce->mode == editor_curve_edit) {
        if (!editor_curve_target_unlocked(m, ce)) {
            editor_curve_clear(ce);
        }
        else {
            bool can = false;
            editor_curve_event(ce, area, nullptr, &can);
            if (can) {
                editor_curve_clear(ce);
                return false;
            }
            if (ce->drag.active || ce->drag.pending) return false;
        }
    }

    if (ce->mode == editor_curve_idle && !ui_focus_is_text_input() && !ui_overlay_active()) {
        ev_foreach_key(ev) {
            if (ev->state == ev_state_down && ev->c == ev_key_escape &&
                !(ev->mods & ui_shortcut_mod_mask))
            {
                ev_consume_key(ev);
                chrome_workspace_set_tool(session_tool_select, false);
                return false;
            }
        }
    }

    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return false;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);
        if (ce->mode == editor_curve_edit) editor_curve_clear(ce);
        struct editor_snap_pt sp = editor_snap_curve_pt(
                m, editor_screen_to_world(mp), map_id_nil, SIZE_MAX, editor_px_per_cell());
        editor_curve_start_draw(ce, sp.world, true);
        editor_curve_set_draft_flags(ce, def_closed, def_catmull);
        return false;
    }
    return false;
}
