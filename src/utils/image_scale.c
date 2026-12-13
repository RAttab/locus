/* image_scale.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// downscale
// -----------------------------------------------------------------------------

void image_fit_size(
        uint32_t src_w, uint32_t src_h,
        uint32_t max_w, uint32_t max_h,
        uint32_t *out_w, uint32_t *out_h)
{
    uint32_t dst_w = 0, dst_h = 0;
    if (src_w && src_h && max_w && max_h) {
        if (src_w <= max_w && src_h <= max_h) {
            dst_w = src_w;
            dst_h = src_h;
        }
        else if ((uint64_t) max_w * src_h <= (uint64_t) max_h * src_w) {
            dst_w = max_w;
            uint64_t scaled = ((uint64_t) src_h * max_w + src_w / 2) / src_w;
            dst_h = (uint32_t) locus_bound(scaled, (uint64_t) 1, (uint64_t) max_h);
        }
        else {
            dst_h = max_h;
            uint64_t scaled = ((uint64_t) src_w * max_h + src_h / 2) / src_h;
            dst_w = (uint32_t) locus_bound(scaled, (uint64_t) 1, (uint64_t) max_w);
        }
    }

    if (out_w) *out_w = dst_w;
    if (out_h) *out_h = dst_h;
}

struct image_span
{
    double p0, p1;
    uint32_t i0, i1;
};

static struct image_span image_box_span(
        uint32_t dst_i, uint32_t src_n, uint32_t dst_n)
{
    uint64_t n0 = (uint64_t) dst_i * src_n;
    uint64_t n1 = (uint64_t) (dst_i + 1) * src_n;
    return (struct image_span) {
        .p0 = (double) n0 / (double) dst_n,
        .p1 = (double) n1 / (double) dst_n,
        .i0 = (uint32_t) (n0 / dst_n),
        .i1 = (uint32_t) ((n1 - 1) / dst_n),
    };
}

static inline float image_box_weight(uint32_t idx, struct image_span span)
{
    double left = locus_max((double) idx, span.p0);
    double right = locus_min((double) (idx + 1), span.p1);
    return right > left ? (float) (right - left) : 0.0f;
}

// Area-weighted box downscale in linear-light premultiplied RGBA so cutouts with
// alpha=0 never bleed dark fringes and gamma-encoded midtones average physically.
static void image_downscale_horiz_row(
        const struct rgba *src_row, uint32_t src_w, uint32_t dst_w, float *dst_row)
{
    for (uint32_t dx = 0; dx < dst_w; ++dx) {
        struct image_span span = image_box_span(dx, src_w, dst_w);
        float acc[4] = {0};
        float w_sum = 0.0f;

        for (uint32_t sx = span.i0; sx <= span.i1; ++sx) {
            float w = image_box_weight(sx, span);
            if (w <= 0.0f) continue;

            float lin[4] = {0};
            rgba_to_linear_premul(src_row[sx], lin);
            for (size_t c = 0; c < 4; ++c)
                acc[c] += lin[c] * w;
            w_sum += w;
        }

        float inv = w_sum > 0.0f ? 1.0f / w_sum : 0.0f;
        float *out = dst_row + ((size_t) dx * 4);
        out[0] = acc[0] * inv;
        out[1] = acc[1] * inv;
        out[2] = acc[2] * inv;
        out[3] = acc[3] * inv;
    }
}

static void image_downscale_vert(
        const float *tmp, uint32_t src_h, struct image *dst, float *row_acc)
{
    size_t row_floats = (size_t) dst->w * 4;
    for (uint32_t dy = 0; dy < dst->h; ++dy) {
        struct image_span span = image_box_span(dy, src_h, dst->h);
        memset(row_acc, 0, row_floats * sizeof(*row_acc));
        float w_sum = 0.0f;

        for (uint32_t sy = span.i0; sy <= span.i1; ++sy) {
            float w = image_box_weight(sy, span);
            if (w <= 0.0f) continue;

            const float *src_row = tmp + ((size_t) sy * row_floats);
            for (size_t i = 0; i < row_floats; ++i)
                row_acc[i] += src_row[i] * w;
            w_sum += w;
        }

        float inv = w_sum > 0.0f ? 1.0f / w_sum : 0.0f;
        struct rgba *dst_row = dst->px + ((size_t) dy * dst->w);
        for (uint32_t dx = 0; dx < dst->w; ++dx) {
            float px[4] = {
                row_acc[(size_t) dx * 4 + 0] * inv,
                row_acc[(size_t) dx * 4 + 1] * inv,
                row_acc[(size_t) dx * 4 + 2] * inv,
                row_acc[(size_t) dx * 4 + 3] * inv,
            };
            dst_row[dx] = rgba_unpremul_srgb(px);
        }
    }
}

struct image image_downscale_exact(
        const struct image *src, uint32_t dst_w, uint32_t dst_h)
{
    if (!src || image_is_nil(*src) || !dst_w || !dst_h)
        return (struct image) {0};
    if (dst_w > src->w || dst_h > src->h)
        return (struct image) {0};
    if (!image_calc_bytes(src->w, src->h, nullptr))
        return (struct image) {0};
    if (dst_w == src->w && dst_h == src->h)
        return image_clone(src);

    struct image dst = image_new(dst_w, dst_h);
    if (image_is_nil(dst)) return (struct image) {0};
    dst.dpi_x = src->dpi_x;
    dst.dpi_y = src->dpi_y;

    float *tmp = mem_array_alloc_t(*tmp, (size_t) dst_w * src->h * 4);
    float *row_acc = mem_array_alloc_t(*row_acc, (size_t) dst_w * 4);
    if (!tmp || !row_acc) {
        mem_free(tmp);
        mem_free(row_acc);
        image_free(&dst);
        return (struct image) {0};
    }

    for (uint32_t sy = 0; sy < src->h; ++sy) {
        image_downscale_horiz_row(
                src->px + ((size_t) sy * src->w), src->w, dst_w,
                tmp + ((size_t) sy * dst_w * 4));
    }
    image_downscale_vert(tmp, src->h, &dst, row_acc);

    mem_free(tmp);
    mem_free(row_acc);
    return dst;
}

struct image image_downscale(
        const struct image *src, uint32_t max_w, uint32_t max_h)
{
    if (!src || image_is_nil(*src) || !max_w || !max_h)
        return (struct image) {0};

    uint32_t dst_w = 0, dst_h = 0;
    image_fit_size(src->w, src->h, max_w, max_h, &dst_w, &dst_h);
    return image_downscale_exact(src, dst_w, dst_h);
}
