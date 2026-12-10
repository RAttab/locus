/* clipboard_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case clipboard_tests[] = {
    test_case(clipboard_copy_get),
};
