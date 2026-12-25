/* palette_ui.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// palette thumbnail widget & helpers
// -----------------------------------------------------------------------------

constexpr unit editor_palette_thumb_px = 22;
constexpr unit editor_palette_well_max_h = 148;

static struct dim editor_palette_thumb_measure(const struct ui_widget *, struct dim)
{
    return make_dim(editor_palette_thumb_px, editor_palette_thumb_px);
}

static void editor_palette_thumb_render(struct ui_widget *w)
{
    const struct editor_palette_thumb *t = (const struct editor_palette_thumb *) w;
    struct rect r = w->r;
    if (r.w <= 0 || r.h <= 0) return;

    render_layer l = render_layer_push(3);
    render_rect(l, r, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
        .radius = ui_radius_row,
    });

    struct assets_tex tex = {0};
    struct assets_info info = {0};
    struct assets_db *db = session_assets_db();
    if (db && t->asset) {
        tex = assets_db_thumb_get(db, t->asset, 0U);
        (void) assets_db_info(db, t->asset, &info);
    }

    struct rect inner = ui_rect_inset(r, make_dim(1, 1));
    if (inner.w > 0 && inner.h > 0) {
        ui_widget_render_preview(l + 1, l + 2, (struct ui_preview_render_opts) {
            .box = inner,
            .tex = tex.tex,
            .uv = tex.uv,
            .src = { info.w ? info.w : tex.w, info.h ? info.h : tex.h },
            .checker = { .on = true, .sz = 5 },
            .placeholder = {
                .icon = icon_stamp,
                .px = ui_icon_sm,
                .fg = ui_st.fg.muted,
            },
        });
    }
    render_layer_pop();
}

static const struct ui_widget_ops editor_palette_thumb_ops = {
    .measure = editor_palette_thumb_measure,
    .render = editor_palette_thumb_render,
};

static struct editor_palette_thumb editor_palette_thumb_make(asset_id aid)
{
    struct editor_palette_thumb t = {
        .w = make_ui_widget(make_dim(editor_palette_thumb_px, editor_palette_thumb_px)),
        .asset = aid,
    };
    t.w.ops = &editor_palette_thumb_ops;
    return t;
}

static void editor_palette_free_rows(editor_palette_row_arr *rows)
{
    for (size_t i = 0; i < rows->len; ++i) {
        struct editor_palette_row *r = rows->v[i];
        ui_widget_free(&r->thumb.w);
        ui_label_free(&r->name);
        ui_slider_free(&r->weight);
        ui_button_free(&r->del);
        mem_free(r);
    }
    arr_free(rows);
}

static struct str editor_palette_entry_label(
        struct assets_db *db, const struct map_scatter_entry *se)
{
    if (!strbuf_empty(&se->asset.uri))
        return editor_resolve_asset_label(db, &se->asset, nullptr);

    struct assets_info info = {0};
    if (db && se->asset.asset_id && assets_db_info(db, se->asset.asset_id, &info) && info.name.len)
        return info.name;
    return str_lit("Asset");
}

static struct editor_palette_row *editor_palette_row_make(
        struct editor_palette_ui *p,
        struct assets_db *db,
        const struct map_scatter_entry *se,
        size_t ix,
        struct editor_palette_sync_opts opts)
{
    const char *pfx = p->id_pfx ? p->id_pfx : "";
    struct editor_palette_row *r = mem_alloc_t(r);
    r->ix = ix;
    snprintf(r->id.weight, sizeof(r->id.weight), "%sweight_%zu", pfx, ix);
    snprintf(r->id.del, sizeof(r->id.del), "%sdel_%zu", pfx, ix);

    r->thumb = editor_palette_thumb_make(editor_ref_aid(&se->asset));
    struct str label = editor_palette_entry_label(db, se);
    r->name = ui_label(
            .str = editor_ui_str_copy(label),
            .variant = ui_label_small);

    if (opts.show_weights) {
        r->weight = ui_slider(
                .value = locus_bound(se->weight, 0.0, 10.0),
                .min = 0.0, .max = 10.0, .step = 0.1, .precision = 1,
                .id = r->id.weight, .tooltip = "Relative scatter weight");
        ui_widget_disabled(&r->weight, !opts.enabled || opts.picking);
    }

    r->del = ui_button(
            .icon = icon_close, .variant = ui_btn_ghost,
            .id = r->id.del, .tooltip = "Remove from palette");
    ui_widget_disabled(&r->del, !opts.enabled || opts.picking);
    return r;
}


// -----------------------------------------------------------------------------
// palette public module-private interface
// -----------------------------------------------------------------------------

void editor_palette_ui_init(
        struct editor_palette_ui *p, const char *empty_text, const char *id_pfx)
{
    assert(p);
    *p = (struct editor_palette_ui) {
        .scroll = ui_scroll_new(ui_scroll_vert),
        .id_pfx = id_pfx ? id_pfx : "",
    };
    snprintf(p->empty_id, sizeof(p->empty_id), "%sempty", p->id_pfx);
    p->empty = ui_label(
            .text = empty_text ? empty_text : "",
            .variant = ui_label_muted,
            .id = p->empty_id);
}

void editor_palette_ui_build_well(
        struct editor_palette_ui *p, bool hidden, ui_node *out_handle)
{
    assert(p && out_handle);
    ui_col(.w = ui_grow(1),
           .h = ui_len_clamp(ui_fit(), 0, editor_palette_well_max_h),
           .gap = ui_gap_xs, .pad = make_dim(4, 4),
           .bg = ui_st.bg.well, .border = ui_st.border.base,
           .radius = ui_radius_ctrl, .scroll = &p->scroll,
           .hidden = hidden, .handle = out_handle) {}
}

void editor_palette_ui_clear(
        struct editor_palette_ui *p, struct ui_layout_tree *tree, ui_node container)
{
    assert(p);
    if (tree && container != ui_node_nil) {
        ui_layout_rebuild(tree, container) {}
    }
    editor_palette_free_rows(&p->rows);
    strbuf_clear(&p->sig);
}

void editor_palette_ui_free(
        struct editor_palette_ui *p, struct ui_layout_tree *tree, ui_node container)
{
    if (!p) return;
    editor_palette_ui_clear(p, tree, container);
    if (tree && container != ui_node_nil && container < tree->nodes.len &&
        tree->nodes.v[container].ref.scroll == &p->scroll)
    {
        tree->nodes.v[container].ref.scroll = nullptr;
    }
    if (ui_widget_valid(&p->scroll.w)) ui_scroll_free(&p->scroll);
    ui_label_free(&p->empty);
    strbuf_free(&p->sig);
}

void editor_palette_ui_sync(
        struct editor_palette_ui *p,
        struct ui_layout_tree *tree,
        ui_node container,
        const struct map_scatter_entry *entries,
        size_t len,
        struct editor_palette_sync_opts opts)
{
    assert(p && tree && container != ui_node_nil);

    if (opts.owner_id != p->last_owner_id) {
        p->last_owner_id = opts.owner_id;
        ui_scroll_to(&p->scroll, 0, 0);
    }

    if (!len || !entries) {
        if (!opts.show_empty) {
            editor_palette_ui_clear(p, tree, container);
            return;
        }
        if (!str_eq(strbuf_str(&p->sig), str_lit("empty"))) {
            editor_palette_row_arr old = p->rows;
            p->rows = (editor_palette_row_arr) {0};
            ui_layout_rebuild(tree, container) {
                ui_item(&p->empty, .w = ui_grow(1));
            }
            editor_palette_free_rows(&old);
            strbuf_set_cstr(&p->sig, "empty");
        }
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf sig = {0};
    strbuf_fmt(&sig, "id=%llx:e=%d:p=%d:w=%d",
            (unsigned long long) opts.owner_id,
            (int) opts.enabled,
            (int) opts.picking,
            (int) opts.show_weights);
    for (size_t i = 0; i < len; ++i) {
        strbuf_fmt(&sig, "|%llx:%.*s",
                (unsigned long long) editor_ref_aid(&entries[i].asset),
                str_fmt(strbuf_str(&entries[i].asset.uri)));
    }

    if (str_eq(strbuf_str(&sig), strbuf_str(&p->sig))) {
        if (!opts.show_weights) return;
        for (size_t i = 0; i < p->rows.len && i < len; ++i) {
            if (!ui_capture_is(&p->rows.v[i]->weight.w)) {
                ui_slider_set(&p->rows.v[i]->weight, locus_bound(entries[i].weight, 0.0, 10.0));
            }
        }
        return;
    }

    struct assets_db *db = session_assets_db();
    editor_palette_row_arr old = p->rows;
    p->rows = (editor_palette_row_arr) {0};
    arr_reserve(&p->rows, len);

    ui_layout_rebuild(tree, container) {
        for (size_t i = 0; i < len; ++i) {
            struct editor_palette_row *r =
                editor_palette_row_make(p, db, &entries[i], i, opts);
            arr_push(&p->rows, r);
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&r->thumb);
                ui_item(&r->name, .w = ui_grow(1));
                if (opts.show_weights) ui_item(&r->weight, .w = ui_px(52));
                ui_item(&r->del);
            }
        }
    }
    editor_palette_free_rows(&old);
    strbuf_set(&p->sig, strbuf_str(&sig));
}

struct editor_palette_ev editor_palette_ui_event(struct editor_palette_ui *p)
{
    struct editor_palette_ev ev = {
        .weight = { .ix = SIZE_MAX },
        .remove_ix = SIZE_MAX,
    };
    if (!p) return ev;

    for (size_t i = 0; i < p->rows.len; ++i) {
        struct editor_palette_row *r = p->rows.v[i];
        if (ui_widget_valid(&r->weight.w)) {
            enum ui_slider_ev wev = ui_slider_poll(&r->weight);
            if (wev & ui_slider_ev_changed) {
                ev.weight.ix = r->ix;
                ev.weight.val = ui_slider_value(&r->weight);
                ev.weight.changed = true;
            }
            if (wev & ui_slider_ev_done)
                ev.weight.done = true;
        }
        if (ui_button_event(&r->del))
            ev.remove_ix = r->ix;
    }
    return ev;
}


// -----------------------------------------------------------------------------
// shared scatter / variation parameter controls
// -----------------------------------------------------------------------------

void editor_scatter_ui_init(struct editor_scatter_ui *s, const char *id_pfx)
{
    assert(s);
    const char *pfx = id_pfx ? id_pfx : "";
    *s = (struct editor_scatter_ui) { .nodes = { .custom_color = ui_node_nil } };

    snprintf(s->id.scale.min,    sizeof(s->id.scale.min),    "%sscale_min",    pfx);
    snprintf(s->id.scale.max,    sizeof(s->id.scale.max),    "%sscale_max",    pfx);
    snprintf(s->id.rot.min,      sizeof(s->id.rot.min),      "%srot_min",      pfx);
    snprintf(s->id.rot.max,      sizeof(s->id.rot.max),      "%srot_max",      pfx);
    snprintf(s->id.flip.h,       sizeof(s->id.flip.h),       "%sflip_h",       pfx);
    snprintf(s->id.flip.v,       sizeof(s->id.flip.v),       "%sflip_v",       pfx);
    snprintf(s->id.tint,         sizeof(s->id.tint),         "%stint",         pfx);
    snprintf(s->id.custom_color, sizeof(s->id.custom_color), "%scustom_color", pfx);

    s->scale.min = ui_slider(
            .value = 0.85, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x", .id = s->id.scale.min);
    s->scale.max = ui_slider(
            .value = 1.15, .min = 0.1, .max = 8.0, .step = 0.05,
            .precision = 2, .log = true, .unit = "x", .id = s->id.scale.max);
    s->rot.min = ui_slider(
            .value = -180.0, .min = -180.0, .max = 180.0, .step = 15.0,
            .precision = 0, .unit = "\xc2\xb0", .id = s->id.rot.min);
    s->rot.max = ui_slider(
            .value = 180.0, .min = -180.0, .max = 180.0, .step = 15.0,
            .precision = 0, .unit = "\xc2\xb0", .id = s->id.rot.max);
    s->flip.h = ui_button(
            .icon = icon_flip_h, .variant = ui_btn_toolbar,
            .toggle = true, .id = s->id.flip.h, .tooltip = "Randomly flip horizontally");
    s->flip.v = ui_button(
            .icon = icon_flip_v, .variant = ui_btn_toolbar,
            .toggle = true, .id = s->id.flip.v, .tooltip = "Randomly flip vertically");
    s->tint = ui_color(
            .value = rgba_white(), .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = s->id.tint);
    s->custom_color = ui_color(
            .value = rgba_nil(), .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = s->id.custom_color);
}

void editor_build_flip_row(struct ui_button *flip_h, struct ui_button *flip_v)
{
    assert(flip_h && flip_v);
    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
        ui_text("Flip", .variant = ui_label_small);
        ui_spacer();
        ui_row(.gap = ui_gap_xs, .pad = make_dim(2, 2), .align = ui_align_center,
               .bg = ui_st.bg.well, .border = ui_st.border.base,
               .radius = ui_radius_ctrl)
        {
            ui_item(flip_h);
            ui_item(flip_v);
        }
    }
}

void editor_scatter_ui_build(struct editor_scatter_ui *s, unit lbl_w)
{
    assert(s);
    ui_form(lbl_w, .gap_y = ui_gap_xs) {
        ui_field("Scale Min", &s->scale.min);
        ui_field("Scale Max", &s->scale.max);
        ui_field("Angle Min", &s->rot.min);
        ui_field("Angle Max", &s->rot.max);
    }
    editor_build_flip_row(&s->flip.h, &s->flip.v);
    ui_form(lbl_w, .gap_y = ui_gap_xs) {
        ui_field("Tint", &s->tint);
    }
    ui_form(lbl_w, .gap_y = ui_gap_xs, .hidden = true, .handle = &s->nodes.custom_color) {
        ui_field("Custom Color", &s->custom_color);
    }
}

static double editor_scatter_rad_to_deg(double rad)
{
    return locus_bound(rad * (180.0 / M_PI), -180.0, 180.0);
}

static double editor_scatter_deg_to_rad(double deg)
{
    return locus_bound(deg, -180.0, 180.0) * (M_PI / 180.0);
}

void editor_scatter_ui_sync(
        struct editor_scatter_ui *s,
        struct ui_layout_tree *tree,
        struct editor_scatter_vals vals,
        bool enabled,
        bool show_custom_color)
{
    assert(s && tree);
    bool dis = !enabled;
    ui_widget_disabled(&s->scale.min, dis);
    ui_widget_disabled(&s->scale.max, dis);
    ui_widget_disabled(&s->rot.min, dis);
    ui_widget_disabled(&s->rot.max, dis);
    ui_widget_disabled(&s->flip.h, dis);
    ui_widget_disabled(&s->flip.v, dis);
    ui_widget_disabled(&s->tint, dis);
    ui_widget_disabled(&s->custom_color, dis);

    if (!ui_capture_is(&s->scale.min.w))
        ui_slider_set(&s->scale.min, locus_bound(vals.scale.min, 0.1, 8.0));
    if (!ui_capture_is(&s->scale.max.w))
        ui_slider_set(&s->scale.max, locus_bound(vals.scale.max, 0.1, 8.0));
    if (!ui_capture_is(&s->rot.min.w))
        ui_slider_set(&s->rot.min, editor_scatter_rad_to_deg(vals.rot.min));
    if (!ui_capture_is(&s->rot.max.w))
        ui_slider_set(&s->rot.max, editor_scatter_rad_to_deg(vals.rot.max));
    ui_button_set_checked(&s->flip.h, vals.flip.h);
    ui_button_set_checked(&s->flip.v, vals.flip.v);
    if (!ui_color_is_open(&s->tint))
        ui_color_set(&s->tint, vals.tint);
    if (!ui_color_is_open(&s->custom_color))
        ui_color_set(&s->custom_color, vals.custom_color);
    if (s->nodes.custom_color != ui_node_nil)
        ui_node_visible(tree, s->nodes.custom_color, show_custom_color);
}

struct editor_scatter_ev editor_scatter_ui_event(
        struct editor_scatter_ui *s, struct editor_scatter_vals *vals)
{
    assert(s && vals);
    struct editor_scatter_ev out = {0};

    struct
    {
        struct ui_slider *sl;
        double *dst, *other;
        bool is_min, is_deg;
        enum editor_scatter_field field;
    } sliders[] = {
        { &s->scale.min, &vals->scale.min, &vals->scale.max, true,  false, editor_scatter_field_scale_min },
        { &s->scale.max, &vals->scale.max, &vals->scale.min, false, false, editor_scatter_field_scale_max },
        { &s->rot.min,   &vals->rot.min,   &vals->rot.max,   true,  true,  editor_scatter_field_rot_min   },
        { &s->rot.max,   &vals->rot.max,   &vals->rot.min,   false, true,  editor_scatter_field_rot_max   },
    };
    for (size_t i = 0; i < array_len(sliders); ++i) {
        enum ui_slider_ev ev = ui_slider_poll(sliders[i].sl);
        if (ev & ui_slider_ev_changed) {
            double v = ui_slider_value(sliders[i].sl);
            *sliders[i].dst = sliders[i].is_deg ? editor_scatter_deg_to_rad(v) : v;
            if (sliders[i].is_min && *sliders[i].other < *sliders[i].dst)
                *sliders[i].other = *sliders[i].dst;
            if (!sliders[i].is_min && *sliders[i].other > *sliders[i].dst)
                *sliders[i].other = *sliders[i].dst;
            out.field = sliders[i].field;
            out.changed = true;
        }
        if (ev & ui_slider_ev_done) out.done = true;
    }

    if (ui_button_event(&s->flip.h)) {
        vals->flip.h = ui_button_checked(&s->flip.h);
        out.field = editor_scatter_field_flip_h;
        out.changed = true;
    }
    if (ui_button_event(&s->flip.v)) {
        vals->flip.v = ui_button_checked(&s->flip.v);
        out.field = editor_scatter_field_flip_v;
        out.changed = true;
    }

    enum ui_color_ev tev = ui_color_poll(&s->tint);
    if (tev & ui_color_ev_changed) {
        vals->tint = ui_color_value(&s->tint);
        out.field = editor_scatter_field_tint;
        out.changed = true;
    }
    if (tev & ui_color_ev_done) out.done = true;

    enum ui_color_ev cev = ui_color_poll(&s->custom_color);
    if (cev & ui_color_ev_changed) {
        vals->custom_color = ui_color_value(&s->custom_color);
        out.field = editor_scatter_field_custom_color;
        out.changed = true;
    }
    if (cev & ui_color_ev_done) out.done = true;

    return out;
}
