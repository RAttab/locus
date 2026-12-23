/* palette_ui.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// multi-asset palette well
// -----------------------------------------------------------------------------

struct editor_palette_thumb
{
    struct ui_widget w;
    asset_id asset;
};

struct editor_palette_row
{
    size_t ix;
    struct editor_palette_thumb thumb;
    struct ui_label name;
    struct ui_slider weight;
    struct ui_button del;
    struct { char weight[32], del[32]; } id;
};
typedef arr(struct editor_palette_row *) editor_palette_row_arr;

struct editor_palette_ui
{
    editor_palette_row_arr rows;
    struct strbuf sig;
    uint64_t last_owner_id;
    struct ui_label empty;
    struct ui_scroll scroll;
    char empty_id[32];
    const char *id_pfx;
};

struct editor_palette_sync_opts
{
    uint64_t owner_id;
    bool enabled;
    bool picking;
    bool show_weights;
    bool show_empty;
};

struct editor_palette_ev
{
    struct { size_t ix; double val; bool changed, done; } weight;
    size_t remove_ix;
};

void editor_palette_ui_init(
        struct editor_palette_ui *, const char *empty_text, const char *id_pfx);
void editor_palette_ui_free(
        struct editor_palette_ui *, struct ui_layout_tree *, ui_node container);
void editor_palette_ui_clear(
        struct editor_palette_ui *, struct ui_layout_tree *, ui_node container);
void editor_palette_ui_build_well(
        struct editor_palette_ui *, bool hidden, ui_node *out_handle);
void editor_palette_ui_sync(
        struct editor_palette_ui *,
        struct ui_layout_tree *,
        ui_node container,
        const struct map_scatter_entry *entries,
        size_t len,
        struct editor_palette_sync_opts);
struct editor_palette_ev editor_palette_ui_event(struct editor_palette_ui *);


// -----------------------------------------------------------------------------
// shared scatter / variation parameter controls
// -----------------------------------------------------------------------------

struct editor_scatter_vals
{
    struct { double min, max; } scale, rot;
    struct { bool h, v; } flip;
    struct rgba tint, custom_color;
};

enum editor_scatter_field : uint8_t
{
    editor_scatter_field_none = 0,
    editor_scatter_field_scale_min,
    editor_scatter_field_scale_max,
    editor_scatter_field_rot_min,
    editor_scatter_field_rot_max,
    editor_scatter_field_flip_h,
    editor_scatter_field_flip_v,
    editor_scatter_field_tint,
    editor_scatter_field_custom_color,
};

struct editor_scatter_ev
{
    enum editor_scatter_field field;
    bool changed, done;
};

struct editor_scatter_ui
{
    struct { struct ui_slider min, max; } scale, rot;
    struct { struct ui_button h, v; } flip;
    struct ui_color tint, custom_color;
    struct { ui_node custom_color; } nodes;
    struct
    {
        struct { char min[32], max[32]; } scale, rot;
        struct { char h[32], v[32]; } flip;
        char tint[32], custom_color[32];
    } id;
};

void editor_build_flip_row(struct ui_button *flip_h, struct ui_button *flip_v);
void editor_scatter_ui_init(struct editor_scatter_ui *, const char *id_pfx);
void editor_scatter_ui_build(struct editor_scatter_ui *, unit lbl_w);
void editor_scatter_ui_sync(
        struct editor_scatter_ui *,
        struct ui_layout_tree *,
        struct editor_scatter_vals,
        bool enabled,
        bool show_custom_color);
struct editor_scatter_ev editor_scatter_ui_event(
        struct editor_scatter_ui *, struct editor_scatter_vals *vals);
