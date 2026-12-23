/* text_edit.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// inline on-canvas text editor
// -----------------------------------------------------------------------------

struct editor_text_edit
{
    bool active;
    map_id entity_id;
    bool is_new;
    hist_id add_hist;
    struct strbuf buf;
    struct strbuf orig;
    size_t caret;
    size_t anchor;
    bool dragging;
    sys_ts blink_t0;
};

bool editor_text_editing(void);
map_id editor_text_edit_entity(void);
struct str editor_text_edit_draft(void);
void editor_text_edit_begin(
        map_id entity_id, bool is_new, bool has_click_world, struct pt click_world);
void editor_text_edit_commit(void);
void editor_text_edit_cancel_if_missing(void);
void editor_text_edit_event(struct rect area);
void editor_text_edit_render(render_layer base, struct rect area);
void editor_text_edit_sync_from_panel(map_id entity_id, struct str text);
