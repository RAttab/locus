/* print_form.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// shared print & export options form
// -----------------------------------------------------------------------------

enum panels_print_form_ev : uint32_t
{
    panels_print_ev_none      = 0U,
    panels_print_ev_changed   = 1U << 0,
    panels_print_ev_discrete  = 1U << 1,
    panels_print_ev_submitted = 1U << 2,
};

struct panels_print_form
{
    struct ui_layout_tree *tree;
    enum map_unit_system units;
    bool disabled;
    enum map_paper_id prev_paper;
    struct { uint32_t ppi; double cell_in; bool has; } map_scale;

    struct { ui_node quality, lossless, tile, custom; } node;

    struct
    {
        struct ui_dropdown scope, format;
        struct ui_slider quality;
        struct ui_button lossless;

        struct
        {
            struct ui_input input;
            struct ui_button match;
        } ppi;

        struct
        {
            struct ui_input in;
            struct ui_button match, in_1, in_half;
        } cell;

        struct { struct ui_checkbox grid, lighting, non_print; } show;

        struct
        {
            struct ui_checkbox enabled, crop_marks;
            struct ui_dropdown paper, orient;
            struct { struct ui_input w, h; } custom;
            struct ui_input margin, overlap;
        } tile;

        struct ui_input max_mb;
    } ui;
};

void panels_print_form_init(struct panels_print_form *, enum map_unit_system);
void panels_print_form_build(struct panels_print_form *, struct ui_layout_tree *, unit lbl_w);

void panels_print_form_set_disabled(struct panels_print_form *, bool disabled);
void panels_print_form_set_units(struct panels_print_form *, enum map_unit_system);
void panels_print_form_set_map_scale(
        struct panels_print_form *, uint32_t ppi, double cell_in);
void panels_print_form_load(struct panels_print_form *, const struct io_print_opts *);

struct panels_print_form_out
{
    struct io_print_opts *opts;
    const char **err;
};

[[nodiscard]] bool panels_print_form_read(
        const struct panels_print_form *, struct panels_print_form_out out);
uint32_t panels_print_form_event(struct panels_print_form *);
const char *panels_print_format_str(enum image_format);
