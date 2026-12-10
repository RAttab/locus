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
// window
// -----------------------------------------------------------------------------

#ifdef GLFW_PLATFORM_WAYLAND
static bool window_platform_supports_icon(void)
{
    int plat = glfwGetPlatform();
    return plat != GLFW_PLATFORM_WAYLAND &&
           plat != GLFW_PLATFORM_COCOA &&
           plat != GLFW_PLATFORM_NULL;
}
#else
static bool window_platform_supports_icon(void) { return true; }
#endif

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

void engine_init(void)
{
    assert(!engine.init);
    engine_reset_fields();

    if (!glfwInit()) glfw_fail("glfwInit");
    glfwSetErrorCallback(&glfw_error);

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
    window_hint_scale_framebuffer();
    glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_STENCIL_BITS, 8);
    glfwWindowHint(GLFW_SAMPLES, 4);
    window_hint_x11_class();
    window_hint_x11_instance();
    window_hint_wayland_app_id();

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
    window_set_icon(engine.window);
    atomic_store_explicit(&engine.wake.ready, true, memory_order_release);

    glfwMakeContextCurrent(engine.window);
    glfwSwapInterval(1);

    if (!gladLoadGL(glfwGetProcAddress)) fail("gladLoadGL");
    engine.gl.ready = true;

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

    engine_subsystems_init();
}

static void window_close(void)
{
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

        if (engine.quit || glfwWindowShouldClose(engine.window)) break;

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
    if (engine.window && atomic_load_explicit(&engine.wake.ready, memory_order_acquire))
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
