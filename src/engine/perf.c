/* perf.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr size_t perf_gpu_ring_cap = 4;
constexpr uint16_t perf_gpu_queries_cap = 1024;
constexpr size_t perf_stack_cap = 16;

static void perf_rec_on_frame(const struct engine_perf_frame *f);
static void perf_rec_close(void);
static void perf_hw_init(void);
static void perf_hw_close(void);
static struct str perf_hw_drm_node(void);

struct perf_gpu_slot
{
    GLuint queries[perf_gpu_queries_cap];
    enum engine_perf_stage span_stage[perf_gpu_queries_cap];
    uint16_t q_len;
    uint64_t seq;
    bool alloc;
    bool pending;
};

struct perf_stack_entry
{
    enum engine_perf_stage stage;
    sys_ts t0;
    bool gpu;
    bool exclusive;
};

static struct
{
    enum engine_perf_src detailed_mask;
    bool in_frame;
    bool cur_has_gpu;
    uint64_t seq;
    sys_ts frame_t0;
    struct engine_perf_frame cur;
    struct
    {
        uint64_t seq;
        struct engine_perf_frame frames[engine_perf_hist_cap];
    } hist;

    struct
    {
        struct perf_stack_entry entries[perf_stack_cap];
        size_t len;
        uint8_t gpu_depth;
    } stack;

    struct
    {
        struct perf_gpu_slot ring[perf_gpu_ring_cap];
        size_t head;
        bool open;
    } gpu;

    struct
    {
        uint64_t bytes[engine_vram_len];
        uint64_t total_bytes;
        uint64_t peak_bytes;
        struct htable tex_map;
    } vram;

    struct
    {
        struct strbuf renderer;
        struct strbuf vendor;
        struct strbuf version;
        bool is_software;
        bool has_nvx_meminfo;
        bool has_ati_meminfo;
    } gl;
} perf = {0};


// -----------------------------------------------------------------------------
// gpu query ring helpers
// -----------------------------------------------------------------------------

static enum engine_perf_stage perf_active_gpu_stage(void)
{
    for (size_t i = perf.stack.len; i > 0; --i) {
        const struct perf_stack_entry *e = &perf.stack.entries[i - 1U];
        if (e->gpu) return e->stage;
    }
    return engine_perf_stage_len;
}

static bool perf_gpu_drain_slot(struct perf_gpu_slot *slot, bool blocking)
{
    if (!slot->pending) return true;
    if (!engine_has_gl() || slot->q_len < 2) {
        slot->pending = false;
        return true;
    }

    if (!blocking) {
        GLuint avail = 0;
        glGetQueryObjectuiv(
                slot->queries[slot->q_len - 1U], GL_QUERY_RESULT_AVAILABLE, &avail);
        if (!avail) return false;
    }

    uint64_t ts[perf_gpu_queries_cap] = {0};
    for (uint16_t i = 0; i < slot->q_len; ++i)
        glGetQueryObjectui64v(slot->queries[i], GL_QUERY_RESULT, &ts[i]);

    struct engine_perf_frame *f = &perf.hist.frames[slot->seq % engine_perf_hist_cap];
    if (f->seq == slot->seq) {
        uint64_t t_end = ts[slot->q_len - 1U];
        f->total.gpu_ns = (t_end >= ts[0]) ? (t_end - ts[0]) : 0ULL;
        for (uint16_t i = 1; i < slot->q_len; ++i) {
            enum engine_perf_stage st = slot->span_stage[i - 1U];
            if (st < engine_perf_stage_len && ts[i] >= ts[i - 1U])
                f->stage.gpu_ns[st] += ts[i] - ts[i - 1U];
        }
        f->gpu_ready = true;
        perf_rec_on_frame(f);
    }

    slot->pending = false;
    return true;
}

static void perf_gpu_drain(bool blocking)
{
    for (size_t k = 0; k < perf_gpu_ring_cap; ++k) {
        size_t ix = (perf.gpu.head + k) % perf_gpu_ring_cap;
        struct perf_gpu_slot *slot = &perf.gpu.ring[ix];
        if (!slot->pending) continue;
        (void) perf_gpu_drain_slot(slot, blocking);
    }
}


// -----------------------------------------------------------------------------
// lifecycle & frame hooks
// -----------------------------------------------------------------------------

static void perf_init(void)
{
    enum engine_perf_src saved_mask = perf.detailed_mask;
    perf = (typeof(perf)) { .detailed_mask = saved_mask };

    if (engine_has_gl()) {
        const char *ren = (const char *) glGetString(GL_RENDERER);
        const char *ven = (const char *) glGetString(GL_VENDOR);
        const char *ver = (const char *) glGetString(GL_VERSION);
        if (ren) strbuf_set_cstr(&perf.gl.renderer, ren);
        if (ven) strbuf_set_cstr(&perf.gl.vendor, ven);
        if (ver) strbuf_set_cstr(&perf.gl.version, ver);

        struct str ren_s = strbuf_str(&perf.gl.renderer);
        perf.gl.is_software = str_contains_ci(ren_s, str_lit("llvmpipe"))
                           || str_contains_ci(ren_s, str_lit("softpipe"))
                           || str_contains_ci(ren_s, str_lit("swrast"))
                           || str_contains_ci(ren_s, str_lit("lavapipe"));

        GLint num_ext = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &num_ext);
        for (GLint i = 0; i < num_ext; ++i) {
            const char *ext = (const char *) glGetStringi(GL_EXTENSIONS, (GLuint) i);
            if (!ext) continue;
            struct str es = make_str_cstr(ext);
            if (str_eq(es, str_lit("GL_NVX_gpu_memory_info")))
                perf.gl.has_nvx_meminfo = true;
            else if (str_eq(es, str_lit("GL_ATI_meminfo")))
                perf.gl.has_ati_meminfo = true;
        }
    }

    perf_hw_init();
}

static void perf_close(void)
{
    perf_rec_close();
    perf_hw_close();
    if (engine_has_gl()) {
        for (size_t i = 0; i < perf_gpu_ring_cap; ++i) {
            struct perf_gpu_slot *slot = &perf.gpu.ring[i];
            if (slot->alloc)
                glDeleteQueries(perf_gpu_queries_cap, slot->queries);
        }
    }

    htable_free(&perf.vram.tex_map);
    strbuf_free(&perf.gl.renderer);
    strbuf_free(&perf.gl.vendor);
    strbuf_free(&perf.gl.version);
    perf = (typeof(perf)) {0};
}

static void perf_frame_begin(void)
{
    engine_perf_poll_gpu();

    perf.seq++;
    perf.cur = (struct engine_perf_frame) {
        .seq = perf.seq,
        .detailed = perf.detailed_mask != 0,
    };
    perf.stack.len = 0;
    perf.stack.gpu_depth = 0;
    perf.cur_has_gpu = false;
    perf.gpu.open = false;
    perf.frame_t0 = sys_now();
    perf.in_frame = true;
}

static void perf_gpu_begin(void)
{
    if (!engine_has_gl() || !perf.in_frame || perf.gpu.open) return;

    struct perf_gpu_slot *slot = &perf.gpu.ring[perf.gpu.head];
    if (slot->pending)
        (void) perf_gpu_drain_slot(slot, true);

    if (!slot->alloc) {
        glGenQueries(perf_gpu_queries_cap, slot->queries);
        slot->alloc = true;
    }

    glQueryCounter(slot->queries[0], GL_TIMESTAMP);
    slot->q_len = 1;
    slot->seq = perf.cur.seq;
    perf.cur_has_gpu = true;
    perf.gpu.open = true;
}

static void perf_gpu_end(void)
{
    if (!perf.gpu.open) return;

    struct perf_gpu_slot *slot = &perf.gpu.ring[perf.gpu.head];
    assert(slot->q_len >= 1 && slot->q_len < perf_gpu_queries_cap);

    glQueryCounter(slot->queries[slot->q_len], GL_TIMESTAMP);
    slot->span_stage[slot->q_len - 1U] = perf_active_gpu_stage();
    slot->q_len++;
    slot->pending = true;

    perf.gpu.head = (perf.gpu.head + 1U) % perf_gpu_ring_cap;
    perf.gpu.open = false;
}

static void perf_record_swap(uint64_t swap_ns)
{
    if (!perf.in_frame) return;
    perf.cur.total.swap_ns += swap_ns;
}

static void perf_frame_end(void)
{
    if (!perf.in_frame) return;
    assert(perf.stack.len == 0);
    assert(perf.stack.gpu_depth == 0);
    assert(!perf.gpu.open);

    sys_ts now = sys_now();
    uint64_t elapsed = (now >= perf.frame_t0) ? (now - perf.frame_t0) : 0ULL;
    perf.cur.total.cpu_ns = (elapsed > perf.cur.total.swap_ns)
        ? (elapsed - perf.cur.total.swap_ns) : 0ULL;

    if (!engine_has_gl() || !perf.cur_has_gpu)
        perf.cur.gpu_ready = true;

    perf.hist.frames[perf.cur.seq % engine_perf_hist_cap] = perf.cur;
    perf.hist.seq = perf.cur.seq;
    perf.in_frame = false;
    if (perf.cur.gpu_ready)
        perf_rec_on_frame(&perf.hist.frames[perf.cur.seq % engine_perf_hist_cap]);
}


// -----------------------------------------------------------------------------
// vram & render counters
// -----------------------------------------------------------------------------

static void perf_vram_add(enum engine_vram_cat cat, uint64_t bytes)
{
    assert(cat < engine_vram_len);
    if (!bytes) return;
    perf.vram.bytes[cat] += bytes;
    perf.vram.total_bytes += bytes;
    if (perf.vram.total_bytes > perf.vram.peak_bytes)
        perf.vram.peak_bytes = perf.vram.total_bytes;
}

static void perf_vram_sub(enum engine_vram_cat cat, uint64_t bytes)
{
    assert(cat < engine_vram_len);
    assert(perf.vram.bytes[cat] >= bytes);
    assert(perf.vram.total_bytes >= bytes);
    if (!bytes) return;
    perf.vram.bytes[cat] -= bytes;
    perf.vram.total_bytes -= bytes;
}

static void perf_vram_tex_add(
        GLuint tex, enum engine_vram_cat cat, uint64_t bytes)
{
    if (!engine_has_gl() || tex == 0) return;
    assert(cat < engine_vram_len);
    constexpr uint64_t bytes_mask = (1ULL << 56) - 1ULL;
    assert(bytes <= bytes_mask);

    struct htable_ret old = htable_del(&perf.vram.tex_map, (uint64_t) tex);
    if (old.ok) {
        enum engine_vram_cat old_cat = (enum engine_vram_cat) (old.value >> 56);
        uint64_t old_bytes = old.value & bytes_mask;
        perf_vram_sub(old_cat, old_bytes);
    }

    uint64_t packed = ((uint64_t) cat << 56) | (bytes & bytes_mask);
    struct htable_ret pr = htable_put(&perf.vram.tex_map, (uint64_t) tex, packed);
    assert(pr.ok);
    perf_vram_add(cat, bytes);
}

static void perf_vram_tex_del(GLuint tex)
{
    if (!engine_has_gl() || tex == 0) return;

    struct htable_ret r = htable_del(&perf.vram.tex_map, (uint64_t) tex);
    if (!r.ok) return;

    constexpr uint64_t bytes_mask = (1ULL << 56) - 1ULL;
    enum engine_vram_cat cat = (enum engine_vram_cat) (r.value >> 56);
    uint64_t bytes = r.value & bytes_mask;
    perf_vram_sub(cat, bytes);
}

static void perf_count_render_draw(uint32_t draws, uint32_t quads, uint32_t tris)
{
    if (!perf.in_frame) return;
    perf.cur.counts.render.draws += draws;
    perf.cur.counts.render.quads += quads;
    perf.cur.counts.render.tris += tris;
}


// -----------------------------------------------------------------------------
// public api
// -----------------------------------------------------------------------------

void engine_perf_set_detailed(enum engine_perf_src src, bool enabled)
{
    if (enabled) perf.detailed_mask |= src;
    else perf.detailed_mask &= (enum engine_perf_src) ~(uint8_t) src;
}

bool engine_perf_detailed(void)
{
    return perf.detailed_mask != 0;
}

void engine_perf_reset_peaks(void)
{
    perf.vram.peak_bytes = perf.vram.total_bytes;
}

struct engine_perf_scope_guard engine_perf_scope_begin(
        enum engine_perf_stage stage, bool gpu_timer, bool exclusive)
{
    assert(stage < engine_perf_stage_len);
    if (!perf.in_frame || !perf.cur.detailed)
        return (struct engine_perf_scope_guard) {0};
    if (perf.stack.len > 0 && perf.stack.entries[perf.stack.len - 1U].exclusive)
        return (struct engine_perf_scope_guard) {0};
    assert(perf.stack.len < perf_stack_cap);

    sys_ts now = sys_now();
    if (perf.stack.len > 0) {
        const struct perf_stack_entry *top = &perf.stack.entries[perf.stack.len - 1U];
        if (now >= top->t0)
            perf.cur.stage.cpu_ns[top->stage] += now - top->t0;
    }

    bool gpu_active = false;
    if (gpu_timer && perf.gpu.open) {
        struct perf_gpu_slot *slot = &perf.gpu.ring[perf.gpu.head];
        // Reserve 1 begin + 1 end + gpu_depth open ancestor ends + 1 perf_gpu_end().
        if (slot->q_len + (uint16_t) perf.stack.gpu_depth + 3U <= perf_gpu_queries_cap) {
            enum engine_perf_stage prev_gpu = perf_active_gpu_stage();
            glQueryCounter(slot->queries[slot->q_len], GL_TIMESTAMP);
            slot->span_stage[slot->q_len - 1U] = prev_gpu;
            slot->q_len++;
            perf.stack.gpu_depth++;
            gpu_active = true;
        }
    }

    uint8_t prev_depth = (uint8_t) perf.stack.len;
    perf.stack.entries[perf.stack.len++] = (struct perf_stack_entry) {
        .stage = stage,
        .t0 = now,
        .gpu = gpu_active,
        .exclusive = exclusive,
    };

    return (struct engine_perf_scope_guard) {
        .prev_depth = prev_depth,
        .active = true,
    };
}

void engine_perf_scope_end(struct engine_perf_scope_guard *g)
{
    if (!g || !g->active) return;
    g->active = false;
    assert(perf.in_frame && perf.stack.len > 0);
    assert(perf.stack.len == (size_t) g->prev_depth + 1U);

    sys_ts now = sys_now();
    struct perf_stack_entry top = perf.stack.entries[perf.stack.len - 1U];
    if (now >= top.t0)
        perf.cur.stage.cpu_ns[top.stage] += now - top.t0;

    if (top.gpu) {
        assert(perf.stack.gpu_depth > 0);
        perf.stack.gpu_depth--;
        if (perf.gpu.open) {
            struct perf_gpu_slot *slot = &perf.gpu.ring[perf.gpu.head];
            assert(slot->q_len < perf_gpu_queries_cap - 1U);
            glQueryCounter(slot->queries[slot->q_len], GL_TIMESTAMP);
            slot->span_stage[slot->q_len - 1U] = top.stage;
            slot->q_len++;
        }
    }

    perf.stack.len--;
    if (perf.stack.len > 0)
        perf.stack.entries[perf.stack.len - 1U].t0 = now;
}

void engine_perf_count_mesh_cache(bool hit)
{
    if (!perf.in_frame) return;
    if (hit) perf.cur.counts.cache.mesh_hits++;
    else perf.cur.counts.cache.mesh_misses++;
}

void engine_perf_count_brush_upload(uint32_t chunks)
{
    if (!perf.in_frame) return;
    perf.cur.counts.cache.brush_uploads += chunks;
}

void engine_perf_count_light_domain(enum engine_perf_light_bits bits)
{
    if (!perf.in_frame) return;
    perf.cur.counts.light.dirty |= bits;
}

void engine_perf_count_light_scene(
        uint32_t walls, uint32_t wall_idx, uint32_t statics, uint32_t dyns)
{
    if (!perf.in_frame) return;
    perf.cur.counts.light.walls = walls;
    perf.cur.counts.light.wall_idx = wall_idx;
    perf.cur.counts.light.statics = statics;
    perf.cur.counts.light.dyns = dyns;
}

void engine_perf_count_light_quality(float scale, bool draft)
{
    if (!perf.in_frame) return;
    perf.cur.counts.light.scale = scale;
    perf.cur.counts.light.draft = draft;
}

uint64_t engine_perf_cur_seq(void)
{
    return perf.seq;
}

void engine_perf_poll_gpu(void)
{
    perf_gpu_drain(false);
}

void engine_perf_flush(void)
{
    perf_gpu_drain(true);
}

const struct engine_perf_frame *engine_perf_latest_ready(void)
{
    if (!perf.hist.seq) return nullptr;
    size_t count = (size_t) locus_min(perf.hist.seq, (uint64_t) engine_perf_hist_cap);
    for (size_t i = 0; i < count; ++i) {
        uint64_t s = perf.hist.seq - i;
        const struct engine_perf_frame *f = &perf.hist.frames[s % engine_perf_hist_cap];
        if (f->seq == s && f->gpu_ready) return f;
    }
    return nullptr;
}

size_t engine_perf_history(
        const struct engine_perf_frame **out, size_t cap, bool only_ready)
{
    if (!perf.hist.seq || (out ? !cap : cap != 0)) return 0;

    size_t avail = (size_t) locus_min(perf.hist.seq, (uint64_t) engine_perf_hist_cap);
    size_t n = 0;
    for (size_t i = 0; i < avail && (!out || n < cap); ++i) {
        uint64_t s = perf.hist.seq - i;
        const struct engine_perf_frame *f = &perf.hist.frames[s % engine_perf_hist_cap];
        if (f->seq != s) continue;
        if (only_ready && !f->gpu_ready) continue;
        if (out) out[n] = f;
        n++;
    }

    if (out && n > 1) {
        for (size_t l = 0, r = n - 1U; l < r; ++l, --r) {
            const struct engine_perf_frame *tmp = out[l];
            out[l] = out[r];
            out[r] = tmp;
        }
    }
    return n;
}

struct engine_vram_stats engine_vram_snapshot(bool query_driver)
{
    struct engine_vram_stats st = {
        .total_bytes = perf.vram.total_bytes,
        .peak_bytes = perf.vram.peak_bytes,
    };
    memcpy(st.bytes, perf.vram.bytes, sizeof(st.bytes));

    if (query_driver && engine_has_gl()) {
        if (perf.gl.has_nvx_meminfo) {
            constexpr GLenum nvx_dedicated = 0x9047;
            constexpr GLenum nvx_avail = 0x9049;
            GLint total_kb = 0, free_kb = 0;
            glGetIntegerv(nvx_dedicated, &total_kb);
            glGetIntegerv(nvx_avail, &free_kb);
            st.driver.source = engine_vram_driver_nvx;
            st.driver.total_bytes = (total_kb > 0) ? (uint64_t) total_kb * 1024ULL : 0ULL;
            st.driver.free_bytes = (free_kb > 0) ? (uint64_t) free_kb * 1024ULL : 0ULL;
        }
        else if (perf.gl.has_ati_meminfo) {
            constexpr GLenum ati_tex_free = 0x87FC;
            GLint v[4] = {0};
            glGetIntegerv(ati_tex_free, v);
            st.driver.source = engine_vram_driver_ati;
            st.driver.total_bytes = 0ULL;
            st.driver.free_bytes = (v[0] > 0) ? (uint64_t) v[0] * 1024ULL : 0ULL;
        }
    }

    return st;
}

struct engine_gl_info engine_gl_info(void)
{
    if (!engine_has_gl()) return (struct engine_gl_info) {0};
    struct str drm = engine_headless_drm_node();
    if (!drm.len) drm = perf_hw_drm_node();
    return (struct engine_gl_info) {
        .renderer = strbuf_str(&perf.gl.renderer),
        .vendor = strbuf_str(&perf.gl.vendor),
        .version = strbuf_str(&perf.gl.version),
        .drm_node = drm,
        .is_software = perf.gl.is_software,
    };
}

struct str engine_perf_stage_name(enum engine_perf_stage stage)
{
    switch (stage)
    {
    case engine_perf_stage_events_ui:     { return str_lit("events_ui"); }
    case engine_perf_stage_mesh_cache:    { return str_lit("mesh_cache"); }
    case engine_perf_stage_brush_upload:  { return str_lit("brush_upload"); }
    case engine_perf_stage_albedo:        { return str_lit("albedo"); }
    case engine_perf_stage_light_heights: { return str_lit("light_heights"); }
    case engine_perf_stage_light_ao:      { return str_lit("light_ao"); }
    case engine_perf_stage_light_accum:   { return str_lit("light_accum"); }
    case engine_perf_stage_light_denoise: { return str_lit("light_denoise"); }
    case engine_perf_stage_blur_below:    { return str_lit("blur_below"); }
    case engine_perf_stage_canvas_flush:  { return str_lit("canvas_flush"); }
    default:                              { return str_lit("?"); }
    }
}

struct str engine_vram_cat_name(enum engine_vram_cat cat)
{
    switch (cat)
    {
    case engine_vram_other:         { return str_lit("other"); }
    case engine_vram_assets_lru:    { return str_lit("assets_lru"); }
    case engine_vram_lighting_rts:  { return str_lit("lighting_rts"); }
    case engine_vram_brush_atlas:   { return str_lit("brush_atlas"); }
    case engine_vram_offscreen_fbos:{ return str_lit("offscreen_fbos"); }
    case engine_vram_fonts_icons:   { return str_lit("fonts_icons"); }
    case engine_vram_gpu_buffers:   { return str_lit("gpu_buffers"); }
    default:                        { return str_lit("?"); }
    }
}

struct str engine_vram_driver_str(enum engine_vram_driver driver)
{
    switch (driver)
    {
    case engine_vram_driver_nil: { return str_lit("nil"); }
    case engine_vram_driver_nvx: { return str_lit("NVX_gpu_memory_info"); }
    case engine_vram_driver_ati: { return str_lit("ATI_meminfo"); }
    default:                     { return str_lit("?"); }
    }
}
