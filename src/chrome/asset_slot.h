/* asset_slot.h
   Rémi Attab (remi.attab@gmail.com), 16 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// asset_slot
// -----------------------------------------------------------------------------

constexpr unit chrome_asset_slot_h = 34;

enum chrome_asset_slot_mode : uint8_t
{
    chrome_asset_slot_idle = 0, // Neutral idle control
    chrome_asset_slot_active,   // Mode 1 (Tool-Binding): cool-blue accent
    chrome_asset_slot_picking,  // Mode 2 (Live-Audition Picking): warm-amber accent
};
static_assert(sizeof(enum chrome_asset_slot_mode) == 1);

struct chrome_asset_slot_opts
{
    enum asset_kind kind;
    bool empty_checker;
    const char *id;
    const char *tooltip;
};

struct chrome_asset_slot
{
    struct ui_widget w;
    enum asset_kind kind;
    enum chrome_asset_slot_mode mode;
    bool empty_checker;
    asset_id asset;
    struct strbuf name;
    struct strbuf sub;
};

static_assert(offsetof(struct chrome_asset_slot, w) == 0);

[[nodiscard]] struct chrome_asset_slot chrome_asset_slot_new(struct chrome_asset_slot_opts);
#define chrome_asset_slot(...) chrome_asset_slot_new((struct chrome_asset_slot_opts) { __VA_ARGS__ })
void chrome_asset_slot_free(struct chrome_asset_slot *);

void chrome_asset_slot_set(
        struct chrome_asset_slot *,
        asset_id asset,
        struct str name,
        struct str sub,
        enum chrome_asset_slot_mode mode);

enum icon_id chrome_asset_kind_icon(enum asset_kind);

bool chrome_asset_slot_event(struct chrome_asset_slot *);
void chrome_asset_slot_render(struct chrome_asset_slot *);
