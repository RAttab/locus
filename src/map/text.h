/* text.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

constexpr size_t map_text_max_bytes = 4096;
constexpr double map_text_min_size = 0.1;
constexpr double map_text_max_size = 32.0;
constexpr double map_text_default_size = 0.5;

enum map_text_align : uint8_t
{
    map_text_align_left = 0,
    map_text_align_center,
    map_text_align_right,
};
static_assert(sizeof(enum map_text_align) == 1);

struct map_text
{
    map_id id, layer_id, group_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf text; // UTF-8 multiline, <= map_text_max_bytes, no embedded NUL
    struct {
        struct strbuf family, style;
        double size;
        enum map_text_align align;
        locus_pad(7);
    } font;

    struct pt pos;
    double angle;
    struct rgba color;
    locus_pad(4);

    struct {
        bool enabled;
        locus_pad(3);
        struct rgba color;
        double width;
    } halo;

    struct { // style: flat
        bool enabled;
        locus_pad(3);
        struct rgba fill, border;
        locus_pad(4);
        double border_w, padding, radius;
    } box;

    struct { double w, h; } cached_dim;
};
typedef arr(struct map_text) map_text_arr;

[[nodiscard]] struct str map_text_align_str(enum map_text_align);
[[nodiscard]] bool map_text_align_parse(struct str, enum map_text_align *out);

[[nodiscard]] struct map_text map_text_default(void);

static inline void map_text_reset_halo(struct map_text *t, bool enabled)
{
    assert(t);
    t->halo = (typeof(t->halo)) {
        .enabled = enabled,
        .color = make_rgba(16, 16, 18, 230),
        .width = 0.12,
    };
}

static inline void map_text_reset_box(struct map_text *t, bool enabled)
{
    assert(t);
    t->box = (typeof(t->box)) {
        .enabled = enabled,
        .fill = make_rgba(22, 23, 26, 210),
        .border = make_rgba(180, 174, 162, 180),
        .border_w = 0.05,
        .padding = 0.25,
        .radius = 0.12,
    };
}
void map_text_free(struct map_text *);
[[nodiscard]] struct map_text map_text_clone(const struct map_text *);
// Compares value fields (including layer_id and group_id), ignoring id/spatial_node/cached_dim.
[[nodiscard]] bool map_text_eq(const struct map_text *, const struct map_text *);
[[nodiscard]] bool map_text_valid(const struct map_text *);
[[nodiscard]] bool map_text_box_size(
        const struct map_text *, double *out_w, double *out_h);
[[nodiscard]] struct bbox map_text_bounds(const struct map_text *);
[[nodiscard]] bool map_text_contains(
        const struct map_text *, struct pt world, double tol);
[[nodiscard]] bool map_text_transform(
        struct map_text *, struct pt pivot, double d_angle, double scale_factor);
