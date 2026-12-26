/* ui_color.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// color
// -----------------------------------------------------------------------------

enum ui_color_ev : uint8_t
{
    ui_color_ev_none    = 0,
    ui_color_ev_changed = 1U << 0,
    ui_color_ev_done    = 1U << 1,
};

enum ui_color_palette : uint8_t
{
    ui_color_palette_none = 0,
    ui_color_palette_generic,
    ui_color_palette_light,
    ui_color_palette_len,
};
static_assert(sizeof(enum ui_color_palette) == 1);

constexpr size_t ui_color_palette_max = 32;

struct ui_color_opts
{
    struct rgba value;
    bool alpha;
    bool show_hex;
    enum ui_color_palette palette;
    const struct rgba *presets;
    size_t presets_len;
    const struct ui_color_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_color
{
    struct ui_widget w;
    const struct ui_color_style *s;

    struct rgba value;
    struct hsv hsv;
    bool alpha;
    bool show_hex;
    bool changed;
    bool done;

    struct ui_input hex;
    enum ui_color_palette palette;
    bool custom_presets;
    struct
    {
        const struct rgba *v;
        size_t len;
    } presets;
};

static_assert(offsetof(struct ui_color, w) == 0);

void ui_color_init(void);
void ui_color_close(void);
const struct rgba *ui_color_palette_get(enum ui_color_palette, size_t *out_len);
void ui_color_set_palette(
        enum ui_color_palette, const struct rgba *colors, size_t len);

[[nodiscard]] struct ui_color ui_color_new(struct ui_color_opts);
#define ui_color(...) ui_color_new((struct ui_color_opts) { __VA_ARGS__ })

void ui_color_free(struct ui_color *);
struct rgba ui_color_value(const struct ui_color *);
void ui_color_set(struct ui_color *, struct rgba value);

struct rect ui_color_swatch_rect(const struct ui_color *);
bool ui_color_is_open(const struct ui_color *);
bool ui_color_is_open_for_panel(const struct ui_panel *);
struct rect ui_color_popover_rect(void);
void ui_color_close_popup(void);
void ui_color_close_for_panel(struct ui_panel *);

enum ui_color_ev ui_color_poll(struct ui_color *);
static inline bool ui_color_event(struct ui_color *c)
{
    return (ui_color_poll(c) & ui_color_ev_changed) != 0;
}
void ui_color_render(struct ui_color *);
