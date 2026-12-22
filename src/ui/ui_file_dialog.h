/* ui_file_dialog.h
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// file_dialog
// -----------------------------------------------------------------------------

constexpr size_t ui_file_places_cap = 4;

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
    const struct ui_file_dialog_style *style;
};

struct ui_file_dialog
{
    struct ui_modal modal;
    const struct ui_file_dialog_style *s;
    enum ui_file_mode mode;
    bool show_hidden;

    struct
    {
        enum ui_dialog_res code;
        struct strbuf path;
    } result;

    struct ui_button up, new_dir, ok, cancel;
    struct ui_input path, filename;
    struct ui_checkbox hidden;
    struct ui_splitter split;
    struct ui_table files;

    struct
    {
        struct ui_dialog *dlg;
        bool awaiting;
        struct strbuf msg;
    } overwrite;

    struct
    {
        struct ui_button ok, cancel;
        struct ui_input in;
        ui_node node;
    } mkdir;

    struct
    {
        struct ui_list list;
        unit w;
        struct strbuf paths[ui_file_places_cap];
        size_t len;
    } places;

    struct
    {
        struct ui_dropdown dd;
        arr(struct strbuf) exts;
    } filter;

    struct strbuf init_dir;
    struct strbuf cwd;
    struct strbuf pending_path;

    dir_entry_arr entries;
};

static_assert(offsetof(struct ui_file_dialog, modal) == 0);

void ui_file_dialog_free(struct ui_file_dialog *);

locus_alloc(ui_file_dialog_free) struct ui_file_dialog *ui_file_dialog_alloc_opts(
        struct ui_file_dialog_opts);
#define ui_file_dialog_alloc(...) \
    ui_file_dialog_alloc_opts((struct ui_file_dialog_opts) { __VA_ARGS__ })

void ui_file_dialog_open(
        struct ui_file_dialog *, const char *dir, const char *filename);
void ui_file_dialog_close(struct ui_file_dialog *);
bool ui_file_dialog_is_open(const struct ui_file_dialog *);

enum ui_dialog_res ui_file_dialog_event(struct ui_file_dialog *);

struct str ui_file_dialog_path(const struct ui_file_dialog *);
struct rect ui_file_dialog_rect(const struct ui_file_dialog *);
struct rect ui_file_dialog_elem(const struct ui_file_dialog *, struct str id);
struct rect ui_file_dialog_elem_prefixed(const struct ui_file_dialog *, struct str elem);
void ui_file_dialog_list_ids(const struct ui_file_dialog *, ui_id_arr *out);
