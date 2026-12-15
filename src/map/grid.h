/* grid.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr uint32_t map_grid_max_dim = 4096;
constexpr uint32_t map_grid_min_ppi = 16;
constexpr uint32_t map_grid_max_ppi = 1200;
constexpr uint32_t map_grid_default_ppi = 300;
constexpr double map_grid_default_cell_in = 1.0;
constexpr double map_grid_default_cell_scale = 5.0;

enum map_grid_kind : uint8_t
{
    map_grid_square = 0,
    map_grid_hex_pointy,
    map_grid_hex_flat,
    map_grid_kind_len,
};
static_assert(sizeof(enum map_grid_kind) == 1);

enum map_grid_line : uint8_t
{
    map_grid_line_solid = 0,
    map_grid_line_dashed,
    map_grid_line_crosshair,
    map_grid_line_dots,
    map_grid_line_len,
};
static_assert(sizeof(enum map_grid_line) == 1);

enum map_unit : uint8_t
{
    map_unit_ft = 0,
    map_unit_m,
    map_unit_mi,
    map_unit_km,
    map_unit_cells,
    map_unit_len,
};
static_assert(sizeof(enum map_unit) == 1);

enum map_snap_div : uint8_t
{
    map_snap_full = 1,
    map_snap_half = 2,
    map_snap_quarter = 4,
};
static_assert(sizeof(enum map_snap_div) == 1);

enum map_hex_snap : uint8_t
{
    map_hex_snap_nil    = 0,
    map_hex_snap_center = 1U << 0,
    map_hex_snap_vertex = 1U << 1,
    map_hex_snap_edge   = 1U << 2,
    map_hex_snap_all    = map_hex_snap_center | map_hex_snap_vertex | map_hex_snap_edge,
};
static_assert(sizeof(enum map_hex_snap) == 1);

enum map_preset_id : uint8_t
{
    map_preset_nil = 0,
    map_preset_a4,          // 8x11  @ 300 PPI
    map_preset_a3,          // 11x16 @ 300 PPI
    map_preset_a2,          // 16x23 @ 300 PPI
    map_preset_a1,          // 23x33 @ 300 PPI
    map_preset_letter,      // 8x10  @ 300 PPI
    map_preset_tabloid,     // 11x17 @ 300 PPI
    map_preset_ansi_c,      // 18x24 @ 300 PPI
    map_preset_ansi_d,      // 24x36 @ 300 PPI
    map_preset_ansi_e,      // 36x48 @ 300 PPI
    map_preset_vtt_small,   // 20x20 @ 70 PPI
    map_preset_vtt_medium,  // 30x30 @ 100 PPI
    map_preset_vtt_large,   // 40x40 @ 140 PPI
    map_preset_vtt_dungeon, // 48x32 @ 100 PPI
    map_preset_len,
};
static_assert(sizeof(enum map_preset_id) == 1);


// -----------------------------------------------------------------------------
// coordinates & presets
// -----------------------------------------------------------------------------

// 0-based offset coordinates (odd-r for pointy hex, odd-q for flat hex).
struct map_cell { int32_t col, row; };

// Internal cube-derived axial coordinates (s = -q - r).
struct map_axial { int32_t q, r; };

struct map_preset
{
    enum map_preset_id id;
    struct str key;
    struct str label;
    uint32_t w, h;
    uint32_t ppi;
};

struct map_grid
{
    enum map_grid_kind kind;
    enum map_grid_line line;
    enum map_unit unit;
    enum map_snap_div snap_div;
    enum map_hex_snap hex_snap;
    bool visible;
    uint32_t w, h;
    uint32_t ppi;
    double cell_in;    // Physical print cell size in inches (1.0 standard, 0.5 half-scale)
    double cell_scale; // In-world distance per cell in `unit` (e.g., 5.0 ft, 1.5 m)
    struct rgba color;
};


// -----------------------------------------------------------------------------
// inline helpers & api
// -----------------------------------------------------------------------------

[[nodiscard]] static inline struct map_cell make_map_cell(int32_t col, int32_t row)
{
    return (struct map_cell) { .col = col, .row = row };
}

[[nodiscard]] static inline bool map_cell_eq(struct map_cell a, struct map_cell b)
{
    return a.col == b.col && a.row == b.row;
}

[[nodiscard]] static inline struct map_axial make_map_axial(int32_t q, int32_t r)
{
    return (struct map_axial) { .q = q, .r = r };
}

[[nodiscard]] static inline bool map_axial_eq(struct map_axial a, struct map_axial b)
{
    return a.q == b.q && a.r == b.r;
}

[[nodiscard]] static inline struct bbox map_grid_bounds(const struct map_grid *g)
{
    assert(g);
    return make_bbox(0.0, 0.0, (double) g->w, (double) g->h);
}

size_t map_preset_count(void);
const struct map_preset *map_preset_get(enum map_preset_id);
const struct map_preset *map_preset_at(size_t ix);
const struct map_preset *map_preset_find(struct str key);

[[nodiscard]] struct map_grid map_grid_default(void);
[[nodiscard]] struct map_grid map_grid_from_preset(enum map_preset_id);
[[nodiscard]] bool map_grid_valid(const struct map_grid *);

// Computes round(W * cell_in * ppi) x round(H * cell_in * ppi) checked against
// [1..image_dim_max] (32768).
[[nodiscard]] bool map_grid_pixel_dim(
        const struct map_grid *, uint32_t *out_w, uint32_t *out_h);

struct str map_grid_kind_str(enum map_grid_kind);
enum map_grid_kind map_grid_kind_parse(struct str);
struct str map_grid_line_str(enum map_grid_line);
enum map_grid_line map_grid_line_parse(struct str);
struct str map_unit_str(enum map_unit);
enum map_unit map_unit_parse(struct str);

// Axial <-> offset conversions (odd-r for pointy hex, odd-q for flat hex,
// identity for square). Handles negative overhanging coords accurately.
[[nodiscard]] struct map_cell map_axial_to_cell(
        enum map_grid_kind, struct map_axial);
[[nodiscard]] struct map_axial map_cell_to_axial(
        enum map_grid_kind, struct map_cell);

[[nodiscard]] struct pt map_grid_cell_center(
        const struct map_grid *, struct map_cell);
[[nodiscard]] struct pt map_grid_axial_center(
        const struct map_grid *, struct map_axial);
[[nodiscard]] struct map_axial map_grid_pt_to_axial(
        const struct map_grid *, struct pt world);
[[nodiscard]] struct map_cell map_grid_pt_to_cell(
        const struct map_grid *, struct pt world);

void map_grid_hex_vertices(
        const struct map_grid *, struct map_cell, struct pt out[6]);
void map_grid_hex_edges(
        const struct map_grid *, struct map_cell, struct pt out[6]);

// Square snaps to 1/snap_div grid increments; hex tests enabled flags in
// hex_snap against the 13 Voronoi-exact points of the containing hex.
[[nodiscard]] struct pt map_grid_snap(const struct map_grid *, struct pt world);

// Formats cursor grid readout into `out` ("col, row").
void map_grid_fmt_cell(struct map_cell, struct strbuf *out);
void map_grid_fmt_pt(const struct map_grid *, struct pt world, struct strbuf *out);
