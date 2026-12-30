/* perf_hw.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & probe types
// -----------------------------------------------------------------------------

constexpr size_t perf_hw_sysfs_max_bytes = 65536;
constexpr size_t perf_hw_short_name_max = 28;
constexpr uint64_t perf_hw_gib = (1ULL << 30);

struct perf_hw_probe
{
    bool has_gl;
    struct str renderer;
    struct str vendor;
    struct { struct str vendor, bdf; } pci;
    struct { uint64_t vram_bytes, gtt_bytes; } sysfs;
    struct { uint64_t total_bytes, free_bytes; } driver;
    uint64_t sys_ram_bytes;
    uint32_t max_tex_px;
};

struct perf_hw_result
{
    enum engine_gpu_tier tier;
    uint64_t dedicated_vram_bytes;
    uint64_t gtt_bytes;
    uint64_t sys_ram_bytes;
    uint32_t auto_cache_mb;
    uint32_t max_tex_px;
    bool is_software;
    bool is_integrated;
};

static struct
{
    struct strbuf short_name;
    struct strbuf drm_node;
    struct engine_gpu_profile pub;
} perf_hw = {0};


// -----------------------------------------------------------------------------
// string matching & short_name formatting
// -----------------------------------------------------------------------------

static bool perf_hw_match_any(struct str hay, const struct str *needles, size_t n)
{
    if (!hay.len) return false;
    for (size_t i = 0; i < n; ++i) {
        if (str_contains_ci(hay, needles[i])) return true;
    }
    return false;
}

static void perf_hw_strip_token_ci(struct strbuf *buf, struct str tok)
{
    if (!buf->len || !tok.len || buf->len < tok.len) return;

    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    struct str s = strbuf_str(buf);
    size_t i = 0;
    while (i + tok.len <= s.len) {
        if (str_eq_ci(make_str(s.str + i, tok.len), tok)) {
            i += tok.len;
            continue;
        }
        strbuf_push(&tmp, s.str[i++]);
    }
    while (i < s.len) strbuf_push(&tmp, s.str[i++]);
    strbuf_set(buf, strbuf_str(&tmp));
}

static void perf_hw_collapse_spaces(struct strbuf *buf)
{
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    struct str s = str_trim(strbuf_str(buf));
    bool prev_space = false;
    for (size_t i = 0; i < s.len; ++i) {
        char ch = s.str[i];
        bool sp = (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r');
        if (sp) {
            if (!prev_space) strbuf_push(&tmp, ' ');
            prev_space = true;
            continue;
        }
        prev_space = false;
        strbuf_push(&tmp, ch);
    }
    strbuf_set(buf, str_trim(strbuf_str(&tmp)));
}

static void perf_hw_format_short_name(
        struct str renderer, struct str vendor, struct strbuf *out)
{
    strbuf_clear(out);
    struct str raw = str_trim(renderer);
    if (!raw.len) raw = str_trim(vendor);
    if (!raw.len) return;

    strbuf_set(out, raw);

    // Strip NVIDIA/driver slash tags like "/PCIe/SSE2".
    struct str s = strbuf_str(out);
    const char *slash = nullptr;
    for (size_t i = 0; i < s.len; ++i) {
        if (s.str[i] == '/') { slash = s.str + i; break; }
    }
    if (slash) {
        struct str tail = make_str(slash, s.len - (size_t) (slash - s.str));
        if (str_contains_ci(tail, str_lit("pcie")) ||
            str_contains_ci(tail, str_lit("sse")) ||
            str_contains_ci(tail, str_lit("agp")))
        {
            strbuf_trunc(out, (size_t) (slash - s.str));
        }
    }

    // Strip trailing parenthetical driver/LLVM suffixes when non-empty prefix remains.
    for (;;) {
        struct str cur = str_trim(strbuf_str(out));
        if (cur.len < 3 || cur.str[cur.len - 1U] != ')') break;
        size_t open = cur.len;
        int depth = 0;
        for (size_t i = cur.len; i > 0; --i) {
            char ch = cur.str[i - 1U];
            if (ch == ')') depth++;
            else if (ch == '(') {
                depth--;
                if (depth == 0) { open = i - 1U; break; }
            }
        }
        if (open == 0 || open >= cur.len) break;
        struct str prefix = str_trim(make_str(cur.str, open));
        if (!prefix.len) break;
        strbuf_set(out, prefix);
    }

    static const struct str rm_tokens[] = {
        str_lit("(R)"),
        str_lit("(TM)"),
    };
    for (size_t i = 0; i < array_len(rm_tokens); ++i)
        perf_hw_strip_token_ci(out, rm_tokens[i]);

    // Strip redundant vendor/brand prefixes only when meaningful text follows.
    static const struct str prefix_tokens[] = {
        str_lit("Mesa "),
        str_lit("NVIDIA "),
        str_lit("GeForce "),
        str_lit("AMD "),
    };
    for (size_t i = 0; i < array_len(prefix_tokens); ++i) {
        locus_cleanup(strbuf_free) struct strbuf probe = strbuf_clone(out);
        perf_hw_strip_token_ci(&probe, prefix_tokens[i]);
        perf_hw_collapse_spaces(&probe);
        if (probe.len > 0) strbuf_set(out, strbuf_str(&probe));
    }

    perf_hw_collapse_spaces(out);
    struct str clipped = str_utf8_trunc(strbuf_str(out), perf_hw_short_name_max);
    strbuf_set(out, str_trim(clipped));
}


// -----------------------------------------------------------------------------
// pure hardware classifier
// -----------------------------------------------------------------------------

static bool perf_hw_is_software(struct str renderer, struct str vendor)
{
    static const struct str sw_tokens[] = {
        str_lit("llvmpipe"),
        str_lit("softpipe"),
        str_lit("swrast"),
        str_lit("lavapipe"),
    };
    return perf_hw_match_any(renderer, sw_tokens, array_len(sw_tokens)) ||
           perf_hw_match_any(vendor, sw_tokens, array_len(sw_tokens));
}

static bool perf_hw_bdf_non_bus0(struct str bdf)
{
    bdf = str_trim(bdf);
    if (!bdf.len) return false;

    size_t last_colon = bdf.len;
    for (size_t i = bdf.len; i > 0; --i) {
        if (bdf.str[i - 1U] == ':') { last_colon = i - 1U; break; }
    }
    if (last_colon == 0 || last_colon >= bdf.len) return false;

    size_t prev_colon = 0;
    for (size_t i = last_colon; i > 0; --i) {
        if (bdf.str[i - 1U] == ':') { prev_colon = i; break; }
    }

    struct str bus = str_trim(make_str(bdf.str + prev_colon, last_colon - prev_colon));
    return bus.len > 0 && !str_eq(bus, str_lit("00"));
}

static bool perf_hw_intel_is_discrete(const struct perf_hw_probe *in)
{
    if (in->sysfs.vram_bytes > 0) return true;
    if (perf_hw_bdf_non_bus0(in->pci.bdf)) return true;

    static const struct str dgpu_tokens[] = {
        str_lit("(DG1)"),
        str_lit("(DG2"),
        str_lit("(ATSM"),
        str_lit("(BMG"),
        str_lit("Xe MAX"),
        str_lit("Arc(TM) A3"),
        str_lit("Arc(TM) A5"),
        str_lit("Arc(TM) A7"),
        str_lit("Arc(TM) B5"),
        str_lit("Arc(TM) B7"),
        str_lit("Arc(TM) Pro "),
        str_lit("Arc A3"),
        str_lit("Arc A5"),
        str_lit("Arc A7"),
        str_lit("Arc B5"),
        str_lit("Arc B7"),
    };
    return perf_hw_match_any(in->renderer, dgpu_tokens, array_len(dgpu_tokens));
}

static bool perf_hw_is_amd_apu(struct str renderer)
{
    static const struct str apu_codenames[] = {
        str_lit("raphael"),
        str_lit("mendocino"),
        str_lit("phoenix"),
        str_lit("rembrandt"),
        str_lit("yellow_carp"),
        str_lit("strix1"),
        str_lit("krackan"),
        str_lit("vangogh"),
        str_lit("cezanne"),
        str_lit("barcelo"),
        str_lit("renoir"),
        str_lit("picasso"),
        str_lit("raven"),
        str_lit("carrizo"),
        str_lit("stoney"),
        str_lit("kabini"),
        str_lit("kaveri"),
        str_lit("mullins"),
    };
    return perf_hw_match_any(renderer, apu_codenames, array_len(apu_codenames));
}

static bool perf_hw_is_integrated_hw(const struct perf_hw_probe *in)
{
    static const struct str virt_tokens[] = {
        str_lit("virgl"),
        str_lit("SVGA3D"),
        str_lit("Virtio-GPU"),
    };
    if (perf_hw_match_any(in->renderer, virt_tokens, array_len(virt_tokens)) ||
        perf_hw_match_any(in->vendor, virt_tokens, array_len(virt_tokens)))
    {
        return true;
    }

    static const struct str soc_tokens[] = {
        str_lit("Apple M"),
        str_lit("Asahi"),
        str_lit("Panfrost"),
        str_lit("Panthor"),
        str_lit("Mali-"),
        str_lit("Adreno"),
        str_lit("Freedreno"),
        str_lit("V3D "),
        str_lit("VC4 "),
        str_lit("Etnaviv"),
        str_lit("Vivante"),
        str_lit("Lima"),
        str_lit("Tegra"),
        str_lit("PowerVR"),
    };
    if (perf_hw_match_any(in->renderer, soc_tokens, array_len(soc_tokens)) ||
        perf_hw_match_any(in->vendor, soc_tokens, array_len(soc_tokens)))
    {
        return true;
    }

    bool is_intel = str_eq_ci(str_trim(in->pci.vendor), str_lit("0x8086")) ||
                    str_contains_ci(in->vendor, str_lit("Intel")) ||
                    str_contains_ci(in->renderer, str_lit("Intel"));
    if (is_intel) return !perf_hw_intel_is_discrete(in);

    bool is_amd = str_eq_ci(str_trim(in->pci.vendor), str_lit("0x1002")) ||
                  str_contains_ci(in->vendor, str_lit("AMD")) ||
                  str_contains_ci(in->vendor, str_lit("ATI")) ||
                  str_contains_ci(in->renderer, str_lit("AMD")) ||
                  str_contains_ci(in->renderer, str_lit("Radeon"));
    if (is_amd && perf_hw_is_amd_apu(in->renderer)) return true;

    return false;
}

static uint32_t perf_hw_align64_clamp(uint64_t mb, uint64_t min_mb, uint64_t max_mb)
{
    uint64_t c = locus_bound(mb, min_mb, max_mb);
    return (uint32_t) ((c / 64ULL) * 64ULL);
}

static struct perf_hw_result perf_hw_classify(const struct perf_hw_probe *in)
{
    assert(in);
    struct perf_hw_result out = {
        .gtt_bytes = in->sysfs.gtt_bytes,
        .sys_ram_bytes = in->sys_ram_bytes,
        .max_tex_px = locus_bound(in->max_tex_px, 1024U, image_dim_max),
    };

    if (!in->has_gl) {
        out.tier = engine_gpu_tier_nil;
        out.auto_cache_mb = 512U;
        return out;
    }

    uint64_t sys_mb = in->sys_ram_bytes >> 20;
    uint64_t gtt_mb = in->sysfs.gtt_bytes >> 20;
    uint64_t free_mb = in->driver.free_bytes >> 20;

    if (perf_hw_is_software(in->renderer, in->vendor)) {
        out.is_software = true;
        out.tier = engine_gpu_tier_low;
        out.auto_cache_mb = perf_hw_align64_clamp(sys_mb / 8ULL, 256ULL, 1024ULL);
        return out;
    }

    if (perf_hw_is_integrated_hw(in)) {
        out.is_integrated = true;
        out.tier = engine_gpu_tier_medium;
        uint64_t budget = sys_mb / 8ULL;
        if (gtt_mb > 0) budget = locus_min(budget, gtt_mb / 2ULL);
        out.auto_cache_mb = perf_hw_align64_clamp(budget, 256ULL, 2048ULL);
        return out;
    }

    uint64_t vram = 0;
    if (in->sysfs.vram_bytes > 0) vram = in->sysfs.vram_bytes;
    else if (in->driver.total_bytes > 0) vram = in->driver.total_bytes;
    else if (in->driver.free_bytes > 0) vram = in->driver.free_bytes;

    out.dedicated_vram_bytes = vram;
    out.tier = (vram > perf_hw_gib) ? engine_gpu_tier_high : engine_gpu_tier_medium;

    uint64_t vram_mb = vram >> 20;
    uint64_t budget = vram_mb / 3ULL;
    if (free_mb > 0) budget = locus_min(budget, (free_mb * 3ULL) / 5ULL);
    out.auto_cache_mb = perf_hw_align64_clamp(budget, 256ULL, 4096ULL);
    return out;
}


// -----------------------------------------------------------------------------
// linux drm / sysfs probing
// -----------------------------------------------------------------------------

static bool perf_hw_read_sysfs_str_at(
        struct str drm_root, struct str base, const char *attr, struct strbuf *out)
{
    strbuf_clear(out);
    if (!base.len) return false;
    locus_cleanup(strbuf_free) struct strbuf path = {0};
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    strbuf_setf(&path, "%.*s/%.*s/device/%s", str_fmt(drm_root), str_fmt(base), attr);
    if (!file_read_all(strbuf_str(&path), perf_hw_sysfs_max_bytes, &raw))
        return false;
    strbuf_set(out, str_trim(strbuf_str(&raw)));
    return out->len > 0;
}

static bool perf_hw_read_sysfs_str(struct str base, const char *attr, struct strbuf *out)
{
    return perf_hw_read_sysfs_str_at(str_lit("/sys/class/drm"), base, attr, out);
}

static uint64_t perf_hw_read_sysfs_u64(struct str base, const char *attr)
{
    locus_cleanup(strbuf_free) struct strbuf val = {0};
    if (!perf_hw_read_sysfs_str(base, attr, &val)) return 0;
    uint64_t v = 0;
    return str_parse_u64(strbuf_str(&val), &v) ? v : 0;
}

static void perf_hw_read_sysfs_bdf(struct str base, struct strbuf *out)
{
    strbuf_clear(out);
    locus_cleanup(strbuf_free) struct strbuf uevent = {0};
    if (!perf_hw_read_sysfs_str(base, "uevent", &uevent)) return;

    struct str it = strbuf_str(&uevent);
    for (struct str line = {0}; str_next_line(&it, &line); ) {
        static constexpr struct str key = str_lit("PCI_SLOT_NAME=");
        if (str_starts_with(line, key)) {
            struct str val = str_trim(make_str(line.str + key.len, line.len - key.len));
            strbuf_set(out, val);
            return;
        }
    }
}

static struct str perf_hw_expected_pci_vendor(struct str vendor, struct str renderer)
{
    if (str_contains_ci(vendor, str_lit("NVIDIA")) ||
        str_contains_ci(renderer, str_lit("NVIDIA")) ||
        str_contains_ci(renderer, str_lit("GeForce")) ||
        str_contains_ci(renderer, str_lit("Quadro")) ||
        str_contains_ci(renderer, str_lit("RTX")) ||
        str_contains_ci(renderer, str_lit("GTX")))
    {
        return str_lit("0x10de");
    }
    if (str_contains_ci(vendor, str_lit("AMD")) ||
        str_contains_ci(vendor, str_lit("ATI")) ||
        str_contains_ci(renderer, str_lit("AMD")) ||
        str_contains_ci(renderer, str_lit("Radeon")))
    {
        return str_lit("0x1002");
    }
    if (str_contains_ci(vendor, str_lit("Intel")) ||
        str_contains_ci(renderer, str_lit("Intel")))
    {
        return str_lit("0x8086");
    }
    return str_nil();
}

static void perf_hw_find_drm_node(
        struct str vendor, struct str renderer, struct strbuf *out)
{
    strbuf_clear(out);
    struct str headless = engine_headless_drm_node();
    if (headless.len) {
        strbuf_set(out, headless);
        return;
    }

    struct str want_vendor = perf_hw_expected_pci_vendor(vendor, renderer);
    if (!want_vendor.len) return;

    struct dir_it *it = dir_it_open(str_lit("/proc/self/fd"));
    if (!it) return;

    char target[PATH_MAX];
    locus_cleanup(strbuf_free) struct strbuf pci_ven = {0};

    while (dir_it_next(it)) {
        struct str p = dir_it_path(it);
        if (!p.len || p.len >= PATH_MAX) continue;
        char link_p[PATH_MAX];
        memcpy(link_p, p.str, p.len);
        link_p[p.len] = '\0';

        ssize_t n = readlink(link_p, target, sizeof(target) - 1U);
        if (n <= 0) continue;
        struct str link_s = make_str(target, (size_t) n);
        if (!str_starts_with(link_s, str_lit("/dev/dri/renderD"))) continue;

        struct str base = path_base(link_s);
        if (perf_hw_read_sysfs_str(base, "vendor", &pci_ven) &&
            str_eq_ci(strbuf_str(&pci_ven), want_vendor))
        {
            strbuf_set(out, link_s);
            break;
        }
    }
    dir_it_close(it);
}

static uint64_t perf_hw_sys_ram_bytes(void)
{
    long pages = sysconf(_SC_PHYS_PAGES);
    long page_sz = sysconf(_SC_PAGE_SIZE);
    if (pages <= 0 || page_sz <= 0) return 0;
    return (uint64_t) pages * (uint64_t) page_sz;
}


// -----------------------------------------------------------------------------
// lifecycle & public api
// -----------------------------------------------------------------------------

static void perf_hw_init(void)
{
    strbuf_free(&perf_hw.short_name);
    strbuf_free(&perf_hw.drm_node);
    perf_hw = (typeof(perf_hw)) {0};

    struct perf_hw_probe probe = {
        .has_gl = engine_has_gl(),
        .sys_ram_bytes = perf_hw_sys_ram_bytes(),
        .max_tex_px = 1024U,
    };

    locus_cleanup(strbuf_free) struct strbuf pci_vendor = {0};
    locus_cleanup(strbuf_free) struct strbuf pci_bdf = {0};

    if (probe.has_gl) {
        probe.renderer = strbuf_str(&perf.gl.renderer);
        probe.vendor = strbuf_str(&perf.gl.vendor);

        GLint max_tex = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
        if (max_tex > 0) probe.max_tex_px = (uint32_t) max_tex;

        perf_hw_find_drm_node(probe.vendor, probe.renderer, &perf_hw.drm_node);
        struct str drm_base = perf_hw.drm_node.len
            ? path_base(strbuf_str(&perf_hw.drm_node)) : str_nil();

        if (drm_base.len) {
            perf_hw_read_sysfs_str(drm_base, "vendor", &pci_vendor);
            perf_hw_read_sysfs_bdf(drm_base, &pci_bdf);
            probe.pci.vendor = strbuf_str(&pci_vendor);
            probe.pci.bdf = strbuf_str(&pci_bdf);

            probe.sysfs.vram_bytes = perf_hw_read_sysfs_u64(drm_base, "mem_info_vram_total");
            if (!probe.sysfs.vram_bytes)
                probe.sysfs.vram_bytes = perf_hw_read_sysfs_u64(drm_base, "lmem_total_bytes");
            probe.sysfs.gtt_bytes = perf_hw_read_sysfs_u64(drm_base, "mem_info_gtt_total");
        }

        struct engine_vram_stats vst = engine_vram_snapshot(true);
        probe.driver.total_bytes = vst.driver.total_bytes;
        probe.driver.free_bytes = vst.driver.free_bytes;

        perf_hw_format_short_name(probe.renderer, probe.vendor, &perf_hw.short_name);
    }

    struct perf_hw_result res = perf_hw_classify(&probe);
    perf_hw.pub = (struct engine_gpu_profile) {
        .tier = res.tier,
        .short_name = strbuf_str(&perf_hw.short_name),
        .dedicated_vram_bytes = res.dedicated_vram_bytes,
        .gtt_bytes = res.gtt_bytes,
        .sys_ram_bytes = res.sys_ram_bytes,
        .auto_cache_mb = res.auto_cache_mb,
        .max_tex_px = res.max_tex_px,
        .is_software = res.is_software,
        .is_integrated = res.is_integrated,
    };
}

static void perf_hw_close(void)
{
    strbuf_free(&perf_hw.short_name);
    strbuf_free(&perf_hw.drm_node);
    perf_hw = (typeof(perf_hw)) {0};
}

static struct str perf_hw_drm_node(void)
{
    return strbuf_str(&perf_hw.drm_node);
}

struct engine_gpu_profile engine_gpu_profile(void)
{
    if (!perf_hw.pub.auto_cache_mb) {
        return (struct engine_gpu_profile) {
            .tier = engine_gpu_tier_nil,
            .auto_cache_mb = 512U,
            .max_tex_px = 1024U,
        };
    }
    struct engine_gpu_profile out = perf_hw.pub;
    out.short_name = strbuf_str(&perf_hw.short_name);
    return out;
}

struct str engine_gpu_tier_str(enum engine_gpu_tier tier)
{
    switch (tier)
    {
    case engine_gpu_tier_nil:    { return str_lit("nil"); }
    case engine_gpu_tier_high:   { return str_lit("High"); }
    case engine_gpu_tier_medium: { return str_lit("Medium"); }
    case engine_gpu_tier_low:    { return str_lit("Low"); }
    default:                     { return str_lit("?"); }
    }
}
