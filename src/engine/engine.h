/* engine.h
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

// -----------------------------------------------------------------------------
// engine
// -----------------------------------------------------------------------------

void engine_init(void);
void engine_close(void);
bool engine_initialized(void);
bool engine_has_gl(void);
bool engine_is_headless(void);
bool engine_should_quit(void);
void engine_populate(void);

struct engine_host
{
    void (*event)(void *);
    void (*render)(void *);
    bool (*close_req)(void *);
    void *ctx;
};
void engine_set_host(struct engine_host);

struct engine_scale { float x, y; };
struct rect engine_area(void);
struct dim engine_viewport(void);
struct engine_scale engine_scale(void);
void engine_set_title(const char *title);


// -----------------------------------------------------------------------------
// cursor
// -----------------------------------------------------------------------------

enum engine_cursor : uint8_t
{
    engine_cursor_nil = 0,
    engine_cursor_arrow,
    engine_cursor_ibeam,
    engine_cursor_hand,
    engine_cursor_crosshair,
    engine_cursor_hresize,
    engine_cursor_vresize,
    engine_cursor_len,
};

void engine_set_cursor(enum engine_cursor cursor);


// -----------------------------------------------------------------------------
// clipboard
// -----------------------------------------------------------------------------

void engine_clipboard_set(const struct strbuf *text);
[[nodiscard]] struct str engine_clipboard_get(struct strbuf *scratch);


// -----------------------------------------------------------------------------
// loop
// -----------------------------------------------------------------------------

void engine_loop(void);
void engine_redraw(void);
// Per-frame deadline: cleared on every stepped frame, so active timers must
// re-call engine_wake_at() (or engine_wake_pending()) each frame until due.
void engine_wake_at(sys_ts deadline);
[[nodiscard]] bool engine_wake_pending(sys_ts since, sys_ts delay, sys_ts now);
void engine_quit(void);


// -----------------------------------------------------------------------------
// headless
// -----------------------------------------------------------------------------

enum engine_gpu_pref : uint8_t
{
    engine_gpu_auto = 0,
    engine_gpu_discrete,
    engine_gpu_integrated,
    engine_gpu_software,
};

struct engine_headless_opts
{
    struct dim size;           // {0} -> 1280x800 logical DIPs
    struct engine_scale scale; // {0} -> {1.0f, 1.0f}
    uint8_t samples;           // 0 -> default (4), or explicit MSAA sample count
    bool no_msaa;              // true -> force 0 MSAA samples
    enum engine_gpu_pref gpu;
    struct str drm_node;
};

[[nodiscard]] bool engine_init_headless(struct engine_headless_opts opts);

// Runs one deterministic tick (host.event -> render(host.render) -> events_clear).
void engine_step(void);

// Reads back the headless root framebuffer as a top-down RGBA image.
[[nodiscard]] struct image engine_capture(void);


// -----------------------------------------------------------------------------
// window_cfg
// -----------------------------------------------------------------------------

struct engine_window_cfg
{
    struct strbuf monitor; // Monitor name (empty -> primary)
    struct rect rect;      // Unmaximized geometry: (x, y) relative to monitor workarea, (w, h) DIPs
    bool has_pos;
    bool has_size;
    bool maximized;
};

struct engine_monitor_info
{
    struct str name;
    struct rect workarea;
    bool primary;
};

struct engine_window_placement
{
    struct rect rect; // Resolved global virtual desktop unmaximized rect
    bool set_pos;
    bool maximized;
};

void engine_window_cfg_free(struct engine_window_cfg *);
[[nodiscard]] bool engine_config_path(struct strbuf *out); // ~/.locus/locus.cfg
[[nodiscard]] bool engine_window_cfg_load(struct engine_window_cfg *, struct str path);
[[nodiscard]] bool engine_window_cfg_load_mem(
        struct engine_window_cfg *, struct str name, struct str src);
[[nodiscard]] bool engine_window_cfg_save(const struct engine_window_cfg *, struct str path);
[[nodiscard]] bool engine_window_cfg_save_mem(const struct engine_window_cfg *, struct strbuf *out);

struct engine_window_placement engine_window_resolve_placement(
        const struct engine_window_cfg *,
        const struct engine_monitor_info *monitors, size_t len,
        bool supports_pos);
void engine_window_capture_cfg(
        struct rect restore_rect, bool has_restore_pos,
        struct rect current_rect, bool has_current_pos,
        bool maximized,
        const struct engine_monitor_info *monitors, size_t len,
        struct engine_window_cfg *out);


// -----------------------------------------------------------------------------
// test
// -----------------------------------------------------------------------------

void engine_test_init(struct rect area);
void engine_test_resize(struct rect area);
void engine_test_close(void);
sys_ts engine_test_take_wake(void);
enum engine_cursor engine_test_cursor(void);
