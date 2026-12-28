/* token.c
   Rémi Attab (remi.attab@gmail.com), 01 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// token_type
// -----------------------------------------------------------------------------

const char *token_type_str(enum token_type type)
{
    switch (type)
    {
    case token_nil:     { return "eof"; }
    case token_open:    { return "open"; }
    case token_close:   { return "close"; }
    case token_symbol:  { return "symbol"; }
    case token_number:  { return "number"; }
    case token_float:   { return "float"; }
    case token_string:  { return "string"; }
    case token_color:   { return "color"; }
    case token_bytes:   { return "bytes"; }
    case token_path:    { return "path"; }
    case token_comment: { return "comment"; }
    default:            { assert(false); }
    }
}


// -----------------------------------------------------------------------------
// token
// -----------------------------------------------------------------------------

bool token_sym_char(char c)
{
    switch (c)
    {
    case 'a'...'z':
    case 'A'...'Z':
    case '0'...'9':
    case '@': case '_': case '*': case '-':
    case '+': case '/': case '=': case '<':
    case '>': case '.': case ':':
        return true;

    default:
        return false;
    }
}

bool token_is_symbol(struct str s)
{
    if (!s.len) return false;
    assert(s.str);

    char c0 = s.str[0];
    if (c0 >= '0' && c0 <= '9') return false;
    if ((c0 == '-' || c0 == '.') && s.len > 1 && s.str[1] >= '0' && s.str[1] <= '9')
        return false;

    for (size_t i = 0; i < s.len; ++i) {
        if (!token_sym_char(s.str[i])) return false;
    }
    return true;
}

void token_unescape(struct str raw, struct strbuf *out)
{
    strbuf_clear(out);
    if (!raw.len) return;

    strbuf_reserve(out, raw.len);
    const char *it = raw.str;
    const char *end = raw.str + raw.len;

    while (it < end) {
        const char *slash = memchr(it, '\\', (size_t) (end - it));
        if (!slash) {
            strbuf_append(out, make_str(it, (size_t) (end - it)));
            break;
        }

        if (slash > it)
            strbuf_append(out, make_str(it, (size_t) (slash - it)));

        it = slash + 1;
        assert(it < end);

        char c = 0;
        switch (*it)
        {
        case '"':  { c = '"'; break; }
        case '\\': { c = '\\'; break; }
        case 'n':  { c = '\n'; break; }
        case 't':  { c = '\t'; break; }
        case 'r':  { c = '\r'; break; }
        default:   { assert(false); }
        }
        strbuf_push(out, c);
        it++;
    }
}

void token_str(const struct token *t, struct strbuf *out)
{
    assert(t->type == token_string || t->type == token_path);
    if (!(t->flags & token_flag_escaped)) {
        strbuf_set(out, t->value.s);
        return;
    }
    token_unescape(t->value.s, out);
}


// -----------------------------------------------------------------------------
// tokenizer
// -----------------------------------------------------------------------------

extern inline bool token_ok(const struct tokenizer *);

static void token_default_err(void *, const struct tokenizer *tok, const char *msg)
{
    char str[256] = {0};
    char *it = str;
    char *end = str + sizeof(str) - 1;

    int n = snprintf(it, (size_t) (end - it), "%s:%zu:%zu: %s",
            tok->name ? tok->name : "<nil>",
            tok->row + 1, tok->col + 1,
            msg ? msg : "");
    if (n > 0) it += locus_min((ptrdiff_t) n, end - it);

    *it++ = '\n';

    ssize_t ret = write(2, str, (size_t) (it - str));
    assert(ret == (it - str));
}

void token_init(struct tokenizer *tok, const char *name, const char *src, size_t len)
{
    token_init_err(tok, name, src, len, token_default_err, nullptr);
}

void token_init_err(
        struct tokenizer *tok, const char *name, const char *src, size_t len,
        token_err_fn fn, void *ctx)
{
    assert(src || !len);
    const char *ptr = src ? src : "";

    *tok = (struct tokenizer) {
        .name = name,
        .base = ptr,
        .it = ptr,
        .end = ptr + len,
        .ok = true,
        .err = { .fn = fn, .ctx = ctx },
    };
}

void token_comments(struct tokenizer *tok, bool enable)
{
    tok->comments = enable;
}

bool token_eof(const struct tokenizer *tok)
{
    return tok->it >= tok->end;
}

char token_inc(struct tokenizer *tok)
{
    if (unlikely(token_eof(tok))) return 0;

    if (*tok->it == '\n') { tok->row++; tok->col = 0; }
    else { tok->col += (*tok->it == '\t' ? 8 : 1); } // fucking emacs...

    tok->it++;
    return token_eof(tok) ? 0 : *tok->it;
}

static bool token_is_delim(char c)
{
    return str_is_space(c) || c == '(' || c == ')' || c == '"' || c == ';';
}

static void token_skip_spaces(struct tokenizer *tok)
{
    while (!token_eof(tok)) {
        if (likely(str_is_space(*tok->it))) {
            token_inc(tok);
            continue;
        }

        if (*tok->it == ';' && !tok->comments) {
            while (!token_eof(tok) && *tok->it != '\n')
                token_inc(tok);
            continue;
        }

        return;
    }
}

static void token_goto_delim(struct tokenizer *tok)
{
    if (!token_eof(tok)) token_inc(tok);
    while (!token_eof(tok) && !token_is_delim(*tok->it))
        token_inc(tok);
}

static void token_skip_quoted(struct tokenizer *tok)
{
    char c = token_inc(tok);
    while (!token_eof(tok) && c != '"' && c != '\n') {
        if (c == '\\') {
            char esc = token_inc(tok);
            if (token_eof(tok) || esc == '\n') break;
        }
        c = token_inc(tok);
    }
    if (!token_eof(tok) && c == '"') token_inc(tok);
}

static void token_skip_bytes(struct tokenizer *tok)
{
    char c = token_inc(tok);
    while (!token_eof(tok) && c != '"')
        c = token_inc(tok);
    if (!token_eof(tok) && c == '"') token_inc(tok);
}

bool token_goto_close(struct tokenizer *tok, const struct token *token)
{
    if (token && token->type == token_close) return true;

    size_t depth = 1;
    while (depth && !token_eof(tok)) {
        token_skip_spaces(tok);
        if (token_eof(tok)) break;

        if (*tok->it == ';') {
            while (!token_eof(tok) && *tok->it != '\n')
                token_inc(tok);
            continue;
        }

        if (*tok->it == '"') {
            token_skip_quoted(tok);
            continue;
        }

        if (*tok->it == '%') {
            if (token_inc(tok) == '"') token_skip_bytes(tok);
            continue;
        }

        if (*tok->it == '$') {
            if (token_inc(tok) == '"') token_skip_quoted(tok);
            continue;
        }

        if (*tok->it == '(') depth++;
        else if (*tok->it == ')') depth--;
        token_inc(tok);
    }

    return depth == 0;
}

static void token_lex_symbol(struct tokenizer *tok, struct token *token)
{
    const char *first = tok->it;
    while (!token_eof(tok) && token_sym_char(*tok->it))
        token_inc(tok);

    token->type = token_symbol;
    token->value.s = make_str(first, (size_t) (tok->it - first));
}

static void token_lex_number(struct tokenizer *tok, struct token *token)
{
    const char *first = tok->it;
    while (!token_eof(tok) && !token_is_delim(*tok->it))
        token_inc(tok);

    size_t len = (size_t) (tok->it - first);
    const char *num = (first[0] == '-') ? first + 1 : first;
    size_t num_len = len - (size_t) (num - first);
    bool has_hex_prefix = (num_len >= 2 && num[0] == '0' && (num[1] == 'x' || num[1] == 'X'));

    bool is_float = (first[0] == '.');
    if (!is_float && !has_hex_prefix) {
        for (size_t i = 0; i < len; ++i) {
            if (first[i] == '.' || first[i] == 'e' || first[i] == 'E') {
                is_float = true;
                break;
            }
        }
    }

    struct str raw = make_str(first, len);
    if (is_float) {
        double val = 0.0;
        if (unlikely(!str_parse_f64(raw, &val))) {
            token_errf(tok, "invalid float literal: '%.*s'",
                    (int) locus_min(len, (size_t) 64), first);
            token->type = token_nil;
            return;
        }

        token->type = token_float;
        token->value.f = val;
        return;
    }

    if (first[0] == '-') {
        int64_t val = 0;
        if (unlikely(!str_parse_i64(raw, &val))) {
            token_errf(tok, "invalid number literal: '%.*s'",
                    (int) locus_min(len, (size_t) 64), first);
            token->type = token_nil;
            return;
        }

        token->type = token_number;
        token->flags |= token_flag_neg;
        token->value.i = val;
        return;
    }

    uint64_t val = 0;
    if (unlikely(!str_parse_u64(raw, &val))) {
        token_errf(tok, "invalid number literal: '%.*s'",
                (int) locus_min(len, (size_t) 64), first);
        token->type = token_nil;
        return;
    }

    token->type = token_number;
    if (len >= 2 && first[0] == '0' && first[1] == 'x')
        token->flags |= token_flag_hex;
    token->value.u = val;
}

static void token_lex_string(struct tokenizer *tok, struct token *token)
{
    const char *first = tok->it;
    char c = token_inc(tok);
    bool ok = true;
    bool escaped = false;

    while (!token_eof(tok) && c != '"' && c != '\n') {
        if (c == '\\') {
            escaped = true;
            char esc = token_inc(tok);
            if (token_eof(tok) || esc == '\n') break;
            switch (esc)
            {
            case '"': case '\\': case 'n': case 't': case 'r': { break; }
            default:
            {
                if (ok) {
                    token_errf(tok, "invalid string escape: \\%c", esc);
                    ok = false;
                }
                break;
            }
            }
        }
        c = token_inc(tok);
    }

    if (token_eof(tok) || c != '"') {
        if (ok) token_err(tok, "unterminated string");
        token->type = token_nil;
        return;
    }

    size_t inner_len = (size_t) (tok->it - (first + 1));
    token_inc(tok);
    if (!ok) {
        token->type = token_nil;
        return;
    }

    token->type = token_string;
    if (escaped) token->flags |= token_flag_escaped;
    token->value.s = make_str(first + 1, inner_len);
}

static bool token_is_color_delim(char c)
{
    return str_is_space(c) || c == '(' || c == ')' || c == ';';
}

static void token_lex_color(struct tokenizer *tok, struct token *token)
{
    const char *first = tok->it;
    while (!token_eof(tok) && !token_is_delim(*tok->it))
        token_inc(tok);

    size_t len = (size_t) (tok->it - first);
    if (!token_eof(tok) && !token_is_color_delim(*tok->it)) {
        token_errf(tok, "invalid color literal: '%.*s'",
                (int) locus_min(len, (size_t) 64), first);
        token->type = token_nil;
        return;
    }

    struct rgba rgba = {0};
    if (unlikely(!rgba_parse_hex(make_str(first, len), &rgba))) {
        token_errf(tok, "invalid color literal: '%.*s'",
                (int) locus_min(len, (size_t) 64), first);
        token->type = token_nil;
        return;
    }

    token->type = token_color;
    token->value.rgba = rgba;
}

static bool token_is_bytes_char(unsigned char c)
{
    switch (c)
    {
    case 'A'...'Z':
    case 'a'...'z':
    case '0'...'9':
    case '+': case '/': case '=':
    case ' ': case '\t': case '\n': case '\r':
        return true;

    default:
        return false;
    }
}

static void token_lex_bytes(struct tokenizer *tok, struct token *token)
{
    if (token_inc(tok) != '"') {
        token_err(tok, "expected '\"' after '%'");
        while (!token_eof(tok) && !token_is_delim(*tok->it))
            token_inc(tok);
        token->type = token_nil;
        return;
    }

    const char *first = tok->it;
    char c = token_inc(tok);
    bool ok = true;

    while (!token_eof(tok) && c != '"') {
        if (unlikely(!token_is_bytes_char((unsigned char) c))) {
            if (ok) {
                if ((unsigned char) c < 0x20 || (unsigned char) c >= 0x7F)
                    token_errf(tok, "invalid byte 0x%02x in bytes literal", (unsigned char) c);
                else
                    token_errf(tok, "invalid character '%c' in bytes literal", c);
                ok = false;
            }
        }
        c = token_inc(tok);
    }

    if (token_eof(tok) || c != '"') {
        if (ok) token_err(tok, "unterminated bytes literal");
        token->type = token_nil;
        return;
    }

    size_t inner_len = (size_t) (tok->it - (first + 1));
    token_inc(tok);
    if (!ok) {
        token->type = token_nil;
        return;
    }

    token->type = token_bytes;
    token->value.s = make_str(first + 1, inner_len);
}

static void token_lex_path(struct tokenizer *tok, struct token *token)
{
    if (token_inc(tok) != '"') {
        token_err(tok, "expected '\"' after '$'");
        while (!token_eof(tok) && !token_is_delim(*tok->it))
            token_inc(tok);
        token->type = token_nil;
        return;
    }

    const char *first = tok->it;
    char c = token_inc(tok);
    bool ok = true;
    bool escaped = false;

    while (!token_eof(tok) && c != '"' && c != '\n') {
        if (c == '\\') {
            escaped = true;
            char esc = token_inc(tok);
            if (token_eof(tok) || esc == '\n') break;
            if (esc != '"' && esc != '\\') {
                if (ok) {
                    if ((unsigned char) esc < 0x20 || (unsigned char) esc == 0x7F)
                        token_errf(tok, "invalid path escape: 0x%02x", (unsigned char) esc);
                    else
                        token_errf(tok, "invalid path escape: \\%c", esc);
                    ok = false;
                }
            }
        }
        else if (unlikely((unsigned char) c < 0x20)) {
            if (ok) {
                token_errf(tok, "invalid control char in path: 0x%02x", (unsigned char) c);
                ok = false;
            }
        }
        c = token_inc(tok);
    }

    if (token_eof(tok) || c != '"') {
        if (ok) token_err(tok, "unterminated path");
        token->type = token_nil;
        return;
    }

    size_t inner_len = (size_t) (tok->it - (first + 1));
    token_inc(tok);
    if (!ok) {
        token->type = token_nil;
        return;
    }

    token->type = token_path;
    if (escaped) token->flags |= token_flag_escaped;
    token->value.s = make_str(first + 1, inner_len);
}

struct token *token_next(struct tokenizer *tok, struct token *token)
{
    token_skip_spaces(tok);
    *token = (struct token) {
        .type = token_nil,
        .flags = token_flag_nil,
        .pos = (uint32_t) (tok->it - tok->base),
        .row = (uint32_t) tok->row,
        .col = (uint32_t) tok->col,
    };

    if (token_eof(tok)) return token;

    switch (*tok->it)
    {
    case ';':
    {
        assert(tok->comments);
        const char *first = tok->it;
        while (!token_eof(tok) && *tok->it != '\n')
            token_inc(tok);
        token->type = token_comment;
        token->value.s = make_str(first, (size_t) (tok->it - first));
        break;
    }

    case '(': { token->type = token_open; token_inc(tok); break; }
    case ')': { token->type = token_close; token_inc(tok); break; }
    case '"': { token_lex_string(tok, token); break; }
    case '#': { token_lex_color(tok, token); break; }
    case '%': { token_lex_bytes(tok, token); break; }
    case '$': { token_lex_path(tok, token); break; }
    case '0'...'9': { token_lex_number(tok, token); break; }

    case '-':
    case '.':
    {
        if (tok->it + 1 < tok->end && tok->it[1] >= '0' && tok->it[1] <= '9')
            token_lex_number(tok, token);
        else
            token_lex_symbol(tok, token);
        break;
    }

    default:
    {
        if (unlikely(!token_sym_char(*tok->it))) {
            token_errf(tok, "invalid character for symbol: %c", *tok->it);
            token_goto_delim(tok);
            token->type = token_nil;
            break;
        }
        token_lex_symbol(tok, token);
        break;
    }
    }

    return token;
}

struct token *token_peek(struct tokenizer *tok, struct token *token)
{
    struct tokenizer copy = *tok;
    token_next(&copy, token);
    if (!copy.ok) tok->ok = false;
    return token;
}

struct token *token_assert(struct tokenizer *tok, struct token *token, enum token_type exp)
{
    if (!token_ok(tok)) return nullptr;
    if (likely(token->type == exp)) return token;

    token_errf(tok, "unexpected token: %s != %s",
            token_type_str(token->type), token_type_str(exp));
    return nullptr;
}

struct token *token_expect(struct tokenizer *tok, struct token *token, enum token_type exp)
{
    return token_assert(tok, token_next(tok, token), exp);
}

void token_err(struct tokenizer *tok, const char *msg)
{
    tok->ok = false;
    if (tok->err.fn) tok->err.fn(tok->err.ctx, tok, msg);
}

void token_errf(struct tokenizer *tok, const char *fmt, ...)
{
    tok->ok = false;
    if (!tok->err.fn) return;

    char msg[256] = {0};
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    tok->err.fn(tok->err.ctx, tok, msg);
}
