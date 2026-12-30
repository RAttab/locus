/* map_resize.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// non-destructive 4-edge resize & shift hooks
// -----------------------------------------------------------------------------

void map_add_shift_hook(struct map *m, map_shift_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->shift_hooks.len; ++i) {
        if (m->shift_hooks.v[i].fn == fn && m->shift_hooks.v[i].ctx == ctx)
            return;
    }
    arr_push(&m->shift_hooks, ((struct map_shift_hook) { .fn = fn, .ctx = ctx }));
}

void map_del_shift_hook(struct map *m, map_shift_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->shift_hooks.len; ++i) {
        if (m->shift_hooks.v[i].fn == fn && m->shift_hooks.v[i].ctx == ctx) {
            arr_erase(&m->shift_hooks, i);
            return;
        }
    }
}

static bool map_resize_dims_ok(
        const struct map *m,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom,
        uint32_t *out_w, uint32_t *out_h)
{
    int64_t new_w = (int64_t) m->grid.w + (int64_t) d_left + (int64_t) d_right;
    int64_t new_h = (int64_t) m->grid.h + (int64_t) d_top + (int64_t) d_bottom;
    if (new_w < 1 || new_w > (int64_t) map_grid_max_dim) return false;
    if (new_h < 1 || new_h > (int64_t) map_grid_max_dim) return false;
    if (out_w) *out_w = (uint32_t) new_w;
    if (out_h) *out_h = (uint32_t) new_h;
    return true;
}

static void map_resize_fire_hooks(struct map *m, double dx, double dy)
{
    if (!m->shift_hooks.len) return;

    struct map_shift_hook stack_buf[16];
    locus_cleanup(arr_cleanup) arr(struct map_shift_hook) heap_buf = {0};
    const struct map_shift_hook *hooks = stack_buf;
    size_t n = m->shift_hooks.len;
    if (n <= array_len(stack_buf)) {
        memcpy(stack_buf, m->shift_hooks.v, n * sizeof(stack_buf[0]));
    }
    else {
        arr_append(&heap_buf, m->shift_hooks.v, n);
        hooks = heap_buf.v;
    }

    for (size_t i = 0; i < n; ++i)
        hooks[i].fn(m, dx, dy, hooks[i].ctx);
}

static bool map_brushes_can_shift(const struct map *m, int64_t d_left, int64_t d_top)
{
    for (size_t i = 0; i < m->levels.len; ++i) {
        const struct map_level *lvl = &m->levels.v[i];
        for (size_t j = 0; j < lvl->brushes.len; ++j) {
            int32_t nx = 0, ny = 0;
            if (ckd_add(&nx, lvl->brushes.v[j].origin.x, d_left) ||
                ckd_add(&ny, lvl->brushes.v[j].origin.y, d_top))
                return false;
        }
    }
    return true;
}

static void map_shift_level_entities(
        struct map *m, struct map_level *lvl, int64_t d_left, int64_t d_top)
{
    double dx = (double) d_left;
    double dy = (double) d_top;
    for (size_t i = 0; i < lvl->paths.len; ++i) {
        (void) map_curve_shift(&lvl->paths.v[i].curve, dx, dy);
        lvl->paths.v[i].gen = ++m->edit_gen;
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        (void) map_curve_shift(&lvl->walls.v[i].curve, dx, dy);
        lvl->walls.v[i].gen = ++m->edit_gen;
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        struct map_area *a = &lvl->areas.v[i];
        (void) map_area_shift(a, dx, dy);
        a->gen = ++m->edit_gen;
        for (size_t j = 0; j < a->ops.len; ++j)
            a->ops.v[j].gen = ++m->edit_gen;
    }
    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        lvl->brushes.v[i].origin.x = (int32_t) ((int64_t) lvl->brushes.v[i].origin.x + d_left);
        lvl->brushes.v[i].origin.y = (int32_t) ((int64_t) lvl->brushes.v[i].origin.y + d_top);
    }

    struct pt delta = make_pt(dx, dy);
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id == map_id_nil)
            ptl->pos = pt_add(ptl->pos, delta);
    }
    for (size_t i = 0; i < lvl->objects.len; ++i)
        lvl->objects.v[i].pos = pt_add(lvl->objects.v[i].pos, delta);
    for (size_t i = 0; i < lvl->texts.len; ++i)
        lvl->texts.v[i].pos = pt_add(lvl->texts.v[i].pos, delta);
    for (size_t i = 0; i < lvl->lights.len; ++i)
        lvl->lights.v[i].pos = pt_add(lvl->lights.v[i].pos, delta);
}

static bool map_shift_all_levels(struct map *m, int64_t d_left, int64_t d_top)
{
    if (!map_brushes_can_shift(m, d_left, d_top)) return false;

    double dx = (double) d_left;
    double dy = (double) d_top;
    for (size_t i = 0; i < m->levels.len; ++i) {
        if (bvh_shift(&m->levels.v[i].spatial, dx, dy)) continue;
        for (size_t j = 0; j < i; ++j)
            (void) bvh_shift(&m->levels.v[j].spatial, -dx, -dy);
        return false;
    }
    for (size_t i = 0; i < m->levels.len; ++i)
        map_shift_level_entities(m, &m->levels.v[i], d_left, d_top);
    return true;
}

bool map_resize(
        struct map *m,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    assert(m);
    uint32_t new_w = 0, new_h = 0;
    if (!map_resize_dims_ok(m, d_left, d_top, d_right, d_bottom, &new_w, &new_h))
        return false;

    if (d_left == 0 && d_top == 0) {
        m->grid.w = new_w;
        m->grid.h = new_h;
        return true;
    }

    if (!map_shift_all_levels(m, d_left, d_top)) return false;

    m->grid.w = new_w;
    m->grid.h = new_h;
    map_resize_fire_hooks(m, (double) d_left, (double) d_top);
    return true;
}

struct map_resize_box
{
    bvh_node node;
    uint64_t val;
    struct bbox tight;
};
typedef arr(struct map_resize_box) map_resize_box_arr;

struct map_resize_curve_snap
{
    map_id id;
    struct { uint32_t off, len; } pt;
    uint32_t seg_len;
};

struct map_resize_pos_snap
{
    map_id id;
    struct pt pos;
};

struct map_resize_area_snap
{
    map_id id;
    struct pt origin;
};

struct map_resize_area_curve_snap
{
    map_id area_id;
    uint32_t ring_id;
    uint32_t seg_len;
    struct { uint32_t off, len; } pt;
};

struct map_resize_brush_snap
{
    map_id id;
    int32_t x, y;
};

struct map_resize_lvl
{
    map_id level_id;
    map_resize_box_arr boxes;
    arr(struct map_resize_curve_snap) curves;
    arr(struct map_resize_pos_snap) portals;
    arr(struct map_resize_pos_snap) objects;
    arr(struct map_resize_pos_snap) texts;
    arr(struct map_resize_pos_snap) lights;
    arr(struct map_resize_area_snap) areas;
    arr(struct map_resize_area_curve_snap) area_curves;
    arr(struct map_resize_brush_snap) brushes;
    pt_arr pts;
};

struct map_resize_cmd
{
    struct { int32_t left, top, right, bottom; } delta;
    struct { uint32_t w, h; } old;
    arr(struct map_resize_lvl) levels;
};

static bool map_resize_cmd_apply(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    return map_resize(
            (struct map *) doc,
            c->delta.left, c->delta.top, c->delta.right, c->delta.bottom);
}

static void map_resize_restore_curve_pts(
        struct map_curve *cv, const struct pt *src, uint32_t pt_len, uint32_t seg_len)
{
    if (!cv || cv->pts.len != pt_len || cv->segs.len != seg_len) return;
    for (size_t k = 0; k < pt_len; ++k)
        cv->pts.v[k].pos = src[k];
    const struct pt *seg_src = src + pt_len;
    for (size_t k = 0; k < seg_len; ++k) {
        cv->segs.v[k].c1 = seg_src[k * 2];
        cv->segs.v[k].c2 = seg_src[k * 2 + 1];
    }
}

static void map_resize_restore_level_snap(
        struct map *m, struct map_level *lvl, const struct map_resize_lvl *snap)
{
    const map_resize_box_arr *boxes = &snap->boxes;
    for (size_t j = 0; j < boxes->len; ++j) {
        bvh_node node = boxes->v[j].node;
        if (bvh_valid(&lvl->spatial, node) &&
            bvh_val(&lvl->spatial, node) == boxes->v[j].val)
        {
            (void) bvh_update(&lvl->spatial, node, boxes->v[j].tight);
        }
    }

    for (size_t j = 0; j < snap->curves.len; ++j) {
        const struct map_resize_curve_snap *cs = &snap->curves.v[j];
        map_resize_restore_curve_pts(
                map_entity_curve(m, cs->id), &snap->pts.v[cs->pt.off],
                cs->pt.len, cs->seg_len);
    }

    for (size_t j = 0; j < snap->areas.len; ++j) {
        struct map_area *area = map_area_get(m, snap->areas.v[j].id);
        if (area) area->origin = snap->areas.v[j].origin;
    }
    for (size_t j = 0; j < snap->area_curves.len; ++j) {
        const struct map_resize_area_curve_snap *acs = &snap->area_curves.v[j];
        struct map_area *area = map_area_get(m, acs->area_id);
        struct map_area_ring *ring = area ? map_area_ring_find(area, acs->ring_id) : nullptr;
        if (ring) {
            map_resize_restore_curve_pts(
                    &ring->curve, &snap->pts.v[acs->pt.off],
                    acs->pt.len, acs->seg_len);
        }
    }

    for (size_t j = 0; j < snap->portals.len; ++j) {
        struct map_portal *ptl = map_portal_get(m, snap->portals.v[j].id);
        if (ptl && ptl->host.id == map_id_nil)
            ptl->pos = snap->portals.v[j].pos;
    }
    for (size_t j = 0; j < snap->objects.len; ++j) {
        struct map_object *obj = map_object_get(m, snap->objects.v[j].id);
        if (obj) obj->pos = snap->objects.v[j].pos;
    }
    for (size_t j = 0; j < snap->texts.len; ++j) {
        struct map_text *txt = map_text_get(m, snap->texts.v[j].id);
        if (txt) txt->pos = snap->texts.v[j].pos;
    }
    for (size_t j = 0; j < snap->lights.len; ++j) {
        struct map_light *light = map_light_get(m, snap->lights.v[j].id);
        if (light) light->pos = snap->lights.v[j].pos;
    }
    for (size_t j = 0; j < snap->brushes.len; ++j) {
        struct map_brush *br = map_brush_get(m, snap->brushes.v[j].id);
        if (br) {
            br->origin.x = snap->brushes.v[j].x;
            br->origin.y = snap->brushes.v[j].y;
        }
    }
}

static bool map_resize_cmd_revert(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    struct map *m = doc;
    assert(m);

    if (c->delta.left == 0 && c->delta.top == 0) {
        m->grid.w = c->old.w;
        m->grid.h = c->old.h;
        return true;
    }

    if (!map_shift_all_levels(m, -(int64_t) c->delta.left, -(int64_t) c->delta.top))
        return false;

    m->grid.w = c->old.w;
    m->grid.h = c->old.h;

    for (size_t i = 0; i < c->levels.len; ++i) {
        struct map_level *lvl = map_level(m, c->levels.v[i].level_id);
        if (lvl) map_resize_restore_level_snap(m, lvl, &c->levels.v[i]);
    }

    map_resize_fire_hooks(m, -(double) c->delta.left, -(double) c->delta.top);
    return true;
}

static void map_resize_cmd_free(void *raw)
{
    struct map_resize_cmd *c = raw;
    if (!c) return;
    for (size_t i = 0; i < c->levels.len; ++i) {
        arr_free(&c->levels.v[i].boxes);
        arr_free(&c->levels.v[i].curves);
        arr_free(&c->levels.v[i].portals);
        arr_free(&c->levels.v[i].objects);
        arr_free(&c->levels.v[i].texts);
        arr_free(&c->levels.v[i].lights);
        arr_free(&c->levels.v[i].areas);
        arr_free(&c->levels.v[i].area_curves);
        arr_free(&c->levels.v[i].brushes);
        arr_free(&c->levels.v[i].pts);
    }
    arr_free(&c->levels);
    mem_free(c);
}

static size_t map_resize_cmd_bytes(const void *raw)
{
    const struct map_resize_cmd *c = raw;
    size_t total = sizeof(*c) + c->levels.cap * sizeof(c->levels.v[0]);
    for (size_t i = 0; i < c->levels.len; ++i) {
        const struct map_resize_lvl *l = &c->levels.v[i];
        total += l->boxes.cap * sizeof(l->boxes.v[0]);
        total += l->curves.cap * sizeof(l->curves.v[0]);
        total += l->portals.cap * sizeof(l->portals.v[0]);
        total += l->objects.cap * sizeof(l->objects.v[0]);
        total += l->texts.cap * sizeof(l->texts.v[0]);
        total += l->lights.cap * sizeof(l->lights.v[0]);
        total += l->areas.cap * sizeof(l->areas.v[0]);
        total += l->area_curves.cap * sizeof(l->area_curves.v[0]);
        total += l->brushes.cap * sizeof(l->brushes.v[0]);
        total += l->pts.cap * sizeof(l->pts.v[0]);
    }
    return total;
}

static const struct hist_ops map_resize_hist_ops = {
    .apply = map_resize_cmd_apply,
    .revert = map_resize_cmd_revert,
    .free = map_resize_cmd_free,
    .size_bytes = map_resize_cmd_bytes,
};

static uint32_t map_resize_push_curve_pts(
        struct map_resize_lvl *snap, const struct map_curve *cv)
{
    uint32_t off = (uint32_t) snap->pts.len;
    arr_reserve(&snap->pts, snap->pts.len + cv->pts.len + cv->segs.len * 2);
    for (size_t i = 0; i < cv->pts.len; ++i)
        arr_push(&snap->pts, cv->pts.v[i].pos);
    for (size_t i = 0; i < cv->segs.len; ++i) {
        arr_push(&snap->pts, cv->segs.v[i].c1);
        arr_push(&snap->pts, cv->segs.v[i].c2);
    }
    return off;
}

static void map_resize_snap_curve(
        struct map_resize_lvl *snap, map_id id, const struct map_curve *cv)
{
    uint32_t off = map_resize_push_curve_pts(snap, cv);
    arr_push(&snap->curves, ((struct map_resize_curve_snap) {
        .id = id,
        .pt = { .off = off, .len = (uint32_t) cv->pts.len },
        .seg_len = (uint32_t) cv->segs.len,
    }));
}

static struct map_resize_lvl map_resize_snapshot_level(const struct map_level *lvl)
{
    struct map_resize_lvl snap = { .level_id = lvl->id };
    arr_reserve(&snap.boxes, lvl->spatial.len);
    for (size_t s = 1; s < lvl->spatial.pool.len; ++s) {
        const struct bvh_node_data *nd = &lvl->spatial.pool.v[s];
        if (nd->height != 0) continue;
        arr_push(&snap.boxes, ((struct map_resize_box) {
            .node = (bvh_node) s,
            .val = nd->val,
            .tight = nd->tight,
        }));
    }

    arr_reserve(&snap.curves, lvl->paths.len + lvl->walls.len);
    for (size_t i = 0; i < lvl->paths.len; ++i)
        map_resize_snap_curve(&snap, lvl->paths.v[i].id, &lvl->paths.v[i].curve);
    for (size_t i = 0; i < lvl->walls.len; ++i)
        map_resize_snap_curve(&snap, lvl->walls.v[i].id, &lvl->walls.v[i].curve);

    arr_reserve(&snap.areas, lvl->areas.len);
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *area = &lvl->areas.v[i];
        arr_push(&snap.areas, ((struct map_resize_area_snap) {
            .id = area->id,
            .origin = area->origin,
        }));
        for (size_t r = 0; r < area->rings.len; ++r) {
            const struct map_area_ring *ring = &area->rings.v[r];
            uint32_t off = map_resize_push_curve_pts(&snap, &ring->curve);
            arr_push(&snap.area_curves, ((struct map_resize_area_curve_snap) {
                .area_id = area->id,
                .ring_id = ring->id,
                .seg_len = (uint32_t) ring->curve.segs.len,
                .pt = { .off = off, .len = (uint32_t) ring->curve.pts.len },
            }));
        }
    }

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host.id != map_id_nil) continue;
        arr_push(&snap.portals, ((struct map_resize_pos_snap) {
            .id = ptl->id,
            .pos = ptl->pos,
        }));
    }
    arr_reserve(&snap.objects, lvl->objects.len);
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        arr_push(&snap.objects, ((struct map_resize_pos_snap) {
            .id = lvl->objects.v[i].id,
            .pos = lvl->objects.v[i].pos,
        }));
    }
    arr_reserve(&snap.texts, lvl->texts.len);
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        arr_push(&snap.texts, ((struct map_resize_pos_snap) {
            .id = lvl->texts.v[i].id,
            .pos = lvl->texts.v[i].pos,
        }));
    }
    arr_reserve(&snap.lights, lvl->lights.len);
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        arr_push(&snap.lights, ((struct map_resize_pos_snap) {
            .id = lvl->lights.v[i].id,
            .pos = lvl->lights.v[i].pos,
        }));
    }
    arr_reserve(&snap.brushes, lvl->brushes.len);
    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        arr_push(&snap.brushes, ((struct map_resize_brush_snap) {
            .id = lvl->brushes.v[i].id,
            .x = lvl->brushes.v[i].origin.x,
            .y = lvl->brushes.v[i].origin.y,
        }));
    }
    return snap;
}

hist_id map_hist_resize(
        struct map *m, struct hist_tree *hist,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    assert(m && hist);
    if (!d_left && !d_top && !d_right && !d_bottom) return hist_id_nil;
    if (!map_resize_dims_ok(m, d_left, d_top, d_right, d_bottom, nullptr, nullptr))
        return hist_id_nil;

    struct map_resize_cmd *cmd = mem_alloc_t(cmd);
    cmd->delta = (typeof(cmd->delta)) { d_left, d_top, d_right, d_bottom };
    cmd->old = (typeof(cmd->old)) { m->grid.w, m->grid.h };

    if (d_left != 0 || d_top != 0) {
        arr_reserve(&cmd->levels, m->levels.len);
        for (size_t i = 0; i < m->levels.len; ++i)
            arr_push(&cmd->levels, map_resize_snapshot_level(&m->levels.v[i]));
    }

    if (!map_resize(m, d_left, d_top, d_right, d_bottom)) {
        map_resize_cmd_free(cmd);
        return hist_id_nil;
    }

    return hist_push(hist, m, &map_resize_hist_ops, cmd, (struct hist_push_opts) {
        .label = str_lit("Resize Map"),
        .already_applied = true,
    });
}
