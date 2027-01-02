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
        .scale = 1.0,
        .cut = { .enabled = true, .scale = 1.0 },
        .light = {
            .state = map_portal_closed,
            .tint = rgba_white(),
            .opacity = 0.35,
        },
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
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
        .host = src->host,
        .pos = src->pos,
        .angle = src->angle,
        .scale = src->scale,
        .flipped = src->flipped,
        .cut = src->cut,
        .light = src->light,
    };
    map_asset_ref_copy(&dst.asset, &src->asset);
    return dst;
}

bool map_portal_eq(const struct map_portal *a, const struct map_portal *b)
{
    assert(a && b);
    return str_eq(strbuf_str(&a->name), strbuf_str(&b->name))
        && map_asset_ref_eq(&a->asset, &b->asset)
        && a->layer_id == b->layer_id && a->group_id == b->group_id
        && a->host.id == b->host.id && a->host.ring == b->host.ring
        && a->host.seg.ix == b->host.seg.ix && a->host.seg.t == b->host.seg.t
        && a->host.offset == b->host.offset
        && pt_eq(a->pos, b->pos) && a->angle == b->angle && a->scale == b->scale
        && a->flipped == b->flipped
        && a->cut.enabled == b->cut.enabled && a->cut.scale == b->cut.scale
        && a->light.state == b->light.state
        && rgba_eq(a->light.tint, b->light.tint)
        && a->light.opacity == b->light.opacity;
}

bool map_portal_valid(const struct map_portal *p)
{
    if (!p) return false;
    if (!map_valid_opt_name(strbuf_str(&p->name))) return false;
    if (!map_asset_ref_valid(&p->asset)) return false;
    if (!f64_is_pos(p->scale)) return false;
    double pw = map_portal_width(p);
    double pd = map_portal_depth(p, nullptr);
    if (!f64_is_pos(pw) || !f64_is_pos(pd)) return false;
    if (!f64_is_pos(0.5 * pw) || !f64_is_pos(0.5 * pd)) return false;
    if (!f64_is_pos(p->cut.scale) || !f64_is_pos(pw * p->cut.scale) || !isfinite(p->host.offset))
        return false;
    if (p->light.state > map_portal_window) return false;
    if (!isfinite(p->light.opacity) || p->light.opacity < 0.0 || p->light.opacity > 1.0)
        return false;

    if (p->host.id == map_id_nil) {
        return pt_finite(p->pos) && isfinite(p->angle) &&
            bbox_valid(map_obb_bounds(p->pos, pw, pd, p->angle));
    }

    return isfinite(p->host.seg.t) && p->host.seg.t >= 0.0 && p->host.seg.t <= 1.0;
}

static bool map_portal_pose_hosted(
        const struct map_portal *p,
        const struct map_wall *host,
        const struct map_curve_flat *flat,
        struct map_portal_pose *out)
{
    double c = 0.0;
    if (!map_curve_seg_to_arc(flat, p->host.seg.ix, p->host.seg.t, &c)) return false;

    struct map_curve_sample smp_c = {0};
    if (!map_curve_eval_arc(flat, c, &smp_c)) return false;

    double pw = map_portal_width(p);
    double len = flat->total_len;
    struct pt dir = smp_c.tan;
    if (!(flat->closed && (len <= 0.0 || pw >= len))) {
        double hw = 0.5 * pw;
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
    struct pt center = pt_madd(smp_c.pos, n_left, p->host.offset);
    if (!pt_finite(center)) return false;
    *out = (struct map_portal_pose) {
        .center = center,
        .base_center = smp_c.pos,
        .angle = atan2(dir.y, dir.x),
        .width = pw,
        .thickness = map_portal_depth(p, host),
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

    if (p->host.id == map_id_nil) {
        *out = (struct map_portal_pose) {
            .center = p->pos,
            .base_center = p->pos,
            .angle = p->angle,
            .width = map_portal_width(p),
            .thickness = map_portal_depth(p, nullptr),
            .anchored = false,
        };
        return true;
    }

    if (!opt_host || !map_wall_valid(opt_host)) return false;
    if (opt_host->id != map_id_nil && opt_host->id != p->host.id) return false;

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
    if (!map_portal_pose_eval(p, opt_host, nullptr, &pose)) return map_bbox_invalid();
    return map_obb_bounds(pose.center, pose.width, pose.thickness, pose.angle);
}

void map_portal_remap_insert(
        struct map_portal *p, uint32_t ins_seg, double split_t)
{
    if (!p || p->host.id == map_id_nil || !isfinite(split_t)) return;
    split_t = locus_bound(split_t, 0.0, 1.0);
    if (p->host.seg.ix > ins_seg) {
        p->host.seg.ix++;
        return;
    }
    if (p->host.seg.ix != ins_seg) return;

    if (p->host.seg.t <= split_t && split_t > 1e-9) {
        p->host.seg.t = locus_bound(p->host.seg.t / split_t, 0.0, 1.0);
    }
    else {
        p->host.seg.ix++;
        p->host.seg.t = (1.0 - split_t > 1e-9)
            ? locus_bound((p->host.seg.t - split_t) / (1.0 - split_t), 0.0, 1.0)
            : 0.0;
    }
}

void map_portal_remap_delete(
        struct map_portal *p, const struct map_curve_flat *new_flat, struct pt old_world_pos)
{
    if (!p || p->host.id == map_id_nil || !new_flat) return;

    struct map_curve_sample s = {0};
    if (!map_curve_closest(new_flat, old_world_pos, &s, nullptr)) return;
    p->host.seg.ix = s.seg.ix;
    p->host.seg.t = s.seg.t;
}

void map_portal_extract_freestanding_light(
        const struct map_portal *p, double layer_shadow_h, map_light_wall_arr *out)
{
    if (!p || !out || p->host.id != map_id_nil || !map_portal_valid(p)) return;
    if (p->light.state == map_portal_open) return;

    float h = 0.0f;
    if (!map_light_resolve_height(layer_shadow_h, &h)) return;

    struct rgba tint = {0};
    float op = 0.0f;
    if (!map_light_resolve_style(
                p->light.state == map_portal_window, p->light.tint,
                p->light.opacity, &tint, &op))
        return;

    struct pt dir = make_pt(cos(p->angle), sin(p->angle));
    double hw = 0.5 * map_portal_width(p);
    struct pt a = pt_madd(p->pos, dir, -hw);
    struct pt b = pt_madd(p->pos, dir, +hw);
    if (!pt_finite(a) || !pt_finite(b)) return;
    arr_push(out, ((struct map_light_wall) {
        .a = a,
        .b = b,
        .height = h,
        .tint = tint,
        .opacity = op,
    }));
}
