/* grid_form.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// grid form
// -----------------------------------------------------------------------------

struct panels_grid_form_opts
{
    bool has_sizing; // True in New Map & Map Presets; false in Map & Grid panel
    bool live_edit;  // True in Map & Grid panel (live commit + blur revert)
    unit unit_w;     // Width of the Cell Scale unit dropdown (default 76)
};

enum panels_grid_form_ev : uint32_t
{
    panels_grid_ev_none       = 0U,
    panels_grid_ev_changed    = 1U << 0,
    panels_grid_ev_submitted  = 1U << 1,
    panels_grid_ev_kind       = 1U << 2,
    panels_grid_ev_unit       = 1U << 3,
    panels_grid_ev_scale      = 1U << 4,
    panels_grid_ev_cell_in    = 1U << 5,
    panels_grid_ev_ppi        = 1U << 6,
    panels_grid_ev_discrete   = 1U << 7,
    panels_grid_ev_break_coal = 1U << 8,
    panels_grid_ev_blur_scale = 1U << 9,
    panels_grid_ev_blur_in    = 1U << 10,
    panels_grid_ev_blur_ppi   = 1U << 11,
};

struct panels_grid_form
{
    struct panels_grid_form_opts opts;
    struct ui_layout_tree *tree;
    enum map_size_mode mode;
    enum map_unit unit;
    bool disabled;

    struct
    {
        enum map_paper_unit unit;
        double w_in, h_in, margin_in;
    } paper;

    struct
    {
        ui_node grid, print, cell_in;
        struct { ui_node grid, print; } ppi;
    } node;

    struct
    {
        struct { struct ui_button grid, print; } mode;
        struct { struct ui_input w, h; struct ui_button swap; } grid;

        struct
        {
            struct ui_dropdown preset, unit;
            struct ui_input w, h, margin;
            struct ui_button swap;
        } paper;

        struct ui_dropdown kind, unit;

        struct
        {
            struct ui_input scale, in;
            struct ui_button in_1, in_half;
        } cell;

        struct
        {
            struct ui_input input;
            struct ui_button p70, p100, p140, p150, p300;
        } ppi;
    } ui;
};

void panels_grid_form_init(struct panels_grid_form *, struct panels_grid_form_opts);
void panels_grid_form_build(struct panels_grid_form *, struct ui_layout_tree *, unit lbl_w);

void panels_grid_form_set_disabled(struct panels_grid_form *, bool disabled);
void panels_grid_form_set_phys_unit(struct panels_grid_form *, enum map_paper_unit);
bool panels_grid_form_get_cell_in(struct panels_grid_form *, double *out_in);

void panels_grid_form_load_preset(struct panels_grid_form *, const struct map_preset_def *);
void panels_grid_form_sync_grid(struct panels_grid_form *, const struct map_grid *, bool force_inputs);
void panels_grid_form_revert(struct panels_grid_form *, const struct map_grid *, uint32_t mask);

struct panels_grid_form_out
{
    struct map_preset_def *preset;
    struct map_grid *grid;
    const char **err;
};

bool panels_grid_form_read_preset(
        struct panels_grid_form *, struct panels_grid_form_out out);
void panels_grid_form_fmt_summary(
        const struct map_grid *, enum map_size_mode,
        enum map_paper_unit, struct strbuf *out);

uint32_t panels_grid_form_event(struct panels_grid_form *);
