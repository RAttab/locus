/* dd.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// Dungeondraft Format 3 (.dungeondraft_map) import & export
// -----------------------------------------------------------------------------

[[nodiscard]] bool io_dd_import_mem(
        struct str name, struct str src,
        const struct io_asset_resolver *opt_res,
        struct map **out_map, struct io_report *opt_out_rep);
[[nodiscard]] bool io_dd_import(
        struct str path, const struct io_asset_resolver *opt_res,
        struct map **out_map, struct io_report *opt_out_rep);

[[nodiscard]] bool io_dd_export_mem(
        const struct map *, const struct io_asset_resolver *opt_res,
        struct strbuf *out, struct io_report *opt_out_rep);
[[nodiscard]] bool io_dd_export(
        struct str path, const struct map *,
        const struct io_asset_resolver *opt_res,
        bool backup, struct io_report *opt_out_rep);
