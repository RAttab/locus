/* write.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared enum tables & writer metadata
// -----------------------------------------------------------------------------

struct io_sexpr_w_meta
{
    bool by_seq;
    uint32_t local_id;
    uint32_t group_local_id;
    uint32_t host_local_id;
    uint32_t area_op_ix;
    struct str layer_name;
    const strbuf_arr *op_layer_names;
    const struct map *map;
};

static struct str io_join_str(enum path_join j)
{
    switch (j)
    {
    case path_join_miter: { return str_lit("miter"); }
    case path_join_bevel: { return str_lit("bevel"); }
    case path_join_round: { return str_lit("round"); }
    default:              { return str_lit("?"); }
    }
}

static struct str io_end_style_str(enum path_end_style s)
{
    switch (s)
    {
    case path_end_none:     { return str_lit("none"); }
    case path_end_fade:     { return str_lit("fade"); }
    case path_end_triangle: { return str_lit("triangle"); }
    default:                { return str_lit("?"); }
    }
}

static struct str io_taper_mode_str(enum path_taper_mode m)
{
    switch (m)
    {
    case path_taper_len:      { return str_lit("len"); }
    case path_taper_last_seg: { return str_lit("last-seg"); }
    default:                  { return str_lit("?"); }
    }
}

static struct str io_seg_kind_str(enum map_seg_kind k)
{
    switch (k)
    {
    case map_seg_line:  { return str_lit("line"); }
    case map_seg_bulge: { return str_lit("bulge"); }
    case map_seg_quad:  { return str_lit("quad"); }
    case map_seg_cubic: { return str_lit("cubic"); }
    default:            { return str_lit("?"); }
    }
}

static struct str io_wall_height_str(enum map_wall_height h)
{
    switch (h)
    {
    case map_wall_height_infinite: { return str_lit("infinite"); }
    case map_wall_height_layer:    { return str_lit("layer"); }
    default:                       { return str_lit("?"); }
    }
}

static struct str io_wall_light_str(enum map_wall_light l)
{
    switch (l)
    {
    case map_wall_light_opaque:      { return str_lit("opaque"); }
    case map_wall_light_translucent: { return str_lit("translucent"); }
    case map_wall_light_none:        { return str_lit("none"); }
    default:                         { return str_lit("?"); }
    }
}

static struct str io_portal_light_str(enum map_portal_light s)
{
    switch (s)
    {
    case map_portal_closed: { return str_lit("closed"); }
    case map_portal_open:   { return str_lit("open"); }
    case map_portal_window: { return str_lit("window"); }
    default:                { return str_lit("?"); }
    }
}

static struct str io_area_op_kind_str(enum map_area_op_kind k)
{
    switch (k)
    {
    case map_area_op_floor:   { return str_lit("floor"); }
    case map_area_op_wall:    { return str_lit("wall"); }
    case map_area_op_path:    { return str_lit("path"); }
    case map_area_op_scatter: { return str_lit("scatter"); }
    default:                  { return str_lit("?"); }
    }
}

static struct str io_target_mode_str(enum map_area_target_mode m)
{
    switch (m)
    {
    case map_area_target_all:  { return str_lit("all"); }
    case map_area_target_pick: { return str_lit("pick"); }
    default:                   { return str_lit("?"); }
    }
}


// -----------------------------------------------------------------------------
// URI validation & primitive, curve, & style writers
// -----------------------------------------------------------------------------

static bool io_uri_path_valid(struct str s)
{
    for (size_t i = 0; i < s.len; ++i) {
        if ((unsigned char) s.str[i] < 0x20) return false;
    }
    return true;
}

static void io_uri_check_cb(
        void *ctx, enum io_asset_slot, const struct map_asset_ref *ref, map_id)
{
    bool *ok = ctx;
    if (*ok && ref && !io_uri_path_valid(strbuf_str(&ref->uri)))
        *ok = false;
}

static void io_w_pt(struct writer *w, const char *key, struct pt p)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_f64(w, p.x);
    writer_f64(w, p.y);
    writer_close(w);
}

static void io_w_asset(
        struct writer *w, const char *key, const struct map_asset_ref *a)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_path(w, strbuf_str(&a->uri));
    writer_u64(w, a->w);
    writer_u64(w, a->h);
    writer_close(w);
}

static void io_w_curve(struct writer *w, const struct map_curve *c)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "curve");
    writer_field_bool(w, "closed", c->closed);
    writer_field_bool(w, "catmull", c->catmull_rom);

    writer_open_nl(w);
    writer_sym_cstr(w, "pts");
    for (size_t i = 0; i < c->pts.len; ++i) {
        const struct map_curve_pt *pt = &c->pts.v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "pt");
        writer_f64(w, pt->pos.x);
        writer_f64(w, pt->pos.y);
        writer_f64(w, pt->fillet);
        writer_bool(w, pt->smooth);
        writer_close(w);
    }
    writer_close(w);

    bool has_non_line = false;
    for (size_t i = 0; i < c->segs.len; ++i) {
        if (c->segs.v[i].kind != map_seg_line) { has_non_line = true; break; }
    }
    if (has_non_line) {
        writer_open_nl(w);
        writer_sym_cstr(w, "segs");
        for (size_t i = 0; i < c->segs.len; ++i) {
            const struct map_curve_seg *s = &c->segs.v[i];
            writer_open_nl(w);
            writer_sym_cstr(w, "seg");
            writer_sym(w, io_seg_kind_str(s->kind));
            if (s->kind == map_seg_bulge) {
                writer_f64(w, s->bulge);
            }
            else if (s->kind == map_seg_quad) {
                writer_f64(w, s->c1.x);
                writer_f64(w, s->c1.y);
            }
            else if (s->kind == map_seg_cubic) {
                writer_f64(w, s->c1.x);
                writer_f64(w, s->c1.y);
                writer_f64(w, s->c2.x);
                writer_f64(w, s->c2.y);
            }
            writer_close(w);
        }
        writer_close(w);
    }
    writer_close(w);
}

static void io_w_end_opts(
        struct writer *w, const char *key, const struct path_end_opts *e)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_sym(w, io_end_style_str(e->style));
    writer_sym(w, io_taper_mode_str(e->mode));
    if (e->mode == path_taper_len) writer_f64(w, e->len);
    writer_close(w);
}

static void io_w_path_style(
        struct writer *w, const struct map_path_style *s)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "style");
    io_w_asset(w, "asset", &s->asset);
    writer_field_f64(w, "scale", s->scale);
    if (s->join == path_join_miter)
        writer_field_f64(w, "miter-limit", s->miter_limit);
    writer_field_bool(w, "flip", s->flip);
    writer_field_sym(w, "join", io_join_str(s->join));
    writer_field_rgba(w, "tint", s->tint);
    if (s->ends.start.style != path_end_none) io_w_end_opts(w, "start", &s->ends.start);
    if (s->ends.end.style != path_end_none) io_w_end_opts(w, "end", &s->ends.end);
    writer_close(w);
}

static void io_w_wall_style(
        struct writer *w, const struct map_wall_style *s)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "style");
    io_w_asset(w, "asset", &s->asset);
    writer_field_f64(w, "scale", s->scale);
    if (s->join == path_join_miter)
        writer_field_f64(w, "miter-limit", s->miter_limit);
    writer_field_sym(w, "join", io_join_str(s->join));
    writer_field_bool(w, "flip", s->flip);
    writer_field_rgba(w, "tint", s->tint);

    if (s->end_cap.enabled && !strbuf_empty(&s->end_cap.asset.uri)) {
        writer_open_nl(w);
        writer_sym_cstr(w, "end-cap");
        io_w_asset(w, "asset", &s->end_cap.asset);
        writer_close(w);
    }

    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    writer_field_sym(w, "height", io_wall_height_str(s->light.height));
    writer_field_sym(w, "mode", io_wall_light_str(s->light.mode));
    if (s->light.mode == map_wall_light_translucent) {
        writer_field_rgba(w, "tint", s->light.tint);
        writer_field_f64(w, "opacity", s->light.opacity);
    }
    writer_close(w);
    writer_close(w);
}


// -----------------------------------------------------------------------------
// entity & lighting writers
// -----------------------------------------------------------------------------

static void io_w_entity_meta(
        struct writer *w, const struct io_sexpr_w_meta *m,
        map_id id, map_id group_id, map_id layer_id,
        bool has_layer, bool has_group)
{
    if (m->by_seq) {
        writer_field_u64(w, "id", map_id_seq(id));
        if (has_layer) writer_field_u64(w, "layer", map_id_seq(layer_id));
        if (has_group && group_id != map_id_nil)
            writer_field_u64(w, "group", map_id_seq(group_id));
        return;
    }

    writer_field_u64(w, "local-id", m->local_id);
    if (has_group && m->group_local_id != 0)
        writer_field_u64(w, "group", m->group_local_id);
    if (has_layer) writer_field_str(w, "layer", m->layer_name);
}

static void io_w_object(
        struct writer *w, const struct map_object *o, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "object");
    io_w_entity_meta(w, m, o->id, o->group_id, o->layer_id, true, true);
    if (!strbuf_empty(&o->name)) writer_field_str(w, "name", strbuf_str(&o->name));
    io_w_asset(w, "asset", &o->asset);
    io_w_pt(w, "pos", o->pos);
    writer_field_f64(w, "angle", o->angle);
    writer_field_f64(w, "scale", o->scale);

    writer_open_nl(w);
    writer_sym_cstr(w, "flip");
    writer_bool(w, o->flip.x);
    writer_bool(w, o->flip.y);
    writer_close(w);

    writer_field_rgba(w, "tint", o->tint);
    if (o->custom_color.a > 0) writer_field_rgba(w, "custom-color", o->custom_color);
    writer_close(w);
}

static void io_w_text(
        struct writer *w, const struct map_text *t, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "text");
    io_w_entity_meta(w, m, t->id, t->group_id, t->layer_id, true, true);
    writer_field_str(w, "body", strbuf_str(&t->text));
    writer_field_str(w, "family", strbuf_str(&t->font.family));
    writer_field_str(w, "style", strbuf_str(&t->font.style));
    writer_field_f64(w, "size", t->font.size);
    writer_field_sym(w, "align", map_text_align_str(t->font.align));
    io_w_pt(w, "pos", t->pos);
    writer_field_f64(w, "angle", t->angle);
    writer_field_rgba(w, "color", t->color);

    if (t->halo.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "halo");
        writer_field_rgba(w, "color", t->halo.color);
        writer_field_f64(w, "width", t->halo.width);
        writer_close(w);
    }

    if (t->box.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "box");
        writer_field_rgba(w, "fill", t->box.fill);
        writer_field_rgba(w, "border", t->box.border);
        writer_field_f64(w, "border-w", t->box.border_w);
        writer_field_f64(w, "padding", t->box.padding);
        writer_field_f64(w, "radius", t->box.radius);
        writer_close(w);
    }
    writer_close(w);
}

static void io_w_light(
        struct writer *w, const struct map_light *l, const struct io_sexpr_w_meta *m)
{
    bool has_cookie = !strbuf_empty(&l->cookie.uri);
    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    io_w_entity_meta(w, m, l->id, l->group_id, map_id_nil, false, true);
    writer_field_sym(w, "kind", map_light_kind_str(l->kind));
    writer_field_sym(w, "falloff", map_light_falloff_str(l->falloff));
    writer_field_bool(w, "enabled", l->enabled);
    if (l->style_bands) writer_field_u64(w, "style-bands", (uint64_t) l->style_bands);
    if (!strbuf_empty(&l->name)) writer_field_str(w, "name", strbuf_str(&l->name));
    if (has_cookie) io_w_asset(w, "cookie", &l->cookie);
    io_w_pt(w, "pos", l->pos);
    writer_field_f64(w, "z", (double) l->z);

    writer_open_nl(w);
    writer_sym_cstr(w, "radius");
    writer_field_f64(w, "outer", (double) l->radius.outer);
    writer_field_f64(w, "core", (double) l->radius.core);
    writer_field_f64(w, "source", (double) l->radius.source);
    writer_close(w);

    writer_field_f64(w, "intensity", (double) l->intensity);
    writer_field_rgba(w, "center", l->color.center);
    writer_field_rgba(w, "edge", l->color.edge);
    if (l->kind == map_light_cone || has_cookie)
        writer_field_f64(w, "angle", (double) l->angle);

    if (l->kind == map_light_cone) {
        writer_open_nl(w);
        writer_sym_cstr(w, "cone");
        writer_field_f64(w, "spread", (double) l->cone.spread);
        writer_field_f64(w, "soft", (double) l->cone.soft);
        writer_close(w);
    }
    writer_close(w);
}

static void io_w_portal_host(
        struct writer *w, const struct map_portal *p, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "host");
    if (!m->by_seq) {
        writer_u64(w, m->host_local_id);
        writer_u64(w, m->area_op_ix);
    }
    else if (p->host.id == map_id_nil) {
        writer_sym_cstr(w, "none");
    }
    else if (map_id_kind(p->host.id) == map_kind_wall) {
        writer_sym_cstr(w, "wall");
        writer_u64(w, map_id_seq(p->host.id));
    }
    else {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = m->map
            ? map_area_op_get_c(m->map, p->host.id, &area) : nullptr;
        assert(area && op);
        uint32_t op_ix = (uint32_t) (op - area->ops.v);
        writer_sym_cstr(w, "area-op");
        writer_u64(w, map_id_seq(area->id));
        writer_u64(w, op_ix);
    }
    writer_close(w);
}

static void io_w_portal(
        struct writer *w, const struct map_portal *p, const struct io_sexpr_w_meta *m)
{
    bool hosted = m->by_seq ? (p->host.id != map_id_nil) : (m->host_local_id != 0);
    writer_open_nl(w);
    writer_sym_cstr(w, "portal");
    if (m->by_seq) {
        writer_field_u64(w, "id", map_id_seq(p->id));
        writer_field_u64(w, "layer", map_id_seq(p->layer_id));
        if (p->group_id != map_id_nil)
            writer_field_u64(w, "group", map_id_seq(p->group_id));
        if (hosted) io_w_portal_host(w, p, m);
    }
    else {
        writer_field_u64(w, "local-id", m->local_id);
        if (m->group_local_id != 0)
            writer_field_u64(w, "group", m->group_local_id);
        if (hosted) io_w_portal_host(w, p, m);
        writer_field_str(w, "layer", m->layer_name);
    }
    if (!strbuf_empty(&p->name)) writer_field_str(w, "name", strbuf_str(&p->name));
    io_w_asset(w, "asset", &p->asset);
    if (hosted) {
        if (p->host.ring != 0) writer_field_u64(w, "ring", p->host.ring);

        writer_open_nl(w);
        writer_sym_cstr(w, "seg");
        writer_u64(w, p->host.seg.ix);
        writer_f64(w, p->host.seg.t);
        writer_close(w);

        writer_field_f64(w, "offset", p->host.offset);
    }
    io_w_pt(w, "pos", p->pos);
    writer_field_f64(w, "angle", p->angle);
    writer_field_f64(w, "scale", p->scale);
    writer_field_bool(w, "flipped", p->flipped);

    if (p->cut.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "cut");
        writer_f64(w, p->cut.scale);
        writer_close(w);
    }

    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    writer_sym(w, io_portal_light_str(p->light.state));
    if (p->light.state == map_portal_window) {
        writer_rgba(w, p->light.tint);
        writer_f64(w, p->light.opacity);
    }
    writer_close(w);
    writer_close(w);
}

static void io_w_path(
        struct writer *w, const struct map_path *p, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "path");
    io_w_entity_meta(w, m, p->id, p->group_id, p->layer_id, true, true);
    if (!strbuf_empty(&p->name)) writer_field_str(w, "name", strbuf_str(&p->name));
    io_w_curve(w, &p->curve);
    io_w_path_style(w, &p->style);
    writer_close(w);
}

static void io_w_wall(
        struct writer *w, const struct map_wall *wl, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "wall");
    io_w_entity_meta(w, m, wl->id, wl->group_id, wl->layer_id, true, true);
    if (!strbuf_empty(&wl->name)) writer_field_str(w, "name", strbuf_str(&wl->name));
    io_w_curve(w, &wl->curve);
    io_w_wall_style(w, &wl->style);
    writer_close(w);
}

static void io_w_group(
        struct writer *w, const struct map_group *g, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "group");
    io_w_entity_meta(w, m, g->id, g->group_id, map_id_nil, false, true);
    if (!strbuf_empty(&g->name)) writer_field_str(w, "name", strbuf_str(&g->name));
    if (m->by_seq) {
        writer_open_nl(w);
        writer_sym_cstr(w, "members");
        for (size_t i = 0; i < g->members.len; ++i) {
            map_id mid = g->members.v[i];
            writer_open_nl(w);
            writer_sym(w, map_kind_str(map_id_kind(mid)));
            writer_u64(w, map_id_seq(mid));
            writer_close(w);
        }
        writer_close(w);
    }
    writer_close(w);
}

static void io_w_area_scatter_op(
        struct writer *w, const struct map_area_scatter_op *sc)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "palette");
    for (size_t i = 0; i < sc->palette.len; ++i) {
        writer_open_nl(w);
        writer_sym_cstr(w, "entry");
        io_w_asset(w, "asset", &sc->palette.v[i].asset);
        writer_field_f64(w, "weight", sc->palette.v[i].weight);
        writer_close(w);
    }
    writer_close(w);
    writer_field_u64(w, "seed", sc->seed);
    writer_field_f64(w, "density", sc->density);
    writer_field_f64(w, "spread", sc->spread);
    io_w_pt(w, "scale", make_pt(sc->scale.min, sc->scale.max));
    io_w_pt(w, "rot", make_pt(sc->rot.min, sc->rot.max));
    writer_open_nl(w);
    writer_sym_cstr(w, "flip");
    writer_bool(w, sc->flip.h);
    writer_bool(w, sc->flip.v);
    writer_close(w);
    writer_field_bool(w, "contain", sc->contain);
    writer_field_rgba(w, "tint", sc->tint);
    if (sc->custom_color.a > 0) writer_field_rgba(w, "custom-color", sc->custom_color);
    writer_field_f64(w, "margin", sc->margin);
}

static void io_w_area_op(
        struct writer *w, const struct map_area_op *op,
        bool by_seq, struct str layer_name)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "op");
    if (by_seq) writer_field_u64(w, "id", map_id_seq(op->id));
    writer_field_sym(w, "kind", io_area_op_kind_str(op->kind));
    if (by_seq) writer_field_u64(w, "layer", map_id_seq(op->layer_id));
    else writer_field_str(w, "layer", layer_name);
    if (!strbuf_empty(&op->name)) writer_field_str(w, "name", strbuf_str(&op->name));

    writer_open_nl(w);
    writer_sym_cstr(w, "target");
    writer_sym(w, io_target_mode_str(op->target.mode));
    for (size_t i = 0; i < op->target.ring_ids.len; ++i)
        writer_u64(w, op->target.ring_ids.v[i]);
    writer_close(w);

    if (op->kind == map_area_op_floor) {
        io_w_asset(w, "asset", &op->floor.asset);
        writer_field_f64(w, "scale", op->floor.scale);
        writer_field_f64(w, "rotation", op->floor.rotation);
        writer_field_rgba(w, "tint", op->floor.tint);
        if (op->floor.border.enabled && !strbuf_empty(&op->floor.border.asset.uri)) {
            writer_open_nl(w);
            writer_sym_cstr(w, "border");
            io_w_asset(w, "asset", &op->floor.border.asset);
            writer_field_bool(w, "flip", op->floor.border.flip);
            writer_field_f64(w, "scale", op->floor.border.scale);
            writer_close(w);
        }
    }
    else if (op->kind == map_area_op_wall) {
        io_w_wall_style(w, &op->wall);
    }
    else if (op->kind == map_area_op_path) {
        io_w_path_style(w, &op->path);
    }
    else {
        io_w_area_scatter_op(w, &op->scatter);
    }
    writer_close(w);
}

static void io_w_area(
        struct writer *w, const struct map_area *a, const struct io_sexpr_w_meta *m)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "area");
    io_w_entity_meta(w, m, a->id, map_id_nil, map_id_nil, false, false);
    if (!strbuf_empty(&a->name)) writer_field_str(w, "name", strbuf_str(&a->name));
    writer_field_u64(w, "next-ring-id", a->next_ring_id);
    writer_field_bool(w, "roofed", a->roofed);
    io_w_pt(w, "origin", a->origin);

    writer_open_nl(w);
    writer_sym_cstr(w, "rings");
    for (size_t i = 0; i < a->rings.len; ++i) {
        writer_open_nl(w);
        writer_sym_cstr(w, "ring");
        writer_field_u64(w, "id", a->rings.v[i].id);
        io_w_curve(w, &a->rings.v[i].curve);
        writer_close(w);
    }
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "ops");
    for (size_t i = 0; i < a->ops.len; ++i) {
        struct str lname = (!m->by_seq && m->op_layer_names && i < m->op_layer_names->len)
            ? strbuf_str(&m->op_layer_names->v[i]) : str_nil();
        io_w_area_op(w, &a->ops.v[i], m->by_seq, lname);
    }
    writer_close(w);
    writer_close(w);
}

static void io_w_bundle_item(struct writer *w, const struct map_bundle_item *it)
{
    struct io_sexpr_w_meta m = {
        .by_seq = false,
        .local_id = it->local_id,
        .group_local_id = it->group_local_id,
        .host_local_id = it->host_local_id,
        .area_op_ix = it->area_op_ix,
        .layer_name = strbuf_str(&it->layer_name),
        .op_layer_names = &it->op_layer_names,
    };
    switch (it->kind)
    {
    case map_kind_object: { io_w_object(w, &it->object, &m); break; }
    case map_kind_text:   { io_w_text(w, &it->text, &m); break; }
    case map_kind_light:  { io_w_light(w, &it->light, &m); break; }
    case map_kind_portal: { io_w_portal(w, &it->portal, &m); break; }
    case map_kind_area:   { io_w_area(w, &it->area, &m); break; }
    case map_kind_group:  { io_w_group(w, &it->group, &m); break; }
    case map_kind_path:   { io_w_path(w, &it->path, &m); break; }
    case map_kind_wall:   { io_w_wall(w, &it->wall, &m); break; }
    default:              { assert(false); }
    }
}

static void io_w_light_amb(
        struct writer *w, const char *key, const struct map_light_amb *amb)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_field_rgba(w, "color", amb->color);
    writer_field_f64(w, "intensity", (double) amb->intensity);
    writer_close(w);
}

static void io_w_light_env(
        struct writer *w, const struct map_light_env *env)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "lighting");

    if (env->ambient.out.enabled || env->ambient.in.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "ambient");
        if (env->ambient.out.enabled) io_w_light_amb(w, "out", &env->ambient.out);
        if (env->ambient.in.enabled) io_w_light_amb(w, "in", &env->ambient.in);
        writer_close(w);
    }

    if (env->sun.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "sun");
        writer_field_rgba(w, "color", env->sun.color);
        writer_field_f64(w, "intensity", (double) env->sun.intensity);
        writer_field_f64(w, "indoor", (double) env->sun.indoor);
        writer_field_f64(w, "azimuth", (double) env->sun.azimuth);
        writer_field_f64(w, "elevation", (double) env->sun.elevation);
        writer_field_f64(w, "softness", (double) env->sun.softness);
        writer_close(w);
    }

    writer_open_nl(w);
    writer_sym_cstr(w, "shadows");
    writer_field_bool(w, "hard-walls", env->shadows.hard_walls);
    writer_field_bool(w, "obj-shadows", env->shadows.obj_shadows);
    writer_field_bool(w, "smooth-obj-edges", env->shadows.smooth_obj_edges);
    writer_field_bool(w, "soft-obj-shadows", env->shadows.soft_obj_shadows);
    writer_field_bool(w, "denoise-shadows", env->shadows.denoise_shadows);
    writer_close(w);

    if (env->ao.enabled) {
        writer_open_nl(w);
        writer_sym_cstr(w, "ao");
        writer_field_f64(w, "radius", (double) env->ao.radius);
        writer_field_f64(w, "strength", (double) env->ao.strength);
        writer_close(w);
    }

    writer_open_nl(w);
    writer_sym_cstr(w, "grade");
    writer_field_f64(w, "exposure", (double) env->grade.exposure);
    writer_field_f64(w, "knee", (double) env->grade.knee);
    writer_field_f64(w, "shadow-desat", (double) env->grade.shadow_desat);
    writer_field_f64(w, "shadow-floor", (double) env->grade.shadow_floor);
    writer_field_u64(w, "bands", env->grade.bands);
    if (env->grade.bands > 0) {
        writer_field_f64(w, "band-soft", (double) env->grade.band_soft);
        writer_field_sym(w, "band-scope", map_light_band_scope_str(env->grade.scope));
    }
    writer_close(w);
    writer_close(w);
}
