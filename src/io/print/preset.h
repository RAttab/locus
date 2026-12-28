/* preset.h
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants, enums & built-in export presets
// -----------------------------------------------------------------------------

constexpr size_t io_max_user_export_presets = 64;

enum io_export_preset_id : uint8_t
{
    io_export_preset_nil = 0,
    io_export_preset_print_match,
    io_export_preset_letter_tiled,
    io_export_preset_a4_tiled,
    io_export_preset_vtt_webp,
    io_export_preset_handout,
    io_export_preset_len,
};
static_assert(sizeof(enum io_export_preset_id) == 1);

constexpr enum io_export_preset_id io_export_preset_default_id =
    io_export_preset_print_match;

struct io_export_preset
{
    enum io_export_preset_id id;
    struct str key;
    struct str label;
    struct io_print_opts opts;
};

struct io_export_preset_def
{
    struct strbuf name;
    struct io_print_opts opts;
    bool builtin;
};
typedef arr(struct io_export_preset_def) io_export_preset_def_arr;

struct io_export_preset_cfg
{
    struct strbuf default_name; // Matches a user preset name or built-in label/key
    io_export_preset_def_arr user;
};

size_t io_export_preset_count(void);
const struct io_export_preset *io_export_preset_get(enum io_export_preset_id);
const struct io_export_preset *io_export_preset_at(size_t ix);
const struct io_export_preset *io_export_preset_find(struct str key);
const struct io_export_preset *io_export_preset_find_any(struct str name_or_key);
[[nodiscard]] bool io_export_preset_is_builtin_name(struct str name);


// -----------------------------------------------------------------------------
// user export presets & (export-presets ...) persistence
// -----------------------------------------------------------------------------

void io_export_preset_def_free(struct io_export_preset_def *);
void io_export_preset_def_arr_free(io_export_preset_def_arr *);
[[nodiscard]] struct io_export_preset_def io_export_preset_def_clone(
        const struct io_export_preset_def *);
[[nodiscard]] struct io_export_preset_def io_export_preset_def_from_builtin(
        enum io_export_preset_id);
[[nodiscard]] bool io_export_preset_def_valid(const struct io_export_preset_def *);
[[nodiscard]] bool io_export_preset_def_eq(
        const struct io_export_preset_def *a, const struct io_export_preset_def *b);

void io_export_preset_cfg_free(struct io_export_preset_cfg *);
void io_export_preset_cfg_copy(
        struct io_export_preset_cfg *dst, const struct io_export_preset_cfg *src);
void io_export_preset_cfg_default(struct io_export_preset_cfg *out);
[[nodiscard]] struct io_export_preset_def *io_export_preset_cfg_find_user(
        struct io_export_preset_cfg *, struct str name);
[[nodiscard]] const struct io_export_preset_def *io_export_preset_cfg_find_user_c(
        const struct io_export_preset_cfg *, struct str name);
[[nodiscard]] bool io_export_preset_cfg_find_any(
        const struct io_export_preset_cfg *, struct str name,
        struct str *opt_out_key, struct io_print_opts *opt_out_opts);
[[nodiscard]] struct io_export_preset_def io_export_preset_cfg_resolve_default(
        const struct io_export_preset_cfg *);
[[nodiscard]] bool io_export_preset_cfg_upsert(
        struct io_export_preset_cfg *, const struct io_export_preset_def *);
[[nodiscard]] bool io_export_preset_cfg_remove(
        struct io_export_preset_cfg *, struct str name);

[[nodiscard]] bool io_export_preset_cfg_load(
        struct io_export_preset_cfg *out, struct str path);
[[nodiscard]] bool io_export_preset_cfg_load_mem(
        struct io_export_preset_cfg *out, struct str name, struct str src);
[[nodiscard]] bool io_export_preset_cfg_save(
        const struct io_export_preset_cfg *, struct str path);
[[nodiscard]] bool io_export_preset_cfg_save_mem(
        const struct io_export_preset_cfg *, struct strbuf *out);
