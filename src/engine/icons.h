/* icons.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// icons
// -----------------------------------------------------------------------------

struct icon_sprite
{
    uint32_t tex; // GL texture ID (0 when !engine_has_gl() or invalid icon)
    struct uv uv; // Top-down normalized atlas UVs
    uint16_t px;  // Physical raster bucket size in texels
    bool color;   // true -> multicolor (preserve RGB); false -> mono white (tintable)
};

static inline bool icon_valid(enum icon_id id)
{
    return id > icon_nil && id < icon_len;
}

static inline bool icon_style_valid(enum icon_style style)
{
    return style < icon_style_len;
}

bool icon_is_color(enum icon_id);
bool icon_has_style(enum icon_id, enum icon_style);
struct str icon_name(enum icon_id);
enum icon_id icon_find(struct str name);
uint16_t icon_bucket_for(unit logical_px, struct engine_scale);
struct icon_sprite icon_lookup(enum icon_id, enum icon_style, unit logical_px);
