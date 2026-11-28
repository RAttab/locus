/* toolbar.c
   Rémi Attab (remi.attab@gmail.com), 13 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_toolbar_free(void *);
static void ux_toolbar_event(void *);
static void ux_toolbar_render(void *, struct ui_layout *);


// -----------------------------------------------------------------------------
// toolbar
// -----------------------------------------------------------------------------

struct ux_toolbar
{
    struct ui_panel *panel;
    struct ui_button new, open, save;
};

void ux_toolbar_alloc(struct ux_view_state *state)
{
    struct ux_toolbar *ux = mem_alloc_t(ux);
    *ux = (struct ux_toolbar) {
        .panel = ui_panel_menu(
                make_dim(ui_layout_inf, ui_st.button.base.height)
        ),
        .new = ui_button_new(ui_str_c("new")),
        .open = ui_button_new(ui_str_c("open")),
        .save = ui_button_new(ui_str_c("save")),
    };

    *state = (struct ux_view_state) {
        .state = ux,
        .view = ux_view_toolbar,
        .panel = ux->panel,
        .fn = {
            .free = ux_toolbar_free,
            .event = ux_toolbar_event,
            .render = ux_toolbar_render,
        },
    };
}

static void ux_toolbar_free(void *state) {
    struct ux_toolbar *ux = state;

    ui_panel_free(ux->panel);

    ui_button_free(&ux->new);
    ui_button_free(&ux->open);
    ui_button_free(&ux->save);

    mem_free(ux);
}

static void ux_toolbar_event(void *state)
{
    struct ux_toolbar *ux = state;

    if (ui_button_event(&ux->new)) proxy_new();
    if (ui_button_event(&ux->open)) proxy_open();
    if (ui_button_event(&ux->save)) proxy_save();
}

static void ux_toolbar_render(void *state, struct ui_layout *layout)
{
    struct ux_toolbar *ux = state;

    ui_button_render(&ux->new, layout);
    ui_button_render(&ux->load, layout);
    ui_button_render(&ux->save, layout);
}
