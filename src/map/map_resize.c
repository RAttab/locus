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

static void map_shift_level_entities(struct map_level *lvl, double dx, double dy)
{
    for (size_t i = 0; i < lvl->paths.len; ++i)
        map_curve_shift(&lvl->paths.v[i].curve, dx, dy);
    for (size_t i = 0; i < lvl->walls.len; ++i)
        map_curve_shift(&lvl->walls.v[i].curve, dx, dy);

    struct pt delta = make_pt(dx, dy);
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host_id == map_id_nil)
            ptl->pos = pt_add(ptl->pos, delta);
    }
}

static bool map_shift_all_levels(struct map *m, double dx, double dy)
{
    for (size_t i = 0; i < m->levels.len; ++i) {
        if (bvh_shift(&m->levels.v[i].spatial, dx, dy)) continue;
        for (size_t j = 0; j < i; ++j)
            (void) bvh_shift(&m->levels.v[j].spatial, -dx, -dy);
        return false;
    }
    for (size_t i = 0; i < m->levels.len; ++i)
        map_shift_level_entities(&m->levels.v[i], dx, dy);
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

    double dx = (double) d_left;
    double dy = (double) d_top;
    if (!map_shift_all_levels(m, dx, dy)) return false;

    m->grid.w = new_w;
    m->grid.h = new_h;
    map_resize_fire_hooks(m, dx, dy);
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
    uint32_t pt_off;
    uint32_t pt_len;
    uint32_t seg_len;
};

struct map_resize_portal_snap
{
    map_id id;
    struct pt pos;
};

struct map_resize_lvl
{
    map_id level_id;
    map_resize_box_arr boxes;
    arr(struct map_resize_curve_snap) curves;
    arr(struct map_resize_portal_snap) portals;
    pt_arr pts;
};

struct map_resize_cmd
{
    int32_t d_left, d_top, d_right, d_bottom;
    uint32_t old_w, old_h;
    arr(struct map_resize_lvl) levels;
};

static bool map_resize_cmd_apply(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    return map_resize(
            (struct map *) doc, c->d_left, c->d_top, c->d_right, c->d_bottom);
}

static struct map_curve *map_resize_find_curve(struct map *m, map_id id)
{
    if (map_id_kind(id) == map_kind_path) {
        struct map_path *p = map_path_get(m, id);
        return p ? &p->curve : nullptr;
    }
    if (map_id_kind(id) == map_kind_wall) {
        struct map_wall *w = map_wall_get(m, id);
        return w ? &w->curve : nullptr;
    }
    return nullptr;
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
        struct map_curve *cv = map_resize_find_curve(m, cs->id);
        if (!cv || cv->pts.len != cs->pt_len || cv->segs.len != cs->seg_len)
            continue;

        const struct pt *src = &snap->pts.v[cs->pt_off];
        for (size_t k = 0; k < cs->pt_len; ++k)
            cv->pts.v[k].pos = src[k];
        const struct pt *seg_src = src + cs->pt_len;
        for (size_t k = 0; k < cs->seg_len; ++k) {
            cv->segs.v[k].c1 = seg_src[k * 2];
            cv->segs.v[k].c2 = seg_src[k * 2 + 1];
        }
    }

    for (size_t j = 0; j < snap->portals.len; ++j) {
        struct map_portal *ptl = map_portal_get(m, snap->portals.v[j].id);
        if (ptl && ptl->host_id == map_id_nil)
            ptl->pos = snap->portals.v[j].pos;
    }
}

static bool map_resize_cmd_revert(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    struct map *m = doc;
    assert(m);

    if (c->d_left == 0 && c->d_top == 0) {
        m->grid.w = c->old_w;
        m->grid.h = c->old_h;
        return true;
    }

    double dx = (double) c->d_left;
    double dy = (double) c->d_top;
    if (!map_shift_all_levels(m, -dx, -dy)) return false;

    m->grid.w = c->old_w;
    m->grid.h = c->old_h;

    for (size_t i = 0; i < c->levels.len; ++i) {
        struct map_level *lvl = map_level(m, c->levels.v[i].level_id);
        if (lvl) map_resize_restore_level_snap(m, lvl, &c->levels.v[i]);
    }

    map_resize_fire_hooks(m, -dx, -dy);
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

static void map_resize_snap_curve(
        struct map_resize_lvl *snap, map_id id, const struct map_curve *cv)
{
    uint32_t off = (uint32_t) snap->pts.len;
    arr_reserve(&snap->pts, snap->pts.len + cv->pts.len + cv->segs.len * 2);
    for (size_t i = 0; i < cv->pts.len; ++i)
        arr_push(&snap->pts, cv->pts.v[i].pos);
    for (size_t i = 0; i < cv->segs.len; ++i) {
        arr_push(&snap->pts, cv->segs.v[i].c1);
        arr_push(&snap->pts, cv->segs.v[i].c2);
    }
    arr_push(&snap->curves, ((struct map_resize_curve_snap) {
        .id = id,
        .pt_off = off,
        .pt_len = (uint32_t) cv->pts.len,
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

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        if (ptl->host_id != map_id_nil) continue;
        arr_push(&snap.portals, ((struct map_resize_portal_snap) {
            .id = ptl->id,
            .pos = ptl->pos,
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
    cmd->d_left = d_left;
    cmd->d_top = d_top;
    cmd->d_right = d_right;
    cmd->d_bottom = d_bottom;
    cmd->old_w = m->grid.w;
    cmd->old_h = m->grid.h;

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
