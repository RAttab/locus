/* config.c
   Rémi Attab (remi.attab@gmail.com), 02 Jan 2022
   FreeBSD-style copyright and disclaimer apply
*/




// -----------------------------------------------------------------------------
// reader
// -----------------------------------------------------------------------------

static bool reader_init(struct reader *reader, const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        errf_errno("unable to open config '%s'", path);
        return false;
    }

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        errf_errno("unable to stat config '%s'", path);
        close(fd);
        return false;
    }

    if (st.st_size <= 0) {
        errf("unable to mmap empty config '%s'", path);
        close(fd);
        return false;
    }

    size_t len = (size_t) st.st_size;
    const char *ptr = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);

    if (ptr == MAP_FAILED) {
        errf_errno("unable to mmap config '%s'", path);
        return false;
    }

    reader->file = (struct mfile) { .ptr = ptr, .len = len };
    reader->ctx = token_ctx_alloc(
            &reader->tok, path, reader->file.ptr, reader->file.len);
    return true;
}

static bool reader_free(struct reader *reader)
{
    mfile_close(&reader->file);
    if (!reader->ctx) return false;

    bool ok = token_ctx_ok(reader->ctx);
    token_ctx_free(reader->ctx);
    reader->ctx = nullptr;
    return ok;
}

bool reader_goto_close(struct reader *reader)
{
    size_t depth = 0;

    struct token token = {0};
    while (token_next(&reader->tok, &token)->type != token_nil) {
        if (token.type == token_open) depth++;
        else if (token.type == token_close) {
            if (!depth) return true;
            depth--;
        }
    }

    return false;
}

enum token_type reader_peek(struct reader *reader)
{
    struct token token = {0};
    return token_peek(&reader->tok, &token)->type;
}

bool reader_peek_close(struct reader *reader)
{
    return reader_peek(reader) == token_close;
}

bool reader_peek_eof(struct reader *reader)
{
    return reader_peek(reader) == token_nil;
}

void reader_open(struct reader *reader)
{
    struct token token = {0};
    token_expect(&reader->tok, &token, token_open);
}

void reader_close(struct reader *reader)
{
    struct token token = {0};
    token_expect(&reader->tok, &token, token_close);
}

size_t reader_until_close(struct reader *reader, char *dst, size_t cap)
{
    const char *src = reader->tok.it;
    bool read_close = reader_goto_close(reader);

    size_t len = reader->tok.it - src - (read_close ? 1 : 0);
    for (; len && str_is_space(*src); src++, len--);
    if (len > cap) len = cap;

    if (len) memcpy(dst, src, len);
    return len;
}

uint64_t reader_u64(struct reader *reader)
{
    return reader_word(reader);
}

int64_t reader_word(struct reader *reader)
{
    struct token token = {0};
    if (!token_expect(&reader->tok, &token, token_number)) return 0;
    return token.value.w;
}

struct symbol reader_atom_symbol(struct reader *reader)
{
    struct token token = {0};
    if (!token_expect(&reader->tok, &token, token_atom))
        return (struct symbol) {0};
    return token.value.s;
}

struct symbol reader_symbol(struct reader *reader)
{
    struct token token = {0};
    return token_expect(&reader->tok, &token, token_symbol) ?
        token.value.s : (struct symbol) {0};
}

hash_val reader_symbol_hash(struct reader *reader)
{
    struct token token = {0};
    if (!token_expect(&reader->tok, &token, token_symbol)) return 0;
    return symbol_hash(&token.value.s);
}

uint64_t reader_symbol_table(
        struct reader *reader, struct reader_table *table, size_t len)
{
    if (len && unlikely(!table[0].hash)) {
        for (size_t i = 0; i < len; ++i) {
            struct str s = make_str_cstr_n(table[i].str, symbol_cap + 1);
            assert(s.len <= symbol_cap);
            table[i].hash = str_hash(s);
        }
    }

    struct symbol sym = reader_symbol(reader);
    hash_val hash = symbol_hash(&sym);

    for (size_t i = 0; i < len; ++i)
        if (hash == table[i].hash)
            return table[i].value;

    token_errf(&reader->tok, "symbol '%s' not in table", sym.c);
    return 0;
}

void reader_expect(struct reader *reader, hash_val hash)
{
    struct symbol key = reader_symbol(reader);
    if (likely(hash == symbol_hash(&key))) return;

    token_errf(&reader->tok, "unexpected field key '%s'", key.c);
}


// -----------------------------------------------------------------------------
// writer
// -----------------------------------------------------------------------------

constexpr size_t writer_chunks = sys_page_len;

static void writer_out(struct writer *writer, char val);

static bool writer_init(struct writer *writer, const char *path)
{
    writer->path = path;
    writer->depth = 0;

    writer->fd = file_create_tmp(path, writer_chunks);
    if (writer->fd < 0) goto fail_create;

    const size_t cap = writer_chunks;
    writer->base = mmap(nullptr, cap, PROT_READ | PROT_WRITE, MAP_SHARED, writer->fd, 0);
    if (writer->base == MAP_FAILED) {
        errf_errno("unable to mmap config tmp file '%s'", path);
        goto fail_mmap;
    }

    writer->end = writer->base + cap;
    writer->it = writer->base;
    return true;

  fail_mmap:
    writer->base = nullptr;
    close(writer->fd);
    writer->fd = -1;
    file_tmp_unlink(path);
  fail_create:
    return false;
}

