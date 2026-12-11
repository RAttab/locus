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

typedef uint16_t ui_scope_t;
constexpr ui_scope_t ui_scope_nil = 0;
constexpr ui_scope_t ui_scope_global = 1;

typedef uint32_t ui_cmd_t;
constexpr ui_cmd_t ui_cmd_nil = 0;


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

enum ui_scope_kind : uint8_t
{
    ui_scope_kind_global = 0,
    ui_scope_kind_canvas,
    ui_scope_kind_mode,
    ui_scope_kind_panel,
};
static_assert(sizeof(enum ui_scope_kind) == 1);

enum ui_cmd_kind : uint8_t
{
    ui_cmd_action = 0,
    ui_cmd_toggle,
    ui_cmd_hint, // Passive mouse/modifier hint (not keyboard-dispatched)
};
static_assert(sizeof(enum ui_cmd_kind) == 1);

enum ui_cmd_flags : uint8_t
{
    ui_cmd_flag_nil    = 0,
    ui_cmd_flag_repeat = 1U << 0, // Allow ev_state_repeat dispatch
    ui_cmd_flag_fixed  = 1U << 1, // Non-configurable system shortcut
};
static_assert(sizeof(enum ui_cmd_flags) == 1);

enum ui_cmd_conflict_kind : uint8_t
{
    ui_cmd_conflict_none = 0,
    ui_cmd_conflict_same,   // Collision within the exact same scope
    ui_cmd_conflict_shadow, // Cross-scope overlap across co-active scopes
};
static_assert(sizeof(enum ui_cmd_conflict_kind) == 1);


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
