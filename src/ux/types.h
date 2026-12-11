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
