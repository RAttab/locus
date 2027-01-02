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

struct panels_prefs_tab_ref
{
    bool is_user;
    size_t user_ix;
    uint8_t builtin_id;
};

struct panels_prefs_tab_state
{
    struct panels_prefs_tab_ref sel, def;
};

struct panels_prefs_tab_ui
{
    struct ui_button add, dup, del, def;
    struct ui_list list;
};

struct panels_prefs_tab_ui_opts
{
    struct { const char *add, *dup, *del, *def, *list; } id;
    struct { const char *add, *dup, *del, *def; } tip;
};

struct panels_prefs_builtin
{
    uint8_t id;
    struct str label;
};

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

    struct panels_prefs_tab_state presets, light;

    struct
    {
        struct panels_print_form form;
        struct panels_prefs_tab_state tab;
        struct strbuf link_src; // Last non-empty name of selected user preset for link retargeting
    } exp;

    struct
    {
        struct panels_prefs_tab_state tab;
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
            struct panels_prefs_tab_ui tab;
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
            struct panels_prefs_tab_ui tab;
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
            struct panels_prefs_tab_ui tab;
            struct ui_scroll scroll;
            struct ui_input name;
        } exp;

        struct
        {
            struct panels_prefs_tab_ui tab;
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


// -----------------------------------------------------------------------------
// shared preset tab CRUD & helpers
// -----------------------------------------------------------------------------

struct panels_prefs_tab_spec
{
    struct
    {
        size_t state, ui, def_name, name_input;
    } off;

    struct
    {
        size_t max;
        size_t (*len)(const struct panels_prefs *);
        void *(*at)(struct panels_prefs *, size_t ix);
        void (*erase)(struct panels_prefs *, size_t ix);
        bool (*valid)(const void *);
    } user;

    struct
    {
        uint8_t len, fallback_id;
        bool pin_def_on_del;
        size_t (*count)(void);
        struct panels_prefs_builtin (*at)(size_t ix);
        struct str (*label)(uint8_t id);
        uint8_t (*find)(struct str name);
        uint8_t (*default_id)(const struct panels_prefs *);
        bool (*is_name)(struct str name);
    } builtin;

    struct
    {
        const char *req, *builtin, *invalid, *dup;
    } err;

    struct
    {
        void (*add)(struct panels_prefs *, bool duplicate);
        void (*on_select)(struct panels_prefs *);
        void (*load_fields)(struct panels_prefs *);
        void (*sync_btns)(struct panels_prefs *);
    } fn;
};

static inline struct panels_prefs_tab_state *panels_prefs_tab_get_state(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    return (struct panels_prefs_tab_state *) (void *) ((uint8_t *) pr + spec->off.state);
}

static inline const struct panels_prefs_tab_state *panels_prefs_tab_get_state_c(
        const struct panels_prefs_tab_spec *spec, const struct panels_prefs *pr)
{
    return (const struct panels_prefs_tab_state *) (const void *) (
            (const uint8_t *) pr + spec->off.state);
}

static inline struct panels_prefs_tab_ui *panels_prefs_tab_get_ui(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    return (struct panels_prefs_tab_ui *) (void *) ((uint8_t *) pr + spec->off.ui);
}

static inline struct strbuf *panels_prefs_tab_get_def_name(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    return (struct strbuf *) (void *) ((uint8_t *) pr + spec->off.def_name);
}

static inline struct ui_input *panels_prefs_tab_get_name_input(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    return (struct ui_input *) (void *) ((uint8_t *) pr + spec->off.name_input);
}

static inline struct strbuf *panels_prefs_tab_get_user_name(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr, size_t ix)
{
    return (struct strbuf *) spec->user.at(pr, ix);
}

static struct panels_prefs_tab_ui panels_prefs_tab_init_ui(
        struct panels_prefs_tab_ui_opts o)
{
    return (struct panels_prefs_tab_ui) {
        .add  = ui_button(.text = "New", .icon = icon_plus, .id = o.id.add, .tooltip = o.tip.add),
        .dup  = ui_button(.text = "Duplicate", .icon = icon_copy, .id = o.id.dup, .tooltip = o.tip.dup),
        .del  = ui_button(.text = "Delete", .icon = icon_trash, .id = o.id.del, .tooltip = o.tip.del),
        .def  = ui_button(.text = "Set Default", .icon = icon_star, .id = o.id.def, .tooltip = o.tip.def),
        .list = ui_list(.id = o.id.list),
    };
}

static void panels_prefs_tab_build_toolbar(struct panels_prefs_tab_ui *ui)
{
    ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
        ui_item(&ui->add);
        ui_item(&ui->dup);
        ui_item(&ui->del);
        ui_spacer();
        ui_item(&ui->def);
    }
}

