/* clipboard_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_clipboard_copy_paste(void)
{
    ui_test_begin();

    char buf[32] = {0};
    expect_eq(ui_clipboard_len(), 0);
    expect_str_eq(ui_clipboard_str(), "");
    expect_eq(ui_clipboard_paste(buf, sizeof(buf)), 0);

    ui_clipboard_copy("hello world", 11);
    expect_eq(ui_clipboard_len(), 11);
    expect_str_eq(ui_clipboard_str(), "hello world");
    expect_str_eq(ui_clipboard_get().str, "hello world");
    expect_eq(ui_clipboard_get().len, 11);

    memset(buf, 0, sizeof(buf));
    expect_eq(ui_clipboard_paste(buf, 5), 5);
    expect_mem_eq(buf, "hello", 5);

    memset(buf, 0, sizeof(buf));
    expect_eq(ui_clipboard_paste(buf, sizeof(buf)), 11);
    expect_mem_eq(buf, "hello world", 11);

    ui_clipboard_clear();
    expect_eq(ui_clipboard_len(), 0);
    expect_str_eq(ui_clipboard_str(), "");
    expect_eq(ui_clipboard_get().len, 0);
    expect_eq(ui_clipboard_paste(buf, sizeof(buf)), 0);

    ui_test_end();
}

static void t_clipboard_hex(void)
{
    ui_test_begin();

    ui_clipboard_copy_hex(0xDEADBEEFULL);
    expect_str_eq(ui_clipboard_str(), "0xDEADBEEF");
    expect_eq(ui_clipboard_len(), 10);

    ui_clipboard_copy_hex(0);
    expect_str_eq(ui_clipboard_str(), "0x0");

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case clipboard_tests[] = {
    test_case(clipboard_copy_paste),
    test_case(clipboard_hex),
};
