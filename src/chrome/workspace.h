/* workspace.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types & tool metadata
// -----------------------------------------------------------------------------

enum chrome_assets_pin : uint8_t
{
    chrome_assets_pin_auto = 0,
    chrome_assets_pin_open,
    chrome_assets_pin_closed,
};
static_assert(sizeof(enum chrome_assets_pin) == 1);

struct chrome_tool_ui_info
{
    enum icon_id icon;
    ui_cmd_t cmd;
    ui_scope_t scope;
    const char *rail_id;
    const char *title;
};

const struct chrome_tool_ui_info *chrome_tool_ui_info(enum session_tool);


// -----------------------------------------------------------------------------
// workspace orchestration
// -----------------------------------------------------------------------------

void chrome_workspace_init(void);
void chrome_workspace_reset(void);
void chrome_workspace_close(void);
void chrome_workspace_event(void);

void chrome_workspace_set_tool(enum session_tool, bool from_rail_click);
void chrome_workspace_set_curve_edit(bool active);
bool chrome_workspace_group_edit(void);
void chrome_workspace_set_group_edit(bool active);
bool chrome_workspace_text_edit(void);
void chrome_workspace_set_text_edit(bool active);
bool chrome_workspace_area_pick(void);
void chrome_workspace_set_area_pick(bool active);
bool chrome_workspace_area_bool(void);
void chrome_workspace_set_area_bool(bool active);
bool chrome_workspace_area_inspect(void);
void chrome_workspace_set_area_inspect(bool active);
void chrome_workspace_clear_area_modes(void);
void chrome_workspace_toggle_left(enum chrome_view drawer_view);
void chrome_workspace_toggle_assets(void);
enum chrome_assets_pin chrome_workspace_assets_pin(void);

void chrome_workspace_begin_level_bg_pick(map_id level_id);
void chrome_workspace_begin_entity_pick(const map_id *ids, size_t len, enum asset_kind kind);
bool chrome_workspace_begin_area_op_pick(map_id op_id, enum asset_kind kind);
bool chrome_workspace_begin_scatter_palette_pick(map_id op_id);
bool chrome_workspace_begin_stamp_set_pick(void);

void chrome_workspace_on_slot_change(enum chrome_slot, enum chrome_view old_view, enum chrome_view new_view);
void chrome_workspace_on_session_change(uint32_t topics);
