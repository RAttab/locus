/* ui_clipboard.c
   Rémi Attab (remi.attab@gmail.com), 13 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

static struct strbuf ui_clipboard = {0};

void ui_clipboard_init(void)
{
    strbuf_init(&ui_clipboard, 1024);
}

void ui_clipboard_close(void)
{
    strbuf_free(&ui_clipboard);
}

size_t ui_clipboard_len(void)
{
    return strbuf_len(&ui_clipboard);
}

const char *ui_clipboard_str(void)
{
    return strbuf_cstr(&ui_clipboard);
}

size_t ui_clipboard_paste(char *dst, size_t len)
{
    len = locus_min(len, ui_clipboard.len);
    if (len) memcpy(dst, ui_clipboard.str, len);
    return len;
}

void ui_clipboard_copy(const char *src, size_t len)
{
    strbuf_set(&ui_clipboard, make_str(src, len));
    ux_log(st_info, "%zu characters copied", len);
}

void ui_clipboard_copy_hex(uint64_t val)
{
    strbuf_setf(&ui_clipboard, "0x%lX", val);
}

void ui_clipboard_clear(void)
{
    strbuf_clear(&ui_clipboard);
}
