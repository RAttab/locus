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
        struct ui_button new, open, save, showcase, assets, light, shortcuts;
    } ui;
};

void ux_toolbar_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_menu(
            make_dim(0, ui_toolbar_h));

    struct ux_toolbar *tb = mem_alloc_t(tb);
    *tb = (struct ux_toolbar) {
        .ui = {
            .panel = panel,
            .new = ui_button(
                    .text = "New", .icon = icon_file_new, .variant = ui_btn_toolbar,
                    .id = "new", .tooltip = "New map", .cmd = ux_cmd_file_new),
            .open = ui_button(
                    .text = "Open", .icon = icon_file_open, .variant = ui_btn_toolbar,
                    .id = "open", .tooltip = "Open map", .cmd = ux_cmd_file_open),
            .save = ui_button(
                    .text = "Save", .icon = icon_file_save, .variant = ui_btn_toolbar,
                    .id = "save", .tooltip = "Save map", .cmd = ux_cmd_file_save),
            .showcase = ui_button(
                    .text = "Showcase", .icon = icon_showcase, .variant = ui_btn_toolbar,
                    .id = "showcase", .tooltip = "Toggle widget showcase",
                    .cmd = ux_cmd_view_showcase),
            .assets = ui_button(
                    .text = "Assets", .icon = icon_assets, .variant = ui_btn_toolbar,
                    .id = "assets", .tooltip = "Toggle asset browser",
                    .cmd = ux_cmd_view_assets),
            .light = ui_button(
                    .text = "Light", .icon = icon_light, .variant = ui_btn_toolbar,
                    .id = "light", .tooltip = "Toggle lighting preview",
                    .cmd = ux_cmd_view_light),
            .shortcuts = ui_button(
                    .icon = icon_info, .variant = ui_btn_toolbar,
                    .id = "shortcuts", .tooltip = "Shortcuts & controls",
                    .cmd = ux_cmd_help_shortcuts),
        },
    };

    ui_layout_build(panel) {
        ui_row(.gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&tb->ui.new);
            ui_item(&tb->ui.open);
            ui_item(&tb->ui.save);
            ui_spacer();
            ui_item(&tb->ui.showcase);
            ui_item(&tb->ui.assets);
            ui_item(&tb->ui.light);
            ui_item(&tb->ui.shortcuts);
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

    if (ui_button_event(&tb->ui.new) && ux_slot(ux_slot_back) == ux_view_editor)
        ux_editor_open_new_map();
    (void) ui_button_event(&tb->ui.open);
    (void) ui_button_event(&tb->ui.save);
    if (ui_button_event(&tb->ui.showcase)) ux_toggle(ux_view_showcase);
    if (ui_button_event(&tb->ui.assets)) ux_toggle_assets();
    if (ui_button_event(&tb->ui.light)) ux_toggle(ux_view_light);
    if (ui_button_event(&tb->ui.shortcuts)) ux_show(ux_view_shortcuts);
}
