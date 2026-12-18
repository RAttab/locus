/* ui.c
   Rémi Attab (remi.attab@gmail.com), 14 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "ui.h"

#include <math.h>
#include <stdarg.h>
#include <time.h>

#include "ui/ui_str.c"
#include "ui/ui_shortcut.c"
#include "ui/ui_scope.c"
#include "ui/ui_cmd.c"
#include "ui/ui_capture.c"
#include "ui/ui_widget.c"
#include "ui/ui_overlay.c"
#include "ui/ui_clipboard.c"
#include "ui/ui_scroll.c"
#include "ui/ui_layout.c"
#include "ui/ui_builder.c"
#include "ui/ui_layout_solve.c"
#include "ui/ui_tooltip.c"
#include "ui/ui_panel.c"
#include "ui/ui_focus.c"
#include "ui/ui_style.c"
#include "ui/ui_label.c"
#include "ui/ui_link.c"
#include "ui/ui_button.c"
#include "ui/ui_input.c"
#include "ui/ui_tabs.c"
#include "ui/ui_list.c"
#include "ui/ui_table.c"
#include "ui/ui_table_render.c"
#include "ui/ui_tree.c"
#include "ui/ui_tile_grid.c"
#include "ui/ui_checkbox.c"
#include "ui/ui_sep.c"
#include "ui/ui_section.c"
#include "ui/ui_progress.c"
#include "ui/ui_splitter.c"
#include "ui/ui_slider.c"
#include "ui/ui_menu.c"
#include "ui/ui_menu_render.c"
#include "ui/ui_menu_event.c"
#include "ui/ui_dropdown.c"
#include "ui/ui_color.c"
#include "ui/ui_color_pop.c"
#include "ui/ui_modal.c"
#include "ui/ui_dialog.c"
#include "ui/ui_file_dialog.c"
#include "ui/ui_file_dialog_event.c"
#include "ui/ui.c"
