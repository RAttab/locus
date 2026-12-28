/* ui_file_preview.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// lifecycle & metadata
// -----------------------------------------------------------------------------

void ui_file_preview_free(struct ui_file_preview *p)
{
    if (!p) return;
    image_free(&p->img);
    strbuf_free(&p->title);
    strbuf_free(&p->subtitle);
    strbuf_free(&p->badge);
    *p = (struct ui_file_preview) {0};
}

static void ui_file_preview_clear(struct ui_file_dialog *fd)
{
    if (!fd) return;
    if (fd->preview.tex != 0 && engine_has_gl())
        render_tex_free(fd->preview.tex);
    fd->preview.tex = 0;
    fd->preview.src.w = 0;
    fd->preview.src.h = 0;
    strbuf_clear(&fd->preview.path);
    ui_file_preview_free(&fd->preview.data);
}

static const char *ui_file_preview_format_badge(enum image_format fmt)
{
    switch (fmt)
    {
    case image_format_png:  { return "PNG"; }
    case image_format_webp: { return "WebP"; }
    case image_format_jpeg: { return "JPEG"; }
    default:                { return ""; }
    }
}

bool ui_file_preview_decode_mem(
        const void *data, size_t len, struct image *out, struct image_info *opt_out_info)
{
    assert(out);
    *out = (struct image) {0};
    if (opt_out_info) *opt_out_info = (struct image_info) {0};
    if (!data || !len) return false;

    struct image_info info = {0};
    if (!image_probe(data, len, &info)) return false;
    if (info.w == 0 || info.h == 0 ||
        (uint64_t) info.w * (uint64_t) info.h > ui_file_preview_max_area)
        return false;

    struct image img = image_decode(data, len);
    if (image_is_nil(img)) return false;

    if (img.w > ui_file_preview_max_px || img.h > ui_file_preview_max_px) {
        struct image scaled = image_downscale(
                &img, ui_file_preview_max_px, ui_file_preview_max_px);
        image_free(&img);
        if (image_is_nil(scaled)) return false;
        img = scaled;
    }

    if (opt_out_info) *opt_out_info = info;
    *out = img;
    return true;
}

static bool ui_file_preview_load_builtin(
        struct str full_path, struct ui_file_preview *out)
{
    if (image_detect_ext(full_path) == image_format_nil)
        return false;

    bool is_reg = false;
    if (!file_stat_regular(full_path, &is_reg) || !is_reg)
        return false;

    struct file_info finfo = {0};
    if (!file_stat(full_path, &finfo) || !finfo.is_file ||
        finfo.size == 0 || finfo.size > ui_file_preview_max_bytes)
        return false;

    locus_cleanup(mfile_close) struct mfile file = mfile_open(full_path);
    if (mfile_is_nil(file)) return false;

    struct image_info info = {0};
    struct image img = {0};
    if (!ui_file_preview_decode_mem(file.ptr, file.len, &img, &info))
        return false;

    locus_cleanup(strbuf_free) struct strbuf sz = {0};
    file_fmt_size(&sz, finfo.size);
    strbuf_set(&out->title, path_base(full_path));
    strbuf_setf(&out->subtitle, "%ux%u \xc2\xb7 %.*s",
            info.w, info.h, str_fmt(strbuf_str(&sz)));
    strbuf_set_cstr(&out->badge, ui_file_preview_format_badge(info.format));
    out->img = img;
    return true;
}

static void ui_file_preview_sync(struct ui_file_dialog *fd)
{
    if (!fd || !fd->preview.enabled) return;

    const struct dir_entry *e = ui_file_dialog_entry(fd, ui_table_selected(&fd->files));
    if (!e || e->info.is_dir) {
        ui_file_preview_clear(fd);
        return;
    }

    path_join(&fd->pending_path, strbuf_str(&fd->cwd), strbuf_str(&e->name));
    struct str full_path = strbuf_str(&fd->pending_path);
    if (str_eq(full_path, strbuf_str(&fd->preview.path))) return;

    ui_file_preview_clear(fd);
    strbuf_set(&fd->preview.path, full_path);

    struct ui_file_preview data = {0};
    bool ok = fd->preview.ops.load &&
        fd->preview.ops.load(fd->preview.ops.ctx, full_path, &data);
    if (!ok) {
        ui_file_preview_free(&data);
        ok = ui_file_preview_load_builtin(full_path, &data);
    }
    if (!ok) {
        ui_file_preview_free(&data);
        return;
    }

    if (!image_is_nil(data.img)) {
        fd->preview.src.w = data.img.w;
        fd->preview.src.h = data.img.h;
        if (engine_has_gl()) {
            fd->preview.tex = render_tex_alloc(&data.img,
                    (struct render_tex_alloc_opts) { .no_mipmaps = true });
        }
        image_free(&data.img);
    }

    fd->preview.data = data;
}


// -----------------------------------------------------------------------------
// preview pane rendering
// -----------------------------------------------------------------------------

static unit ui_file_preview_render_subtitle(
        render_layer layer, struct rect box, struct str s)
{
    if (!s.len || box.w <= 0 || box.h <= 0) return box.y;

    struct font_spec font = ui_st.label.muted.font;
    unit line_h = font_metrics(font).line_h;
    if (line_h <= 0 || box.y + line_h > box.y + box.h) return box.y;

    struct str rem = s;
    unit y = box.y;
    for (int line = 0; line < 2 && rem.len && y + line_h <= box.y + box.h; ++line) {
        size_t nl = str_find_char(rem, '\n');
        struct str seg = (nl < rem.len) ? str_head(rem, nl) : rem;
        struct dim d = font_measure(font, seg);
        if (line == 1 || d.w <= box.w) {
            ui_widget_render_text_clipped(
                    layer, font, make_rect(box.x, y, box.w, line_h), seg, ui_st.fg.muted);
            y += line_h;
            rem = (nl < rem.len) ? str_trim_left(str_drop_head(rem, nl + 1)) : str_nil();
            continue;
        }

        size_t cut = locus_min(font_hit_test(font, seg, make_pos(box.w, 0)), seg.len);
        while (cut > 0 && font_measure(font, str_head(seg, cut)).w > box.w)
            cut = str_utf8_prev(seg, cut);
        size_t sp = cut;
        while (sp > 0 && seg.str[sp - 1] != ' ')
            sp = str_utf8_prev(seg, sp);
        if (sp > 0) cut = sp;
        if (cut == 0) cut = str_utf8_next(seg, 0);

        struct str first = str_trim_right(str_head(seg, cut));
        ui_widget_render_text_clipped(
                layer, font, make_rect(box.x, y, box.w, line_h), first, ui_st.fg.muted);
        y += line_h;
        rem = str_trim_left(str_drop_head(rem, cut));
    }
    return y;
}

static void ui_file_preview_render_badge(
        render_layer layer_bg, render_layer layer_fg, struct rect box, struct str badge)
{
    if (!badge.len || box.w <= 0 || box.h <= 0) return;

    struct font_spec font = ui_st.font.caption;
    struct dim td = font_measure(font, badge);
    unit pad_x = ui_gap_md;
    unit pad_y = ui_st.file_dialog.badge_pad_y;
    unit pill_w = locus_min(td.w + pad_x * 2, box.w);
    unit pill_h = locus_min(td.h + pad_y * 2, box.h);
    if (pill_w <= pad_x * 2 || pill_h <= 0) return;

    struct rect pill = make_rect(box.x, box.y, pill_w, pill_h);
    render_rect(layer_bg, pill, (struct render_rect_opts) {
        .fill = ui_st.bg.ctrl.base,
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
        .radius = ui_radius_row,
    });
    ui_widget_render_text_clipped(
            layer_fg, font,
            make_rect(pill.x + pad_x, pill.y, pill.w - pad_x * 2, pill.h),
            badge, ui_st.fg.muted);
}

static void ui_file_preview_op_render(struct ui_widget *w)
{
    const struct ui_file_preview_pane *pane = (const struct ui_file_preview_pane *) w;
    const struct ui_file_dialog *fd = pane->fd;
    if (!fd || !fd->preview.enabled) return;

    const struct ui_file_dialog_style *s = fd->s;
    struct rect r = w->r;
    if (r.w <= s->gap + 32 || r.h <= 32) return;

    render_layer layer_bg = render_layer_push(2);
    render_layer layer_fg = layer_bg + 1;

    struct rect card = make_rect(r.x + s->gap, r.y, r.w - s->gap, r.h);
    render_rect(layer_bg, card, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    struct rect inner = ui_rect_inset(card, ui_pad_panel);
    unit art_sz = locus_min(s->art_max_sz, locus_min(inner.w, inner.h));
    if (art_sz >= 24) {
        struct rect art_box = make_rect(
                inner.x + (inner.w - art_sz) / 2, inner.y, art_sz, art_sz);
        render_rect(layer_bg, art_box, (struct render_rect_opts) {
            .fill = ui_st.bg.canvas,
            .stroke = ui_st.border.subtle,
            .stroke_width = 1.0f,
            .radius = ui_radius_ctrl,
        });

        struct rect art_in = ui_rect_inset(art_box, make_dim(1, 1));
        if (fd->preview.tex != 0) {
            ui_widget_render_preview(layer_bg, layer_fg, (struct ui_preview_render_opts) {
                .box = art_in,
                .tex = fd->preview.tex,
                .src = { fd->preview.src.w, fd->preview.src.h },
                .checker = {
                    .on = true,
                    .sz = ui_st.tile_grid.base.checker.sz,
                    .a = ui_st.bg.well,
                    .b = ui_st.border.subtle,
                },
            });
        }
        else {
            ui_widget_render_icon_text(layer_fg, (struct ui_icon_text_opts) {
                .box = art_in,
                .align = ui_align_center,
                .font = ui_st.label.muted.font,
                .text = str_lit("No preview"),
                .fg = ui_st.fg.muted,
            });
        }

        unit y = art_box.y + art_box.h + s->gap;
        unit bot = inner.y + inner.h;
        struct str title = strbuf_str(&fd->preview.data.title);
        if (title.len) {
            unit th = font_metrics(ui_st.font.bold).line_h;
            if (y + th <= bot) {
                ui_widget_render_text_clipped(
                        layer_fg, ui_st.font.bold,
                        make_rect(inner.x, y, inner.w, th), title, ui_st.fg.strong);
                y += th + ui_gap_xs;
            }
        }

        struct str sub = strbuf_str(&fd->preview.data.subtitle);
        if (sub.len && y < bot) {
            y = ui_file_preview_render_subtitle(
                    layer_fg, make_rect(inner.x, y, inner.w, bot - y), sub);
            y += ui_gap_sm;
        }

        struct str badge = strbuf_str(&fd->preview.data.badge);
        if (badge.len && y < bot) {
            ui_file_preview_render_badge(
                    layer_bg, layer_fg, make_rect(inner.x, y, inner.w, bot - y), badge);
        }
    }

    render_layer_pop();
}

static const struct ui_widget_ops ui_file_preview_pane_ops = {
    .render = ui_file_preview_op_render,
};
