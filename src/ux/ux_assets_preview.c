/* ux_assets_preview.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & metadata formatting
// -----------------------------------------------------------------------------

constexpr sys_ts ux_assets_hover_delay = 200 * sys_msec;
constexpr unit ux_assets_preview_cap = 320;
constexpr unit ux_assets_preview_min_w = 240;
constexpr unit ux_assets_preview_min_art = 96;
constexpr size_t ux_assets_preview_tag_show = 6;
constexpr size_t ux_assets_preview_link_show = 3;

struct ux_assets_preview_meta
{
    struct strbuf line_dim;
    struct strbuf line_pack;
    struct strbuf line_tags;
    struct strbuf line_links;
};

static void ux_assets_preview_meta_free(struct ux_assets_preview_meta *m)
{
    strbuf_free(&m->line_dim);
    strbuf_free(&m->line_pack);
    strbuf_free(&m->line_tags);
    strbuf_free(&m->line_links);
}

static void ux_assets_preview_format_meta(
        const struct ux_assets *ax,
        const struct assets_info *info,
        struct ux_assets_preview_meta *m)
{
    strbuf_setf(&m->line_dim, "%s \xc2\xb7 %u \xc3\x97 %u px",
            asset_kind_label(info->kind), info->w, info->h);

    struct str pack = info->pack_name.len ? info->pack_name : info->pack_id;
    if (info->pack_author.len)
        strbuf_setf(&m->line_pack, "%.*s \xc2\xb7 %.*s", str_fmt(pack), str_fmt(info->pack_author));
    else
        strbuf_set(&m->line_pack, pack);

    struct str tags[ux_assets_tag_cap] = {0};
    size_t n_tags = assets_db_asset_tags(ax->db, info->id, tags, array_len(tags), nullptr);
    size_t show_tags = locus_min(n_tags, ux_assets_preview_tag_show);
    for (size_t i = 0; i < show_tags; ++i) {
        if (!strbuf_empty(&m->line_tags)) strbuf_append(&m->line_tags, str_lit(", "));
        strbuf_fmt(&m->line_tags, "#%.*s", str_fmt(tags[i]));
    }
    if (n_tags > show_tags)
        strbuf_fmt(&m->line_tags, " (+%zu)", n_tags - show_tags);

    struct assets_link links[ux_assets_link_cap] = {0};
    size_t n_links = assets_db_links(ax->db, info->id, links, array_len(links));
    size_t show_links = locus_min(n_links, ux_assets_preview_link_show);
    for (size_t i = 0; i < show_links; ++i) {
        struct assets_info tinfo = {0};
        if (!assets_db_info(ax->db, links[i].target, &tinfo)) continue;
        if (strbuf_empty(&m->line_links)) strbuf_set_cstr(&m->line_links, "Links: ");
        else strbuf_append(&m->line_links, str_lit(", "));
        strbuf_append(&m->line_links, tinfo.name);
    }
    if (n_links > show_links && !strbuf_empty(&m->line_links))
        strbuf_fmt(&m->line_links, " (+%zu)", n_links - show_links);
}


// -----------------------------------------------------------------------------
// geometry & debounce state
// -----------------------------------------------------------------------------

static void ux_assets_preview_reset(struct ux_assets *ax)
{
    ax->preview = (typeof(ax->preview)) {0};
}

static struct rect ux_assets_preview_rect(const struct ux_assets *ax)
{
    return ax->preview.active ? ax->preview.card_rect : rect_nil();
}

static struct dim ux_assets_preview_art_cap(struct rect area)
{
    unit w = locus_min(ux_assets_preview_cap, (area.w * 45) / 100);
    unit h = locus_min(ux_assets_preview_cap, (area.h * 45) / 100);
    return make_dim(locus_max(w, (unit) 64), locus_max(h, (unit) 64));
}

static struct rect ux_assets_preview_calc_card(
        const struct ux_assets *ax,
        const struct assets_info *info,
        const struct ux_assets_preview_meta *meta,
        struct dim *art_box_out)
{
    struct rect area = engine_area();
    struct dim cap = ux_assets_preview_art_cap(area);

    uint32_t fit_w = 0, fit_h = 0;
    image_fit_size(info->w, info->h, (uint32_t) cap.w, (uint32_t) cap.h, &fit_w, &fit_h);

    unit box_w = locus_bound((unit) fit_w, locus_min(ux_assets_preview_min_art, cap.w), cap.w);
    unit box_h = locus_bound((unit) fit_h, locus_min(ux_assets_preview_min_art, cap.h), cap.h);
    unit card_w = locus_max(box_w, locus_min(ux_assets_preview_min_w, cap.w)) + ui_pad_panel.w * 2;
    card_w = locus_min(card_w, locus_max(area.w - ui_pad_panel.w * 2, (unit) 120));
    *art_box_out = make_dim(card_w - ui_pad_panel.w * 2, box_h);

    unit h_name = font_metrics(ui_st.font.bold).line_h;
    unit h_small = font_metrics(ui_st.font.small).line_h;
    unit h_cap = font_metrics(ui_st.font.caption).line_h;

    unit card_h = ui_pad_panel.h * 2 + box_h + ui_gap_md
        + h_name + ui_gap_xs + h_small + ui_gap_xs + h_small;
    if (!strbuf_empty(&meta->line_tags))  card_h += ui_gap_xs + h_cap;
    if (!strbuf_empty(&meta->line_links)) card_h += ui_gap_xs + h_cap;

    struct rect panel_r = ax->ui.panel->w.r;
    struct rect tile_r = rect_is_nil(ax->preview.hover_rect) ? panel_r : ax->preview.hover_rect;
    struct rect anchor = make_rect(
            panel_r.x - ui_gap_sm, tile_r.y,
            panel_r.w + ui_gap_sm, tile_r.h);
    return ui_rect_clamp_popup(anchor, make_dim(card_w, card_h), area, false);
}

static void ux_assets_preview_update(struct ux_assets *ax)
{
    if (!ax->ui.panel->visible || ui_overlay_active() || ui_capture_any()) {
        ux_assets_preview_reset(ax);
        return;
    }

    struct rect tile_r = rect_nil();
    asset_id id = ui_tile_grid_hovered(&ax->ui.grid, &tile_r);
    if (!id) {
        ux_assets_preview_reset(ax);
        return;
    }

    sys_ts now = sys_now();
    if (id != ax->preview.hover_id) {
        ax->preview.hover_id = id;
        ax->preview.hover_rect = tile_r;
        ax->preview.hover_since = now;
        ax->preview.active = false;
        ax->preview.card_rect = rect_nil();
        engine_wake_at(now + ux_assets_hover_delay);
        return;
    }

    ax->preview.hover_rect = tile_r;
    if (!ax->preview.active) {
        if (now < ax->preview.hover_since + ux_assets_hover_delay) {
            engine_wake_at(ax->preview.hover_since + ux_assets_hover_delay);
            return;
        }
        ax->preview.active = true;
    }

    struct assets_info info = {0};
    if (!assets_db_info(ax->db, id, &info)) {
        ux_assets_preview_reset(ax);
        return;
    }

    (void) assets_db_preview_get(ax->db, id);
    locus_cleanup(ux_assets_preview_meta_free) struct ux_assets_preview_meta meta = {0};
    ux_assets_preview_format_meta(ax, &info, &meta);

    struct dim art_dim = dim_nil();
    ax->preview.card_rect = ux_assets_preview_calc_card(ax, &info, &meta, &art_dim);
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ux_assets_preview_render_checker(render_layer layer, struct rect box)
{
    const struct ui_tile_grid_style *s = &ui_st.tile_grid;
    unit cell = locus_max(s->checker_sz, (locus_max(box.w, box.h) + 7) / 8);

    render_clip_push(box);
    render_rect(layer, box, (struct render_rect_opts) { .fill = s->checker_b });
    for (unit cy = 0; cy < box.h; cy += cell) {
        unit row = (cy / cell) & 1;
        for (unit cx = row * cell; cx < box.w; cx += cell * 2) {
            render_rect(layer, make_rect(box.x + cx, box.y + cy, cell, cell),
                    (struct render_rect_opts) { .fill = s->checker_a });
        }
    }
    render_clip_pop();
}

static void ux_assets_preview_render_art(
        struct ux_assets *ax,
        render_layer layer_bg,
        render_layer layer_fg,
        const struct assets_info *info,
        struct rect art_box)
{
    render_rect(layer_bg, art_box, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.subtle,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });
    struct rect inner = ui_rect_inset(art_box, make_dim(1, 1));
    ux_assets_preview_render_checker(layer_bg + 1, inner);

    struct assets_tex tex = assets_db_preview_get(ax->db, info->id);
    if (!tex.tex) tex = assets_db_thumb_get(ax->db, info->id, ax->viewport_gen);

    if (tex.tex) {
        uint32_t src_w = info->w ? info->w : tex.w;
        uint32_t src_h = info->h ? info->h : tex.h;
        uint32_t dw = 0, dh = 0;
        image_fit_size(src_w, src_h, (uint32_t) inner.w, (uint32_t) inner.h, &dw, &dh);
        if (!dw || !dh) { dw = (uint32_t) inner.w; dh = (uint32_t) inner.h; }

        struct rect dst = make_rect(
                inner.x + (inner.w - (unit) dw) / 2,
                inner.y + (inner.h - (unit) dh) / 2,
                (unit) dw, (unit) dh);
        struct uv uv = uv_is_nil(tex.uv) ? uv_top_down() : tex.uv;
        render_tex(layer_fg, tex.tex, dst, (struct render_tex_opts) {
            .tint = rgba_white(),
            .uv = uv,
        });
        return;
    }

    unit icon_px = 32;
    struct rect ir = make_rect(
            inner.x + (inner.w - icon_px) / 2,
            inner.y + (inner.h - icon_px) / 2,
            icon_px, icon_px);
    render_icon(layer_fg, ux_assets_kind_icon(info->kind), ir, (struct render_icon_opts) {
        .tint = ui_st.fg.muted,
    });
}

static void ux_assets_preview_render(struct ux_assets *ax)
{
    if (!ax->preview.active || !ax->preview.hover_id || ui_overlay_active()) return;

    struct assets_info info = {0};
    if (!assets_db_info(ax->db, ax->preview.hover_id, &info)) return;

    locus_cleanup(ux_assets_preview_meta_free) struct ux_assets_preview_meta meta = {0};
    ux_assets_preview_format_meta(ax, &info, &meta);

    struct dim art_dim = dim_nil();
    struct rect card = ux_assets_preview_calc_card(ax, &info, &meta, &art_dim);
    ax->preview.card_rect = card;

    render_layer_push_max();
    render_layer l = render_layer_push(4);

    render_rect(l, card, (struct render_rect_opts) {
        .fill = ui_st.bg.panel,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
        .radius = ui_radius_popup,
    });

    struct rect art_box = make_rect(
            card.x + ui_pad_panel.w, card.y + ui_pad_panel.h, art_dim.w, art_dim.h);
    ux_assets_preview_render_art(ax, l + 1, l + 3, &info, art_box);

    unit tx = card.x + ui_pad_panel.w;
    unit tw = locus_max(card.w - ui_pad_panel.w * 2, (unit) 0);
    unit ty = art_box.y + art_box.h + ui_gap_md;

    struct { struct font_spec font; struct str text; struct rgba fg; } rows[5] = {
        { ui_st.font.bold,    info.name,                    ui_st.fg.strong },
        { ui_st.font.small,   strbuf_str(&meta.line_dim),   ui_st.fg.muted },
        { ui_st.font.small,   strbuf_str(&meta.line_pack),  ui_st.fg.base },
        { ui_st.font.caption, strbuf_str(&meta.line_tags),  ui_st.fg.muted },
        { ui_st.font.caption, strbuf_str(&meta.line_links), ui_st.accent.fg },
    };
    for (size_t i = 0; i < array_len(rows); ++i) {
        if (!rows[i].text.len) continue;
        unit lh = font_metrics(rows[i].font).line_h;
        ui_widget_render_text_clipped(l + 2, rows[i].font,
                make_rect(tx, ty, tw, lh), rows[i].text, rows[i].fg);
        ty += lh + ui_gap_xs;
    }

    render_layer_pop();
    render_layer_pop();
}
