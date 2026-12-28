/* text.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & state
// -----------------------------------------------------------------------------


enum text_ckey : uint64_t
{
    text_ckey_content = hist_ckey(session_ckey_ns_text, 100),
    text_ckey_size,
    text_ckey_angle,
    text_ckey_color,
    text_ckey_halo_color,
    text_ckey_halo_width,
    text_ckey_box_fill,
    text_ckey_box_border,
    text_ckey_box_border_w,
    text_ckey_box_pad,
    text_ckey_box_radius,
};

enum text_patch_field : uint8_t
{
    text_field_content = 0,
    text_field_family_style,
    text_field_size,
    text_field_angle,
    text_field_align,
    text_field_color,
    text_field_halo_on,
    text_field_halo_color,
    text_field_halo_width,
    text_field_box_on,
    text_field_box_fill,
    text_field_box_border,
    text_field_box_border_w,
    text_field_box_pad,
    text_field_box_radius,
};

struct text_tool
{
    struct ui_layout_tree layout;
    struct map_text defaults;

    struct
    {
        uint64_t fam_sig;
        size_t fam_ix;
        struct strbuf style_fam;
    } font_cache;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    struct
    {
        ui_node halo_opts, box_opts, nonprint;
    } nodes;

    struct
    {
        struct ui_input content;
        struct ui_dropdown family, style;
        struct ui_button bold, italic;
        struct ui_slider size, angle;
        struct { struct ui_button left, center, right; } align;
        struct ui_color color;
        struct
        {
            struct ui_checkbox on;
            struct ui_color color;
            struct ui_slider width;
        } halo;
        struct
        {
            struct ui_checkbox on;
            struct ui_color fill;
            struct { struct ui_color color; struct ui_slider width; } border;
            struct ui_slider pad, radius;
        } box;
        struct ui_label nonprint;
    } ui;
};


// -----------------------------------------------------------------------------
// font discovery & dropdown population
// -----------------------------------------------------------------------------

static uint64_t text_tool_font_sig(void)
{
    font_sys_ensure();
    size_t n = font_sys_family_count();
    uint64_t h = hash_init();
    for (size_t i = 0; i < n; ++i) {
        struct font_family_info info = {0};
        if (!font_sys_family_at(i, &info)) continue;
        h = str_hash_seed(h, info.name);
        uint64_t sc = (uint64_t) info.style_count;
        h = hash_bytes(h, &sc, sizeof(sc));
    }
    return h ? h : 1ULL;
}

static size_t text_tool_find_family_ix(struct str name)
{
    size_t n = font_sys_family_count();
    for (size_t i = 0; i < n; ++i) {
        struct font_family_info info = {0};
        if (font_sys_family_at(i, &info) && str_eq_ci(info.name, name))
            return i;
    }
    return n ? 0 : SIZE_MAX;
}

static void text_tool_ensure_families(struct text_tool *tt)
{
    if (ui_menu_is_open(&tt->ui.family)) return;
    uint64_t sig = text_tool_font_sig();
    if (sig == tt->font_cache.fam_sig) return;

    tt->font_cache.fam_sig = sig;
    tt->font_cache.fam_ix = SIZE_MAX;
    strbuf_clear(&tt->font_cache.style_fam);

    ui_dropdown_clear(&tt->ui.family);
    size_t n = font_sys_family_count();
    for (size_t i = 0; i < n; ++i) {
        struct font_family_info info = {0};
        if (!font_sys_family_at(i, &info)) continue;
        ui_dropdown_add(&tt->ui.family, (struct ui_dropdown_item) {
            .id = (uint64_t) i + 1U,
            .str = info.name,
        });
    }
}

static struct str text_tool_style_query(bool bold, bool italic)
{
    if (bold && italic) return str_lit("Bold Italic");
    if (bold) return str_lit("Bold");
    if (italic) return str_lit("Italic");
    return str_nil();
}

static void text_tool_sync_font_controls(
        struct text_tool *tt, const struct map_text *src, bool locked)
{
    text_tool_ensure_families(tt);
    size_t fam_ix = text_tool_find_family_ix(strbuf_str(&src->font.family));
    if (fam_ix == SIZE_MAX) {
        ui_dropdown_clear(&tt->ui.style);
        ui_widget_disabled(&tt->ui.family, true);
        ui_widget_disabled(&tt->ui.style, true);
        ui_widget_disabled(&tt->ui.bold, true);
        ui_widget_disabled(&tt->ui.italic, true);
        return;
    }

    ui_widget_disabled(&tt->ui.family, locked);
    (void) ui_dropdown_select(&tt->ui.family, (uint64_t) fam_ix + 1U);

    struct font_family_info fam = {0};
    (void) font_sys_family_at(fam_ix, &fam);
    if (!ui_menu_is_open(&tt->ui.style) &&
        (tt->font_cache.fam_ix != fam_ix ||
         !str_eq_ci(strbuf_str(&tt->font_cache.style_fam), fam.name)))
    {
        tt->font_cache.fam_ix = fam_ix;
        strbuf_set(&tt->font_cache.style_fam, fam.name);
        ui_dropdown_clear(&tt->ui.style);
        for (size_t i = 0; i < fam.style_count; ++i) {
            struct font_style_info st = {0};
            if (!font_sys_style_at(fam_ix, i, &st)) continue;
            ui_dropdown_add(&tt->ui.style, (struct ui_dropdown_item) {
                .id = (uint64_t) i + 1U,
                .str = st.name,
            });
        }
    }

    bool has_bold = false, has_italic = false;
    for (size_t i = 0; i < fam.style_count; ++i) {
        struct font_style_info st = {0};
        if (!font_sys_style_at(fam_ix, i, &st)) continue;
        has_bold |= st.bold;
        has_italic |= st.italic;
    }

    size_t st_ix = font_sys_pick_style_ix(fam_ix, strbuf_str(&src->font.style), true);
    struct font_style_info cur_st = {0};
    if (st_ix != SIZE_MAX) {
        (void) ui_dropdown_select(&tt->ui.style, (uint64_t) st_ix + 1U);
        (void) font_sys_style_at(fam_ix, st_ix, &cur_st);
    }

    ui_widget_disabled(&tt->ui.style, locked || fam.style_count == 0);
    ui_button_set_checked(&tt->ui.bold, cur_st.bold);
    ui_button_set_checked(&tt->ui.italic, cur_st.italic);
    ui_widget_disabled(&tt->ui.bold, locked || !has_bold);
    ui_widget_disabled(&tt->ui.italic, locked || !has_italic);
}


// -----------------------------------------------------------------------------
// patch & commit helpers
// -----------------------------------------------------------------------------

static enum map_text_align text_tool_ui_align(const struct text_tool *tt)
{
    if (ui_button_checked(&tt->ui.align.center)) return map_text_align_center;
    if (ui_button_checked(&tt->ui.align.right)) return map_text_align_right;
    return map_text_align_left;
}

static void text_tool_patch_struct(
        struct map_text *dst, enum text_patch_field field,
        const struct text_tool *tt, struct str opt_family, struct str opt_style)
{
    switch (field)
    {
    case text_field_content: {
        strbuf_set(&dst->text, strbuf_str(&tt->ui.content.buf));
        dst->cached_dim = (typeof(dst->cached_dim)) {0};
        break;
    }
    case text_field_family_style: {
        if (opt_family.len) strbuf_set(&dst->font.family, opt_family);
        if (opt_style.len) strbuf_set(&dst->font.style, opt_style);
        dst->cached_dim = (typeof(dst->cached_dim)) {0};
        break;
    }
    case text_field_size: {
        dst->font.size = ui_slider_value(&tt->ui.size);
        dst->cached_dim = (typeof(dst->cached_dim)) {0};
        break;
    }
    case text_field_angle: {
        double deg = ui_slider_value(&tt->ui.angle);
        dst->angle = editor_deg_to_rad(deg >= 360.0 ? 0.0 : deg);
        break;
    }
    case text_field_align:        { dst->font.align = text_tool_ui_align(tt); break; }
    case text_field_color:        { dst->color = ui_color_value(&tt->ui.color); break; }
    case text_field_halo_on:      { dst->halo.enabled = ui_checkbox_checked(&tt->ui.halo.on); break; }
    case text_field_halo_color:   { dst->halo.color = ui_color_value(&tt->ui.halo.color); break; }
    case text_field_halo_width:   { dst->halo.width = ui_slider_value(&tt->ui.halo.width); break; }
    case text_field_box_on:       { dst->box.enabled = ui_checkbox_checked(&tt->ui.box.on); break; }
    case text_field_box_fill:     { dst->box.fill = ui_color_value(&tt->ui.box.fill); break; }
    case text_field_box_border:   { dst->box.border = ui_color_value(&tt->ui.box.border.color); break; }
    case text_field_box_border_w: { dst->box.border_w = ui_slider_value(&tt->ui.box.border.width); break; }
    case text_field_box_pad:      { dst->box.padding = ui_slider_value(&tt->ui.box.pad); break; }
    case text_field_box_radius:   { dst->box.radius = ui_slider_value(&tt->ui.box.radius); break; }
    }
}

static void text_tool_apply_field(
        struct text_tool *tt, enum text_patch_field field,
        struct str label, uint64_t ckey, struct str opt_family, struct str opt_style)
{
    if (!tt->inspect.active) {
        if (field != text_field_content)
            text_tool_patch_struct(&tt->defaults, field, tt, opt_family, opt_style);
        if (!editor_text_editing()) return;

        const struct map *m = session_map();
        map_id edit_id = editor_text_edit_entity();
        if (!m || !editor_entity_unlocked(m, edit_id)) return;
        const struct map_text *cur = map_text_get_c(m, edit_id);
        if (!cur) return;

        locus_cleanup(map_text_free) struct map_text next = map_text_clone(cur);
        text_tool_patch_struct(&next, field, tt, opt_family, opt_style);
        (void) session_set_texts_props(&edit_id, 1, &next, label, ckey);
        return;
    }

    const struct map *m = session_map();
    if (!m || !tt->inspect.ids.len) return;

    locus_cleanup(arr_cleanup) map_id_arr valid = {0};
    locus_cleanup(arr_cleanup) map_text_arr vals = {0};
    for (size_t i = 0; i < tt->inspect.ids.len; ++i) {
        if (!editor_entity_unlocked(m, tt->inspect.ids.v[i])) continue;
        const struct map_text *cur = map_text_get_c(m, tt->inspect.ids.v[i]);
        if (!cur) continue;
        struct map_text next = map_text_clone(cur);
        text_tool_patch_struct(&next, field, tt, opt_family, opt_style);
        arr_push(&valid, tt->inspect.ids.v[i]);
        arr_push(&vals, next);
    }
    if (valid.len)
        (void) session_set_texts_props(valid.v, valid.len, vals.v, label, ckey);
    for (size_t i = 0; i < vals.len; ++i) map_text_free(&vals.v[i]);
}


// -----------------------------------------------------------------------------
// sync
// -----------------------------------------------------------------------------

static bool text_tool_target_nonprint(const struct text_tool *tt, const struct map *m)
{
    if (!m) return false;
    if (!tt->inspect.active) {
        const struct map_layer *lyr = map_active_layer((struct map *) m);
        return lyr && !lyr->printable;
    }
    for (size_t i = 0; i < tt->inspect.ids.len; ++i) {
        const struct map_text *t = map_text_get_c(m, tt->inspect.ids.v[i]);
        if (!t) continue;
        const struct map_layer *lyr = map_layer_c(m, t->layer_id, nullptr);
        if (lyr && !lyr->printable) return true;
    }
    return false;
}

static void text_tool_sync(void *ctx, uint32_t)
{
    struct text_tool *tt = ctx;
    const struct map *m = session_map();

    map_id edit_id = editor_text_editing() ? editor_text_edit_entity() : map_id_nil;
    const struct map_text *src = &tt->defaults;
    if (tt->inspect.active && m) {
        for (size_t i = 0; i < tt->inspect.ids.len; ++i) {
            const struct map_text *t = map_text_get_c(m, tt->inspect.ids.v[i]);
            if (t) { src = t; break; }
        }
    }
    else if (edit_id != map_id_nil && m) {
        const struct map_text *t = map_text_get_c(m, edit_id);
        if (t) src = t;
    }

    bool locked = tt->inspect.active &&
        !editor_any_unlocked(m, tt->inspect.ids.v, tt->inspect.ids.len);

    struct str content_str = (edit_id != map_id_nil && edit_id == src->id)
        ? editor_text_edit_draft()
        : strbuf_str(&src->text);
    bool multiline = str_has_char(content_str, '\n');
    if (multiline) {
        (void) ui_input_sync_cstr(&tt->ui.content, "(Multiline)");
        tt->ui.content.w.tooltip = ui_str_c("Multiline text \xe2\x80\x94 double-click on canvas to edit");
        ui_widget_disabled(&tt->ui.content, true);
    }
    else {
        (void) ui_input_sync(&tt->ui.content, content_str);
        tt->ui.content.w.tooltip = ui_str_nil();
        ui_widget_disabled(&tt->ui.content, locked);
    }

    text_tool_sync_font_controls(tt, src, locked);

    ui_widget_disabled(&tt->ui.size, locked);
    ui_widget_disabled(&tt->ui.angle, locked);
    ui_widget_disabled(&tt->ui.align.left, locked);
    ui_widget_disabled(&tt->ui.align.center, locked);
    ui_widget_disabled(&tt->ui.align.right, locked);
    ui_widget_disabled(&tt->ui.color, locked);
    ui_widget_disabled(&tt->ui.halo.on, locked);
    ui_widget_disabled(&tt->ui.halo.color, locked);
    ui_widget_disabled(&tt->ui.halo.width, locked);
    ui_widget_disabled(&tt->ui.box.on, locked);
    ui_widget_disabled(&tt->ui.box.fill, locked);
    ui_widget_disabled(&tt->ui.box.border.color, locked);
    ui_widget_disabled(&tt->ui.box.border.width, locked);
    ui_widget_disabled(&tt->ui.box.pad, locked);
    ui_widget_disabled(&tt->ui.box.radius, locked);

    ui_slider_set(&tt->ui.size, locus_bound(src->font.size, 0.1, 16.0));
    if (!ui_capture_is(&tt->ui.angle.w))
        ui_slider_set(&tt->ui.angle, editor_rad_to_deg(src->angle, true));

    ui_button_set_checked(&tt->ui.align.left, src->font.align == map_text_align_left);
    ui_button_set_checked(&tt->ui.align.center, src->font.align == map_text_align_center);
    ui_button_set_checked(&tt->ui.align.right, src->font.align == map_text_align_right);

    if (!ui_color_is_open(&tt->ui.color))
        ui_color_set(&tt->ui.color, src->color);

    ui_checkbox_set_checked(&tt->ui.halo.on, src->halo.enabled);
    if (!ui_color_is_open(&tt->ui.halo.color))
        ui_color_set(&tt->ui.halo.color, src->halo.color);
    ui_slider_set(&tt->ui.halo.width, locus_bound(src->halo.width, 0.0, 0.35));

    ui_checkbox_set_checked(&tt->ui.box.on, src->box.enabled);
    if (!ui_color_is_open(&tt->ui.box.fill))
        ui_color_set(&tt->ui.box.fill, src->box.fill);
    if (!ui_color_is_open(&tt->ui.box.border.color))
        ui_color_set(&tt->ui.box.border.color, src->box.border);
    ui_slider_set(&tt->ui.box.border.width, locus_bound(src->box.border_w, 0.0, 0.2));
    ui_slider_set(&tt->ui.box.pad, locus_bound(src->box.padding, 0.0, 1.0));
    ui_slider_set(&tt->ui.box.radius, locus_bound(src->box.radius, 0.0, 0.5));

    ui_node_visible(&tt->layout, tt->nodes.halo_opts, src->halo.enabled);
    ui_node_visible(&tt->layout, tt->nodes.box_opts, src->box.enabled);
    ui_node_visible(&tt->layout, tt->nodes.nonprint, text_tool_target_nonprint(tt, m));
    ui_layout_tree_dirty(&tt->layout);
}


// -----------------------------------------------------------------------------
// panel events
// -----------------------------------------------------------------------------

static void text_tool_handle_font_events(struct text_tool *tt)
{
    if (ui_dropdown_event(&tt->ui.family)) {
        uint64_t sel_id = ui_dropdown_selected(&tt->ui.family);
        if (sel_id > 0) {
            size_t fam_ix = (size_t) (sel_id - 1U);
            struct font_family_info fam = {0};
            if (font_sys_family_at(fam_ix, &fam)) {
                struct str q = text_tool_style_query(
                        ui_button_checked(&tt->ui.bold),
                        ui_button_checked(&tt->ui.italic));
                size_t st_ix = font_sys_pick_style_ix(fam_ix, q, true);
                struct font_style_info st = {0};
                struct str st_name = (st_ix != SIZE_MAX && font_sys_style_at(fam_ix, st_ix, &st))
                    ? st.name : str_lit("Regular");
                text_tool_apply_field(
                        tt, text_field_family_style, str_lit("Edit Font Family"),
                        0, fam.name, st_name);
                text_tool_sync(tt, 0);
            }
        }
    }

    if (ui_dropdown_event(&tt->ui.style)) {
        uint64_t fam_id = ui_dropdown_selected(&tt->ui.family);
        uint64_t st_id = ui_dropdown_selected(&tt->ui.style);
        if (fam_id > 0 && st_id > 0) {
            struct font_style_info st = {0};
            if (font_sys_style_at((size_t) (fam_id - 1U), (size_t) (st_id - 1U), &st)) {
                text_tool_apply_field(
                        tt, text_field_family_style, str_lit("Edit Font Style"),
                        0, str_nil(), st.name);
                text_tool_sync(tt, 0);
            }
        }
    }

    bool bold_ev = ui_button_event(&tt->ui.bold);
    bool ital_ev = ui_button_event(&tt->ui.italic);
    if (bold_ev || ital_ev) {
        uint64_t fam_id = ui_dropdown_selected(&tt->ui.family);
        if (fam_id > 0) {
            size_t fam_ix = (size_t) (fam_id - 1U);
            struct str q = text_tool_style_query(
                    ui_button_checked(&tt->ui.bold),
                    ui_button_checked(&tt->ui.italic));
            size_t st_ix = font_sys_pick_style_ix(fam_ix, q, bold_ev);
            struct font_style_info st = {0};
            if (st_ix != SIZE_MAX && font_sys_style_at(fam_ix, st_ix, &st)) {
                text_tool_apply_field(
                        tt, text_field_family_style, str_lit("Edit Font Style"),
                        0, str_nil(), st.name);
                text_tool_sync(tt, 0);
            }
        }
    }
}

static void text_poll_slider(
        struct text_tool *tt, struct ui_slider *sl,
        enum text_patch_field field, struct str label, uint64_t ckey)
{
    enum ui_slider_ev ev = ui_slider_poll(sl);
    if (ev & ui_slider_ev_changed)
        text_tool_apply_field(tt, field, label, ckey, str_nil(), str_nil());
    if (ev & ui_slider_ev_done) session_coalesce_break();
}

static void text_poll_color(
        struct text_tool *tt, struct ui_color *col,
        enum text_patch_field field, struct str label, uint64_t ckey)
{
    enum ui_color_ev ev = ui_color_poll(col);
    if (ev & ui_color_ev_changed)
        text_tool_apply_field(tt, field, label, ckey, str_nil(), str_nil());
    if (ev & ui_color_ev_done) session_coalesce_break();
}

static void text_tool_handle_style_events(struct text_tool *tt)
{
    text_poll_slider(tt, &tt->ui.size, text_field_size, str_lit("Edit Text Size"), text_ckey_size);
    text_poll_slider(tt, &tt->ui.angle, text_field_angle, str_lit("Edit Text Angle"), text_ckey_angle);

    bool al = ui_button_event(&tt->ui.align.left);
    bool ac = ui_button_event(&tt->ui.align.center);
    bool ar = ui_button_event(&tt->ui.align.right);
    if (al || ac || ar) {
        ui_button_set_checked(&tt->ui.align.left, al);
        ui_button_set_checked(&tt->ui.align.center, ac);
        ui_button_set_checked(&tt->ui.align.right, ar);
        text_tool_apply_field(
                tt, text_field_align, str_lit("Edit Text Align"),
                0, str_nil(), str_nil());
    }

    text_poll_color(tt, &tt->ui.color, text_field_color, str_lit("Edit Text Color"), text_ckey_color);
}

static void text_tool_handle_halo_box_events(struct text_tool *tt)
{
    if (ui_checkbox_event(&tt->ui.halo.on)) {
        text_tool_apply_field(
                tt, text_field_halo_on, str_lit("Toggle Text Halo"),
                0, str_nil(), str_nil());
        text_tool_sync(tt, 0);
    }

    text_poll_color(
            tt, &tt->ui.halo.color, text_field_halo_color,
            str_lit("Edit Halo Color"), text_ckey_halo_color);
    text_poll_slider(
            tt, &tt->ui.halo.width, text_field_halo_width,
            str_lit("Edit Halo Width"), text_ckey_halo_width);

    if (ui_checkbox_event(&tt->ui.box.on)) {
        text_tool_apply_field(
                tt, text_field_box_on, str_lit("Toggle Text Box"),
                0, str_nil(), str_nil());
        text_tool_sync(tt, 0);
    }

    text_poll_color(
            tt, &tt->ui.box.fill, text_field_box_fill,
            str_lit("Edit Box Fill"), text_ckey_box_fill);
    text_poll_color(
            tt, &tt->ui.box.border.color, text_field_box_border,
            str_lit("Edit Box Border"), text_ckey_box_border);
    text_poll_slider(
            tt, &tt->ui.box.border.width, text_field_box_border_w,
            str_lit("Edit Box Border Width"), text_ckey_box_border_w);
    text_poll_slider(
            tt, &tt->ui.box.pad, text_field_box_pad,
            str_lit("Edit Box Padding"), text_ckey_box_pad);
    text_poll_slider(
            tt, &tt->ui.box.radius, text_field_box_radius,
            str_lit("Edit Box Radius"), text_ckey_box_radius);
}

static bool text_tool_content_is_multiline(const struct text_tool *tt, map_id target_id)
{
    if (tt->ui.content.w.disabled) return true;
    const struct map *m = session_map();
    if (!m) return false;
    if (tt->inspect.active) {
        for (size_t i = 0; i < tt->inspect.ids.len; ++i) {
            const struct map_text *t = map_text_get_c(m, tt->inspect.ids.v[i]);
            if (t && str_has_char(strbuf_str(&t->text), '\n')) return true;
        }
        return false;
    }
    const struct map_text *cur = target_id ? map_text_get_c(m, target_id) : nullptr;
    return cur && str_has_char(strbuf_str(&cur->text), '\n');
}

static void text_tool_panel_event(void *ctx)
{
    struct text_tool *tt = ctx;

    enum ui_input_ev cev = ui_input_poll(&tt->ui.content);
    if (cev & ui_input_ev_changed) {
        map_id target_id = (tt->inspect.active && tt->inspect.ids.len == 1)
            ? tt->inspect.ids.v[0]
            : (editor_text_editing() ? editor_text_edit_entity() : map_id_nil);
        if (!text_tool_content_is_multiline(tt, target_id)) {
            text_tool_apply_field(
                    tt, text_field_content, str_lit("Edit Text"),
                    text_ckey_content, str_nil(), str_nil());
            if (target_id != map_id_nil) {
                editor_text_edit_sync_from_panel(
                        target_id, strbuf_str(&tt->ui.content.buf));
            }
        }
    }
    if (cev & (ui_input_ev_submitted | ui_input_ev_blurred))
        session_coalesce_break();
    if (cev & ui_input_ev_cancelled)
        text_tool_sync(tt, 0);

    text_tool_handle_font_events(tt);
    text_tool_handle_style_events(tt);
    text_tool_handle_halo_box_events(tt);
}


// -----------------------------------------------------------------------------
// canvas events
// -----------------------------------------------------------------------------

static map_id text_tool_pick_at(const struct map *m, struct pt world, double ppc)
{
    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl || !f64_is_pos(ppc)) return map_id_nil;
    double tol_w = 8.0 / ppc;

    for (size_t li = lvl->layers.len; li > 0; --li) {
        const struct map_layer *lyr = &lvl->layers.v[li - 1U];
        if (!lyr->visible || lyr->locked) continue;

        for (size_t ii = lyr->items.len; ii > 0; --ii) {
            map_id id = lyr->items.v[ii - 1U];
            if (map_id_kind(id) != map_kind_text) continue;
            const struct map_text *txt = map_text_get_c(m, id);
            if (txt && map_text_contains(txt, world, tol_w)) return id;
        }
    }
    return map_id_nil;
}

static void text_tool_canvas_event(void *ctx, struct rect area)
{
    struct text_tool *tt = ctx;
    const struct map *m = session_map();
    if (tt->inspect.active || !m) return;

    if (!ui_focus_is_text_input() && !ui_overlay_active()) {
        ev_foreach_key(ev) {
            if (ev->state == ev_state_down && ev->c == ev_key_escape &&
                !(ev->mods & ui_shortcut_mod_mask))
            {
                ev_consume_key(ev);
                chrome_workspace_set_tool(session_tool_select, false);
                return;
            }
        }
    }

    struct pos mp = ev_mouse_pos();
    if (ui_capture_any() || chrome_point_occluded(mp) || !rect_contains(area, mp))
        return;

    engine_set_cursor(engine_cursor_ibeam);

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        struct pt wp = editor_screen_to_world(mp);
        map_id hit = text_tool_pick_at(m, wp, editor_px_per_cell());
        if (hit != map_id_nil) {
            session_select_set(&hit, 1);
            editor_text_edit_begin(hit, false, true, wp);
            return;
        }

        const struct map_layer *lyr = map_active_layer((struct map *) m);
        if (!lyr || lyr->locked) { chrome_log(st_warn, "Active layer is locked"); return; }
        if (!lyr->visible) { chrome_log(st_warn, "Active layer is hidden"); return; }

        struct map_text txt = map_text_clone(&tt->defaults);
        txt.pos = editor_effective_snap() ? map_grid_snap(&m->grid, wp) : wp;
        txt.cached_dim = (typeof(txt.cached_dim)) {0};
        map_id new_id = session_add_text(lyr->id, &txt);
        map_text_free(&txt);
        if (new_id != map_id_nil) {
            session_select_set(&new_id, 1);
            editor_text_edit_begin(new_id, true, false, pt_nil());
        }
        return;
    }
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void text_tool_init_widgets(struct text_tool *tt, struct map_text def)
{
    tt->ui.content = ui_input(
            .placeholder = "Label text...", .max_len = map_text_max_bytes,
            .id = "text_content");
    tt->ui.family = ui_dropdown(.searchable = true, .id = "text_family");
    tt->ui.style = ui_dropdown(.id = "text_style");
    tt->ui.bold = ui_button(
            .text = "B", .toggle = true, .id = "text_bold", .tooltip = "Bold");
    tt->ui.italic = ui_button(
            .text = "I", .toggle = true, .id = "text_italic", .tooltip = "Italic");
    tt->ui.size = ui_slider(
            .value = def.font.size, .min = 0.1, .max = 16.0, .step = 0.05,
            .precision = 2, .log = true, .unit = " g", .id = "text_size");
    tt->ui.angle = ui_slider(
            .value = editor_rad_to_deg(def.angle, true), .min = 0.0, .max = 360.0,
            .step = 15.0, .precision = 0, .unit = "\xc2\xb0", .id = "text_angle");

    tt->ui.align.left = ui_button(
            .icon = icon_align_left, .toggle = true, .checked = true,
            .id = "text_align_left", .tooltip = "Align Left");
    tt->ui.align.center = ui_button(
            .icon = icon_align_center, .toggle = true,
            .id = "text_align_center", .tooltip = "Align Center");
    tt->ui.align.right = ui_button(
            .icon = icon_align_right, .toggle = true,
            .id = "text_align_right", .tooltip = "Align Right");
    tt->ui.color = ui_color(
            .value = def.color, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "text_color");

    tt->ui.halo.on = ui_checkbox(
            .text = "Halo", .checked = def.halo.enabled, .id = "text_halo");
    tt->ui.halo.color = ui_color(
            .value = def.halo.color, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "text_halo_color");
    tt->ui.halo.width = ui_slider(
            .value = def.halo.width, .min = 0.0, .max = 0.35, .step = 0.01,
            .precision = 2, .unit = " em", .id = "text_halo_width");

    tt->ui.box.on = ui_checkbox(
            .text = "Box", .checked = def.box.enabled, .id = "text_box");
    tt->ui.box.fill = ui_color(
            .value = def.box.fill, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "text_box_fill");
    tt->ui.box.border.color = ui_color(
            .value = def.box.border, .alpha = true, .show_hex = true,
            .palette = ui_color_palette_generic, .id = "text_box_border");
    tt->ui.box.border.width = ui_slider(
            .value = def.box.border_w, .min = 0.0, .max = 0.2, .step = 0.01,
            .precision = 2, .unit = " g", .id = "text_box_border_w");
    tt->ui.box.pad = ui_slider(
            .value = def.box.padding, .min = 0.0, .max = 1.0, .step = 0.05,
            .precision = 2, .unit = " em", .id = "text_box_pad");
    tt->ui.box.radius = ui_slider(
            .value = def.box.radius, .min = 0.0, .max = 0.5, .step = 0.02,
            .precision = 2, .unit = " g", .id = "text_box_radius");

    tt->ui.nonprint = ui_label(
            .text = "Non-print layer", .icon = icon_printer_off,
            .variant = ui_label_muted, .id = "text_nonprint");
}

static void text_tool_build_layout(struct text_tool *tt)
{
    ui_layout_tree_init(&tt->layout, nullptr);
    ui_layout_build_tree(&tt->layout) {
        ui_col(.gap = ui_gap_sm, .w = ui_grow(1)) {
            ui_form(editor_st.panel.lbl_w.text, .gap_y = ui_gap_xs) {
                ui_field("Text",   &tt->ui.content);
                ui_field("Family", &tt->ui.family);
                ui_field("Style",  &tt->ui.style);
            }
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                ui_item(&tt->ui.bold, .w = ui_px(28));
                ui_item(&tt->ui.italic, .w = ui_px(28));
                ui_spacer();
                ui_item(&tt->ui.align.left);
                ui_item(&tt->ui.align.center);
                ui_item(&tt->ui.align.right);
            }
            ui_form(editor_st.panel.lbl_w.text, .gap_y = ui_gap_xs) {
                ui_field("Size",  &tt->ui.size);
                ui_field("Angle", &tt->ui.angle);
                ui_field("Color", &tt->ui.color);
            }
            ui_rule();
            ui_item(&tt->ui.halo.on);
            ui_form(editor_st.panel.lbl_w.text, .gap_y = ui_gap_xs, .handle = &tt->nodes.halo_opts) {
                ui_field("Color", &tt->ui.halo.color);
                ui_field("Width", &tt->ui.halo.width);
            }
            ui_rule();
            ui_item(&tt->ui.box.on);
            ui_form(editor_st.panel.lbl_w.text, .gap_y = ui_gap_xs, .hidden = true,
                    .handle = &tt->nodes.box_opts)
            {
                ui_field("Fill",     &tt->ui.box.fill);
                ui_field("Border",   &tt->ui.box.border.color);
                ui_field("Border W", &tt->ui.box.border.width);
                ui_field("Pad",      &tt->ui.box.pad);
                ui_field("Radius",   &tt->ui.box.radius);
            }
            ui_row(.w = ui_grow(1), .hidden = true, .handle = &tt->nodes.nonprint) {
                ui_item(&tt->ui.nonprint, .w = ui_grow(1));
            }
        }
    }
}

static void *text_tool_init(enum session_tool)
{
    struct text_tool *tt = mem_alloc_t(tt);
    struct map_text def = map_text_default();

    *tt = (struct text_tool) {
        .defaults = def,
        .font_cache = { .fam_ix = SIZE_MAX },
        .nodes = {
            .halo_opts = ui_node_nil,
            .box_opts = ui_node_nil,
            .nonprint = ui_node_nil,
        },
    };
    text_tool_init_widgets(tt, def);
    text_tool_build_layout(tt);
    return tt;
}

static void text_tool_free(void *ctx)
{
    struct text_tool *tt = ctx;
    if (!tt) return;
    map_text_free(&tt->defaults);
    strbuf_free(&tt->font_cache.style_fam);
    arr_free(&tt->inspect.ids);
    ui_layout_free_widgets(&tt->layout);
    ui_layout_tree_free(&tt->layout);
    mem_free(tt);
}

static struct ui_layout_tree *text_tool_layout(void *ctx)
{
    return &((struct text_tool *) ctx)->layout;
}

static void text_tool_exit(void *)
{
    editor_text_edit_commit();
}

static void text_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct text_tool *tt = ctx;
    if (!ids || !len) {
        tt->inspect.active = false;
        arr_clear(&tt->inspect.ids);
        return;
    }
    tt->inspect.active = true;
    arr_clear(&tt->inspect.ids);
    arr_append(&tt->inspect.ids, ids, len);
}

const struct editor_tool_ops editor_text_tool_ops = {
    .topics = session_topic_selection
        | session_topic_entities
        | session_topic_layers
        | session_topic_levels,
    .init        = text_tool_init,
    .free        = text_tool_free,
    .exit        = text_tool_exit,
    .layout      = text_tool_layout,
    .sync        = text_tool_sync,
    .panel       = { .event = text_tool_panel_event },
    .canvas      = { .event = text_tool_canvas_event },
    .set_inspect = text_tool_set_inspect,
};
