/* ui_shortcut.h
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// shortcut
// -----------------------------------------------------------------------------

struct ui_shortcut
{
    uint16_t key;
    enum ev_mods mods;
};

static inline struct ui_shortcut make_ui_shortcut(uint16_t key, enum ev_mods mods)
{
    return (struct ui_shortcut) { .key = key, .mods = mods };
}

static inline struct ui_shortcut ui_shortcut_nil(void)
{
    return (struct ui_shortcut) {0};
}

static inline bool ui_shortcut_is_nil(struct ui_shortcut sc)
{
    return sc.key == 0;
}

constexpr size_t ui_shortcut_str_cap = 32; // "Ctrl+Alt+Shift+Backspace\0" = 25

struct ui_shortcut_str
{
    char data[ui_shortcut_str_cap];
    size_t len;
};

struct ui_shortcut ui_shortcut_norm(struct ui_shortcut sc);
bool ui_shortcut_eq(struct ui_shortcut lhs, struct ui_shortcut rhs);
hash_val ui_shortcut_hash(struct ui_shortcut sc);

bool ui_shortcut_match(struct ui_shortcut sc);
bool ui_shortcut_match_repeat(struct ui_shortcut sc);
bool ui_shortcut_matches_ev(
        struct ui_shortcut sc, const struct ev_key *ev, bool allow_repeat);

struct ui_shortcut_str ui_shortcut_fmt(struct ui_shortcut sc);
[[nodiscard]] bool ui_shortcut_parse(struct str s, struct ui_shortcut *out);

static inline struct str ui_shortcut_str(const struct ui_shortcut_str *s)
{
    return make_str(s->data, s->len);
}
