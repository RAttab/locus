/* preset.h
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once
// style: large-header


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr double map_mm_per_in = 25.4;
constexpr size_t map_max_user_presets = 64;

enum map_size_mode : uint8_t
{
    map_size_grid = 0,
    map_size_print,
    map_size_mode_len,
};
static_assert(sizeof(enum map_size_mode) == 1);

enum map_unit_system : uint8_t
{
    map_units_imperial = 0,
    map_units_metric,
    map_unit_system_len,
};
static_assert(sizeof(enum map_unit_system) == 1);

enum map_paper_unit : uint8_t
{
    map_paper_in = 0,
    map_paper_mm,
    map_paper_unit_len,
};
static_assert(sizeof(enum map_paper_unit) == 1);

enum map_paper_id : uint8_t
{
    map_paper_custom = 0,
    map_paper_a4,
    map_paper_a3,
    map_paper_a2,
    map_paper_a1,
    map_paper_letter,
    map_paper_tabloid,
    map_paper_ansi_c,
    map_paper_ansi_d,
    map_paper_ansi_e,
    map_paper_len,
};
static_assert(sizeof(enum map_paper_id) == 1);

enum map_preset_id : uint8_t
{
    map_preset_nil = 0,
    map_preset_a4,          // 8x11  @ 300 PPI
    map_preset_a3,          // 11x16 @ 300 PPI
    map_preset_a2,          // 16x23 @ 300 PPI
    map_preset_a1,          // 23x33 @ 300 PPI
    map_preset_letter,      // 8x10  @ 300 PPI
    map_preset_tabloid,     // 11x17 @ 300 PPI
    map_preset_ansi_c,      // 18x24 @ 300 PPI
    map_preset_ansi_d,      // 24x36 @ 300 PPI
    map_preset_ansi_e,      // 36x48 @ 300 PPI
    map_preset_vtt_small,   // 20x20 @ 70 PPI
    map_preset_vtt_medium,  // 30x30 @ 100 PPI
    map_preset_vtt_large,   // 40x40 @ 140 PPI
    map_preset_vtt_dungeon, // 48x32 @ 100 PPI
    map_preset_len,
};
static_assert(sizeof(enum map_preset_id) == 1);

constexpr enum map_preset_id map_preset_default_id = map_preset_ansi_d;
constexpr enum map_preset_id map_preset_default_metric_id = map_preset_a1;

static inline enum map_preset_id map_preset_default_for(enum map_unit_system sys)
{
    return (sys == map_units_metric) ? map_preset_default_metric_id : map_preset_default_id;
}


// -----------------------------------------------------------------------------
// paper catalog & built-in presets
// -----------------------------------------------------------------------------

struct map_paper
{
    enum map_paper_id id;
    struct str key;
    struct str label;
    enum map_paper_unit unit;
    double w_in, h_in; // Portrait canonical dimensions in inches
};

struct map_preset
{
    enum map_preset_id id;
    struct str key;
    struct str label;
    enum map_size_mode mode;
    enum map_paper_id paper;
    double margin_in;
    uint32_t w, h;
    uint32_t ppi;
};

size_t map_paper_count(void);
const struct map_paper *map_paper_get(enum map_paper_id);
const struct map_paper *map_paper_at(size_t ix);
const struct map_paper *map_paper_find(struct str key);
[[nodiscard]] bool map_paper_fit_cells(
        double paper_w_in, double paper_h_in, double margin_in, double cell_in,
        uint32_t *out_w, uint32_t *out_h);

size_t map_preset_count(void);
const struct map_preset *map_preset_get(enum map_preset_id);
const struct map_preset *map_preset_at(size_t ix);
const struct map_preset *map_preset_find(struct str key);
const struct map_preset *map_preset_find_any(struct str name_or_key);
[[nodiscard]] struct map_grid map_grid_from_preset(enum map_preset_id);

struct str map_unit_system_str(enum map_unit_system);
enum map_unit_system map_unit_system_parse(struct str);
struct str map_size_mode_str(enum map_size_mode);
enum map_size_mode map_size_mode_parse(struct str);
struct str map_paper_unit_str(enum map_paper_unit);
enum map_paper_unit map_paper_unit_parse(struct str);
struct str map_paper_str(enum map_paper_id);
enum map_paper_id map_paper_parse(struct str);


// -----------------------------------------------------------------------------
// user presets & ~/.locus/locus.cfg (map-presets ...) persistence
// -----------------------------------------------------------------------------

struct map_preset_def
{
    struct strbuf name;
    enum map_size_mode mode;
    uint32_t w, h;
    struct {
        enum map_paper_id id;
        enum map_paper_unit unit;
        double w_in, h_in;
        double margin_in;
    } paper;
    enum map_grid_kind kind;
    enum map_unit unit;
    struct { double in, scale; } cell;
    uint32_t ppi;
    struct strbuf export_preset; // Optional linked export preset name/key (empty = Auto)
    bool builtin;
};
typedef arr(struct map_preset_def) map_preset_def_arr;

struct map_preset_cfg
{
    enum map_unit_system units; // Preferred physical/world unit system (Imperial or Metric)
    struct strbuf default_name; // Matches a user preset name or built-in label/key
    map_preset_def_arr user;    // User-created presets (builtin == false)
};

static inline enum map_paper_unit map_unit_system_paper_unit(enum map_unit_system sys)
{
    return (sys == map_units_metric) ? map_paper_mm : map_paper_in;
}

static inline double map_in_to_paper_unit(double inches, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (inches * map_mm_per_in) : inches;
    double r = round(v * 1000.0) / 1000.0;
    if (isfinite(r) && fabs(v - r) <= 1e-6 * fmax(fabs(r), 1.0)) v = r;
    return (v == 0.0) ? 0.0 : v;
}

static inline double map_paper_unit_to_in(double val, enum map_paper_unit u)
{
    double v = (u == map_paper_mm) ? (val / map_mm_per_in) : val;
    return (v == 0.0) ? 0.0 : v;
}

static inline enum map_unit map_unit_system_world_unit(enum map_unit_system sys)
{
    return (sys == map_units_metric) ? map_unit_m : map_unit_ft;
}

static inline double map_unit_system_cell_scale(enum map_unit_system sys)
{
    return (sys == map_units_metric) ? 1.5 : map_grid_default_cell_scale;
}

static inline double map_unit_system_cell_in(enum map_unit_system sys)
{
    return (sys == map_units_metric) ? (25.0 / map_mm_per_in) : map_grid_default_cell_in;
}

void map_preset_def_free(struct map_preset_def *);
void map_preset_def_arr_free(map_preset_def_arr *);
[[nodiscard]] struct map_preset_def map_preset_def_clone(const struct map_preset_def *);
[[nodiscard]] struct map_preset_def map_preset_def_from_builtin(
        enum map_preset_id, enum map_unit_system);
[[nodiscard]] struct map_preset_def map_preset_def_from_grid(
        struct str name, const struct map_grid *, enum map_size_mode);
[[nodiscard]] bool map_preset_def_valid(
        const struct map_preset_def *, struct map_grid *grid_out);
[[nodiscard]] bool map_preset_def_eq(
        const struct map_preset_def *a, const struct map_preset_def *b);
[[nodiscard]] struct map_grid map_grid_from_preset_def(const struct map_preset_def *);
[[nodiscard]] bool map_preset_is_builtin_name(struct str name);

void map_preset_cfg_free(struct map_preset_cfg *);
void map_preset_cfg_copy(struct map_preset_cfg *dst, const struct map_preset_cfg *src);
void map_preset_cfg_default(struct map_preset_cfg *out);
[[nodiscard]] struct map_preset_def *map_preset_cfg_find_user(
        struct map_preset_cfg *, struct str name);
[[nodiscard]] const struct map_preset_def *map_preset_cfg_find_user_c(
        const struct map_preset_cfg *, struct str name);
[[nodiscard]] struct map_preset_def map_preset_cfg_resolve_default(
        const struct map_preset_cfg *);
[[nodiscard]] bool map_preset_cfg_upsert(
        struct map_preset_cfg *, const struct map_preset_def *);
[[nodiscard]] bool map_preset_cfg_remove(struct map_preset_cfg *, struct str name);

[[nodiscard]] bool map_preset_cfg_load(struct map_preset_cfg *out, struct str path);
[[nodiscard]] bool map_preset_cfg_load_mem(
        struct map_preset_cfg *out, struct str name, struct str src);
[[nodiscard]] bool map_preset_cfg_save(const struct map_preset_cfg *, struct str path);
[[nodiscard]] bool map_preset_cfg_save_mem(
        const struct map_preset_cfg *, struct strbuf *out);


// -----------------------------------------------------------------------------
// ~/.locus/locus.cfg (light-presets ...) persistence
// -----------------------------------------------------------------------------

constexpr size_t map_max_user_light_presets = 64;

enum map_light_preset_id : uint8_t
{
    map_light_preset_nil = 0,
    map_light_preset_dawn,
    map_light_preset_day,
    map_light_preset_dusk,
    map_light_preset_night,
    map_light_preset_dungeon,
    map_light_preset_len,
};
static_assert(sizeof(enum map_light_preset_id) == 1);

constexpr enum map_light_preset_id map_light_preset_default_id = map_light_preset_day;

struct map_light_preset
{
    enum map_light_preset_id id;
    struct str key;
    struct str label;
    struct map_light_env env;
};

struct map_light_preset_def
{
    struct strbuf name;
    struct map_light_env env;
    bool builtin;
    locus_pad(3);
};
typedef arr(struct map_light_preset_def) map_light_preset_def_arr;

struct map_light_preset_cfg
{
    struct strbuf default_name; // Matches a user preset name or built-in label/key
    map_light_preset_def_arr user;
};

size_t map_light_preset_count(void);
const struct map_light_preset *map_light_preset_get(enum map_light_preset_id);
const struct map_light_preset *map_light_preset_at(size_t ix);
const struct map_light_preset *map_light_preset_find(struct str key);
const struct map_light_preset *map_light_preset_find_any(struct str name_or_key);

void map_light_preset_def_free(struct map_light_preset_def *);
void map_light_preset_def_arr_free(map_light_preset_def_arr *);
[[nodiscard]] struct map_light_preset_def map_light_preset_def_clone(
        const struct map_light_preset_def *);
[[nodiscard]] struct map_light_preset_def map_light_preset_def_from_builtin(
        enum map_light_preset_id);
[[nodiscard]] bool map_light_preset_def_valid(const struct map_light_preset_def *);
[[nodiscard]] bool map_light_preset_def_eq(
        const struct map_light_preset_def *a, const struct map_light_preset_def *b);
[[nodiscard]] bool map_light_preset_is_builtin_name(struct str name);

void map_light_preset_cfg_free(struct map_light_preset_cfg *);
void map_light_preset_cfg_copy(
        struct map_light_preset_cfg *dst, const struct map_light_preset_cfg *src);
void map_light_preset_cfg_default(struct map_light_preset_cfg *out);
[[nodiscard]] struct map_light_preset_def *map_light_preset_cfg_find_user(
        struct map_light_preset_cfg *, struct str name);
[[nodiscard]] const struct map_light_preset_def *map_light_preset_cfg_find_user_c(
        const struct map_light_preset_cfg *, struct str name);
[[nodiscard]] struct map_light_preset_def map_light_preset_cfg_resolve_default(
        const struct map_light_preset_cfg *);
[[nodiscard]] bool map_light_preset_cfg_upsert(
        struct map_light_preset_cfg *, const struct map_light_preset_def *);
[[nodiscard]] bool map_light_preset_cfg_remove(
        struct map_light_preset_cfg *, struct str name);

[[nodiscard]] bool map_light_preset_cfg_load(
        struct map_light_preset_cfg *out, struct str path);
[[nodiscard]] bool map_light_preset_cfg_load_mem(
        struct map_light_preset_cfg *out, struct str name, struct str src);
[[nodiscard]] bool map_light_preset_cfg_save(
        const struct map_light_preset_cfg *, struct str path);
[[nodiscard]] bool map_light_preset_cfg_save_mem(
        const struct map_light_preset_cfg *, struct strbuf *out);


// -----------------------------------------------------------------------------
// ~/.locus/locus.cfg (prefs ...) persistence
// -----------------------------------------------------------------------------

constexpr struct rgba map_default_highlight_tint = { 0x38, 0xBD, 0xF8, 0x73 }; // #38BDF873
constexpr uint32_t map_prefs_gpu_cache_auto_mb   = 0;
constexpr uint32_t map_prefs_gpu_cache_min_mb    = 64;
constexpr uint32_t map_prefs_gpu_cache_def_mb    = 512;
constexpr uint32_t map_prefs_gpu_cache_max_mb    = 8192;
constexpr uint32_t map_prefs_autosave_off_sec    = 0;
constexpr uint32_t map_prefs_autosave_min_sec    = 30;
constexpr uint32_t map_prefs_autosave_def_sec    = 120;
constexpr uint32_t map_prefs_autosave_max_sec    = 1800;

enum map_light_quality : uint8_t
{
    map_light_quality_auto = 0,
    map_light_quality_high,
    map_light_quality_medium,
    map_light_quality_low,
    map_light_quality_len,
};
static_assert(sizeof(enum map_light_quality) == 1);

enum map_draft_mode : uint8_t
{
    map_draft_auto = 0,
    map_draft_on,
    map_draft_off,
    map_draft_mode_len,
};
static_assert(sizeof(enum map_draft_mode) == 1);

struct str map_light_quality_str(enum map_light_quality);
struct str map_light_quality_label(enum map_light_quality);
enum map_light_quality map_light_quality_parse(struct str);

struct str map_draft_mode_str(enum map_draft_mode);
struct str map_draft_mode_label(enum map_draft_mode);
enum map_draft_mode map_draft_mode_parse(struct str);

struct map_prefs_cfg
{
    struct rgba highlight_tint;
    uint32_t gpu_cache_mb;                // 0 = Auto, or clamped [64 .. 8192] MiB
    uint32_t autosave_sec;                // 0 = off, or snapped {30, 60, 120, 300, 600, 900, 1800} (default 120)
    enum map_light_quality light_quality; // Auto, High, Medium, or Low (default Auto)
    enum map_draft_mode draft_mode;       // Auto, On, or Off (default Auto)
    bool backup_on_save;                  // Keep .bak copy before overwriting maps (default true)
    bool nonprint_outline;                // Show dashed outline on non-printable text (default true)
};

static inline uint32_t map_prefs_clamp_gpu_mb(uint64_t mb)
{
    if (!mb) return map_prefs_gpu_cache_auto_mb;
    return (uint32_t) locus_bound(
            mb, (uint64_t) map_prefs_gpu_cache_min_mb,
            (uint64_t) map_prefs_gpu_cache_max_mb);
}

static inline enum map_light_quality map_prefs_clamp_light_quality(
        enum map_light_quality q)
{
    return (q < map_light_quality_len) ? q : map_light_quality_auto;
}

static inline enum map_draft_mode map_prefs_clamp_draft_mode(
        enum map_draft_mode m)
{
    return (m < map_draft_mode_len) ? m : map_draft_auto;
}

static inline enum map_light_quality map_prefs_migrate_light_scale(double v)
{
    if (!f64_is_pos(v)) return map_light_quality_auto;
    if (v < 0.375) return map_light_quality_low;
    if (v < 0.75) return map_light_quality_medium;
    return map_light_quality_auto;
}

static inline uint32_t map_prefs_snap_autosave_sec(uint64_t sec)
{
    if (!sec) return map_prefs_autosave_off_sec;
    static constexpr uint32_t steps[] = { 30, 60, 120, 300, 600, 900, 1800 };
    uint32_t best = steps[0];
    uint64_t best_d = (sec > best) ? (sec - best) : (best - sec);
    for (size_t i = 1; i < array_len(steps); ++i) {
        uint64_t d = (sec > steps[i]) ? (sec - steps[i]) : (steps[i] - sec);
        if (d < best_d) {
            best = steps[i];
            best_d = d;
        }
    }
    return best;
}

typedef bool (*map_cfg_name_fn)(struct str name);
typedef bool (*map_cfg_item_fn)(const void *item);

struct map_cfg_name_spec
{
    const char *kind;
    const struct strbuf *default_name;
    const void *items;
    size_t count, stride, max_count;
    map_cfg_name_fn is_builtin;
    struct { map_cfg_item_fn valid; const char *label; } item;
};

struct map_cfg_codec
{
    struct str form_name;
    size_t cfg_size;
    void (*set_default)(void *out);
    void (*free_cfg)(void *cfg);
    bool (*read_form)(struct reader *in, void *out);
    bool (*save_mem)(const void *cfg, struct strbuf *out);
};

[[nodiscard]] bool map_cfg_read_name(
        struct reader *in, const char *err_msg, struct strbuf *out);
[[nodiscard]] bool map_cfg_validate_names(const struct map_cfg_name_spec *);
[[nodiscard]] bool map_cfg_load_reader(
        const struct map_cfg_codec *codec, struct reader *in, void *out);
[[nodiscard]] bool map_cfg_load_mem(
        const struct map_cfg_codec *codec, struct str name, struct str src, void *out);
[[nodiscard]] bool map_cfg_load(
        const struct map_cfg_codec *codec, struct str path, void *out);
[[nodiscard]] bool map_cfg_save(
        const struct map_cfg_codec *codec, const void *cfg, struct str path);

void map_prefs_cfg_default(struct map_prefs_cfg *out);
[[nodiscard]] bool map_prefs_cfg_load(struct map_prefs_cfg *out, struct str path);
[[nodiscard]] bool map_prefs_cfg_load_mem(
        struct map_prefs_cfg *out, struct str name, struct str src);
[[nodiscard]] bool map_prefs_cfg_save(const struct map_prefs_cfg *, struct str path);
[[nodiscard]] bool map_prefs_cfg_save_mem(
        const struct map_prefs_cfg *, struct strbuf *out);
