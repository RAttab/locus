/* ui_clipboard.c
   Rémi Attab (remi.attab@gmail.com), 13 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

static struct
{
    struct strbuf buf;
    ui_log_fn log_fn;
    void *log_ctx;
} ui_clipboard = {0};

void ui_clipboard_init(void)
{
    strbuf_init(&ui_clipboard.buf, 1024);
}

void ui_clipboard_close(void)
{
    strbuf_free(&ui_clipboard.buf);
    ui_clipboard.log_fn = nullptr;
    ui_clipboard.log_ctx = nullptr;
}

void ui_set_log_fn(ui_log_fn fn, void *ctx)
{
    ui_clipboard.log_fn = fn;
    ui_clipboard.log_ctx = ctx;
}

struct str ui_clipboard_get(void)
{
    if (engine_has_gl()) {
        struct strbuf os = {0};
        struct str s = engine_clipboard_get(&os);
        if (s.len) {
            strbuf_set(&ui_clipboard.buf, s);
            strbuf_free(&os);
            return strbuf_str(&ui_clipboard.buf);
        }
        strbuf_free(&os);
    }

    return strbuf_str(&ui_clipboard.buf);
}

void ui_clipboard_copy(const char *src, size_t len)
{
    strbuf_set(&ui_clipboard.buf, make_str(src, len));
    if (engine_has_gl()) engine_clipboard_set(&ui_clipboard.buf);

    if (ui_clipboard.log_fn) {
        char msg[64] = {0};
        int n = snprintf(msg, sizeof(msg), "%zu characters copied", len);
        if (n > 0) {
            size_t msg_len = locus_min((size_t) n, sizeof(msg) - 1);
            ui_clipboard.log_fn(make_str(msg, msg_len), ui_clipboard.log_ctx);
        }
    }
}

void ui_clipboard_clear(void)
{
    strbuf_clear(&ui_clipboard.buf);
    if (engine_has_gl()) engine_clipboard_set(&ui_clipboard.buf);
}
