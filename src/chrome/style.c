/* style.c
   Rémi Attab (remi.attab@gmail.com), 28 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// chrome style initialization (derived from ui_st)
// -----------------------------------------------------------------------------

static void chrome_style_init(void)
{
    chrome_st = (struct chrome_style) {
        .drawer = {
            .default_w = 250,
        },
        .rail = {
            .w = ui_rail_w,
            .btn = { .base = ui_rail_btn_sz, .min = 20 },
            .compact_h = 460,
            .menu_w = 220,
        },
        .status = {
            .h = ui_status_h,
            .btn = { .h = 20, .tog_w = 22 },
            .zoom_menu_w = 156,
            .pop = { .min_w = 170, .max_w = 280, .max_h = 300 },
            .keycap = {
                .h = 18,
                .pad_x = 4,
                .mouse_px = 16,
                .icon = { .pad = 3, .px = 13 },
            },
            .gap = { .tok = 2, .alt = 4, .act = 5, .item = 14 },
            .hint = {
                .base = {
                    .cap = { .bg = ui_st.bg.ctrl.base, .border = ui_st.border.strong },
                    .fg = { .key = ui_st.fg.strong, .conn = ui_st.fg.muted, .action = ui_st.fg.muted },
                },
                .pick = {
                    .cap = { .bg = ui_st.pick.bg, .border = ui_st.pick.border.muted },
                    .fg = { .key = ui_st.pick.fg, .conn = ui_st.pick.border.muted, .action = ui_st.fg.base },
                },
            },
        },
        .asset_slot = {
            .h = chrome_asset_slot_h,
            .thumb = 26,
            .pad = 4,
            .min_w = 96,
            .checker_sz = 6,
        },
        .shortcuts = {
            .modal = {
                .size = make_dim(720, 520),
                .min = make_dim(480, 320),
            },
        },
    };
}
