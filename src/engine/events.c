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


// unlikely but if someone rolls their face across the keyboard...?
constexpr size_t ev_queue_len = 256;

static struct
{
    struct
    {
        bool update, in;
        struct ev_mouse ev;
        struct pos prev;
        enum ev_state buttons[ev_button_len];
    } mouse;

    struct
    {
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


// -----------------------------------------------------------------------------
// key
// -----------------------------------------------------------------------------

static uint16_t ev_key_translate(int key)
{
    if (key >= GLFW_KEY_SPACE && key <= GLFW_KEY_GRAVE_ACCENT) {
        uint16_t c = (uint16_t) key;
        if (c < INT8_MAX && str_is_upper_case(c))
            c = str_lower_case(c);
        return c;
    }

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

static void ev_key_fn(GLFWwindow *, int key, int, int action, int mods)
{
    uint16_t c = ev_key_translate(key);
    if (!c) return;

    struct ev_key *ev = ev_push(ev_type_key);
    if (!ev) return;

    ev->c = c;
    ev->state = ev_state_from_glfw(action);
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
    struct ev_key *ev = ev_push(ev_type_key);
    if (!ev) return;

    ev->c = c;
    if (ev->c < INT8_MAX && str_is_upper_case(ev->c))
        ev->c = str_lower_case(ev->c);
    ev->state = state;
    ev->mods = mods;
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


// -----------------------------------------------------------------------------
// button
// -----------------------------------------------------------------------------

static size_t ev_button_index(uint8_t button)
{
    assert(button < ev_button_len);
    return button;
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

    enum ev_state state = ev_state_from_glfw(action);
    events.mouse.buttons[ev_button_index(code)] = state;

    struct ev_button *ev = ev_push(ev_type_button);
    if (!ev) return;

    ev->button = code;
    ev->state = state;
    ev->mods = ev_mods_from_glfw(mods);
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

enum ev_state ev_button_state(uint8_t button)
{
    return events.mouse.buttons[ev_button_index(button)];
}

bool ev_button_down(uint8_t button)
{
    return ev_button_state(button) == ev_state_down;
}

void ev_inject_button(uint8_t button, enum ev_state state, enum ev_mods mods)
{
    events.mouse.buttons[ev_button_index(button)] = state;

    struct ev_button *ev = ev_push(ev_type_button);
    if (!ev) return;

    ev->button = button;
    ev->state = state;
    ev->mods = mods;
}


// -----------------------------------------------------------------------------
// scroll
// -----------------------------------------------------------------------------

static void ev_scroll_fn(GLFWwindow *, double xoff, double yoff)
{
    if (xoff == 0.0 && yoff == 0.0) return;

    struct ev_scroll *ev = ev_push(ev_type_scroll);
    if (!ev) return;

    ev->dx = xoff;
    ev->dy = yoff;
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
    struct ev_scroll *ev = ev_push(ev_type_scroll);
    if (!ev) return;

    ev->dx = dx;
    ev->dy = dy;
}


// -----------------------------------------------------------------------------
// mouse
// -----------------------------------------------------------------------------

static struct pos ev_mouse_convert(double x, double y)
{
    struct rect area = engine_area();
    struct dim win = engine_win_dim();
    if (win.w <= 0 || win.h <= 0) return pos_nil();

    unit ax = (unit) floor((x * (double) area.w) / (double) win.w);
    unit ay = (unit) floor((y * (double) area.h) / (double) win.h);
    return make_pos(
            locus_bound(ax, 0, area.w),
            locus_bound(ay, 0, area.h));
}

static void ev_mouse_move_fn(GLFWwindow *, double x, double y)
{
    struct ev_mouse *ev = &events.mouse.ev;
    ev->p = ev_mouse_convert(x, y);
    engine_redraw();
}

static void ev_mouse_enter_fn(GLFWwindow *, int entered)
{
    events.mouse.in = entered;
    engine_redraw();
}

const struct ev_mouse *ev_mouse(void)
{
    struct ev_mouse *ev = &events.mouse.ev;

    if (unlikely(events.mouse.update)) {
        events.mouse.update = false;
        ev->d.x = ev->p.x - events.mouse.prev.x;
        ev->d.y = ev->p.y - events.mouse.prev.y;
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
    if (!focused)
        memset(events.mouse.buttons, 0, sizeof(events.mouse.buttons));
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
// reset
// -----------------------------------------------------------------------------

void ev_inject_reset(void)
{
    memset(&events, 0, sizeof(events));
}
