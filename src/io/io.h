/* io.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// report & warnings
// -----------------------------------------------------------------------------

void io_report_free(struct io_report *);
void io_report_set_err(struct io_report *, struct str msg);
void io_report_warn(
        struct io_report *, enum io_warn_kind, uint32_t count, struct str msg);
[[nodiscard]] uint32_t io_report_warn_count(const struct io_report *);


// -----------------------------------------------------------------------------
// embedded assets, asset visitor, & format detection
// -----------------------------------------------------------------------------

void io_area_visit_assets(const struct map_area *, io_asset_visit_fn, void *ctx);
void io_level_visit_assets(const struct map_level *, io_asset_visit_fn, void *ctx);

void io_embed_asset_free(struct io_embed_asset *);
[[nodiscard]] struct io_embed_asset io_embed_asset_clone(const struct io_embed_asset *);
void io_embed_asset_arr_free(io_embed_asset_arr *);

[[nodiscard]] enum io_format io_detect_ext(struct str path);
