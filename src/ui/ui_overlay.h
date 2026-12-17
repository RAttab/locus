/* ui_overlay.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// overlay
// -----------------------------------------------------------------------------

constexpr size_t ui_overlay_cap = 8;

enum ui_overlay_kind : uint8_t
{
    ui_overlay_popup = 0, // Context menu, dropdown list, popover (outside click dismisses)
    ui_overlay_modal,     // Dimmed backdrop, swallows lower input, traps focus
};

struct ui_overlay_ops
{
    void (*event)(void *ctx);
    void (*render)(void *ctx);
    void (*dismiss)(void *ctx);
    struct rect (*bounds)(void *ctx);
    bool (*hit)(void *ctx, struct pos p);
};

void ui_overlay_init(void);
void ui_overlay_close(void);

bool ui_overlay_push(
        enum ui_overlay_kind kind,
        const struct ui_overlay_ops *ops,
        void *ctx,
        struct ui_panel *panel);
void ui_overlay_pop(void *ctx);
void ui_overlay_clear(void);

bool ui_overlay_active(void);
bool ui_overlay_has(const void *ctx);
bool ui_overlay_has_modal(void);
bool ui_overlay_blocks_panel(const struct ui_panel *panel);
size_t ui_overlay_count(void);
const void *ui_overlay_at(size_t idx);

void ui_overlay_event(void);
void ui_overlay_render(void);

struct rect ui_rect_clamp_popup(
        struct rect anchor, struct dim size, struct rect area, bool below);
