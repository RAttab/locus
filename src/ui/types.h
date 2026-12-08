/* types.h
   Remi Attab (remi.attab@gmail.com), 04 Nov 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

struct ui_style;
struct ui_panel;
struct ui_layout_tree;
struct ui_widget;
struct ui_widget_ops;
struct ui_overlay;
struct ui_scroll;
struct ui_section;


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

enum ui_align : uint8_t
{
    ui_align_start = 0,
    ui_align_left = 0,
    ui_align_center,
    ui_align_end,
    ui_align_right = ui_align_end,
    ui_align_stretch,
};

enum ui_dir : uint8_t
{
    ui_dir_col = 0,
    ui_dir_row,
};

struct ui_shortcut
{
    uint16_t key;
    enum ev_mods mods;
};

static inline struct ui_shortcut make_ui_shortcut(uint16_t key, enum ev_mods mods)
{
    return (struct ui_shortcut) { .key = key, .mods = mods };
}

static inline struct ui_shortcut ui_shortcut_nil(void)
{
    return (struct ui_shortcut) {0};
}

static inline bool ui_shortcut_is_nil(struct ui_shortcut sc)
{
    return sc.key == 0;
}


// -----------------------------------------------------------------------------
// macros
// -----------------------------------------------------------------------------

#define ui_set_impl(elem, uelem)                \
    ({                                          \
        typeof(elem) uelem = (elem);            \
        uelem->w.disabled = false;              \
        ui_widget_dirty(uelem);                 \
        ui_str_buf(&uelem->str);                \
    })
#define ui_set(elem) ui_set_impl((elem), locus_unique(ui_elem))

#define ui_set_nil_impl(elem, uelem)            \
    do {                                        \
        typeof(elem) uelem = (elem);            \
        ui_widget_disable(uelem);               \
        ui_widget_dirty(uelem);                 \
        ui_str_set_nil(&uelem->str);            \
    } while (false)
#define ui_set_nil(elem) ui_set_nil_impl((elem), locus_unique(ui_elem))
