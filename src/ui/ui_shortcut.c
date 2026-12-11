/* ui_shortcut.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shortcut
// -----------------------------------------------------------------------------

static bool ui_shortcut_is_shifted_punct(uint16_t key)
{
    switch (key)
    {
    case '~': case '!': case '@': case '#': case '$': case '%': case '^':
    case '&': case '*': case '(': case ')': case '_': case '+': case '{':
    case '}': case ':': case '<': case '>': case '?': case '|': case '"':
        return true;
    default:
        return false;
    }
}

static const char *ui_shortcut_key_name(uint16_t key, char buf[4])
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

    if (key >= ev_key_f1 && key <= ev_key_f12) {
        snprintf(buf, 4, "F%u", (unsigned) (key - ev_key_f1 + 1));
        return buf;
    }

    if (key >= 33 && key <= 126) {
        buf[0] = str_upper_case((char) key);
        buf[1] = '\0';
        return buf;
    }

    return nullptr;
}

bool ui_shortcut_key_valid(uint16_t key)
{
    return key == ev_key_space ||
           (key >= 33 && key <= 126) ||
           (key >= ev_key_escape && key <= ev_key_f12);
}

struct str ui_shortcut_key_str(uint16_t key)
{
    static const struct { uint16_t key; struct str name; } specials[] = {
        { ev_key_space,     str_lit("space") },
        { ev_key_escape,    str_lit("escape") },
        { ev_key_return,    str_lit("return") },
        { ev_key_tab,       str_lit("tab") },
        { ev_key_backspace, str_lit("backspace") },
        { ev_key_insert,    str_lit("insert") },
        { ev_key_delete,    str_lit("delete") },
        { ev_key_right,     str_lit("right") },
        { ev_key_left,      str_lit("left") },
        { ev_key_down,      str_lit("down") },
        { ev_key_up,        str_lit("up") },
        { ev_key_page_up,   str_lit("page_up") },
        { ev_key_page_down, str_lit("page_down") },
        { ev_key_home,      str_lit("home") },
        { ev_key_end,       str_lit("end") },
    };

    for (size_t i = 0; i < array_len(specials); ++i) {
        if (specials[i].key == key) return specials[i].name;
    }

    if (key >= ev_key_f1 && key <= ev_key_f12) {
        static const struct str fkeys[] = {
            str_lit("f1"),  str_lit("f2"),  str_lit("f3"),  str_lit("f4"),
            str_lit("f5"),  str_lit("f6"),  str_lit("f7"),  str_lit("f8"),
            str_lit("f9"),  str_lit("f10"), str_lit("f11"), str_lit("f12"),
        };
        return fkeys[key - ev_key_f1];
    }

    if (key >= 33 && key <= 126) {
        static constexpr char ascii[] =
            "!\"#$%&'()*+,-./0123456789:;<=>?@"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
            "abcdefghijklmnopqrstuvwxyz{|}~";
        static_assert(sizeof(ascii) - 1 == 126 - 33 + 1);
        return make_str(&ascii[key - 33], 1);
    }

    return str_nil();
}

struct ui_shortcut ui_shortcut_norm(struct ui_shortcut sc)
{
    if (ui_shortcut_is_nil(sc)) return ui_shortcut_nil();

    enum ev_mods mods = sc.mods & ui_shortcut_mod_mask;
    uint16_t key = sc.key;
    if (key >= 'A' && key <= 'Z')
        key = (uint16_t) str_lower_case((char) key);

    if (mods == ev_mods_shift) {
        bool is_alnum = (key >= 'a' && key <= 'z') || (key >= '0' && key <= '9');
        if (key >= 33 && key <= 126 && !is_alnum) {
            char shifted = str_keycode_shift((unsigned char) key);
            if (shifted != (char) key)
                return make_ui_shortcut((uint16_t) (unsigned char) shifted, ev_mods_nil);
            if (ui_shortcut_is_shifted_punct(key))
                return make_ui_shortcut(key, ev_mods_nil);
        }
    }

    return make_ui_shortcut(key, mods);
}

bool ui_shortcut_eq(struct ui_shortcut lhs, struct ui_shortcut rhs)
{
    lhs = ui_shortcut_norm(lhs);
    rhs = ui_shortcut_norm(rhs);
    return lhs.key == rhs.key && lhs.mods == rhs.mods;
}

hash_val ui_shortcut_hash(struct ui_shortcut sc)
{
    sc = ui_shortcut_norm(sc);
    uint64_t packed = ((uint64_t) sc.mods << 16) | (uint64_t) sc.key;
    return hash_u64(packed);
}

bool ui_shortcut_matches_ev(
        struct ui_shortcut sc, const struct ev_key *ev, bool allow_repeat)
{
    if (!ev || ui_shortcut_is_nil(sc)) return false;
    if (ev->state != ev_state_down && !(allow_repeat && ev->state == ev_state_repeat))
        return false;
    return ui_shortcut_eq(sc, make_ui_shortcut(ev->c, ev->mods));
}

static bool ui_shortcut_match_impl(struct ui_shortcut sc, bool allow_repeat)
{
    if (ui_shortcut_is_nil(sc)) return false;
    ev_foreach_key(ev) {
        if (!ui_shortcut_matches_ev(sc, ev, allow_repeat)) continue;
        ev_consume_key(ev);
        return true;
    }
    return false;
}

bool ui_shortcut_match(struct ui_shortcut sc)
{
    return ui_shortcut_match_impl(sc, false);
}

bool ui_shortcut_match_repeat(struct ui_shortcut sc)
{
    return ui_shortcut_match_impl(sc, true);
}

struct ui_shortcut_str ui_shortcut_fmt(struct ui_shortcut sc)
{
    struct ui_shortcut_str out = {0};
    sc = ui_shortcut_norm(sc);
    if (ui_shortcut_is_nil(sc)) return out;

    char key_buf[4] = {0};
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

enum ev_mods ui_shortcut_mod_bit(struct str tok)
{
    if (str_eq_ci(tok, str_lit("ctrl")))  return ev_mods_ctrl;
    if (str_eq_ci(tok, str_lit("alt")))   return ev_mods_alt;
    if (str_eq_ci(tok, str_lit("shift"))) return ev_mods_shift;
    return ev_mods_nil;
}

static bool ui_shortcut_parse_mod(struct str tok, enum ev_mods *mods)
{
    enum ev_mods bit = ui_shortcut_mod_bit(tok);
    if (bit == ev_mods_nil || (*mods & bit)) return false;
    *mods |= bit;
    return true;
}

bool ui_shortcut_parse_key(struct str tok, uint16_t *key_out)
{
    if (tok.len == 1) {
        unsigned char c = (unsigned char) tok.str[0];
        if (c < 33 || c > 126) return false;
        *key_out = c;
        return true;
    }

    if ((tok.str[0] == 'f' || tok.str[0] == 'F') && (tok.len == 2 || tok.len == 3)) {
        if (tok.len == 2 && tok.str[1] >= '1' && tok.str[1] <= '9') {
            *key_out = (uint16_t) (ev_key_f1 + (tok.str[1] - '1'));
            return true;
        }
        if (tok.len == 3 && tok.str[1] == '1' && tok.str[2] >= '0' && tok.str[2] <= '2') {
            *key_out = (uint16_t) (ev_key_f10 + (tok.str[2] - '0'));
            return true;
        }
    }

    static const struct { struct str name; uint16_t key; } names[] = {
        { str_lit("space"),     ev_key_space },
        { str_lit("esc"),       ev_key_escape },
        { str_lit("escape"),    ev_key_escape },
        { str_lit("enter"),     ev_key_return },
        { str_lit("return"),    ev_key_return },
        { str_lit("tab"),       ev_key_tab },
        { str_lit("bksp"),      ev_key_backspace },
        { str_lit("backspace"), ev_key_backspace },
        { str_lit("ins"),       ev_key_insert },
        { str_lit("insert"),    ev_key_insert },
        { str_lit("del"),       ev_key_delete },
        { str_lit("delete"),    ev_key_delete },
        { str_lit("right"),     ev_key_right },
        { str_lit("left"),      ev_key_left },
        { str_lit("down"),      ev_key_down },
        { str_lit("up"),        ev_key_up },
        { str_lit("pgup"),      ev_key_page_up },
        { str_lit("pageup"),    ev_key_page_up },
        { str_lit("page_up"),   ev_key_page_up },
        { str_lit("pgdn"),      ev_key_page_down },
        { str_lit("pagedown"),  ev_key_page_down },
        { str_lit("page_down"), ev_key_page_down },
        { str_lit("home"),      ev_key_home },
        { str_lit("end"),       ev_key_end },
    };

    for (size_t i = 0; i < array_len(names); ++i) {
        if (str_eq_ci(tok, names[i].name)) {
            *key_out = names[i].key;
            return true;
        }
    }

    return false;
}

bool ui_shortcut_parse(struct str s, struct ui_shortcut *out)
{
    assert(out);
    *out = ui_shortcut_nil();
    if (!s.len) return false;

    enum ev_mods mods = ev_mods_nil;
    struct str rem = s;
    while (rem.len > 1) {
        size_t plus = str_find_char(rem, '+');
        if (plus >= rem.len) break;
        if (plus == 0) return false;

        if (!ui_shortcut_parse_mod(str_head(rem, plus), &mods))
            return false;

        rem = str_drop_head(rem, plus + 1);
        if (!rem.len) return false;
    }

    uint16_t key = 0;
    if (!ui_shortcut_parse_key(rem, &key)) return false;

    *out = ui_shortcut_norm(make_ui_shortcut(key, mods));
    return true;
}
