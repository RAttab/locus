/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants, tables & state
// -----------------------------------------------------------------------------

constexpr uint64_t panels_prefs_builtin_base     = 1000U;
constexpr uint64_t panels_prefs_export_auto_id   = 1U;
constexpr uint64_t panels_prefs_export_user_base = 100U;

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

static const struct ui_dropdown_item panels_prefs_band_items[] = {
    { .id = 1, .text = "Off"     },
    { .id = 2, .text = "2 Bands" },
    { .id = 3, .text = "3 Bands" },
    { .id = 4, .text = "4 Bands" },
    { .id = 5, .text = "5 Bands" },
    { .id = 6, .text = "6 Bands" },
};

static const struct ui_dropdown_item panels_prefs_band_scope_items[map_light_bands_scope_len] = {
    { .id = map_light_bands_all + 1U,     .text = "All"          },
    { .id = map_light_bands_indoors + 1U, .text = "Indoors"      },
    { .id = map_light_bands_lights + 1U,  .text = "Local Lights" },
};

static const struct ui_dropdown_item panels_prefs_autosave_items[] = {
    { .id = 1, .text = "Off"    },
    { .id = 2, .text = "30 sec" },
    { .id = 3, .text = "1 min"  },
    { .id = 4, .text = "2 min"  },
    { .id = 5, .text = "5 min"  },
    { .id = 6, .text = "10 min" },
    { .id = 7, .text = "15 min" },
    { .id = 8, .text = "30 min" },
};

static constexpr uint32_t panels_prefs_autosave_secs[] = {
    0, 30, 60, 120, 300, 600, 900, 1800,
};
static_assert(array_len(panels_prefs_autosave_items) == array_len(panels_prefs_autosave_secs));

struct panels_prefs
{
    struct ui_modal modal;
    struct panels_grid_form form;

    struct
    {
        struct map_preset_cfg presets;
        struct map_light_preset_cfg light_presets;
        struct io_export_preset_cfg export_presets;
        struct map_palette_cfg palettes;
        map_layer_def_arr layers;
        struct map_prefs_cfg prefs;
    } draft;

    struct
    {
        bool is_user;
        size_t user_ix;
        enum map_preset_id builtin_id;
    } sel_preset, def_preset;

    struct
    {
        struct
        {
            bool is_user;
            size_t user_ix;
            enum map_light_preset_id builtin_id;
        } sel, def;
    } light;

    struct
    {
        struct panels_print_form form;
        struct
        {
            bool is_user;
            size_t user_ix;
            enum io_export_preset_id builtin_id;
        } sel, def;
        struct strbuf link_src; // Last non-empty name of selected user preset for link retargeting
    } exp;

    struct
    {
        struct
        {
            bool is_user;
            size_t user_ix;
            enum map_palette_preset_id builtin_id;
        } sel, def;
        size_t color_ix;
    } pal;

    size_t layer_ix;
    bool valid;
    const char *save_err;

    struct { ui_node general, presets, layers, lights, exp, pal; } node;

    struct
    {
        struct ui_tabs tabs;

        struct
        {
            struct { struct ui_button imp, met; } units;
            struct ui_dropdown light_quality;
            struct { struct ui_button auto_btn, on, off; } draft;
            struct ui_color hi_tint;
            struct { struct ui_button auto_btn; struct ui_slider slider; } gpu_cache;
            struct ui_dropdown autosave;
            struct ui_checkbox backup;
            struct ui_checkbox nonprint_outline;
        } general;

        struct
        {
            struct ui_button add, dup, del, def;
            struct ui_list list;
            struct ui_scroll scroll;
            struct ui_label summary;
            struct ui_input name;
            struct ui_dropdown exp_preset;
        } presets;

        struct
        {
            struct ui_button add, del, up, down, reset;
            struct ui_list list;
            struct ui_input name, h;
            struct ui_checkbox inf, print;
            struct ui_dropdown slot;
        } layers;

        struct
        {
            struct ui_button add, dup, del, def;
            struct ui_list list;
            struct ui_scroll scroll;
            struct ui_input name;
            struct
            {
                struct
                {
                    struct ui_checkbox on;
                    struct ui_color color;
                    struct ui_slider intensity;
                } out, in;
            } amb;
            struct
            {
                struct ui_checkbox on;
                struct ui_color color;
                struct ui_slider intensity, indoor, azimuth, elevation, softness;
            } sun;
            struct { struct ui_checkbox hard_walls, obj_shadows, smooth_objs, soft_objs, denoise; } shadows;
            struct
            {
                struct ui_checkbox on;
                struct ui_slider radius, strength;
            } ao;
            struct
            {
                struct ui_slider exposure, knee;
                struct { struct ui_slider desat, floor; } shadow;
                struct { struct ui_dropdown count, scope; struct ui_slider soft; } bands;
            } grade;
        } lights;

        struct
        {
            struct ui_button add, dup, del, def;
            struct ui_list list;
            struct ui_scroll scroll;
            struct ui_input name;
        } exp;

        struct
        {
            struct ui_button add, dup, del, def;
            struct ui_list list;
            struct ui_input name;
            struct ui_label count;
            struct panels_palette_grid grid;
            struct ui_color color;
            struct { struct ui_button add, del, left, right; } col;
        } pal;

        struct ui_label error;
        struct ui_button cancel, apply;
    } ui;
};

static void panels_prefs_make_unique_name(
        const struct panels_prefs *pr, struct str base,
        bool (*taken)(const struct panels_prefs *, struct str),
        struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!taken(pr, strbuf_str(out))) return;

    for (unsigned n = 2; n < 1000; ++n) {
        struct str prefix = str_utf8_trunc(base, map_name_max - 6U);
        strbuf_setf(out, "%.*s %u", str_fmt(prefix), n);
        if (!taken(pr, strbuf_str(out))) return;
    }
}
