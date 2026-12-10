/* ui_shortcut.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shortcut
// -----------------------------------------------------------------------------

static const char *ui_shortcut_key_name(uint16_t key, char buf[2])
{
    switch (key)
    {
    case ev_key_space:     { return "Space"; }
    case ev_key_escape:    { return "Esc"; }
    case ev_key_return:    { return "Enter"; }
    case ev_key_tab:       { return "Tab"; }
    case ev_key_backspace: { return "Backspace"; }
    case ev_key_insert:    { return "Ins"; }
    case ev_key_delete:    { return "Del"; }
    case ev_key_right:     { return "Right"; }
    case ev_key_left:      { return "Left"; }
    case ev_key_down:      { return "Down"; }
    case ev_key_up:        { return "Up"; }
    case ev_key_page_up:   { return "PgUp"; }
    case ev_key_page_down: { return "PgDn"; }
    case ev_key_home:      { return "Home"; }
    case ev_key_end:       { return "End"; }
    default:               { break; }
    }

    if (key >= 33 && key <= 126) {
        buf[0] = str_upper_case((char) key);
        buf[1] = '\0';
        return buf;
    }

    return nullptr;
}

bool ui_shortcut_match(struct ui_shortcut sc)
{
    if (ui_shortcut_is_nil(sc)) return false;
    return ev_key_press(sc.key, sc.mods);
}

struct ui_shortcut_str ui_shortcut_fmt(struct ui_shortcut sc)
{
    struct ui_shortcut_str out = {0};
    if (ui_shortcut_is_nil(sc)) return out;

    char key_buf[2] = {0};
    const char *key_name = ui_shortcut_key_name(sc.key, key_buf);
    if (!key_name) return out;

    int n = snprintf(out.data, sizeof(out.data), "%s%s%s%s",
            (sc.mods & ev_mods_ctrl)  ? "Ctrl+"  : "",
            (sc.mods & ev_mods_alt)   ? "Alt+"   : "",
            (sc.mods & ev_mods_shift) ? "Shift+" : "",
            key_name);
    if (n <= 0) {
        out.data[0] = '\0';
        return out;
    }

    out.len = locus_min((size_t) n, sizeof(out.data) - 1);
    return out;
}
