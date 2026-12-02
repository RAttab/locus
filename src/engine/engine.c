/* engine.c
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------


static struct
{
    bool init;
    bool focused;

    struct
    {
        atomic_bool redraw;
        atomic_bool ready;
        sys_ts next;
    } wake;

    struct
    {
        struct rect area;
        struct dim win;
        struct dim viewport;
        struct engine_scale scale;
    } view;

    GLFWwindow *window;
    struct
    {
        enum engine_cursor active;
        enum engine_cursor next;
        GLFWcursor *handles[engine_cursor_len];
    } cursor;
} engine = {0};


// -----------------------------------------------------------------------------
// gl & glfw
// -----------------------------------------------------------------------------

#define glfw_fail(p)                                            \
    do {                                                        \
        const char *msg = nullptr;                              \
        int code = glfwGetError(&msg);                          \
        if (!msg) msg = "nil";                                  \
        fprintf(stderr, "%s:%u: <err> %s: %s (%d)\n",           \
                __FILE__, __LINE__, #p, msg, code);             \
        abort();                                                \
    } while (false)


[[noreturn]] static void glfw_error(int code, const char *msg)
{
    failf("[glfw] %s (%d)", msg, code);
}

static GLAPIENTRY void gl_error(
        GLenum source,
        GLenum type,
        GLuint id,
        GLenum severity,
        GLsizei len,
        const GLchar *msg,
        const void *)
{
    const char *source_str = nullptr;
    switch (source)
    {
    case GL_DEBUG_SOURCE_API: { source_str = "api"; break; }
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM: { source_str = "window"; break; }
    case GL_DEBUG_SOURCE_SHADER_COMPILER: { source_str = "shader"; break; }
    case GL_DEBUG_SOURCE_THIRD_PARTY: { source_str = "3rd-party"; break; }
    case GL_DEBUG_SOURCE_APPLICATION: { source_str = "app"; break; }
    case GL_DEBUG_SOURCE_OTHER: { source_str = "other"; break; }
    default: { source_str = "nil"; break; }
    }

    const char *type_str = nullptr;
    switch (type)
    {
    case GL_DEBUG_TYPE_ERROR: { type_str = "error"; break; }
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: { type_str = "deprecated"; break; }
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: { type_str = "undefined"; break; }
    case GL_DEBUG_TYPE_PORTABILITY: { type_str = "port"; break; }
    case GL_DEBUG_TYPE_PERFORMANCE: { type_str = "perf"; break; }
    case GL_DEBUG_TYPE_MARKER: { type_str = "marker"; break; }
    case GL_DEBUG_TYPE_PUSH_GROUP: { type_str = "push"; break; }
    case GL_DEBUG_TYPE_POP_GROUP: { type_str = "pop"; break; }
    case GL_DEBUG_TYPE_OTHER: { type_str = "other"; break; }
    default: { type_str = "nil"; break; }
    }

    enum gl_log_out : uint8_t { dbg, err, fail } out = dbg;
    const char *severity_str = nullptr;
    switch (severity)
    {
    case GL_DEBUG_SEVERITY_HIGH:         { severity_str = "high"; out = fail; break; }
    case GL_DEBUG_SEVERITY_MEDIUM:       { severity_str = "med"; out = err; break; }
    case GL_DEBUG_SEVERITY_LOW:          { severity_str = "low"; out = err; break; }
    case GL_DEBUG_SEVERITY_NOTIFICATION: { severity_str = "info"; out = dbg; break; }
    default: { severity_str = "nil"; break; }
    }

    int msg_len = 0;
    if (!msg) { msg = "nil"; msg_len = 3; }
    else if (len > 0) msg_len = len - (msg[len - 1] == '\0' || msg[len - 1] == '\n');
    else msg_len = (int) strnlen(msg, 4096);

    switch (out)
    {
    case dbg:  { dbgf( "[gl:%s:%s:%s] %.*s (%x)", source_str, type_str, severity_str, msg_len, msg, id); break; }
    case err:  { errf( "[gl:%s:%s:%s] %.*s (%x)", source_str, type_str, severity_str, msg_len, msg, id); break; }
    case fail: { failf("[gl:%s:%s:%s] %.*s (%x)", source_str, type_str, severity_str, msg_len, msg, id); break; }
    default: { assert(false); }
    }
}


static void engine_apply_metrics(
        struct dim win_dim, struct dim viewport, struct engine_scale scale)
{
    if (scale.x <= 0.0f) scale.x = 1.0f;
    if (scale.y <= 0.0f) scale.y = 1.0f;

    engine.view.win = win_dim;
    engine.view.viewport = viewport;
    engine.view.scale = scale;

    if (viewport.w <= 0 || viewport.h <= 0 || win_dim.w <= 0 || win_dim.h <= 0)
        return;

    if (engine.window)
        glViewport(0, 0, (GLsizei) viewport.w, (GLsizei) viewport.h);

    unit area_w = win_dim.w;
    unit area_h = win_dim.h;
    if (win_dim.w == viewport.w && scale.x > 0.0f && scale.y > 0.0f) {
        area_w = (unit) lround((double) viewport.w / (double) scale.x);
        area_h = (unit) lround((double) viewport.h / (double) scale.y);
    }

    engine.view.area = make_rect(
            0, 0,
            locus_max(area_w, (unit) 1),
            locus_max(area_h, (unit) 1));
}

static void engine_update_metrics(void)
{
    int win_w = 0, win_h = 0;
    glfwGetWindowSize(engine.window, &win_w, &win_h);

    int fb_w = 0, fb_h = 0;
    glfwGetFramebufferSize(engine.window, &fb_w, &fb_h);

    float scale_x = 1.0f, scale_y = 1.0f;
    glfwGetWindowContentScale(engine.window, &scale_x, &scale_y);

    engine_apply_metrics(
            make_dim(win_w, win_h),
            make_dim(fb_w, fb_h),
            (struct engine_scale) { .x = scale_x, .y = scale_y });
}

static void engine_fb_size_fn(GLFWwindow *, int, int)
{
    engine_update_metrics();
    engine_redraw();
}

static void engine_win_size_fn(GLFWwindow *, int, int)
{
    engine_update_metrics();
    engine_redraw();
}

static void engine_scale_fn(GLFWwindow *, float, float)
{
    engine_update_metrics();
    engine_redraw();
}

static void engine_refresh_fn(GLFWwindow *)
{
    engine_redraw();
}

static void engine_focus_fn(GLFWwindow *, int focused)
{
    engine.focused = focused != 0;
    engine_redraw();
    events_focus(engine.focused);
}


// -----------------------------------------------------------------------------
// engine
// -----------------------------------------------------------------------------

void engine_init(void)
{
    if (!glfwInit()) glfw_fail("glfwInit");
    glfwSetErrorCallback(&glfw_error);

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
#ifdef GLFW_SCALE_FRAMEBUFFER
    glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES, 4);

    int init_w = 1280;
    int init_h = 800;
    GLFWmonitor *monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        int wx = 0, wy = 0, ww = 0, wh = 0;
        glfwGetMonitorWorkarea(monitor, &wx, &wy, &ww, &wh);
        if (ww > 0 && wh > 0) {
            init_w = locus_min(init_w, ww);
            init_h = locus_min(init_h, wh);
        }
    }

    engine.window = glfwCreateWindow(init_w, init_h, "Locus", nullptr, nullptr);
    if (!engine.window) glfw_fail("glfwCreateWindow");
    atomic_store_explicit(&engine.wake.ready, true, memory_order_release);

    glfwMakeContextCurrent(engine.window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) fail("gladLoadGL");

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(&gl_error, nullptr);

    engine.view.area = make_rect(0, 0, locus_max(init_w, 1), locus_max(init_h, 1));
    engine_update_metrics();
    engine.focused = glfwGetWindowAttrib(engine.window, GLFW_FOCUSED) != 0;

    glfwSetFramebufferSizeCallback(engine.window, &engine_fb_size_fn);
    glfwSetWindowSizeCallback(engine.window, &engine_win_size_fn);
    glfwSetWindowContentScaleCallback(engine.window, &engine_scale_fn);
    glfwSetWindowRefreshCallback(engine.window, &engine_refresh_fn);
    glfwSetWindowFocusCallback(engine.window, &engine_focus_fn);

    events_init();
    shaders_init();
    textures_init();
    fonts_init();
    render_init();
    ux_init();

    engine.init = true;
}

void engine_close(void)
{
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);

    ux_close();
    render_close();
    fonts_close();
    textures_close();
    shaders_close();
    events_close();

    for (enum engine_cursor c = 1; c < engine_cursor_len; ++c) {
        if (engine.cursor.handles[c]) {
            glfwDestroyCursor(engine.cursor.handles[c]);
            engine.cursor.handles[c] = nullptr;
        }
    }
    engine.cursor.active = engine_cursor_nil;
    engine.cursor.next = engine_cursor_nil;

    glfwDestroyWindow(engine.window);
    engine.window = nullptr;
    glfwTerminate();
    engine.init = false;
}

bool engine_initialized(void)
{
    return engine.init;
}

bool engine_has_gl(void)
{
    return engine.window != nullptr;
}

void engine_populate(void)
{
    char path[PATH_MAX] = {0};
    snprintf(path, sizeof(path), "%s/.locus", path_home());

    int ret = mkdir(path, 0740);
    if (ret && errno != EEXIST)
        failf_errno("unable to create data dir '%s'", path);
}

struct rect engine_area(void)
{
    return engine.view.area;
}

struct dim engine_viewport(void)
{
    return engine.view.viewport;
}

struct engine_scale engine_scale(void)
{
    return engine.view.scale;
}

void engine_set_title(const char *title)
{
    assert(title);
    if (engine.window) glfwSetWindowTitle(engine.window, title);
}

static GLFWwindow *engine_window(void)
{
    return engine.window;
}

static struct dim engine_win_dim(void)
{
    return engine.view.win;
}


// -----------------------------------------------------------------------------
// cursor
// -----------------------------------------------------------------------------

void engine_set_cursor(enum engine_cursor cursor)
{
    assert(cursor < engine_cursor_len);
    engine.cursor.next = cursor;
}

static void engine_cursor_apply(void)
{
    if (!engine.window) return;

    enum engine_cursor cursor = engine.cursor.next;
    if (cursor == engine.cursor.active) return;

    if (cursor == engine_cursor_nil) {
        glfwSetCursor(engine.window, nullptr);
        engine.cursor.active = cursor;
        return;
    }

    if (!engine.cursor.handles[cursor]) {
        int shape = GLFW_ARROW_CURSOR;
        switch (cursor)
        {
        case engine_cursor_arrow:     { shape = GLFW_ARROW_CURSOR; break; }
        case engine_cursor_ibeam:     { shape = GLFW_IBEAM_CURSOR; break; }
        case engine_cursor_hand:      { shape = GLFW_HAND_CURSOR; break; }
        case engine_cursor_crosshair: { shape = GLFW_CROSSHAIR_CURSOR; break; }
        case engine_cursor_hresize:   { shape = GLFW_HRESIZE_CURSOR; break; }
        case engine_cursor_vresize:   { shape = GLFW_VRESIZE_CURSOR; break; }
        default:                      { assert(false); }
        }
        engine.cursor.handles[cursor] = glfwCreateStandardCursor(shape);
    }

    glfwSetCursor(engine.window, engine.cursor.handles[cursor]);
    engine.cursor.active = cursor;
}


// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

void engine_clipboard_set(const struct strbuf *text)
{
    if (!engine.window) return;
    glfwSetClipboardString(engine.window, text ? strbuf_cstr(text) : "");
}

struct str engine_clipboard_get(struct strbuf *scratch)
{
    assert(scratch);
    strbuf_clear(scratch);
    if (!engine.window) return str_nil();

    const char *cstr = glfwGetClipboardString(engine.window);
    if (!cstr || !*cstr) return str_nil();

    strbuf_set_cstr(scratch, cstr);
    return strbuf_str(scratch);
}


// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

static void engine_wake_reset(void)
{
    atomic_store_explicit(&engine.wake.redraw, false, memory_order_release);
    engine.wake.next = 0;
}

static void engine_step_frame(void)
{
    engine.cursor.next = engine_cursor_arrow;
    ux_event();

    if (engine.view.viewport.w > 0 && engine.view.viewport.h > 0) {
        render_clear();
        ux_render();
        render_draw();
    }

    engine_cursor_apply();
}

void engine_loop(void)
{
    engine_wake_reset();
    engine_step_frame();

    while (true) {
        events_clear();

        if (atomic_load_explicit(&engine.wake.redraw, memory_order_acquire))
            glfwPollEvents();
        else if (!engine.wake.next)
            glfwWaitEvents();
        else {
            sys_ts now = sys_now();
            if (now >= engine.wake.next)
                glfwPollEvents();
            else
                glfwWaitEventsTimeout((double) (engine.wake.next - now) / (double) sys_sec);
        }

        if (glfwWindowShouldClose(engine.window)) break;

        bool due = engine.wake.next && sys_now() >= engine.wake.next;
        bool dirty = atomic_exchange_explicit(&engine.wake.redraw, false, memory_order_acq_rel);
        bool has_ev = events_any();
        if (!due && !dirty && !has_ev) continue;

        engine.wake.next = 0;
        engine_step_frame();
    }
}

void engine_redraw(void)
{
    atomic_store_explicit(&engine.wake.redraw, true, memory_order_release);
    if (atomic_load_explicit(&engine.wake.ready, memory_order_acquire))
        glfwPostEmptyEvent();
}

void engine_wake_at(sys_ts deadline)
{
    if (!deadline) return;
    if (!engine.wake.next || deadline < engine.wake.next)
        engine.wake.next = deadline;
}

void engine_quit(void)
{
    if (engine.window) {
        glfwSetWindowShouldClose(engine.window, GLFW_TRUE);
        glfwPostEmptyEvent();
    }
}


// -----------------------------------------------------------------------------
// test
// -----------------------------------------------------------------------------

static void engine_reset_fields(void)
{
    engine.init = false;
    engine.focused = false;
    atomic_store_explicit(&engine.wake.redraw, false, memory_order_release);
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);
    engine.wake.next = 0;

    engine.view = (typeof(engine.view)) {0};

    engine.window = nullptr;
    engine.cursor = (typeof(engine.cursor)) {0};
}

void engine_test_init(struct rect area)
{
    engine_reset_fields();
    engine.init = true;
    engine.view.area = area;
    engine.view.win = rect_dim(area);
    engine.view.viewport = rect_dim(area);
    engine.view.scale = (struct engine_scale) { 1.0f, 1.0f };
    render_clear();
}

void engine_test_close(void)
{
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);
    render_close();
    fonts_close();
    engine_reset_fields();
}

sys_ts engine_test_take_wake(void)
{
    sys_ts next = engine.wake.next;
    engine.wake.next = 0;
    return next;
}
