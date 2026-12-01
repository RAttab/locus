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
    bool redraw;

    struct rect area;
    struct dim win_dim;
    struct dim viewport;
    struct engine_scale scale;
    struct font_glyph glyph;

    GLFWwindow *window;
    GLFWcursor *cursors[engine_cursor_len];

    threads_id thread;
    struct threads *threads;

    char mods_path[PATH_MAX];
} engine = {0};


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
    } while(false)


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


static void engine_update_metrics(void)
{
    int win_w = 0, win_h = 0;
    glfwGetWindowSize(engine.window, &win_w, &win_h);

    int fb_w = 0, fb_h = 0;
    glfwGetFramebufferSize(engine.window, &fb_w, &fb_h);

    float scale_x = 1.0f, scale_y = 1.0f;
    glfwGetWindowContentScale(engine.window, &scale_x, &scale_y);
    if (scale_x <= 0.0f) scale_x = 1.0f;
    if (scale_y <= 0.0f) scale_y = 1.0f;

    engine.win_dim = make_dim(win_w, win_h);
    engine.viewport = make_dim(fb_w, fb_h);
    engine.scale = (struct engine_scale) { .x = scale_x, .y = scale_y };

    if (fb_w <= 0 || fb_h <= 0 || win_w <= 0 || win_h <= 0)
        return;

    glViewport(0, 0, fb_w, fb_h);

    unit area_w = win_w;
    unit area_h = win_h;
    if (win_w == fb_w && scale_x > 0.0f && scale_y > 0.0f) {
        area_w = (unit) lround((double) fb_w / (double) scale_x);
        area_h = (unit) lround((double) fb_h / (double) scale_y);
    }

    engine.area = make_rect(
            0, 0,
            locus_max(area_w, (unit) 1),
            locus_max(area_h, (unit) 1));
}

static void engine_fb_size_fn(GLFWwindow *, int, int)
{
    engine_update_metrics();
    engine.redraw = true;
}

static void engine_win_size_fn(GLFWwindow *, int, int)
{
    engine_update_metrics();
    engine.redraw = true;
}

static void engine_scale_fn(GLFWwindow *, float, float)
{
    engine_update_metrics();
    engine.redraw = true;
}

static void engine_refresh_fn(GLFWwindow *)
{
    engine.redraw = true;
}

static void engine_focus_fn(GLFWwindow *, int focused)
{
    engine.focused = focused != 0;
    engine.redraw = true;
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

    glfwMakeContextCurrent(engine.window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) fail("gladLoadGL");

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(&gl_error, nullptr);

    engine.area = make_rect(0, 0, locus_max(init_w, 1), locus_max(init_h, 1));
    engine_update_metrics();
    engine.focused = glfwGetWindowAttrib(engine.window, GLFW_FOCUSED) != 0;
    engine.redraw = true;

    glfwSetFramebufferSizeCallback(engine.window, &engine_fb_size_fn);
    glfwSetWindowSizeCallback(engine.window, &engine_win_size_fn);
    glfwSetWindowContentScaleCallback(engine.window, &engine_scale_fn);
    glfwSetWindowRefreshCallback(engine.window, &engine_refresh_fn);
    glfwSetWindowFocusCallback(engine.window, &engine_focus_fn);

    events_init();
    shaders_init();
    textures_init();
    engine.glyph = fonts_init();
    render_init();
    ux_init();

    engine.init = true;
}

void engine_close(void)
{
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
}

bool engine_initialized(void)
{
    return engine.init;
}

bool engine_has_gl(void)
{
    return engine.window != nullptr;
}

void engine_test_init(struct dim cell, struct rect area)
{
    engine = (typeof(engine)) {
        .init = true,
        .area = area,
        .win_dim = rect_dim(area),
        .viewport = rect_dim(area),
        .scale = { 1.0f, 1.0f },
        .glyph = { .w = cell.w, .h = cell.h, .baseline = cell.h },
    };
    fonts_test_init(engine.glyph);
    render_clear();
}

void engine_test_close(void)
{
    render_close();
    fonts_test_close();
    memset(&engine, 0, sizeof(engine));
}


struct rect engine_area(void)
{
    return engine.area;
}

struct dim engine_cell(void)
{
    return make_dim(
            engine.glyph.w,
            engine.glyph.h);
}

unit engine_cell_baseline(void)
{
    return engine.glyph.baseline;
}

struct dim engine_dim(unit cols, unit rows)
{
    return make_dim(
            cols * engine.glyph.w,
            rows * engine.glyph.h);
}

struct dim engine_dim_margin(unit cols, unit rows, struct dim margin)
{
    return make_dim(
            (cols * engine.glyph.w) + (margin.w * 2),
            (rows * engine.glyph.h) + (margin.h * 2));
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

static bool engine_step(void)
{
    if (engine.threads && threads_done(engine.threads, engine.thread))
        return false;

    events_poll();
    if (glfwWindowShouldClose(engine.window)) return false;
    ux_event();

    if (engine.viewport.w > 0 && engine.viewport.h > 0) {
        render_clear();
        {
            ux_render();
        }
        render_draw();
    }

    return true;
}

void engine_loop(void)
{
    constexpr sys_ts period = sys_sec / engine_frame_rate;

    sys_ts ts = sys_now();
    while (engine_step()) ts = sys_sleep_until(ts + period);
}

bool engine_done(void)
{
    return threads_done(engine.threads, engine.thread);
}

static void engine_run(void *)
{
    engine_loop();
}

void engine_fork(void)
{
    engine.threads = threads_alloc(threads_pool_engine);
    engine.thread = threads_fork(engine.threads, engine_run, nullptr);
}

void engine_join(void)
{
    threads_join(engine.threads, engine.thread);
    threads_free(engine.threads);
}

void engine_quit(void)
{
    glfwSetWindowShouldClose(engine.window, GLFW_TRUE);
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
    threads_init(threads_profile_local);
    snprintf(engine.mods_path, sizeof(engine.mods_path), "./res/mods");

    engine_populate_impl();
}
