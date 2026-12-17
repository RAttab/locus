/* assets.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// assets
// -----------------------------------------------------------------------------

struct assets_db;
struct assets_info;

enum ux_assets_pick_ev : uint8_t
{
    ux_assets_pick_ev_none = 0,
    ux_assets_pick_ev_preview,
    ux_assets_pick_ev_apply,
    ux_assets_pick_ev_cancel,
};
static_assert(sizeof(enum ux_assets_pick_ev) == 1);

struct ux_assets_pick_opts
{
    struct str context;
    enum asset_kind default_kind;
    struct str target_label;
    asset_id initial_asset;
};

void ux_assets_init(struct ux_view_state *);
struct assets_db *ux_assets_db(void);
void ux_assets_set_db(struct assets_db *owned);

void ux_assets_set_context(struct str context, enum asset_kind default_kind);
struct str ux_assets_context(void);
asset_id ux_assets_selected(void);
bool ux_assets_selected_info(struct assets_info *out);
asset_id ux_assets_poll_activated(void);

void ux_assets_begin_pick(struct ux_assets_pick_opts);
void ux_assets_end_pick(void);
bool ux_assets_is_picking(void);
void ux_assets_set_pick_can_apply(bool can_apply);
enum ux_assets_pick_ev ux_assets_poll_pick(asset_id *asset_out);
