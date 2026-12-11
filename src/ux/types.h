/* types.h
   Rémi Attab (remi.attab@gmail.com), 27 Oct 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// status
// -----------------------------------------------------------------------------

enum status_type : uint8_t
{
    st_info = 0,
    st_warn = 1,
    st_error = 2,
};
static_assert(sizeof(enum status_type) == 1);


// -----------------------------------------------------------------------------
// scopes & commands
// -----------------------------------------------------------------------------

enum ux_scope_id : uint16_t
{
    ux_scope_nil = 0,
    ux_scope_global = 1,
    ux_scope_light,
    ux_scope_showcase,
    ux_scope_builtin_len,
};
typedef uint16_t ux_scope_t;
static_assert(sizeof(enum ux_scope_id) == 2);

enum ux_cmd_id : uint32_t
{
    ux_cmd_nil = 0,

    // Global (toolbar & help)
    ux_cmd_file_new,
    ux_cmd_file_open,
    ux_cmd_file_save,
    ux_cmd_view_showcase,
    ux_cmd_view_light,
    ux_cmd_help_shortcuts,

    // Lighting sandbox canvas
    ux_cmd_light_sun,
    ux_cmd_light_ao,
    ux_cmd_light_objs,
    ux_cmd_light_hard,
    ux_cmd_light_roof,
    ux_cmd_light_scale,
    ux_cmd_light_vis,
    ux_cmd_light_move_torch, // ux_cmd_hint: "Left Drag"

    // Showcase panel context menu
    ux_cmd_showcase_dup,
    ux_cmd_showcase_snap,
    ux_cmd_showcase_fwd,
    ux_cmd_showcase_back,
    ux_cmd_showcase_group,
    ux_cmd_showcase_delete,

    ux_cmd_builtin_len,
};
typedef uint32_t ux_cmd_t;
static_assert(sizeof(enum ux_cmd_id) == 4);

enum ux_scope_kind : uint8_t
{
    ux_scope_kind_global = 0,
    ux_scope_kind_canvas,
    ux_scope_kind_mode,
    ux_scope_kind_panel,
};
static_assert(sizeof(enum ux_scope_kind) == 1);

enum ux_cmd_kind : uint8_t
{
    ux_cmd_action = 0,
    ux_cmd_toggle,
    ux_cmd_hint, // Passive mouse/modifier hint (not keyboard-dispatched)
};
static_assert(sizeof(enum ux_cmd_kind) == 1);

enum ux_cmd_flags : uint8_t
{
    ux_cmd_flag_nil    = 0,
    ux_cmd_flag_repeat = 1U << 0, // Allow ev_state_repeat dispatch
    ux_cmd_flag_fixed  = 1U << 1, // Non-configurable system shortcut
};
static_assert(sizeof(enum ux_cmd_flags) == 1);

enum ux_cmd_conflict_kind : uint8_t
{
    ux_cmd_conflict_none = 0,
    ux_cmd_conflict_same,   // Collision within the exact same scope
    ux_cmd_conflict_shadow, // Cross-scope overlap across co-active scopes
};
static_assert(sizeof(enum ux_cmd_conflict_kind) == 1);
