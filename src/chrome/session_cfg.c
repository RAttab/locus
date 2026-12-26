/* session_cfg.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct str chrome_session_tool_str(enum session_tool tool)
{
    switch (tool)
    {
    case session_tool_select: { return str_lit("select"); }
    case session_tool_area:   { return str_lit("area"); }
    case session_tool_brush:  { return str_lit("brush"); }
    case session_tool_path:   { return str_lit("path"); }
    case session_tool_wall:   { return str_lit("wall"); }
    case session_tool_portal: { return str_lit("portal"); }
    case session_tool_object: { return str_lit("object"); }
    case session_tool_text:   { return str_lit("text"); }
    case session_tool_light:  { return str_lit("light"); }
    default:                  { return str_lit("select"); }
    }
}

static bool chrome_session_tool_parse(struct str s, enum session_tool *out)
{
    for (enum session_tool t = 0; t < session_tool_len; ++t) {
        if (str_eq_ci(s, chrome_session_tool_str(t))) {
            *out = t;
            return true;
        }
    }
    return false;
}

static bool chrome_session_is_left_view(enum chrome_view v)
{
    return v == chrome_view_tool || v == chrome_view_map ||
           v == chrome_view_scene || v == chrome_view_history ||
           v == chrome_view_showcase;
}

static void chrome_session_resize_drawer(enum chrome_view view, unit w)
{
    if (!view || w <= 0 || !chrome_view_exists(view)) return;
    struct ui_panel *p = chrome.views[view].panel;
    if (!p) return;

    unit min_w = p->resize.min.w > 0 ? p->resize.min.w : 160;
    unit max_w = p->resize.max.w > 0 ? p->resize.max.w : 1200;
    ui_panel_resize(p, make_dim(locus_bound(w, min_w, max_w), 0));
}


// -----------------------------------------------------------------------------
// lifecycle & recent list
// -----------------------------------------------------------------------------

void chrome_session_cfg_free(struct chrome_session_cfg *cfg)
{
    if (!cfg) return;
    strbuf_free(&cfg->last_map);
    for (size_t i = 0; i < cfg->sections.len; ++i)
        strbuf_free(&cfg->sections.v[i].id);
    arr_free(&cfg->sections);
    strbuf_arr_free(&cfg->recent);
    *cfg = (struct chrome_session_cfg) {0};
}

static bool chrome_session_section_id_ok(struct str id)
{
    return id.len > 0 && id.len <= 128 && token_is_symbol(id);
}

static void chrome_session_sections_put(
        chrome_section_cfg_arr *list, struct str id, bool open)
{
    if (!chrome_session_section_id_ok(id)) return;
    for (size_t i = 0; i < list->len; ++i) {
        if (str_eq(strbuf_str(&list->v[i].id), id)) {
            list->v[i].open = open;
            return;
        }
    }
    if (list->len >= chrome_session_max_sections) return;
    struct chrome_section_cfg *e = arr_add(list);
    e->id = strbuf_from(id);
    e->open = open;
}

static const struct chrome_section_cfg *chrome_session_sections_find(
        const chrome_section_cfg_arr *list, struct str id)
{
    for (size_t i = 0; i < list->len; ++i) {
        if (str_eq(strbuf_str(&list->v[i].id), id))
            return &list->v[i];
    }
    return nullptr;
}

static void chrome_recent_list_push(strbuf_arr *list, struct str path)
{
    assert(list);
    if (!path_is_valid(path)) return;

    locus_cleanup(strbuf_free) struct strbuf norm = {0};
    path_normalize(&norm, path);
    if (strbuf_empty(&norm)) return;

    size_t found = strbuf_arr_find(list, strbuf_str(&norm), false);
    if (found == 0) return;

    if (found != SIZE_MAX) {
        struct strbuf moved = list->v[found];
        memmove(&list->v[1], &list->v[0], found * sizeof(list->v[0]));
        list->v[0] = moved;
        return;
    }

    while (list->len >= chrome_recent_max) {
        strbuf_free(&list->v[list->len - 1U]);
        list->len--;
    }

    (void) arr_add(list);
    if (list->len > 1U) {
        memmove(&list->v[1], &list->v[0],
                (list->len - 1U) * sizeof(list->v[0]));
    }
    list->v[0] = norm;
    norm = (struct strbuf) {0};
}

void chrome_session_cfg_push_recent(struct chrome_session_cfg *cfg, struct str path)
{
    assert(cfg);
    chrome_recent_list_push(&cfg->recent, path);
}


// -----------------------------------------------------------------------------
// codec
// -----------------------------------------------------------------------------

static bool chrome_session_read_cam(struct reader *in, struct chrome_session_cfg *out)
{
    bool got_x = false, got_y = false, got_zoom = false;
    double x = 0.0, y = 0.0, zoom = 0.0;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("x"))) {
            if (!reader_f64(in, &x) || !reader_close(in)) return false;
            got_x = true;
        }
        else if (str_eq(key, str_lit("y"))) {
            if (!reader_f64(in, &y) || !reader_close(in)) return false;
            got_y = true;
        }
        else if (str_eq(key, str_lit("zoom"))) {
            if (!reader_f64(in, &zoom) || !reader_close(in)) return false;
            got_zoom = true;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in) || !reader_close(in)) return false;

    if (got_x && got_y && got_zoom && isfinite(x) && isfinite(y) && f64_is_pos(zoom)) {
        out->cam.x = x;
        out->cam.y = y;
        out->cam.zoom = zoom;
        out->cam.valid = true;
    }
    return true;
}

static bool chrome_session_read_toggles(struct reader *in, struct chrome_session_cfg *out)
{
    static const struct { struct str key; size_t off; } fields[] = {
        { str_lit("snap"),     offsetof(struct chrome_session_cfg, toggles.snap) },
        { str_lit("grid"),     offsetof(struct chrome_session_cfg, toggles.grid) },
        { str_lit("lighting"), offsetof(struct chrome_session_cfg, toggles.lighting) },
        { str_lit("ruler"),    offsetof(struct chrome_session_cfg, toggles.ruler) },
        { str_lit("coords"),   offsetof(struct chrome_session_cfg, toggles.coords) },
        { str_lit("hi"),       offsetof(struct chrome_session_cfg, toggles.hi) },
    };

    out->toggles.snap = true;
    out->toggles.grid = true;

    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool matched = false;
        for (size_t i = 0; i < array_len(fields); ++i) {
            if (!str_eq(key, fields[i].key)) continue;
            bool val = false;
            if (!reader_bool(in, &val) || !reader_close(in)) return false;
            *(bool *) ((uint8_t *) out + fields[i].off) = val;
            out->toggles.has_toggles = true;
            matched = true;
            break;
        }
        if (!matched && (!reader_skip_rest(in) || !reader_close(in)))
            return false;
    }
    return reader_ok(in) && reader_close(in);
}

static bool chrome_session_read_sections(struct reader *in, struct chrome_session_cfg *out)
{
    struct str key = {0};
    while (reader_next_form(in, &key)) {
        bool open = false;
        if (!reader_bool(in, &open) || !reader_close(in)) return false;
        chrome_session_sections_put(&out->sections, key, open);
    }
    return reader_ok(in) && reader_close(in);
}

static bool chrome_session_read_recent(struct reader *in, struct chrome_session_cfg *out)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    while (reader_more(in)) {
        if (!reader_path_compat(in, &p)) return false;
        if (!strbuf_empty(&p) && out->recent.len < chrome_recent_max &&
            path_is_valid(strbuf_str(&p)))
        {
            (void) strbuf_arr_push_unique(&out->recent, strbuf_str(&p), false);
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool chrome_session_read_view(
        struct reader *in, bool is_left, struct chrome_session_cfg *out)
{
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str s = {0};
    if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in))
        return false;

    enum chrome_view v = chrome_view_parse(s);
    if (is_left) out->left_view = chrome_session_is_left_view(v) ? v : chrome_view_nil;
    else out->right_view = (v == chrome_view_assets) ? v : chrome_view_nil;
    return true;
}

static bool chrome_session_read_width(struct reader *in, unit *out_w)
{
    int64_t val = 0;
    if (!reader_i64(in, &val) || !reader_close(in)) return false;
    if (val > 0 && val <= 4096) *out_w = (unit) val;
    return true;
}

static bool chrome_session_read_form(struct reader *in, struct chrome_session_cfg *out)
{
    chrome_session_cfg_free(out);
    locus_cleanup(strbuf_free) struct strbuf scratch = {0};
    struct str key = {0};

    while (reader_next_form(in, &key)) {
        if (str_eq(key, str_lit("last-map"))) {
            if (!reader_path_compat(in, &out->last_map) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("cam"))) {
            if (!chrome_session_read_cam(in, out)) return false;
        }
        else if (str_eq(key, str_lit("active-level"))) {
            if (!reader_u64(in, &out->active_level_seq) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("active-layer"))) {
            if (!reader_u64(in, &out->active_layer_seq) || !reader_close(in)) return false;
        }
        else if (str_eq(key, str_lit("tool"))) {
            struct str s = {0};
            if (!reader_sym_or_str(in, &scratch, &s) || !reader_close(in)) return false;
            (void) chrome_session_tool_parse(s, &out->tool);
        }
        else if (str_eq(key, str_lit("left-view"))) {
            if (!chrome_session_read_view(in, true, out)) return false;
        }
        else if (str_eq(key, str_lit("right-view"))) {
            if (!chrome_session_read_view(in, false, out)) return false;
        }
        else if (str_eq(key, str_lit("left-w"))) {
            if (!chrome_session_read_width(in, &out->left_w)) return false;
        }
        else if (str_eq(key, str_lit("right-w"))) {
            if (!chrome_session_read_width(in, &out->right_w)) return false;
        }
        else if (str_eq(key, str_lit("toggles"))) {
            if (!chrome_session_read_toggles(in, out)) return false;
        }
        else if (str_eq(key, str_lit("sections"))) {
            if (!chrome_session_read_sections(in, out)) return false;
        }
        else if (str_eq(key, str_lit("recent"))) {
            if (!chrome_session_read_recent(in, out)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    return reader_ok(in) && reader_close(in);
}

static bool chrome_session_cfg_load_reader(
        struct reader *in, struct chrome_session_cfg *out)
{
    if (!in) return false;

    locus_cleanup(chrome_session_cfg_free) struct chrome_session_cfg parsed = {0};
    struct str form = {0};
    while (reader_next_form(in, &form)) {
        if (str_eq(form, str_lit("session"))) {
            if (!chrome_session_read_form(in, &parsed)) return false;
        }
        else if (!reader_skip_rest(in) || !reader_close(in)) {
            return false;
        }
    }
    if (!reader_ok(in)) return false;

    *out = parsed;
    parsed = (struct chrome_session_cfg) {0};
    return true;
}

bool chrome_session_cfg_load_mem(
        struct chrome_session_cfg *out, struct str name, struct str src)
{
    assert(out);
    chrome_session_cfg_free(out);
    if (!src.len) return true;

    locus_cleanup(config_close) struct config cfg = {0};
    locus_cleanup(strbuf_free) struct strbuf nbuf = strbuf_from(name);
    struct reader *in = config_read_mem(&cfg, strbuf_cstr(&nbuf), src.str, src.len);
    return chrome_session_cfg_load_reader(in, out);
}

bool chrome_session_cfg_load(struct chrome_session_cfg *out, struct str path)
{
    assert(out);
    chrome_session_cfg_free(out);

    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    bool exists = false;
    if (!file_stat_regular(path, &exists)) return false;
    if (!exists) return true;

    locus_cleanup(strbuf_free) struct strbuf cpath = strbuf_from(path);
    locus_cleanup(config_close) struct config cfg = {0};
    struct reader *in = config_read(&cfg, strbuf_cstr(&cpath));
    return chrome_session_cfg_load_reader(in, out);
}

static void chrome_session_write_toggles(
        struct writer *w, const struct chrome_session_cfg *cfg)
{
    if (!cfg->toggles.has_toggles) return;
    writer_open_nl(w);
    writer_sym_cstr(w, "toggles");
    writer_field_bool(w, "snap", cfg->toggles.snap);
    writer_field_bool(w, "grid", cfg->toggles.grid);
    writer_field_bool(w, "lighting", cfg->toggles.lighting);
    writer_field_bool(w, "ruler", cfg->toggles.ruler);
    writer_field_bool(w, "coords", cfg->toggles.coords);
    writer_field_bool(w, "hi", cfg->toggles.hi);
    writer_close(w);
}

bool chrome_session_cfg_save_mem(const struct chrome_session_cfg *cfg, struct strbuf *out)
{
    assert(cfg && out);
    strbuf_clear(out);

    locus_cleanup(config_close) struct config conf = {0};
    struct writer *w = config_write_mem(&conf, out);
    if (!w) return false;

    writer_open_form(w, "session");
    if (!strbuf_empty(&cfg->last_map))
        writer_field_path(w, "last-map", strbuf_str(&cfg->last_map));
    if (cfg->cam.valid && isfinite(cfg->cam.x) && isfinite(cfg->cam.y) &&
        f64_is_pos(cfg->cam.zoom))
    {
        writer_open_nl(w);
        writer_sym_cstr(w, "cam");
        writer_field_f64(w, "x", cfg->cam.x);
        writer_field_f64(w, "y", cfg->cam.y);
        writer_field_f64(w, "zoom", cfg->cam.zoom);
        writer_close(w);
    }
    if (cfg->active_level_seq) writer_field_u64(w, "active-level", cfg->active_level_seq);
    if (cfg->active_layer_seq) writer_field_u64(w, "active-layer", cfg->active_layer_seq);
    writer_field_sym(w, "tool", chrome_session_tool_str(cfg->tool));

    if (cfg->left_view != chrome_view_nil) {
        writer_field_sym(w, "left-view", make_str_cstr(chrome_view_str(cfg->left_view)));
        if (cfg->left_w > 0) writer_field_i64(w, "left-w", cfg->left_w);
    }
    if (cfg->right_view == chrome_view_assets) {
        writer_field_sym(w, "right-view", make_str_cstr(chrome_view_str(cfg->right_view)));
        if (cfg->right_w > 0) writer_field_i64(w, "right-w", cfg->right_w);
    }
    chrome_session_write_toggles(w, cfg);

    if (cfg->sections.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "sections");
        for (size_t i = 0; i < cfg->sections.len && i < chrome_session_max_sections; ++i) {
            struct str id = strbuf_str(&cfg->sections.v[i].id);
            if (!chrome_session_section_id_ok(id)) continue;
            writer_open_nl(w);
            writer_sym(w, id);
            writer_bool(w, cfg->sections.v[i].open);
            writer_close(w);
        }
        writer_close(w);
    }

    if (cfg->recent.len) {
        writer_open_nl(w);
        writer_sym_cstr(w, "recent");
        for (size_t i = 0; i < cfg->recent.len && i < chrome_recent_max; ++i)
            writer_path(w, strbuf_str(&cfg->recent.v[i]));
        writer_close(w);
    }

    writer_close(w);
    return config_commit(&conf);
}

bool chrome_session_cfg_save(const struct chrome_session_cfg *cfg, struct str path)
{
    assert(cfg);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    locus_cleanup(strbuf_free) struct strbuf form = {0};
    if (!chrome_session_cfg_save_mem(cfg, &form)) return false;

    return config_splice_form(path, str_lit("session"), strbuf_str(&form));
}


// -----------------------------------------------------------------------------
// live workspace capture & apply
// -----------------------------------------------------------------------------

static void chrome_session_capture_section_cb(
        void *ctx, struct str id, struct ui_section *sec)
{
    struct chrome_session_cfg *out = ctx;
    if (ui_section_open(sec) != ui_section_default_open(sec))
        chrome_session_sections_put(&out->sections, id, ui_section_open(sec));
}

static void chrome_session_apply_section_cb(
        void *ctx, struct str id, struct ui_section *sec)
{
    const struct chrome_session_cfg *cfg = ctx;
    const struct chrome_section_cfg *e = chrome_session_sections_find(&cfg->sections, id);
    ui_section_set_open(sec, e ? e->open : ui_section_default_open(sec));
}

static void chrome_session_visit_all_sections(ui_section_visit_fn fn, void *ctx)
{
    for (enum chrome_view v = chrome_view_nil + 1; v < chrome_view_len; ++v) {
        if (v == chrome_view_assets) continue;
        if (!chrome_view_exists(v) || !chrome.views[v].panel) continue;
        ui_layout_visit_sections(&chrome.views[v].panel->layout, fn, ctx);
    }
}

void chrome_session_cfg_capture(struct chrome_session_cfg *out)
{
    assert(out);
    chrome_session_cfg_free(out);

    struct str path = session_file_path();
    if (!str_empty(path)) strbuf_set(&out->last_map, path);

    struct pt cam = session_cam_center();
    double zoom = session_zoom();
    out->cam.x = cam.x;
    out->cam.y = cam.y;
    out->cam.zoom = zoom;
    out->cam.valid = pt_finite(cam) && f64_is_pos(zoom);

    const struct map *m = session_map();
    if (m && m->active_level) {
        out->active_level_seq = map_id_seq(m->active_level);
        const struct map_level *lvl = map_active_level_c(m);
        if (lvl && lvl->active_layer)
            out->active_layer_seq = map_id_seq(lvl->active_layer);
    }

    out->tool = session_tool();
    out->left_view = chrome_slot(chrome_slot_left);
    if (out->left_view && chrome_view_exists(out->left_view) &&
        chrome.views[out->left_view].panel)
    {
        out->left_w = chrome.views[out->left_view].panel->w.size.w;
    }

    out->right_view = chrome_slot(chrome_slot_right);
    if (out->right_view && chrome_view_exists(out->right_view) &&
        chrome.views[out->right_view].panel)
    {
        out->right_w = chrome.views[out->right_view].panel->w.size.w;
    }

    out->toggles = (typeof(out->toggles)) {
        .snap = session_snap(),
        .grid = session_grid(),
        .lighting = session_lighting(),
        .ruler = session_ruler(),
        .coords = session_coords_on_cursor(),
        .hi = session_highlight_active(),
        .has_toggles = true,
    };

    chrome_session_visit_all_sections(chrome_session_capture_section_cb, out);

    const strbuf_arr *recent = chrome_recent_files();
    if (recent) strbuf_arr_copy(&out->recent, recent);
}

static void chrome_session_apply_map(const struct chrome_session_cfg *cfg)
{
    if (strbuf_empty(&cfg->last_map)) return;
    struct str path = strbuf_str(&cfg->last_map);
    if (!file_exists(path)) {
        chrome_log(st_warn, "Last map not found: %.*s", str_fmt(path_base(path)));
        return;
    }

    if (!chrome_file_open_path_ex(path, false, false)) return;

    const struct map *m = session_map();
    if (m && cfg->active_level_seq) {
        for (size_t i = 0; i < m->levels.len; ++i) {
            if (map_id_seq(m->levels.v[i].id) == cfg->active_level_seq) {
                (void) session_set_active_level(m->levels.v[i].id);
                break;
            }
        }
    }
    if (m && cfg->active_layer_seq) {
        const struct map_level *lvl = map_active_level_c(m);
        if (lvl) {
            for (size_t i = 0; i < lvl->layers.len; ++i) {
                if (map_id_seq(lvl->layers.v[i].id) == cfg->active_layer_seq) {
                    (void) session_set_active_layer(lvl->layers.v[i].id);
                    break;
                }
            }
        }
    }
    if (cfg->cam.valid) {
        session_set_cam_center(make_pt(cfg->cam.x, cfg->cam.y));
        session_set_zoom(cfg->cam.zoom);
    }
}

void chrome_session_cfg_apply(const struct chrome_session_cfg *cfg, bool load_map)
{
    assert(cfg);

    if (load_map) chrome_session_apply_map(cfg);

    if (cfg->tool < session_tool_len)
        chrome_workspace_set_tool(cfg->tool, false);

    if (cfg->toggles.has_toggles) {
        session_set_snap(cfg->toggles.snap);
        session_set_grid(cfg->toggles.grid);
        session_set_lighting(cfg->toggles.lighting);
        session_set_ruler(cfg->toggles.ruler);
        session_set_coords_on_cursor(cfg->toggles.coords);
        session_set_highlight_active(cfg->toggles.hi);
    }

    chrome_session_visit_all_sections(chrome_session_apply_section_cb, (void *) cfg);

    if (chrome_session_is_left_view(cfg->left_view) && chrome_view_exists(cfg->left_view)) {
        chrome_show_slot(cfg->left_view, chrome_slot_left);
        chrome_session_resize_drawer(cfg->left_view, cfg->left_w);
    }
    else if (chrome_slot(chrome_slot_left) != chrome_view_nil) {
        chrome_hide(chrome_slot(chrome_slot_left));
    }

    if (cfg->right_view == chrome_view_assets && chrome_view_exists(chrome_view_assets)) {
        if (chrome_slot(chrome_slot_right) != chrome_view_assets)
            chrome_workspace_toggle_assets();
        chrome_session_resize_drawer(chrome_view_assets, cfg->right_w);
    }
    else if (cfg->right_view == chrome_view_nil &&
             chrome_slot(chrome_slot_right) == chrome_view_assets)
    {
        chrome_workspace_toggle_assets();
    }
}
