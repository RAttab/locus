/* ux_asset_slot.h
   Rémi Attab (remi.attab@gmail.com), 16 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// asset_slot
// -----------------------------------------------------------------------------

constexpr unit ux_asset_slot_h = 34;

enum ux_asset_slot_mode : uint8_t
{
    ux_asset_slot_idle = 0, // Neutral idle control
    ux_asset_slot_active,   // Mode 1 (Tool-Binding): cool-blue accent
    ux_asset_slot_picking,  // Mode 2 (Live-Audition Picking): warm-amber accent
};
static_assert(sizeof(enum ux_asset_slot_mode) == 1);

struct ux_asset_slot_opts
{
    enum asset_kind kind;
    bool empty_checker;
    const char *id;
    const char *tooltip;
};

struct ux_asset_slot
{
    struct ui_widget w;
    enum asset_kind kind;
    enum ux_asset_slot_mode mode;
    bool empty_checker;
    asset_id asset;
    struct strbuf name;
    struct strbuf sub;
};

static_assert(offsetof(struct ux_asset_slot, w) == 0);

[[nodiscard]] struct ux_asset_slot ux_asset_slot_new(struct ux_asset_slot_opts);
#define ux_asset_slot(...) ux_asset_slot_new((struct ux_asset_slot_opts) { __VA_ARGS__ })
void ux_asset_slot_free(struct ux_asset_slot *);

void ux_asset_slot_set(
        struct ux_asset_slot *,
        asset_id asset,
        struct str name,
        struct str sub,
        enum ux_asset_slot_mode mode);

bool ux_asset_slot_event(struct ux_asset_slot *);
void ux_asset_slot_render(struct ux_asset_slot *);
