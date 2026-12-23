/* prefab_modal.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// save as prefab modal
// -----------------------------------------------------------------------------

constexpr unit editor_prefab_modal_w     = 360;
constexpr unit editor_prefab_modal_h     = 186;
constexpr unit editor_prefab_modal_min_w = 280;
constexpr unit editor_prefab_modal_min_h = 166;
constexpr unit editor_prefab_modal_lbl_w = 48;
constexpr size_t editor_prefab_slug_max  = 64;

struct editor_prefab_modal
{
    struct ui_modal modal;
    map_id group_id;

    struct
    {
        struct ui_input name, tags;
        struct ui_button cancel, save;
    } ui;
};

static_assert(offsetof(struct editor_prefab_modal, modal) == 0);

static void editor_prefab_slug(struct str name, struct strbuf *out)
{
    strbuf_clear(out);
    bool prev_sep = false;

    for (size_t i = 0; i < name.len && out->len < editor_prefab_slug_max; ++i) {
        unsigned char c = (unsigned char) name.str[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char) (c + ('a' - 'A'));

        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            strbuf_push(out, (char) c);
            prev_sep = false;
        }
        else if (!strbuf_empty(out) && !prev_sep) {
            strbuf_push(out, '_');
            prev_sep = true;
        }
    }

    while (!strbuf_empty(out)) {
        char tail = out->str[out->len - 1U];
        if (tail != '_' && tail != '-') break;
        out->len--;
        out->str[out->len] = '\0';
    }
    if (strbuf_empty(out)) strbuf_set_cstr(out, "prefab");
}

static void editor_prefab_modal_submit(struct editor_prefab_modal *pm)
{
    struct str name = str_trim(ui_input_str(&pm->ui.name));
    if (!map_valid_name(name)) {
        chrome_log(st_warn, "Prefab name must be 1..%zu characters", map_name_max);
        return;
    }

    const struct map *m = session_map();
    if (!m || !map_group_get_c(m, pm->group_id)) {
        chrome_log(st_warn, "Target group is no longer available");
        ui_modal_close(&pm->modal);
        return;
    }

    locus_cleanup(map_bundle_free) struct map_bundle bundle = {0};
    if (!map_bundle_capture(m, &pm->group_id, 1, false, &bundle)) {
        chrome_log(st_warn, "Cannot save empty or invalid group as prefab");
        return;
    }
    strbuf_set(&bundle.name, name);

    struct str tags_it = ui_input_str(&pm->ui.tags);
    struct str raw_tag = {0};
    while (str_next_token(&tags_it, ',', &raw_tag)) {
        struct str tag = str_trim(raw_tag);
        if (tag.len) (void) strbuf_arr_push_unique(&bundle.tags, tag, true);
    }

    struct assets_db *db = session_assets_db();
    locus_cleanup(strbuf_free) struct strbuf dir_buf = {0};
    struct str dir = db ? assets_db_prefabs_dir(db) : str_nil();
    if (!dir.len) {
        if (!map_prefab_dir(&dir_buf)) {
            chrome_log(st_error, "Failed to resolve prefabs directory");
            return;
        }
        dir = strbuf_str(&dir_buf);
    }

    locus_cleanup(strbuf_free) struct strbuf slug = {0};
    locus_cleanup(strbuf_free) struct strbuf file_name = {0};
    locus_cleanup(strbuf_free) struct strbuf path = {0};
    editor_prefab_slug(name, &slug);
    strbuf_setf(&file_name, "%.*s.prefab", str_fmt(strbuf_str(&slug)));
    path_join(&path, dir, strbuf_str(&file_name));
    for (uint32_t suffix = 2; file_exists(strbuf_str(&path)); ++suffix) {
        strbuf_setf(&file_name, "%.*s_%u.prefab", str_fmt(strbuf_str(&slug)), suffix);
        strbuf_clear(&path);
        path_join(&path, dir, strbuf_str(&file_name));
    }

    locus_cleanup(image_free) struct image thumb =
        editor_render_bundle_thumb(&bundle, map_prefab_thumb_px);
    locus_cleanup(image_buf_free) struct image_buf webp = {0};
    if (!image_is_nil(thumb)) {
        webp = image_encode(&thumb, (struct image_opts) {
            .format = image_format_webp,
            .quality = 90,
        });
    }

    if (!map_prefab_save(strbuf_str(&path), &bundle, webp.data, webp.len)) {
        chrome_log(st_error, "Failed to save prefab");
        return;
    }

    if (db && !assets_db_rescan_prefabs(db))
        chrome_log(st_warn, "Saved prefab, but failed to refresh asset catalog");
    ui_modal_close(&pm->modal);
    chrome_log(st_info, "Saved prefab \"%.*s\"", str_fmt(name));
}

static void editor_prefab_modal_event(struct ui_modal *m)
{
    struct editor_prefab_modal *pm = (struct editor_prefab_modal *) m;

    (void) ui_input_poll(&pm->ui.name);
    bool submit = ui_input_event(&pm->ui.name);
    submit |= ui_input_event(&pm->ui.tags);

    bool valid = map_valid_name(str_trim(ui_input_str(&pm->ui.name)));
    ui_widget_disabled(&pm->ui.save, !valid);

    if (ui_button_event(&pm->ui.cancel)) {
        ui_modal_close(m);
        return;
    }
    if (submit || ui_button_event(&pm->ui.save))
        editor_prefab_modal_submit(pm);
}

static void editor_prefab_modal_dismiss(struct ui_modal *m)
{
    struct editor_prefab_modal *pm = (struct editor_prefab_modal *) m;
    pm->group_id = map_id_nil;
}

static const struct ui_modal_ops editor_prefab_modal_ops = {
    .event = editor_prefab_modal_event,
    .dismiss = editor_prefab_modal_dismiss,
};

static void editor_prefab_modal_init(struct editor_prefab_modal *pm)
{
    *pm = (struct editor_prefab_modal) {
        .modal = ui_modal(
                .title = "Save as Prefab",
                .id = "prefab_save_modal",
                .size = make_dim(editor_prefab_modal_w, editor_prefab_modal_h),
                .min_size = make_dim(editor_prefab_modal_min_w, editor_prefab_modal_min_h),
                .closable = true,
                .ops = &editor_prefab_modal_ops),
        .ui = {
            .name = ui_input(.placeholder = "Prefab name", .max_len = map_name_max, .id = "prefab_name"),
            .tags = ui_input(.placeholder = "Optional comma-separated tags", .id = "prefab_tags"),
            .cancel = ui_button(.text = "Cancel", .id = "prefab_save_cancel"),
            .save = ui_button(.text = "Save Prefab", .variant = ui_btn_primary, .id = "prefab_save_ok"),
        },
    };

    ui_layout_build(ui_modal_panel(&pm->modal)) {
        ui_col(.gap = ui_gap_md, .w = ui_grow(1), .h = ui_grow(1)) {
            ui_form(editor_prefab_modal_lbl_w, .gap_y = ui_gap_sm, .w = ui_grow(1)) {
                ui_field("Name", &pm->ui.name, .w = ui_grow(1));
                ui_field("Tags", &pm->ui.tags, .w = ui_grow(1));
            }
            ui_spacer();
            ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .align = ui_align_center) {
                ui_spacer();
                ui_item(&pm->ui.cancel);
                ui_item(&pm->ui.save);
            }
        }
    }
}

static void editor_prefab_modal_free(struct editor_prefab_modal *pm)
{
    ui_modal_free(&pm->modal);
    pm->group_id = map_id_nil;
}

static void editor_prefab_modal_open(
        struct editor_prefab_modal *pm, const struct map *m, map_id group_id)
{
    const struct map_group *g = m ? map_group_get_c(m, group_id) : nullptr;
    if (!g) return;

    pm->group_id = group_id;
    struct str gname = strbuf_empty(&g->name) ? str_lit("Prefab") : strbuf_str(&g->name);
    ui_input_set_str(&pm->ui.name, gname);
    ui_input_clear(&pm->ui.tags);
    ui_widget_disabled(&pm->ui.save, !map_valid_name(str_trim(gname)));

    if (ui_modal_open(&pm->modal)) {
        ui_input_focus(&pm->ui.name);
        ui_input_select_all(&pm->ui.name);
    }
}
