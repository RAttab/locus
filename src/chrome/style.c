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
        .perf_hud = {
            .w = { .compact = 268, .expanded = 344 },
            .margin = 8,
            .pad = 8,
            .btn_sz = 20,
            .row_h = 16,
            .swatch = { .sz = 7, .radius = 1.5f },
            .hdr = { .h = 26, .bg = ui_st.bg.header },
            .hist = { .compact_h = 52, .expanded_h = 62, .meta_h = 16, .pad = 4 },
            .bg = ui_st.bg.panel,
            .well_bg = ui_st.bg.well,
            .border = ui_st.border.strong,
            .bar_dim = make_rgba(0xFF, 0xFF, 0xFF, 0x5A),
            .guide = {
                .ms8 = rgba_alpha(ui_st.status.ok, 160),
                .ms16 = rgba_alpha(ui_st.status.warn, 160),
                .dash = 3,
                .gap = 3,
            },
            .stage = {
                .col_w = 50,
                .col = {
                    [engine_perf_stage_events_ui]     = make_rgba(0x94, 0xA3, 0xB8, 0xFF),
                    [engine_perf_stage_mesh_cache]    = make_rgba(0x60, 0xA5, 0xFA, 0xFF),
                    [engine_perf_stage_brush_upload]  = make_rgba(0xC0, 0x84, 0xFC, 0xFF),
                    [engine_perf_stage_albedo]        = make_rgba(0x4A, 0xDE, 0x80, 0xFF),
                    [engine_perf_stage_light_heights] = make_rgba(0xFB, 0xBF, 0x24, 0xFF),
                    [engine_perf_stage_light_ao]      = make_rgba(0xFB, 0x92, 0x3C, 0xFF),
                    [engine_perf_stage_light_accum]   = make_rgba(0xF8, 0x71, 0x71, 0xFF),
                    [engine_perf_stage_light_denoise] = make_rgba(0xF4, 0x72, 0xB6, 0xFF),
                    [engine_perf_stage_blur_below]    = make_rgba(0x2D, 0xD4, 0xBF, 0xFF),
                    [engine_perf_stage_canvas_flush]  = make_rgba(0x38, 0xBD, 0xF8, 0xFF),
                },
            },
            .vram = {
                .h = 6,
                .pct_w = 44,
                .sz_w = 64,
                .col = {
                    [engine_vram_other]         = make_rgba(0x64, 0x74, 0x8B, 0xFF),
                    [engine_vram_assets_lru]    = make_rgba(0x38, 0xBD, 0xF8, 0xFF),
                    [engine_vram_lighting_rts]  = make_rgba(0xFB, 0xBF, 0x24, 0xFF),
                    [engine_vram_brush_atlas]   = make_rgba(0xC0, 0x84, 0xFC, 0xFF),
                    [engine_vram_offscreen_fbos]= make_rgba(0x4A, 0xDE, 0x80, 0xFF),
                    [engine_vram_fonts_icons]   = make_rgba(0xFB, 0x92, 0x3C, 0xFF),
                    [engine_vram_gpu_buffers]   = make_rgba(0x60, 0xA5, 0xFA, 0xFF),
                },
            },
        },
    };
}
