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

typedef uint32_t ui_node;
constexpr ui_node ui_node_nil = UINT32_MAX;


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
