/* events.c
   Remi Attab (remi.attab@gmail.com), 28 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

enum event_type : uint8_t
{
    ev_type_nil = 0,
    ev_type_key,
    ev_type_text,
    ev_type_button,
    ev_type_scroll,
    ev_type_len,
};

enum event_state : uint8_t
{
    event_state_nil = 0,
    event_state_queued,
    event_state_armed,
};


struct event
{
    union
    {
        struct ev_key key;
        struct ev_text text;
        struct ev_button button;
        struct ev_scroll scroll;
    } data;

    enum event_type type;
};

// Required for the generic functions void pointer shenanigans to work properly.
static_assert(offsetof(struct event, data) == 0);


constexpr sys_ts ev_dblclick_window = 400 * sys_msec;
constexpr unit ev_dblclick_dist = 4;

static struct
{
    struct
    {
        bool update, in;
        struct ev_mouse ev;
        struct pos prev;
        enum ev_state buttons[ev_button_len];
        enum ev_mods mods;
    } mouse;

    struct
    {
        bool active;
        enum ev_button_code button;
        uint8_t count;
        sys_ts ts;
        struct pos pos;
        uint8_t down_clicks[ev_button_len];
    } click;

    struct
    {
        bool space;
    } keys;

    struct
    {
        bool had_activity;
        size_t len, count[ev_type_len];
        struct event queue[ev_queue_len];
    } io;

    struct
    {
        /* struct { enum event_state state; struct ev_load ev; } load; */
    } locus;
} events = {0};


// -----------------------------------------------------------------------------
// queue
// -----------------------------------------------------------------------------

static const void *ev_next(const void *raw, enum event_type type)
{
    if (!events.io.count[type]) return nullptr;

    const struct event *it = raw;
    it = it ? it + 1 : events.io.queue;
    assert(it >= events.io.queue && it <= events.io.queue + events.io.len);

    for (; it < (events.io.queue + events.io.len); ++it)
        if (it->type == type) return it;

    return nullptr;
}

static void ev_consume(const void *raw, enum event_type type)
{
    // casting away the const feels icky but oh well.
    struct event *it = (void *) raw;

    assert(it->type == type);
    it->type = ev_type_nil;
    events.io.count[type]--;
}

static void *ev_push(enum event_type type)
{
    events.io.had_activity = true;
    if (events.io.len >= ev_queue_len) {
        errf("event queue overflow (%zu)", ev_queue_len);
        return nullptr;
    }

    struct event *ev = events.io.queue + events.io.len;
    memset(ev, 0, sizeof(*ev));
    ev->type = type;

    events.io.count[type]++;
    events.io.len++;
    return ev;
}


// -----------------------------------------------------------------------------
// mods & state
// -----------------------------------------------------------------------------

static enum ev_state ev_state_from_glfw(int action)
{
    switch (action)
    {
    case GLFW_RELEASE: { return ev_state_up; }
    case GLFW_PRESS:   { return ev_state_down; }
    case GLFW_REPEAT:  { return ev_state_repeat; }
    default:           { assert(false); }
    }
}

static enum ev_mods ev_mods_from_glfw(int mods)
{
    enum ev_mods out = ev_mods_nil;
    if (mods & GLFW_MOD_ALT) out |= ev_mods_alt;
    if (mods & GLFW_MOD_CONTROL) out |= ev_mods_ctrl;
    if (mods & GLFW_MOD_SHIFT) out |= ev_mods_shift;
    if (mods & GLFW_MOD_CAPS_LOCK) out |= ev_mods_caps_lock;
    return out;
}


