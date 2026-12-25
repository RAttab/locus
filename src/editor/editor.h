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
    struct ui_layout_tree *(*layout)(void *tool);
    void (*sync)(void *tool, uint32_t dirty);
    struct
    {
        void (*event)(void *tool);
        struct rect (*elem)(void *tool, struct str elem);
        void (*elem_list)(void *tool, ui_id_arr *out);
    } panel;
    struct
    {
        void (*event)(void *tool, struct rect area);
        void (*render)(void *tool, render_layer base, struct rect area);
    } canvas;
    void (*cancel_drag)(void *tool);
    // Implemented by Select: returns session_tool_{path,wall,portal} when Inspector shows
    // homogeneous editable entities, else session_tool_select.
    enum session_tool (*inspect_tool)(const void *tool);
    // Implemented by Path/Wall/Portal: len > 0 binds widgets to selected entities (Inspector mode);
    // len == 0 restores Creation Tool defaults mode.
    void (*set_inspect)(void *tool, const map_id *ids, size_t len);
    // Optional: appends active tool defaults & mid-draw draft state to F12 debug dump.
    void (*debug_dump)(const void *tool, struct strbuf *out);
};

void editor_register(void);
void editor_set_tool_ops(enum session_tool, const struct editor_tool_ops *);

[[nodiscard]] bool editor_render_level_tile(
        void *ctx, const struct map *, map_id level_id,
        struct bbox world_rect, struct dim px,
        bool show_grid, bool show_lighting, bool show_non_print,
        struct image *out);
[[nodiscard]] bool editor_render_map_thumb(
        const struct map *, uint32_t max_px, u8_arr *out_webp);
