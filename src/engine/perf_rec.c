/* perf_rec.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr size_t perf_rec_frame_cap = 36000; // 10 min at 60 FPS

typedef arr(struct engine_perf_frame) perf_rec_frame_arr;

static struct
{
    struct
    {
        struct { int ctl, ack; } fd;
        bool open;
        bool enabled;
    } ctl;

    struct
    {
        bool active;
        struct { uint64_t seq; sys_ts ts; } start;
        size_t dropped;
        perf_rec_frame_arr frames;
        struct strbuf default_out;
    } rec;
} perf_rec = {
    .ctl = { .fd = { .ctl = -1, .ack = -1 } },
};


// -----------------------------------------------------------------------------
// linux perf fifo control
// -----------------------------------------------------------------------------

static bool perf_ctl_write_all(int fd, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += (size_t) n;
    }
    return true;
}

static bool perf_ctl_read_ack(int fd)
{
    char buf[64] = {0};
    size_t len = 0;
    while (len + 1U < sizeof(buf)) {
        char ch = 0;
        ssize_t n = read(fd, &ch, 1);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) break;
        // Linux perf's evlist__ctlfd_ack writes sizeof("ack\n") including NUL.
        if (ch == '\0') continue;
        buf[len++] = ch;
        if (ch == '\n') break;
    }
    return len >= 3 && strncmp(buf, "ack", 3) == 0;
}

bool engine_perf_ctl_open(struct str ctl_path, struct str ack_path)
{
    engine_perf_ctl_close();
    if (str_empty(ctl_path) || str_empty(ack_path)) return true;

    signal(SIGPIPE, SIG_IGN);

    locus_cleanup(strbuf_free) struct strbuf ctl_p = {0};
    locus_cleanup(strbuf_free) struct strbuf ack_p = {0};
    strbuf_set(&ctl_p, ctl_path);
    strbuf_set(&ack_p, ack_path);

    int ctl_fd = open(strbuf_cstr(&ctl_p), O_WRONLY);
    if (ctl_fd < 0) {
        errf_errno("unable to open perf ctl fifo '%s'", strbuf_cstr(&ctl_p));
        return false;
    }
    int ack_fd = open(strbuf_cstr(&ack_p), O_RDONLY);
    if (ack_fd < 0) {
        errf_errno("unable to open perf ack fifo '%s'", strbuf_cstr(&ack_p));
        close(ctl_fd);
        return false;
    }

    perf_rec.ctl.fd.ctl = ctl_fd;
    perf_rec.ctl.fd.ack = ack_fd;
    perf_rec.ctl.open = true;
    perf_rec.ctl.enabled = false;
    return true;
}

void engine_perf_ctl_close(void)
{
    if (perf_rec.ctl.open && perf_rec.ctl.enabled) {
        (void) perf_ctl_write_all(perf_rec.ctl.fd.ctl, "disable\n", 8);
        (void) perf_ctl_read_ack(perf_rec.ctl.fd.ack);
        perf_rec.ctl.enabled = false;
    }
    if (perf_rec.ctl.fd.ctl >= 0) {
        close(perf_rec.ctl.fd.ctl);
        perf_rec.ctl.fd.ctl = -1;
    }
    if (perf_rec.ctl.fd.ack >= 0) {
        close(perf_rec.ctl.fd.ack);
        perf_rec.ctl.fd.ack = -1;
    }
    perf_rec.ctl.open = false;
}

bool engine_perf_ctl_connected(void)
{
    return perf_rec.ctl.open;
}

bool engine_perf_ctl_set(bool enable)
{
    if (!perf_rec.ctl.open || perf_rec.ctl.enabled == enable) return true;

    const char *cmd = enable ? "enable\n" : "disable\n";
    size_t cmd_len = enable ? 7U : 8U;
    if (!perf_ctl_write_all(perf_rec.ctl.fd.ctl, cmd, cmd_len)) {
        errf_errno("failed writing %s to perf ctl fifo", enable ? "enable" : "disable");
        return false;
    }
    if (!perf_ctl_read_ack(perf_rec.ctl.fd.ack)) {
        errf("failed reading ack for %s from perf ack fifo", enable ? "enable" : "disable");
        return false;
    }
    perf_rec.ctl.enabled = enable;
    return true;
}


// -----------------------------------------------------------------------------
// stats & json export helpers
// -----------------------------------------------------------------------------

static int perf_rec_cmp_u64(const void *a, const void *b)
{
    uint64_t va = *(const uint64_t *) a;
    uint64_t vb = *(const uint64_t *) b;
    return (va > vb) - (va < vb);
}

static struct engine_perf_rec_stats perf_rec_calc_stats(uint64_t *vals, size_t n)
{
    if (!n) return (struct engine_perf_rec_stats) {0};
    qsort(vals, n, sizeof(*vals), perf_rec_cmp_u64);

    uint64_t med = (n & 1U)
        ? vals[n / 2U]
        : (vals[(n / 2U) - 1U] + vals[n / 2U]) / 2ULL;
    size_t p95_ix = (size_t) ((95ULL * (uint64_t) (n - 1U)) / 100ULL);
    return (struct engine_perf_rec_stats) {
        .med_ms = (double) med / 1e6,
        .p95_ms = (double) vals[p95_ix] / 1e6,
        .max_ms = (double) vals[n - 1U] / 1e6,
    };
}

static void perf_rec_compute_summary(
        const struct engine_perf_frame *frames, size_t n,
        size_t dropped, double duration_ms,
        struct engine_perf_rec_summary *out)
{
    *out = (struct engine_perf_rec_summary) {
        .frames = n,
        .dropped = dropped,
        .duration_ms = duration_ms,
    };
    if (!n) return;

    uint64_t *buf = mem_array_alloc_t(uint64_t, n);
    double sum_draws = 0.0, sum_quads = 0.0, sum_tris = 0.0;

    for (size_t i = 0; i < n; ++i) {
        buf[i] = frames[i].total.cpu_ns;
        sum_draws += (double) frames[i].counts.render.draws;
        sum_quads += (double) frames[i].counts.render.quads;
        sum_tris += (double) frames[i].counts.render.tris;
        out->light_dirty |= frames[i].counts.light.dirty;
    }
    out->cpu = perf_rec_calc_stats(buf, n);
    out->render_avg.draws = sum_draws / (double) n;
    out->render_avg.quads = sum_quads / (double) n;
    out->render_avg.tris = sum_tris / (double) n;

    for (size_t i = 0; i < n; ++i) buf[i] = frames[i].total.gpu_ns;
    out->gpu = perf_rec_calc_stats(buf, n);

    for (size_t i = 0; i < n; ++i) buf[i] = frames[i].total.swap_ns;
    out->swap = perf_rec_calc_stats(buf, n);

    for (size_t s = 0; s < engine_perf_stage_len; ++s) {
        for (size_t i = 0; i < n; ++i) buf[i] = frames[i].stage.cpu_ns[s];
        out->stage.cpu[s] = perf_rec_calc_stats(buf, n);
        for (size_t i = 0; i < n; ++i) buf[i] = frames[i].stage.gpu_ns[s];
        out->stage.gpu[s] = perf_rec_calc_stats(buf, n);
    }

    mem_free(buf);
}

static void perf_rec_write_stats(
        struct json_writer *jw, const char *key, struct engine_perf_rec_stats st)
{
    json_w_field_obj_open(jw, key);
    json_w_field_f64(jw, "median", st.med_ms);
    json_w_field_f64(jw, "p95", st.p95_ms);
    json_w_field_f64(jw, "max", st.max_ms);
    json_w_obj_close(jw);
}

static void perf_rec_write_frame(
        struct json_writer *jw, const struct engine_perf_frame *f)
{
    json_w_obj_open(jw);
    json_w_field_u64(jw, "seq", f->seq);
    json_w_field_f64(jw, "cpu_ms", (double) f->total.cpu_ns / 1e6);
    json_w_field_f64(jw, "gpu_ms", (double) f->total.gpu_ns / 1e6);
    json_w_field_f64(jw, "swap_ms", (double) f->total.swap_ns / 1e6);
    json_w_field_u64(jw, "draws", f->counts.render.draws);
    json_w_field_u64(jw, "quads", f->counts.render.quads);
    json_w_field_u64(jw, "tris", f->counts.render.tris);
    json_w_field_u64(jw, "walls", f->counts.light.walls);
    json_w_field_u64(jw, "wall_idx", f->counts.light.wall_idx);
    json_w_field_u64(jw, "statics", f->counts.light.statics);
    json_w_field_u64(jw, "dyns", f->counts.light.dyns);
    json_w_field_u64(jw, "dirty", (uint64_t) f->counts.light.dirty);

    json_w_field_arr_open(jw, "stages_cpu_ms");
    for (size_t s = 0; s < engine_perf_stage_len; ++s)
        json_w_f64(jw, (double) f->stage.cpu_ns[s] / 1e6);
    json_w_arr_close(jw);

    json_w_field_arr_open(jw, "stages_gpu_ms");
    for (size_t s = 0; s < engine_perf_stage_len; ++s)
        json_w_f64(jw, (double) f->stage.gpu_ns[s] / 1e6);
    json_w_arr_close(jw);
    json_w_obj_close(jw);
}

static void perf_rec_format_json(
        const struct engine_perf_rec_summary *sum,
        const struct engine_perf_frame *frames, size_t n,
        struct strbuf *out)
{
    struct engine_gl_info gl = engine_gl_info();
    struct engine_vram_stats vram = engine_vram_snapshot(true);

    char ts_buf[32] = {0};
    time_t now = time(nullptr);
    struct tm utc = {0};
    if (gmtime_r(&now, &utc))
        strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%dT%H:%M:%SZ", &utc);

    struct json_writer jw = {0};
    json_writer_init(&jw, out, false);
    json_w_obj_open(&jw);
    json_w_field_u64(&jw, "version", 1);
    json_w_field_cstr(&jw, "kind", "live");
    json_w_field_cstr(&jw, "timestamp", ts_buf);
    json_w_field_bool(&jw, "perf_ctl", perf_rec.ctl.open);
    json_w_field_f64(&jw, "duration_ms", sum->duration_ms);
    json_w_field_u64(&jw, "frames_count", (uint64_t) sum->frames);
    json_w_field_u64(&jw, "dropped_frames", (uint64_t) sum->dropped);

    json_w_field_obj_open(&jw, "gl");
    json_w_field_str(&jw, "renderer", gl.renderer);
    json_w_field_str(&jw, "vendor", gl.vendor);
    json_w_field_str(&jw, "version", gl.version);
    json_w_field_str(&jw, "drm_node", gl.drm_node);
    json_w_field_bool(&jw, "software", gl.is_software);
    json_w_obj_close(&jw);

    json_w_field_obj_open(&jw, "summary");
    perf_rec_write_stats(&jw, "cpu_ms", sum->cpu);
    perf_rec_write_stats(&jw, "gpu_ms", sum->gpu);
    perf_rec_write_stats(&jw, "swap_ms", sum->swap);
    json_w_field_f64(&jw, "draws_avg", sum->render_avg.draws);
    json_w_field_f64(&jw, "quads_avg", sum->render_avg.quads);
    json_w_field_f64(&jw, "tris_avg", sum->render_avg.tris);
    json_w_field_u64(&jw, "light_dirty_mask", (uint64_t) sum->light_dirty);

    json_w_field_obj_open(&jw, "stages");
    for (size_t s = 0; s < engine_perf_stage_len; ++s) {
        struct str name = engine_perf_stage_name((enum engine_perf_stage) s);
        json_w_key(&jw, name);
        json_w_obj_open(&jw);
        json_w_field_f64(&jw, "cpu_med_ms", sum->stage.cpu[s].med_ms);
        json_w_field_f64(&jw, "cpu_p95_ms", sum->stage.cpu[s].p95_ms);
        json_w_field_f64(&jw, "cpu_max_ms", sum->stage.cpu[s].max_ms);
        json_w_field_f64(&jw, "gpu_med_ms", sum->stage.gpu[s].med_ms);
        json_w_field_f64(&jw, "gpu_p95_ms", sum->stage.gpu[s].p95_ms);
        json_w_field_f64(&jw, "gpu_max_ms", sum->stage.gpu[s].max_ms);
        json_w_obj_close(&jw);
    }
    json_w_obj_close(&jw);
    json_w_obj_close(&jw);

    json_w_field_obj_open(&jw, "vram");
    json_w_field_u64(&jw, "total_bytes", vram.total_bytes);
    json_w_field_u64(&jw, "peak_bytes", vram.peak_bytes);
    json_w_field_obj_open(&jw, "cats");
    for (size_t c = 0; c < engine_vram_len; ++c) {
        json_w_key(&jw, engine_vram_cat_name((enum engine_vram_cat) c));
        json_w_u64(&jw, vram.bytes[c]);
    }
    json_w_obj_close(&jw);
    if (vram.driver.source != engine_vram_driver_nil) {
        json_w_field_obj_open(&jw, "driver");
        json_w_field_str(&jw, "source", engine_vram_driver_str(vram.driver.source));
        json_w_field_u64(&jw, "free_bytes", vram.driver.free_bytes);
        json_w_field_u64(&jw, "total_bytes", vram.driver.total_bytes);
        json_w_obj_close(&jw);
    }
    json_w_obj_close(&jw);

    json_w_field_arr_open(&jw, "frames");
    for (size_t i = 0; i < n; ++i)
        perf_rec_write_frame(&jw, &frames[i]);
    json_w_arr_close(&jw);
    json_w_obj_close(&jw);
    strbuf_push(out, '\n');
}


// -----------------------------------------------------------------------------
// recording hooks & public api
// -----------------------------------------------------------------------------

static void perf_rec_on_frame(const struct engine_perf_frame *f)
{
    if (!perf_rec.rec.active || !f || f->seq < perf_rec.rec.start.seq) return;
    if (perf_rec.rec.frames.len >= perf_rec_frame_cap) {
        perf_rec.rec.dropped++;
        return;
    }
    arr_push(&perf_rec.rec.frames, *f);
}

static void perf_rec_close(void)
{
    if (perf_rec.rec.active)
        (void) engine_perf_rec_stop(str_nil(), nullptr, nullptr);
    arr_free(&perf_rec.rec.frames);
    perf_rec.rec.dropped = 0;
    perf_rec.rec.start.seq = 0;
    perf_rec.rec.start.ts = 0;
}

void engine_perf_rec_set_out(struct str path)
{
    if (str_empty(path)) strbuf_clear(&perf_rec.rec.default_out);
    else strbuf_set(&perf_rec.rec.default_out, path);
}

bool engine_perf_rec_active(void)
{
    return perf_rec.rec.active;
}

size_t engine_perf_rec_len(void)
{
    return perf_rec.rec.frames.len;
}

bool engine_perf_rec_start(void)
{
    if (perf_rec.rec.active) return true;

    arr_clear(&perf_rec.rec.frames);
    perf_rec.rec.dropped = 0;
    perf_rec.rec.start.seq = perf.seq + 1ULL;
    perf_rec.rec.start.ts = sys_now();

    engine_perf_set_detailed(engine_perf_src_rec, true);
    if (!engine_perf_ctl_set(true)) {
        engine_perf_set_detailed(engine_perf_src_rec, false);
        return false;
    }

    perf_rec.rec.active = true;
    return true;
}

bool engine_perf_rec_stop(
        struct str out_path,
        struct engine_perf_rec_summary *out_summary,
        struct strbuf *out_written)
{
    if (!perf_rec.rec.active) return false;

    bool ctl_ok = engine_perf_ctl_set(false);
    engine_perf_flush();
    perf_rec.rec.active = false;
    engine_perf_set_detailed(engine_perf_src_rec, false);

    sys_ts now = sys_now();
    double dur_ms = (now >= perf_rec.rec.start.ts)
        ? (double) (now - perf_rec.rec.start.ts) / 1e6 : 0.0;

    struct engine_perf_rec_summary sum = {0};
    perf_rec_compute_summary(
            perf_rec.rec.frames.v, perf_rec.rec.frames.len,
            perf_rec.rec.dropped, dur_ms, &sum);
    if (out_summary) *out_summary = sum;

    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    if (!str_empty(out_path)) {
        strbuf_set(&dst, out_path);
    }
    else if (perf_rec.rec.default_out.len > 0) {
        strbuf_set(&dst, strbuf_str(&perf_rec.rec.default_out));
    }
    else {
        char fname[64] = {0};
        time_t t = time(nullptr);
        struct tm utc = {0};
        if (gmtime_r(&t, &utc))
            strftime(fname, sizeof(fname), ".bench/live/live_%Y%m%d_%H%M%S.json", &utc);
        else
            snprintf(fname, sizeof(fname), ".bench/live/live_capture.json");
        strbuf_set_cstr(&dst, fname);
    }

    struct str dst_s = strbuf_str(&dst);
    struct str parent = path_parent(dst_s);
    if (!str_empty(parent) && !dir_create_all(parent)) {
        errf_errno("unable to create perf telemetry dir '%.*s'", str_fmt(parent));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf json = {0};
    perf_rec_format_json(&sum, perf_rec.rec.frames.v, perf_rec.rec.frames.len, &json);
    struct str json_s = strbuf_str(&json);
    if (!file_write_atomic(dst_s, json_s.str, json_s.len, false)) {
        errf_errno("unable to write perf telemetry '%.*s'", str_fmt(dst_s));
        return false;
    }

    if (out_written) strbuf_set(out_written, dst_s);
    return ctl_ok;
}
