/* ui_scope.h
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// scope
// -----------------------------------------------------------------------------

constexpr size_t ui_scope_stack_cap = 8;
constexpr size_t ui_scope_str_max = 1024;

struct ui_scope_spec
{
    struct str name;       // Stable id ("global", "light", "area", "area.square")
    struct str label;      // Display label ("Global", "Lighting", "Area Tool", "Square")
    enum ui_scope_kind kind;
    ui_scope_t parent;     // 0 -> ui_scope_global (except global itself)
};

struct ui_scope_info
{
    ui_scope_t id;
    struct strbuf name;
    struct strbuf label;
    enum ui_scope_kind kind;
    ui_scope_t parent;
};

void ui_scope_init(void);
void ui_scope_close(void);
void ui_scope_reset(void);

ui_scope_t ui_scope_add(struct ui_scope_spec); // For dynamic modes & unit tests
#define ui_scope(...) ui_scope_add((struct ui_scope_spec) { __VA_ARGS__ })

ui_scope_t ui_scope_find(struct str name);
const struct ui_scope_info *ui_scope_info(ui_scope_t);
size_t ui_scope_count(void);

void ui_scope_set_canvas(ui_scope_t); // Prunes active modes owned by a different canvas
// Canvas-owned modes require their ancestor canvas scope to be active.
void ui_scope_set_mode(ui_scope_t); // Replaces sibling modes, preserves/auto-pushes ancestors
void ui_scope_push(ui_scope_t);
void ui_scope_pop(ui_scope_t);      // Pops scope and any child scopes above it
void ui_scope_clear_modes(void);

bool ui_scope_is_active(ui_scope_t);
size_t ui_scope_active_stack(ui_scope_t *out, size_t cap); // Lowest (global) -> highest

enum ui_cmd_conflict_kind ui_scope_relation(ui_scope_t a, ui_scope_t b);
