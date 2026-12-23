/* text.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct str map_text_align_str(enum map_text_align align)
{
    switch (align)
    {
    case map_text_align_left:   { return str_lit("left"); }
    case map_text_align_center: { return str_lit("center"); }
    case map_text_align_right:  { return str_lit("right"); }
    default:                    { return str_lit("?"); }
    }
}

bool map_text_align_parse(struct str s, enum map_text_align *out)
{
    if (!out || !s.len) return false;
    for (enum map_text_align a = 0; a <= map_text_align_right; ++a) {
        if (str_eq_ci(s, map_text_align_str(a))) {
            *out = a;
            return true;
        }
    }
    return false;
}

static void map_text_fallback_dim(
        const struct map_text *t, double *out_w, double *out_h)
{
    struct str s = strbuf_str(&t->text);
    size_t lines = 1;
    size_t max_cols = 0;
    size_t cols = 0;
    const char *it = s.str;
    const char *end = s.str ? (s.str + s.len) : nullptr;

    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\n') {
            if (cols > max_cols) max_cols = cols;
            cols = 0;
            lines++;
        }
        else if (cp != '\r') {
            cols++;
        }
    }
    if (cols > max_cols) max_cols = cols;

    size_t eff_cols = max_cols > 0 ? max_cols : 1;
    *out_w = (double) eff_cols * 0.6 * t->font.size;
    *out_h = (double) lines * t->font.size;
}


// -----------------------------------------------------------------------------
// text API
// -----------------------------------------------------------------------------

struct map_text map_text_default(void)
{
    return (struct map_text) {
        .font = {
            .family = strbuf_from(str_lit("IBM Plex Sans")),
            .style = strbuf_from(str_lit("Regular")),
            .size = map_text_default_size,
            .align = map_text_align_left,
        },
        .color = make_rgba(242, 239, 233, 255),
        .halo = {
            .enabled = true,
            .color = make_rgba(16, 16, 18, 230),
            .width = 0.12,
        },
        .box = {
            .enabled = false,
            .fill = make_rgba(22, 23, 26, 210),
            .border = make_rgba(180, 174, 162, 180),
            .border_w = 0.05,
            .padding = 0.25,
            .radius = 0.12,
        },
    };
}

void map_text_free(struct map_text *t)
{
    if (!t) return;
    strbuf_free(&t->text);
    strbuf_free(&t->font.family);
    strbuf_free(&t->font.style);
    *t = (struct map_text) {0};
}

struct map_text map_text_clone(const struct map_text *src)
{
    assert(src);
    return (struct map_text) {
        .id = src->id,
        .layer_id = src->layer_id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .text = strbuf_clone(&src->text),
        .font = {
            .family = strbuf_clone(&src->font.family),
            .style = strbuf_clone(&src->font.style),
            .size = src->font.size,
            .align = src->font.align,
        },
        .pos = src->pos,
        .angle = src->angle,
        .color = src->color,
        .halo = src->halo,
        .box = src->box,
        .cached_dim = src->cached_dim,
    };
}

bool map_text_eq(const struct map_text *a, const struct map_text *b)
{
    assert(a && b);
    return a->layer_id == b->layer_id
        && a->group_id == b->group_id
        && str_eq(strbuf_str(&a->text), strbuf_str(&b->text))
        && str_eq(strbuf_str(&a->font.family), strbuf_str(&b->font.family))
        && str_eq(strbuf_str(&a->font.style), strbuf_str(&b->font.style))
        && a->font.size == b->font.size
        && a->font.align == b->font.align
        && pt_eq(a->pos, b->pos)
        && a->angle == b->angle
        && rgba_eq(a->color, b->color)
        && a->halo.enabled == b->halo.enabled
        && rgba_eq(a->halo.color, b->halo.color)
        && a->halo.width == b->halo.width
        && a->box.enabled == b->box.enabled
        && rgba_eq(a->box.fill, b->box.fill)
        && rgba_eq(a->box.border, b->box.border)
        && a->box.border_w == b->box.border_w
        && a->box.padding == b->box.padding
        && a->box.radius == b->box.radius;
}

bool map_text_box_size(const struct map_text *t, double *out_w, double *out_h)
{
    if (!t || !out_w || !out_h) return false;
    *out_w = 0.0;
    *out_h = 0.0;
    if (!f64_is_pos(t->font.size) || !isfinite(t->box.padding) || t->box.padding < 0.0)
        return false;
    if (!isfinite(t->cached_dim.w) || t->cached_dim.w < 0.0 ||
        !isfinite(t->cached_dim.h) || t->cached_dim.h < 0.0)
        return false;

    double w = 0.0, h = 0.0;
    if (t->cached_dim.w > 0.0 && t->cached_dim.h > 0.0) {
        w = t->cached_dim.w;
        h = t->cached_dim.h;
    }
    else {
        map_text_fallback_dim(t, &w, &h);
    }

    if (t->box.enabled) {
        double pad2 = 2.0 * t->box.padding * t->font.size;
        w += pad2;
        h += pad2;
    }
    if (!f64_is_pos(w) || !f64_is_pos(h)) return false;

    *out_w = w;
    *out_h = h;
    return true;
}

bool map_text_valid(const struct map_text *t)
{
    if (!t) return false;
    struct str txt = strbuf_str(&t->text);
    if (txt.len > map_text_max_bytes || str_has_char(txt, '\0'))
        return false;
    if (!map_valid_name(strbuf_str(&t->font.family))) return false;
    if (!map_valid_name(strbuf_str(&t->font.style))) return false;
    if (!isfinite(t->font.size) ||
        t->font.size < map_text_min_size || t->font.size > map_text_max_size)
        return false;
    if (t->font.align > map_text_align_right) return false;
    if (!pt_finite(t->pos) || !isfinite(t->angle)) return false;
    if (!isfinite(t->halo.width) || t->halo.width < 0.0) return false;
    if (!isfinite(t->box.border_w) || t->box.border_w < 0.0) return false;
    if (!isfinite(t->box.padding) || t->box.padding < 0.0) return false;
    if (!isfinite(t->box.radius) || t->box.radius < 0.0) return false;

    double w = 0.0, h = 0.0;
    if (!map_text_box_size(t, &w, &h)) return false;
    return bbox_valid(map_obb_bounds(t->pos, w, h, t->angle));
}

struct bbox map_text_bounds(const struct map_text *t)
{
    if (!map_text_valid(t)) return map_bbox_invalid();
    double w = 0.0, h = 0.0;
    if (!map_text_box_size(t, &w, &h)) return map_bbox_invalid();
    return map_obb_bounds(t->pos, w, h, t->angle);
}

bool map_text_contains(const struct map_text *t, struct pt world, double tol)
{
    if (!map_text_valid(t)) return false;
    double w = 0.0, h = 0.0;
    if (!map_text_box_size(t, &w, &h)) return false;
    return map_obb_contains(t->pos, w, h, t->angle, world, tol);
}

bool map_text_transform(
        struct map_text *t, struct pt pivot, double d_angle, double scale_factor)
{
    if (!map_text_valid(t) || !f64_is_pos(scale_factor)) return false;

    struct pt next_pos = t->pos;
    double next_angle = t->angle;
    if (!map_transform_pose(&next_pos, &next_angle, pivot, d_angle, scale_factor))
        return false;

    double next_size = locus_bound(
            t->font.size * scale_factor, map_text_min_size, map_text_max_size);
    double ratio = next_size / t->font.size;
    double next_cw = t->cached_dim.w > 0.0 ? t->cached_dim.w * ratio : 0.0;
    double next_ch = t->cached_dim.h > 0.0 ? t->cached_dim.h * ratio : 0.0;
    if (!f64_all_finite(next_size, next_cw, next_ch)) return false;

    struct map_text cand = *t;
    cand.pos = next_pos;
    cand.angle = next_angle;
    cand.font.size = next_size;
    cand.cached_dim.w = next_cw;
    cand.cached_dim.h = next_ch;
    if (!map_text_valid(&cand)) return false;

    t->pos = next_pos;
    t->angle = next_angle;
    t->font.size = next_size;
    t->cached_dim.w = next_cw;
    t->cached_dim.h = next_ch;
    return true;
}
