/* editor.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// tool ops vtable & registration
// -----------------------------------------------------------------------------

struct editor_tool_ops
{
    uint32_t topics;
    void *(*init)(enum session_tool tool);
    void (*free)(void *tool);
    void (*enter)(void *tool);
    void (*exit)(void *tool);
    void (*build)(void *tool, struct ui_layout_tree *tree, struct ui_panel *panel);
    void (*sync)(void *tool, uint32_t dirty);
    void (*panel_event)(void *tool);
    struct rect (*panel_elem)(void *tool, struct str elem);
    void (*panel_elem_list)(void *tool, ui_id_arr *out);
    void (*canvas_event)(void *tool, struct rect area);
    void (*canvas_render)(void *tool, render_layer base, struct rect area);
};

void editor_register(void);
void editor_set_tool_ops(enum session_tool, const struct editor_tool_ops *);
