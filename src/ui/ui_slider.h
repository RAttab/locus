/* ui_slider.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// slider
// -----------------------------------------------------------------------------

enum ui_slider_ev : uint8_t
{
    ui_slider_ev_none    = 0,
    ui_slider_ev_changed = 1U << 0,
    ui_slider_ev_done    = 1U << 1,
};

struct ui_slider_opts
{
    double value;
    double min, max;
    double step;
    uint8_t precision;
    bool log;
    const char *unit;
    const struct ui_slider_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_slider
{
    struct ui_widget w;
    const struct ui_slider_style *s;

    double value;
    double min, max, step;
    uint8_t precision;
    bool has_range;
    bool log;
    const char *unit;

    bool editing;
    bool pending_done;
    struct ui_input edit;

    struct
    {
        bool moved;
        enum ev_mods mods;
        unit start_x;
        double start_val;
    } drag;
};

static_assert(offsetof(struct ui_slider, w) == 0);

[[nodiscard]] struct ui_slider ui_slider_new(struct ui_slider_opts);
#define ui_slider(...) ui_slider_new((struct ui_slider_opts) { __VA_ARGS__ })

void ui_slider_free(struct ui_slider *);
double ui_slider_value(const struct ui_slider *);
int64_t ui_slider_i64(const struct ui_slider *);
int32_t ui_slider_i32(const struct ui_slider *);
uint64_t ui_slider_u64(const struct ui_slider *);
uint32_t ui_slider_u32(const struct ui_slider *);
double ui_slider_f64(const struct ui_slider *);
float ui_slider_f32(const struct ui_slider *);
void ui_slider_set(struct ui_slider *, double value);

enum ui_slider_ev ui_slider_poll(struct ui_slider *);
static inline bool ui_slider_event(struct ui_slider *sl)
{
    return (ui_slider_poll(sl) & ui_slider_ev_changed) != 0;
}
void ui_slider_render(struct ui_slider *);
