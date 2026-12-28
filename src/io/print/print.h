/* print.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants, enums & options
// -----------------------------------------------------------------------------

constexpr uint32_t io_print_chunk_max_px  = 2048;
constexpr uint8_t  io_print_min_quality   = 20;
constexpr uint8_t  io_print_def_quality   = 90;
constexpr uint32_t io_print_max_sheets    = 256;
constexpr double   io_print_max_margin_in = 2.0;
constexpr double   io_print_max_overlap_in = 2.0;
constexpr double   io_print_min_trim_in   = 0.5;

enum io_print_scope : uint8_t
{
    io_print_active_level = 0,
    io_print_all_levels,
    io_print_scope_len,
};
static_assert(sizeof(enum io_print_scope) == 1);

enum io_print_orient : uint8_t
{
    io_print_portrait = 0,
    io_print_landscape,
    io_print_orient_len,
};
static_assert(sizeof(enum io_print_orient) == 1);

struct io_print_opts
{
    enum image_format format;     // png / webp / jpeg
    uint8_t quality;              // 1..100 for lossy webp/jpeg (0 -> 90)
    bool lossless;                // webp lossless
    enum io_print_scope scope;
    uint32_t ppi;                 // 0 -> use map->grid.ppi
    double cell_in;               // 0.0 -> use map->grid.cell.in
    struct { bool grid, lighting, non_print; } show;
    struct
    {
        bool enabled;
        enum map_paper_id paper;
        enum io_print_orient orient;
        struct { double w_in, h_in; } custom;
        double margin_in;         // white margin around trim (default 0.25", [0..2.0])
        double overlap_in;        // artwork bleed/overlap across tiles (default 0.25", [0..2.0])
        bool crop_marks;          // dark corner crop/alignment marks + edge sheet label
    } tile;
    uint64_t size_cap_bytes;      // 0 -> unlimited
};


// -----------------------------------------------------------------------------
// tiling plan & size-cap recommendation
// -----------------------------------------------------------------------------

struct io_print_sheet
{
    uint32_t row, col;            // 1-based sheet index
    struct bbox world;            // world-space rect rendered inside art_px
    struct { uint32_t w, h; } px; // full sheet pixel dimensions
    struct { uint32_t x, y, w, h; } art_px;  // artwork+overlap rect inside sheet
    struct { uint32_t x, y, w, h; } trim_px; // trim rect for crop marks
};
typedef arr(struct io_print_sheet) io_print_sheet_arr;

struct io_print_plan
{
    uint32_t ppi;
    double cell_in;
    double bpp_scale; // Empirical BPP multiplier (default 1.0)
    struct { uint32_t w, h; } map_px;
    struct { uint32_t rows, cols; } grid;
    io_print_sheet_arr sheets;
    uint64_t est_bytes_per_sheet;
};

struct io_print_rec
{
    bool over_cap;
    enum image_format format;
    uint8_t quality;
    uint32_t ppi;
    uint64_t est_bytes;
};

[[nodiscard]] static inline bool io_print_format_is_lossy(
        enum image_format fmt, bool lossless)
{
    return (fmt == image_format_jpeg) || (fmt == image_format_webp && !lossless);
}

[[nodiscard]] struct io_print_opts io_print_opts_default(void);
[[nodiscard]] bool io_print_opts_valid(const struct io_print_opts *);
[[nodiscard]] bool io_print_opts_eq(
        const struct io_print_opts *a, const struct io_print_opts *b);

void io_print_plan_free(struct io_print_plan *);
[[nodiscard]] bool io_print_plan_build(
        const struct map_grid *, const struct io_print_opts *,
        struct io_print_plan *out);
[[nodiscard]] double io_print_estimate_bpp(
        enum image_format fmt, uint8_t quality, bool lossless, uint32_t ppi);
void io_print_plan_set_bpp_scale(
        struct io_print_plan *, const struct io_print_opts *, double scale);
[[nodiscard]] struct io_print_rec io_print_recommend(
        const struct io_print_plan *, const struct io_print_opts *);

bool io_print_sheet_path(
        struct str base_path, struct str level_name, bool multi_level,
        const struct io_print_sheet *opt_sheet, bool multi_sheet,
        enum image_format fmt, struct strbuf *out);


// -----------------------------------------------------------------------------
// sheet composition & chunked export
// -----------------------------------------------------------------------------

[[nodiscard]] bool io_print_export_sheet(
        const struct map *, map_id level_id,
        const struct io_print_opts *, const struct io_print_sheet *,
        struct str out_path, io_level_render_fn, void *render_ctx,
        struct io_report *opt_out_rep);
