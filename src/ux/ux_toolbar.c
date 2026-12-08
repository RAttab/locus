/* ux_toolbar.c
   Rémi Attab (remi.attab@gmail.com), 13 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_toolbar_free(void *);
static void ux_toolbar_event(void *);


// -----------------------------------------------------------------------------
// toolbar
// -----------------------------------------------------------------------------

struct ux_toolbar
{
    struct
    {
        struct ui_panel *panel;
        struct ui_button new, open, save, showcase, light;
    } ui;
};

void ux_toolbar_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(
            make_dim(ui_layout_inf, ui_st.metric.toolbar_h));

    struct ux_toolbar *tb = mem_alloc_t(tb);
    *tb = (struct ux_toolbar) {
        .ui = {
            .panel = panel,
            .new = ui_button(
                    .text = "New", .icon = icon_file_new, .variant = ui_btn_toolbar,
                    .id = "new", .tooltip = "New map"),
            .open = ui_button(
                    .text = "Open", .icon = icon_file_open, .variant = ui_btn_toolbar,
                    .id = "open", .tooltip = "Open map"),
            .save = ui_button(
                    .text = "Save", .icon = icon_file_save, .variant = ui_btn_toolbar,
                    .id = "save", .tooltip = "Save map"),
            .showcase = ui_button(
                    .text = "Showcase", .icon = icon_showcase, .variant = ui_btn_toolbar,
                    .id = "showcase", .tooltip = "Toggle widget showcase"),
            .light = ui_button(
                    .text = "Light", .icon = icon_light, .variant = ui_btn_toolbar,
                    .id = "light", .tooltip = "Toggle lighting preview"),
        },
    };

    ui_layout_build(panel) {
        ui_row(.gap = ui_st.gap.sm, .align = ui_align_center) {
            ui_item(&tb->ui.new);
            ui_item(&tb->ui.open);
            ui_item(&tb->ui.save);
            ui_spacer();
            ui_item(&tb->ui.showcase);
            ui_item(&tb->ui.light);
        }
    }

    *state = (struct ux_view_state) {
        .state = tb,
        .view = ux_view_toolbar,
        .panel = tb->ui.panel,
        .fn = {
            .free = ux_toolbar_free,
            .event = ux_toolbar_event,
        },
    };
}

static void ux_toolbar_free(void *state)
{
    struct ux_toolbar *tb = state;
    ui_panel_free(tb->ui.panel);
    mem_free(tb);
}

static void ux_toolbar_event(void *state)
{
    struct ux_toolbar *tb = state;

    (void) ui_button_event(&tb->ui.new);
    (void) ui_button_event(&tb->ui.open);
    (void) ui_button_event(&tb->ui.save);
    if (ui_button_event(&tb->ui.showcase)) ux_toggle(ux_view_showcase);
    if (ui_button_event(&tb->ui.light)) ux_toggle(ux_view_light);
}
