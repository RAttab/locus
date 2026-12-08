/* ui_slider.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// slider
// -----------------------------------------------------------------------------

struct ui_slider_opts
{
    double value;
    double min, max;
    double step;
    uint8_t precision;
    const char *unit;
    bool has_range;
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
    const char *unit;

    bool editing;
    struct ui_input edit;

    struct
    {
        bool active;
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
void ui_slider_set(struct ui_slider *, double value);

bool ui_slider_event(struct ui_slider *);
void ui_slider_render(struct ui_slider *);
