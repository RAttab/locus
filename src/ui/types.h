/* types.h
   Remi Attab (remi.attab@gmail.com), 04 Nov 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

struct ui_style;
struct ui_panel;
struct ui_layout;
struct ui_widget;


// -----------------------------------------------------------------------------
// types
// -----------------------------------------------------------------------------

enum ui_align : uint8_t
{
    ui_align_left = 0,
    ui_align_center,
    ui_align_right,
};


// -----------------------------------------------------------------------------
// macros
// -----------------------------------------------------------------------------

#define ui_set(elem)                            \
    ({                                          \
        typeof(elem) elem_ = (elem);            \
        elem_->w.disabled = false;              \
        ui_str_buf(&elem_->str);                \
    })

#define ui_set_nil(elem)                        \
    do {                                        \
        typeof(elem) elem_ = (elem);            \
        ui_widget_disable(elem_);               \
        ui_str_set_nil(&elem_->str);            \
    } while (false)