static enum ev_mods ev_mods_poll_glfw(GLFWwindow *win)
{
    if (!win) return ev_mods_nil;
    enum ev_mods out = ev_mods_nil;
    if (glfwGetKey(win, GLFW_KEY_LEFT_ALT) == GLFW_PRESS ||
        glfwGetKey(win, GLFW_KEY_RIGHT_ALT) == GLFW_PRESS)
    {
        out |= ev_mods_alt;
    }
    if (glfwGetKey(win, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS ||
        glfwGetKey(win, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS)
    {
        out |= ev_mods_ctrl;
    }
    if (glfwGetKey(win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(win, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS)
    {
        out |= ev_mods_shift;
    }
    return out;
}

enum ev_mods ev_mods(void)
{
    return events.mouse.mods;
}

void ev_inject_mods(enum ev_mods mods)
{
    events.mouse.mods = mods & ~ev_mods_caps_lock;
}


// -----------------------------------------------------------------------------
// key
// -----------------------------------------------------------------------------

static inline uint16_t ev_key_norm(uint16_t key)
{
    return key < INT8_MAX ? (uint16_t) str_lower_case((char) key) : key;
}

static uint16_t ev_key_translate(int key)
{
    static_assert(GLFW_KEY_F12 - GLFW_KEY_F1 == ev_key_f12 - ev_key_f1);

    if (key >= GLFW_KEY_SPACE && key <= GLFW_KEY_GRAVE_ACCENT)
        return ev_key_norm((uint16_t) key);
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F12)
        return (uint16_t) (ev_key_f1 + (key - GLFW_KEY_F1));

    switch (key)
    {
    case GLFW_KEY_ESCAPE:    { return ev_key_escape; }
    case GLFW_KEY_ENTER:     { return ev_key_return; }
    case GLFW_KEY_TAB:       { return ev_key_tab; }
    case GLFW_KEY_BACKSPACE: { return ev_key_backspace; }
    case GLFW_KEY_INSERT:    { return ev_key_insert; }
    case GLFW_KEY_DELETE:    { return ev_key_delete; }
    case GLFW_KEY_RIGHT:     { return ev_key_right; }
    case GLFW_KEY_LEFT:      { return ev_key_left; }
    case GLFW_KEY_DOWN:      { return ev_key_down; }
    case GLFW_KEY_UP:        { return ev_key_up; }
    case GLFW_KEY_PAGE_UP:   { return ev_key_page_up; }
    case GLFW_KEY_PAGE_DOWN: { return ev_key_page_down; }
    case GLFW_KEY_HOME:      { return ev_key_home; }
    case GLFW_KEY_END:       { return ev_key_end; }
    default:                 { return ev_key_nil; }
    }
}

static void ev_key_fn(GLFWwindow *win, int key, int, int action, int mods)
{
    enum ev_mods prev_mods = events.mouse.mods;
    events.mouse.mods = ev_mods_poll_glfw(win);
    if (events.mouse.mods != prev_mods)
        engine_redraw();

    uint16_t c = ev_key_translate(key);
    if (!c) return;

    enum ev_state state = ev_state_from_glfw(action);
    if (c == ev_key_space) {
        if (state == ev_state_down) events.keys.space = true;
        else if (state == ev_state_up) events.keys.space = false;
    }

    struct ev_key *ev = ev_push(ev_type_key);
    if (!ev) return;

    ev->c = c;
    ev->state = state;
    ev->mods = ev_mods_from_glfw(mods);
    engine_redraw();
}

const struct ev_key *ev_next_key(const struct ev_key *ev)
{
    return ev_next(ev, ev_type_key);
}

void ev_consume_key(const struct ev_key *ev)
{
    ev_consume(ev, ev_type_key);
}

void ev_inject_key(uint16_t c, enum ev_state state, enum ev_mods mods)
{
    uint16_t norm = ev_key_norm(c);
    events.mouse.mods = mods & ~ev_mods_caps_lock;
    if (norm == ev_key_space) {
        if (state == ev_state_down) events.keys.space = true;
        else if (state == ev_state_up) events.keys.space = false;
    }

    struct ev_key *ev = ev_push(ev_type_key);
    if (!ev) return;

    ev->c = norm;
    ev->state = state;
    ev->mods = mods;
}

static bool ev_key_match(uint16_t key, enum ev_mods mods, bool allow_repeat)
{
    key = ev_key_norm(key);

    ev_foreach_key(ev) {
        if (ev->c != key || !ev_mods_eq(ev->mods, mods)) continue;
        if (ev->state != ev_state_down && (!allow_repeat || ev->state != ev_state_repeat))
            continue;
        ev_consume_key(ev);
        return true;
    }
    return false;
}

bool ev_key_press(uint16_t key, enum ev_mods mods)
{
    return ev_key_match(key, mods, false);
}

bool ev_key_repeat(uint16_t key, enum ev_mods mods)
{
    return ev_key_match(key, mods, true);
}

bool ev_space_down(void)
{
    return events.keys.space;
}

void ev_consume_all_keys(void)
{
    ev_foreach_key(ev) ev_consume_key(ev);
}


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

static void ev_char_fn(GLFWwindow *, unsigned int codepoint)
{
    if (!codepoint) return;

    struct ev_text *ev = ev_push(ev_type_text);
    if (!ev) return;

    ev->codepoint = codepoint;
    engine_redraw();
}

const struct ev_text *ev_next_text(const struct ev_text *ev)
{
    return ev_next(ev, ev_type_text);
}

void ev_consume_text(const struct ev_text *ev)
{
    ev_consume(ev, ev_type_text);
}

void ev_inject_text(uint32_t codepoint)
{
    if (!codepoint) return;

    struct ev_text *ev = ev_push(ev_type_text);
    if (!ev) return;

    ev->codepoint = codepoint;
}

void ev_consume_all_text(void)
{
    ev_foreach_text(ev) ev_consume_text(ev);
}


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

static size_t ev_button_index(enum ev_button_code button)
{
    assert(button < ev_button_len);
    return button;
}

static bool ev_click_within_dist(struct pos a, struct pos b)
{
    int64_t dx = 0, dy = 0;
    if (ckd_sub(&dx, a.x, b.x) || ckd_sub(&dy, a.y, b.y)) return false;
    if (dx < -ev_dblclick_dist || dx > ev_dblclick_dist) return false;
    if (dy < -ev_dblclick_dist || dy > ev_dblclick_dist) return false;
    return dx * dx + dy * dy <= ev_dblclick_dist * ev_dblclick_dist;
}

static uint8_t ev_button_resolve_clicks(
        enum ev_button_code button, enum ev_state state, uint8_t clicks)
{
    size_t idx = ev_button_index(button);
    assert(state == ev_state_down || state == ev_state_up);
    if (state == ev_state_up) {
        uint8_t down = locus_xchg(&events.click.down_clicks[idx], 0);
        return clicks ? clicks : (down ? down : 1);
    }

    sys_ts now = sys_now();
    uint8_t next = clicks;
    if (!next) {
        bool same = events.click.active
            && events.click.button == button
            && now >= events.click.ts
            && (now - events.click.ts) <= ev_dblclick_window
            && ev_click_within_dist(events.mouse.ev.p, events.click.pos);
        next = same ? u8_saturate_add(events.click.count, 1) : 1;
    }

    events.click.active = true;
    events.click.button = button;
    events.click.count = next;
    events.click.ts = now;
    events.click.pos = events.mouse.ev.p;
    events.click.down_clicks[idx] = next;
    return next;
}

static void ev_button_push(
        enum ev_button_code button, enum ev_state state, enum ev_mods mods, uint8_t clicks)
{
    events.mouse.mods = mods & ~ev_mods_caps_lock;
    events.mouse.buttons[ev_button_index(button)] = state;
    uint8_t resolved = ev_button_resolve_clicks(button, state, clicks);

    struct ev_button *ev = ev_push(ev_type_button);
    if (!ev) return;

    ev->button = button;
    ev->state = state;
    ev->mods = mods;
    ev->clicks = resolved;
}

static void ev_button_fn(GLFWwindow *, int button, int action, int mods)
{
    enum ev_button_code code = ev_button_len;
    switch (button)
    {
    case GLFW_MOUSE_BUTTON_LEFT:   { code = ev_button_left; break; }
    case GLFW_MOUSE_BUTTON_RIGHT:  { code = ev_button_right; break; }
    case GLFW_MOUSE_BUTTON_MIDDLE: { code = ev_button_middle; break; }
    default:                       { return; }
    }

    ev_button_push(code, ev_state_from_glfw(action), ev_mods_from_glfw(mods), 0);
    engine_redraw();
}

const struct ev_button *ev_next_button(const struct ev_button *ev)
{
    return ev_next(ev, ev_type_button);
}

void ev_consume_button(const struct ev_button *ev)
{
    ev_consume(ev, ev_type_button);
}

enum ev_state ev_button_state(enum ev_button_code button)
{
    return events.mouse.buttons[ev_button_index(button)];
}

bool ev_button_down(enum ev_button_code button)
{
    return ev_button_state(button) == ev_state_down;
}

void ev_inject_button(enum ev_button_code button, enum ev_state state, enum ev_mods mods)
{
    ev_button_push(button, state, mods, 0);
}

void ev_inject_button_clicks(
        enum ev_button_code button, enum ev_state state, enum ev_mods mods, uint8_t clicks)
{
    ev_button_push(button, state, mods, clicks);
}

static bool ev_button_match(
        bool check_rect,
        struct rect r,
        enum ev_button_code btn,
        enum ev_state state,
        uint8_t min_clicks,
        uint8_t *clicks_out)
{
    if (check_rect && (r.w <= 0 || r.h <= 0 || !ev_mouse_in(r)))
        return false;

    ev_foreach_button(ev) {
        if (ev->button != btn || ev->state != state || ev->clicks < min_clicks)
            continue;
        if (clicks_out) *clicks_out = ev->clicks;
        ev_consume_button(ev);
        return true;
    }
    return false;
}

bool ev_button_press(struct rect r, enum ev_button_code btn, uint8_t *clicks_out)
{
    return ev_button_match(true, r, btn, ev_state_down, 1, clicks_out);
}

bool ev_button_release(enum ev_button_code btn)
{
    return ev_button_match(false, rect_nil(), btn, ev_state_up, 1, nullptr);
}

bool ev_click(struct rect r, enum ev_button_code btn)
{
    return ev_button_match(true, r, btn, ev_state_up, 1, nullptr);
}

bool ev_dblclick(struct rect r, enum ev_button_code btn)
{
    return ev_button_match(true, r, btn, ev_state_down, 2, nullptr);
}

void ev_consume_all_buttons(void)
{
    ev_foreach_button(ev) ev_consume_button(ev);
}


// -----------------------------------------------------------------------------
// scroll
// -----------------------------------------------------------------------------

static void ev_scroll_fn(GLFWwindow *win, double xoff, double yoff)
{
    if (!f64_all_finite(xoff, yoff)) return;
    if (xoff == 0.0 && yoff == 0.0) return;

    events.mouse.mods = ev_mods_poll_glfw(win);
    struct ev_scroll *ev = ev_push(ev_type_scroll);
    if (!ev) return;

    ev->dx = xoff;
    ev->dy = yoff;
    ev->mods = events.mouse.mods;
    engine_redraw();
}

const struct ev_scroll *ev_next_scroll(const struct ev_scroll *ev)
{
    return ev_next(ev, ev_type_scroll);
}

void ev_consume_scroll(const struct ev_scroll *ev)
{
    ev_consume(ev, ev_type_scroll);
}

void ev_inject_scroll(double dx, double dy)
{
    if (!f64_all_finite(dx, dy)) return;
    struct ev_scroll *ev = ev_push(ev_type_scroll);
    if (!ev) return;

    ev->dx = dx;
    ev->dy = dy;
    ev->mods = events.mouse.mods;
}

void ev_consume_all_scroll(void)
{
    ev_foreach_scroll(ev) ev_consume_scroll(ev);
}


// -----------------------------------------------------------------------------
// mouse
// -----------------------------------------------------------------------------

static struct pos ev_mouse_convert(double x, double y)
{
    struct rect area = engine_area();
    struct dim win = engine_win_dim();
    if (win.w <= 0 || win.h <= 0 || !f64_all_finite(x, y)) return pos_nil();

    double ax = locus_bound(floor((x * (double) area.w) / (double) win.w), 0.0, (double) area.w);
    double ay = locus_bound(floor((y * (double) area.h) / (double) win.h), 0.0, (double) area.h);
    return make_pos((unit) ax, (unit) ay);
}

static void ev_mouse_move_fn(GLFWwindow *, double x, double y)
{
    struct ev_mouse *ev = &events.mouse.ev;
    struct pos next = ev_mouse_convert(x, y);
    if (pos_eq(next, ev->p)) return;
    ev->p = next;
    engine_redraw();
}

static void ev_mouse_enter_fn(GLFWwindow *, int entered)
{
    bool next = (entered != 0);
    if (events.mouse.in == next) return;
    events.mouse.in = next;
    engine_redraw();
}

const struct ev_mouse *ev_mouse(void)
{
    struct ev_mouse *ev = &events.mouse.ev;

    if (unlikely(events.mouse.update)) {
        events.mouse.update = false;
        ev->d.x = unit_saturate_sub(ev->p.x, events.mouse.prev.x);
        ev->d.y = unit_saturate_sub(ev->p.y, events.mouse.prev.y);
        events.mouse.prev = ev->p;
    }

    if (!events.mouse.in) return nullptr;
    if (!ev->d.x && !ev->d.y) return nullptr;
    return ev;
}

struct pos ev_mouse_pos(void)
{
    return events.mouse.ev.p;
}

bool ev_mouse_in(struct rect rect)
{
    return rect_contains(rect, events.mouse.ev.p);
}

static void ev_mouse_init(void)
{
    double x = 0.0, y = 0.0;
    GLFWwindow *win = engine_window();
    glfwGetCursorPos(win, &x, &y);
    events.mouse.in = glfwGetWindowAttrib(win, GLFW_HOVERED) != 0;
    events.mouse.ev.p = events.mouse.prev = ev_mouse_convert(x, y);
}

void ev_inject_mouse(struct pos pos, bool in)
{
    events.mouse.prev = events.mouse.ev.p;
    events.mouse.ev.p = pos;
    events.mouse.in = in;
    events.mouse.update = true;
}


// -----------------------------------------------------------------------------
// setup
// -----------------------------------------------------------------------------

static void events_init(void)
{
    events = (typeof(events)) {0};

    GLFWwindow *win = engine_window();
    if (!win) return;

    glfwSetKeyCallback(win, &ev_key_fn);
    glfwSetCharCallback(win, &ev_char_fn);
    glfwSetMouseButtonCallback(win, &ev_button_fn);
    glfwSetScrollCallback(win, &ev_scroll_fn);
    glfwSetCursorPosCallback(win, &ev_mouse_move_fn);
    glfwSetCursorEnterCallback(win, &ev_mouse_enter_fn);

    ev_mouse_init();
}

static void events_focus(bool focused)
{
    if (!focused) {
        memset(events.mouse.buttons, 0, sizeof(events.mouse.buttons));
        events.mouse.mods = ev_mods_nil;
        events.keys.space = false;
        events.click = (typeof(events.click)) {0};
    }
}

static void events_close(void)
{
    events = (typeof(events)) {0};
}

static void events_clear(void)
{
    events.mouse.update = true;
    memset(&events.io, 0, sizeof(events.io));
}

static bool events_any(void)
{
    return events.io.len > 0;
}


// -----------------------------------------------------------------------------
// reset & activity
// -----------------------------------------------------------------------------

bool ev_had_activity(void)
{
    return events.io.had_activity;
}

void ev_inject_clear(void)
{
    events_clear();
}

void ev_inject_reset(void)
{
    memset(&events, 0, sizeof(events));
}
