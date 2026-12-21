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

    struct map_preset_cfg draft_presets;
    bool sel_preset_is_user;
    size_t sel_preset_ix;
    enum map_preset_id sel_builtin_id;
    bool def_preset_is_user;
    size_t def_preset_user_ix;
    enum map_preset_id def_preset_builtin_id;

    map_layer_def_arr draft_layers;
    struct map_prefs_cfg draft_prefs;
    size_t sel_ix;
    bool valid;
    const char *save_err;

    ui_node node_general;
    ui_node node_presets;
    ui_node node_layers;

    struct
    {
        struct ui_tabs tabs;

        struct ui_button units_imp, units_met;
        struct ui_color hi_tint;
        struct ui_slider gpu_cache;

        struct ui_button p_add, p_dup, p_del, p_def;
        struct ui_list presets;
        struct ui_label p_summary;
        struct ui_input preset_name;

        struct ui_button add, del, up, down, reset;
        struct ui_list layers;
        struct ui_input layer_name, layer_h;
        struct ui_checkbox layer_inf, layer_print;
        struct ui_dropdown layer_slot;

        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};
