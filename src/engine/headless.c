/* headless.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// egl
// -----------------------------------------------------------------------------

static bool egl_has_ext(const char *exts, struct str ext)
{
    if (!exts || str_empty(ext)) return false;

    struct str it = make_str_cstr(exts);
    for (struct str tok = {0}; str_next_token(&it, ' ', &tok); )
        if (str_eq(tok, ext)) return true;

    return false;
}

// Prefer EGL 1.5 core eglGetPlatformDisplay(), falling back to the older
// EGL_EXT_platform_base entry point on drivers that only expose the EXT name.
static EGLDisplay egl_platform_display(EGLenum platform, void *native)
{
    EGLDisplay dpy = eglGetPlatformDisplay(platform, native, nullptr);
    if (dpy != EGL_NO_DISPLAY) return dpy;

    PFNEGLGETPLATFORMDISPLAYEXTPROC get_dpy =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC) eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get_dpy) return get_dpy(platform, native, nullptr);

    return EGL_NO_DISPLAY;
}

// Attempt to initialize a display and bind a current OpenGL 4.5 Core context
// without any window system. Since all headless rendering targets an explicit
// FBO (engine.headless.target), no real default framebuffer is needed: bind
// EGL_NO_SURFACE when EGL_KHR_surfaceless_context is available, or a dummy 1x1
// pbuffer surface otherwise.
static bool egl_try_display(EGLDisplay dpy)
{
    if (dpy == EGL_NO_DISPLAY) return false;

    EGLint major = 0, minor = 0;
    if (!eglInitialize(dpy, &major, &minor)) return false;

    if (!eglBindAPI(EGL_OPENGL_API)) goto fail_init;

    const char *exts = eglQueryString(dpy, EGL_EXTENSIONS);
    bool surfaceless = egl_has_ext(exts, str_lit("EGL_KHR_surfaceless_context"));

    const EGLint cfg_attribs[] = {
        EGL_SURFACE_TYPE, surfaceless ? EGL_DONT_CARE : EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE,
    };

    EGLConfig cfg = nullptr;
    EGLint num_cfg = 0;
    if (!eglChooseConfig(dpy, cfg_attribs, &cfg, 1, &num_cfg) || !num_cfg)
        goto fail_init;

    const EGLint ctx_attribs[] = {
        EGL_CONTEXT_MAJOR_VERSION, 4,
        EGL_CONTEXT_MINOR_VERSION, 5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE,
    };

    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attribs);
    if (ctx == EGL_NO_CONTEXT) goto fail_init;

    EGLSurface surface = EGL_NO_SURFACE;
    if (!surfaceless) {
        const EGLint pbuf_attribs[] = {
            EGL_WIDTH, 1,
            EGL_HEIGHT, 1,
            EGL_NONE,
        };
        surface = eglCreatePbufferSurface(dpy, cfg, pbuf_attribs);
        if (surface == EGL_NO_SURFACE) goto fail_ctx;
    }

    if (!eglMakeCurrent(dpy, surface, surface, ctx)) goto fail_surface;

    engine.headless.display = dpy;
    engine.headless.context = ctx;
    engine.headless.surface = surface;
    return true;

  fail_surface:
    if (surface != EGL_NO_SURFACE) eglDestroySurface(dpy, surface);
  fail_ctx:
    eglDestroyContext(dpy, ctx);
  fail_init:
    eglTerminate(dpy);
    return false;
}

// Acquire a windowless EGL display + OpenGL 4.5 Core context without touching
// X11 or Wayland:
// 1. Try Mesa's surfaceless platform first (works on Mesa GPU drivers and
//    llvmpipe with zero display server or DRM master access).
// 2. Fall back to enumerating EGL devices (EGL_EXT_device_enumeration /
//    EGL_EXT_platform_device), which is required on proprietary drivers (e.g.
//    NVIDIA) or multi-GPU hosts where the surfaceless platform is absent.
static bool egl_init_context(void)
{
    if (egl_try_display(egl_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY)))
        return true;

    PFNEGLQUERYDEVICESEXTPROC query_devices =
        (PFNEGLQUERYDEVICESEXTPROC) eglGetProcAddress("eglQueryDevicesEXT");
    if (!query_devices) return false;

    EGLint num_devices = 0;
    if (!query_devices(0, nullptr, &num_devices) || num_devices <= 0)
        return false;

    EGLDeviceEXT *devices = mem_array_alloc_t(*devices, (size_t) num_devices);
    if (!devices) return false;
    bool ok = false;
    if (query_devices(num_devices, devices, &num_devices)) {
        for (EGLint i = 0; i < num_devices; ++i) {
            if (egl_try_display(egl_platform_display(EGL_PLATFORM_DEVICE_EXT, devices[i]))) {
                ok = true;
                break;
            }
        }
    }

    mem_free(devices);
    return ok;
}

static void headless_close(void)
{
    if (engine.headless.display == EGL_NO_DISPLAY) return;

    eglMakeCurrent(engine.headless.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (engine.headless.surface != EGL_NO_SURFACE)
        eglDestroySurface(engine.headless.display, engine.headless.surface);
    if (engine.headless.context != EGL_NO_CONTEXT)
        eglDestroyContext(engine.headless.display, engine.headless.context);
    eglTerminate(engine.headless.display);

    engine.headless.display = EGL_NO_DISPLAY;
    engine.headless.context = EGL_NO_CONTEXT;
    engine.headless.surface = EGL_NO_SURFACE;
}


// -----------------------------------------------------------------------------
// headless
// -----------------------------------------------------------------------------

bool engine_init_headless(struct engine_headless_opts opts)
{
    assert(!engine.init);
    engine_reset_fields();

    if (!opts.size.w && !opts.size.h)
        opts.size = make_dim(1280, 800);
    if (opts.size.w <= 0 || opts.size.h <= 0) {
        errf("invalid headless size: %ldx%ld", opts.size.w, opts.size.h);
        return false;
    }

    if (!isfinite(opts.scale.x) || opts.scale.x < 0.0f ||
        !isfinite(opts.scale.y) || opts.scale.y < 0.0f) {
        errf("invalid headless scale: %gx%g", opts.scale.x, opts.scale.y);
        return false;
    }

    if (opts.scale.x == 0.0f) opts.scale.x = 1.0f;
    if (opts.scale.y == 0.0f) opts.scale.y = 1.0f;

    double scaled_w = (double) opts.size.w * (double) opts.scale.x;
    double scaled_h = (double) opts.size.h * (double) opts.scale.y;
    if (!isfinite(scaled_w) || !isfinite(scaled_h) ||
        scaled_w < 1.0 || scaled_h < 1.0 ||
        scaled_w > (double) INT32_MAX || scaled_h > (double) INT32_MAX) {
        errf("invalid headless viewport: %gx%g", scaled_w, scaled_h);
        return false;
    }

    unit vp_w = (unit) lround(scaled_w);
    unit vp_h = (unit) lround(scaled_h);
    if (vp_w <= 0 || vp_h <= 0 || vp_w > INT32_MAX || vp_h > INT32_MAX) {
        errf("invalid headless viewport: %ldx%ld", vp_w, vp_h);
        return false;
    }

    if (!egl_init_context()) {
        err("failed to initialize headless EGL OpenGL 4.5 context");
        return false;
    }

    if (!gladLoadGL((GLADloadfunc) eglGetProcAddress)) {
        err("gladLoadGL failed in headless mode");
        headless_close();
        return false;
    }

    engine.gl.ready = true;
    GLint max_tex = 0, max_rbo = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max_rbo);
    GLint max_dim = locus_min(max_tex, max_rbo);

    size_t px_count = 0, px_bytes = 0;
    bool bytes_ok = !ckd_mul(&px_count, (size_t) vp_w, (size_t) vp_h) &&
            !ckd_mul(&px_bytes, px_count, sizeof(struct rgba)) &&
            px_bytes <= image_bytes_max;

    if (max_dim <= 0 || vp_w > max_dim || vp_h > max_dim ||
        vp_w > image_dim_max || vp_h > image_dim_max || !bytes_ok) {
        errf("headless viewport %ldx%ld exceeds limits (max_dim=%d)", vp_w, vp_h, max_dim);
        engine.gl.ready = false;
        headless_close();
        engine_reset_fields();
        return false;
    }

    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(&gl_error, nullptr);
    glDebugMessageControl(
            GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION,
            0, nullptr, locus_verbose() ? GL_TRUE : GL_FALSE);

    engine_apply_metrics(opts.size, make_dim(vp_w, vp_h), opts.scale);

    uint8_t samples = opts.no_msaa ? 0 : (opts.samples ? opts.samples : 4);
    engine.headless.target = render_target_alloc((struct render_target_opts) {
        .viewport = engine.view.viewport,
        .area = engine.view.area,
        .scale = engine.view.scale,
        .samples = samples,
    });

    engine_subsystems_init();
    return true;
}

bool engine_is_headless(void)
{
    return engine.gl.ready && !engine.window;
}

struct image engine_capture(void)
{
    if (engine_is_headless()) {
        if (!engine.headless.target) return (struct image) {0};
        return render_target_read(engine.headless.target);
    }

    if (!engine_has_gl() || !engine.window) return (struct image) {0};
    int w = 0, h = 0;
    glfwGetFramebufferSize(engine.window, &w, &h);
    if (w <= 0 || h <= 0) return (struct image) {0};

    struct image img = image_new((uint32_t) w, (uint32_t) h);
    if (image_is_nil(img)) return img;

    GLint prev_read = 0, prev_buf = 0, prev_align = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    glGetIntegerv(GL_PACK_ALIGNMENT, &prev_align);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glGetIntegerv(GL_READ_BUFFER, &prev_buf);
    glReadBuffer(GL_FRONT);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, img.px);
    glPixelStorei(GL_PACK_ALIGNMENT, prev_align);
    glReadBuffer((GLenum) prev_buf);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) prev_read);

    size_t px_len = (size_t) img.w * (size_t) img.h;
    for (size_t i = 0; i < px_len; ++i) img.px[i].a = 255;
    image_flip_y(&img);
    return img;
}
