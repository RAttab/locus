/* ux_toolbar.c
   Rémi Attab (remi.attab@gmail.com), 13 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_toolbar_free(void *);
static void ux_toolbar_event(void *);
static void ux_toolbar_render(void *, struct ui_layout *);
static struct rect ux_toolbar_elem(void *, struct str elem);


// -----------------------------------------------------------------------------
// toolbar
// -----------------------------------------------------------------------------

struct ux_toolbar
{
    struct ui_panel *panel;
    struct ui_button new, open, save, showcase, light;
};

void ux_toolbar_init(struct ux_view_state *state)
{
    struct ux_toolbar *tb = mem_alloc_t(tb);
    *tb = (struct ux_toolbar) {
        .panel = ui_panel_alloc_menu(
                make_dim(ui_layout_inf, ui_st.button.base.height)
        ),
        .new = ui_button_new(ui_str_c("new")),
        .open = ui_button_new(ui_str_c("open")),
        .save = ui_button_new(ui_str_c("save")),
        .showcase = ui_button_new(ui_str_c("showcase")),
        .light = ui_button_new(ui_str_c("light")),
    };

    *state = (struct ux_view_state) {
        .state = tb,
        .view = ux_view_toolbar,
        .panel = tb->panel,
        .fn = {
            .free = ux_toolbar_free,
            .event = ux_toolbar_event,
            .render = ux_toolbar_render,
            .elem = ux_toolbar_elem,
        },
    };
}

static void ux_toolbar_free(void *state)
{
    struct ux_toolbar *tb = state;

    ui_panel_free(tb->panel);

    ui_button_free(&tb->new);
    ui_button_free(&tb->open);
    ui_button_free(&tb->save);
    ui_button_free(&tb->showcase);
    ui_button_free(&tb->light);

    mem_free(tb);
}

static void ux_toolbar_event(void *state)
{
    struct ux_toolbar *tb = state;

    (void) ui_button_event(&tb->new);
    (void) ui_button_event(&tb->open);
    (void) ui_button_event(&tb->save);
    if (ui_button_event(&tb->showcase)) ux_toggle(ux_view_showcase);
    if (ui_button_event(&tb->light)) ux_toggle(ux_view_light);
}

static void ux_toolbar_render(void *state, struct ui_layout *layout)
{
    struct ux_toolbar *tb = state;

    ui_button_render(&tb->new, layout);
    ui_button_render(&tb->open, layout);
    ui_button_render(&tb->save, layout);
    ui_button_render(&tb->showcase, layout);
    ui_button_render(&tb->light, layout);
}

static struct rect ux_toolbar_elem(void *state, struct str elem)
{
    struct ux_toolbar *tb = state;
    if (str_eq(elem, str_lit("new")))      return tb->new.w.visible ? tb->new.w.r : rect_nil();
    if (str_eq(elem, str_lit("open")))     return tb->open.w.visible ? tb->open.w.r : rect_nil();
    if (str_eq(elem, str_lit("save")))     return tb->save.w.visible ? tb->save.w.r : rect_nil();
    if (str_eq(elem, str_lit("showcase"))) return tb->showcase.w.visible ? tb->showcase.w.r : rect_nil();
    if (str_eq(elem, str_lit("light")))    return tb->light.w.visible ? tb->light.w.r : rect_nil();
    if (str_eq(elem, str_lit("panel")))    return tb->panel->w.visible ? tb->panel->w.r : rect_nil();
    return rect_nil();
}
