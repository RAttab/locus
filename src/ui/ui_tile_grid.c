/* ui_tile_grid.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

constexpr unit ui_tile_strip_min_h = 32;

static unit ui_tile_grid_tile_h(const struct ui_tile_grid *grid)
{
    unit raw = grid->tile_size > 0 ? grid->tile_size : grid->s->tile.sz;
    raw = locus_max(raw, (unit) 1);
    if (grid->wide) return locus_max(raw / 2, ui_tile_strip_min_h);
    return raw;
}

static unit ui_tile_grid_cell_w(const struct ui_tile_grid *grid)
{
    if (grid->wide) {
        if (grid->w.w > 0) {
            struct rect inner = ui_rect_inset(grid->w.r, grid->s->pad);
            unit avail_w = inner.w - ui_scroll_track_w(&grid->scroll);
            if (avail_w > 0) return avail_w;
        }
        return ui_tile_grid_tile_h(grid) * 4;
    }
    return ui_tile_grid_tile_h(grid);
}

static unit ui_tile_grid_cell_h(const struct ui_tile_grid *grid)
{
    return ui_tile_grid_tile_h(grid) + (grid->show_labels ? grid->s->label.h : 0);
}

static unit ui_tile_grid_pitch_x(const struct ui_tile_grid *grid)
{
    return ui_tile_grid_cell_w(grid) + grid->s->gap;
}

static unit ui_tile_grid_pitch_y(const struct ui_tile_grid *grid)
{
    return ui_tile_grid_cell_h(grid) + grid->s->gap;
}

static size_t ui_tile_grid_calc_cols(unit avail_w, unit cell_w, unit gap)
{
    if (avail_w <= 0) return 1;
    unit step = locus_max(cell_w + gap, (unit) 1);
    return (size_t) locus_max((avail_w + gap) / step, (unit) 1);
}

static inline size_t ui_tile_grid_cols(const struct ui_tile_grid *grid)
{
    return locus_max(grid->cols, (size_t) 1);
}

static void ui_tile_grid_clear_hover(struct ui_tile_grid *grid)
{
    grid->hover = (typeof(grid->hover)) { .rect = rect_nil() };
}

static void ui_tile_grid_clear_input(struct ui_tile_grid *grid)
{
    ui_tile_grid_clear_hover(grid);
    grid->context.press_id = 0;
}

static uint64_t ui_tile_grid_id_at(const struct ui_tile_grid *grid, size_t idx)
{
    if (idx >= grid->count || !grid->ops || !grid->ops->tile_at) return 0;
    struct ui_tile tile = {0};
    return grid->ops->tile_at(grid->ctx, idx, &tile) ? tile.id : 0;
}

static unit ui_tile_grid_content_h(
        const struct ui_tile_grid *grid, size_t cols, unit cell_h)
{
    if (!grid->count) return 0;
    size_t rows = u64_ceil_div(grid->count, cols);
    return (unit) rows * cell_h + (unit) (rows - 1) * grid->s->gap;
}

static struct rect ui_tile_grid_cell_rect(
        const struct ui_tile_grid *grid, struct rect vp, size_t row, size_t col)
{
    return make_rect(
            vp.x + (unit) col * ui_tile_grid_pitch_x(grid),
            vp.y + (unit) row * ui_tile_grid_pitch_y(grid) - grid->scroll.y.off,
            ui_tile_grid_cell_w(grid), ui_tile_grid_cell_h(grid));
}

static void ui_tile_grid_sync_scroll(struct ui_tile_grid *grid)
{
    ui_widget_sync_child(&grid->scroll.w, &grid->w);
    unit cell_w = ui_tile_grid_cell_w(grid);
    unit cell_h = ui_tile_grid_cell_h(grid);
    unit gap = grid->s->gap;
    grid->scroll.step = locus_max(ui_tile_grid_pitch_y(grid) / 2, ui_row_h);

    struct rect inner = ui_rect_inset(grid->w.r, grid->s->pad);
    unit avail_w = locus_max(inner.w - ui_scroll_track_w(&grid->scroll), (unit) 0);
    size_t cols = grid->wide ? 1U : ui_tile_grid_calc_cols(avail_w, cell_w, gap);
    ui_scroll_set_area(&grid->scroll, inner,
            make_dim(avail_w, ui_tile_grid_content_h(grid, cols, cell_h)));
    grid->cols = cols;
}

static size_t ui_tile_grid_find_index(const struct ui_tile_grid *grid, uint64_t id)
{
    if (!id || !grid->count || !grid->ops) return SIZE_MAX;
    if (grid->ops->index_of) return grid->ops->index_of(grid->ctx, id);
    if (!grid->ops->tile_at) return SIZE_MAX;

    for (size_t i = 0; i < grid->count; ++i) {
        struct ui_tile tile = {0};
        if (grid->ops->tile_at(grid->ctx, i, &tile) && tile.id == id) return i;
    }
    return SIZE_MAX;
}

static void ui_tile_grid_ensure_visible(struct ui_tile_grid *grid, size_t idx)
{
    if (grid->scroll.y.view <= 0 || idx >= grid->count) return;
    size_t row = idx / ui_tile_grid_cols(grid);
    ui_scroll_ensure_visible(
            &grid->scroll, (unit) row * ui_tile_grid_pitch_y(grid),
            ui_tile_grid_cell_h(grid), true);
}

static uint64_t ui_tile_grid_hit(
        const struct ui_tile_grid *grid, struct pos cursor, struct rect *rect_out)
{
    if (rect_out) *rect_out = rect_nil();
    struct rect vp = ui_scroll_viewport(&grid->scroll);
    if (!grid->count || !grid->ops || !grid->ops->tile_at ||
        vp.w <= 0 || vp.h <= 0 || !rect_contains(vp, cursor)) {
        return 0;
    }

    unit cell_w = ui_tile_grid_cell_w(grid);
    unit cell_h = ui_tile_grid_cell_h(grid);
    unit pitch_x = ui_tile_grid_pitch_x(grid);
    unit pitch_y = ui_tile_grid_pitch_y(grid);
    unit rx = cursor.x - vp.x;
    unit ry = (cursor.y - vp.y) + grid->scroll.y.off;
    if (rx < 0 || ry < 0) return 0;

    size_t cols = ui_tile_grid_cols(grid);
    size_t col = (size_t) (rx / pitch_x);
    size_t row = (size_t) (ry / pitch_y);
    if (col >= cols || (rx % pitch_x) >= cell_w || (ry % pitch_y) >= cell_h) return 0;

    size_t idx = row * cols + col;
    uint64_t id = ui_tile_grid_id_at(grid, idx);
    if (!id) return 0;

    if (rect_out)
        *rect_out = rect_intersect(ui_tile_grid_cell_rect(grid, vp, row, col), vp);
    return id;
}


// -----------------------------------------------------------------------------
// widget ops
// -----------------------------------------------------------------------------

static struct dim ui_tile_grid_op_measure(const struct ui_widget *w, struct dim)
{
    const struct ui_tile_grid *grid = (const struct ui_tile_grid *) w;
    return make_dim(
            ui_tile_grid_tile_h(grid) + grid->s->pad.w * 2 + ui_scroll_track_w(&grid->scroll),
            ui_tile_grid_cell_h(grid) + grid->s->pad.h * 2);
}

static void ui_tile_grid_op_render(struct ui_widget *w)
{
    ui_tile_grid_render((struct ui_tile_grid *) w);
}

static void ui_tile_grid_op_deactivate(struct ui_widget *w)
{
    struct ui_tile_grid *grid = (struct ui_tile_grid *) w;
    ui_tile_grid_clear_input(grid);
    ui_widget_deactivate(&grid->scroll.w);
}

static void ui_tile_grid_op_detach(struct ui_widget *w)
{
    ui_layout_detach_widget(&((struct ui_tile_grid *) w)->scroll.w);
}

static void ui_tile_grid_op_free(struct ui_widget *w)
{
    ui_tile_grid_free((struct ui_tile_grid *) w);
}

static const struct ui_widget_ops ui_tile_grid_ops = {
    .measure = ui_tile_grid_op_measure,
    .render = ui_tile_grid_op_render,
    .deactivate = ui_tile_grid_op_deactivate,
    .detach = ui_tile_grid_op_detach,
    .free = ui_tile_grid_op_free,
};


// -----------------------------------------------------------------------------
// tile_grid
// -----------------------------------------------------------------------------

struct ui_tile_grid ui_tile_grid_new(struct ui_tile_grid_opts opts)
{
    const struct ui_tile_grid_style *s = opts.style ? opts.style : &ui_st.tile_grid.base;
    assert(s);

    struct ui_tile_grid grid = {
        .s = s,
        .ops = opts.ops,
        .ctx = opts.ctx,
        .scroll = ui_scroll_new(ui_scroll_vert),
        .cols = 1,
        .tile_size = opts.tile_size,
        .wide = opts.wide,
        .show_labels = opts.show_labels,
        .load_progress = -1.0f,
    };

    grid.w = make_ui_widget(dim_nil());
    grid.w.tabbable = true;
    grid.w.nav_keys = true;
    grid.w.page_keys = true;
    grid.w.ops = &ui_tile_grid_ops;
    grid.w.id = opts.id;
    return grid;
}

void ui_tile_grid_free(struct ui_tile_grid *grid)
{
    if (!grid) return;
    ui_widget_free(&grid->w);
    ui_scroll_free(&grid->scroll);
    *grid = (struct ui_tile_grid) {0};
}

void ui_tile_grid_set_count(struct ui_tile_grid *grid, size_t count)
{
    assert(grid);
    grid->count = count;
    ui_tile_grid_clear_hover(grid);
    if (grid->w.w > 0 && grid->w.h > 0) ui_tile_grid_sync_scroll(grid);
    ui_widget_dirty(grid);
}

void ui_tile_grid_set_tile_size(struct ui_tile_grid *grid, unit tile_size)
{
    assert(grid);
    grid->tile_size = tile_size > 0 ? tile_size : 0;
    if (grid->w.w > 0 && grid->w.h > 0) ui_tile_grid_sync_scroll(grid);
    ui_widget_dirty(grid);
}

void ui_tile_grid_set_wide(struct ui_tile_grid *grid, bool wide)
{
    assert(grid);
    if (grid->wide == wide) return;
    grid->wide = wide;
    ui_tile_grid_clear_hover(grid);
    if (grid->w.w > 0 && grid->w.h > 0) ui_tile_grid_sync_scroll(grid);
    ui_widget_dirty(grid);
}

void ui_tile_grid_set_progress(struct ui_tile_grid *grid, float frac)
{
    assert(grid);
    grid->load_progress = isnan(frac) ? -1.0f : frac;
}

void ui_tile_grid_deselect(struct ui_tile_grid *grid) { assert(grid); grid->selected = 0; }

bool ui_tile_grid_select(struct ui_tile_grid *grid, uint64_t id)
{
    assert(grid);
    size_t idx = ui_tile_grid_find_index(grid, id);
    if (idx == SIZE_MAX || idx >= grid->count) {
        grid->selected = 0;
        return false;
    }

    grid->selected = id;
    if (grid->w.w > 0 && grid->w.h > 0) ui_tile_grid_sync_scroll(grid);
    ui_tile_grid_ensure_visible(grid, idx);
    return true;
}

uint64_t ui_tile_grid_selected(const struct ui_tile_grid *grid)
{
    assert(grid);
    return grid->selected;
}

bool ui_tile_grid_clicked(const struct ui_tile_grid *grid)
{
    assert(grid);
    return grid->clicked;
}

bool ui_tile_grid_activated(const struct ui_tile_grid *grid)
{
    assert(grid);
    return grid->activated;
}
uint64_t ui_tile_grid_context_id(const struct ui_tile_grid *grid)
{
    assert(grid);
    return grid->context.id;
}

uint64_t ui_tile_grid_hovered(const struct ui_tile_grid *grid, struct rect *rect_out)
{
    assert(grid);
    if (rect_out) *rect_out = grid->hover.rect;
    return grid->hover.id;
}

struct rect ui_tile_grid_tile_rect(const struct ui_tile_grid *grid, size_t index)
{
    assert(grid);
    if (!ui_widget_is_visible(grid) || index >= grid->count) return rect_nil();

    struct rect vp = ui_scroll_viewport(&grid->scroll);
    if (vp.w <= 0 || vp.h <= 0) return rect_nil();

    size_t cols = ui_tile_grid_cols(grid);
    struct rect r = ui_tile_grid_cell_rect(grid, vp, index / cols, index % cols);
    return rect_intersect(r, vp);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static uint64_t ui_tile_grid_handle_left(
        struct ui_tile_grid *grid, const struct ev_button *ev, struct rect vp)
{
    if (!ui_widget_hover(grid) || !ev_mouse_in(vp)) return 0;
    if (ev->state == ev_state_up) {
        ev_consume_button((struct ev_button *) ev);
        return 0;
    }
    if (ev->state != ev_state_down) return 0;

    ev_consume_button((struct ev_button *) ev);
    ui_focus_acquire(grid->w.panel, grid);

    uint64_t hit = ui_tile_grid_hit(grid, ev_mouse_pos(), nullptr);
    if (!hit) return 0;

    grid->selected = hit;
    grid->clicked = true;
    if (ev->clicks >= 2) grid->activated = true;
    return hit;
}

static uint64_t ui_tile_grid_handle_right(
        struct ui_tile_grid *grid, const struct ev_button *ev, struct rect vp)
{
    if (ev->state == ev_state_down) {
        if (!ui_widget_hover(grid) || !ev_mouse_in(vp)) return 0;
        ev_consume_button((struct ev_button *) ev);
        ui_focus_acquire(grid->w.panel, grid);

        uint64_t hit = ui_tile_grid_hit(grid, ev_mouse_pos(), nullptr);
        grid->context.press_id = hit;
        if (hit) ui_capture_set(grid, ev_button_right);
        return 0;
    }

    if (ev->state != ev_state_up) return 0;

    if (ui_capture_is(grid) && ui_capture_button() == ev_button_right) {
        uint64_t press_id = grid->context.press_id;
        grid->context.press_id = 0;
        ui_capture_release(grid);
        ev_consume_button((struct ev_button *) ev);

        uint64_t rel_id = ev_mouse_in(vp)
            ? ui_tile_grid_hit(grid, ev_mouse_pos(), nullptr) : 0;
        if (press_id && rel_id == press_id) {
            grid->selected = rel_id;
            grid->context.id = rel_id;
            return rel_id;
        }
        return 0;
    }

    if (ui_widget_hover(grid) && ev_mouse_in(vp))
        ev_consume_button((struct ev_button *) ev);
    return 0;
}

static uint64_t ui_tile_grid_handle_buttons(struct ui_tile_grid *grid)
{
    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&grid->scroll);

    ev_foreach_button(ev) {
        uint64_t id = 0;
        if (ev->button == ev_button_left)
            id = ui_tile_grid_handle_left(grid, ev, vp);
        else if (ev->button == ev_button_right)
            id = ui_tile_grid_handle_right(grid, ev, vp);
        if (id) ret = id;
    }

    return ret;
}

static size_t ui_tile_grid_step_key(
        uint16_t key, size_t cur, size_t count, size_t cols, size_t page_rows)
{
    if (!count) return SIZE_MAX;

    if (cur >= count) {
        switch (key)
        {
        case ev_key_right:
        case ev_key_down:
        case ev_key_home:
        case ev_key_page_down: { return 0; }
        case ev_key_left:
        case ev_key_up:
        case ev_key_end:
        case ev_key_page_up:   { return count - 1; }
        default:               { return SIZE_MAX; }
        }
    }

    size_t last_row = (count - 1) / cols;
    size_t step = page_rows * cols;

    switch (key)
    {
    case ev_key_left:      { return cur > 0 ? cur - 1 : 0; }
    case ev_key_right:     { return cur + 1 < count ? cur + 1 : count - 1; }
    case ev_key_up:        { return cur >= cols ? cur - cols : cur; }
    case ev_key_down: {
        return (cur / cols < last_row) ? locus_min(cur + cols, count - 1) : cur;
    }
    case ev_key_home:      { return 0; }
    case ev_key_end:       { return count - 1; }
    case ev_key_page_up:   { return cur >= step ? cur - step : (cur % cols); }
    case ev_key_page_down: {
        return (cur / cols < last_row) ? locus_min(cur + step, count - 1) : cur;
    }
    default:               { return SIZE_MAX; }
    }
}

static uint64_t ui_tile_grid_handle_keys(struct ui_tile_grid *grid)
{
    if (ui_focus_element() != grid || !grid->count || !grid->ops || !grid->ops->tile_at)
        return 0;

    uint64_t ret = 0;
    struct rect vp = ui_scroll_viewport(&grid->scroll);
    unit pitch_y = ui_tile_grid_pitch_y(grid);
    size_t page_rows = (size_t) locus_max(vp.h / pitch_y, (unit) 1);
    size_t cols = ui_tile_grid_cols(grid);
    size_t cur = ui_tile_grid_find_index(grid, grid->selected);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;

        bool is_activate = (ev->c == ev_key_return || ev->c == ev_key_space);
        if (is_activate) {
            if (ev->state == ev_state_down &&
                !(ev->mods & ui_shortcut_mod_mask) &&
                cur < grid->count) {
                ev_consume_key(ev);
                uint64_t id = ui_tile_grid_id_at(grid, cur);
                if (id) { grid->activated = true; ret = id; }
            }
            continue;
        }

        if (!ev_mods_allows(ev->mods & ui_shortcut_mod_mask, ev_mods_shift)) continue;

        size_t next = ui_tile_grid_step_key(ev->c, cur, grid->count, cols, page_rows);
        if (next == SIZE_MAX) continue;

        ev_consume_key(ev);
        uint64_t id = ui_tile_grid_id_at(grid, next);
        if (!id) continue;

        cur = next;
        ret = grid->selected = id;
        ui_tile_grid_ensure_visible(grid, next);
    }

    return ret;
}

uint64_t ui_tile_grid_event(struct ui_tile_grid *grid)
{
    assert(grid);
    grid->clicked = false;
    grid->activated = false;
    grid->context.id = 0;

    if (!ui_widget_active(grid)) {
        ui_tile_grid_clear_input(grid);
        ui_capture_release(grid);
        return 0;
    }

    ui_tile_grid_sync_scroll(grid);
    ui_scroll_event(&grid->scroll);

    struct rect vp = ui_scroll_viewport(&grid->scroll);
    if (ui_widget_hover(grid) && ev_mouse_in(vp))
        grid->hover.id = ui_tile_grid_hit(grid, ev_mouse_pos(), &grid->hover.rect);
    else
        ui_tile_grid_clear_hover(grid);

    uint64_t btn_ret = ui_tile_grid_handle_buttons(grid);
    uint64_t key_ret = ui_tile_grid_handle_keys(grid);
    return key_ret ? key_ret : btn_ret;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void ui_tile_grid_render_badges(
        render_layer layer_bg,
        render_layer layer_fg,
        struct rect preview,
        const struct ui_tile *tile,
        const struct ui_tile_grid_style *s)
{
    unit icon_px = locus_min(s->badge.sz, locus_max(preview.w / 4, (unit) 8));
    unit pill = icon_px + 4;
    if (pill > preview.w || pill > preview.h) return;

    unit bx = preview.x + preview.w - pill;
    for (size_t i = 0; i < ui_tile_badge_cap; ++i) {
        const struct ui_tile_badge *b = &tile->badges[i];
        if (!icon_valid(b->icon)) continue;
        if (bx < preview.x) break;

        render_rect(layer_bg, make_rect(bx, preview.y, pill, pill), (struct render_rect_opts) {
            .fill = s->badge.bg,
            .radius = ui_radius_row,
        });

        struct rgba tint = rgba_is_nil(b->tint) ? ui_st.fg.strong : b->tint;
        render_icon(layer_fg, b->icon, make_rect(bx + 2, preview.y + 2, icon_px, icon_px),
                (struct render_icon_opts) {
                    .style = b->style,
                    .tint = icon_is_color(b->icon) ? rgba_nil() : tint,
                });
        bx -= pill + ui_gap_xs;
    }
}

static void ui_tile_grid_render_tag(
        render_layer layer_bg,
        render_layer layer_fg,
        struct rect preview,
        struct str tag,
        const struct ui_tile_grid_style *s)
{
    if (!tag.len || preview.w < 24 || preview.h < 18) return;

    struct dim td = font_measure(s->font, tag);
    unit pad_x = ui_gap_sm;
    unit pad_y = 1;
    unit pill_w = locus_min(td.w + pad_x * 2, locus_max(preview.w - ui_gap_xs * 2, (unit) 0));
    unit pill_h = locus_min(td.h + pad_y * 2, locus_max(preview.h - ui_gap_xs * 2, (unit) 0));
    if (pill_w <= pad_x * 2 || pill_h <= 0) return;

    struct rect box = make_rect(preview.x + ui_gap_xs, preview.y + ui_gap_xs, pill_w, pill_h);
    render_rect(layer_bg, box, (struct render_rect_opts) {
        .fill = s->badge.bg,
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
        .radius = ui_radius_row,
    });
    struct rect tr = make_rect(box.x + pad_x, box.y, box.w - pad_x * 2, box.h);
    ui_widget_render_text_clipped(layer_fg, s->font, tr, tag, ui_st.fg.muted);
}

static void ui_tile_grid_render_strip_footer(
        render_layer layer_base,
        struct rect footer,
        const struct ui_tile *tile,
        const struct ui_tile_grid_style *s,
        bool selected)
{
    if (footer.w <= 0 || footer.h <= 0) return;

    unit right_x = footer.x + footer.w;
    unit icon_px = locus_min(s->badge.sz, locus_max(footer.h - 2, (unit) 8));
    for (size_t i = 0; i < ui_tile_badge_cap; ++i) {
        const struct ui_tile_badge *b = &tile->badges[i];
        if (!icon_valid(b->icon)) continue;
        if (right_x - icon_px < footer.x) break;

        unit bx = right_x - icon_px;
        unit by = footer.y + (footer.h - icon_px) / 2;
        struct rgba tint = rgba_is_nil(b->tint) ? ui_st.fg.strong : b->tint;
        render_icon(layer_base + 5, b->icon, make_rect(bx, by, icon_px, icon_px),
                (struct render_icon_opts) {
                    .style = b->style,
                    .tint = icon_is_color(b->icon) ? rgba_nil() : tint,
                });
        right_x = bx - ui_gap_xs;
    }

    if (tile->tag.len && footer.h >= 12) {
        struct dim td = font_measure(s->font, tile->tag);
        unit pad_x = ui_gap_sm;
        unit pill_w = td.w + pad_x * 2;
        unit pill_h = locus_min(td.h + 2, footer.h);
        if (right_x - pill_w >= footer.x + 24 && pill_h > 0) {
            unit px = right_x - pill_w;
            unit py = footer.y + (footer.h - pill_h) / 2;
            struct rect box = make_rect(px, py, pill_w, pill_h);
            render_rect(layer_base + 4, box, (struct render_rect_opts) {
                .fill = s->badge.bg,
                .stroke = ui_st.border.strong,
                .stroke_width = 1.0f,
                .radius = ui_radius_row,
            });
            ui_widget_render_text_clipped(layer_base + 5, s->font,
                    make_rect(box.x + pad_x, box.y, box.w - pad_x * 2, box.h),
                    tile->tag, ui_st.fg.muted);
            right_x = px - ui_gap_xs;
        }
    }

    unit lbl_w = right_x - footer.x;
    if (tile->label.len && lbl_w > 0) {
        struct rgba fg = selected ? ui_st.fg.strong : s->label.fg;
        ui_widget_render_text_clipped(
                layer_base + 2, s->font,
                make_rect(footer.x, footer.y, lbl_w, footer.h),
                tile->label, fg);
    }
}

static void ui_tile_grid_render_preview(
        const struct ui_tile_grid *grid,
        render_layer layer_base,
        struct rect preview,
        const struct ui_tile *tile,
        const struct ui_tile_grid_style *s,
        bool overlay_meta)
{
    if (preview.w <= 0 || preview.h <= 0) return;

    bool custom = grid->ops->render_preview &&
        grid->ops->render_preview(grid->ctx, layer_base + 1, layer_base + 2, preview, tile);
    if (!custom) {
        ui_widget_render_preview(layer_base + 1, layer_base + 2, (struct ui_preview_render_opts) {
            .box = preview,
            .tex = tile->tex,
            .uv = tile->uv,
            .src = { tile->src_w, tile->src_h },
            .checker = {
                .on = tile->checker,
                .sz = s->checker.sz,
                .a = s->checker.a,
                .b = s->checker.b,
            },
            .placeholder = { .icon = tile->placeholder, .fg = s->placeholder_fg },
        });
    }
    if (overlay_meta) {
        ui_tile_grid_render_tag(layer_base + 4, layer_base + 5, preview, tile->tag, s);
        ui_tile_grid_render_badges(layer_base + 4, layer_base + 5, preview, tile, s);
    }
}

static void ui_tile_grid_render_tile(
        const struct ui_tile_grid *grid,
        render_layer layer_base,
        size_t idx,
        struct rect tile_r,
        bool grid_hover)
{
    struct ui_tile tile = {0};
    if (!grid->ops->tile_at(grid->ctx, idx, &tile) || !tile.id) return;

    const struct ui_tile_grid_style *s = grid->s;
    bool selected = tile.id == grid->selected || tile.picked;
    bool hovered = grid_hover && ev_mouse_in(tile_r);

    struct rgba border = selected
        ? s->tile.sel.border
        : ((hovered || tile.tag.len) ? ui_st.border.strong : s->tile.border);

    render_rect(layer_base, tile_r, (struct render_rect_opts) {
        .fill = selected ? s->tile.sel.bg : (hovered ? s->tile.hover : s->tile.bg),
        .stroke = border,
        .stroke_width = s->border.w,
        .radius = s->radius,
    });

    unit lbl_h = grid->show_labels ? locus_min(s->label.h, tile_r.h) : 0;
    bool footer_meta = grid->wide && lbl_h > 0;
    struct rect preview_box = make_rect(
            tile_r.x, tile_r.y, tile_r.w, locus_max(tile_r.h - lbl_h, (unit) 0));
    struct rect preview = ui_rect_inset(preview_box, make_dim(ui_gap_xs, ui_gap_xs));
    ui_tile_grid_render_preview(grid, layer_base, preview, &tile, s, !footer_meta);

    if (footer_meta) {
        struct rect footer_r = make_rect(
                tile_r.x + ui_gap_xs, tile_r.y + preview_box.h,
                locus_max(tile_r.w - ui_gap_xs * 2, (unit) 0), lbl_h);
        ui_tile_grid_render_strip_footer(layer_base, footer_r, &tile, s, selected);
    }
    else if (grid->show_labels && tile.label.len && lbl_h > 0) {
        struct rect lbl_r = make_rect(
                tile_r.x + ui_gap_xs, tile_r.y + preview_box.h,
                locus_max(tile_r.w - ui_gap_xs * 2, (unit) 0), lbl_h);
        struct rgba fg = selected ? ui_st.fg.strong : s->label.fg;
        ui_widget_render_text_clipped(layer_base + 2, s->font, lbl_r, tile.label, fg);
    }
}

static void ui_tile_grid_render_rows(
        const struct ui_tile_grid *grid, render_layer layer_base, struct rect vp)
{
    if (vp.w <= 0 || vp.h <= 0 || !grid->count || !grid->ops || !grid->ops->tile_at)
        return;

    bool grid_hover = ui_widget_hover(grid) && ev_mouse_in(vp);
    unit cell_h = ui_tile_grid_cell_h(grid);
    unit pitch_y = ui_tile_grid_pitch_y(grid);
    size_t cols = ui_tile_grid_cols(grid);
    size_t total_rows = u64_ceil_div(grid->count, cols);
    size_t first_row = (size_t) (grid->scroll.y.off / pitch_y);

    render_clip_push(vp);
    for (size_t row = first_row; row < total_rows; ++row) {
        unit y = vp.y + (unit) row * pitch_y - grid->scroll.y.off;
        if (y >= vp.y + vp.h) break;
        if (y + cell_h <= vp.y) continue;

        for (size_t col = 0; col < cols; ++col) {
            size_t idx = row * cols + col;
            if (idx >= grid->count) break;
            ui_tile_grid_render_tile(
                    grid, layer_base, idx, ui_tile_grid_cell_rect(grid, vp, row, col), grid_hover);
        }
    }
    render_clip_pop();
}

void ui_tile_grid_render(struct ui_tile_grid *grid)
{
    assert(grid);
    if (grid->w.w <= 0 || grid->w.h <= 0) return;

    ui_tile_grid_sync_scroll(grid);

    const render_layer layer_base = render_layer_push(6);
    const struct ui_tile_grid_style *s = grid->s;

    render_rect(layer_base, grid->w.r, (struct render_rect_opts) {
        .fill = s->bg,
        .stroke = s->border.idle,
        .stroke_width = s->border.w,
        .radius = s->radius,
    });

    struct rect vp = ui_scroll_viewport(&grid->scroll);
    ui_tile_grid_render_rows(grid, layer_base, vp);

    if (grid->load_progress >= 0.0f && grid->load_progress < 1.0f &&
        vp.w > 0 && vp.h > 0 && s->progress.h > 0) {
        unit bar_w = locus_bound(
                (unit) llround((double) vp.w * (double) grid->load_progress),
                (unit) 0, vp.w);
        if (bar_w > 0) {
            struct rect bar_r = make_rect(vp.x, vp.y, bar_w, locus_min(s->progress.h, vp.h));
            render_rect(layer_base + 5, bar_r,
                    (struct render_rect_opts) { .fill = s->progress.fg });
        }
    }

    ui_scroll_render(&grid->scroll);
    if (ui_widget_active(&grid->w) && ui_focus_element() == &grid->w) {
        struct rgba focus = rgba_is_nil(s->border.focus) ? ui_st.border.focus : s->border.focus;
        render_rect(layer_base + 5, grid->w.r, (struct render_rect_opts) {
            .stroke = focus,
            .stroke_width = 1.0f,
            .radius = s->radius,
        });
    }
    render_layer_pop();
}
