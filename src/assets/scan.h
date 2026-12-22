/* scan.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// scanner & builder
// -----------------------------------------------------------------------------

struct assets_scan_ctx
{
    struct { locus_atomic uint32_t done, total; } sources;
    locus_atomic uint32_t assets_done;
    locus_atomic uint32_t packs_error;
    locus_atomic bool cancelled;
    bool force_prefabs;
};

void assets_scan_cancel(struct assets_scan_ctx *ctx);

[[nodiscard]] bool assets_scan_build(
        const struct assets_cfg *cfg,
        struct str prefabs_dir,
        const struct assets_catalog *prev,
        struct assets_scan_ctx *ctx,
        struct assets_catalog_builder *out);
