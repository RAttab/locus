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

enum egl_dev_kind : uint8_t
{
    egl_dev_unknown = 0,
    egl_dev_discrete,
    egl_dev_integrated,
    egl_dev_software,
};

// Linux sysfs (kernfs) reports st_size == PAGE_SIZE (up to 65536 on 64K-page hosts).
constexpr size_t egl_sysfs_max_bytes = 65536;

static enum egl_dev_kind egl_sysfs_kind_at(struct str drm_root, const char *node_cstr)
{
    if (!node_cstr || !node_cstr[0]) return egl_dev_unknown;
    struct str base = path_base(make_str_cstr(node_cstr));
    if (str_empty(base)) return egl_dev_unknown;

    locus_cleanup(strbuf_free) struct strbuf path = {0};
    locus_cleanup(strbuf_free) struct strbuf buf = {0};

    strbuf_setf(&path, "%.*s/%.*s/device/mem_info_vram_total",
            str_fmt(drm_root), str_fmt(base));
    if (file_read_all(strbuf_str(&path), egl_sysfs_max_bytes, &buf)) {
        uint64_t vram = 0;
        if (str_parse_u64(str_trim(strbuf_str(&buf)), &vram)) {
            if (vram >= (2ULL << 30)) return egl_dev_discrete;
            if (vram > 0) return egl_dev_integrated;
        }
    }

    strbuf_setf(&path, "%.*s/%.*s/device/vendor",
            str_fmt(drm_root), str_fmt(base));
    if (file_read_all(strbuf_str(&path), egl_sysfs_max_bytes, &buf)) {
        if (str_eq_ci(str_trim(strbuf_str(&buf)), str_lit("0x10de")))
            return egl_dev_discrete;
    }

    return egl_dev_unknown;
}

static enum egl_dev_kind egl_sysfs_kind(const char *node_cstr)
{
    return egl_sysfs_kind_at(str_lit("/sys/class/drm"), node_cstr);
}

static enum egl_dev_kind egl_classify_device(
        EGLDeviceEXT dev,
        const char *dev_exts,
        const char *render_node,
        const char *dev_node,
        PFNEGLQUERYDEVICEATTRIBEXTPROC query_attr)
{
    if (egl_has_ext(dev_exts, str_lit("EGL_EXT_device_type")) && query_attr) {
        EGLAttrib dtype = 0;
        if (query_attr(dev, EGL_DEVICE_TYPE_EXT, &dtype)) {
            if (dtype == EGL_DEVICE_TYPE_DISCRETE_GPU_EXT) return egl_dev_discrete;
            if (dtype == EGL_DEVICE_TYPE_INTEGRATED_GPU_EXT) return egl_dev_integrated;
            if (dtype == EGL_DEVICE_TYPE_CPU_EXT) return egl_dev_software;
        }
    }

    if (egl_has_ext(dev_exts, str_lit("EGL_MESA_device_software")))
        return egl_dev_software;

    enum egl_dev_kind kind = egl_sysfs_kind(render_node);
    if (kind != egl_dev_unknown) return kind;
    return egl_sysfs_kind(dev_node);
}

static bool egl_node_matches(struct str want, const char *node_cstr)
{
    if (!node_cstr || !node_cstr[0]) return false;
    struct str node = make_str_cstr(node_cstr);
    if (str_eq(node, want)) return true;
    return !str_has_char(want, '/') && str_eq(path_base(node), want);
}

static bool egl_try_device_candidate(EGLDeviceEXT dev, const char *node_cstr)
{
    if (!egl_try_display(egl_platform_display(EGL_PLATFORM_DEVICE_EXT, dev)))
        return false;
    if (node_cstr && node_cstr[0])
        strbuf_set_cstr(&engine.headless.drm_node, node_cstr);
    return true;
}

struct egl_candidate
{
    EGLDeviceEXT dev;
    struct { const char *render, *dev, *chosen; } node;
    enum egl_dev_kind kind;
};

static EGLint egl_enumerate_candidates(struct egl_candidate **out)
{
    *out = nullptr;
    const char *client_exts = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    bool has_dev_enum = egl_has_ext(client_exts, str_lit("EGL_EXT_device_enumeration"))
                     || egl_has_ext(client_exts, str_lit("EGL_EXT_device_base"));
    if (!has_dev_enum) return 0;

    PFNEGLQUERYDEVICESEXTPROC query_devices =
        (PFNEGLQUERYDEVICESEXTPROC) eglGetProcAddress("eglQueryDevicesEXT");
    PFNEGLQUERYDEVICESTRINGEXTPROC query_str =
        (PFNEGLQUERYDEVICESTRINGEXTPROC) eglGetProcAddress("eglQueryDeviceStringEXT");
    PFNEGLQUERYDEVICEATTRIBEXTPROC query_attr =
        (PFNEGLQUERYDEVICEATTRIBEXTPROC) eglGetProcAddress("eglQueryDeviceAttribEXT");
    if (!query_devices) return 0;

    EGLint num_devices = 0;
    if (!query_devices(0, nullptr, &num_devices) || num_devices <= 0)
        return 0;

    EGLDeviceEXT *devices = mem_array_alloc_t(*devices, (size_t) num_devices);
    struct egl_candidate *cands = mem_array_alloc_t(*cands, (size_t) num_devices);
    if (!devices || !cands || !query_devices(num_devices, devices, &num_devices) || num_devices <= 0) {
        mem_free(devices);
        mem_free(cands);
        return 0;
    }

    for (EGLint i = 0; i < num_devices; ++i) {
        const char *dexts = query_str ? query_str(devices[i], EGL_EXTENSIONS) : nullptr;
        const char *rn = (query_str && egl_has_ext(dexts, str_lit("EGL_EXT_device_drm_render_node")))
            ? query_str(devices[i], EGL_DRM_RENDER_NODE_FILE_EXT)
            : nullptr;
        const char *dn = (query_str && egl_has_ext(dexts, str_lit("EGL_EXT_device_drm")))
            ? query_str(devices[i], EGL_DRM_DEVICE_FILE_EXT)
            : nullptr;
        cands[i] = (struct egl_candidate) {
            .dev = devices[i],
            .node = {
                .render = rn,
                .dev = dn,
                .chosen = (rn && rn[0]) ? rn : ((dn && dn[0]) ? dn : nullptr),
            },
            .kind = egl_classify_device(devices[i], dexts, rn, dn, query_attr),
        };
    }

    mem_free(devices);
    *out = cands;
    return num_devices;
}

