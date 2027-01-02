/* window.c
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// glfw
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

#ifdef GLFW_PLATFORM_WAYLAND
static bool window_platform_supports_icon(void)
{
    int plat = glfwGetPlatform();
    return plat != GLFW_PLATFORM_WAYLAND &&
           plat != GLFW_PLATFORM_COCOA &&
           plat != GLFW_PLATFORM_NULL;
}

static bool window_platform_supports_pos(void)
{
    int plat = glfwGetPlatform();
    return plat != GLFW_PLATFORM_WAYLAND && plat != GLFW_PLATFORM_NULL;
}
#else
static bool window_platform_supports_icon(void) { return true; }
static bool window_platform_supports_pos(void) { return true; }
#endif

typedef arr(struct engine_monitor_info) engine_monitor_arr;

static void window_collect_monitors(engine_monitor_arr *out)
{
    arr_clear(out);

    int count = 0;
    GLFWmonitor **mons = glfwGetMonitors(&count);
    if (!mons || count <= 0) return;

    GLFWmonitor *primary = glfwGetPrimaryMonitor();
    for (int i = 0; i < count; ++i) {
        int wx = 0, wy = 0, ww = 0, wh = 0;
        glfwGetMonitorWorkarea(mons[i], &wx, &wy, &ww, &wh);
        const char *name = glfwGetMonitorName(mons[i]);
        arr_push(out, (struct engine_monitor_info) {
            .name = name ? make_str_cstr(name) : str_nil(),
            .workarea = make_rect(wx, wy, ww, wh),
            .primary = mons[i] == primary,
        });
    }
}

static void window_record_restore(void)
{
    if (!engine.window) return;
    if (glfwGetWindowAttrib(engine.window, GLFW_MAXIMIZED) ||
        glfwGetWindowAttrib(engine.window, GLFW_ICONIFIED))
        return;

    int w = 0, h = 0;
    glfwGetWindowSize(engine.window, &w, &h);
    if (w > 0 && h > 0) {
        engine.win_state.rect.w = w;
        engine.win_state.rect.h = h;
    }

    if (window_platform_supports_pos()) {
        int x = 0, y = 0;
        glfwGetWindowPos(engine.window, &x, &y);
        engine.win_state.rect.x = x;
        engine.win_state.rect.y = y;
        engine.win_state.has_pos = true;
    }
}

static void engine_fb_size_fn(GLFWwindow *, int, int)
{
    engine_update_metrics();
    engine_redraw();
}

static void engine_win_size_fn(GLFWwindow *, int, int)
{
    window_record_restore();
    engine_update_metrics();
    engine_redraw();
}

static void engine_win_pos_fn(GLFWwindow *, int, int)
{
    window_record_restore();
}

static void engine_win_maximize_fn(GLFWwindow *, int maximized)
{
    if (!maximized)
        window_record_restore();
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
// window
// -----------------------------------------------------------------------------

#ifdef GLFW_SCALE_FRAMEBUFFER
static void window_hint_scale_framebuffer(void)
{
    glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_TRUE);
}
#else
static void window_hint_scale_framebuffer(void) {}
#endif

#ifdef GLFW_X11_CLASS_NAME
static void window_hint_x11_class(void)
{
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "locus");
}
#else
static void window_hint_x11_class(void) {}
#endif

#ifdef GLFW_X11_INSTANCE_NAME
static void window_hint_x11_instance(void)
{
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "locus");
}
#else
static void window_hint_x11_instance(void) {}
#endif

#ifdef GLFW_WAYLAND_APP_ID
static void window_hint_wayland_app_id(void)
{
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "locus");
}
#else
static void window_hint_wayland_app_id(void) {}
#endif

static void window_set_hints(void)
{
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    glfwWindowHint(GLFW_SAMPLES, 4);
    window_hint_scale_framebuffer();
    window_hint_x11_class();
    window_hint_x11_instance();
    window_hint_wayland_app_id();
}

static void window_register_callbacks(GLFWwindow *win)
{
    glfwSetFramebufferSizeCallback(win, &engine_fb_size_fn);
    glfwSetWindowSizeCallback(win, &engine_win_size_fn);
    glfwSetWindowPosCallback(win, &engine_win_pos_fn);
    glfwSetWindowMaximizeCallback(win, &engine_win_maximize_fn);
    glfwSetWindowContentScaleCallback(win, &engine_scale_fn);
    glfwSetWindowRefreshCallback(win, &engine_refresh_fn);
    glfwSetWindowFocusCallback(win, &engine_focus_fn);
}

static void window_set_icon(GLFWwindow *window)
{
    static_assert(sizeof(struct rgba) == 4);
    if (!window_platform_supports_icon()) return;

    struct image imgs[icon_bucket_len] = {0};
    icons_extract(icon_locus_emblem, icon_style_outline, imgs);

    GLFWimage glfw_imgs[icon_bucket_len] = {0};
    for (size_t i = 0; i < icon_bucket_len; ++i) {
        glfw_imgs[i] = (GLFWimage) {
            .width = (int) imgs[i].w,
            .height = (int) imgs[i].h,
            .pixels = (unsigned char *) imgs[i].px,
        };
    }

    glfwSetWindowIcon(window, (int) icon_bucket_len, glfw_imgs);

    for (size_t i = 0; i < icon_bucket_len; ++i)
        image_free(&imgs[i]);
}

static struct engine_window_placement window_resolve_init_placement(void)
{
    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg wcfg = {0};
    (void) engine_window_cfg_load(&wcfg, str_nil());

    locus_cleanup(arr_cleanup) engine_monitor_arr monitors = {0};
    window_collect_monitors(&monitors);

    return engine_window_resolve_placement(
            &wcfg, monitors.v, monitors.len, window_platform_supports_pos());
}

static void window_save_state(void)
{
    if (!engine.window) return;

    bool supports_pos = window_platform_supports_pos();
    bool maximized = glfwGetWindowAttrib(engine.window, GLFW_MAXIMIZED) != 0;
    bool iconified = glfwGetWindowAttrib(engine.window, GLFW_ICONIFIED) != 0;
    bool has_cur_pos = supports_pos && !iconified;

    struct rect cur_rect = {0};
    if (!maximized && !iconified) {
        window_record_restore();
        cur_rect = engine.win_state.rect;
    }
    else if (!iconified) {
        int cur_w = 0, cur_h = 0, cur_x = 0, cur_y = 0;
        glfwGetWindowSize(engine.window, &cur_w, &cur_h);
        if (has_cur_pos) glfwGetWindowPos(engine.window, &cur_x, &cur_y);
        cur_rect = make_rect(cur_x, cur_y, cur_w, cur_h);
    }

    locus_cleanup(arr_cleanup) engine_monitor_arr monitors = {0};
    window_collect_monitors(&monitors);

    locus_cleanup(engine_window_cfg_free) struct engine_window_cfg wcfg = {0};
    engine_window_capture_cfg(
            engine.win_state.rect, engine.win_state.has_pos,
            cur_rect, has_cur_pos,
            maximized,
            monitors.v, monitors.len,
            &wcfg);
    (void) engine_window_cfg_save(&wcfg, str_nil());
}

void engine_init(void)
{
    assert(!engine.init);
    engine_reset_fields();

    if (!glfwInit()) glfw_fail("glfwInit");
    glfwSetErrorCallback(&glfw_error);
    window_set_hints();

    struct engine_window_placement pl = window_resolve_init_placement();
    engine.window = glfwCreateWindow(
            (int) pl.rect.w, (int) pl.rect.h, "Locus", nullptr, nullptr);
    if (!engine.window) glfw_fail("glfwCreateWindow");

    if (pl.set_pos)
        glfwSetWindowPos(engine.window, (int) pl.rect.x, (int) pl.rect.y);
    engine.win_state = (typeof(engine.win_state)) {
        .rect = pl.rect,
        .has_pos = pl.set_pos,
    };
    if (pl.maximized)
        glfwMaximizeWindow(engine.window);

    glfwShowWindow(engine.window);
    window_set_icon(engine.window);
    atomic_store_explicit(&engine.wake.ready, true, memory_order_release);

    glfwMakeContextCurrent(engine.window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) fail("gladLoadGL");
    engine.gl.ready = true;
    perf_init();

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(&gl_error, nullptr);
    glDebugMessageControl(
            GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION,
            0, nullptr, locus_verbose() ? GL_TRUE : GL_FALSE);

    engine.view.area = make_rect(0, 0, locus_max(pl.rect.w, (unit) 1), locus_max(pl.rect.h, (unit) 1));
    engine_update_metrics();
    engine.focused = glfwGetWindowAttrib(engine.window, GLFW_FOCUSED) != 0;

    window_register_callbacks(engine.window);
    engine_subsystems_init();
}

static void window_close(void)
{
    atomic_store_explicit(&engine.wake.ready, false, memory_order_release);
    window_save_state();

    for (enum engine_cursor c = 1; c < engine_cursor_len; ++c) {
        if (engine.cursor.handles[c]) {
            glfwDestroyCursor(engine.cursor.handles[c]);
            engine.cursor.handles[c] = nullptr;
        }
    }

    glfwDestroyWindow(engine.window);
    glfwTerminate();
}

void engine_set_title(const char *title)
{
    assert(title);
    if (engine.window) glfwSetWindowTitle(engine.window, title);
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
    perf_frame_begin();

    engine.cursor.next = engine_cursor_arrow;
    if (engine.host.event) engine.host.event(engine.host.ctx);

    if (engine.view.viewport.w > 0 && engine.view.viewport.h > 0) {
        perf_gpu_begin();
        render_clear();
        if (engine.host.render) engine.host.render(engine.host.ctx);
        render_draw();
        perf_gpu_end();
    }

    engine_cursor_apply();
    perf_frame_end();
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

        if (engine.quit) break;
        if (glfwWindowShouldClose(engine.window)) {
            if (engine.host.close_req && !engine.host.close_req(engine.host.ctx)) {
                glfwSetWindowShouldClose(engine.window, GLFW_FALSE);
                engine_redraw();
                continue;
            }
            break;
        }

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
    engine.quit = true;
    if (engine.window) {
        glfwSetWindowShouldClose(engine.window, GLFW_TRUE);
        glfwPostEmptyEvent();
    }
}

#undef glfw_fail
