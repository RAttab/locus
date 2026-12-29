/* atlas.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// paged GPU tile atlas allocator
// -----------------------------------------------------------------------------

enum render_atlas_fmt : uint8_t
{
    render_atlas_fmt_r8 = 0,
};

typedef uint32_t render_atlas_slot;
constexpr render_atlas_slot render_atlas_slot_nil = 0;

struct render_atlas;

struct render_atlas_opts
{
    uint32_t page_px; // Square page dimension in pixels (>= slot_px, <= INT32_MAX)
    uint32_t slot_px; // Square slot pitch in pixels (> 2 * pad_px)
    uint32_t pad_px;  // Per-side border excluded from inner content rect
    enum render_atlas_fmt fmt;
    enum engine_vram_cat vram_cat;
};

struct render_atlas_view
{
    uint32_t tex;     // Page GL texture handle (0 if slot is nil)
    struct rect rect; // Inner content rect in page pixel coordinates
};

void render_atlas_free(struct render_atlas *);
locus_alloc(render_atlas_free)
struct render_atlas *render_atlas_alloc(struct render_atlas_opts);

[[nodiscard]] render_atlas_slot render_atlas_slot_alloc(struct render_atlas *);
void render_atlas_slot_free(struct render_atlas *, render_atlas_slot);
void render_atlas_slot_upload(
        struct render_atlas *, render_atlas_slot, const void *px);
[[nodiscard]] struct render_atlas_view render_atlas_slot_view(
        const struct render_atlas *, render_atlas_slot);

[[nodiscard]] size_t render_atlas_page_count(const struct render_atlas *);
[[nodiscard]] size_t render_atlas_slot_count(const struct render_atlas *);
[[nodiscard]] size_t render_atlas_vram_bytes(const struct render_atlas *);
