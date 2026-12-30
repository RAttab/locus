/* image.h
   Rémi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types & limits
// -----------------------------------------------------------------------------

constexpr uint32_t image_dim_max = 32768;
constexpr uint32_t image_webp_dim_max = 16383; // WebP VP8/VP8L 14-bit dimension limit
constexpr size_t image_bytes_max = (size_t) 1 << 30; // 1 GiB decoded pixel cap

enum image_format : uint8_t
{
    image_format_nil = 0,
    image_format_png,
    image_format_webp,
    image_format_jpeg,
};

[[nodiscard]] static inline uint32_t image_format_dim_max(enum image_format fmt)
{
    return (fmt == image_format_webp) ? image_webp_dim_max : image_dim_max;
}

[[nodiscard]] bool image_format_dims_valid(
        uint32_t w, uint32_t h, enum image_format fmt);

struct image
{
    uint32_t w, h;
    struct { uint32_t x, y; } dpi; // 0 = unspecified; print DPI from/to pHYs or JFIF
    struct rgba *px;               // Top-down tightly packed w * h RGBA pixels
};

struct image_buf
{
    uint8_t *data;
    size_t len;
};

struct image_opts
{
    enum image_format format; // nil -> infer from extension (default png)
    uint32_t dpi;             // 0 -> fall back to img->dpi_{x,y} (if set)
    uint8_t quality;          // 0 -> default (90); 1..100 for lossy WebP/JPEG
    bool lossless;            // WebP lossless mode (PNG is always lossless)
    uint8_t lossless_level;   // 0 -> default (6); 1..10 -> WebP lossless preset (level - 1)
};

struct image_info
{
    enum image_format format;
    uint32_t w, h;
    struct { uint32_t x, y; } dpi;
};


// -----------------------------------------------------------------------------
// lifecycle & pixel ops
// -----------------------------------------------------------------------------

[[nodiscard]] struct image image_new(uint32_t w, uint32_t h);
void image_free(struct image *);
[[nodiscard]] struct image image_clone(const struct image *);

void image_buf_free(struct image_buf *);

static inline bool image_is_nil(struct image img)
{
    return !img.px || !img.w || !img.h;
}

static inline struct rgba *image_at(struct image *img, uint32_t x, uint32_t y)
{
    assert(img && img->px && x < img->w && y < img->h);
    return img->px + ((size_t) y * img->w) + x;
}

void image_flip_y(struct image *);


// -----------------------------------------------------------------------------
// codec i/o
// -----------------------------------------------------------------------------

enum image_format image_detect_mem(const void *data, size_t len);
enum image_format image_detect_ext(struct str path);

[[nodiscard]] struct image image_decode(const void *data, size_t len);
[[nodiscard]] struct image image_load(struct str path);

[[nodiscard]] struct image_buf image_encode(
        const struct image *, struct image_opts);
[[nodiscard]] bool image_save(const struct image *, struct str path);
[[nodiscard]] bool image_save_opts(
        const struct image *, struct str path, struct image_opts);
[[nodiscard]] bool image_probe(const void *data, size_t len, struct image_info *out);


// -----------------------------------------------------------------------------
// downscale
// -----------------------------------------------------------------------------

void image_fit_size(
        uint32_t src_w, uint32_t src_h,
        uint32_t max_w, uint32_t max_h,
        uint32_t *out_w, uint32_t *out_h);

[[nodiscard]] struct image image_downscale(
        const struct image *src, uint32_t max_w, uint32_t max_h);
[[nodiscard]] struct image image_downscale_exact(
        const struct image *src, uint32_t dst_w, uint32_t dst_h);
