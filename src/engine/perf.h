/* perf.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr size_t engine_perf_hist_cap = 120;

enum engine_perf_src : uint8_t
{
    engine_perf_src_hud   = 1u << 0,
    engine_perf_src_bench = 1u << 1,
    engine_perf_src_rec   = 1u << 2,
};

enum engine_perf_stage : uint8_t
{
    engine_perf_stage_events_ui = 0,
    engine_perf_stage_mesh_cache,
    engine_perf_stage_brush_upload,
    engine_perf_stage_albedo,
    engine_perf_stage_light_heights,
    engine_perf_stage_light_ao,
    engine_perf_stage_light_accum,
    engine_perf_stage_light_denoise,
    engine_perf_stage_blur_below,
    engine_perf_stage_canvas_flush,
    engine_perf_stage_len,
};

enum engine_vram_cat : uint8_t
{
    engine_vram_other = 0,
    engine_vram_assets_lru,
    engine_vram_lighting_rts,
    engine_vram_brush_atlas,
    engine_vram_offscreen_fbos,
    engine_vram_fonts_icons,
    engine_vram_gpu_buffers,
    engine_vram_len,
};

enum engine_vram_driver : uint8_t
{
    engine_vram_driver_nil = 0,
    engine_vram_driver_nvx,
    engine_vram_driver_ati,
};

enum engine_gpu_tier : uint8_t
{
    engine_gpu_tier_nil = 0,
    engine_gpu_tier_high,   // Discrete GPU with > 1 GiB dedicated VRAM
    engine_gpu_tier_medium, // Integrated/UMA/SoC GPU, unknown VRAM, or <= 1 GiB dedicated VRAM
    engine_gpu_tier_low,    // Software rasterizer (llvmpipe, softpipe, swrast, lavapipe)
    engine_gpu_tier_len,
};
static_assert(sizeof(enum engine_gpu_tier) == 1);

enum engine_perf_light_bits : uint8_t
{
    engine_perf_light_walls   = 1u << 0,
    engine_perf_light_heights = 1u << 1,
    engine_perf_light_mips    = 1u << 2,
    engine_perf_light_ao      = 1u << 3,
    engine_perf_light_static  = 1u << 4,
    engine_perf_light_dyn     = 1u << 5,
    engine_perf_light_denoise = 1u << 6,
    engine_perf_light_blur    = 1u << 7,
};


// -----------------------------------------------------------------------------
// snapshots & counters
// -----------------------------------------------------------------------------

struct engine_perf_counters
{
    struct { uint32_t draws, quads, tris; } render;
    struct
    {
        uint32_t walls, wall_idx, statics, dyns;
        float scale;
        bool draft;
        enum engine_perf_light_bits dirty;
    } light;
    struct { uint32_t mesh_hits, mesh_misses, brush_uploads; } cache;
};

struct engine_perf_frame
{
    uint64_t seq;
    struct { uint64_t cpu_ns, swap_ns, gpu_ns; } total;
    bool gpu_ready;
    bool detailed;
    struct
    {
        uint64_t cpu_ns[engine_perf_stage_len];
        uint64_t gpu_ns[engine_perf_stage_len];
    } stage;
    struct engine_perf_counters counts;
};

struct engine_vram_stats
{
    uint64_t bytes[engine_vram_len];
    uint64_t total_bytes;
    uint64_t peak_bytes;
    struct
    {
        enum engine_vram_driver source;
        uint64_t free_bytes;
        uint64_t total_bytes;
    } driver;
};

struct engine_gl_info
{
    struct str renderer;
    struct str vendor;
    struct str version;
    struct str drm_node;
    bool is_software;
};

struct engine_gpu_profile
{
    enum engine_gpu_tier tier;
    struct str short_name;
    uint64_t dedicated_vram_bytes;
    uint64_t gtt_bytes;
    uint64_t sys_ram_bytes;
    uint32_t auto_cache_mb; // [256 .. 4096] MiB (64-MiB aligned); 512 fallback without GL
    uint32_t max_tex_px;    // GL_MAX_TEXTURE_SIZE clamped to [1024 .. image_dim_max]
    bool is_software;
    bool is_integrated;
};


// -----------------------------------------------------------------------------
// api
// -----------------------------------------------------------------------------

void engine_perf_set_detailed(enum engine_perf_src src, bool enabled);
bool engine_perf_detailed(void);
void engine_perf_reset_peaks(void);

struct engine_perf_scope_guard
{
    uint8_t prev_depth;
    bool active;
};

struct engine_perf_scope_guard engine_perf_scope_begin(
        enum engine_perf_stage stage, bool gpu_timer, bool exclusive);
void engine_perf_scope_end(struct engine_perf_scope_guard *g);

#define engine_perf_scope(stage_, gpu_)                                         \
    locus_cleanup(engine_perf_scope_end)                                        \
    struct engine_perf_scope_guard locus_unique(perf_scope) =                   \
        engine_perf_scope_begin((stage_), (gpu_), false)

#define engine_perf_scope_exclusive(stage_, gpu_)                               \
    locus_cleanup(engine_perf_scope_end)                                        \
    struct engine_perf_scope_guard locus_unique(perf_scope) =                   \
        engine_perf_scope_begin((stage_), (gpu_), true)

void engine_perf_count_mesh_cache(bool hit);
void engine_perf_count_brush_upload(uint32_t chunks);
void engine_perf_count_light_domain(enum engine_perf_light_bits bits);
void engine_perf_count_light_scene(
        uint32_t walls, uint32_t wall_idx, uint32_t statics, uint32_t dyns);
void engine_perf_count_light_quality(float scale, bool draft);
uint64_t engine_perf_cur_seq(void);

void engine_perf_poll_gpu(void);
void engine_perf_flush(void);

const struct engine_perf_frame *engine_perf_latest_ready(void);
size_t engine_perf_history(
        const struct engine_perf_frame **out, size_t cap, bool only_ready);

struct engine_vram_stats engine_vram_snapshot(bool query_driver);
struct engine_gl_info engine_gl_info(void);
struct engine_gpu_profile engine_gpu_profile(void);
struct str engine_gpu_tier_str(enum engine_gpu_tier);

struct str engine_perf_stage_name(enum engine_perf_stage stage);
struct str engine_vram_cat_name(enum engine_vram_cat cat);
struct str engine_vram_driver_str(enum engine_vram_driver driver);


// -----------------------------------------------------------------------------
// linux perf fifo control & live recording
// -----------------------------------------------------------------------------

struct engine_perf_rec_stats
{
    double med_ms, p95_ms, max_ms;
};

struct engine_perf_rec_summary
{
    size_t frames;
    size_t dropped;
    double duration_ms;
    struct engine_perf_rec_stats cpu;
    struct engine_perf_rec_stats gpu;
    struct engine_perf_rec_stats swap;
    struct
    {
        struct engine_perf_rec_stats cpu[engine_perf_stage_len];
        struct engine_perf_rec_stats gpu[engine_perf_stage_len];
    } stage;
    struct { double draws, quads, tris; } render_avg;
    enum engine_perf_light_bits light_dirty;
};

[[nodiscard]] bool engine_perf_ctl_open(struct str ctl_path, struct str ack_path);
void engine_perf_ctl_close(void);
bool engine_perf_ctl_connected(void);
[[nodiscard]] bool engine_perf_ctl_set(bool enable);

void engine_perf_rec_set_out(struct str path);
bool engine_perf_rec_active(void);
size_t engine_perf_rec_len(void);
[[nodiscard]] bool engine_perf_rec_start(void);
[[nodiscard]] bool engine_perf_rec_stop(
        struct str out_path,
        struct engine_perf_rec_summary *out_summary,
        struct strbuf *out_written);
