/* ui.h
   Remi Attab (remi.attab@gmail.com), 04 Nov 2023
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


#include "common.h"
#include "utils.h"

#include "engine.h"

#include "ui/types.h"
#include "ui/ui_str.h"
#include "ui/ui_shortcut.h"
#include "ui/ui_scope.h"
#include "ui/ui_cmd.h"
#include "ui/ui_widget.h"
#include "ui/ui_capture.h"
#include "ui/ui_overlay.h"

#include "ui/ui_clipboard.h"
#include "ui/ui_style.h"
#include "ui/ui_scroll.h"
#include "ui/ui_layout.h"
#include "ui/ui_tooltip.h"
#include "ui/ui_panel.h"
#include "ui/ui_focus.h"

#include "ui/ui_label.h"
#include "ui/ui_help.h"
#include "ui/ui_link.h"
#include "ui/ui_button.h"
#include "ui/ui_input.h"
#include "ui/ui_tabs.h"
#include "ui/ui_list.h"
#include "ui/ui_table.h"
#include "ui/ui_tree.h"
#include "ui/ui_tile_grid.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_sep.h"
#include "ui/ui_builder.h"
#include "ui/ui_section.h"
#include "ui/ui_progress.h"
#include "ui/ui_splitter.h"
#include "ui/ui_slider.h"
#include "ui/ui_menu.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_color.h"
#include "ui/ui_modal.h"
#include "ui/ui_dialog.h"
#include "ui/ui_file_dialog.h"


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

void ui_init(void);
void ui_close(void);