static void *panels_prefs_tab_selected_user(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    if (!st->sel.is_user || st->sel.user_ix >= spec->user.len(pr))
        return nullptr;
    return spec->user.at(pr, st->sel.user_ix);
}

static uint8_t panels_prefs_tab_effective_def(
        const struct panels_prefs_tab_spec *spec, const struct panels_prefs *pr)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    if (st->def.builtin_id > 0 && st->def.builtin_id < spec->builtin.len)
        return st->def.builtin_id;
    return spec->builtin.default_id
        ? spec->builtin.default_id(pr)
        : spec->builtin.fallback_id;
}

static bool panels_prefs_tab_is_default_user(
        const struct panels_prefs_tab_spec *spec, const struct panels_prefs *pr, size_t ix)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    return st->def.is_user && st->def.user_ix == ix;
}

static bool panels_prefs_tab_is_default_builtin(
        const struct panels_prefs_tab_spec *spec, const struct panels_prefs *pr, uint8_t id)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    return !st->def.is_user && panels_prefs_tab_effective_def(spec, pr) == id;
}

static bool panels_prefs_tab_is_default(
        const struct panels_prefs_tab_spec *spec, const struct panels_prefs *pr)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    if (st->sel.is_user && st->sel.user_ix < spec->user.len(pr))
        return panels_prefs_tab_is_default_user(spec, pr, st->sel.user_ix);
    return panels_prefs_tab_is_default_builtin(spec, pr, st->sel.builtin_id);
}

static void panels_prefs_tab_sync_default_name(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    struct strbuf *def_name = panels_prefs_tab_get_def_name(spec, pr);

    if (st->def.is_user && st->def.user_ix < spec->user.len(pr)) {
        struct str nm = str_trim(strbuf_str(
                panels_prefs_tab_get_user_name(spec, pr, st->def.user_ix)));
        strbuf_set(def_name, nm);
        return;
    }
    if (st->def.builtin_id > 0 && st->def.builtin_id < spec->builtin.len) {
        struct str lbl = spec->builtin.label(st->def.builtin_id);
        if (lbl.len) {
            strbuf_set(def_name, lbl);
            return;
        }
    }
    strbuf_clear(def_name);
}

static void panels_prefs_tab_sync_btns(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_ui *ui = panels_prefs_tab_get_ui(spec, pr);
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    bool can_add = spec->user.len(pr) < spec->user.max;
    const struct strbuf *u_name = panels_prefs_tab_selected_user(spec, pr);
    bool is_def = panels_prefs_tab_is_default(spec, pr);
    bool has_sel = u_name
        ? (str_trim(strbuf_str(u_name)).len > 0)
        : (spec->builtin.label(st->sel.builtin_id).len > 0);

    ui_widget_disabled(&ui->add, !can_add);
    ui_widget_disabled(&ui->dup, !can_add);
    ui_widget_disabled(&ui->del, !u_name);
    ui_widget_disabled(&ui->def, !has_sel || is_def);
    if (spec->fn.sync_btns) spec->fn.sync_btns(pr);
}

static void panels_prefs_tab_rebuild_list(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr, bool keep_scroll)
{
    struct panels_prefs_tab_ui *ui = panels_prefs_tab_get_ui(spec, pr);
    const struct panels_prefs_tab_state *st = panels_prefs_tab_get_state_c(spec, pr);
    uint64_t sel_id = st->sel.is_user
        ? (uint64_t) (st->sel.user_ix + 1U)
        : (panels_prefs_builtin_base + (uint64_t) st->sel.builtin_id);

    ui_list_rebuild(&ui->list, sel_id, keep_scroll) {
        size_t n_user = spec->user.len(pr);
        for (size_t i = 0; i < n_user; ++i) {
            const struct strbuf *u_name = panels_prefs_tab_get_user_name(spec, pr, i);
            struct strbuf *sb = ui_list_add(&ui->list, (uint64_t) (i + 1U));
            if (panels_prefs_tab_is_default_user(spec, pr, i))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, strbuf_str(u_name));
        }

        size_t n_builtin = spec->builtin.count();
        for (size_t i = 0; i < n_builtin; ++i) {
            struct panels_prefs_builtin b = spec->builtin.at(i);
            struct strbuf *sb = ui_list_add(
                    &ui->list, panels_prefs_builtin_base + (uint64_t) b.id);
            if (panels_prefs_tab_is_default_builtin(spec, pr, b.id))
                strbuf_append(sb, str_lit("[*] "));
            strbuf_append(sb, b.label);
        }
    }
    panels_prefs_tab_sync_btns(spec, pr);
}

