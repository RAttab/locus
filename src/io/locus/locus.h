/* locus.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// .locus v1 map persistence
// -----------------------------------------------------------------------------

struct io_locus_export
{
    bool has_opts;
    struct strbuf preset;
    struct io_print_opts opts;
};

struct io_locus_save_opts
{
    bool portable;
    bool no_backup;
    const uint8_t *thumb_webp;
    size_t thumb_len;
    const struct io_asset_resolver *res;
    const io_embed_asset_arr *fallback;
    io_embed_asset_arr *out_embeds; // Optional: receives collected embeds on portable save
    struct
    {
        const struct io_print_opts *opts; // nullptr -> omit (export ...)
        struct str preset;                // optional matched preset name
    } export_cfg;
};

struct io_locus_meta
{
    uint32_t version;
    uint32_t level_count;
    struct strbuf name;
    struct map_grid grid;
    bool portable;
    bool has_thumb;
};

struct io_locus_load_out
{
    struct map *map;
    io_embed_asset_arr embeds;
    struct io_locus_export export_cfg;
    bool portable;
    bool had_embeds;
};

void io_locus_meta_free(struct io_locus_meta *);
void io_locus_load_out_free(struct io_locus_load_out *);

[[nodiscard]] bool io_locus_save_mem(
        const struct map *, struct io_locus_save_opts,
        struct strbuf *out, struct io_report *opt_out_rep);
[[nodiscard]] bool io_locus_save(
        struct str str_path, const struct map *, struct io_locus_save_opts,
        struct io_report *opt_out_rep);

[[nodiscard]] bool io_locus_load_mem(
        struct str name, struct str src,
        struct io_locus_load_out *out, struct io_report *opt_out_rep);
[[nodiscard]] bool io_locus_load(
        struct str path,
        struct io_locus_load_out *out, struct io_report *opt_out_rep);

[[nodiscard]] bool io_locus_probe_mem(
        struct str name, struct str src,
        struct io_locus_meta *out_meta, u8_arr *opt_out_thumb_webp);
[[nodiscard]] bool io_locus_probe(
        struct str path,
        struct io_locus_meta *out_meta, u8_arr *opt_out_thumb_webp);
