/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants, tables & state
// -----------------------------------------------------------------------------

constexpr unit panels_prefs_w        = 720;
constexpr unit panels_prefs_h        = 520;
constexpr unit panels_prefs_min_w    = 600;
constexpr unit panels_prefs_min_h    = 460;
constexpr unit panels_prefs_lbl_w    = 104;
constexpr unit panels_prefs_list_w   = 230;
constexpr uint64_t panels_prefs_builtin_base = 1000U;

static const struct ui_dropdown_item panels_prefs_slot_items[map_layer_slots + 1U] = {
    { .id = 1,  .text = "None" },
    { .id = 2,  .text = "1"    },
    { .id = 3,  .text = "2"    },
    { .id = 4,  .text = "3"    },
    { .id = 5,  .text = "4"    },
    { .id = 6,  .text = "5"    },
    { .id = 7,  .text = "6"    },
    { .id = 8,  .text = "7"    },
    { .id = 9,  .text = "8"    },
    { .id = 10, .text = "9"    },
    { .id = 11, .text = "0"    },
};

struct panels_prefs
{
    struct ui_modal modal;
    struct panels_grid_form form;

    struct
    {
        struct map_preset_cfg presets;
        map_layer_def_arr layers;
        struct map_prefs_cfg prefs;
    } draft;

    struct
    {
        bool is_user;
        size_t user_ix;
        enum map_preset_id builtin_id;
    } sel_preset, def_preset;

    size_t layer_ix;
    bool valid;
    const char *save_err;

    struct { ui_node general, presets, layers; } node;

    struct
    {
        struct ui_tabs tabs;

        struct
        {
            struct { struct ui_button imp, met; } units;
            struct ui_color hi_tint;
            struct ui_slider gpu_cache;
        } general;

        struct
        {
            struct ui_button add, dup, del, def;
            struct ui_list list;
            struct ui_label summary;
            struct ui_input name;
        } presets;

        struct
        {
            struct ui_button add, del, up, down, reset;
            struct ui_list list;
            struct ui_input name, h;
            struct ui_checkbox inf, print;
            struct ui_dropdown slot;
        } layers;

        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};