static void panels_prefs_tab_del(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    if (!panels_prefs_tab_selected_user(spec, pr)) return;

    struct panels_prefs_tab_state *st = panels_prefs_tab_get_state(spec, pr);
    size_t ix = st->sel.user_ix;
    spec->user.erase(pr, ix);

    if (st->def.is_user) {
        if (st->def.user_ix == ix) {
            st->def = (struct panels_prefs_tab_ref) {
                .builtin_id = spec->builtin.pin_def_on_del
                    ? spec->builtin.fallback_id : 0,
            };
        }
        else if (st->def.user_ix > ix) {
            st->def.user_ix--;
        }
    }
    panels_prefs_tab_sync_default_name(spec, pr);

    size_t n_user = spec->user.len(pr);
    if (n_user > 0) {
        if (st->sel.user_ix >= n_user)
            st->sel.user_ix = n_user - 1U;
    }
    else {
        st->sel.is_user = false;
        st->sel.builtin_id = panels_prefs_tab_effective_def(spec, pr);
    }
    if (spec->fn.on_select) spec->fn.on_select(pr);

    panels_prefs_tab_rebuild_list(spec, pr, false);
    spec->fn.load_fields(pr);
}

static void panels_prefs_tab_set_default(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_state *st = panels_prefs_tab_get_state(spec, pr);
    const struct strbuf *u_name = panels_prefs_tab_selected_user(spec, pr);
    if (u_name) {
        if (!str_trim(strbuf_str(u_name)).len) return;
        st->def = (struct panels_prefs_tab_ref) {
            .is_user = true,
            .user_ix = st->sel.user_ix,
        };
    }
    else {
        if (!spec->builtin.label(st->sel.builtin_id).len) return;
        st->def = (struct panels_prefs_tab_ref) {
            .builtin_id = st->sel.builtin_id,
        };
    }
    panels_prefs_tab_sync_default_name(spec, pr);
    panels_prefs_tab_rebuild_list(spec, pr, true);
}

static void panels_prefs_tab_open(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_state *st = panels_prefs_tab_get_state(spec, pr);
    st->def = (struct panels_prefs_tab_ref) {
        .builtin_id = spec->builtin.pin_def_on_del ? spec->builtin.fallback_id : 0,
    };

    struct str def = str_trim(strbuf_str(panels_prefs_tab_get_def_name(spec, pr)));
    if (def.len) {
        bool matched_user = false;
        size_t n_user = spec->user.len(pr);
        for (size_t i = 0; i < n_user; ++i) {
            if (str_eq_ci(strbuf_str(panels_prefs_tab_get_user_name(spec, pr, i)), def)) {
                st->def.is_user = true;
                st->def.user_ix = i;
                matched_user = true;
                break;
            }
        }
        if (!matched_user) {
            uint8_t bid = spec->builtin.find(def);
            if (bid) st->def.builtin_id = bid;
        }
    }

    if (st->def.is_user) {
        st->sel = st->def;
    }
    else {
        st->sel = (struct panels_prefs_tab_ref) {
            .builtin_id = panels_prefs_tab_effective_def(spec, pr),
        };
    }
    if (spec->fn.on_select) spec->fn.on_select(pr);

    panels_prefs_tab_rebuild_list(spec, pr, false);
    spec->fn.load_fields(pr);
}

static bool panels_prefs_tab_handle_list(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_ui *ui = panels_prefs_tab_get_ui(spec, pr);
    uint64_t sel = ui_list_event(&ui->list);
    if (sel == 0) return false;

    struct panels_prefs_tab_state *st = panels_prefs_tab_get_state(spec, pr);
    bool updated = false;
    if (sel >= panels_prefs_builtin_base) {
        uint64_t bid = sel - panels_prefs_builtin_base;
        if (bid > 0 && bid < spec->builtin.len) {
            st->sel.is_user = false;
            st->sel.builtin_id = (uint8_t) bid;
            updated = true;
        }
    }
    else if (sel <= spec->user.len(pr)) {
        st->sel.is_user = true;
        st->sel.user_ix = (size_t) (sel - 1U);
        updated = true;
    }

    if (updated) {
        if (spec->fn.on_select) spec->fn.on_select(pr);
        spec->fn.load_fields(pr);
    }
    pr->save_err = nullptr;
    return true;
}

