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

void ux_assets_init(struct ux_view_state *);
struct assets_db *ux_assets_db(void);
void ux_assets_set_db(struct assets_db *owned);

void ux_assets_set_context(struct str context, enum asset_kind default_kind);
struct str ux_assets_context(void);
asset_id ux_assets_selected(void);
bool ux_assets_selected_info(struct assets_info *out);
asset_id ux_assets_poll_activated(void);