static bool writer_free(struct writer *writer)
{
    assert(writer->base);
    assert(writer->fd >= 0);

    writer_out(writer, '\n');

    size_t len = writer->it - writer->base;
    if (ftruncate(writer->fd, len) == -1)
        failf_errno("unable to truncate '%d' to '%zu'", writer->fd, len);

    if (msync(writer->base, len, MS_SYNC) == -1)
        failf_errno("unable to msync '%d'", writer->fd);

    if (munmap(writer->base, writer->end - writer->base) == -1)
        failf_errno("unable to unmap writer for '%s'", writer->path);

    writer->base = nullptr;
    writer->it = nullptr;
    writer->end = nullptr;

    close(writer->fd);
    writer->fd = -1;

    file_tmp_swap(writer->path);
    return true;
}

static void writer_ensure(struct writer *writer, size_t len)
{
    size_t avail = writer->end - writer->it;
    if (likely(len <= avail)) return;

    const size_t cap_old = writer->end - writer->base;
    const size_t len_old = writer->it - writer->base;
    size_t len_new = 0;
    if (ckd_add(&len_new, len_old, len))
        failf("config writer size overflow: '%zu' + '%zu'", len_old, len);
    assert(len_new > cap_old);

    size_t cap = cap_old;
    while (len_new >= cap) cap += writer_chunks;

    if (writer->fd >= 0 && ftruncate(writer->fd, cap) == -1)
        failf_errno("unable to grow config file '%lx'", cap);

    void *base = mremap(writer->base, cap_old, cap, MREMAP_MAYMOVE);
    if (base == MAP_FAILED) {
        failf_errno("unable to remap '%p' from '%zu' to '%zu'",
                writer->base, cap_old, cap);
    }

    writer->base = base;
    writer->it = writer->base + len_old;
    writer->end = writer->base + cap;
}

static void writer_write(struct writer *writer, const char *src, size_t len)
{
    writer_ensure(writer, len);
    memcpy(writer->it, src, len);
    writer->it += len;
}

static void writer_fill(struct writer *writer, char val, size_t len)
{
    writer_ensure(writer, len);
    memset(writer->it, val, len);
    writer->it += len;
}

static void writer_out(struct writer *writer, char val)
{
    writer_fill(writer, val, 1);
}

static char writer_prev(struct writer *writer)
{
    return writer->it == writer->base ? 0 : *(writer->it - 1);
}

static void writer_space(struct writer *writer)
{
    switch (writer_prev(writer)) {
    case '\0': case '\n': case ' ': case '(': { break; }
    default: { writer_out(writer, ' '); }
    }
}

void writer_line(struct writer *writer)
{
    writer_out(writer, '\n');
    writer_fill(writer, ' ', writer->depth * 2);
}

void writer_open(struct writer *writer)
{
    writer_space(writer);
    writer_out(writer, '(');
    writer->depth++;
}

void writer_open_nl(struct writer *writer)
{
    writer_line(writer);
    writer_open(writer);
}

void writer_close(struct writer *writer)
{
    assert(writer->depth > 0);
    writer_out(writer, ')');
    writer->depth--;
}

void writer_u64(struct writer *writer, uint64_t val)
{
    char str[2 + 16] = { '0', 'x' };
    size_t len = str_utox(val, str + 2, sizeof(str) - 2);
    assert(len + 2 == sizeof(str));

    writer_space(writer);
    writer_write(writer, str, sizeof(str));
}

void writer_word(struct writer *writer, int64_t val)
{
    char str[21] = {0};
    size_t len = str_utoa(val, str, sizeof(str));
    assert(len == sizeof(str));

    writer_space(writer);
    writer_write(writer, str, sizeof(str));
}

void writer_symbol(struct writer *writer, const struct symbol *val)
{
    writer_space(writer);
    writer_write(writer, val->c, val->len);
}

void writer_atom(struct writer *writer, const struct symbol *val)
{
    writer_space(writer);
    writer_out(writer, '!');
    writer_write(writer, val->c, val->len);
}


// -----------------------------------------------------------------------------
// config
// -----------------------------------------------------------------------------

struct reader *config_read(struct config *config, const char *path)
{
    *config = (struct config) {0};
    size_t path_len = strnlen(path, sizeof(config->path));
    if (path_len >= sizeof(config->path)) {
        errf("config path too long: '%s'", path);
        return nullptr;
    }

    memcpy(config->path, path, path_len + 1);
    if (!reader_init(&config->impl.read, config->path)) return nullptr;

    config->mode = config_mode_read;
    return &config->impl.read;
}

struct reader *config_read_mem(
        struct config *config, const char *name, const char *data, size_t len)
{
    *config = (struct config) { .mode = config_mode_read };

    struct reader *reader = &config->impl.read;
    reader->ctx = token_ctx_alloc(
            &reader->tok, name ? name : "<mem>", data ? data : "", data ? len : 0);
    if (!reader->ctx) {
        config->mode = config_mode_nil;
        return nullptr;
    }

    return reader;
}

struct writer *config_write(struct config *config, const char *path)
{
    *config = (struct config) { .impl.write.fd = -1 };
    size_t path_len = strnlen(path, sizeof(config->path));
    if (path_len + 5 > sizeof(config->path)) {
        errf("config path too long: '%s'", path);
        return nullptr;
    }

    memcpy(config->path, path, path_len + 1);
    if (!writer_init(&config->impl.write, config->path)) return nullptr;

    config->mode = config_mode_write;
    return &config->impl.write;
}

bool config_close(struct config *config)
{
    bool ok = true;
    switch (config->mode)
    {
    case config_mode_nil: { return true; }
    case config_mode_read: { ok = reader_free(&config->impl.read); break; }
    case config_mode_write: { ok = writer_free(&config->impl.write); break; }
    default: { assert(false); }
    }

    config->mode = config_mode_nil;
    return ok;
}
