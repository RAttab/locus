/* light_cull.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// CPU spatial grid, circle/sun wall culling, and std430 GPU buffer packing in
// world-area-relative coordinates. See algos/lighting.html (Sections 3, 6.2, 6.4).


// -----------------------------------------------------------------------------
// cpu culling & std430 packing
// -----------------------------------------------------------------------------

static double light_pt_seg_dist2(struct pt p, struct pt a, struct pt b)
{
    struct pt ab = pt_sub(b, a);
    double len2 = pt_len2(ab);
    double t = len2 > 0.0
        ? locus_bound(pt_dot(pt_sub(p, a), ab) / len2, 0.0, 1.0)
        : 0.0;
    return pt_dist2(p, pt_madd(a, ab, t));
}

static int light_cmp_u32(const void *a, const void *b)
{
    uint32_t ia = *(const uint32_t *) a;
    uint32_t ib = *(const uint32_t *) b;
    return (ia < ib) ? -1 : (ia > ib ? 1 : 0);
}

struct light_grid_span
{
    int x0, y0, x1, y1;
};

static inline int light_grid_cell(double v, double inv_cell)
{
    return (int) locus_bound(floor(v * inv_cell), 0.0, (double) (light_grid_dim - 1u));
}

static inline struct bbox light_wall_bbox(const struct gpu_wall *w, double pad)
{
    struct bbox b = bbox_from_seg(
            make_pt(w->ab[0], w->ab[1]), make_pt(w->ab[2], w->ab[3]));
    return (pad > 0.0) ? bbox_pad(b, pad) : b;
}

static inline struct light_grid_span light_grid_span_box(
        struct bbox b, double inv_cw, double inv_ch)
{
    return (struct light_grid_span) {
        .x0 = light_grid_cell(b.x0, inv_cw),
        .y0 = light_grid_cell(b.y0, inv_ch),
        .x1 = light_grid_cell(b.x1, inv_cw),
        .y1 = light_grid_cell(b.y1, inv_ch),
    };
}

static void light_wall_grid_build(struct render_light *rl)
{
    rl->wall_grid.active = false;
    size_t n = rl->gpu.walls.len;
    if (n <= 64) return;

    memset(rl->wall_grid.cell, 0, sizeof(rl->wall_grid.cell));
    double inv_cw = (double) light_grid_dim / rl->opts.world_area.w;
    double inv_ch = (double) light_grid_dim / rl->opts.world_area.h;

    for (size_t i = 0; i < n; ++i) {
        struct light_grid_span sp = light_grid_span_box(
                light_wall_bbox(&rl->gpu.walls.v[i], 0.0), inv_cw, inv_ch);
        for (int cy = sp.y0; cy <= sp.y1; ++cy) {
            for (int cx = sp.x0; cx <= sp.x1; ++cx)
                rl->wall_grid.cell[(size_t) cy * light_grid_dim + (size_t) cx].cnt++;
        }
    }

    uint32_t total = 0;
    uint32_t cell_write[light_grid_cells] = {0};
    for (size_t c = 0; c < array_len(cell_write); ++c) {
        rl->wall_grid.cell[c].off = total;
        cell_write[c] = total;
        total += rl->wall_grid.cell[c].cnt;
    }

    arr_resize(&rl->wall_grid.idx, total);
    for (size_t i = 0; i < n; ++i) {
        struct light_grid_span sp = light_grid_span_box(
                light_wall_bbox(&rl->gpu.walls.v[i], 0.0), inv_cw, inv_ch);
        for (int cy = sp.y0; cy <= sp.y1; ++cy) {
            for (int cx = sp.x0; cx <= sp.x1; ++cx)
                rl->wall_grid.idx.v[cell_write[(size_t) cy * light_grid_dim + (size_t) cx]++] = (uint32_t) i;
        }
    }

    if (rl->wall_grid.seen.stamp.len < n) {
        arr_resize(&rl->wall_grid.seen.stamp, n);
        memset(rl->wall_grid.seen.stamp.v, 0,
               rl->wall_grid.seen.stamp.len * sizeof(rl->wall_grid.seen.stamp.v[0]));
        rl->wall_grid.seen.gen = 0;
    }
    rl->wall_grid.active = true;
}

static void light_pack_walls(struct render_light *rl)
{
    arr_clear(&rl->gpu.walls);
    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;

    for (size_t i = 0; i < rl->walls.len; ++i) {
        const struct render_light_wall *w = &rl->walls.v[i];
        float ax = (float) (w->a.x - ox);
        float ay = (float) (w->a.y - oy);
        float bx = (float) (w->b.x - ox);
        float by = (float) (w->b.y - oy);
        if (!f64_all_finite(ax, ay, bx, by)) continue;

        float tint[4] = {0};
        rgba_to_linear_premul(w->tint, tint);

        bool is_inf = isinf(w->height);
        arr_push(&rl->gpu.walls, ((struct gpu_wall) {
            .ab = { ax, ay, bx, by },
            .h_op_bleed = {
                is_inf ? 0.0f : w->height,
                w->opacity,
                w->bleed,
                is_inf ? (float) light_wall_flag_inf : 0.0f,
            },
            .tint = { tint[0], tint[1], tint[2], 0.0f },
        }));
    }

    light_wall_grid_build(rl);
}

static void light_cull_sun_walls(struct render_light *rl)
{
    rl->gpu.sun_walls.off = (uint32_t) rl->gpu.wall_idx.len;
    if (!rl->env.sun.on || !rl->gpu.walls.len) {
        rl->gpu.sun_walls.cnt = 0;
        return;
    }

    // Keep all walls that are not strictly downstream of the viewport away from the sun
    // and whose finite-height shadow AABB can reach world_area.
    double vx = (double) cosf(rl->env.sun.azimuth);
    double vy = (double) sinf(rl->env.sun.azimuth);
    struct pt d = make_pt(-vx, -vy);
    struct pt center = make_pt(
            0.5 * rl->opts.world_area.w, 0.5 * rl->opts.world_area.h);
    double half_diag = 0.5 * hypot(rl->opts.world_area.w, rl->opts.world_area.h);

    struct bbox world_rel = make_bbox(0.0, 0.0, rl->opts.world_area.w, rl->opts.world_area.h);
    double tan_elev = (double) tanf(rl->env.sun.elevation);
    float raw_pen = tanf(rl->env.sun.angular_radius);
    double pen_slope = (raw_pen > 1e-5f) ? (double) raw_pen : 0.0;
    double slope_min = fmax(tan_elev - pen_slope, 1e-4);

    double roof_back = 0.0;
    bool has_roof_seal = rl->env.roof_mask && rl->env.roof_height > 0.0f;
    if (has_roof_seal) {
        struct render_proj ra = render_proj_is_nil(rl->env.roof_area)
            ? render_proj_rect(render_target_area(rl->env.roof_mask))
            : rl->env.roof_area;
        struct dim rvp = render_target_viewport(rl->env.roof_mask);
        roof_back = 3.0 * fmax(
                ra.w / (double) locus_max(rvp.w, (unit) 1),
                ra.h / (double) locus_max(rvp.h, (unit) 1));
    }

    for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
        const struct gpu_wall *w = &rl->gpu.walls.v[i];
        double pa = pt_dot(pt_sub(make_pt(w->ab[0], w->ab[1]), center), d);
        double pb = pt_dot(pt_sub(make_pt(w->ab[2], w->ab[3]), center), d);
        if (locus_max(pa, pb) < -half_diag) continue;

        uint32_t flags = (uint32_t) w->h_op_bleed[3];
        if ((flags & light_wall_flag_inf) == 0u) {
            struct bbox w_box = light_wall_bbox(w, 0.0);
            double h_eff = fmax((double) w->h_op_bleed[0], (double) rl->env.roof_height);
            double s_max = h_eff / slope_min;
            if (has_roof_seal && (double) w->h_op_bleed[0] >= (double) rl->env.roof_height - 1e-3)
                s_max += roof_back;
            struct bbox shadow_box = bbox_union(
                    w_box,
                    bbox_pad(bbox_shift(w_box, vx * s_max, vy * s_max),
                             s_max * pen_slope + 1e-2));
            if (!bbox_intersects(shadow_box, world_rel)) continue;
        }

        arr_push(&rl->gpu.wall_idx, (uint32_t) i);
    }

    rl->gpu.sun_walls.cnt = (uint32_t) rl->gpu.wall_idx.len - rl->gpu.sun_walls.off;
}

static void light_cull_ao_grid(struct render_light *rl)
{
    rl->gpu.ao.grid_base = 0;
    rl->gpu.ao.wall_cnt = 0;
    if (rl->opts.disable_contact_ao || !rl->gpu.walls.len ||
        rl->env.ao.radius <= 0.0f || rl->env.ao.strength <= 0.0f)
    {
        return;
    }

    double ww = rl->opts.world_area.w;
    double wh = rl->opts.world_area.h;
    double r_ao = fmax((double) rl->env.ao.radius, 1e-4);
    double pad = r_ao + fmax(1e-4, 1e-5 * fmax(ww, wh));
    double inv_cw = (double) light_grid_dim / ww;
    double inv_ch = (double) light_grid_dim / wh;

    arr_clear(&rl->gpu.sort_idx);
    uint32_t cell_cnt[light_grid_cells] = {0};

    struct bbox world_box = make_bbox(0.0, 0.0, ww, wh);
    for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
        struct bbox wb = light_wall_bbox(&rl->gpu.walls.v[i], pad);
        if (!bbox_intersects(wb, world_box)) continue;

        arr_push(&rl->gpu.sort_idx, (uint32_t) i);
        struct light_grid_span sp = light_grid_span_box(wb, inv_cw, inv_ch);
        for (int cy = sp.y0; cy <= sp.y1; ++cy) {
            for (int cx = sp.x0; cx <= sp.x1; ++cx)
                cell_cnt[(size_t) cy * light_grid_dim + (size_t) cx]++;
        }
    }
    if (!rl->gpu.sort_idx.len) return;

    uint32_t base = (uint32_t) rl->gpu.wall_idx.len;
    rl->gpu.ao.grid_base = base;
    uint32_t cur = base + light_grid_cells * 2u;
    uint32_t cell_write[light_grid_cells] = {0};
    for (size_t c = 0; c < array_len(cell_write); ++c) {
        cell_write[c] = cur;
        cur += cell_cnt[c];
    }

    arr_resize(&rl->gpu.wall_idx, cur);
    for (size_t c = 0; c < array_len(cell_cnt); ++c) {
        rl->gpu.wall_idx.v[base + c * 2u] = cell_write[c];
        rl->gpu.wall_idx.v[base + c * 2u + 1u] = cell_cnt[c];
    }

    for (size_t i = 0; i < rl->gpu.sort_idx.len; ++i) {
        uint32_t wi = rl->gpu.sort_idx.v[i];
        struct light_grid_span sp = light_grid_span_box(
                light_wall_bbox(&rl->gpu.walls.v[wi], pad), inv_cw, inv_ch);
        for (int cy = sp.y0; cy <= sp.y1; ++cy) {
            for (int cx = sp.x0; cx <= sp.x1; ++cx)
                rl->gpu.wall_idx.v[cell_write[(size_t) cy * light_grid_dim + (size_t) cx]++] = wi;
        }
    }

    rl->gpu.ao.wall_cnt = (uint32_t) rl->gpu.sort_idx.len;
}

static void light_cull_cell_walls(
        struct render_light *rl, size_t ci, uint32_t gen,
        struct pt l_pt, double r_cull2)
{
    uint32_t off = rl->wall_grid.cell[ci].off;
    uint32_t cnt = rl->wall_grid.cell[ci].cnt;
    for (uint32_t k = 0; k < cnt; ++k) {
        uint32_t wi = rl->wall_grid.idx.v[off + k];
        if (rl->wall_grid.seen.stamp.v[wi] == gen) continue;
        rl->wall_grid.seen.stamp.v[wi] = gen;
        const struct gpu_wall *w = &rl->gpu.walls.v[wi];
        double d2 = light_pt_seg_dist2(
                l_pt, make_pt(w->ab[0], w->ab[1]), make_pt(w->ab[2], w->ab[3]));
        if (d2 <= r_cull2)
            arr_push(&rl->gpu.wall_idx, wi);
    }
}

static uint32_t light_cull_src_walls(
        struct render_light *rl, struct pt l_pt, double r_cull, uint32_t wall_off)
{
    if (!rl->gpu.walls.len) return 0;

    double r_cull2 = r_cull * r_cull;
    if (!rl->wall_grid.active) {
        for (size_t i = 0; i < rl->gpu.walls.len; ++i) {
            const struct gpu_wall *w = &rl->gpu.walls.v[i];
            double d2 = light_pt_seg_dist2(
                    l_pt, make_pt(w->ab[0], w->ab[1]), make_pt(w->ab[2], w->ab[3]));
            if (d2 <= r_cull2)
                arr_push(&rl->gpu.wall_idx, (uint32_t) i);
        }
        return (uint32_t) (rl->gpu.wall_idx.len - wall_off);
    }

    if (++rl->wall_grid.seen.gen == 0u) {
        memset(rl->wall_grid.seen.stamp.v, 0,
               rl->wall_grid.seen.stamp.len * sizeof(rl->wall_grid.seen.stamp.v[0]));
        rl->wall_grid.seen.gen = 1u;
    }
    uint32_t gen = rl->wall_grid.seen.gen;
    double inv_cw = (double) light_grid_dim / rl->opts.world_area.w;
    double inv_ch = (double) light_grid_dim / rl->opts.world_area.h;
    struct light_grid_span sp = light_grid_span_box(
            bbox_pad(bbox_from_pt(l_pt), r_cull), inv_cw, inv_ch);

    for (int cy = sp.y0; cy <= sp.y1; ++cy) {
        for (int cx = sp.x0; cx <= sp.x1; ++cx) {
            light_cull_cell_walls(
                    rl, (size_t) cy * light_grid_dim + (size_t) cx, gen, l_pt, r_cull2);
        }
    }

    size_t wall_cnt_sz = rl->gpu.wall_idx.len - wall_off;
    if (wall_cnt_sz > 1) {
        qsort(rl->gpu.wall_idx.v + wall_off, wall_cnt_sz,
                sizeof(rl->gpu.wall_idx.v[0]), light_cmp_u32);
    }
    return (uint32_t) wall_cnt_sz;
}

static void light_cull_pack_src(struct render_light *rl, const struct render_light_src *s)
{
    double ox = rl->opts.world_area.x;
    double oy = rl->opts.world_area.y;
    double lx = s->pos.x - ox;
    double ly = s->pos.y - oy;
    float fx = (float) lx;
    float fy = (float) ly;
    if (!f64_all_finite(fx, fy, s->radius)) return;

    double ww = rl->opts.world_area.w;
    double wh = rl->opts.world_area.h;

    bool visible = (lx + s->radius >= 0.0 && lx - s->radius <= ww &&
                    ly + s->radius >= 0.0 && ly - s->radius <= wh);
    if (!visible) return;

    uint32_t wall_off = (uint32_t) rl->gpu.wall_idx.len;
    double r_cull = (double) s->radius + (double) s->source_radius;
    uint32_t wall_cnt = light_cull_src_walls(rl, make_pt(lx, ly), r_cull, wall_off);

    float c_lin[4] = {0}, e_lin[4] = {0};
    rgba_to_linear_premul(s->center, c_lin);
    rgba_to_linear_premul(s->edge, e_lin);
    float k = s->intensity;

    uint32_t soft_bits = 0u;
    static_assert(sizeof(soft_bits) == sizeof(s->band_soft));
    memcpy(&soft_bits, &s->band_soft, sizeof(soft_bits));

    arr_push(&rl->gpu.lights, ((struct gpu_light) {
        .pos_z_rs = { fx, fy, s->z, s->source_radius },
        .rad_core_k = { s->radius, s->core_radius, s->falloff, s->halo_falloff },
        .dir_spread_soft = { cosf(s->angle), sinf(s->angle), s->spread, s->cone_soft },
        .col = {
            .center = { c_lin[0] * k, c_lin[1] * k, c_lin[2] * k, 0.0f },
            .edge = { e_lin[0] * k, e_lin[1] * k, e_lin[2] * k, 0.0f },
        },
        .cookie_uv = { s->cookie.uv.u0, s->cookie.uv.v0, s->cookie.uv.u1, s->cookie.uv.v1 },
        .wall_slice = { wall_off, wall_cnt, (uint32_t) s->style_bands, soft_bits },
    }));
    arr_push(&rl->gpu.light_cookie_tex, s->cookie.tex);
}

struct light_sort_ctx
{
    const struct render_light_src *srcs;
};

static int light_cmp_cookie_idx(const void *a, const void *b, void *raw)
{
    uint32_t ia = *(const uint32_t *) a;
    uint32_t ib = *(const uint32_t *) b;
    const struct light_sort_ctx *ctx = raw;
    uint32_t ta = ctx->srcs[ia].cookie.tex;
    uint32_t tb = ctx->srcs[ib].cookie.tex;
    if (ta != tb) return (ta < tb) ? -1 : 1;
    return (ia < ib) ? -1 : (ia > ib ? 1 : 0);
}

static void light_cull_pack_list(
        struct render_light *rl, const struct render_light_src *srcs, size_t len)
{
    if (!len) return;

    arr_clear(&rl->gpu.sort_idx);
    arr_reserve(&rl->gpu.sort_idx, len);
    for (size_t i = 0; i < len; ++i)
        arr_push(&rl->gpu.sort_idx, (uint32_t) i);

    struct light_sort_ctx ctx = { .srcs = srcs };
    arr_sort_r(&rl->gpu.sort_idx, light_cmp_cookie_idx, &ctx);

    for (size_t i = 0; i < rl->gpu.sort_idx.len; ++i)
        light_cull_pack_src(rl, &srcs[rl->gpu.sort_idx.v[i]]);
}

static void light_cull_and_pack_all(struct render_light *rl)
{
    arr_clear(&rl->gpu.wall_idx);
    arr_clear(&rl->gpu.lights);
    arr_clear(&rl->gpu.light_cookie_tex);

    light_cull_sun_walls(rl);
    light_cull_pack_list(rl, rl->statics.v, rl->statics.len);
    rl->gpu.static_cnt = (uint32_t) rl->gpu.lights.len;
    light_cull_pack_list(rl, rl->dyns.v, rl->dyns.len);
    rl->gpu.dyn_cnt = (uint32_t) rl->gpu.lights.len - rl->gpu.static_cnt;
    light_cull_ao_grid(rl);
}
