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
    locus_atomic uint32_t sources_done;
    locus_atomic uint32_t sources_total;
    locus_atomic uint32_t assets_done;
    locus_atomic uint32_t packs_error;
    locus_atomic bool cancelled;
};

void assets_scan_cancel(struct assets_scan_ctx *ctx);

[[nodiscard]] bool assets_scan_build(
        const struct assets_cfg *cfg,
        const struct assets_catalog *prev,
        struct assets_scan_ctx *ctx,
        struct assets_catalog_builder *out);
