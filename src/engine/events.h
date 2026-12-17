/* events.h
   Remi Attab (remi.attab@gmail.com), 05 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// mods & state
// -----------------------------------------------------------------------------

constexpr size_t ev_queue_len = 256;

enum ev_state : uint8_t
{
    ev_state_nil = 0,
    ev_state_up,
    ev_state_down,
    ev_state_repeat,
};

enum ev_mods : uint8_t
{
    ev_mods_nil = 0,
    ev_mods_alt = 1U << 0,
    ev_mods_ctrl = 1U << 1,
    ev_mods_shift = 1U << 2,
    ev_mods_caps_lock = 1U << 3,
};

static inline bool ev_mods_allows(enum ev_mods mods, enum ev_mods mask)
{
    return !(mods & ~mask);
}

static inline bool ev_mods_has(enum ev_mods mods, enum ev_mods mask)
{
    return (mods & mask) == mask;
}

static inline bool ev_mods_eq(enum ev_mods mods, enum ev_mods want)
{
    return (mods & ~ev_mods_caps_lock) == (want & ~ev_mods_caps_lock);
}

enum ev_mods ev_mods(void);
void ev_inject_mods(enum ev_mods);


// -----------------------------------------------------------------------------
// key
// -----------------------------------------------------------------------------

enum ev_key_code : uint16_t
{
    ev_key_nil = 0,
    ev_key_space = ' ',
    // Printable ASCII 33..126 map directly; special keys >= 256:
    ev_key_escape = 256,
    ev_key_return,
    ev_key_tab,
    ev_key_backspace,
    ev_key_insert,
    ev_key_delete,
    ev_key_right,
    ev_key_left,
    ev_key_down,
    ev_key_up,
    ev_key_page_up,
    ev_key_page_down,
    ev_key_home,
    ev_key_end,
    ev_key_f1,
    ev_key_f2,
    ev_key_f3,
    ev_key_f4,
    ev_key_f5,
    ev_key_f6,
    ev_key_f7,
    ev_key_f8,
    ev_key_f9,
    ev_key_f10,
    ev_key_f11,
    ev_key_f12,
};

struct ev_key { enum ev_state state; enum ev_mods mods; uint16_t c; };
const struct ev_key *ev_next_key(const struct ev_key *);
void ev_consume_key(const struct ev_key *);
void ev_inject_key(uint16_t c, enum ev_state, enum ev_mods);

bool ev_key_press(uint16_t key, enum ev_mods mods);
bool ev_key_repeat(uint16_t key, enum ev_mods mods);
bool ev_space_down(void);
void ev_consume_all_keys(void);

#define ev_foreach_key(ev) \
    for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev))


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

struct ev_text { uint32_t codepoint; };
const struct ev_text *ev_next_text(const struct ev_text *);
void ev_consume_text(const struct ev_text *);
void ev_inject_text(uint32_t codepoint);
void ev_consume_all_text(void);

#define ev_foreach_text(ev) \
    for (auto ev = ev_next_text(nullptr); ev; ev = ev_next_text(ev))


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

enum ev_button_code : uint8_t
{
    ev_button_left = 0,
    ev_button_right,
    ev_button_middle,
    ev_button_len,
};

struct ev_button
{
    enum ev_state state;
    enum ev_mods mods;
    enum ev_button_code button;
    uint8_t clicks;
};
const struct ev_button *ev_next_button(const struct ev_button *);
void ev_consume_button(const struct ev_button *);
enum ev_state ev_button_state(enum ev_button_code button);
bool ev_button_down(enum ev_button_code button);
void ev_inject_button(enum ev_button_code button, enum ev_state, enum ev_mods);
void ev_inject_button_clicks(
        enum ev_button_code button, enum ev_state, enum ev_mods, uint8_t clicks);

bool ev_button_press(struct rect r, enum ev_button_code btn, uint8_t *clicks_out);
bool ev_button_release(enum ev_button_code btn);
bool ev_click(struct rect r, enum ev_button_code btn);
bool ev_dblclick(struct rect r, enum ev_button_code btn);
void ev_consume_all_buttons(void);

#define ev_foreach_button(ev) \
    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev))


// -----------------------------------------------------------------------------
// scroll
// -----------------------------------------------------------------------------

struct ev_scroll { double dx, dy; enum ev_mods mods; };
const struct ev_scroll *ev_next_scroll(const struct ev_scroll *);
void ev_consume_scroll(const struct ev_scroll *);
void ev_inject_scroll(double dx, double dy);

void ev_consume_all_scroll(void);

#define ev_foreach_scroll(ev) \
    for (auto ev = ev_next_scroll(nullptr); ev; ev = ev_next_scroll(ev))


// -----------------------------------------------------------------------------
// mouse
// -----------------------------------------------------------------------------

struct ev_mouse { struct pos p, d; };
const struct ev_mouse *ev_mouse(void);
struct pos ev_mouse_pos(void);
bool ev_mouse_in(struct rect);
void ev_inject_mouse(struct pos, bool in);


// -----------------------------------------------------------------------------
// reset & activity
// -----------------------------------------------------------------------------

bool ev_had_activity(void);
void ev_inject_clear(void);
void ev_inject_reset(void);

