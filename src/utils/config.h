/* config.h
   Rémi Attab (remi.attab@gmail.com), 01 Jan 2022
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

struct reader
{
    struct mfile file;
    struct tokenizer tok;
    size_t depth;
};

[[nodiscard]] inline bool reader_ok(const struct reader *in)
{
    return token_ok(&in->tok);
}

[[nodiscard]] enum token_type reader_peek(struct reader *);
[[nodiscard]] bool reader_peek_close(struct reader *);
[[nodiscard]] bool reader_peek_eof(struct reader *);

[[nodiscard]] bool reader_open(struct reader *);
[[nodiscard]] bool reader_close(struct reader *);
[[nodiscard]] bool reader_try_open(struct reader *);
[[nodiscard]] bool reader_try_close(struct reader *);
[[nodiscard]] bool reader_more(struct reader *);
[[nodiscard]] bool reader_next_form(struct reader *, struct str *key);

[[nodiscard]] bool reader_skip(struct reader *);
[[nodiscard]] bool reader_skip_rest(struct reader *);

[[nodiscard]] bool reader_i64(struct reader *, int64_t *out);
[[nodiscard]] bool reader_u64(struct reader *, uint64_t *out);
[[nodiscard]] bool reader_f64(struct reader *, double *out);
[[nodiscard]] bool reader_bool(struct reader *, bool *out);
[[nodiscard]] bool reader_sym(struct reader *, struct str *out);
[[nodiscard]] bool reader_str(struct reader *, struct strbuf *out);
[[nodiscard]] bool reader_str_view(struct reader *, struct strbuf *scratch, struct str *out);
[[nodiscard]] bool reader_sym_or_str(struct reader *, struct strbuf *scratch, struct str *out);
[[nodiscard]] bool reader_rgba(struct reader *, struct rgba *out);
[[nodiscard]] bool reader_rgba_compat(struct reader *, struct rgba *out);
[[nodiscard]] bool reader_bytes(struct reader *, u8_arr *out);
[[nodiscard]] bool reader_bytes_compat(struct reader *, u8_arr *out);
[[nodiscard]] bool reader_path(struct reader *, struct strbuf *out);
[[nodiscard]] bool reader_path_view(struct reader *, struct strbuf *scratch, struct str *out);
[[nodiscard]] bool reader_path_compat(struct reader *, struct strbuf *out);

[[nodiscard]] bool reader_expect(struct reader *, const char *key);
[[nodiscard]] bool reader_expect_str(struct reader *, struct str key);

struct reader_table { struct str key; uint64_t value; };
[[nodiscard]] bool reader_table(
        struct reader *, const struct reader_table *table, size_t len, uint64_t *out);
[[nodiscard]] bool reader_table_find(
        struct str key, const struct reader_table *table, size_t len, uint64_t *out);

void reader_err(struct reader *, const char *msg);
[[gnu::format(printf, 2, 3)]]
void reader_errf(struct reader *, const char *fmt, ...);


// -----------------------------------------------------------------------------
// writer
// -----------------------------------------------------------------------------

struct writer
{
    struct strbuf *mem;

    char *base, *it, *end;
    size_t depth;
    bool ok;
};

[[nodiscard]] inline bool writer_ok(const struct writer *out) { return out->ok; }

void writer_line(struct writer *);
void writer_open(struct writer *);
void writer_open_nl(struct writer *);
void writer_open_form(struct writer *, const char *key);
void writer_close(struct writer *);
void writer_close_nl(struct writer *);

void writer_i64(struct writer *, int64_t);
void writer_u64(struct writer *, uint64_t);
void writer_hex(struct writer *, uint64_t);
void writer_f64(struct writer *, double);
void writer_bool(struct writer *, bool);
void writer_sym(struct writer *, struct str);
void writer_sym_cstr(struct writer *, const char *key);
void writer_str(struct writer *, struct str);
void writer_rgba(struct writer *, struct rgba);
void writer_bytes(struct writer *, const uint8_t *data, size_t len);
void writer_path(struct writer *, struct str);

void writer_field_i64(struct writer *, const char *key, int64_t);
void writer_field_u64(struct writer *, const char *key, uint64_t);
void writer_field_hex(struct writer *, const char *key, uint64_t);
void writer_field_f64(struct writer *, const char *key, double);
void writer_field_bool(struct writer *, const char *key, bool);
void writer_field_sym(struct writer *, const char *key, struct str);
void writer_field_str(struct writer *, const char *key, struct str);
void writer_field_rgba(struct writer *, const char *key, struct rgba);
void writer_field_bytes(struct writer *, const char *key, const uint8_t *data, size_t len);
void writer_field_path(struct writer *, const char *key, struct str);


// -----------------------------------------------------------------------------
// config
// -----------------------------------------------------------------------------

enum config_mode : uint8_t
{
    config_mode_nil = 0,
    config_mode_read,
    config_mode_write,
    config_mode_write_mem,
};

struct config
{
    enum config_mode mode;
    char path[PATH_MAX];
    struct strbuf write_buf;

    union
    {
        struct reader read;
        struct writer write;
    } impl;
};

typedef bool (*config_load_fn)(struct reader *in, void *ctx);

[[nodiscard]] bool config_locus_path(struct strbuf *out);
[[nodiscard]] bool config_resolve_path(struct str *path_io, struct strbuf *resolved);
[[nodiscard]] bool config_open_file(
        struct config *, struct str path, struct reader **out_in, bool *out_missing);
[[nodiscard]] bool config_load_mem(
        struct str name, struct str src, config_load_fn load, void *ctx, bool *out_empty);
[[nodiscard]] bool config_load_file(
        struct str path, config_load_fn load, void *ctx, bool *out_missing);

[[nodiscard]] struct reader *config_read(struct config *, const char *path);
[[nodiscard]] struct reader *config_read_mem(
        struct config *, const char *name, const char *data, size_t len);

[[nodiscard]] struct writer *config_write(struct config *, const char *path);
[[nodiscard]] struct writer *config_write_mem(struct config *, struct strbuf *out);
[[nodiscard]] bool config_commit(struct config *);
void config_close(struct config *);


// -----------------------------------------------------------------------------
// splice
// -----------------------------------------------------------------------------

struct config_splice_op
{
    struct str form_name;
    struct str replacement;
};

// Scans top-level S-expression forms named `form_name` in `src` and replaces the
// first with `replacement` (or appends it if absent; removes all matching forms if
// `replacement` is empty), preserving all unrelated forms, comments, and whitespace.
[[nodiscard]] bool config_splice_form_mem(
        struct str name, struct str src, struct str form_name,
        struct str replacement, struct strbuf *out);
[[nodiscard]] bool config_splice_forms_mem(
        struct str name, struct str src,
        const struct config_splice_op *ops, size_t len, struct strbuf *out);

// Atomically updates one or more top-level forms in `path` (creating parent dirs
// if needed). If the file does not exist and all replacements are empty, succeeds
// as a no-op.
[[nodiscard]] bool config_splice_form(
        struct str path, struct str form_name, struct str replacement);
[[nodiscard]] bool config_splice_forms(
        struct str path, const struct config_splice_op *ops, size_t len);
