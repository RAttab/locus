/* ux_assets.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// assets
// -----------------------------------------------------------------------------

struct assets_db;

void ux_assets_init(struct ux_view_state *);
struct assets_db *ux_assets_db(void);
void ux_assets_set_db(struct assets_db *owned);
