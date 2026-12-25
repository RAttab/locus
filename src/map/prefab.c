/* prefab.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// enum tables & metadata lifecycle
// -----------------------------------------------------------------------------

static struct str map_prefab_join_str(enum path_join j)
{
    switch (j)
    {
    case path_join_miter: { return str_lit("miter"); }
    case path_join_bevel: { return str_lit("bevel"); }
    case path_join_round: { return str_lit("round"); }
    default:              { return str_lit("?"); }
    }
}

static struct str map_prefab_end_style_str(enum path_end_style s)
{
    switch (s)
    {
    case path_end_none:     { return str_lit("none"); }
    case path_end_fade:     { return str_lit("fade"); }
    case path_end_triangle: { return str_lit("triangle"); }
    default:                { return str_lit("?"); }
    }
}

static struct str map_prefab_taper_mode_str(enum path_taper_mode m)
{
    switch (m)
    {
    case path_taper_len:      { return str_lit("len"); }
    case path_taper_last_seg: { return str_lit("last-seg"); }
    default:                  { return str_lit("?"); }
    }
}

static struct str map_prefab_seg_kind_str(enum map_seg_kind k)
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

static struct str map_prefab_wall_height_str(enum map_wall_height h)
{
    switch (h)
    {
    case map_wall_height_infinite: { return str_lit("infinite"); }
    case map_wall_height_layer:    { return str_lit("layer"); }
    default:                       { return str_lit("?"); }
    }
}

static struct str map_prefab_wall_light_str(enum map_wall_light l)
{
    switch (l)
    {
    case map_wall_light_opaque:      { return str_lit("opaque"); }
    case map_wall_light_translucent: { return str_lit("translucent"); }
    case map_wall_light_none:        { return str_lit("none"); }
    default:                         { return str_lit("?"); }
    }
}

static struct str map_prefab_portal_light_str(enum map_portal_light s)
{
    switch (s)
    {
    case map_portal_closed: { return str_lit("closed"); }
    case map_portal_open:   { return str_lit("open"); }
    case map_portal_window: { return str_lit("window"); }
    default:                { return str_lit("?"); }
    }
}

static struct str map_prefab_area_op_kind_str(enum map_area_op_kind k)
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

static struct str map_prefab_target_mode_str(enum map_area_target_mode m)
{
    switch (m)
    {
    case map_area_target_all:  { return str_lit("all"); }
    case map_area_target_pick: { return str_lit("pick"); }
    default:                   { return str_lit("?"); }
    }
}

void map_prefab_meta_free(struct map_prefab_meta *meta)
{
    if (!meta) return;
    strbuf_free(&meta->name);
    strbuf_arr_free(&meta->tags);
    *meta = (struct map_prefab_meta) {0};
}

bool map_prefab_dir(struct strbuf *out)
{
    if (!out) return false;
    strbuf_clear(out);
    struct str home = path_home();
    if (str_empty(home)) return false;
    path_join(out, home, str_lit(".locus/prefabs"));
    return true;
}


// -----------------------------------------------------------------------------
// writer helpers
// -----------------------------------------------------------------------------

static void map_prefab_w_pt(struct writer *w, const char *key, struct pt p)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_f64(w, p.x);
    writer_f64(w, p.y);
    writer_close(w);
}

static void map_prefab_w_rgba(struct writer *w, const char *key, struct rgba c)
{
    locus_cleanup(strbuf_free) struct strbuf hex = {0};
    rgba_fmt_hex(c, &hex);
    writer_field_str(w, key, strbuf_str(&hex));
}

static void map_prefab_w_asset(
        struct writer *w, const char *key, const struct map_asset_ref *a)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_str(w, strbuf_str(&a->uri));
    writer_u64(w, a->w);
    writer_u64(w, a->h);
    writer_close(w);
}

static void map_prefab_w_curve(struct writer *w, const struct map_curve *c)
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

    writer_open_nl(w);
    writer_sym_cstr(w, "segs");
    for (size_t i = 0; i < c->segs.len; ++i) {
        const struct map_curve_seg *s = &c->segs.v[i];
        writer_open_nl(w);
        writer_sym_cstr(w, "seg");
        writer_sym(w, map_prefab_seg_kind_str(s->kind));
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
    writer_close(w);
}

static void map_prefab_w_end_opts(
        struct writer *w, const char *key, const struct path_end_opts *e)
{
    writer_open_nl(w);
    writer_sym_cstr(w, key);
    writer_sym(w, map_prefab_end_style_str(e->style));
    writer_sym(w, map_prefab_taper_mode_str(e->mode));
    writer_f64(w, e->len);
    writer_close(w);
}

static void map_prefab_w_path_style(
        struct writer *w, const struct map_path_style *s)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "style");
    map_prefab_w_asset(w, "asset", &s->asset);
    writer_field_f64(w, "scale", s->scale);
    writer_field_f64(w, "miter-limit", s->miter_limit);
    writer_field_bool(w, "flip", s->flip);
    writer_field_sym(w, "join", map_prefab_join_str(s->join));
    map_prefab_w_rgba(w, "tint", s->tint);
    map_prefab_w_end_opts(w, "start", &s->ends.start);
    map_prefab_w_end_opts(w, "end", &s->ends.end);
    writer_close(w);
}

static void map_prefab_w_wall_style(
        struct writer *w, const struct map_wall_style *s)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "style");
    map_prefab_w_asset(w, "asset", &s->asset);
    writer_field_f64(w, "scale", s->scale);
    writer_field_f64(w, "miter-limit", s->miter_limit);
    writer_field_sym(w, "join", map_prefab_join_str(s->join));
    writer_field_bool(w, "flip", s->flip);
    map_prefab_w_rgba(w, "tint", s->tint);

    writer_open_nl(w);
    writer_sym_cstr(w, "end-cap");
    map_prefab_w_asset(w, "asset", &s->end_cap.asset);
    writer_field_bool(w, "enabled", s->end_cap.enabled);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    writer_field_sym(w, "height", map_prefab_wall_height_str(s->light.height));
    writer_field_sym(w, "mode", map_prefab_wall_light_str(s->light.mode));
    map_prefab_w_rgba(w, "tint", s->light.tint);
    writer_field_f64(w, "opacity", s->light.opacity);
    writer_close(w);
    writer_close(w);
}

static void map_prefab_w_object(
        struct writer *w, const struct map_bundle_item *it)
{
    const struct map_object *o = &it->object;
    writer_open_nl(w);
    writer_sym_cstr(w, "object");
    writer_field_u64(w, "local-id", it->local_id);
    writer_field_u64(w, "group", it->group_local_id);
    writer_field_str(w, "layer", strbuf_str(&it->layer_name));
    writer_field_str(w, "name", strbuf_str(&o->name));
    map_prefab_w_asset(w, "asset", &o->asset);
    map_prefab_w_pt(w, "pos", o->pos);
    writer_field_f64(w, "angle", o->angle);
    writer_field_f64(w, "scale", o->scale);

    writer_open_nl(w);
    writer_sym_cstr(w, "flip");
    writer_bool(w, o->flip.x);
    writer_bool(w, o->flip.y);
    writer_close(w);

    map_prefab_w_rgba(w, "tint", o->tint);
    map_prefab_w_rgba(w, "custom-color", o->custom_color);
    writer_close(w);
}

static void map_prefab_w_text(
        struct writer *w, const struct map_bundle_item *it)
{
    const struct map_text *t = &it->text;
    writer_open_nl(w);
    writer_sym_cstr(w, "text");
    writer_field_u64(w, "local-id", it->local_id);
    writer_field_u64(w, "group", it->group_local_id);
    writer_field_str(w, "layer", strbuf_str(&it->layer_name));
    writer_field_str(w, "body", strbuf_str(&t->text));
    writer_field_str(w, "family", strbuf_str(&t->font.family));
    writer_field_str(w, "style", strbuf_str(&t->font.style));
    writer_field_f64(w, "size", t->font.size);
    writer_field_sym(w, "align", map_text_align_str(t->font.align));
    map_prefab_w_pt(w, "pos", t->pos);
    writer_field_f64(w, "angle", t->angle);
    map_prefab_w_rgba(w, "color", t->color);

    writer_open_nl(w);
    writer_sym_cstr(w, "halo");
    writer_field_bool(w, "enabled", t->halo.enabled);
    map_prefab_w_rgba(w, "color", t->halo.color);
    writer_field_f64(w, "width", t->halo.width);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "box");
    writer_field_bool(w, "enabled", t->box.enabled);
    map_prefab_w_rgba(w, "fill", t->box.fill);
    map_prefab_w_rgba(w, "border", t->box.border);
    writer_field_f64(w, "border-w", t->box.border_w);
    writer_field_f64(w, "padding", t->box.padding);
    writer_field_f64(w, "radius", t->box.radius);
    writer_close(w);
    writer_close(w);
}

static void map_prefab_w_light(
        struct writer *w, const struct map_bundle_item *it)
{
    const struct map_light *l = &it->light;
    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    writer_field_u64(w, "local-id", it->local_id);
    writer_field_u64(w, "group", it->group_local_id);
    writer_field_sym(w, "kind", map_light_kind_str(l->kind));
    writer_field_sym(w, "falloff", map_light_falloff_str(l->falloff));
    writer_field_bool(w, "enabled", l->enabled);
    if (l->style_bands) writer_field_u64(w, "style-bands", (uint64_t) l->style_bands);
    writer_field_str(w, "name", strbuf_str(&l->name));
    map_prefab_w_asset(w, "cookie", &l->cookie);
    map_prefab_w_pt(w, "pos", l->pos);
    writer_field_f64(w, "z", (double) l->z);

    writer_open_nl(w);
    writer_sym_cstr(w, "radius");
    writer_field_f64(w, "outer", (double) l->radius.outer);
    writer_field_f64(w, "core", (double) l->radius.core);
    writer_field_f64(w, "source", (double) l->radius.source);
    writer_close(w);

    writer_field_f64(w, "intensity", (double) l->intensity);
    map_prefab_w_rgba(w, "center", l->color.center);
    map_prefab_w_rgba(w, "edge", l->color.edge);
    writer_field_f64(w, "angle", (double) l->angle);

    writer_open_nl(w);
    writer_sym_cstr(w, "cone");
    writer_field_f64(w, "spread", (double) l->cone.spread);
    writer_field_f64(w, "soft", (double) l->cone.soft);
    writer_close(w);

    writer_close(w);
}

static void map_prefab_w_portal(
        struct writer *w, const struct map_bundle_item *it)
{
    const struct map_portal *p = &it->portal;
    writer_open_nl(w);
    writer_sym_cstr(w, "portal");
    writer_field_u64(w, "local-id", it->local_id);
    writer_field_u64(w, "group", it->group_local_id);
    writer_open_nl(w);
    writer_sym_cstr(w, "host");
    writer_u64(w, it->host_local_id);
    writer_u64(w, it->area_op_ix);
    writer_close(w);
    writer_field_str(w, "layer", strbuf_str(&it->layer_name));
    writer_field_str(w, "name", strbuf_str(&p->name));
    map_prefab_w_asset(w, "asset", &p->asset);
    writer_field_u64(w, "ring", p->host.ring);

    writer_open_nl(w);
    writer_sym_cstr(w, "seg");
    writer_u64(w, p->host.seg.ix);
    writer_f64(w, p->host.seg.t);
    writer_close(w);

    writer_field_f64(w, "offset", p->host.offset);
    map_prefab_w_pt(w, "pos", p->pos);
    writer_field_f64(w, "angle", p->angle);
    writer_field_f64(w, "scale", p->scale);
    writer_field_bool(w, "flipped", p->flipped);

    writer_open_nl(w);
    writer_sym_cstr(w, "cut");
    writer_bool(w, p->cut.enabled);
    writer_f64(w, p->cut.scale);
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "light");
    writer_sym(w, map_prefab_portal_light_str(p->light.state));
    locus_cleanup(strbuf_free) struct strbuf hex = {0};
    rgba_fmt_hex(p->light.tint, &hex);
    writer_str(w, strbuf_str(&hex));
    writer_f64(w, p->light.opacity);
    writer_close(w);
    writer_close(w);
}

static void map_prefab_w_area_op(
        struct writer *w, const struct map_area_op *op, struct str layer_name)
{
    writer_open_nl(w);
    writer_sym_cstr(w, "op");
    writer_field_sym(w, "kind", map_prefab_area_op_kind_str(op->kind));
    writer_field_str(w, "layer", layer_name);
    writer_field_str(w, "name", strbuf_str(&op->name));

    writer_open_nl(w);
    writer_sym_cstr(w, "target");
    writer_sym(w, map_prefab_target_mode_str(op->target.mode));
    for (size_t i = 0; i < op->target.ring_ids.len; ++i)
        writer_u64(w, op->target.ring_ids.v[i]);
    writer_close(w);

    if (op->kind == map_area_op_floor) {
        map_prefab_w_asset(w, "asset", &op->floor.asset);
        writer_field_f64(w, "scale", op->floor.scale);
        writer_field_f64(w, "rotation", op->floor.rotation);
        map_prefab_w_rgba(w, "tint", op->floor.tint);
        writer_open_nl(w);
        writer_sym_cstr(w, "border");
        map_prefab_w_asset(w, "asset", &op->floor.border.asset);
        writer_field_bool(w, "enabled", op->floor.border.enabled);
        writer_field_bool(w, "flip", op->floor.border.flip);
        writer_field_f64(w, "scale", op->floor.border.scale);
        writer_close(w);
    }
    else if (op->kind == map_area_op_wall) {
        map_prefab_w_wall_style(w, &op->wall);
    }
    else if (op->kind == map_area_op_path) {
        map_prefab_w_path_style(w, &op->path);
    }
    else {
        const struct map_area_scatter_op *sc = &op->scatter;
        writer_open_nl(w);
        writer_sym_cstr(w, "palette");
        for (size_t i = 0; i < sc->palette.len; ++i) {
            writer_open_nl(w);
            writer_sym_cstr(w, "entry");
            map_prefab_w_asset(w, "asset", &sc->palette.v[i].asset);
            writer_field_f64(w, "weight", sc->palette.v[i].weight);
            writer_close(w);
        }
        writer_close(w);
        writer_field_u64(w, "seed", sc->seed);
        writer_field_f64(w, "density", sc->density);
        writer_field_f64(w, "spread", sc->spread);
        map_prefab_w_pt(w, "scale", make_pt(sc->scale.min, sc->scale.max));
        map_prefab_w_pt(w, "rot", make_pt(sc->rot.min, sc->rot.max));
        writer_open_nl(w);
        writer_sym_cstr(w, "flip");
        writer_bool(w, sc->flip.h);
        writer_bool(w, sc->flip.v);
        writer_close(w);
        writer_field_bool(w, "contain", sc->contain);
        map_prefab_w_rgba(w, "tint", sc->tint);
        map_prefab_w_rgba(w, "custom-color", sc->custom_color);
        writer_field_f64(w, "margin", sc->margin);
    }
    writer_close(w);
}

static void map_prefab_w_area(
        struct writer *w, const struct map_bundle_item *it)
{
    const struct map_area *a = &it->area;
    writer_open_nl(w);
    writer_sym_cstr(w, "area");
    writer_field_u64(w, "local-id", it->local_id);
    writer_field_str(w, "name", strbuf_str(&a->name));
    writer_field_u64(w, "next-ring-id", a->next_ring_id);
    writer_field_bool(w, "roofed", a->roofed);
    map_prefab_w_pt(w, "origin", a->origin);

    writer_open_nl(w);
    writer_sym_cstr(w, "rings");
    for (size_t i = 0; i < a->rings.len; ++i) {
        writer_open_nl(w);
        writer_sym_cstr(w, "ring");
        writer_field_u64(w, "id", a->rings.v[i].id);
        map_prefab_w_curve(w, &a->rings.v[i].curve);
        writer_close(w);
    }
    writer_close(w);

    writer_open_nl(w);
    writer_sym_cstr(w, "ops");
    for (size_t i = 0; i < a->ops.len; ++i)
        map_prefab_w_area_op(w, &a->ops.v[i], strbuf_str(&it->op_layer_names.v[i]));
    writer_close(w);
    writer_close(w);
}

static void map_prefab_w_item(
        struct writer *w, const struct map_bundle_item *it)
{
    switch (it->kind)
    {
    case map_kind_object: { map_prefab_w_object(w, it); break; }
    case map_kind_text:   { map_prefab_w_text(w, it); break; }
    case map_kind_light:  { map_prefab_w_light(w, it); break; }
    case map_kind_portal: { map_prefab_w_portal(w, it); break; }
    case map_kind_area:   { map_prefab_w_area(w, it); break; }
    case map_kind_group: {
        writer_open_nl(w);
        writer_sym_cstr(w, "group");
        writer_field_u64(w, "local-id", it->local_id);
        writer_field_u64(w, "group", it->group_local_id);
        writer_field_str(w, "name", strbuf_str(&it->group.name));
        writer_close(w);
        break;
    }
    case map_kind_path: {
        writer_open_nl(w);
        writer_sym_cstr(w, "path");
        writer_field_u64(w, "local-id", it->local_id);
        writer_field_u64(w, "group", it->group_local_id);
        writer_field_str(w, "layer", strbuf_str(&it->layer_name));
        writer_field_str(w, "name", strbuf_str(&it->path.name));
        map_prefab_w_curve(w, &it->path.curve);
        map_prefab_w_path_style(w, &it->path.style);
        writer_close(w);
        break;
    }
    case map_kind_wall: {
        writer_open_nl(w);
        writer_sym_cstr(w, "wall");
        writer_field_u64(w, "local-id", it->local_id);
        writer_field_u64(w, "group", it->group_local_id);
        writer_field_str(w, "layer", strbuf_str(&it->layer_name));
        writer_field_str(w, "name", strbuf_str(&it->wall.name));
        map_prefab_w_curve(w, &it->wall.curve);
        map_prefab_w_wall_style(w, &it->wall.style);
        writer_close(w);
        break;
    }
    default: { assert(false); }
    }
}


// -----------------------------------------------------------------------------
// save
// -----------------------------------------------------------------------------

bool map_prefab_save_mem(
        const struct map_bundle *bundle, const uint8_t *thumb_webp, size_t thumb_len,
        struct strbuf *out)
{
    if (!out) return false;
    strbuf_clear(out);
    if (!bundle || !map_bundle_valid(bundle)) return false;
    if (thumb_len > 0 && !thumb_webp) return false;

    locus_cleanup(map_bundle_free) struct map_bundle norm = map_bundle_clone(bundle);
    if (!map_bundle_shift(&norm, -bundle->origin.x, -bundle->origin.y))
        return false;

    locus_cleanup(config_close) struct config cfg = {0};
    struct writer *w = config_write_mem(&cfg, out);
    if (!w) return false;

    writer_open_form(w, "prefab");
    writer_field_u64(w, "version", map_prefab_version);
    writer_field_str(w, "name", strbuf_str(&norm.name));

    writer_open_nl(w);
    writer_sym_cstr(w, "tags");
    for (size_t i = 0; i < norm.tags.len; ++i)
        writer_str(w, strbuf_str(&norm.tags.v[i]));
    writer_close(w);

    map_prefab_w_pt(w, "dim", make_pt(norm.dim.w, norm.dim.h));

    if (thumb_len > 0) {
        locus_cleanup(strbuf_free) struct strbuf b64 = {0};
        b64_encode(thumb_webp, thumb_len, &b64);
        writer_field_str(w, "thumb", strbuf_str(&b64));
    }

    writer_open_nl(w);
    writer_sym_cstr(w, "items");
    for (size_t i = 0; i < norm.items.len; ++i)
        map_prefab_w_item(w, &norm.items.v[i]);
    writer_close(w);
    writer_close(w);

    return config_commit(&cfg);
}

bool map_prefab_save(
        struct str path, const struct map_bundle *bundle,
        const uint8_t *thumb_webp, size_t thumb_len)
{
    if (!path_is_valid(path)) return false;

    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    if (!map_prefab_save_mem(bundle, thumb_webp, thumb_len, &buf))
        return false;
    if (buf.len > map_prefab_max_bytes) return false;

    struct str parent = path_parent(path);
    if (parent.len && !dir_create_all(parent)) return false;

    return file_write_atomic(path, buf.str, buf.len, false);
}
