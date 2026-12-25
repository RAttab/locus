/* ui.c
   Rémi Attab (remi.attab@gmail.com), 25 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants, types & state
// -----------------------------------------------------------------------------

constexpr unit panels_export_w         = 850;
constexpr unit panels_export_h         = 580;
constexpr unit panels_export_min_w     = 720;
constexpr unit panels_export_min_h     = 500;
constexpr unit panels_export_lbl_w     = 104;
constexpr unit panels_export_preview_w = 344;
constexpr unit panels_export_preview_min_h = 220;
constexpr uint64_t panels_export_user_base = 1000U;
constexpr uint64_t panels_export_custom_id = 999U;

enum panels_export_tab : uint64_t
{
    panels_export_tab_print = 1,
    panels_export_tab_portable = 2,
    panels_export_tab_dd = 3,
};

enum panels_export_dlg_mode : uint8_t
{
    panels_export_dlg_none = 0,
    panels_export_dlg_print,
    panels_export_dlg_portable,
};

struct panels_export_job_item
{
    map_id level_id;
    struct strbuf level_name;
    size_t sheet_ix;
};

struct panels_export;

struct panels_export_preview
{
    struct ui_widget w;
    struct panels_export *ex;
};
static_assert(offsetof(struct panels_export_preview, w) == 0);

struct panels_export
{
    struct ui_modal modal;
    struct
    {
        struct panels_print_form ui;
        const char *err;
    } form;

    struct io_print_opts opts;
    struct
    {
        struct io_print_plan v;
        bool ok;
    } plan;
    struct io_print_rec rec;

    struct
    {
        bool open;
        const char *err;
        ui_node node;
    } save_as;

    struct
    {
        ui_node print, portable, dd;
        ui_node rec, progress, missing, go_btn;
    } node;

    struct
    {
        struct ui_file_dialog *dlg;
        enum panels_export_dlg_mode mode;
        struct strbuf dir;
    } fd;

    struct
    {
        bool active;
        struct io_print_opts opts;
        struct io_print_plan plan;
        struct strbuf base_path;
        struct { bool level, sheet; } multi;
        size_t cursor, ok_count, warn_count;
        arr(struct panels_export_job_item) items;
    } job;

    struct
    {
        struct ui_tabs tabs;

        struct
        {
            struct ui_scroll scroll;

            struct
            {
                struct ui_dropdown dd;
                struct ui_button open, manage;
                struct
                {
                    struct ui_input name;
                    struct ui_button ok, cancel;
                } save;
            } preset;

            struct panels_export_preview preview;
            struct ui_label summary;
            struct
            {
                struct ui_label cap, msg;
                struct ui_button apply;
            } rec;

            struct
            {
                struct ui_progress bar;
                struct ui_label lbl;
                struct ui_button cancel;
            } progress;
        } print;

        struct
        {
            struct ui_label summary, missing;
            struct ui_checkbox thumb;
            struct ui_button go;
        } portable;

        struct
        {
            struct ui_button go;
        } dd;

        struct ui_label error;
        struct ui_button close, go;
    } ui;
};


// -----------------------------------------------------------------------------
// layout build
// -----------------------------------------------------------------------------

static void panels_export_build_print_tab(
        struct panels_export *ex, struct ui_panel *panel)
{
    auto pr = &ex->ui.print;
    ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_lg,
           .handle = &ex->node.print) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm,
               .scroll = &pr->scroll) {
            ui_form(panels_export_lbl_w) {
                ui_text("Preset", .variant = ui_label_small);
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&pr->preset.dd,     .w = ui_grow(1));
                    ui_item(&pr->preset.open);
                    ui_item(&pr->preset.manage);
                }
            }

            ui_form(panels_export_lbl_w, .hidden = true, .handle = &ex->save_as.node) {
                ui_text("Save Preset", .variant = ui_label_small);
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&pr->preset.save.name,   .w = ui_grow(1));
                    ui_item(&pr->preset.save.ok);
                    ui_item(&pr->preset.save.cancel, .w = ui_px(ui_ctrl_h));
                }
            }

            ui_rule();
            panels_print_form_build(&ex->form.ui, ui_panel_layout(panel), panels_export_lbl_w);
        }

        ui_col(.w = ui_px(panels_export_preview_w), .h = ui_grow(1), .gap = ui_gap_sm) {
            ui_header("Sheet Preview");
            ui_item(&pr->preview, .w = ui_grow(1), .h = ui_grow(1));
            ui_item(&pr->summary, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .pad = ui_pad_panel, .gap = ui_gap_xs,
                   .bg = ui_st.pick.bg, .border = ui_st.pick.border.base,
                   .radius = ui_radius_ctrl, .hidden = true, .handle = &ex->node.rec) {
                ui_item(&pr->rec.cap, .w = ui_grow(1));
                ui_item(&pr->rec.msg, .w = ui_grow(1));
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_spacer();
                    ui_item(&pr->rec.apply);
                }
            }

            ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true,
                   .handle = &ex->node.progress) {
                ui_rule();
                ui_item(&pr->progress.lbl, .w = ui_grow(1));
                ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                    ui_item(&pr->progress.bar, .w = ui_grow(1));
                    ui_item(&pr->progress.cancel);
                }
            }
        }
    }
}

static void panels_export_build_portable_tab(struct panels_export *ex)
{
    auto pt = &ex->ui.portable;
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md,
           .hidden = true, .handle = &ex->node.portable) {
        ui_header("Portable .locus Archive");
        ui_item(&pt->summary, .w = ui_grow(1));
        ui_col(.w = ui_grow(1), .hidden = true, .handle = &ex->node.missing) {
            ui_item(&pt->missing, .w = ui_grow(1));
        }
        ui_text("Embeds referenced textures and objects into a self-contained .locus file so it opens on any machine without local asset packs.",
                .variant = ui_label_muted);
        ui_text("Your current map path and unsaved-changes state stay unchanged.",
                .variant = ui_label_muted);
        ui_rule();
        ui_item(&pt->thumb);
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&pt->go);
            ui_spacer();
        }
        ui_spacer();
    }
}

static void panels_export_build_dd_tab(struct panels_export *ex)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md,
           .hidden = true, .handle = &ex->node.dd) {
        ui_header("Dungeondraft (.dungeondraft_map)");
        ui_text("Exports map grid, terrain, walls, portals, paths, objects, and lights to a Dungeondraft map file.",
                .variant = ui_label_muted);
        ui_text("Enabled in next checkpoint.", .variant = ui_label_muted);
        ui_rule();
        ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
            ui_item(&ex->ui.dd.go);
            ui_spacer();
        }
        ui_spacer();
    }
}

static void panels_export_build_layout(struct panels_export *ex)
{
    struct ui_panel *panel = ui_modal_panel(&ex->modal);
    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md, .id_prefix = "export_") {
            ui_item(&ex->ui.tabs, .w = ui_grow(1));

            panels_export_build_print_tab(ex, panel);
            panels_export_build_portable_tab(ex);
            panels_export_build_dd_tab(ex);

            ui_rule();
            ui_row(.w = ui_grow(1), .gap = ui_gap_sm, .align = ui_align_center) {
                ui_item(&ex->ui.error, .w = ui_grow(1));
                ui_item(&ex->ui.close);
                ui_row(.handle = &ex->node.go_btn) {
                    ui_item(&ex->ui.go);
                }
            }
        }
    }
}
