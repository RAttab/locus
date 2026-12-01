/* engine.c
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------


struct
{
    bool init;
    bool focused;
    atomic_bool wake_redraw;
    atomic_bool wake_ready;
    sys_ts next_wake;

    struct rect area;
    struct dim win_dim;
    struct dim viewport;
    struct engine_scale scale;

    GLFWwindow *window;
    GLFWcursor *cursors[engine_cursor_len];

    char mods_path[PATH_MAX];
} engine = {0};

static void engine_reset_fields(void)
{
    engine.init = false;
    engine.focused = false;
    atomic_store_explicit(&engine.wake_redraw, false, memory_order_release);
    atomic_store_explicit(&engine.wake_ready, false, memory_order_release);
    engine.next_wake = 0;

    engine.area = rect_nil();
    engine.win_dim = dim_nil();
    engine.viewport = dim_nil();
    engine.scale = (struct engine_scale) {0};

    engine.window = nullptr;
    memset(engine.cursors, 0, sizeof(engine.cursors));
    memset(engine.mods_path, 0, sizeof(engine.mods_path));
}


// -----------------------------------------------------------------------------
// engine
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

    engine.win_dim = win_dim;
    engine.viewport = viewport;
    engine.scale = scale;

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

    engine.area = make_rect(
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
    atomic_store_explicit(&engine.wake_ready, true, memory_order_release);

    glfwMakeContextCurrent(engine.window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) fail("gladLoadGL");

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(&gl_error, nullptr);

    engine.area = make_rect(0, 0, locus_max(init_w, 1), locus_max(init_h, 1));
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
    atomic_store_explicit(&engine.wake_ready, false, memory_order_release);

    ux_close();
    render_close();
    fonts_close();
    textures_close();
    shaders_close();
    events_close();

    for (enum engine_cursor c = 1; c < engine_cursor_len; ++c) {
        if (engine.cursors[c]) {
            glfwDestroyCursor(engine.cursors[c]);
            engine.cursors[c] = nullptr;
        }
    }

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

void engine_test_init(struct rect area)
{
    engine_reset_fields();
    engine.init = true;
    engine.area = area;
    engine.win_dim = rect_dim(area);
    engine.viewport = rect_dim(area);
    engine.scale = (struct engine_scale) { 1.0f, 1.0f };
    engine_test_reset_loop_state();
    fonts_test_init();
    render_clear();
}

void engine_test_set_window(
        struct dim win_dim, struct dim viewport, struct engine_scale scale)
{
    assert(engine.init && !engine.window);
    engine_apply_metrics(win_dim, viewport, scale);
}

void engine_test_close(void)
{
    atomic_store_explicit(&engine.wake_ready, false, memory_order_release);
    render_close();
    fonts_test_close();
    engine_reset_fields();
    engine_test_reset_loop_state();
}


struct rect engine_area(void)
{
    return engine.area;
}

struct dim engine_viewport(void)
{
    return engine.viewport;
}

struct engine_scale engine_scale(void)
{
    return engine.scale;
}

void engine_set_title(const char *title)
{
    assert(title);
    if (engine.window) glfwSetWindowTitle(engine.window, title);
}

void engine_set_cursor(enum engine_cursor cursor)
{
    assert(cursor < engine_cursor_len);
    if (!engine.window) return;

    if (cursor == engine_cursor_nil) {
        glfwSetCursor(engine.window, nullptr);
        return;
    }

    if (!engine.cursors[cursor]) {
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
        engine.cursors[cursor] = glfwCreateStandardCursor(shape);
    }

    glfwSetCursor(engine.window, engine.cursors[cursor]);
}

void engine_clipboard_set(struct str text)
{
    if (!engine.window) return;
    if (!text.len) {
        glfwSetClipboardString(engine.window, "");
        return;
    }

    char *buf = mem_array_alloc_t(*buf, text.len + 1);
    memcpy(buf, text.str, text.len);
    glfwSetClipboardString(engine.window, buf);
    mem_free(buf);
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

static GLFWwindow *engine_window(void)
{
    return engine.window;
}

static struct dim engine_win_dim(void)
{
    return engine.win_dim;
}

// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

void engine_redraw(void)
{
    atomic_store_explicit(&engine.wake_redraw, true, memory_order_release);
    if (atomic_load_explicit(&engine.wake_ready, memory_order_acquire))
        glfwPostEmptyEvent();
}

void engine_wake_at(sys_ts deadline)
{
    if (!deadline) return;
    if (!engine.next_wake || deadline < engine.next_wake)
        engine.next_wake = deadline;
}

sys_ts engine_test_next_wake(void)
{
    return engine.next_wake;
}

bool engine_test_take_redraw(void)
{
    return atomic_exchange_explicit(&engine.wake_redraw, false, memory_order_acq_rel);
}

void engine_test_reset_loop_state(void)
{
    atomic_store_explicit(&engine.wake_redraw, false, memory_order_release);
    engine.next_wake = 0;
}

static void engine_step_frame(void)
{
    ux_event();

    if (engine.viewport.w > 0 && engine.viewport.h > 0) {
        render_clear();
        {
            ux_render();
        }
        render_draw();
    }
}

void engine_loop(void)
{
    engine_test_reset_loop_state();
    engine_step_frame();

    while (!glfwWindowShouldClose(engine.window)) {
        events_clear();

        if (atomic_load_explicit(&engine.wake_redraw, memory_order_acquire)) {
            glfwPollEvents();
        }
        else if (!engine.next_wake) {
            glfwWaitEvents();
        }
        else {
            sys_ts now = sys_now();
            if (now >= engine.next_wake)
                glfwPollEvents();
            else
                glfwWaitEventsTimeout((double) (engine.next_wake - now) / (double) sys_sec);
        }

        if (glfwWindowShouldClose(engine.window)) break;

        bool due = engine.next_wake && sys_now() >= engine.next_wake;
        bool dirty = atomic_exchange_explicit(&engine.wake_redraw, false, memory_order_acq_rel);
        bool has_ev = events_any();
        if (!due && !dirty && !has_ev) continue;

        engine.next_wake = 0;
        engine_step_frame();
    }
}

void engine_quit(void)
{
    if (engine.window) {
        glfwSetWindowShouldClose(engine.window, GLFW_TRUE);
        glfwPostEmptyEvent();
    }
}


// -----------------------------------------------------------------------------
// populate
// -----------------------------------------------------------------------------

static void engine_populate_impl(void)
{
}

void engine_populate(void)
{
    snprintf(engine.mods_path, sizeof(engine.mods_path),
            "%s/.locus", path_home());

    int ret = mkdir(engine.mods_path, 0740);
    if (ret && errno != EEXIST)
        failf_errno("unable to create mods dir '%s'", engine.mods_path);

    engine_populate_impl();
}

void engine_populate_tests(void)
{
    snprintf(engine.mods_path, sizeof(engine.mods_path), "./res/mods");

    engine_populate_impl();
}
