/* clipboard_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

struct clipboard_log_ctx
{
    size_t calls;
    void *last_ctx;
    char last_msg[64];
};

static void clipboard_test_log_cb(struct str msg, void *ctx)
{
    struct clipboard_log_ctx *st = ctx;
    st->calls++;
    st->last_ctx = ctx;
    size_t n = locus_min(msg.len, sizeof(st->last_msg) - 1);
    if (n && msg.str) memcpy(st->last_msg, msg.str, n);
    st->last_msg[n] = '\0';
}

static void t_clipboard_copy_get(void)
{
    ui_test_begin();

    expect_eq(ui_clipboard_get().len, 0);

    ui_clipboard_copy("hello world", 11);
    struct str got = ui_clipboard_get();
    expect_eq(got.len, 11);
    expect_str_eq(got.str, "hello world");

    ui_clipboard_clear();
    expect_eq(ui_clipboard_get().len, 0);

    ui_test_end();
}

static void t_clipboard_log_fn(void)
{
    ui_test_begin();

    struct clipboard_log_ctx ctx = {0};
    ui_set_log_fn(clipboard_test_log_cb, &ctx);

    ui_clipboard_copy("hello world", 11);
    expect_eq(ctx.calls, 1U);
    expect_eq(ctx.last_ctx, &ctx);
    expect_str_eq(ctx.last_msg, "11 characters copied");

    ui_clipboard_copy("", 0);
    expect_eq(ctx.calls, 2U);
    expect_str_eq(ctx.last_msg, "0 characters copied");

    // Clearing log callback explicitly stops notifications.
    ui_set_log_fn(nullptr, nullptr);
    ui_clipboard_copy("abc", 3);
    expect_eq(ctx.calls, 2U);

    // ui_clipboard_close() clears registered log callback across re-init.
    ui_set_log_fn(clipboard_test_log_cb, &ctx);
    ui_test_end();
    ui_test_begin();
    ui_clipboard_copy("xyz", 3);
    expect_eq(ctx.calls, 2U);

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case clipboard_tests[] = {
    test_case(clipboard_copy_get),
    test_case(clipboard_log_fn),
};
