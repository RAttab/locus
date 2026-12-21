/* ui_table.h
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// table
// -----------------------------------------------------------------------------

constexpr size_t ui_table_col_cap = 8;

enum ui_table_align : uint8_t
{
    ui_table_left = 0,
    ui_table_right,
};

enum ui_table_sort_dir : uint8_t
{
    ui_table_sort_none = 0,
    ui_table_sort_asc,
    ui_table_sort_desc,
};

struct ui_table_col
{
    const char *title;
    const char *tooltip;
    struct ui_len w;
    enum ui_table_align align;
    bool sortable;
    bool mono;
    bool checkbox;
};

struct ui_table_row_opts
{
    enum icon_id icon;
    bool checked;
    bool disabled;
};

struct ui_table_row
{
    uint64_t user;
    enum icon_id icon;
    bool checked;
    bool disabled;
    struct strbuf cells[ui_table_col_cap];
};

struct ui_table_opts
{
    const struct ui_table_col *cols;
    size_t cols_len;
    size_t sort_col;
    enum ui_table_sort_dir sort_dir;
    unit row_h;
    unit header_h;
    const struct ui_table_style *style;
    const char *id;
    const char *tooltip;
};

struct ui_table
{
    struct ui_widget w;
    const struct ui_table_style *s;
    unit row_h, header_h;

    struct
    {
        struct ui_table_col v[ui_table_col_cap];
        size_t len;
    } cols;

    struct
    {
        size_t col;
        enum ui_table_sort_dir dir;
        bool changed;
    } sort;

    struct ui_scroll scroll;
    arr(struct ui_table_row) rows;

    uint64_t selected;
    bool activated;
    bool toggled;
};

static_assert(offsetof(struct ui_table, w) == 0);

[[nodiscard]] struct ui_table ui_table_new(struct ui_table_opts);
#define ui_table(...) ui_table_new((struct ui_table_opts) { __VA_ARGS__ })

void ui_table_free(struct ui_table *);

void ui_table_clear(struct ui_table *);
size_t ui_table_add(struct ui_table *, uint64_t user);
size_t ui_table_add_opts(struct ui_table *, uint64_t user, struct ui_table_row_opts);
struct strbuf *ui_table_cell(struct ui_table *, size_t row, size_t col);

void ui_table_set_checked(struct ui_table *, size_t row, bool checked);
bool ui_table_checked(const struct ui_table *, size_t row);

void ui_table_deselect(struct ui_table *);
bool ui_table_select(struct ui_table *, uint64_t user);
uint64_t ui_table_selected(const struct ui_table *);
bool ui_table_activated(const struct ui_table *);
bool ui_table_toggled(const struct ui_table *);

void ui_table_set_sort(struct ui_table *, size_t col, enum ui_table_sort_dir dir);
size_t ui_table_sort_col(const struct ui_table *);
enum ui_table_sort_dir ui_table_sort_dir(const struct ui_table *);
bool ui_table_sort_changed(const struct ui_table *);

struct rect ui_table_header_rect(const struct ui_table *, size_t col);
struct rect ui_table_row_rect(const struct ui_table *, size_t row);
struct rect ui_table_cell_rect(const struct ui_table *, size_t row, size_t col);

uint64_t ui_table_event(struct ui_table *);
void ui_table_render(struct ui_table *);