// Acquire a windowless EGL display + OpenGL 4.5 Core context without touching
// X11 or Wayland. Enumerates EGL_EXT_device_enumeration first so multi-GPU
// hosts and explicit --gpu / drm_node preferences select deterministically
// before falling back to EGL_PLATFORM_SURFACELESS_MESA when permitted.
static bool egl_init_context(struct engine_headless_opts opts)
{
    const char *sw = getenv("LIBGL_ALWAYS_SOFTWARE");
    bool libgl_sw = sw && sw[0] && !str_eq(make_str_cstr(sw), str_lit("0"));
    enum engine_gpu_pref pref = opts.gpu;
    if (pref == engine_gpu_auto && libgl_sw)
        pref = engine_gpu_software;

    struct egl_candidate *cands = nullptr;
    EGLint num_devices = egl_enumerate_candidates(&cands);

    bool ok = false;
    if (!str_empty(opts.drm_node)) {
        bool matched = false;
        for (EGLint i = 0; i < num_devices; ++i) {
            if (!egl_node_matches(opts.drm_node, cands[i].node.render) &&
                !egl_node_matches(opts.drm_node, cands[i].node.dev))
            {
                continue;
            }
            matched = true;
            if (egl_try_device_candidate(cands[i].dev, cands[i].node.chosen)) {
                ok = true;
                break;
            }
        }
        if (!ok) {
            if (matched) errf("EGL device matching drm_node '%.*s' failed to initialize", str_fmt(opts.drm_node));
            else         errf("no EGL device matching drm_node '%.*s'", str_fmt(opts.drm_node));
        }
        mem_free(cands);
        return ok;
    }

    static constexpr enum egl_dev_kind auto_tiers[] = {
        egl_dev_discrete, egl_dev_integrated, egl_dev_unknown, egl_dev_software,
    };
    static constexpr enum egl_dev_kind discrete_tiers[] = {
        egl_dev_discrete,
    };
    static constexpr enum egl_dev_kind integrated_tiers[] = {
        egl_dev_integrated, egl_dev_unknown,
    };
    static constexpr enum egl_dev_kind software_tiers[] = {
        egl_dev_software,
    };

    const enum egl_dev_kind *tiers = auto_tiers;
    size_t tier_len = array_len(auto_tiers);
    bool allow_surfaceless = true;

    switch (pref)
    {
    case engine_gpu_auto: {
        tiers = auto_tiers;
        tier_len = array_len(auto_tiers);
        allow_surfaceless = true;
        break;
    }
    case engine_gpu_discrete: {
        tiers = discrete_tiers;
        tier_len = array_len(discrete_tiers);
        allow_surfaceless = false;
        break;
    }
    case engine_gpu_integrated: {
        tiers = integrated_tiers;
        tier_len = array_len(integrated_tiers);
        allow_surfaceless = false;
        break;
    }
    case engine_gpu_software: {
        tiers = software_tiers;
        tier_len = array_len(software_tiers);
        allow_surfaceless = libgl_sw;
        break;
    }
    default: { assert(false); break; }
    }

    for (size_t t = 0; t < tier_len && !ok; ++t) {
        for (EGLint i = 0; i < num_devices; ++i) {
            if (cands[i].kind != tiers[t]) continue;
            if (egl_try_device_candidate(cands[i].dev, cands[i].node.chosen)) {
                ok = true;
                break;
            }
        }
    }

    mem_free(cands);

    if (ok) return true;
    if (!allow_surfaceless) {
        err("no matching hardware EGL device available");
        return false;
    }
    return egl_try_display(egl_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY));
}

static void headless_close(void)
{
    strbuf_free(&engine.headless.drm_node);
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

    if (!egl_init_context(opts)) {
        err("failed to initialize headless EGL OpenGL 4.5 context");
        return false;
    }

    if (!gladLoadGL((GLADloadfunc) eglGetProcAddress)) {
        err("gladLoadGL failed in headless mode");
        headless_close();
        return false;
    }

    engine.gl.ready = true;
    perf_init();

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
        perf_close();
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