static bool panels_prefs_tab_handle_events(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_ui *ui = panels_prefs_tab_get_ui(spec, pr);
    if (ui_button_event(&ui->add)) {
        spec->fn.add(pr, false);
        pr->save_err = nullptr;
        return true;
    }
    if (ui_button_event(&ui->dup)) {
        spec->fn.add(pr, true);
        pr->save_err = nullptr;
        return true;
    }
    if (ui_button_event(&ui->del)) {
        panels_prefs_tab_del(spec, pr);
        pr->save_err = nullptr;
        return true;
    }
    if (ui_button_event(&ui->def)) {
        panels_prefs_tab_set_default(spec, pr);
        pr->save_err = nullptr;
        return true;
    }
    return panels_prefs_tab_handle_list(spec, pr);
}

static bool panels_prefs_tab_name_taken(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr, struct str name)
{
    if (spec->builtin.is_name(name)) return true;
    size_t n_user = spec->user.len(pr);
    for (size_t i = 0; i < n_user; ++i) {
        if (str_eq_ci(strbuf_str(panels_prefs_tab_get_user_name(spec, pr, i)), name))
            return true;
    }
    return false;
}

static void panels_prefs_make_unique_name(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr,
        struct str base, struct strbuf *out)
{
    strbuf_set(out, str_utf8_trunc(base, map_name_max));
    if (!panels_prefs_tab_name_taken(spec, pr, strbuf_str(out))) return;

    for (unsigned n = 2; n < 1000; ++n) {
        struct str prefix = str_utf8_trunc(base, map_name_max - 6U);
        strbuf_setf(out, "%.*s %u", str_fmt(prefix), n);
        if (!panels_prefs_tab_name_taken(spec, pr, strbuf_str(out))) return;
    }
}

static void panels_prefs_tab_make_copy_name(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr,
        struct str src_name, struct strbuf *out)
{
    locus_cleanup(strbuf_free) struct strbuf base = {0};
    struct str prefix = str_utf8_trunc(src_name, map_name_max - 8U);
    strbuf_setf(&base, "%.*s Copy", str_fmt(prefix));
    panels_prefs_make_unique_name(spec, pr, strbuf_str(&base), out);
}

static void panels_prefs_tab_finish_add(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    struct panels_prefs_tab_state *st = panels_prefs_tab_get_state(spec, pr);
    size_t n = spec->user.len(pr);
    assert(n > 0);
    st->sel = (struct panels_prefs_tab_ref) { .is_user = true, .user_ix = n - 1U };
    if (spec->fn.on_select) spec->fn.on_select(pr);
    panels_prefs_tab_rebuild_list(spec, pr, false);
    spec->fn.load_fields(pr);
    struct ui_input *name = panels_prefs_tab_get_name_input(spec, pr);
    ui_input_focus(name);
    ui_input_select_all(name);
}

static const char *panels_prefs_tab_validate(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    size_t n_user = spec->user.len(pr);
    for (size_t i = 0; i < n_user; ++i) {
        const void *u = spec->user.at(pr, i);
        struct str nm = str_trim(strbuf_str((const struct strbuf *) u));
        if (!map_valid_name(nm)) return spec->err.req;
        if (spec->builtin.is_name(nm)) return spec->err.builtin;
        if (!spec->user.valid(u)) return spec->err.invalid;
        for (size_t j = 0; j < i; ++j) {
            struct str other = str_trim(strbuf_str(panels_prefs_tab_get_user_name(spec, pr, j)));
            if (str_eq_ci(nm, other)) return spec->err.dup;
        }
    }
    return nullptr;
}

static void panels_prefs_tab_trim_names(
        const struct panels_prefs_tab_spec *spec, struct panels_prefs *pr)
{
    size_t n_user = spec->user.len(pr);
    for (size_t i = 0; i < n_user; ++i) {
        struct strbuf *name = panels_prefs_tab_get_user_name(spec, pr, i);
        strbuf_set(name, str_trim(strbuf_str(name)));
    }
    panels_prefs_tab_sync_default_name(spec, pr);
}
