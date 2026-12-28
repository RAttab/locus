/* token.h
   Rémi Attab (remi.attab@gmail.com), 01 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

struct strbuf;


// -----------------------------------------------------------------------------
// token_type
// -----------------------------------------------------------------------------

enum token_type : uint8_t
{
    token_nil = 0,
    token_open,
    token_close,
    token_symbol,
    token_number,
    token_float,
    token_string,
    token_color,
    token_bytes,
    token_path,
    token_comment,
};
static_assert(sizeof(enum token_type) == 1);

const char *token_type_str(enum token_type);


// -----------------------------------------------------------------------------
// token
// -----------------------------------------------------------------------------

enum token_flags : uint8_t
{
    token_flag_nil     = 0,
    token_flag_neg     = 1U << 0,
    token_flag_hex     = 1U << 1,
    token_flag_escaped = 1U << 2,
};

struct token
{
    enum token_type type;
    enum token_flags flags;
    uint32_t pos, row, col;
    union
    {
        struct str s;
        int64_t i;
        uint64_t u;
        double f;
        struct rgba rgba;
    } value;
};
static_assert(sizeof(struct token) == 32);

[[nodiscard]] bool token_sym_char(char c);
[[nodiscard]] bool token_is_symbol(struct str);

void token_unescape(struct str raw, struct strbuf *out);
void token_str(const struct token *, struct strbuf *out);


// -----------------------------------------------------------------------------
// tokenizer
// -----------------------------------------------------------------------------

struct tokenizer;
typedef void (*token_err_fn)(void *ctx, const struct tokenizer *, const char *msg);

struct tokenizer
{
    const char *name;
    const char *base, *it, *end;
    size_t row, col;

    bool ok;
    bool comments;

    struct
    {
        token_err_fn fn;
        void *ctx;
    } err;
};

void token_init(struct tokenizer *, const char *name, const char *src, size_t len);
void token_init_err(
        struct tokenizer *, const char *name, const char *src, size_t len,
        token_err_fn fn, void *ctx);

[[nodiscard]] inline bool token_ok(const struct tokenizer *tok) { return tok->ok; }
void token_comments(struct tokenizer *, bool enable);

[[nodiscard]] bool token_eof(const struct tokenizer *);
char token_inc(struct tokenizer *);
[[nodiscard]] bool token_goto_close(struct tokenizer *, const struct token *);

struct token *token_next(struct tokenizer *, struct token *);
struct token *token_peek(struct tokenizer *, struct token *);
struct token *token_expect(struct tokenizer *, struct token *, enum token_type exp);
struct token *token_assert(struct tokenizer *, struct token *, enum token_type exp);

void token_err(struct tokenizer *, const char *msg);
[[gnu::format(printf, 2, 3)]]
void token_errf(struct tokenizer *, const char *fmt, ...);
