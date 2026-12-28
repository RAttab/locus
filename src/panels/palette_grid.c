/* palette_grid.c
   Rémi Attab (remi.attab@gmail.com), 26 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// swatch grid layout, hit testing & rendering
// -----------------------------------------------------------------------------

static size_t panels_palette_grid_rows(size_t len)
{
    if (len == 0) return 1;
    return u64_ceil_div(len, panels_palette_grid_cols);
}

static struct dim panels_palette_grid_measure(const struct ui_widget *w, struct dim)
{
    const struct panels_palette_grid *g = (const struct panels_palette_grid *) w;
    unit sz = g->swatch_sz > 0 ? g->swatch_sz : ui_st.color.pop.preset.sz;
    unit gap = ui_gap_sm;
    size_t rows = panels_palette_grid_rows(g->len);
    unit gw = (unit) panels_palette_grid_cols * sz + (unit) (panels_palette_grid_cols - 1) * gap;
    unit gh = (unit) rows * sz + (unit) (rows - 1) * gap;
    return make_dim(gw, gh);
}

struct rect panels_palette_grid_slot_rect(const struct panels_palette_grid *g, size_t ix)
{
    assert(g);
    unit sz = g->swatch_sz > 0 ? g->swatch_sz : ui_st.color.pop.preset.sz;
    unit gap = ui_gap_sm;
    size_t col = ix % panels_palette_grid_cols;
    size_t row = ix / panels_palette_grid_cols;
    return make_rect(
            g->w.x + (unit) col * (sz + gap),
            g->w.y + (unit) row * (sz + gap),
            sz, sz);
}

static void panels_palette_grid_render(struct ui_widget *w)
{
    struct panels_palette_grid *g = (struct panels_palette_grid *) w;
    if (!ui_widget_is_visible(g) || g->w.w <= 0 || g->w.h <= 0) return;

    const struct ui_color_style *cs = &ui_st.color;
    float radius = cs->pop.preset.radius;
    struct pos cur = ev_mouse_pos();
    const render_layer layer_bg = render_layer_push(2);

    if (g->len == 0) {
        struct rect sr = panels_palette_grid_slot_rect(g, 0);
        render_rect(layer_bg, sr, (struct render_rect_opts) {
            .fill = cs->slot_empty.bg,
            .stroke = cs->slot_empty.border,
            .stroke_width = 1.0f,
            .radius = radius,
        });
        render_layer_pop();
        return;
    }

    for (size_t i = 0; i < g->len; ++i) {
        struct rect sr = panels_palette_grid_slot_rect(g, i);
        struct rgba col = g->colors[i];
        bool sel = (i == g->selected);
        bool hov = !g->w.disabled && rect_contains(sr, cur);
        struct rgba border = sel
            ? cs->border.focus
            : (hov ? cs->border.hover : cs->border.idle);

        if (col.a < 255) {
            render_checker(layer_bg, sr, (struct render_checker_opts) {
                .a = cs->checker.a,
                .b = cs->checker.b,
                .cell = (float) cs->checker.sz,
                .radius = radius,
            });
        }
        render_rect(layer_bg + 1, sr, (struct render_rect_opts) {
            .fill = col,
            .stroke = border,
            .stroke_width = sel ? 2.0f : 1.0f,
            .radius = radius,
        });
    }

    render_layer_pop();
}

static const struct ui_widget_ops panels_palette_grid_ops = {
    .measure = panels_palette_grid_measure,
    .render = panels_palette_grid_render,
};

struct panels_palette_grid panels_palette_grid_new(unit swatch_sz, const char *id)
{
    unit sz = swatch_sz > 0 ? swatch_sz : ui_st.color.pop.preset.sz;
    struct panels_palette_grid g = {
        .swatch_sz = sz,
    };
    g.w = make_ui_widget(panels_palette_grid_measure(&g.w, dim_nil()));
    g.w.ops = &panels_palette_grid_ops;
    g.w.id = id;
    return g;
}

void panels_palette_grid_set(
        struct panels_palette_grid *g, const struct rgba *colors, size_t len, size_t selected)
{
    assert(g);
    g->colors = colors;
    g->len = len;
    g->selected = (len > 0) ? locus_min(selected, len - 1) : 0;
    struct dim sz = panels_palette_grid_measure(&g->w, dim_nil());
    if (g->w.size.w != sz.w || g->w.size.h != sz.h) {
        g->w.size = sz;
        ui_widget_dirty(g);
    }
}

bool panels_palette_grid_event(struct panels_palette_grid *g)
{
    assert(g);
    if (!ui_widget_active(g) || g->len == 0) return false;

    if (ev_button_press(g->w.r, ev_button_left, nullptr)) {
        struct pos cur = ev_mouse_pos();
        for (size_t i = 0; i < g->len; ++i) {
            if (!rect_contains(panels_palette_grid_slot_rect(g, i), cur)) continue;
            g->selected = i;
            return true;
        }
    }
    return false;
}
