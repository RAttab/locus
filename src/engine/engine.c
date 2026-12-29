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
    bool quit;

    struct { bool ready; } gl;

    struct
    {
        atomic_bool redraw;
        atomic_bool ready;
        sys_ts next;
    } wake;

    struct engine_view view;

    GLFWwindow *window;
    struct
    {
        struct rect rect;
        bool has_pos;
    } win_state;
    struct
    {
        EGLDisplay display;
        EGLContext context;
        EGLSurface surface;
        struct render_target *target;
        struct strbuf drm_node;
    } headless;

    struct
    {
        enum engine_cursor active;
        enum engine_cursor next;
        GLFWcursor *handles[engine_cursor_len];
    } cursor;

    struct engine_host host;
} engine = {0};

static void engine_reset_fields(void)
{
    engine.init = false;
    engine.focused = false;
    engine.quit = false;
    engine.gl.ready = false;
    atomic_store_explicit(&engine.wake.redraw, false, memory_order_release);
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);
    engine.wake.next = 0;

    engine.view = (typeof(engine.view)) {0};

    engine.window = nullptr;
    engine.win_state = (typeof(engine.win_state)) {0};
    engine.headless = (typeof(engine.headless)) {
        .display = EGL_NO_DISPLAY,
        .context = EGL_NO_CONTEXT,
        .surface = EGL_NO_SURFACE,
        .target = nullptr,
        .drm_node = {0},
    };
    engine.cursor = (typeof(engine.cursor)) {0};
    engine.host = (struct engine_host) {0};
}


// -----------------------------------------------------------------------------
// gl
// -----------------------------------------------------------------------------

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


// -----------------------------------------------------------------------------
// metrics
// -----------------------------------------------------------------------------

static void engine_apply_metrics(struct dim win_dim, struct dim viewport, struct engine_scale scale)
{
    scale.x = f32_pos_or(scale.x, 1.0f);
    scale.y = f32_pos_or(scale.y, 1.0f);

    engine.view.win = win_dim;
    engine.view.viewport = viewport;
    engine.view.scale = scale;

    if (viewport.w <= 0 || viewport.h <= 0 || win_dim.w <= 0 || win_dim.h <= 0)
        return;

    if (engine_has_gl())
        glViewport(0, 0, (GLsizei) viewport.w, (GLsizei) viewport.h);

    unit area_w = win_dim.w;
    unit area_h = win_dim.h;
    if (win_dim.w == viewport.w && scale.x > 0.0f && scale.y > 0.0f) {
        area_w = (unit) lround((double) viewport.w / (double) scale.x);
        area_h = (unit) lround((double) viewport.h / (double) scale.y);
    }

    engine.view.area = make_rect(0, 0, locus_max(area_w, (unit) 1), locus_max(area_h, (unit) 1));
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

static GLFWwindow *engine_window(void)
{
    return engine.window;
}

static struct dim engine_win_dim(void)
{
    return engine.view.win;
}

static struct engine_view engine_view_push(struct engine_view next)
{
    struct engine_view prev = engine.view;
    engine.view = next;
    return prev;
}

static void engine_view_pop(struct engine_view prev)
{
    engine.view = prev;
}

static struct str engine_headless_drm_node(void)
{
    return strbuf_str(&engine.headless.drm_node);
}


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static void engine_subsystems_init(void)
{
    events_init();
    shaders_init();
    fonts_init();
    icons_init();
    render_init();
    engine.init = true;
}

void engine_close(void)
{
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);

    render_target_free(engine.headless.target);
    engine.headless.target = nullptr;
    render_close();
    icons_close();
    fonts_close();
    shaders_close();
    events_close();
    perf_close();

    if (engine.window) window_close();
    else headless_close();

    engine_reset_fields();
}

void engine_set_host(struct engine_host host)
{
    engine.host = host;
}

bool engine_initialized(void)
{
    return engine.init;
}

bool engine_has_gl(void)
{
    return engine.gl.ready;
}

bool engine_should_quit(void)
{
    return engine.quit;
}

void engine_populate(void)
{
    struct str home = path_home();
    if (str_empty(home)) fail("unable to determine home directory");

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    path_join(&path, home, str_lit(".locus"));

    if (!dir_create_all(strbuf_str(&path)))
        failf_errno("unable to create data dir '%s'", strbuf_cstr(&path));
}

void engine_step(void)
{
    assert(engine.init);
    perf_frame_begin();

    engine.wake.next = 0;
    engine.cursor.next = engine_cursor_arrow;
    if (engine.host.event) engine.host.event(engine.host.ctx);

    if (engine.headless.target) {
        perf_gpu_begin();
        render_target_begin(engine.headless.target, rgba_black());
        if (engine.host.render) engine.host.render(engine.host.ctx);
        {
            engine_perf_scope(engine_perf_stage_canvas_flush, true);
            render_target_end();
        }
        perf_gpu_end();
    }
    else if (engine.view.viewport.w > 0 && engine.view.viewport.h > 0) {
        perf_gpu_begin();
        render_clear();
        if (engine.host.render) engine.host.render(engine.host.ctx);
        render_draw();
        perf_gpu_end();
    }

    events_clear();
    perf_frame_end();
}

bool engine_wake_pending(sys_ts since, sys_ts delay, sys_ts now)
{
    if (delay > 0 && (now < since || (now - since) < delay)) {
        engine_wake_at(u64_saturate_add(since, delay));
        return true;
    }
    return false;
}


// -----------------------------------------------------------------------------
// test
// -----------------------------------------------------------------------------

void engine_test_init(struct rect area)
{
    engine_reset_fields();
    perf_init();
    engine.init = true;
    engine.view.area = area;
    engine.view.win = rect_dim(area);
    engine.view.viewport = rect_dim(area);
    engine.view.scale = (struct engine_scale) { 1.0f, 1.0f };
    render_clear();
}

void engine_test_resize(struct rect area)
{
    assert(engine.init && !engine.headless.target);
    engine.view.area = area;
    engine.view.win = rect_dim(area);
    engine.view.viewport = rect_dim(area);
}

void engine_test_close(void)
{
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);
    render_close();
    icons_close();
    fonts_close();
    perf_close();
    engine_reset_fields();
}

sys_ts engine_test_take_wake(void)
{
    sys_ts next = engine.wake.next;
    engine.wake.next = 0;
    return next;
}

enum engine_cursor engine_test_cursor(void)
{
    return engine.cursor.next;
}
