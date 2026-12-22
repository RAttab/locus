/* preview.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & metadata formatting
// -----------------------------------------------------------------------------

constexpr sys_ts panels_assets_hover_delay = 200 * sys_msec;
constexpr unit panels_assets_preview_cap = 640;
constexpr unit panels_assets_preview_max_w_pct = 65;
constexpr unit panels_assets_preview_max_h_pct = 75;
constexpr unit panels_assets_preview_min_w = 240;
constexpr unit panels_assets_preview_min_art = 96;
constexpr unit panels_assets_preview_floor_art = 64;
constexpr unit panels_assets_preview_floor_card_w = 120;
constexpr unit panels_assets_preview_placeholder_px = 32;
constexpr struct dim panels_assets_preview_art_border = { 1, 1 };
constexpr size_t panels_assets_preview_tag_show = 6;
constexpr size_t panels_assets_preview_link_show = 3;

static void panels_assets_preview_meta_free(struct panels_assets_preview_meta *m)
{
    strbuf_free(&m->line.name);
    strbuf_free(&m->line.dim);
    strbuf_free(&m->line.pack);
    strbuf_free(&m->line.tags);
    strbuf_free(&m->line.links);
}

struct panels_assets_wall_art
{
    struct { struct assets_tex tex; uint32_t w, h; } body, cap;
    uint32_t total_w, total_h;
};

static bool panels_assets_resolve_wall_cap(
        const struct assets_db *db,
        const struct assets_info *info,
        struct panels_assets_wall_cap *out)
{
    if (!db || !info || info->kind != asset_kind_wall || (info->flags & asset_flag_wall_end))
        return false;

    struct assets_link links[panels_assets_link_cap] = {0};
    size_t n = assets_db_links(db, info->id, links, array_len(links));
    size_t check = locus_min(n, array_len(links));
    for (size_t i = 0; i < check; ++i) {
        if (links[i].kind != asset_link_wall_end) continue;
        struct assets_info tinfo = {0};
        if (!assets_db_info(db, links[i].target, &tinfo)) continue;
        if (out) *out = (struct panels_assets_wall_cap) {
            .id = links[i].target, .w = tinfo.w, .h = tinfo.h,
        };
        return true;
    }
    return false;
}

static bool panels_assets_wall_art_calc(
        uint32_t bw, uint32_t bh, struct assets_tex body_tex,
        uint32_t cw, uint32_t ch, struct assets_tex cap_tex,
        struct panels_assets_wall_art *out)
{
    bw = bw ? bw : body_tex.w;
    bh = bh ? bh : body_tex.h;
    cw = cw ? cw : cap_tex.w;
    ch = ch ? ch : cap_tex.h;
    if (!bw || !bh || !cw || !ch) return false;

    *out = (struct panels_assets_wall_art) {
        .body = { .tex = body_tex, .w = bw, .h = bh },
        .cap  = { .tex = cap_tex,  .w = cw, .h = ch },
        .total_w = (uint32_t) locus_min((uint64_t) bw + (uint64_t) cw, (uint64_t) UINT32_MAX),
        .total_h = locus_max(bh, ch),
    };
    return true;
}

static void panels_assets_render_wall_art(
        render_layer layer_bg,
        render_layer layer_fg,
        struct rect box,
        const struct panels_assets_wall_art *art,
        bool checker)
{
    ui_widget_render_preview(layer_bg, layer_fg, (struct ui_preview_render_opts) {
        .box = box,
        .checker = { .on = checker },
    });

    struct rect comp = ui_rect_fit_center(box, art->total_w, art->total_h);
    if (comp.w <= 0 || comp.h <= 0) return;

    double s = fmin((double) comp.w / (double) art->total_w,
                    (double) comp.h / (double) art->total_h);
    double cx = (double) comp.x + 0.5 * (double) comp.w;
    double cy = (double) comp.y + 0.5 * (double) comp.h;
    double body_w = (double) art->body.w * s;
    double body_h = (double) art->body.h * s;
    struct rect body_r = make_rect(
            (unit) llround(cx - 0.5 * body_w),
            (unit) llround(cy - 0.5 * body_h),
            locus_max((unit) llround(body_w), (unit) 1),
            locus_max((unit) llround(body_h), (unit) 1));
    struct uv buv = uv_is_nil(art->body.tex.uv) ? uv_top_down() : art->body.tex.uv;
    render_tex(layer_fg, art->body.tex.tex, body_r, (struct render_tex_opts) {
        .tint = rgba_white(),
        .uv = buv,
    });

    if (!art->cap.tex.tex) return;

    double cap_w = (double) art->cap.w * s;
    double cap_h = (double) art->cap.h * s;
    unit cap_pw = locus_max((unit) llround(cap_w), (unit) 1);
    unit cap_ph = locus_max((unit) llround(cap_h), (unit) 1);
    unit cap_y = (unit) llround(cy - 0.5 * cap_h);
    struct rect left_r = make_rect(
            (unit) llround(cx - 0.5 * body_w - 0.5 * cap_w), cap_y, cap_pw, cap_ph);
    struct rect right_r = make_rect(
            (unit) llround(cx + 0.5 * body_w - 0.5 * cap_w), cap_y, cap_pw, cap_ph);
    struct uv cuv = uv_is_nil(art->cap.tex.uv) ? uv_top_down() : art->cap.tex.uv;
    render_tex(layer_fg + 1, art->cap.tex.tex, left_r, (struct render_tex_opts) {
        .tint = rgba_white(),
        .uv = cuv,
        .angle = (float) M_PI,
        .flip_y = true,
    });
    render_tex(layer_fg + 1, art->cap.tex.tex, right_r, (struct render_tex_opts) {
        .tint = rgba_white(),
        .uv = cuv,
    });
}

static void panels_assets_preview_format_meta(
        const struct assets_info *info,
        struct panels_assets_preview_meta *m)
{
    m->kind = info->kind;
    m->w = info->w;
    m->h = info->h;
    m->end_cap = (typeof(m->end_cap)) {0};
    strbuf_set(&m->line.name, info->name);
    struct str kind_lbl = asset_kind_label(info->kind);
    strbuf_setf(&m->line.dim, "%.*s \xc2\xb7 %u \xc3\x97 %u px",
            str_fmt(kind_lbl), info->w, info->h);

    struct str pack = info->pack.name.len ? info->pack.name : info->pack.id;
    if (info->pack.author.len)
        strbuf_setf(&m->line.pack, "%.*s \xc2\xb7 %.*s", str_fmt(pack), str_fmt(info->pack.author));
    else
        strbuf_set(&m->line.pack, pack);

    struct assets_db *db = session_assets_db();
    (void) panels_assets_resolve_wall_cap(db, info, &m->end_cap);

    strbuf_clear(&m->line.tags);
    struct str tags[panels_assets_preview_tag_show] = {0};
    size_t n_tags = assets_db_asset_tags(db, info->id, tags, array_len(tags), nullptr);
    size_t show_tags = locus_min(n_tags, panels_assets_preview_tag_show);
    for (size_t i = 0; i < show_tags; ++i) {
        if (!strbuf_empty(&m->line.tags)) strbuf_append(&m->line.tags, str_lit(", "));
        strbuf_fmt(&m->line.tags, "#%.*s", str_fmt(tags[i]));
    }
    if (n_tags > show_tags)
        strbuf_fmt(&m->line.tags, " (+%zu)", n_tags - show_tags);

    strbuf_clear(&m->line.links);
    struct assets_link links[panels_assets_preview_link_show] = {0};
    size_t n_links = assets_db_links(db, info->id, links, array_len(links));
    size_t show_links = locus_min(n_links, panels_assets_preview_link_show);
    for (size_t i = 0; i < show_links; ++i) {
        struct assets_info tinfo = {0};
        if (!assets_db_info(db, links[i].target, &tinfo)) continue;
        if (strbuf_empty(&m->line.links)) strbuf_set_cstr(&m->line.links, "Links: ");
        else strbuf_append(&m->line.links, str_lit(", "));
        strbuf_append(&m->line.links, tinfo.name);
    }
    if (n_links > show_links && !strbuf_empty(&m->line.links))
        strbuf_fmt(&m->line.links, " (+%zu)", n_links - show_links);
}


// -----------------------------------------------------------------------------
// geometry & debounce state
// -----------------------------------------------------------------------------

static void panels_assets_preview_reset(struct panels_assets *ax)
{
    panels_assets_preview_meta_free(&ax->preview.meta.data);
    ax->preview = (typeof(ax->preview)) {0};
}

static struct rect panels_assets_preview_rect(const struct panels_assets *ax)
{
    if (!ax->preview.active || !ax->ui.panel->visible || ui_overlay_active())
        return rect_nil();
    return ax->preview.card_rect;
}

static unit panels_assets_preview_meta_h(const struct panels_assets_preview_meta *meta)
{
    unit h_name = font_metrics(ui_st.font.bold).line_h;
    unit h_small = font_metrics(ui_st.font.small).line_h;
    unit h_cap = font_metrics(ui_st.font.caption).line_h;

    unit h = ui_pad_panel.h * 2 + ui_gap_md
        + h_name + ui_gap_xs + h_small + ui_gap_xs + h_small;
    if (!strbuf_empty(&meta->line.tags))  h += ui_gap_xs + h_cap;
    if (!strbuf_empty(&meta->line.links)) h += ui_gap_xs + h_cap;
    return h;
}

static unit panels_assets_preview_cap_axis(unit avail, unit padded, unit frac_cap)
{
    unit floor_v = locus_min(panels_assets_preview_floor_art, avail);
    unit want = locus_min(panels_assets_preview_cap, locus_min(frac_cap, padded));
    return locus_bound(want, floor_v, avail);
}

static struct dim panels_assets_preview_art_cap(struct rect area, unit meta_h)
{
    unit avail_w = locus_max(area.w - ui_pad_panel.w * 2, (unit) 0);
    unit avail_h = locus_max(area.h - meta_h, (unit) 0);
    return make_dim(
            panels_assets_preview_cap_axis(avail_w, area.w - ui_pad_panel.w * 4,
                    (area.w * panels_assets_preview_max_w_pct) / 100),
            panels_assets_preview_cap_axis(avail_h, area.h - ui_pad_panel.h * 2 - meta_h,
                    (area.h * panels_assets_preview_max_h_pct) / 100));
}

static struct rect panels_assets_preview_calc_card(
        const struct panels_assets *ax,
        const struct assets_info *info,
        const struct panels_assets_preview_meta *meta,
        struct dim *art_box_out)
{
    struct rect area = engine_area();
    unit meta_h = panels_assets_preview_meta_h(meta);
    struct dim cap = panels_assets_preview_art_cap(area, meta_h);

    uint32_t src_w = info->w, src_h = info->h;
    struct panels_assets_wall_art wall = {0};
    if (meta->end_cap.id && panels_assets_wall_art_calc(
            meta->w, meta->h, ax->preview.tex,
            meta->end_cap.w, meta->end_cap.h, ax->preview.end_cap_tex, &wall))
    {
        src_w = wall.total_w;
        src_h = wall.total_h;
    }

    uint32_t fit_w = 0, fit_h = 0;
    if (cap.w > 0 && cap.h > 0)
        image_fit_size(src_w, src_h, (uint32_t) cap.w, (uint32_t) cap.h, &fit_w, &fit_h);

    unit box_w = locus_bound((unit) fit_w, locus_min(panels_assets_preview_min_art, cap.w), cap.w);
    unit box_h = locus_bound((unit) fit_h, locus_min(panels_assets_preview_min_art, cap.h), cap.h);
    unit max_card_w = locus_min(
            area.w, locus_max(area.w - ui_pad_panel.w * 2, panels_assets_preview_floor_card_w));
    unit card_w = locus_max(box_w, locus_min(panels_assets_preview_min_w, cap.w)) + ui_pad_panel.w * 2;
    card_w = locus_bound(card_w, (unit) 0, locus_max(max_card_w, (unit) 0));

    unit card_h = locus_bound(meta_h + box_h, (unit) 0, locus_max(area.h, (unit) 0));
    unit art_w = locus_max(card_w - ui_pad_panel.w * 2, (unit) 0);
    unit art_h = locus_min(box_h, locus_max(card_h - ui_pad_panel.h * 2, (unit) 0));
    *art_box_out = make_dim(art_w, art_h);

    struct rect panel_r = ax->ui.panel->w.r;
    struct rect tile_r = rect_is_nil(ax->preview.hover.rect) ? panel_r : ax->preview.hover.rect;
    struct rect anchor = make_rect(
            panel_r.x - ui_gap_sm, tile_r.y,
            panel_r.w + ui_gap_sm, tile_r.h);
    return ui_rect_clamp_popup(anchor, make_dim(card_w, card_h), area, false);
}

static void panels_assets_preview_update(struct panels_assets *ax)
{
    if (!ax->ui.panel->visible || ui_overlay_active() || ui_capture_any()) {
        panels_assets_preview_reset(ax);
        return;
    }

    struct rect tile_r = rect_nil();
    asset_id id = ui_tile_grid_hovered(&ax->ui.grid, &tile_r);
    if (!id || assets_db_result_pos(&ax->res, id) == SIZE_MAX) {
        panels_assets_preview_reset(ax);
        return;
    }

    struct assets_db *db = session_assets_db();
    if (ax->pick.active) {
        panels_assets_preview_reset(ax);
        struct assets_info info = {0};
        if (assets_db_info(db, id, &info)) {
            strbuf_setf(&ax->pick.hover_tip, "%.*s \xc2\xb7 %u \xc3\x97 %u px",
                    str_fmt(info.name), info.w, info.h);
            ui_tooltip_set(tile_r, ui_str_s(strbuf_str(&ax->pick.hover_tip)));
        }
        return;
    }

    sys_ts now = sys_now();
    if (id != ax->preview.hover.id) {
        ax->preview.hover.id = id;
        ax->preview.hover.rect = tile_r;
        ax->preview.hover.since = now;
        ax->preview.active = false;
        ax->preview.card_rect = rect_nil();
        engine_wake_at(u64_saturate_add(now, panels_assets_hover_delay));
        return;
    }

    ax->preview.hover.rect = tile_r;
    if (!ax->preview.active) {
        if (engine_wake_pending(ax->preview.hover.since, panels_assets_hover_delay, now))
            return;
        ax->preview.active = true;
    }

    struct assets_info info = {0};
    if (!assets_db_info(db, id, &info)) {
        panels_assets_preview_reset(ax);
        return;
    }

    uint32_t db_gen = assets_db_gen(db);
    if (ax->preview.meta.id != id || ax->preview.meta.gen != db_gen) {
        panels_assets_preview_format_meta(&info, &ax->preview.meta.data);
        ax->preview.meta.id = id;
        ax->preview.meta.gen = db_gen;
    }

    struct assets_tex tex = assets_db_preview_get(db, id);
    if (!tex.tex) tex = assets_db_thumb_get(db, id, ax->viewport_gen);
    ax->preview.tex = tex;

    ax->preview.end_cap_tex = (struct assets_tex) {0};
    if (ax->preview.meta.data.end_cap.id) {
        struct assets_tex ctex = assets_db_preview_get(db, ax->preview.meta.data.end_cap.id);
        if (!ctex.tex) ctex = assets_db_thumb_get(db, ax->preview.meta.data.end_cap.id, 0U);
        ax->preview.end_cap_tex = ctex;
    }

    ax->preview.card_rect = panels_assets_preview_calc_card(
            ax, &info, &ax->preview.meta.data, &ax->preview.art_dim);
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void panels_assets_preview_render_art(
        render_layer layer_bg,
        render_layer layer_fg,
        const struct panels_assets_preview_meta *meta,
        struct assets_tex tex,
        struct assets_tex cap_tex,
        struct rect art_box)
{
    render_rect(layer_bg, art_box, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    struct rect inner = ui_rect_inset(art_box, panels_assets_preview_art_border);
    struct panels_assets_wall_art wall = {0};
    if (tex.tex && meta->end_cap.id && panels_assets_wall_art_calc(
            meta->w, meta->h, tex, meta->end_cap.w, meta->end_cap.h, cap_tex, &wall))
    {
        panels_assets_render_wall_art(layer_bg + 1, layer_fg, inner, &wall, true);
        return;
    }

    ui_widget_render_preview(layer_bg + 1, layer_fg, (struct ui_preview_render_opts) {
        .box = inner,
        .tex = tex.tex,
        .uv = tex.uv,
        .src = { meta->w ? meta->w : tex.w, meta->h ? meta->h : tex.h },
        .checker = { .on = true },
        .placeholder = {
            .icon = chrome_asset_kind_icon(meta->kind),
            .px = panels_assets_preview_placeholder_px,
            .fg = ui_st.fg.muted,
        },
    });
}

static void panels_assets_preview_render(struct panels_assets *ax)
{
    struct rect card = panels_assets_preview_rect(ax);
    if (!ax->preview.hover.id || rect_is_nil(card)) return;

    struct dim art_dim = ax->preview.art_dim;
    const struct panels_assets_preview_meta *meta = &ax->preview.meta.data;

    render_layer_push_max();
    render_layer l = render_layer_push(5);

    render_rect(l, card, (struct render_rect_opts) {
        .fill = ui_st.bg.panel,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
        .radius = ui_radius_popup,
    });

    struct rect art_box = make_rect(
            card.x + ui_pad_panel.w, card.y + ui_pad_panel.h, art_dim.w, art_dim.h);
    if (art_box.w > 0 && art_box.h > 0) {
        panels_assets_preview_render_art(
                l + 1, l + 3, meta, ax->preview.tex, ax->preview.end_cap_tex, art_box);
    }

    unit tx = card.x + ui_pad_panel.w;
    unit tw = locus_max(card.w - ui_pad_panel.w * 2, (unit) 0);
    unit ty = art_box.y + art_box.h + (art_box.h > 0 ? ui_gap_md : 0);
    unit max_y = card.y + card.h - ui_pad_panel.h;

    struct { struct font_spec font; struct str text; struct rgba fg; } rows[5] = {
        { ui_st.font.bold,    strbuf_str(&meta->line.name),  ui_st.fg.strong },
        { ui_st.font.small,   strbuf_str(&meta->line.dim),   ui_st.fg.muted },
        { ui_st.font.small,   strbuf_str(&meta->line.pack),  ui_st.fg.base },
        { ui_st.font.caption, strbuf_str(&meta->line.tags),  ui_st.fg.muted },
        { ui_st.font.caption, strbuf_str(&meta->line.links), ui_st.accent.fg },
    };
    for (size_t i = 0; i < array_len(rows); ++i) {
        if (!rows[i].text.len || ty >= max_y) continue;
        unit lh = font_metrics(rows[i].font).line_h;
        unit rh = locus_min(lh, max_y - ty);
        ui_widget_render_text_clipped(l + 2, rows[i].font,
                make_rect(tx, ty, tw, rh), rows[i].text, rows[i].fg);
        ty += lh + ui_gap_xs;
    }

    render_layer_pop();
    render_layer_pop();
}
