/* ui_file_dialog.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// file_dialog
// -----------------------------------------------------------------------------

enum ui_file_mode : uint8_t
{
    ui_file_open = 0,
    ui_file_save,
    ui_file_folder,
};

struct ui_file_filter
{
    const char *label;
    const char *ext;
};

struct ui_file_dialog_opts
{
    enum ui_file_mode mode;
    const char *title;
    const char *dir;
    const char *filename;
    const struct ui_file_filter *filters;
    size_t filters_len;
    bool show_hidden;
    struct dim size;
};

struct ui_file_entry
{
    struct strbuf name;
    bool is_dir;
    uint64_t size;
};

struct ui_file_dialog
{
    const struct ui_file_dialog_style *s;
    enum ui_file_mode mode;
    bool show_hidden;
    bool mkdir_open;
    bool awaiting_overwrite;
    enum ui_modal_res result;

    struct ui_modal modal;
    struct ui_modal overwrite;

    struct ui_button up, new_dir, ok, cancel;
    struct ui_button mkdir_ok, mkdir_cancel;
    struct ui_input path, filename, mkdir_in;
    struct ui_checkbox hidden;
    struct ui_splitter split;
    struct ui_list places, files;
    struct ui_dropdown filter;

    ui_block mkdir_blk;
    unit places_w;

    struct strbuf init_dir;
    struct strbuf cwd;
    struct strbuf result_path;
    struct strbuf pending_path;
    struct strbuf overwrite_msg;

    arr(struct ui_file_entry) entries;
    arr(struct strbuf) filter_exts;
    size_t active_filter;

    struct strbuf places_paths[4];
    size_t places_len;

    struct ui_file_dialog *built_self;
};

[[nodiscard]] struct ui_file_dialog ui_file_dialog_new(struct ui_file_dialog_opts);
#define ui_file_dialog(...) ui_file_dialog_new((struct ui_file_dialog_opts) { __VA_ARGS__ })

void ui_file_dialog_free(struct ui_file_dialog *);

void ui_file_dialog_open(
        struct ui_file_dialog *, const char *dir, const char *filename);
void ui_file_dialog_close(struct ui_file_dialog *);
bool ui_file_dialog_is_open(const struct ui_file_dialog *);

enum ui_modal_res ui_file_dialog_event(struct ui_file_dialog *);

struct str ui_file_dialog_path(const struct ui_file_dialog *);
struct rect ui_file_dialog_rect(const struct ui_file_dialog *);
struct rect ui_file_dialog_elem(const struct ui_file_dialog *, struct str id);
