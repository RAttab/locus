/* portal.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// portal API
// -----------------------------------------------------------------------------

struct map_portal map_portal_default(void)
{
    return (struct map_portal) {
        .width = 1.0,
        .light_state = map_portal_closed,
        .window_tint = rgba_white(),
        .window_opacity = 0.35,
    };
}

void map_portal_free(struct map_portal *p)
{
    if (!p) return;
    strbuf_free(&p->name);
    map_asset_ref_free(&p->asset);
    *p = (struct map_portal) {0};
}

struct map_portal map_portal_clone(const struct map_portal *src)
{
    assert(src);
    struct map_portal dst = {
        .id = src->id,
        .layer_id = src->layer_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
        .host_id = src->host_id,
        .host_ring = src->host_ring,
        .seg_ix = src->seg_ix,
        .seg_t = src->seg_t,
        .pos = src->pos,
        .angle = src->angle,
        .width = src->width,
        .flipped = src->flipped,
        .light_state = src->light_state,
        .window_tint = src->window_tint,
        .window_opacity = src->window_opacity,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    return dst;
}

bool map_portal_valid(const struct map_portal *p)
{
    if (!p) return false;
    if (!map_valid_opt_name(strbuf_str(&p->name))) return false;
    if (!map_asset_ref_valid(&p->asset)) return false;
    if (!f64_is_pos(p->width)) return false;
    if (p->light_state > map_portal_window) return false;
    if (!isfinite(p->window_opacity) || p->window_opacity < 0.0 || p->window_opacity > 1.0)
        return false;

    if (p->host_id == map_id_nil)
        return pt_finite(p->pos) && isfinite(p->angle);

    return isfinite(p->seg_t) && p->seg_t >= 0.0 && p->seg_t <= 1.0;
}

static bool map_portal_pose_hosted(
        const struct map_portal *p,
        const struct map_wall *host,
        const struct map_curve_flat *flat,
        struct map_portal_pose *out)
{
    double c = 0.0;
    if (!map_curve_seg_to_arc(flat, p->seg_ix, p->seg_t, &c)) return false;

    struct map_curve_sample smp_c = {0};
    if (!map_curve_eval_arc(flat, c, &smp_c)) return false;

    double len = flat->total_len;
    struct pt dir = smp_c.tan;
    if (!(flat->closed && (len <= 0.0 || p->width >= len))) {
        double hw = 0.5 * p->width;
        double s0 = c - hw;
        double s1 = c + hw;
        if (flat->closed && len > 0.0) {
            s0 = fmod(s0, len);
            if (s0 < 0.0) s0 += len;
            s1 = fmod(s1, len);
            if (s1 < 0.0) s1 += len;
        }
        else {
            s0 = locus_bound(s0, 0.0, len);
            s1 = locus_bound(s1, 0.0, len);
        }

        struct map_curve_sample smp0 = {0};
        struct map_curve_sample smp1 = {0};
        if (!map_curve_eval_arc(flat, s0, &smp0) || !map_curve_eval_arc(flat, s1, &smp1))
            return false;

        dir = pt_norm(pt_sub(smp1.pos, smp0.pos));
        if (pt_is_nil(dir)) dir = smp_c.tan;
    }
    struct pt n_left = pt_perp_left(dir);

    enum path_align eff = map_wall_effective_align(host);
    double lat = 0.0;
    if (eff == path_align_left) lat = 0.5 * host->thickness;
    else if (eff == path_align_right) lat = -0.5 * host->thickness;

    *out = (struct map_portal_pose) {
        .center = pt_madd(smp_c.pos, n_left, lat),
        .base_center = smp_c.pos,
        .angle = atan2(dir.y, dir.x),
        .thickness = host->thickness,
        .arc_s = c,
        .anchored = true,
    };
    return true;
}

bool map_portal_pose_eval(
        const struct map_portal *p,
        const struct map_wall *opt_host,
        const struct map_curve_flat *opt_host_flat,
        struct map_portal_pose *out)
{
    if (!p || !out || !map_portal_valid(p)) return false;
    *out = (struct map_portal_pose) {0};

    if (p->host_id == map_id_nil) {
        double thick = (p->asset.w > 0 && p->asset.h > 0)
            ? p->width * ((double) p->asset.h / (double) p->asset.w)
            : 0.25;
        *out = (struct map_portal_pose) {
            .center = p->pos,
            .base_center = p->pos,
            .angle = p->angle,
            .thickness = thick,
            .anchored = false,
        };
        return true;
    }

    if (!opt_host || !map_wall_valid(opt_host)) return false;
    if (opt_host->id != map_id_nil && opt_host->id != p->host_id) return false;

    if (opt_host_flat)
        return map_portal_pose_hosted(p, opt_host, opt_host_flat, out);

    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_curve_flatten(&opt_host->curve, 0.0, &flat)) return false;
    return map_portal_pose_hosted(p, opt_host, &flat, out);
}

struct bbox map_portal_bounds(
        const struct map_portal *p, const struct map_wall *opt_host)
{
    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(p, opt_host, nullptr, &pose)) return bbox_nil();

    double hw = 0.5 * p->width;
    double ht = 0.5 * pose.thickness;
    double ca = fabs(cos(pose.angle));
    double sa = fabs(sin(pose.angle));
    double rx = hw * ca + ht * sa;
    double ry = hw * sa + ht * ca;
    return make_bbox(
            pose.center.x - rx, pose.center.y - ry,
            pose.center.x + rx, pose.center.y + ry);
}

void map_portal_remap_insert(
        struct map_portal *p, uint32_t ins_seg, double split_t)
{
    if (!p || p->host_id == map_id_nil || !isfinite(split_t)) return;
    split_t = locus_bound(split_t, 0.0, 1.0);
    if (p->seg_ix > ins_seg) {
        p->seg_ix++;
        return;
    }
    if (p->seg_ix != ins_seg) return;

    if (p->seg_t <= split_t && split_t > 1e-9) {
        p->seg_t = locus_bound(p->seg_t / split_t, 0.0, 1.0);
    }
    else {
        p->seg_ix++;
        p->seg_t = (1.0 - split_t > 1e-9)
            ? locus_bound((p->seg_t - split_t) / (1.0 - split_t), 0.0, 1.0)
            : 0.0;
    }
}

void map_portal_remap_delete(
        struct map_portal *p, const struct map_curve_flat *new_flat, struct pt old_world_pos)
{
    if (!p || p->host_id == map_id_nil || !new_flat) return;

    struct map_curve_sample s = {0};
    if (!map_curve_closest(new_flat, old_world_pos, &s, nullptr)) return;
    p->seg_ix = s.seg_ix;
    p->seg_t = s.seg_t;
}

void map_portal_extract_freestanding_light(
        const struct map_portal *p, double layer_shadow_h, map_light_wall_arr *out)
{
    if (!p || !out || p->host_id != map_id_nil || !map_portal_valid(p)) return;
    if (p->light_state == map_portal_open) return;

    if (isnan(layer_shadow_h) || layer_shadow_h <= 0.0) return;
    float h = (float) layer_shadow_h;
    if (!f32_is_pos(h) && !isinf(h)) return;

    struct rgba tint = make_rgba(0, 0, 0, 255);
    float op = 1.0f;
    if (p->light_state == map_portal_window) {
        tint = p->window_tint;
        op = (float) locus_bound(p->window_opacity, 0.0, 1.0);
        if (!(op > 0.0f)) return;
    }

    struct pt dir = make_pt(cos(p->angle), sin(p->angle));
    double hw = 0.5 * p->width;
    arr_push(out, ((struct map_light_wall) {
        .a = pt_madd(p->pos, dir, -hw),
        .b = pt_madd(p->pos, dir, +hw),
        .height = h,
        .tint = tint,
        .opacity = op,
    }));
}
